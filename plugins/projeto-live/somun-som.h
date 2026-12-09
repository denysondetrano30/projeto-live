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

/* 09/12: adiciona a placa SEM canais (devolve quantas entradas ela tem; 0 = não abriu) e remove */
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

#include <string>
#include <utility>
#include <vector>

/* ---- 09/12, pedido 08 etapa 2: placa entra vazia; ela marca os canais (mono ou par estéreo) ---- */
struct PlSomCanal {
	int entrada = 0;
	int entrada2 = -1; /* o outro lado do par estéreo; -1 = mono */
	std::string nome;
};
/* os nomes das entradas da placa (como o driver chama); vazio se não abriu */
std::vector<std::string> pl_som_placa_entradas(const char *driver);
/* os canais que estão na janela Som agora */
std::vector<PlSomCanal> pl_som_placa_canais(const char *driver);
/* deixa só estes canais (os que já existiam guardam volume, efeitos e grupo; o nome é trocado se vier) */
void pl_som_placa_canais_set(const char *driver, const std::vector<PlSomCanal> &canais);

/* o tipo do canal (para a cor sugerida, etapa 3): "microfone", "estereo", "computador", "programa" */
void pl_som_tipo_set(struct obs_source *fonte, const char *tipo);
std::string pl_som_tipo(struct obs_source *fonte);

/* "Som de um programa": os programas abertos (nome para mostrar, valor) e adicionar um */
std::vector<std::pair<std::string, std::string>> pl_som_programas_abertos(void);
bool pl_som_programa_adicionar(const char *janela, const char *nome);
std::vector<std::string> pl_som_programas_nomes(void);

/* 09/12, etapa 3: a cor do canal — "vozes", "instrumentos" ou "programa". Sem escolha dela, sugerida pelo tipo
 * (e pelo nome, nos canais da placa). pl_som_cor_set com "" volta à sugerida. */
std::string pl_som_cor(struct obs_source *fonte);
bool pl_som_cor_escolhida(struct obs_source *fonte);
void pl_som_cor_set(struct obs_source *fonte, const char *cor);
/* o hex da cor ("#4C8DF6") */
const char *pl_som_cor_hex(const std::string &cor);
void pl_som_programa_remover(size_t i);
#endif
