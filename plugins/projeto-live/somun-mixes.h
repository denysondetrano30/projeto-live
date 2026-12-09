/*
 * somun live — as duas misturas da janela Som (pedido 05, etapa 3; 03/12/2026): **Transmissão** (o que vai
 * para a live e a gravação) e **Fone** (cada canal com volume próprio no fone, decisão dela). O Fone sai por
 * um aparelho do Windows ou pelas saídas da placa (ASIO, menos atraso). Motor separado da tela.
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

#define PL_FONE_SEM_WINDOWS "somun_sem_fone" /* id de monitoramento: o fone sai pela placa */

void pl_mix_load(void);
void pl_mix_unload(void);

/* volume geral (multiplicador, 1.0 = 0 dB) */
float pl_mix_transmissao(void);
void pl_mix_transmissao_set(float mul);
float pl_mix_fone(void);
void pl_mix_fone_set(float mul);

/* picos agora, em dB (-60 = silêncio) */
float pl_mix_pico_transmissao(void);
float pl_mix_pico_fone(void);

/* por onde o fone sai */
bool pl_mix_fone_pela_placa(void);
/* Windows: um aparelho de som (nome e id do monitoramento) */
void pl_mix_fone_saida_windows(const char *nome, const char *id);
/* placa: o driver ASIO e o par de saídas (0 = saídas 1/2, 1 = 3/4...). false se não deu para abrir. */
bool pl_mix_fone_saida_placa(const char *driver, int par);
/* quantas saídas a placa tem (0 se não está aberta) */
int pl_mix_placa_saidas(const char *driver);
/* texto da saída atual ("ASIO4ALL · saídas 1/2" ou o nome do aparelho) */
void pl_mix_fone_saida_texto(char *texto, size_t tam);
/* atraso do fone em ms (só pela placa; -1 = não sabe) */
int pl_mix_atraso_fone_ms(void);
/* 04/12: o aparelho do Windows escolhido para o fone está preso por outro programa (fone mudo) */
bool pl_mix_fone_preso(void);

/* ---- 05/12, pedido 07: o master "Mesa" (tudo que é físico) e o bloco Programa ---------------- */
/* id fixo do master Mesa na central de comandos */
#define PL_MESA_ID "somun:mesa"
float pl_mix_mesa(void); /* multiplicador, 1.0 = 0 dB */
void pl_mix_mesa_set(float mul);
bool pl_mix_mesa_muda(void);
void pl_mix_mesa_muda_set(bool muda);
/* 09/12, pedido 08 etapa 1: vídeo com som no ar cala a Mesa (corte seco) e ela volta quando ele sai. Não fica
 * guardado: é só enquanto o vídeo está no ar. */
bool pl_mix_mesa_calada_video(void); /* calada agora por um vídeo */
bool pl_mix_mesa_video_no_ar(void);  /* tem vídeo com som no ar (calando ou liberada à mão) */
/* liberar = a Mesa volta mesmo com o vídeo no ar (até ele sair); false = calar de novo */
void pl_mix_mesa_liberar_video(bool liberar);
/* refaz já o master (de qualquer thread; roda na thread da tela) */
void pl_mix_mesa_reaplicar(void);

/* este som é físico (vai no master Mesa e na janela Som)? Canais globais menos o som do computador,
 * e o áudio dos celulares. O resto (Projeção, vídeos, som do computador) é do bloco Programa. */
struct obs_source;
bool pl_mix_eh_fisico(struct obs_source *fonte, bool global);
/* o som do computador (fica sempre no bloco Programa, decisão dela 04/12) */
bool pl_mix_eh_computador(struct obs_source *fonte);

/* ---- 05/12, pedido 07 etapa 2: grupos na janela Som (ex.: "Bateria") ------------------------------ */
/* id fixo de cada grupo na central de comandos: "somun:grupo:N" */
#define PL_GRUPO_PREFIXO "somun:grupo:"
bool pl_mix_eh_grupo(const char *id);

#ifdef __cplusplus
}

#include <string>
#include <vector>

/* um grupo: os canais (uuid das fontes) somam num fader próprio, por baixo do master Mesa. Um canal fica
 * em um grupo só. Recolhido = na janela Som só aparece a faixa do grupo (decisão dela 04/12: ao criar, já
 * recolhido, mas dá para abrir). */
struct PlGrupo {
	std::string id;
	std::string nome;
	float vol = 1.0f; /* multiplicador, 1.0 = 0 dB */
	bool muda = false;
	bool recolhido = true;
	std::vector<std::string> canais;
};
std::vector<PlGrupo> pl_mix_grupos(void);
bool pl_mix_grupo_achar(const char *id, PlGrupo &grupo);
/* o grupo deste canal ("" se não tem) */
std::string pl_mix_grupo_do_canal(const char *uuid);
/* cria (os canais saem do grupo antigo deles) e devolve o id */
std::string pl_mix_grupo_criar(const std::string &nome, const std::vector<std::string> &canais);
void pl_mix_grupo_canais_set(const char *id, const std::vector<std::string> &canais);
void pl_mix_grupo_tirar_canal(const char *uuid);
void pl_mix_grupo_apagar(const char *id);
void pl_mix_grupo_renomear(const char *id, const std::string &nome);
void pl_mix_grupo_vol_set(const char *id, float mul);
void pl_mix_grupo_muda_set(const char *id, bool muda);
void pl_mix_grupo_recolher(const char *id, bool recolhido);
/* 05/12, etapa 3: a fonte da soma do grupo (os efeitos e o medidor do grupo); quem chama solta. nullptr se
 * ainda não existe */
struct obs_source *pl_mix_grupo_fonte(const char *id);

/* listas com referência (quem chama solta com obs_source_release) */
/* o físico: canais globais (placa, microfones) e celulares com som no ar */
std::vector<struct obs_source *> pl_mix_lista_fisicos(void);
/* o bloco Programa: o som do computador (sempre) e os sons da prévia e do ar que não são físicos */
std::vector<struct obs_source *> pl_mix_lista_programa(void);

/* 09/12, pedido 08 etapa 3: solo (S) — só no FONE: com algum solo ligado, o fone ouve só os canais em solo; a
 * transmissão nunca muda. Sem solo, cada canal volta ao fone que tinha. */
bool pl_mix_solo(const char *uuid);
void pl_mix_solo_set(const char *uuid, bool solo);
#endif
