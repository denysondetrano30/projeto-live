/*
 * somun live (01/12): as nossas janelas de Propriedades e de Filtros das entradas.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Registra os procs "somun_open_properties" e "somun_open_filters", que o programa chama antes de abrir
 * as janelas antigas: se a nossa abrir, a antiga não abre. */
void pl_source_windows_load(void);
void pl_source_windows_unload(void);

#ifdef __cplusplus
}
#endif
