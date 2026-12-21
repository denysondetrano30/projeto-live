/*
 * somun live: a cara do somun nas nossas janelas (cores, fonte Outfit e o logo "live.").
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <QString>
#include <QStringList>

class QDialog;
class QDialogButtonBox;
class QLabel;
class QWidget;

/* Cores do somun (as mesmas do site do Diretor). Vermelho só para o que está no ar, atrasado ou erro. */
#define SOMUN_BLACK "#141414"
#define SOMUN_PANEL "#1C1C1C"
#define SOMUN_PANEL2 "#232323"
#define SOMUN_LINE "#2A2A2A"
#define SOMUN_LINE2 "#3A3A3A"
#define SOMUN_TEXT "#F2F2F2"
#define SOMUN_GRAY "#8C8C8C"
#define SOMUN_GRAY2 "#A8A8A8"
#define SOMUN_WHITE "#FFFFFF"
#define SOMUN_RED "#E5483B"
/* 09/12, pedido 08 etapa 3: cor sugerida por tipo de canal ("Clara", escolhida por ela) */
#define SOMUN_COR_VOZES "#4C8DF6"
#define SOMUN_COR_INSTRUMENTOS "#E8A33D"
#define SOMUN_COR_PROGRAMA "#3FB59B"

/* Carrega a Outfit que vem junto com o plugin (uma vez). Devolve o nome da família ("Outfit"), ou o
 * nome da fonte normal do sistema se o arquivo não estiver lá. */
QString somun_font_family();

/* A folha de estilo das nossas janelas grandes (Operar e Acompanhar). */
QString somun_window_style();

/* O logo do app: a palavra em Outfit 800 branca e o ponto vermelho ("live.", "un."...). */
QLabel *somun_brand_label(QWidget *parent, const QString &word, int pixelSize = 22);

/* Deixa um botão com a cara do botão principal (branco, letra preta). */
void somun_make_primary(QWidget *button);

/* Live 12 (ela, 21/12): as nossas confirmações e avisos, no lugar das caixas do Windows.
 * Janela com o nome da ação, uma frase grande (com o nome da coisa), uma frase cinza opcional e os
 * botões à direita; o último é o principal (branco). */

/* Pergunta: Cancelar + ação. Devolve true se escolheu a ação. */
bool somun_ask(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence,
	       const QString &action);

/* Aviso: só o botão OK. */
void somun_tell(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence = QString());

/* Escolha com vários botões (o último é o principal). Devolve o índice, ou -1 se fechou ou cancelou.
 * Um botão chamado "Cancelar" fecha sem escolha. */
int somun_choose(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence,
		 const QStringList &buttons);

/* A mesma janela sem esperar a resposta (para quem precisa abrir e seguir); o resultado vem em
 * finished(int): o índice do botão + 1, ou 0 se cancelou. A janela se apaga sozinha ao fechar. */
QDialog *somun_dialog(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence,
		      const QStringList &buttons);

/* O pé das janelas no padrão: Cancelar (contorno) + Salvar (branco), ou só Fechar (branco). */
void somun_footer(QDialogButtonBox *buttons);
