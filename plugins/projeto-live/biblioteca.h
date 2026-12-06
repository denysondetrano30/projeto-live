/*
 * somun live (06/12): a biblioteca de arquivos de fora — VST (efeitos de som, .dll) e LUT (cor, .cube/.png).
 *
 * Decisões dela (06/12): uma aba "Plugins" nas Configurações com duas listas (Som e Cor); VST de outras
 * pastas do computador aparecem em cinza (funcionam, mas só sai o que foi adicionado pelo live); o
 * "Instalar um VST…" do "+ efeito" e o Look do modo Cor continuam e o arquivo cai nesta biblioteca.
 *
 * Os arquivos são copiados para %APPDATA%/somun/VST e %APPDATA%/somun/LUT (sem administrador). O obs-vst
 * também procura na pasta VST (ver plugins/obs-vst/obs-vst.cpp, somun_vst_dir).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <QString>

#include <vector>

class QWidget;

enum PlBibTipo { PL_BIB_VST, PL_BIB_LUT };

struct PlBibItem {
	QString nome;        /* o nome mostrado (sem a extensão) */
	QString caminho;     /* o arquivo */
	bool nosso = false;  /* adicionado pelo live: dá para tirar */
	bool bits32 = false; /* só VST: .dll de 32 bits (não abre no live) */
};

/* A pasta da biblioteca (termina em "/"). */
QString pl_bib_pasta(PlBibTipo tipo);

/* 32 = .dll de 32 bits; 64 = ok; 0 = não é um .dll do Windows. */
int pl_bib_dll_bits(const QString &arquivo);

/* Os arquivos que o live enxerga: os da biblioteca primeiro, depois (só VST) os das pastas comuns do
 * Windows. Um mesmo plugin em duas pastas aparece uma vez só. */
std::vector<PlBibItem> pl_bib_lista(PlBibTipo tipo);

/* Escolhe um arquivo (abre a janela se "arquivo" vier vazio), confere se serve e copia para a biblioteca.
 * Avisa a pessoa se não der. Devolve o caminho na biblioteca, ou "" se não entrou. */
QString pl_bib_adicionar(PlBibTipo tipo, QWidget *parent, const QString &arquivo = QString());

/* Tira um arquivo da biblioteca (só os "nossos"). Avisa se estiver em uso. */
bool pl_bib_tirar(PlBibTipo tipo, const PlBibItem &item, QWidget *parent);
