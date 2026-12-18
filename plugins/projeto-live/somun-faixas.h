/*
 * somun live — "Som gravado" (pedido 11, etapa 3; 18/12/2026): além da Transmissão, a gravação pode levar
 * faixas separadas — Só a Mesa, o Pastor e outros canais ou grupos do mixer. Cada uma vira uma faixa de som
 * do arquivo, com o nome certo (veja somun-faixas.cpp).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <string>
#include <vector>

/* um canal (uuid da fonte) ou um grupo ("somun:grupo:N") que pode virar faixa */
struct PlFaixaCanal {
	std::string id;
	std::string nome;
};

/* os canais da Mesa que não estão num grupo, e os grupos */
std::vector<PlFaixaCanal> pl_faixas_canais(void);

struct PlFaixasEscolha {
	bool mesa = false;
	std::string pastor;              /* "" = sem pastor separado */
	std::vector<std::string> outros; /* outros canais ou grupos */
};

/* quantas faixas cabem além da Transmissão */
const int PL_FAIXAS_LIVRES = 5;

PlFaixasEscolha pl_faixas_ler(void);
/* guarda no perfil e acerta as faixas da gravação (RecTracks e os nomes); não salva o arquivo do perfil */
void pl_faixas_gravar(const PlFaixasEscolha &escolha);
bool pl_faixas_tem_extra(const PlFaixasEscolha &escolha);
/* o relógio que mantém cada som nas faixas certas (sons novos também) */
void pl_faixas_load(void);
