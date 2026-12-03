/*
 * somun live — efeitos dentro do canal (pedido 05, etapa 2; desenho escolhido por ela em 03/12/2026):
 * embaixo do nome do canal, na janela Som, cada efeito vira uma etiqueta pequena. Clique ajusta, arrastar
 * muda a ordem, botão direito liga/desliga ou tira; "+ efeito" adiciona (lista de efeitos soltos, sem
 * prontos — decisão dela — e "VST do computador…"). A janela de Filtros não é mais usada para o som.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#ifdef __cplusplus
class QWidget;
struct obs_source;

/* A linha de efeitos de um canal. Ela se atualiza sozinha (efeito posto ou tirado em outro lugar). */
QWidget *pl_efeitos_canal_create(QWidget *parent, struct obs_source *canal);
#endif
