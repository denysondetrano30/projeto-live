/*
 * somun live — janela "Som" (pedido 05, etapa 1; desenho aprovado por ela em 02/12/2026): um lugar só
 * para mexer no som. Em cima os aparelhos ligados e "+ aparelho"; no meio um canal por entrada; no
 * canto o assistente de microfone e a taxa do som. Abre pelo botão "abrir" do painel Som da mesa.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#ifdef __cplusplus
class QWidget;
void pl_janela_som_open(QWidget *parent);
QWidget *pl_mistura_painel(QWidget *parent, bool monitor);
#endif
