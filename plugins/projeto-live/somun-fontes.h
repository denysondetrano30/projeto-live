/*
 * somun live — pedido 13 (aprovado 26/12, desenho https://claude.ai/artifact/75SGyLGRzeyUqsVpeLGsxv):
 * miniaturas das fontes, a janela "Adicionar fonte" nossa (no lugar da lista do OBS) e o assistente da
 * primeira vez.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <QImage>
#include <QSize>
#include <QString>

#include <functional>

struct obs_source;
class QObject;
class QWidget;

/* Tira uma foto pequena da fonte (no próximo quadro do OBS) e chama "done" na tela, se "context" ainda
 * existir. A imagem vem vazia se a fonte não tem tamanho. */
void pl_snapshot(struct obs_source *source, QSize size, QObject *context, std::function<void(const QImage &)> done);

/* "celular · Ana", "webcam ou placa", "somun tela", "imagem"... (linha de baixo nas Fontes desta entrada). */
QString pl_source_kind(struct obs_source *source);

/* A janela "Adicionar fonte" nossa: põe a fonte escolhida direto nesta entrada (cena). */
void pl_add_source_open(QWidget *parent, struct obs_source *scene);

/* O assistente da primeira vez (reabre pelo ⋯). */
void pl_assistente_open(QWidget *parent);

/* Só na primeira vez (chamado pela abertura). */
extern "C" void pl_assistente_primeira_vez(QWidget *parent);
