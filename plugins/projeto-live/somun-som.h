/*
 * somun live — motor do som (pedido 05, etapa 1; 03/12/2026). Separado da tela (ideia dela: pode virar
 * programa próprio no futuro): guarda os aparelhos ligados e cria um canal por entrada da placa.
 *
 * Placa (ASIO): cada entrada vira um canal próprio (uma fonte "asio_input_capture" com aquela entrada nos
 * dois lados), global (toca em todas as entradas/cenas), nos canais de saída 32 a 63 do OBS. As fontes
 * são privadas (não entram na coleção de cenas): o motor guarda tudo delas (volume, mudo, fone, nome,
 * efeitos) no arquivo somun-som.json e cria de novo ao abrir.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct obs_source;

#define PL_SOM_PRIMEIRO_CANAL 32
#define PL_SOM_ULTIMO_CANAL 63

/* os canais de saída do OBS que são "globais de som": 1–6 (som do computador e microfones) e 32–63 (placa) */
bool pl_som_canal_global(int canal);

void pl_som_load(void);
void pl_som_unload(void);
void pl_som_salvar(void);

/* placas ASIO instaladas no computador (nome do driver); devolve quantas e copia o nome i */
size_t pl_som_placas_total(void);
bool pl_som_placa_nome(size_t i, char *nome, size_t tam);

/* liga a placa (cria um canal por entrada; devolve quantos) e tira */
int pl_som_placa_ligar(const char *driver);
void pl_som_placa_tirar(const char *driver);
/* 04/12: tira um canal só (placa ou computador). false se não é um canal da janela Som. */
bool pl_som_canal_tirar(struct obs_source *fonte);
/* placas ligadas agora */
size_t pl_som_placas_ligadas(void);
bool pl_som_placa_ligada_nome(size_t i, char *driver, size_t tam);
/* nome curto da placa para a tela ("UMC ASIO Driver" -> "UMC") */
void pl_som_nome_curto(const char *driver, char *curto, size_t tam);

/* de onde vem o som deste canal, para mostrar embaixo do nome ("UMC · 1", "Som do computador", "Telão") */
void pl_som_origem(struct obs_source *fonte, char *texto, size_t tam);

/* taxa do som (ex.: 48000) */
int pl_som_taxa(void);

#ifdef __cplusplus
}
#endif
