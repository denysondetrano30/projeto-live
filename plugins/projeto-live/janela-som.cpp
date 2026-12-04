/*
 * somun live — janela "Som" (veja janela-som.h). Pedido 05, etapa 1 (03/12/2026).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "janela-som.h"
#include "audio-dock.h"
#include "audio-wizard.h"
#include "somun-som.h"
#include "somun-style.h"

#include <obs-module.h>

#include <QDialog>
#include <QFrame>
#include <QStringList>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QShowEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <cstring>
#include <string>
#include <vector>

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

class JanelaSom : public QDialog {
public:
	explicit JanelaSom(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(msg("Som.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		resize(1080, 600);
		setStyleSheet(QString("QDialog { background: %1; }").arg(SOMUN_PANEL));

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(16, 12, 16, 12);
		outer->setSpacing(10);

		/* em cima: o título, os aparelhos ligados e "+ aparelho" */
		auto *topo = new QHBoxLayout();
		topo->setSpacing(8);
		auto *titulo = new QLabel(msg("Som.Title"), this);
		titulo->setStyleSheet("font-size: 16px; font-weight: 600;");
		topo->addWidget(titulo);
		topo->addSpacing(12);
		aparelhos = new QHBoxLayout();
		aparelhos->setSpacing(6);
		topo->addLayout(aparelhos);
		auto *mais = new QPushButton(msg("Som.AddDevice"), this);
		connect(mais, &QPushButton::clicked, this, [this, mais]() { menuAparelho(mais); });
		topo->addWidget(mais);
		topo->addStretch(1);
		taxa = new QLabel(this);
		taxa->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		topo->addWidget(taxa);
		outer->addLayout(topo);

		auto *linha = new QFrame(this);
		linha->setFixedHeight(1);
		linha->setStyleSheet(QString("background: %1;").arg(SOMUN_LINE));
		outer->addWidget(linha);

		/* no meio: um canal por entrada */
		outer->addWidget(pl_audio_janela_create(this), 1);

		/* no canto: o assistente de microfone */
		auto *pe = new QHBoxLayout();
		auto *dica = new QLabel(msg("Som.Hint"), this);
		dica->setWordWrap(true);
		dica->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		pe->addWidget(dica, 1);
		auto *assistente = new QPushButton(msg("Som.Wizard"), this);
		assistente->setAutoDefault(false);
		connect(assistente, &QPushButton::clicked, this, []() { pl_audio_wizard_open(); });
		pe->addWidget(assistente);
		outer->addLayout(pe);

		auto *relogio = new QTimer(this);
		relogio->setInterval(1000);
		connect(relogio, &QTimer::timeout, this, [this]() { atualizarTopo(); });
		relogio->start();
		atualizarTopo();
	}

	~JanelaSom() override { pl_som_salvar(); }

protected:
	/* 03/12: a janela Som não tem botão principal — um Enter aqui não pode abrir o assistente */
	void keyPressEvent(QKeyEvent *e) override
	{
		if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
			e->accept();
			return;
		}
		QDialog::keyPressEvent(e);
	}

	void showEvent(QShowEvent *e) override
	{
		QDialog::showEvent(e);
		for (QPushButton *b : findChildren<QPushButton *>()) {
			b->setAutoDefault(false);
			b->setDefault(false);
		}
	}

private:
	QPushButton *chip(const QString &texto)
	{
		auto *b = new QPushButton(texto, this);
		b->setStyleSheet(QString("QPushButton { background: %1; border: 1px solid %2; border-radius: 12px;"
					 " padding: 3px 12px; }")
					 .arg(QString(SOMUN_PANEL2), QString(SOMUN_LINE2)));
		return b;
	}

	void atualizarTopo()
	{
		int hz = pl_som_taxa();
		taxa->setText(hz > 0 ? msg("Som.Rate").arg(QString::number(hz / 1000.0, 'f', hz % 1000 ? 1 : 0)) : "");

		/* os aparelhos: placas ligadas + som do computador + microfone (se tiver) */
		std::vector<std::pair<QString, QString>> lista; /* texto, driver da placa ("" = não é placa) */
		for (size_t i = 0; i < pl_som_placas_ligadas(); i++) {
			char driver[256];
			char curto[128];
			if (pl_som_placa_ligada_nome(i, driver, sizeof(driver))) {
				pl_som_nome_curto(driver, curto, sizeof(curto));
				lista.emplace_back(QString::fromUtf8(curto), QString::fromUtf8(driver));
			}
		}
		bool computador = false;
		bool microfone = false;
		for (int ch = 1; ch <= 6; ch++) {
			obs_source_t *f = obs_get_output_source(ch);
			if (f) {
				(ch <= 2 ? computador : microfone) = true;
				obs_source_release(f);
			}
		}
		if (computador) {
			lista.emplace_back(msg("Som.FromComputer"), QString());
		}
		if (microfone) {
			lista.emplace_back(msg("Som.FromMic"), QString());
		}

		QStringList agora;
		for (auto &a : lista) {
			agora << a.first + "|" + a.second;
		}
		if (agora == mostrados) {
			return;
		}
		mostrados = agora;
		while (QLayoutItem *item = aparelhos->takeAt(0)) {
			delete item->widget();
			delete item;
		}
		for (auto &a : lista) {
			QPushButton *b = chip(a.first);
			QString driver = a.second;
			if (!driver.isEmpty()) {
				b->setToolTip(msg("Som.CardTip"));
				connect(b, &QPushButton::clicked, this, [this, b, driver]() {
					QMenu menu(this);
					QAction *tirar = menu.addAction(msg("Som.RemoveCard"));
					if (menu.exec(b->mapToGlobal(QPoint(0, b->height()))) == tirar) {
						pl_som_placa_tirar(driver.toUtf8().constData());
						atualizarTopo();
					}
				});
			} else {
				b->setEnabled(false);
			}
			aparelhos->addWidget(b);
		}
	}

	void menuAparelho(QPushButton *botao)
	{
		QMenu menu(this);
		QMenu *placas = menu.addMenu(msg("Som.AddCard"));
		size_t total = pl_som_placas_total();
		if (total == 0) {
			QAction *nada = placas->addAction(msg("Som.NoCard"));
			nada->setEnabled(false);
		}
		for (size_t i = 0; i < total; i++) {
			char driver[256];
			if (!pl_som_placa_nome(i, driver, sizeof(driver))) {
				continue;
			}
			bool ligada = false;
			for (size_t j = 0; j < pl_som_placas_ligadas(); j++) {
				char d[256];
				if (pl_som_placa_ligada_nome(j, d, sizeof(d)) && strcmp(d, driver) == 0) {
					ligada = true;
				}
			}
			QAction *a = placas->addAction(QString::fromUtf8(driver));
			a->setEnabled(!ligada);
			QString nome = QString::fromUtf8(driver);
			connect(a, &QAction::triggered, this, [this, nome]() {
				int n = pl_som_placa_ligar(nome.toUtf8().constData());
				if (n <= 0) {
					QMessageBox::warning(this, msg("Som.Title"), msg("Som.CardFailed"));
				}
				atualizarTopo();
			});
		}
		QAction *mic = menu.addAction(msg("Som.AddMic"));
		connect(mic, &QAction::triggered, this, []() { pl_audio_wizard_open(); });
		menu.exec(botao->mapToGlobal(QPoint(0, botao->height())));
	}

	QHBoxLayout *aparelhos = nullptr;
	QLabel *taxa = nullptr;
	QStringList mostrados;
};

QPointer<JanelaSom> aberta;

} // namespace

void pl_janela_som_open(QWidget *parent)
{
	if (!aberta) {
		aberta = new JanelaSom(parent);
	}
	aberta->show();
	aberta->raise();
	aberta->activateWindow();
}
