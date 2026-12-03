/*
 * somun live — central de comandos (pedido 06, etapa 0 do mixer; decidido com ela 02/12/2026).
 *
 * Um caminho só para toda ordem do mixer e do corte: o clique na tela, a tecla, o deck do celular e,
 * no futuro, a mesa física chamam AS MESMAS funções daqui. Cada mudança vira um aviso para fora (com
 * quem causou), para acender luzes / mover faders sem eco. Também moram aqui as camadas (canais
 * divididos pelos faders do aparelho), a regra "pegar no ponto" e os perfis de aparelho.
 *
 * Canais e entradas têm identificador fixo: o uuid da fonte no OBS (não muda se o nome mudar).
 * As funções aceitam o uuid ou, por compatibilidade, o nome.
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

/* Quem mandou a ordem (vai junto no aviso). */
#define PL_ORIGEM_TELA "tela"
#define PL_ORIGEM_TECLA "tecla"
#define PL_ORIGEM_CELULAR "celular"
#define PL_ORIGEM_OUTRO "outro"

void pl_central_load(void);
void pl_central_unload(void);

/* ---- Porta 1: comandos ------------------------------------------------------------------------ */
/* volume em "posição do fader" (0..1, a mesma curva do mixer do OBS) */
bool pl_central_volume(const char *canal, float posicao, const char *origem);
bool pl_central_mudo(const char *canal, bool mudo, const char *origem);
bool pl_central_alternar_mudo(const char *canal, const char *origem);
/* ouvir no fone sem tirar da live */
bool pl_central_ouvir(const char *canal, bool ouvir, const char *origem);
/* entrada (cena) na Prévia; sem modo estúdio vai direto para o ar */
bool pl_central_previa(const char *entrada, const char *origem);
void pl_central_cortar(const char *origem);
void pl_central_transicao(const char *origem);

/* leitura do estado (para quem vai desenhar) */
float pl_central_posicao(const char *canal); /* 0..1; -1 se não achar */
bool pl_central_esta_mudo(const char *canal);

/* ---- Porta 2: avisos -------------------------------------------------------------------------- */
/* tipo: "volume" (valor = posição 0..1), "mudo" e "ouvir" (ligado), "canais" (a lista mudou),
 * "previa" e "ar" (id = entrada), "corte", "transicao". O aviso pode chegar em qualquer linha (thread):
 * quem desenha tela deve passar para a linha da tela. Quem recebe um aviso com a própria origem ignora. */
struct pl_aviso {
	const char *tipo;
	const char *id;
	const char *nome;
	float valor;
	bool ligado;
	const char *origem;
};
typedef void (*pl_aviso_cb)(const struct pl_aviso *aviso, void *data);
void pl_central_escutar(pl_aviso_cb cb, void *data);
void pl_central_parar_de_escutar(pl_aviso_cb cb, void *data);

/* ---- Canais (a mesma lista do painel Som: os globais com som e os sons da cena no ar) ---------- */
size_t pl_central_canais_total(void);
/* copia o id e o nome do canal i (ordem fixa enquanto a lista não muda); false se não existir */
bool pl_central_canal(size_t i, char *id, size_t id_tam, char *nome, size_t nome_tam);

/* ---- Porta 4: aparelhos (perfis) -------------------------------------------------------------- */
struct pl_perfil {
	const char *nome; /* começo do nome do aparelho no Windows, ex.: "somun 4F" */
	int faders;
	int botoes_mudo;  /* um por fader */
	bool tem_camadas; /* botões camada anterior/próxima */
	bool tem_corte;   /* botões cortar e transição */
};
/* perfil conhecido pelo nome do aparelho; NULL = desconhecido (é ignorado sem quebrar) */
const struct pl_perfil *pl_central_reconhecer(const char *nome_do_aparelho);

/* liga um aparelho (devolve o número dele, ou -1 se for desconhecido) e desliga */
int pl_central_aparelho_ligar(const char *nome_do_aparelho);
void pl_central_aparelho_desligar(int aparelho);

/* ---- Porta 3: camadas ------------------------------------------------------------------------- */
/* calculadas pelo nº de canais e de faders do aparelho (10 canais, 4 faders = 1–4, 5–8, 9–10) */
int pl_central_camadas_total(int aparelho);
int pl_central_camada(int aparelho);
void pl_central_camada_mudar(int aparelho, int passo); /* -1 anterior, +1 próxima */
/* qual canal está no fader f da camada atual (índice na lista de canais; -1 = vazio) */
int pl_central_canal_no_fader(int aparelho, int fader);

/* o aparelho mexeu no fader f (0..1). Regra "pegar no ponto": o fader só assume o canal depois de
 * passar pela posição dele. Devolve 0 = pegou (mandou o volume), +1 = suba até pegar, -1 = desça. */
int pl_central_aparelho_fader(int aparelho, int fader, float valor);
/* direção que falta para pegar (sem mexer): 0, +1 ou -1 */
int pl_central_aparelho_seta(int aparelho, int fader);
/* botão de mudo do fader f (alterna o canal que está naquele fader) */
void pl_central_aparelho_botao_mudo(int aparelho, int fader);

#ifdef __cplusplus
}
#endif
