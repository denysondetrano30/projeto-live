/*
 * somun live: avisa cada celular (somun cam) se ele está na prévia (14/12, pedido do somun cam).
 *
 * O app mostra borda verde quando a câmera está na prévia e vermelha quando está no ar. "No ar" vem
 * do activate da fonte; a prévia não tem um aviso confiável na fonte (o multiview e as janelas de
 * propriedades também "mostram" a fonte), então aqui olhamos a cena da Prévia a cada 250 ms e
 * marcamos os celulares que estão nela (também dentro de cenas e grupos aninhados).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "phone-preview.h"
#include "phone-source.h"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QTimer>

#include <set>

namespace {

QTimer *timer = nullptr;

void collect(obs_source_t *source, std::set<obs_source_t *> &phones, int depth)
{
	if (!source || depth > 8) {
		return;
	}
	if (pl_phone_is_source(source)) {
		phones.insert(source);
		return;
	}
	obs_scene_t *scene = obs_scene_from_source(source);
	if (!scene) {
		scene = obs_group_from_source(source);
	}
	if (!scene) {
		return;
	}
	struct Ctx {
		std::set<obs_source_t *> *phones;
		int depth;
	} ctx = {&phones, depth};
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *param) {
			auto *c = static_cast<Ctx *>(param);
			if (obs_sceneitem_visible(item)) {
				collect(obs_sceneitem_get_source(item), *c->phones, c->depth + 1);
			}
			return true;
		},
		&ctx);
}

void tick()
{
	std::set<obs_source_t *> inPreview;
	obs_source_t *preview = obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
									   : nullptr;
	collect(preview, inPreview, 0);

	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			auto *set = static_cast<std::set<obs_source_t *> *>(param);
			if (pl_phone_is_source(source)) {
				pl_phone_set_preview(source, set->count(source) > 0);
			}
			return true;
		},
		&inPreview);
	obs_source_release(preview);
}

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING && !timer) {
		timer = new QTimer();
		timer->setInterval(250);
		QObject::connect(timer, &QTimer::timeout, []() { tick(); });
		timer->start();
	} else if (event == OBS_FRONTEND_EVENT_EXIT && timer) {
		timer->stop();
		delete timer;
		timer = nullptr;
	}
}

} // namespace

void pl_phone_preview_load(void)
{
	obs_frontend_add_event_callback(frontendEvent, nullptr);
}

void pl_phone_preview_unload(void)
{
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
	if (timer) {
		timer->stop();
		delete timer;
		timer = nullptr;
	}
}
