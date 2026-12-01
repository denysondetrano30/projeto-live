/*
 * somun live (01/12): a nossa janela de Configurações (Imagem, Som, Teclas, Geral).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#ifdef __cplusplus
class QWidget;

/* Abre (ou traz para a frente) a janela de Configurações. */
void pl_settings_window_open(QWidget *parent);

extern "C" {
#endif

/* Registra as teclas de Transmitir, Gravar e Pausar (as mesmas dos nossos botões). */
void pl_settings_window_load(void);
void pl_settings_window_unload(void);

#ifdef __cplusplus
}
#endif
