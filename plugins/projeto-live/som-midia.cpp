/*
 * somun live (06/12, decisão dela): cada vídeo ou música lembra o volume que ficou da última vez.
 *
 * O volume é guardado por arquivo (o caminho do vídeo/música), em som-midia.json na pasta de configuração
 * do live. Quando uma fonte de mídia nasce ou troca de arquivo, volta ao volume que esse arquivo tinha;
 * quando a pessoa mexe no fader, o novo volume fica guardado. Vale para a fonte "Mídia" (ffmpeg_source)
 * com arquivo do computador.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "som-midia.h"
#include "somun-mixes.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <media-io/audio-io.h>
#include <util/platform.h>

#include <QString>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace {

const char *const ARQUIVO = "som-midia.json";
const char *const LEMBRADO = "somun_midia_arquivo"; /* nas configurações privadas: o arquivo da última vez */
const uint64_t INTERVALO_NS = 3000000000ULL;        /* grava no disco no máximo a cada 3 s */

std::mutex trava;
std::map<std::string, double> volumes;
bool sujo = false;
uint64_t ultimaGravacao = 0;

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

/* chamar com a trava */
void gravar()
{
	obs_data_t *d = obs_data_create();
	obs_data_t *v = obs_data_create();
	for (const auto &kv : volumes) {
		obs_data_set_double(v, kv.first.c_str(), kv.second);
	}
	obs_data_set_obj(d, "volumes", v);
	obs_data_save_json_safe(d, caminho().c_str(), "tmp", "bak");
	obs_data_release(v);
	obs_data_release(d);
	sujo = false;
	ultimaGravacao = os_gettime_ns();
}

void carregar()
{
	obs_data_t *d = obs_data_create_from_json_file_safe(caminho().c_str(), "bak");
	if (!d) {
		return;
	}
	obs_data_t *v = obs_data_get_obj(d, "volumes");
	std::lock_guard<std::mutex> lock(trava);
	for (obs_data_item_t *it = obs_data_first(v); it; obs_data_item_next(&it)) {
		volumes[obs_data_item_get_name(it)] = obs_data_item_get_double(it);
	}
	obs_data_release(v);
	obs_data_release(d);
}

bool ehMidia(obs_source_t *fonte)
{
	const char *id = fonte ? obs_source_get_unversioned_id(fonte) : nullptr;
	return id && strcmp(id, "ffmpeg_source") == 0;
}

/* ---- 09/12, pedido 08 etapa 1: vídeo no ar cala a Mesa; na prévia, só no fone ---------------------- */

/* vídeo ou música do computador (a fonte Mídia e a lista de reprodução do VLC) */
bool ehTocador(obs_source_t *fonte)
{
	const char *id = fonte ? obs_source_get_unversioned_id(fonte) : nullptr;
	return id && (strcmp(id, "ffmpeg_source") == 0 || strcmp(id, "vlc_source") == 0);
}

const uint64_t SOM_RECENTE_NS = 1000000000ULL; /* "tem som" = chegou som no último segundo */
const uint64_t SAIU_DO_AR_NS = 3000000000ULL;  /* acabou de sair do ar: não recomeça na prévia */

/* abaixo disso é silêncio (uns -50 dB): fundo em vídeo com trilha muda não cala a Mesa */
const float PICO_SOM = 0.003f;

struct Tocador {
	uint64_t ultimoSom = 0; /* quando chegou som pela última vez */
	bool temSom = false;    /* já tocou som de verdade (não só silêncio) desde que saiu do ar */
	uint64_t saiuDoAr = 0;  /* quando saiu do ar pela última vez */
	bool tocandoNaPrevia = false;
};
std::mutex travaTocadores;
std::map<obs_source_t *, Tocador> tocadores; /* sem referência: sai daqui no "destroy" da fonte */

/* chega som da mídia (thread do som): se estava calada, a Mesa precisa ser calada já (corte seco) */
void aoSom(void *, obs_source_t *fonte, const struct audio_data *dados, bool)
{
	uint64_t agora = os_gettime_ns();
	float pico = 0.0f;
	size_t canais = audio_output_get_channels(obs_get_audio());
	for (size_t ch = 0; dados && ch < canais && ch < MAX_AV_PLANES; ch++) {
		const float *a = reinterpret_cast<const float *>(dados->data[ch]);
		for (uint32_t i = 0; a && i < dados->frames; i++) {
			pico = std::max(pico, std::fabs(a[i]));
		}
	}
	bool comecou = false;
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		auto it = tocadores.find(fonte);
		if (it == tocadores.end()) {
			return;
		}
		Tocador &t = it->second;
		bool antes = t.temSom && agora - t.ultimoSom <= SOM_RECENTE_NS;
		t.ultimoSom = agora;
		if (pico > PICO_SOM) {
			t.temSom = true;
		}
		comecou = !antes && t.temSom;
	}
	if (comecou && obs_source_active(fonte)) {
		pl_mix_mesa_reaplicar();
	}
}

void aoDestruirTocador(void *, calldata_t *cd)
{
	obs_source_t *fonte = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	obs_source_remove_audio_capture_callback(fonte, aoSom, nullptr);
	std::lock_guard<std::mutex> lock(travaTocadores);
	tocadores.erase(fonte);
}

void aoSairDoAr(void *, calldata_t *cd)
{
	obs_source_t *fonte = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	if (!ehTocador(fonte)) {
		return;
	}
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		auto it = tocadores.find(fonte);
		if (it != tocadores.end()) {
			it->second.saiuDoAr = os_gettime_ns();
			it->second.temSom = false;
		}
	}
	pl_mix_mesa_reaplicar(); /* a Mesa volta na hora */
}

void aoEntrarNoAr(void *, calldata_t *cd)
{
	obs_source_t *fonte = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	if (!ehTocador(fonte)) {
		return;
	}
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		auto it = tocadores.find(fonte);
		if (it != tocadores.end()) {
			it->second.tocandoNaPrevia = false; /* agora é do ar */
		}
	}
	pl_mix_mesa_reaplicar(); /* se já tinha som (tocou na prévia), a Mesa cala já */
}

void ligarTocador(obs_source_t *fonte)
{
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		if (tocadores.count(fonte)) {
			return;
		}
		tocadores[fonte] = Tocador();
	}
	signal_handler_connect(obs_source_get_signal_handler(fonte), "destroy", aoDestruirTocador, nullptr);
	obs_source_add_audio_capture_callback(fonte, aoSom, nullptr);
}

/* os tocadores visíveis numa cena (entra nas cenas e grupos de dentro) */
void tocadoresDaCena(obs_source_t *cena, std::vector<obs_source_t *> &lista)
{
	if (!cena) {
		return;
	}
	obs_source_enum_active_tree(
		cena,
		[](obs_source_t *, obs_source_t *filho, void *data) {
			if (ehTocador(filho)) {
				auto *l = static_cast<std::vector<obs_source_t *> *>(data);
				if (std::find(l->begin(), l->end(), filho) == l->end()) {
					l->push_back(filho);
				}
			}
		},
		&lista);
}

/* Modo estúdio: a prévia mudou. Vídeo novo na prévia começa a tocar só no fone (o OBS não manda para a
 * transmissão o que não está no ar); o que tocava na prévia e saiu dela para. Ao entrar no ar ele recomeça
 * do início (o "recomeçar ao entrar no ar" da Mídia). */
void atualizarPrevia()
{
	if (!obs_frontend_preview_program_mode_active()) {
		return;
	}
	std::vector<obs_source_t *> naPrevia;
	obs_source_t *previa = obs_frontend_get_current_preview_scene();
	tocadoresDaCena(previa, naPrevia);
	obs_source_release(previa);

	uint64_t agora = os_gettime_ns();
	std::vector<obs_source_t *> tocar;
	std::vector<obs_source_t *> parar;
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		for (auto &kv : tocadores) {
			obs_source_t *f = kv.first;
			bool esta = std::find(naPrevia.begin(), naPrevia.end(), f) != naPrevia.end();
			if (obs_source_active(f)) {
				kv.second.tocandoNaPrevia = false;
			} else if (esta && !kv.second.tocandoNaPrevia && agora - kv.second.saiuDoAr > SAIU_DO_AR_NS &&
				   obs_source_media_get_state(f) != OBS_MEDIA_STATE_PLAYING) {
				kv.second.tocandoNaPrevia = true;
				tocar.push_back(obs_source_get_ref(f));
			} else if (!esta && kv.second.tocandoNaPrevia) {
				kv.second.tocandoNaPrevia = false;
				parar.push_back(obs_source_get_ref(f));
			}
		}
	}
	for (obs_source_t *f : tocar) {
		if (f) {
			/* na prévia ela confere no fone: liga o fone desta mídia (continua ligado depois) */
			if (!obs_source_get_monitoring_enabled(f)) {
				obs_source_set_monitoring_enabled(f, true);
			}
			obs_source_media_restart(f);
			blog(LOG_INFO, "[projeto-live] mídia na prévia: '%s' tocando só no fone",
			     obs_source_get_name(f));
			obs_source_release(f);
		}
	}
	for (obs_source_t *f : parar) {
		if (f) {
			obs_source_media_stop(f);
			obs_source_release(f);
		}
	}
}

/* o arquivo da mídia, do jeito que serve de chave (no Windows maiúsculas e minúsculas são o mesmo) */
std::string chave(obs_source_t *fonte)
{
	obs_data_t *s = obs_source_get_settings(fonte);
	std::string k;
	if (s && obs_data_get_bool(s, "is_local_file")) {
		const char *arq = obs_data_get_string(s, "local_file");
		if (arq && *arq) {
#ifdef _WIN32
			k = QString::fromUtf8(arq).replace('\\', '/').toLower().toStdString();
#else
			k = arq;
#endif
		}
	}
	obs_data_release(s);
	return k;
}

void aoMudarVolume(void *, calldata_t *cd)
{
	obs_source_t *fonte = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	if (!fonte) {
		return;
	}
	std::string k = chave(fonte);
	if (k.empty()) {
		return;
	}
	double vol = calldata_float(cd, "volume");
	std::lock_guard<std::mutex> lock(trava);
	auto it = volumes.find(k);
	if (it != volumes.end() && it->second == vol) {
		return;
	}
	volumes[k] = vol;
	sujo = true;
	if (os_gettime_ns() - ultimaGravacao > INTERVALO_NS) {
		gravar();
	}
}

/* a fonte nasceu ou mudou: se o arquivo é outro, volta ao volume que esse arquivo tinha */
void conferirArquivo(obs_source_t *fonte)
{
	std::string k = chave(fonte);
	obs_data_t *priv = obs_source_get_private_settings(fonte);
	std::string antes = priv ? obs_data_get_string(priv, LEMBRADO) : "";
	if (k == antes) {
		obs_data_release(priv);
		return;
	}
	if (priv) {
		obs_data_set_string(priv, LEMBRADO, k.c_str());
	}
	obs_data_release(priv);
	if (k.empty()) {
		return;
	}
	double vol = -1.0;
	{
		std::lock_guard<std::mutex> lock(trava);
		auto it = volumes.find(k);
		if (it != volumes.end()) {
			vol = it->second;
		}
	}
	if (vol >= 0.0) {
		obs_source_set_volume(fonte, (float)vol); /* fora da trava: o sinal "volume" volta para cá */
		blog(LOG_INFO, "[projeto-live] som da mídia: '%s' voltou ao volume guardado (%.3f)",
		     obs_source_get_name(fonte), vol);
	}
}

void aoCriar(void *, calldata_t *cd)
{
	obs_source_t *fonte = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	if (ehTocador(fonte)) {
		ligarTocador(fonte);
	}
	if (!ehMidia(fonte)) {
		return;
	}
	signal_handler_connect(obs_source_get_signal_handler(fonte), "volume", aoMudarVolume, nullptr);
	conferirArquivo(fonte);
}

void aoAtualizar(void *, calldata_t *cd)
{
	obs_source_t *fonte = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	if (ehMidia(fonte)) {
		conferirArquivo(fonte);
	}
}

void gravarSePreciso()
{
	std::lock_guard<std::mutex> lock(trava);
	if (sujo) {
		gravar();
	}
}

void evento(enum obs_frontend_event ev, void *)
{
	if (ev == OBS_FRONTEND_EVENT_EXIT || ev == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING) {
		gravarSePreciso();
	}
	if (ev == OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED || ev == OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED) {
		/* dá um tempinho para a prévia nova ficar visível (a Mídia só recomeça se está sendo mostrada) */
		QTimer::singleShot(300, static_cast<QWidget *>(obs_frontend_get_main_window()),
				   []() { atualizarPrevia(); });
	}
}

} // namespace

bool pl_som_midia_video_no_ar(void)
{
	std::vector<obs_source_t *> candidatos;
	uint64_t agora = os_gettime_ns();
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		for (auto &kv : tocadores) {
			if (kv.second.temSom && agora - kv.second.ultimoSom <= SOM_RECENTE_NS &&
			    obs_source_active(kv.first)) {
				obs_source_t *f = obs_source_get_ref(kv.first);
				if (f) {
					candidatos.push_back(f);
				}
			}
		}
	}
	bool sim = false;
	for (obs_source_t *f : candidatos) {
		if (!sim && obs_source_get_width(f) > 0 && !obs_source_muted(f) && obs_source_get_volume(f) > 0.0f &&
		    obs_source_media_get_state(f) == OBS_MEDIA_STATE_PLAYING) {
			sim = true;
		}
		obs_source_release(f);
	}
	return sim;
}

void pl_som_midia_load(void)
{
	carregar();
	signal_handler_t *sh = obs_get_signal_handler();
	signal_handler_connect(sh, "source_create", aoCriar, nullptr);
	signal_handler_connect(sh, "source_update", aoAtualizar, nullptr);
	signal_handler_connect(sh, "source_activate", aoEntrarNoAr, nullptr);
	signal_handler_connect(sh, "source_deactivate", aoSairDoAr, nullptr);
	obs_frontend_add_event_callback(evento, nullptr);
}

void pl_som_midia_unload(void)
{
	obs_frontend_remove_event_callback(evento, nullptr);
	signal_handler_t *sh = obs_get_signal_handler();
	signal_handler_disconnect(sh, "source_create", aoCriar, nullptr);
	signal_handler_disconnect(sh, "source_update", aoAtualizar, nullptr);
	signal_handler_disconnect(sh, "source_activate", aoEntrarNoAr, nullptr);
	signal_handler_disconnect(sh, "source_deactivate", aoSairDoAr, nullptr);
	std::vector<obs_source_t *> ligados;
	{
		std::lock_guard<std::mutex> lock(travaTocadores);
		for (auto &kv : tocadores) {
			ligados.push_back(kv.first);
		}
		tocadores.clear();
	}
	/* fora da trava: a thread do som segura a trava do callback e depois pede a nossa */
	for (obs_source_t *f : ligados) {
		obs_source_remove_audio_capture_callback(f, aoSom, nullptr);
		signal_handler_disconnect(obs_source_get_signal_handler(f), "destroy", aoDestruirTocador, nullptr);
	}
	gravarSePreciso();
}
