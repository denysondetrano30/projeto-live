/*
 * somun live — "Som gravado" (veja somun-faixas.h).
 *
 * A Transmissão é a faixa que a live usa (faixa 1, ou a TrackIndex no modo completo da saída) e nunca é mexida.
 * As outras 5 faixas vão sendo dadas na ordem: Mesa, Pastor, os outros. Cada segundo, cada som ganha ou perde
 * o bit dessas faixas (obs_source_set_audio_mixers): Mesa = os canais físicos (placa, microfones, celulares)
 * e as somas dos grupos; um canal = só ele; um grupo = só a soma dele (o canal de um grupo vai para a mistura
 * só pela soma, por isso não aparece sozinho na lista).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-faixas.h"
#include "somun-mixes.h"
#include "somun-som.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>
#include <util/config-file.h>

#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

namespace {

const char *const SECAO = "SomunRec";

config_t *perfil()
{
	return obs_frontend_get_profile_config();
}

bool modoCompleto(config_t *p)
{
	const char *mode = config_get_string(p, "Output", "Mode");
	return mode && strcmp(mode, "Advanced") == 0;
}

/* a faixa da transmissão (0 a 5) */
int faixaDaLive(config_t *p)
{
	if (!modoCompleto(p)) {
		return 0;
	}
	int track = (int)config_get_int(p, "AdvOut", "TrackIndex");
	return track < 1 || track > MAX_AUDIO_MIXES ? 0 : track - 1;
}

std::vector<std::string> separar(const char *texto)
{
	std::vector<std::string> l;
	std::string s = texto ? texto : "";
	size_t i = 0;
	while (i <= s.size()) {
		size_t j = s.find('|', i);
		if (j == std::string::npos) {
			j = s.size();
		}
		if (j > i) {
			l.push_back(s.substr(i, j - i));
		}
		i = j + 1;
	}
	return l;
}

struct Uso {
	int faixa;
	std::string id; /* "mesa", uuid de canal ou id de grupo */
	std::string nome;
};

std::string nomeDoCanal(const std::string &id)
{
	if (pl_mix_eh_grupo(id.c_str())) {
		PlGrupo g;
		return pl_mix_grupo_achar(id.c_str(), g) ? g.nome : std::string();
	}
	obs_source_t *f = obs_get_source_by_uuid(id.c_str());
	std::string nome = f ? obs_source_get_name(f) : "";
	obs_source_release(f);
	return nome;
}

std::vector<Uso> usos(config_t *p, const PlFaixasEscolha &e)
{
	std::vector<int> livres;
	int live = faixaDaLive(p);
	for (int t = 0; t < MAX_AUDIO_MIXES && t < 6; t++) {
		if (t != live) {
			livres.push_back(t);
		}
	}
	std::vector<Uso> l;
	auto dar = [&](const std::string &id, const std::string &nome) {
		if (l.size() < livres.size()) {
			l.push_back({livres[l.size()], id, nome});
		}
	};
	if (e.mesa) {
		dar("mesa", obs_module_text("Rec.TrackMesa"));
	}
	if (!e.pastor.empty()) {
		dar(e.pastor, obs_module_text("Rec.TrackPastor"));
	}
	for (const std::string &id : e.outros) {
		std::string nome = nomeDoCanal(id);
		dar(id, nome.empty() ? id : nome);
	}
	return l;
}

std::vector<Uso> atuais;

/* cada som ganha ou perde o bit das faixas separadas */
void aplicarBits()
{
	if (atuais.empty()) {
		return;
	}
	/* os canais globais físicos */
	std::set<obs_source_t *> fisicos;
	for (int ch = 1; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *f = obs_get_output_source(ch);
		if (f && pl_mix_eh_fisico(f, true)) {
			fisicos.insert(f);
		}
		obs_source_release(f);
	}
	/* as somas dos grupos */
	std::map<obs_source_t *, std::string> somas;
	for (const PlGrupo &g : pl_mix_grupos()) {
		obs_source_t *f = pl_mix_grupo_fonte(g.id.c_str());
		if (f) {
			somas[f] = g.id;
			obs_source_release(f);
		}
	}
	struct Ctx {
		std::set<obs_source_t *> *fisicos;
		std::map<obs_source_t *, std::string> *somas;
	} ctx{&fisicos, &somas};
	obs_enum_all_sources(
		[](void *data, obs_source_t *f) {
			auto *c = static_cast<Ctx *>(data);
			if (obs_source_get_type(f) != OBS_SOURCE_TYPE_INPUT ||
			    !(obs_source_get_output_flags(f) & OBS_SOURCE_AUDIO)) {
				return true;
			}
			auto soma = c->somas->find(f);
			bool ehSoma = soma != c->somas->end();
			bool fisico = c->fisicos->count(f) > 0 || pl_mix_eh_fisico(f, false) || ehSoma;
			const char *uuid = obs_source_get_uuid(f);
			uint32_t antes = obs_source_get_audio_mixers(f);
			uint32_t bits = antes;
			for (const Uso &u : atuais) {
				bool dentro = u.id == "mesa"                  ? fisico
					      : pl_mix_eh_grupo(u.id.c_str()) ? ehSoma && soma->second == u.id
									      : uuid && u.id == uuid;
				if (dentro) {
					bits |= 1u << u.faixa;
				} else {
					bits &= ~(1u << u.faixa);
				}
			}
			if (bits != antes) {
				obs_source_set_audio_mixers(f, bits);
			}
			return true;
		},
		&ctx);
}

QTimer *relogio = nullptr;

} // namespace

std::vector<PlFaixaCanal> pl_faixas_canais(void)
{
	std::vector<PlFaixaCanal> l;
	for (int ch = 1; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *f = obs_get_output_source(ch);
		if (f && pl_mix_eh_fisico(f, true) && pl_mix_grupo_do_canal(obs_source_get_uuid(f)).empty()) {
			l.push_back({obs_source_get_uuid(f), obs_source_get_name(f)});
		}
		obs_source_release(f);
	}
	for (const PlGrupo &g : pl_mix_grupos()) {
		l.push_back({g.id, g.nome});
	}
	return l;
}

PlFaixasEscolha pl_faixas_ler(void)
{
	PlFaixasEscolha e;
	config_t *p = perfil();
	if (!p) {
		return e;
	}
	e.mesa = config_get_bool(p, SECAO, "Mesa");
	const char *pastor = config_get_string(p, SECAO, "Pastor");
	e.pastor = pastor ? pastor : "";
	e.outros = separar(config_get_string(p, SECAO, "Outros"));
	return e;
}

bool pl_faixas_tem_extra(const PlFaixasEscolha &e)
{
	return e.mesa || !e.pastor.empty() || !e.outros.empty();
}

void pl_faixas_gravar(const PlFaixasEscolha &e)
{
	config_t *p = perfil();
	if (!p) {
		return;
	}
	std::string outros;
	for (const std::string &id : e.outros) {
		outros += (outros.empty() ? "" : "|") + id;
	}
	bool antes = config_get_bool(p, SECAO, "Ativo");
	config_set_bool(p, SECAO, "Mesa", e.mesa);
	config_set_string(p, SECAO, "Pastor", e.pastor.c_str());
	config_set_string(p, SECAO, "Outros", outros.c_str());

	atuais = usos(p, e);
	bool tem = !atuais.empty();
	/* sem nada a mais e nunca mexemos: a gravação fica como a pessoa deixou */
	if (!tem && !antes) {
		return;
	}
	config_set_bool(p, SECAO, "Ativo", tem);
	int live = faixaDaLive(p);
	int bits = 1 << live;
	const char *secao = modoCompleto(p) ? "AdvOut" : "SimpleOutput";
	char chave[16];
	snprintf(chave, sizeof(chave), "Track%dName", live + 1);
	config_set_string(p, "AdvOut", chave, obs_module_text("Rec.TrackLive"));
	for (const Uso &u : atuais) {
		bits |= 1 << u.faixa;
		snprintf(chave, sizeof(chave), "Track%dName", u.faixa + 1);
		config_set_string(p, "AdvOut", chave, u.nome.c_str());
	}
	config_set_int(p, secao, "RecTracks", bits);
	aplicarBits();
}

void pl_faixas_load(void)
{
	auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
	if (!main || relogio) {
		return;
	}
	relogio = new QTimer(main);
	relogio->setInterval(1000);
	QObject::connect(relogio, &QTimer::timeout, []() {
		config_t *p = perfil();
		if (!p) {
			return;
		}
		/* o perfil pode ter mudado: lê de novo (barato) */
		atuais = usos(p, pl_faixas_ler());
		aplicarBits();
	});
	relogio->start();
}
