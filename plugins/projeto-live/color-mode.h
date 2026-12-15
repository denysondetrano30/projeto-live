/*
 * somun live: a cor do Celular sem app (veja color-mode.cpp). O modo Cor saiu em 14/12.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <obs.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Registra o filtro de cor (precisa ser no carregamento do módulo) e limpa os projetos antigos. */
void pl_color_mode_load(void);

#ifdef __cplusplus
}

#include <functional>

class QWidget;

/* Até onde vai o "escuro/claro" (100 = um ponto de luz). */
#define PL_COR_LUZ_MAX 200

/* Põe a cor na fonte (frio/quente -100..100, escuro/claro); zero e zero tira o filtro. */
void pl_cor_apply(obs_source_t *source, int cor, int luz);

/* O fader com palavras (frio | quente, ou escuro | claro com light), valor do lado, dois cliques zeram. */
QWidget *pl_cor_fader_create(QWidget *parent, bool light, int value, std::function<void(int)> changed);
#endif
