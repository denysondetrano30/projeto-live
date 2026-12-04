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
#include "somun-mixes.h"
#include "somun-style.h"

#include <obs-module.h>

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialog>
#include <QPainter>
#include <QSlider>
#include <QFrame>
#include <QStringList>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* ---- a coluna das misturas (etapa 3, 03/12): Transmissão e Fone ---- */

obs_fader_t *curvaMix()
{
	static obs_fader_t *f = obs_fader_create(OBS_FADER_LOG);
	return f;
}

/* medidor em pé: cinza, vermelho só no estouro (igual aos canais) */
class MedidorMix : public QWidget {
public:
	explicit MedidorMix(QWidget *parent) : QWidget(parent)
	{
		setFixedWidth(8);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
	}

	void pico(float db)
	{
		if (!std::isfinite(db)) {
			db = -60.0f;
		}
		db = std::max(-60.0f, std::min(0.0f, db));
		/* sobe na hora e cai devagar */
		float novo = db > atual ? db : std::max(db, atual - 2.0f);
		if (std::abs(novo - atual) > 0.3f) {
			atual = novo;
			update();
		}
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		qreal raio = width() / 2.0;
		p.setBrush(QColor(SOMUN_LINE));
		p.drawRoundedRect(QRectF(rect()), raio, raio);
		int cheio = (int)(height() * (atual + 60.0f) / 60.0f);
		if (cheio > 0) {
			p.setBrush(QColor(atual > -1.0f ? SOMUN_RED : SOMUN_GRAY2));
			p.drawRoundedRect(QRectF(0, height() - cheio, width(), cheio), raio, raio);
		}
	}

private:
	float atual = -60.0f;
};

class Mistura : public QWidget {
public:
	Mistura(QWidget *parent, const QString &titulo, const QString &dica, bool ehFone)
		: QWidget(parent),
		  fone(ehFone)
	{
		auto *col = new QVBoxLayout(this);
		col->setContentsMargins(0, 0, 0, 0);
		col->setSpacing(4);
		auto *linha = new QHBoxLayout();
		linha->addStretch(1);
		fader = new QSlider(Qt::Vertical, this);
		fader->setRange(0, 1000);
		fader->setPageStep(50);
		fader->setFocusPolicy(Qt::NoFocus);
		fader->setMinimumHeight(70);
		fader->setStyleSheet(
			QString("QSlider::groove:vertical { background: %1; width: 8px; border-radius: 4px; }"
				"QSlider::handle:vertical { background: %2; height: 14px; margin: 0 -10px;"
				" border-radius: 3px; }"
				"QSlider::add-page:vertical, QSlider::sub-page:vertical { background: transparent; }")
				.arg(QString(SOMUN_LINE), QString(SOMUN_WHITE)));
		linha->addWidget(fader);
		linha->addSpacing(6);
		medidor = new MedidorMix(this);
		linha->addWidget(medidor);
		linha->addStretch(1);
		col->addLayout(linha, 1);
		auto *nome = new QLabel(titulo, this);
		nome->setAlignment(Qt::AlignCenter);
		nome->setStyleSheet("font-weight: 600;");
		nome->setToolTip(dica);
		col->addWidget(nome);
		valor = new QLabel(this);
		valor->setAlignment(Qt::AlignCenter);
		valor->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		col->addWidget(valor);
		auto *sub = new QLabel(dica, this);
		sub->setAlignment(Qt::AlignCenter);
		sub->setWordWrap(true);
		sub->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY));
		col->addWidget(sub);

		connect(fader, &QSlider::valueChanged, this, [this](int v) {
			if (lendo) {
				return;
			}
			obs_fader_set_deflection(curvaMix(), (float)v / 1000.0f);
			float mul = obs_fader_get_mul(curvaMix());
			fone ? pl_mix_fone_set(mul) : pl_mix_transmissao_set(mul);
			mostrarValor(mul);
		});
		atualizar();
	}

	void atualizar()
	{
		float mul = fone ? pl_mix_fone() : pl_mix_transmissao();
		if (!fader->isSliderDown()) {
			obs_fader_set_mul(curvaMix(), mul);
			int quer = (int)std::lround(obs_fader_get_deflection(curvaMix()) * 1000.0f);
			if (fader->value() != quer) {
				lendo = true;
				fader->setValue(quer);
				lendo = false;
			}
		}
		mostrarValor(mul);
	}

	void medir() { medidor->pico(fone ? pl_mix_pico_fone() : pl_mix_pico_transmissao()); }

private:
	void mostrarValor(float mul)
	{
		float db = obs_mul_to_db(mul);
		QString t =
			(!std::isfinite(db) || db < -95.0f)
				? QString::fromUtf8("−∞")
				: QString("%1 dB").arg(
					  QString::number(db, 'f', 1).replace('.', ',').replace('-', QChar(0x2212)));
		if (valor->text() != t) {
			valor->setText(t);
		}
	}

	bool fone = false;
	bool lendo = false;
	QSlider *fader = nullptr;
	MedidorMix *medidor = nullptr;
	QLabel *valor = nullptr;
};

class JanelaSom : public QDialog {
public:
	explicit JanelaSom(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(msg("Som.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		resize(1320, 640);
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

		/* no meio: um canal por entrada; à direita as duas misturas (etapa 3) */
		auto *meio = new QHBoxLayout();
		meio->setSpacing(14);
		meio->addWidget(pl_audio_janela_create(this), 1);
		auto *divisa = new QFrame(this);
		divisa->setFixedWidth(1);
		divisa->setStyleSheet(QString("background: %1;").arg(SOMUN_LINE));
		meio->addWidget(divisa);
		auto *coluna = new QVBoxLayout();
		coluna->setSpacing(8);
		auto *duas = new QHBoxLayout();
		duas->setSpacing(18);
		transmissao = new Mistura(this, msg("Som.Mix.Stream"), msg("Som.Mix.StreamTip"), false);
		foneMix = new Mistura(this, msg("Som.Mix.Fone"), msg("Som.Mix.FoneMixTip"), true);
		transmissao->setFixedWidth(110);
		foneMix->setFixedWidth(110);
		duas->addWidget(transmissao);
		duas->addWidget(foneMix);
		coluna->addLayout(duas, 1);
		auto *saiPor = new QLabel(msg("Som.Mix.FoneOut"), this);
		saiPor->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY));
		coluna->addWidget(saiPor);
		saidas = new QComboBox(this);
		saidas->setFixedWidth(238);
		coluna->addWidget(saidas);
		atraso = new QLabel(this);
		atraso->setWordWrap(true);
		atraso->setFixedWidth(238);
		atraso->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY));
		coluna->addWidget(atraso);
		meio->addLayout(coluna);
		outer->addLayout(meio, 1);
		connect(saidas, &QComboBox::activated, this, [this](int i) { escolherSaida(i); });

		auto *medidores = new QTimer(this);
		medidores->setInterval(50);
		connect(medidores, &QTimer::timeout, this, [this]() {
			transmissao->medir();
			foneMix->medir();
		});
		medidores->start();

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
		connect(relogio, &QTimer::timeout, this, [this]() {
			atualizarTopo();
			atualizarMisturas();
		});
		relogio->start();
		atualizarTopo();
		atualizarMisturas();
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

	/* as saídas do fone: aparelhos do Windows e, para cada placa ligada, os pares de saídas */
	void atualizarMisturas()
	{
		transmissao->atualizar();
		foneMix->atualizar();

		QStringList textos;
		QStringList dados;
		struct Juntar {
			QStringList *t;
			QStringList *d;
		} juntar{&textos, &dados};
		obs_enum_audio_monitoring_devices(
			[](void *param, const char *nome, const char *id) {
				auto *j = static_cast<Juntar *>(param);
				*j->t << QString::fromUtf8(nome);
				*j->d << QString("w|") + QString::fromUtf8(id);
				return true;
			},
			&juntar);
		for (size_t i = 0; i < pl_som_placas_ligadas(); i++) {
			char driver[256];
			char curto[128];
			if (!pl_som_placa_ligada_nome(i, driver, sizeof(driver))) {
				continue;
			}
			pl_som_nome_curto(driver, curto, sizeof(curto));
			int n = pl_mix_placa_saidas(driver);
			for (int par = 0; par * 2 + 1 < n; par++) {
				textos << QString("%1 · %2 %3/%4")
						  .arg(QString::fromUtf8(curto), msg("Som.Mix.Outputs"))
						  .arg(par * 2 + 1)
						  .arg(par * 2 + 2);
				dados << QString("p|%1|%2").arg(par).arg(QString::fromUtf8(driver));
			}
		}
		QString agora;
		if (pl_mix_fone_pela_placa()) {
			char t[256];
			pl_mix_fone_saida_texto(t, sizeof(t));
			agora = QString::fromUtf8(t);
		} else {
			const char *nome = nullptr;
			const char *id = nullptr;
			obs_get_audio_monitoring_device(&nome, &id);
			agora = QString::fromUtf8(nome ? nome : "");
		}
		if ((textos != saidasTextos || agora != saidaAgora) && !saidas->view()->isVisible()) {
			saidasTextos = textos;
			saidaAgora = agora;
			QSignalBlocker bloqueio(saidas);
			saidas->clear();
			for (int i = 0; i < textos.size(); i++) {
				saidas->addItem(textos[i], dados[i]);
			}
			int atual = saidas->findText(agora);
			if (atual >= 0) {
				saidas->setCurrentIndex(atual);
			}
		}

		int ms = pl_mix_atraso_fone_ms();
		QString t = !pl_mix_fone_pela_placa() ? msg("Som.Mix.DelayWindows")
			    : ms < 0                  ? QString()
						      : msg("Som.Mix.Delay").arg(ms);
		atraso->setText(t);
		/* vermelho só quando passa da meta (15 ms): é "atrasado" */
		atraso->setStyleSheet(QString("color: %1; font-size: 11px;").arg(ms > 15 ? SOMUN_RED : SOMUN_GRAY));
	}

	void escolherSaida(int i)
	{
		QString d = saidas->itemData(i).toString();
		if (d.startsWith("w|")) {
			pl_mix_fone_saida_windows(saidas->itemText(i).toUtf8().constData(),
						  d.mid(2).toUtf8().constData());
		} else if (d.startsWith("p|")) {
			int barra = d.indexOf('|', 2);
			int par = d.mid(2, barra - 2).toInt();
			QString driver = d.mid(barra + 1);
			if (!pl_mix_fone_saida_placa(driver.toUtf8().constData(), par)) {
				QMessageBox::warning(this, msg("Som.Title"), msg("Som.Mix.CardOutFailed"));
			}
		}
		saidasTextos.clear(); /* refaz a lista com a escolha de verdade */
		atualizarMisturas();
	}

	QHBoxLayout *aparelhos = nullptr;
	QLabel *taxa = nullptr;
	QStringList mostrados;
	Mistura *transmissao = nullptr;
	Mistura *foneMix = nullptr;
	QComboBox *saidas = nullptr;
	QLabel *atraso = nullptr;
	QStringList saidasTextos;
	QString saidaAgora;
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
