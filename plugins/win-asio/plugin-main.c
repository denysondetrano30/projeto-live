/******************************************************************************
    Copyright (C) 2022-2026 pkv <pkv@obsproject.com>

    This file is part of win-asio.

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/threading.h>

#include "asio-device.h"

const char *PLUGIN_VERSION = "1.0.0";

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("win-asio", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "ASIO audio plugin";
}

extern os_event_t *shutting_down;
extern struct obs_source_info asio_input_capture;
extern struct obs_output_info asio_output;
void retrieve_device_list(void);
void free_device_list(void);
void OBSEvent(enum obs_frontend_event event, void *);

/*
 * somun (03/12): o atraso da placa para a janela Som ("atraso do fone ≈ X ms"). Entrada e saída em amostras,
 * o tamanho do buffer e a taxa. ok = false se a placa não está aberta.
 */
static void somun_asio_atraso(void *unused, calldata_t *cd)
{
	UNUSED_PARAMETER(unused);
	const char *nome = calldata_string(cd, "device");
	struct asio_device *dev = asio_device_find_by_name(nome);
	bool ok = dev && dev->current_sample_rate > 0.0;
	calldata_set_bool(cd, "ok", ok);
	calldata_set_int(cd, "entrada", ok ? (long long)dev->input_latency : 0);
	calldata_set_int(cd, "saida", ok ? (long long)dev->output_latency : 0);
	calldata_set_int(cd, "buffer", ok ? (long long)dev->current_buffer_size : 0);
	calldata_set_float(cd, "taxa", ok ? dev->current_sample_rate : 0.0);
	calldata_set_int(cd, "saidas", ok ? (long long)dev->total_num_output_chans : 0);
}

bool obs_module_load(void)
{
	if (obs_frontend_is_safe_mode_enabled()) {
		blog(LOG_INFO, "ASIO plugin disabled in safe mode");
		return false;
	}
	retrieve_device_list();

	obs_register_source(&asio_input_capture);
	blog(LOG_INFO, "ASIO plugin loaded successfully (version %s)", PLUGIN_VERSION);

	if (os_event_init(&shutting_down, OS_EVENT_TYPE_AUTO)) {
		return false;
	}

	obs_frontend_add_event_callback(OBSEvent, NULL);
	obs_register_output(&asio_output);
	proc_handler_add(obs_get_proc_handler(),
			 "void somun_asio_atraso(in string device, out bool ok, out int entrada, out int saida, "
			 "out int buffer, out float taxa, out int saidas)",
			 somun_asio_atraso, NULL);
	return true;
}

void obs_module_unload()
{
	free_device_list();
	os_event_destroy(shutting_down);
	obs_frontend_remove_event_callback(OBSEvent, NULL);
}
