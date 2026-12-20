/*
 * somun live: o que a mesa usa da entrada "Celular sem app (navegador)".
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <stdbool.h>

#include <obs.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Devolve false se a fonte não é um "Celular sem app". stalled_ms = há quanto tempo não chega quadro
 * do celular; -1 = nenhum celular mandou imagem ainda (tela de espera com o QR). */
bool pl_webcam_get_status(obs_source_t *source, int *stalled_ms);

/* 20/12: o cam. (phone-source.c) tem um "Celular sem app" por dentro, para o mesmo QR servir à câmera
 * comum do celular e ao app. */
#define PL_WEBCAM_SOURCE_ID "somun_webcam_source"
/* Quantos celulares já começaram a mandar imagem (cresce a cada um que chega). */
uint32_t pl_webcam_arrivals(obs_source_t *source);
/* O app está mandando imagem: ler o Firestore com menos frequência. */
void pl_webcam_set_quiet(obs_source_t *source, bool quiet);
/* Código novo (o celular precisa ler o QR de novo). */
void pl_webcam_new_code(obs_source_t *source);

#ifdef __cplusplus
}
#endif
