/*
 * somun live — as duas misturas da janela Som (veja somun-mixes.h). Pedido 05, etapa 3 (03/12/2026).
 *
 * Transmissão: volume geral de todas as faixas (audio_output_set_mix_volume, nosso no libobs) e o pico da
 * faixa 1. Fone: volume geral do monitoramento (obs_set_monitoring_master_volume) e o pico da mistura do
 * fone (obs_monitoring_mix_connect). Pela placa: a saída "asio_output" (criada pelo asio-output-ui) recebe a
 * mistura do fone nas saídas escolhidas, e o Windows deixa de tocar o fone (id "somun_sem_fone").
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-mixes.h"
#include "somun-som.h"
#include "phone-source.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>
#include <media-io/audio-io.h>
#include <util/platform.h>

#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

const char *const ARQUIVO = "somun-mixes.json";
/* a mistura do fone no asio_output: faixa MAX_AUDIO_MIXES (codificada como 1 << (faixa + 4) + canal) */
const long long ROTA_FONE = 1LL << (MAX_AUDIO_MIXES + 4);
const int SAIDAS_MAX = 32;

float transmissao = 1.0f;
float fone = 1.0f;
bool pelaPlaca = false;
std::string placaDriver;
int placaPar = 0;
std::string windowsNome;
std::string windowsId;
bool carregado = false;
/* 05/12, pedido 07: o master Mesa */
float mesa = 1.0f;
bool mesaMuda = false;
QTimer *relogioMesa = nullptr;

std::atomic<float> picoTransmissao{-60.0f};
std::atomic<float> picoFone{-60.0f};

std::string caminho()
{
	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}
	char *p = obs_module_config_path(ARQUIVO);
	std::string s = p ? p : "";
	bfree(p);
	return s;
}

void salvar()
{
	if (!carregado) {
		return;
	}
	obs_data_t *d = obs_data_create();
	obs_data_set_double(d, "transmissao", transmissao);
	obs_data_set_double(d, "fone", fone);
	obs_data_set_bool(d, "pela_placa", pelaPlaca);
	obs_data_set_string(d, "placa", placaDriver.c_str());
	obs_data_set_int(d, "par", placaPar);
	obs_data_set_string(d, "windows_nome", windowsNome.c_str());
	obs_data_set_string(d, "windows_id", windowsId.c_str());
	obs_data_set_double(d, "mesa", mesa);
	obs_data_set_bool(d, "mesa_muda", mesaMuda);
	obs_data_save_json_safe(d, caminho().c_str(), "tmp", "bak");
	obs_data_release(d);
}

float picoEmDb(const struct audio_data *a, size_t canais)
{
	float pico = 0.0f;
	for (size_t c = 0; c < canais && c < MAX_AV_PLANES; c++) {
		const float *s = (const float *)a->data[c];
		if (!s) {
			continue;
		}
		for (uint32_t i = 0; i < a->frames; i++) {
			float v = std::fabs(s[i]);
			pico = v > pico ? v : pico;
		}
	}
	return pico > 0.0f ? 20.0f * std::log10(pico) : -60.0f;
}

/* guarda o maior pico até a tela ler (a tela zera ao ler) */
void guardarPico(std::atomic<float> &onde, float db)
{
	float antes = onde.load();
	while (db > antes && !onde.compare_exchange_weak(antes, db)) {
	}
}

void ouvirTransmissao(void *, size_t, struct audio_data *a)
{
	guardarPico(picoTransmissao, picoEmDb(a, audio_output_get_channels(obs_get_audio())));
}

void ouvirFone(void *, struct audio_data *a)
{
	struct obs_audio_info info = {};
	size_t canais = obs_get_audio_info(&info) ? get_audio_channels(info.speakers) : 2;
	guardarPico(picoFone, picoEmDb(a, canais));
}

/* ---- a saída ASIO (uma só no programa, criada pelo asio-output-ui) ---- */

obs_output_t *saidaAsio()
{
	return obs_get_output_by_name("asio_output");
}

bool pararEsperar(obs_output_t *o)
{
	if (!obs_output_active(o)) {
		return true;
	}
	obs_output_stop(o);
	for (int i = 0; i < 300; i++) {
		if (!obs_output_active(o)) {
			return true;
		}
		os_sleep_ms(10);
	}
	return !obs_output_active(o);
}

/* liga o fone na placa (ou desliga, com driver vazio) */
bool aplicarPlaca(const std::string &driver, int par)
{
	obs_output_t *o = saidaAsio();
	if (!o) {
		blog(LOG_WARNING, "[somun mixes] sem a saída asio_output");
		return false;
	}
	bool ok = pararEsperar(o);
	obs_data_t *s = obs_output_get_settings(o);
	obs_data_set_string(s, "device_name", driver.c_str());
	for (int i = 0; i < SAIDAS_MAX; i++) {
		char key[32];
		snprintf(key, sizeof(key), "device_ch%d", i);
		long long rota = -1;
		if (!driver.empty() && i == par * 2) {
			rota = ROTA_FONE + 0;
		} else if (!driver.empty() && i == par * 2 + 1) {
			rota = ROTA_FONE + 1;
		}
		obs_data_set_int(s, key, rota);
	}
	obs_output_update(o, s);
	obs_data_release(s);
	if (ok && !driver.empty()) {
		ok = obs_output_start(o);
	}
	obs_output_release(o);
	blog(LOG_INFO, "[somun mixes] fone pela placa: %s (par %d) %s", driver.c_str(), par, ok ? "ok" : "falhou");
	return ok;
}

struct Atraso {
	bool ok = false;
	long long entrada = 0;
	long long saida = 0;
	long long buffer = 0;
	double taxa = 0.0;
	long long saidas = 0;
};

Atraso perguntarPlaca(const std::string &driver)
{
	Atraso a;
	if (driver.empty()) {
		return a;
	}
	calldata_t cd = {};
	calldata_set_string(&cd, "device", driver.c_str());
	if (proc_handler_call(obs_get_proc_handler(), "somun_asio_atraso", &cd)) {
		a.ok = calldata_bool(&cd, "ok");
		a.entrada = calldata_int(&cd, "entrada");
		a.saida = calldata_int(&cd, "saida");
		a.buffer = calldata_int(&cd, "buffer");
		a.taxa = calldata_float(&cd, "taxa");
		a.saidas = calldata_int(&cd, "saidas");
	}
	calldata_free(&cd);
	return a;
}

void aplicarTudo()
{
	pl_mix_transmissao_set(transmissao);
	pl_mix_fone_set(fone);
	if (pelaPlaca && !placaDriver.empty()) {
		obs_set_audio_monitoring_device("somun", PL_FONE_SEM_WINDOWS);
		if (!aplicarPlaca(placaDriver, placaPar)) {
			/* a placa pode ainda estar abrindo: tenta de novo daqui a pouco */
			QTimer::singleShot(4000, static_cast<QWidget *>(obs_frontend_get_main_window()),
					   []() { aplicarPlaca(placaDriver, placaPar); });
		}
	} else if (!windowsId.empty()) {
		obs_set_audio_monitoring_device(windowsNome.c_str(), windowsId.c_str());
	}
}

/* 05/12: o master Mesa multiplica cada som físico (bus_volume, nosso no libobs); o resto fica em 1 */
void aplicarMesa()
{
	struct Estado {
		float mul;
		std::vector<obs_source_t *> globais;
	} estado;
	estado.mul = mesaMuda ? 0.0f : mesa;
	for (int ch = 1; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *f = obs_get_output_source(ch);
		if (f) {
			obs_source_set_bus_volume(f, pl_mix_eh_fisico(f, true) ? estado.mul : 1.0f);
			estado.globais.push_back(f);
		}
	}
	/* os outros sons (os globais também aparecem aqui: esses já foram) */
	obs_enum_sources(
		[](void *data, obs_source_t *f) {
			auto *e = static_cast<Estado *>(data);
			if ((obs_source_get_output_flags(f) & OBS_SOURCE_AUDIO) &&
			    std::find(e->globais.begin(), e->globais.end(), f) == e->globais.end()) {
				obs_source_set_bus_volume(f, pl_mix_eh_fisico(f, false) ? e->mul : 1.0f);
			}
			return true;
		},
		&estado);
	for (obs_source_t *f : estado.globais) {
		obs_source_release(f);
	}
}

void carregar()
{
	carregado = true;
	obs_data_t *d = obs_data_create_from_json_file_safe(caminho().c_str(), "bak");
	if (d) {
		obs_data_set_default_double(d, "transmissao", 1.0);
		obs_data_set_default_double(d, "fone", 1.0);
		transmissao = (float)obs_data_get_double(d, "transmissao");
		fone = (float)obs_data_get_double(d, "fone");
		pelaPlaca = obs_data_get_bool(d, "pela_placa");
		placaDriver = obs_data_get_string(d, "placa");
		placaPar = (int)obs_data_get_int(d, "par");
		windowsNome = obs_data_get_string(d, "windows_nome");
		windowsId = obs_data_get_string(d, "windows_id");
		obs_data_set_default_double(d, "mesa", 1.0);
		mesa = (float)obs_data_get_double(d, "mesa");
		mesaMuda = obs_data_get_bool(d, "mesa_muda");
		obs_data_release(d);
	}
	/* depois das placas (somun-som) e do asio-output-ui, que também abrem no fim do carregamento */
	QTimer::singleShot(2500, static_cast<QWidget *>(obs_frontend_get_main_window()), []() { aplicarTudo(); });
}

void evento(enum obs_frontend_event e, void *)
{
	if (e == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		audio_output_connect(obs_get_audio(), 0, nullptr, ouvirTransmissao, nullptr);
		obs_monitoring_mix_connect(ouvirFone, nullptr);
		carregar();
		/* sons novos (um celular que entrou, uma placa ligada) também pegam o master */
		relogioMesa = new QTimer(static_cast<QWidget *>(obs_frontend_get_main_window()));
		relogioMesa->setInterval(250);
		QObject::connect(relogioMesa, &QTimer::timeout, []() { aplicarMesa(); });
		relogioMesa->start();
		aplicarMesa();
	} else if (e == OBS_FRONTEND_EVENT_EXIT) {
		salvar();
		if (relogioMesa) {
			relogioMesa->stop();
		}
		audio_output_disconnect(obs_get_audio(), 0, ouvirTransmissao, nullptr);
		obs_monitoring_mix_disconnect(ouvirFone, nullptr);
	}
}

} // namespace

void pl_mix_load(void)
{
	obs_frontend_add_event_callback(evento, nullptr);
}

void pl_mix_unload(void)
{
	obs_frontend_remove_event_callback(evento, nullptr);
}

float pl_mix_transmissao(void)
{
	return transmissao;
}

void pl_mix_transmissao_set(float mul)
{
	transmissao = mul < 0.0f ? 0.0f : mul;
	for (size_t i = 0; i < MAX_AUDIO_MIXES; i++) {
		audio_output_set_mix_volume(obs_get_audio(), i, transmissao);
	}
	salvar();
}

float pl_mix_fone(void)
{
	return fone;
}

void pl_mix_fone_set(float mul)
{
	fone = mul < 0.0f ? 0.0f : mul;
	obs_set_monitoring_master_volume(fone);
	salvar();
}

float pl_mix_pico_transmissao(void)
{
	return picoTransmissao.exchange(-60.0f);
}

float pl_mix_pico_fone(void)
{
	return picoFone.exchange(-60.0f);
}

bool pl_mix_fone_pela_placa(void)
{
	return pelaPlaca;
}

void pl_mix_fone_saida_windows(const char *nome, const char *id)
{
	if (!id || !*id) {
		return;
	}
	if (pelaPlaca) {
		aplicarPlaca("", 0); /* solta a placa */
	}
	pelaPlaca = false;
	windowsNome = nome ? nome : "";
	windowsId = id;
	obs_set_audio_monitoring_device(windowsNome.c_str(), windowsId.c_str());
	salvar();
}

bool pl_mix_fone_saida_placa(const char *driver, int par)
{
	if (!driver || !*driver) {
		return false;
	}
	if (!pelaPlaca) {
		const char *nome = nullptr;
		const char *id = nullptr;
		obs_get_audio_monitoring_device(&nome, &id);
		if (id && *id && strcmp(id, PL_FONE_SEM_WINDOWS) != 0) {
			windowsNome = nome ? nome : "";
			windowsId = id;
		}
	}
	bool ok = aplicarPlaca(driver, par);
	if (!ok) {
		/* volta para o Windows, para ninguém ficar sem fone */
		aplicarPlaca("", 0);
		if (!windowsId.empty()) {
			obs_set_audio_monitoring_device(windowsNome.c_str(), windowsId.c_str());
		}
		pelaPlaca = false;
		salvar();
		return false;
	}
	pelaPlaca = true;
	placaDriver = driver;
	placaPar = par;
	obs_set_audio_monitoring_device("somun", PL_FONE_SEM_WINDOWS);
	salvar();
	return true;
}

int pl_mix_placa_saidas(const char *driver)
{
	Atraso a = perguntarPlaca(driver ? driver : "");
	return a.ok ? (int)a.saidas : 0;
}

void pl_mix_fone_saida_texto(char *texto, size_t tam)
{
	if (pelaPlaca) {
		char curto[128];
		pl_som_nome_curto(placaDriver.c_str(), curto, sizeof(curto));
		snprintf(texto, tam, "%s · %s %d/%d", curto, obs_module_text("Som.Mix.Outputs"), placaPar * 2 + 1,
			 placaPar * 2 + 2);
		return;
	}
	const char *nome = nullptr;
	const char *id = nullptr;
	obs_get_audio_monitoring_device(&nome, &id);
	snprintf(texto, tam, "%s", nome ? nome : "");
}

int pl_mix_atraso_fone_ms(void)
{
	if (!pelaPlaca) {
		return -1;
	}
	Atraso a = perguntarPlaca(placaDriver);
	if (!a.ok || a.taxa <= 0.0) {
		return -1;
	}
	/* entrada + saída da placa + um buffer na fila da saída + um bloco da mistura do fone (256) */
	double amostras = (double)(a.entrada + a.saida + a.buffer + 256);
	return (int)std::lround(1000.0 * amostras / a.taxa);
}

bool pl_mix_fone_preso(void)
{
	return !pelaPlaca && obs_audio_monitoring_device_busy();
}

/* ---- 05/12, pedido 07: master Mesa e bloco Programa ---- */

float pl_mix_mesa(void)
{
	return mesa;
}

void pl_mix_mesa_set(float mul)
{
	mesa = mul < 0.0f ? 0.0f : mul;
	aplicarMesa();
	salvar();
}

bool pl_mix_mesa_muda(void)
{
	return mesaMuda;
}

void pl_mix_mesa_muda_set(bool muda)
{
	mesaMuda = muda;
	aplicarMesa();
	salvar();
}

bool pl_mix_eh_computador(struct obs_source *fonte)
{
	const char *id = fonte ? obs_source_get_unversioned_id(fonte) : nullptr;
	return id && (strcmp(id, "wasapi_output_capture") == 0 || strcmp(id, "coreaudio_output_capture") == 0 ||
		      strcmp(id, "pulse_output_capture") == 0);
}

bool pl_mix_eh_fisico(struct obs_source *fonte, bool global)
{
	if (!fonte) {
		return false;
	}
	if (global) {
		return !pl_mix_eh_computador(fonte);
	}
	const char *id = obs_source_get_unversioned_id(fonte);
	return id && strcmp(id, PL_PHONE_SOURCE_ID) == 0;
}

std::vector<obs_source_t *> pl_mix_lista_fisicos(void)
{
	std::vector<obs_source_t *> lista;
	for (int ch = 1; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *f = obs_get_output_source(ch);
		if (f && obs_source_audio_active(f) && pl_mix_eh_fisico(f, true)) {
			lista.push_back(f);
		} else {
			obs_source_release(f);
		}
	}
	/* celulares: com som e no ar */
	obs_enum_sources(
		[](void *data, obs_source_t *f) {
			auto *l = static_cast<std::vector<obs_source_t *> *>(data);
			if ((obs_source_get_output_flags(f) & OBS_SOURCE_AUDIO) && obs_source_audio_active(f) &&
			    obs_source_active(f) && pl_mix_eh_fisico(f, false) &&
			    std::find(l->begin(), l->end(), f) == l->end()) {
				obs_source_t *ref = obs_source_get_ref(f);
				if (ref) {
					l->push_back(ref);
				}
			}
			return true;
		},
		&lista);
	return lista;
}

namespace {
void juntarDaCena(obs_source_t *cena, std::vector<obs_source_t *> &lista)
{
	if (!cena) {
		return;
	}
	obs_source_enum_active_tree(
		cena,
		[](obs_source_t *, obs_source_t *f, void *data) {
			auto *l = static_cast<std::vector<obs_source_t *> *>(data);
			if ((obs_source_get_output_flags(f) & OBS_SOURCE_AUDIO) && obs_source_audio_active(f) &&
			    !pl_mix_eh_fisico(f, false) && std::find(l->begin(), l->end(), f) == l->end()) {
				obs_source_t *ref = obs_source_get_ref(f);
				if (ref) {
					l->push_back(ref);
				}
			}
		},
		&lista);
}
} // namespace

std::vector<obs_source_t *> pl_mix_lista_programa(void)
{
	std::vector<obs_source_t *> lista;
	/* o som do computador: sempre à vista (decisão dela 04/12) */
	for (int ch = 1; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *f = obs_get_output_source(ch);
		if (f && pl_mix_eh_computador(f)) {
			lista.push_back(f);
		} else {
			obs_source_release(f);
		}
	}
	/* o que está no ar e o que está na prévia (sem modo estúdio a prévia é o próprio ar) */
	obs_source_t *ar = obs_frontend_get_current_scene();
	juntarDaCena(ar, lista);
	obs_source_release(ar);
	if (obs_frontend_preview_program_mode_active()) {
		obs_source_t *previa = obs_frontend_get_current_preview_scene();
		juntarDaCena(previa, lista);
		obs_source_release(previa);
	}
	return lista;
}
