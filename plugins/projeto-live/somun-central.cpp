/*
 * somun live — central de comandos (veja somun-central.h). Pedido 06, etapa 0 do mixer (02/12/2026).
 *
 * Como os avisos sabem "quem causou": o comando guarda a origem numa variável da linha (thread) e
 * muda o som; o OBS avisa a mudança na mesma linha, na hora (sinais "volume", "mute" e
 * "audio_monitoring" da fonte), e o aviso sai com aquela origem. Mudança feita por fora (o Modo OBS,
 * um atalho antigo) sai com origem "outro". Assim um aparelho não recebe de volta o próprio movimento.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-central.h"
#include "somun-som.h"
#include "somun-mixes.h"
#include "studio-window.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/platform.h>

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

/* ---------------------------------------------------------------- avisos */

struct Ouvinte {
	pl_aviso_cb cb;
	void *data;
};
std::mutex ouvintesMutex;
std::vector<Ouvinte> ouvintes;

thread_local const char *origemAtual = nullptr;
/* para o que o OBS avisa depois (troca de cena): a última origem, por um segundo */
std::string origemRecente;
uint64_t origemRecenteQuando = 0;

struct ComOrigem {
	const char *antes;
	explicit ComOrigem(const char *origem) : antes(origemAtual)
	{
		origemAtual = origem ? origem : PL_ORIGEM_OUTRO;
		origemRecente = origemAtual;
		origemRecenteQuando = os_gettime_ns();
	}
	~ComOrigem() { origemAtual = antes; }
};

const char *origemDoAviso(bool podeSerRecente)
{
	if (origemAtual) {
		return origemAtual;
	}
	if (podeSerRecente && !origemRecente.empty() && os_gettime_ns() - origemRecenteQuando < 1000000000ULL) {
		return origemRecente.c_str();
	}
	return PL_ORIGEM_OUTRO;
}

void avisar(const char *tipo, const char *id, const char *nome, float valor, bool ligado, const char *origem)
{
	pl_aviso aviso = {tipo, id ? id : "", nome ? nome : "", valor, ligado, origem ? origem : PL_ORIGEM_OUTRO};
	std::vector<Ouvinte> copia;
	{
		std::lock_guard<std::mutex> lock(ouvintesMutex);
		copia = ouvintes;
	}
	for (const Ouvinte &o : copia) {
		o.cb(&aviso, o.data);
	}
}

/* ---------------------------------------------------------------- fontes */

obs_source_t *acharFonte(const char *id)
{
	if (!id || !*id) {
		return nullptr;
	}
	obs_source_t *fonte = obs_get_source_by_uuid(id);
	if (!fonte) {
		fonte = obs_get_source_by_name(id);
	}
	/* os canais da placa são fontes privadas (somun-som.cpp): procura nos canais globais */
	for (int ch = 1; !fonte && ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *g = obs_get_output_source(ch);
		if (g && (strcmp(obs_source_get_uuid(g), id) == 0 || strcmp(obs_source_get_name(g), id) == 0)) {
			fonte = g;
		} else {
			obs_source_release(g);
		}
	}
	return fonte;
}

/* posição do fader (0..1) <-> volume, pela mesma curva do mixer do OBS (obs-audio-controls.c,
 * OBS_FADER_LOG). Conta direta: criar um obs_fader dentro do aviso de volume da fonte podia travar. */
const float LOG_OFFSET_DB = 6.0f;
const float LOG_RANGE_DB = 96.0f;
const float LOG_OFFSET_VAL = -0.77815125038364363f;
const float LOG_RANGE_VAL = -2.00860017176191756f;

float posicaoDeMul(float mul)
{
	float db = obs_mul_to_db(mul);
	if (db >= 0.0f) {
		return 1.0f;
	}
	if (!std::isfinite(db) || db <= -96.0f) {
		return 0.0f;
	}
	return (-log10f(-db + LOG_OFFSET_DB) - LOG_RANGE_VAL) / (LOG_OFFSET_VAL - LOG_RANGE_VAL);
}

float posicaoDe(obs_source_t *fonte)
{
	return posicaoDeMul(obs_source_get_volume(fonte));
}

float mulDePosicao(float posicao)
{
	posicao = std::clamp(posicao, 0.0f, 1.0f);
	if (posicao >= 1.0f) {
		return 1.0f;
	}
	if (posicao <= 0.0f) {
		return 0.0f;
	}
	float db = -(LOG_RANGE_DB + LOG_OFFSET_DB) * powf((LOG_RANGE_DB + LOG_OFFSET_DB) / LOG_OFFSET_DB, -posicao) +
		   LOG_OFFSET_DB;
	return obs_db_to_mul(db);
}

void mudarPosicao(obs_source_t *fonte, float posicao)
{
	obs_source_set_volume(fonte, mulDePosicao(posicao));
}

/* 05/12, pedido 07: o master Mesa não é uma fonte; tem id fixo próprio */
bool ehMesa(const char *id)
{
	return id && strcmp(id, PL_MESA_ID) == 0;
}

const char *nomeDaMesa()
{
	return obs_module_text("Som.Mesa");
}

/* 05/12, pedido 07 etapa 2: um grupo também não é uma fonte ("somun:grupo:N") */
bool ehGrupo(const char *id, PlGrupo &g)
{
	return pl_mix_eh_grupo(id) && pl_mix_grupo_achar(id, g);
}

/* ---------------------------------------------------------------- canais */

struct Canal {
	std::string id;
	std::string nome;
	obs_weak_source_t *fonte = nullptr;
};
std::mutex canaisMutex;
std::vector<Canal> canais;

void sinalVolume(void *data, calldata_t *cd);
void sinalMudo(void *data, calldata_t *cd);
void sinalOuvir(void *data, calldata_t *cd);

void ligarSinais(obs_source_t *fonte, bool ligar)
{
	signal_handler_t *sh = obs_source_get_signal_handler(fonte);
	if (!sh) {
		return;
	}
	if (ligar) {
		signal_handler_connect(sh, "volume", sinalVolume, nullptr);
		signal_handler_connect(sh, "mute", sinalMudo, nullptr);
		signal_handler_connect(sh, "audio_monitoring", sinalOuvir, nullptr);
	} else {
		signal_handler_disconnect(sh, "volume", sinalVolume, nullptr);
		signal_handler_disconnect(sh, "mute", sinalMudo, nullptr);
		signal_handler_disconnect(sh, "audio_monitoring", sinalOuvir, nullptr);
	}
}

/* 05/12, pedido 07: a lista de canais é o master Mesa (primeiro, fora daqui), os canais físicos (os da
 * janela Som) e os do bloco Programa (som do computador e o que está na prévia ou no ar). */
std::vector<obs_source_t *> listaAtual()
{
	std::vector<obs_source_t *> lista = pl_mix_lista_fisicos();
	for (obs_source_t *f : pl_mix_lista_programa()) {
		if (std::find(lista.begin(), lista.end(), f) == lista.end()) {
			lista.push_back(f);
		} else {
			obs_source_release(f);
		}
	}
	return lista;
}

void canaisMudaram();

void atualizarCanais()
{
	std::vector<obs_source_t *> lista = listaAtual();
	/* canais[0] é sempre o master Mesa; depois os grupos (etapa 2), depois as fontes */
	std::vector<std::pair<std::string, std::string>> virtuais;
	virtuais.emplace_back(PL_MESA_ID, nomeDaMesa());
	for (const PlGrupo &g : pl_mix_grupos()) {
		virtuais.emplace_back(g.id, g.nome);
	}
	size_t nv = virtuais.size();
	bool mudou = false;
	{
		std::lock_guard<std::mutex> lock(canaisMutex);
		if (lista.size() + nv != canais.size()) {
			mudou = true;
		} else {
			for (size_t i = 0; i < nv && !mudou; i++) {
				mudou = canais[i].id != virtuais[i].first || canais[i].nome != virtuais[i].second;
			}
			for (size_t i = 0; i < lista.size() && !mudou; i++) {
				mudou = canais[i + nv].id != obs_source_get_uuid(lista[i]) ||
					canais[i + nv].nome != obs_source_get_name(lista[i]);
			}
		}
		if (mudou) {
			for (Canal &c : canais) {
				obs_source_t *f = obs_weak_source_get_source(c.fonte);
				if (f) {
					ligarSinais(f, false);
					obs_source_release(f);
				}
				obs_weak_source_release(c.fonte);
			}
			canais.clear();
			for (auto &v : virtuais) {
				Canal c;
				c.id = v.first;
				c.nome = v.second;
				canais.push_back(c);
			}
			for (obs_source_t *f : lista) {
				Canal c;
				c.id = obs_source_get_uuid(f);
				c.nome = obs_source_get_name(f);
				c.fonte = obs_source_get_weak_source(f);
				ligarSinais(f, true);
				canais.push_back(c);
			}
		}
	}
	for (obs_source_t *f : lista) {
		obs_source_release(f);
	}
	if (mudou) {
		canaisMudaram();
		avisar("canais", "", "", 0.0f, false, PL_ORIGEM_OUTRO);
	}
}

int indiceDoCanal(const char *id)
{
	std::lock_guard<std::mutex> lock(canaisMutex);
	for (size_t i = 0; i < canais.size(); i++) {
		if (canais[i].id == id) {
			return (int)i;
		}
	}
	return -1;
}

std::string idDoCanal(int i)
{
	std::lock_guard<std::mutex> lock(canaisMutex);
	return i >= 0 && i < (int)canais.size() ? canais[i].id : std::string();
}

/* ---------------------------------------------------------------- aparelhos */

const pl_perfil PERFIS[] = {
	/* a mesa do somun (futura) e a mesa falsa de teste usam o mesmo perfil */
	{"somun 4F", 4, 4, true, true},
};

struct Aparelho {
	bool ligado = false;
	const pl_perfil *perfil = nullptr;
	std::string origem; /* "aparelho:N" */
	int camada = 0;
	std::vector<bool> pegou;
	std::vector<float> ultimo;
};
std::mutex aparelhosMutex;
std::vector<Aparelho> aparelhos;

int camadasDe(const Aparelho &a, size_t totalCanais)
{
	int f = a.perfil ? a.perfil->faders : 1;
	return std::max(1, (int)((totalCanais + f - 1) / f));
}

void soltarFaders(Aparelho &a)
{
	std::fill(a.pegou.begin(), a.pegou.end(), false);
}

void canaisMudaram()
{
	size_t total = pl_central_canais_total();
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	for (Aparelho &a : aparelhos) {
		if (!a.ligado) {
			continue;
		}
		a.camada = std::min(a.camada, camadasDe(a, total) - 1);
		soltarFaders(a);
	}
}

/* o volume de um canal mudou por outro caminho: o fader que estava nele não confere mais */
void volumeMudouPorFora(const std::string &id, const char *origem)
{
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	for (size_t n = 0; n < aparelhos.size(); n++) {
		Aparelho &a = aparelhos[n];
		if (!a.ligado || a.origem == (origem ? origem : "")) {
			continue;
		}
		for (int f = 0; f < a.perfil->faders; f++) {
			int i = a.camada * a.perfil->faders + f;
			if (idDoCanal(i) == id) {
				a.pegou[f] = false;
			}
		}
	}
}

/* ---------------------------------------------------------------- sinais do OBS */

void sinalVolume(void *, calldata_t *cd)
{
	obs_source_t *fonte = (obs_source_t *)calldata_ptr(cd, "source");
	if (!fonte) {
		return;
	}
	const char *origem = origemDoAviso(false);
	std::string id = obs_source_get_uuid(fonte);
	volumeMudouPorFora(id, origem);
	avisar("volume", id.c_str(), obs_source_get_name(fonte), posicaoDe(fonte), false, origem);
}

void sinalMudo(void *, calldata_t *cd)
{
	obs_source_t *fonte = (obs_source_t *)calldata_ptr(cd, "source");
	if (fonte) {
		avisar("mudo", obs_source_get_uuid(fonte), obs_source_get_name(fonte), 0.0f, calldata_bool(cd, "muted"),
		       origemDoAviso(false));
	}
}

void sinalOuvir(void *, calldata_t *cd)
{
	obs_source_t *fonte = (obs_source_t *)calldata_ptr(cd, "source");
	if (fonte) {
		avisar("ouvir", obs_source_get_uuid(fonte), obs_source_get_name(fonte), 0.0f,
		       obs_source_get_monitoring_enabled(fonte), origemDoAviso(false));
	}
}

void eventoDoFrontend(enum obs_frontend_event evento, void *)
{
	if (evento == OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED || evento == OBS_FRONTEND_EVENT_SCENE_CHANGED) {
		bool previa = evento == OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED;
		obs_source_t *cena = previa ? obs_frontend_get_current_preview_scene()
					    : obs_frontend_get_current_scene();
		if (cena) {
			avisar(previa ? "previa" : "ar", obs_source_get_uuid(cena), obs_source_get_name(cena), 0.0f,
			       true, origemDoAviso(true));
			obs_source_release(cena);
		}
	} else if (evento == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED) {
		atualizarCanais();
	}
}

QPointer<QTimer> relogio;

} // namespace

/* =============================================================== comandos */

bool pl_central_volume(const char *canal, float posicao, const char *origem)
{
	if (ehMesa(canal)) {
		ComOrigem com(origem);
		pl_mix_mesa_set(mulDePosicao(posicao));
		volumeMudouPorFora(PL_MESA_ID, origemAtual);
		avisar("volume", PL_MESA_ID, nomeDaMesa(), posicaoDeMul(pl_mix_mesa()), false, origemAtual);
		return true;
	}
	PlGrupo g;
	if (ehGrupo(canal, g)) {
		ComOrigem com(origem);
		pl_mix_grupo_vol_set(canal, mulDePosicao(posicao));
		volumeMudouPorFora(g.id, origemAtual);
		avisar("volume", g.id.c_str(), g.nome.c_str(), posicaoDeMul(mulDePosicao(posicao)), false, origemAtual);
		return true;
	}
	obs_source_t *fonte = acharFonte(canal);
	if (!fonte) {
		return false;
	}
	ComOrigem com(origem);
	mudarPosicao(fonte, posicao);
	obs_source_release(fonte);
	return true;
}

bool pl_central_mudo(const char *canal, bool mudo, const char *origem)
{
	if (ehMesa(canal)) {
		ComOrigem com(origem);
		/* 09/12, pedido 08: com vídeo no ar, calar/abrir mexe só enquanto ele está no ar (o mudo guardado
		 * da Mesa fica como estava) */
		if (pl_mix_mesa_video_no_ar()) {
			if (!mudo && pl_mix_mesa_muda()) {
				pl_mix_mesa_muda_set(false);
			}
			pl_mix_mesa_liberar_video(!mudo);
		} else {
			pl_mix_mesa_muda_set(mudo);
		}
		avisar("mudo", PL_MESA_ID, nomeDaMesa(), 0.0f, mudo, origemAtual);
		return true;
	}
	PlGrupo g;
	if (ehGrupo(canal, g)) {
		ComOrigem com(origem);
		pl_mix_grupo_muda_set(canal, mudo);
		avisar("mudo", g.id.c_str(), g.nome.c_str(), 0.0f, mudo, origemAtual);
		return true;
	}
	obs_source_t *fonte = acharFonte(canal);
	if (!fonte) {
		return false;
	}
	ComOrigem com(origem);
	obs_source_set_muted(fonte, mudo);
	obs_source_release(fonte);
	return true;
}

bool pl_central_alternar_mudo(const char *canal, const char *origem)
{
	if (ehMesa(canal)) {
		return pl_central_mudo(canal, !pl_central_esta_mudo(canal), origem);
	}
	PlGrupo g;
	if (ehGrupo(canal, g)) {
		return pl_central_mudo(canal, !g.muda, origem);
	}
	obs_source_t *fonte = acharFonte(canal);
	if (!fonte) {
		return false;
	}
	ComOrigem com(origem);
	obs_source_set_muted(fonte, !obs_source_muted(fonte));
	obs_source_release(fonte);
	return true;
}

bool pl_central_ouvir(const char *canal, bool ouvir, const char *origem)
{
	if (ehMesa(canal)) {
		/* ouvir a Mesa = ouvir todos os canais físicos */
		for (obs_source_t *f : pl_mix_lista_fisicos()) {
			pl_central_ouvir(obs_source_get_uuid(f), ouvir, origem);
			obs_source_release(f);
		}
		return true;
	}
	PlGrupo g;
	if (ehGrupo(canal, g)) {
		/* ouvir o grupo = ouvir os canais dele */
		for (const std::string &c : g.canais) {
			pl_central_ouvir(c.c_str(), ouvir, origem);
		}
		return true;
	}
	obs_source_t *fonte = acharFonte(canal);
	if (!fonte) {
		return false;
	}
	ComOrigem com(origem);
	/* ligado = ouvir e continuar na live (nunca "só ouvir", que tiraria o som da transmissão) */
	obs_source_set_monitoring_enabled(fonte, ouvir);
	obs_source_release(fonte);
	return true;
}

bool pl_central_previa(const char *entrada, const char *origem)
{
	obs_source_t *cena = acharFonte(entrada);
	if (!cena || !obs_scene_from_source(cena)) {
		obs_source_release(cena);
		return false;
	}
	ComOrigem com(origem);
	if (obs_frontend_preview_program_mode_active()) {
		obs_frontend_set_current_preview_scene(cena);
	} else {
		obs_frontend_set_current_scene(cena);
	}
	obs_source_release(cena);
	return true;
}

void pl_central_cortar(const char *origem)
{
	ComOrigem com(origem);
	pl_studio_cut();
	avisar("corte", "", "", 0.0f, true, origemAtual);
}

void pl_central_transicao(const char *origem)
{
	ComOrigem com(origem);
	pl_studio_transition();
	avisar("transicao", "", "", 0.0f, true, origemAtual);
}

float pl_central_posicao(const char *canal)
{
	if (ehMesa(canal)) {
		return posicaoDeMul(pl_mix_mesa());
	}
	PlGrupo g;
	if (ehGrupo(canal, g)) {
		return posicaoDeMul(g.vol);
	}
	obs_source_t *fonte = acharFonte(canal);
	if (!fonte) {
		return -1.0f;
	}
	float pos = posicaoDe(fonte);
	obs_source_release(fonte);
	return pos;
}

bool pl_central_esta_mudo(const char *canal)
{
	if (ehMesa(canal)) {
		return pl_mix_mesa_muda() || pl_mix_mesa_calada_video();
	}
	PlGrupo g;
	if (ehGrupo(canal, g)) {
		return g.muda;
	}
	obs_source_t *fonte = acharFonte(canal);
	bool mudo = fonte && obs_source_muted(fonte);
	obs_source_release(fonte);
	return mudo;
}

/* =============================================================== avisos */

void pl_central_escutar(pl_aviso_cb cb, void *data)
{
	std::lock_guard<std::mutex> lock(ouvintesMutex);
	ouvintes.push_back({cb, data});
}

void pl_central_parar_de_escutar(pl_aviso_cb cb, void *data)
{
	std::lock_guard<std::mutex> lock(ouvintesMutex);
	ouvintes.erase(std::remove_if(ouvintes.begin(), ouvintes.end(),
				      [&](const Ouvinte &o) { return o.cb == cb && o.data == data; }),
		       ouvintes.end());
}

/* =============================================================== canais */

size_t pl_central_canais_total(void)
{
	std::lock_guard<std::mutex> lock(canaisMutex);
	return canais.size();
}

bool pl_central_canal(size_t i, char *id, size_t id_tam, char *nome, size_t nome_tam)
{
	std::lock_guard<std::mutex> lock(canaisMutex);
	if (i >= canais.size()) {
		return false;
	}
	if (id && id_tam) {
		snprintf(id, id_tam, "%s", canais[i].id.c_str());
	}
	if (nome && nome_tam) {
		snprintf(nome, nome_tam, "%s", canais[i].nome.c_str());
	}
	return true;
}

/* =============================================================== aparelhos */

const struct pl_perfil *pl_central_reconhecer(const char *nome_do_aparelho)
{
	if (!nome_do_aparelho) {
		return nullptr;
	}
	for (const pl_perfil &p : PERFIS) {
		if (strncmp(nome_do_aparelho, p.nome, strlen(p.nome)) == 0) {
			return &p;
		}
	}
	return nullptr;
}

int pl_central_aparelho_ligar(const char *nome_do_aparelho)
{
	const pl_perfil *perfil = pl_central_reconhecer(nome_do_aparelho);
	if (!perfil) {
		blog(LOG_INFO, "[somun central] aparelho desconhecido ignorado: %s",
		     nome_do_aparelho ? nome_do_aparelho : "");
		return -1;
	}
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	int n = (int)aparelhos.size();
	for (int i = 0; i < (int)aparelhos.size(); i++) {
		if (!aparelhos[i].ligado) {
			n = i;
			break;
		}
	}
	if (n == (int)aparelhos.size()) {
		aparelhos.emplace_back();
	}
	Aparelho &a = aparelhos[n];
	a.ligado = true;
	a.perfil = perfil;
	a.origem = "aparelho:" + std::to_string(n);
	a.camada = 0;
	a.pegou.assign(perfil->faders, false);
	a.ultimo.assign(perfil->faders, -1.0f);
	blog(LOG_INFO, "[somun central] aparelho ligado: %s (%s)", nome_do_aparelho, perfil->nome);
	return n;
}

void pl_central_aparelho_desligar(int aparelho)
{
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	if (aparelho >= 0 && aparelho < (int)aparelhos.size()) {
		aparelhos[aparelho].ligado = false;
	}
}

static Aparelho *aparelhoLigado(int n)
{
	return n >= 0 && n < (int)aparelhos.size() && aparelhos[n].ligado ? &aparelhos[n] : nullptr;
}

int pl_central_camadas_total(int aparelho)
{
	size_t total = pl_central_canais_total();
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	Aparelho *a = aparelhoLigado(aparelho);
	return a ? camadasDe(*a, total) : 0;
}

int pl_central_camada(int aparelho)
{
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	Aparelho *a = aparelhoLigado(aparelho);
	return a ? a->camada : 0;
}

void pl_central_camada_mudar(int aparelho, int passo)
{
	size_t total = pl_central_canais_total();
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	Aparelho *a = aparelhoLigado(aparelho);
	if (!a) {
		return;
	}
	int camadas = camadasDe(*a, total);
	a->camada = ((a->camada + passo) % camadas + camadas) % camadas;
	soltarFaders(*a);
}

int pl_central_canal_no_fader(int aparelho, int fader)
{
	size_t total = pl_central_canais_total();
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	Aparelho *a = aparelhoLigado(aparelho);
	if (!a || fader < 0 || fader >= a->perfil->faders) {
		return -1;
	}
	int i = a->camada * a->perfil->faders + fader;
	return i < (int)total ? i : -1;
}

int pl_central_aparelho_fader(int aparelho, int fader, float valor)
{
	int i = pl_central_canal_no_fader(aparelho, fader);
	if (i < 0) {
		return 0;
	}
	std::string id = idDoCanal(i);
	float atual = pl_central_posicao(id.c_str());
	std::string origem;
	bool mandar = false;
	int seta = 0;
	{
		std::lock_guard<std::mutex> lock(aparelhosMutex);
		Aparelho *a = aparelhoLigado(aparelho);
		if (!a) {
			return 0;
		}
		float antes = a->ultimo[fader];
		a->ultimo[fader] = valor;
		if (!a->pegou[fader]) {
			bool passou = antes >= 0.0f && (antes - atual) * (valor - atual) <= 0.0f;
			if (passou || std::fabs(valor - atual) < 0.02f) {
				a->pegou[fader] = true;
			}
		}
		if (a->pegou[fader]) {
			mandar = true;
			origem = a->origem;
		} else {
			seta = valor < atual ? 1 : -1;
		}
	}
	if (mandar) {
		pl_central_volume(id.c_str(), valor, origem.c_str());
	}
	return seta;
}

int pl_central_aparelho_seta(int aparelho, int fader)
{
	int i = pl_central_canal_no_fader(aparelho, fader);
	if (i < 0) {
		return 0;
	}
	float atual = pl_central_posicao(idDoCanal(i).c_str());
	std::lock_guard<std::mutex> lock(aparelhosMutex);
	Aparelho *a = aparelhoLigado(aparelho);
	if (!a || a->pegou[fader] || a->ultimo[fader] < 0.0f) {
		return 0;
	}
	return a->ultimo[fader] < atual ? 1 : -1;
}

void pl_central_aparelho_botao_mudo(int aparelho, int fader)
{
	int i = pl_central_canal_no_fader(aparelho, fader);
	if (i < 0) {
		return;
	}
	std::string origem;
	{
		std::lock_guard<std::mutex> lock(aparelhosMutex);
		Aparelho *a = aparelhoLigado(aparelho);
		if (!a) {
			return;
		}
		origem = a->origem;
	}
	pl_central_alternar_mudo(idDoCanal(i).c_str(), origem.c_str());
}

/* =============================================================== ligar e desligar */

void pl_central_load(void)
{
	obs_frontend_add_event_callback(eventoDoFrontend, nullptr);
	relogio = new QTimer();
	relogio->setInterval(500);
	QObject::connect(relogio, &QTimer::timeout, []() { atualizarCanais(); });
	relogio->start();
}

void pl_central_unload(void)
{
	obs_frontend_remove_event_callback(eventoDoFrontend, nullptr);
	if (relogio) {
		relogio->stop();
		delete relogio.data();
	}
	std::lock_guard<std::mutex> lock(canaisMutex);
	for (Canal &c : canais) {
		obs_source_t *f = obs_weak_source_get_source(c.fonte);
		if (f) {
			ligarSinais(f, false);
			obs_source_release(f);
		}
		obs_weak_source_release(c.fonte);
	}
	canais.clear();
}
