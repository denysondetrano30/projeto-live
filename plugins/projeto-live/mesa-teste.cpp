/*
 * somun live — mesa de teste (veja mesa-teste.h). Decisões dela (02/12): janelinha dentro do live,
 * só para teste; "pegar no ponto" mostrado com uma setinha ▲/▼ em cima do fader.
 *
 * Ela se liga na central como o aparelho "somun 4F (teste)" (perfil somun 4F: 4 faders, 4 mudos,
 * camadas, cortar e transição). Os faders daqui não se mexem sozinhos, como uma mesa sem motor:
 * depois de trocar de camada (ou se o volume mudar na tela), o fader só assume o canal quando passa
 * pela posição dele. Embaixo, os últimos avisos que a central mandou (para ver a mão dupla).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "mesa-teste.h"
#include "somun-central.h"
#include "somun-style.h"

#include <obs-module.h>

#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>

#include <string>

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

const int FADERS = 4;

class MesaTeste : public QDialog {
public:
	explicit MesaTeste(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(msg("Mesa.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		setMinimumWidth(460);

		aparelho = pl_central_aparelho_ligar("somun 4F (teste)");

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(16, 14, 16, 14);
		outer->setSpacing(10);

		auto *dica = new QLabel(msg("Mesa.Hint"), this);
		dica->setWordWrap(true);
		dica->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		outer->addWidget(dica);

		/* camada */
		auto *linhaCamada = new QHBoxLayout();
		auto *anterior = new QPushButton(QString::fromUtf8("◀"), this);
		auto *proxima = new QPushButton(QString::fromUtf8("▶"), this);
		anterior->setFixedWidth(40);
		proxima->setFixedWidth(40);
		camada = new QLabel(this);
		camada->setAlignment(Qt::AlignCenter);
		linhaCamada->addWidget(anterior);
		linhaCamada->addWidget(camada, 1);
		linhaCamada->addWidget(proxima);
		outer->addLayout(linhaCamada);
		connect(anterior, &QPushButton::clicked, this, [this]() {
			pl_central_camada_mudar(aparelho, -1);
			atualizar();
		});
		connect(proxima, &QPushButton::clicked, this, [this]() {
			pl_central_camada_mudar(aparelho, 1);
			atualizar();
		});

		/* os 4 faders */
		auto *linhaFaders = new QHBoxLayout();
		linhaFaders->setSpacing(12);
		for (int f = 0; f < FADERS; f++) {
			auto *coluna = new QVBoxLayout();
			coluna->setSpacing(6);
			seta[f] = new QLabel(this);
			seta[f]->setAlignment(Qt::AlignCenter);
			seta[f]->setStyleSheet("font-size: 16px;");
			fader[f] = new QSlider(Qt::Vertical, this);
			fader[f]->setRange(0, 1000);
			fader[f]->setMinimumHeight(160);
			nome[f] = new QLabel(this);
			nome[f]->setAlignment(Qt::AlignCenter);
			nome[f]->setMinimumWidth(80);
			mudo[f] = new QPushButton(msg("Mesa.Mute"), this);
			mudo[f]->setCheckable(true);
			coluna->addWidget(seta[f]);
			coluna->addWidget(fader[f], 1, Qt::AlignHCenter);
			coluna->addWidget(nome[f]);
			coluna->addWidget(mudo[f]);
			linhaFaders->addLayout(coluna);
			connect(fader[f], &QSlider::valueChanged, this, [this, f](int v) {
				pl_central_aparelho_fader(aparelho, f, (float)v / 1000.0f);
				atualizar();
			});
			connect(mudo[f], &QPushButton::clicked, this, [this, f]() {
				pl_central_aparelho_botao_mudo(aparelho, f);
				atualizar();
			});
		}
		outer->addLayout(linhaFaders);

		/* cortar e transição */
		auto *linhaCorte = new QHBoxLayout();
		auto *cortar = new QPushButton(msg("Mesa.Cut"), this);
		auto *transicao = new QPushButton(msg("Mesa.Transition"), this);
		somun_make_primary(cortar);
		linhaCorte->addWidget(cortar, 1);
		linhaCorte->addWidget(transicao, 1);
		outer->addLayout(linhaCorte);
		connect(cortar, &QPushButton::clicked, this, [this]() { pl_central_cortar(origem().c_str()); });
		connect(transicao, &QPushButton::clicked, this, [this]() { pl_central_transicao(origem().c_str()); });

		/* avisos */
		auto *titulo = new QLabel(msg("Mesa.Events"), this);
		titulo->setStyleSheet(QString("color: %1; font-size: 11px; letter-spacing: 1px;").arg(SOMUN_GRAY));
		outer->addWidget(titulo);
		log = new QLabel(this);
		log->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		log->setMinimumHeight(110);
		log->setAlignment(Qt::AlignTop | Qt::AlignLeft);
		outer->addWidget(log);

		pl_central_escutar(chegouAviso, this);

		relogio = new QTimer(this);
		relogio->setInterval(250);
		connect(relogio, &QTimer::timeout, this, [this]() { atualizar(); });
		relogio->start();
		atualizar();

		if (aparelho < 0) {
			log->setText(msg("Mesa.Unknown"));
		}
	}

	~MesaTeste() override
	{
		pl_central_parar_de_escutar(chegouAviso, this);
		pl_central_aparelho_desligar(aparelho);
	}

private:
	std::string origem() const { return "aparelho:" + std::to_string(aparelho); }

	/* o aviso pode chegar em qualquer linha: passa para a linha da tela */
	static void chegouAviso(const pl_aviso *aviso, void *data)
	{
		auto *mesa = static_cast<MesaTeste *>(data);
		QString linha = descrever(aviso, mesa->origem());
		if (linha.isEmpty()) {
			return;
		}
		QPointer<MesaTeste> guarda(mesa);
		QMetaObject::invokeMethod(
			mesa,
			[guarda, linha]() {
				if (guarda) {
					guarda->anotar(linha);
				}
			},
			Qt::QueuedConnection);
	}

	static QString descrever(const pl_aviso *a, const std::string &minhaOrigem)
	{
		QString quem = std::string(a->origem) == minhaOrigem ? msg("Mesa.ByMe") : QString::fromUtf8(a->origem);
		QString nome = QString::fromUtf8(a->nome);
		std::string tipo = a->tipo;
		if (tipo == "volume") {
			return QString("%1 · %2 %3 · %4")
				.arg(nome, msg("Mesa.Ev.Volume"))
				.arg(int(a->valor * 100))
				.arg(quem);
		}
		if (tipo == "mudo") {
			return QString("%1 · %2 · %3")
				.arg(nome, msg(a->ligado ? "Mesa.Ev.Muted" : "Mesa.Ev.Unmuted"), quem);
		}
		if (tipo == "ouvir") {
			return QString("%1 · %2 · %3")
				.arg(nome, msg(a->ligado ? "Mesa.Ev.Listen" : "Mesa.Ev.NoListen"), quem);
		}
		if (tipo == "previa" || tipo == "ar") {
			return QString("%1 · %2 · %3")
				.arg(msg(tipo == "previa" ? "Mesa.Ev.Preview" : "Mesa.Ev.Program"), nome, quem);
		}
		if (tipo == "corte" || tipo == "transicao") {
			return QString("%1 · %2").arg(msg(tipo == "corte" ? "Mesa.Ev.Cut" : "Mesa.Ev.Transition"),
						      quem);
		}
		if (tipo == "canais") {
			return msg("Mesa.Ev.Channels");
		}
		return QString();
	}

	void anotar(const QString &linha)
	{
		linhas.prepend(linha);
		while (linhas.size() > 6) {
			linhas.removeLast();
		}
		log->setText(linhas.join("\n"));
	}

	void atualizar()
	{
		if (aparelho < 0) {
			return;
		}
		int total = pl_central_camadas_total(aparelho);
		camada->setText(msg("Mesa.Layer").arg(pl_central_camada(aparelho) + 1).arg(total));
		for (int f = 0; f < FADERS; f++) {
			int i = pl_central_canal_no_fader(aparelho, f);
			char id[64] = {0};
			char n[256] = {0};
			bool tem = i >= 0 && pl_central_canal((size_t)i, id, sizeof(id), n, sizeof(n));
			nome[f]->setText(tem ? QString::fromUtf8(n) : msg("Mesa.Empty"));
			fader[f]->setEnabled(tem);
			mudo[f]->setEnabled(tem);
			bool calado = tem && pl_central_esta_mudo(id);
			if (mudo[f]->isChecked() != calado) {
				mudo[f]->setChecked(calado);
			}
			/* botão "aceso" = canal mudo (como a luz de uma mesa) */
			mudo[f]->setStyleSheet(calado ? QString("background: %1; color: #141414;").arg(SOMUN_WHITE)
						      : "");
			int s = tem ? pl_central_aparelho_seta(aparelho, f) : 0;
			seta[f]->setText(s > 0 ? QString::fromUtf8("▲") : s < 0 ? QString::fromUtf8("▼") : QString());
		}
	}

	int aparelho = -1;
	QLabel *camada = nullptr;
	QLabel *seta[FADERS] = {};
	QSlider *fader[FADERS] = {};
	QLabel *nome[FADERS] = {};
	QPushButton *mudo[FADERS] = {};
	QLabel *log = nullptr;
	QStringList linhas;
	QTimer *relogio = nullptr;
};

QPointer<MesaTeste> aberta;

} // namespace

void pl_mesa_teste_open(QWidget *parent)
{
	if (!aberta) {
		aberta = new MesaTeste(parent);
	}
	aberta->show();
	aberta->raise();
	aberta->activateWindow();
}
