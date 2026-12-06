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

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/platform.h>

#include <QString>

#include <cstring>
#include <map>
#include <mutex>
#include <string>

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
}

} // namespace

void pl_som_midia_load(void)
{
	carregar();
	signal_handler_t *sh = obs_get_signal_handler();
	signal_handler_connect(sh, "source_create", aoCriar, nullptr);
	signal_handler_connect(sh, "source_update", aoAtualizar, nullptr);
	obs_frontend_add_event_callback(evento, nullptr);
}

void pl_som_midia_unload(void)
{
	obs_frontend_remove_event_callback(evento, nullptr);
	signal_handler_t *sh = obs_get_signal_handler();
	signal_handler_disconnect(sh, "source_create", aoCriar, nullptr);
	signal_handler_disconnect(sh, "source_update", aoAtualizar, nullptr);
	gravarSePreciso();
}
