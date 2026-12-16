/*
 * Projeto Live: recursos do OBS feitos para transmissões de igrejas.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include <obs-module.h>

#include "artes.h"
#include "color-mode.h"
#include "audio-dock.h"
#include "camera-dock.h"
#include "director-dock.h"
#include "intercom.h"
#include "multistream.h"
#include "audio-wizard.h"
#include "phone-video.h"
#include "pl-sync.h"
#include "projection-link.h"
#include "scene-audio.h"
#include "stats-dock.h"
#include "pl-account.h"
#include "abertura.h"
#include "studio-window.h"
#include "updater.h"
#include "deck.h"
#include "phone-preview.h"
#include "stream-deck.h"
#include "settings-window.h"
#include "source-windows.h"
#include "stream-dock.h"
#include "vertical-dock.h"
#include "vertical-pan.h"
#include "vertical-record.h"
#include "vertical.h"
#include "somun-central.h"
#include "somun-som.h"
#include "somun-mixes.h"
#include "som-midia.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("projeto-live", "en-US")

extern struct obs_source_info projeto_live_phone_source;
extern struct obs_source_info pl_webcam_source;
extern struct obs_source_info pl_caption_source;
extern struct obs_source_info pl_mirror_source;
extern struct obs_source_info pl_mirror_vertical_source;

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Projeto Live: celulares como câmeras e outros recursos para igrejas";
}

bool obs_module_load(void)
{
	pl_intercom_start();
	pl_sync_load();
	pl_phone_video_register();
	obs_register_source(&projeto_live_phone_source);
	obs_register_source(&pl_webcam_source);
	obs_register_source(&pl_caption_source);
	obs_register_source(&pl_mirror_source);
	obs_register_source(&pl_mirror_vertical_source);
	pl_director_dock_load();
	pl_camera_dock_load();
	pl_stats_dock_load();
	pl_scene_audio_load();
	pl_audio_dock_load();
	pl_vertical_load();
	pl_vertical_record_load();
	pl_vertical_dock_load();
	pl_multistream_load();
	pl_multistream_ui_load();
	pl_projection_ui_load();
	pl_audio_wizard_load();
	pl_account_load();
	pl_abertura_load();
	pl_studio_window_load();
	pl_artes_load();
	pl_color_mode_load();
	pl_vertical_pan_load();
	pl_projection_start();
	pl_updater_load();
	pl_deck_load();
	pl_phone_preview_load();
	pl_stream_deck_load();
	pl_settings_window_load();
	pl_source_windows_load();
	pl_central_load();
	pl_som_load();
	pl_mix_load();
	pl_som_midia_load();
	return true;
}

void obs_module_unload(void)
{
	pl_central_unload();
	pl_som_midia_unload();
	pl_mix_unload();
	pl_som_unload();
	pl_updater_unload();
	pl_source_windows_unload();
	pl_settings_window_unload();
	pl_stream_deck_unload();
	pl_phone_preview_unload();
	pl_deck_unload();
	pl_projection_stop();
	pl_vertical_pan_unload();
	pl_artes_unload();
	pl_studio_window_unload();
	pl_abertura_unload();
	pl_account_unload();
	pl_stats_dock_unload();
	pl_audio_dock_unload();
	pl_scene_audio_unload();
	pl_sync_unload();
	pl_multistream_unload();
	pl_vertical_record_unload();
	pl_vertical_unload();
	pl_intercom_stop();
}
