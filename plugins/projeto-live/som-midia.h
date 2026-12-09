/*
 * somun live (06/12, decisão dela): cada vídeo ou música lembra o volume que ficou da última vez.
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

void pl_som_midia_load(void);
void pl_som_midia_unload(void);

/* 09/12, pedido 08 etapa 1: tem vídeo com som tocando no ar agora? (vídeo = mídia com imagem; com som = chegou
 * som dele no último segundo, não está mudo nem com o fader no zero). Só na thread da tela. */
bool pl_som_midia_video_no_ar(void);

#ifdef __cplusplus
}
#endif
