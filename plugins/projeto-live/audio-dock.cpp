/*
 * Projeto Live: painel "Som", o mixer deitado com o "Ouvir no fone".
 *
 * O problema que isto resolve: a falha mais comum numa live de igreja é o som, e quem está no PC
 * não tem como ouvir o que está saindo, porque o som do salão está tocando. O OBS tem como
 * (o "Monitorar"), mas está escondido em dois lugares diferentes, com três opções de nome confuso.
 * Aqui fica tudo numa faixa só:
 *
 * - um canal por som (a mesa, o telão, cada celular, o som do PC), lado a lado;
 * - em cada um: o nome, o volume, o medidor, o mudo e o botão de fone;
 * - em cima, a escolha do fone e o botão "Ouvir tudo".
 *
 * O botão de fone NÃO muda a live. Ele liga o "monitorar e transmitir" do OBS
 * (OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT), nunca o "monitorar só", que tiraria aquele som da
 * transmissão — o engano clássico de quem mexe nisso na mão.
 *
 * Não existe no OBS um jeito de ouvir a mistura final pronta; "Ouvir tudo" liga o fone em todos os
 * canais de uma vez, que é o mais perto disso.
 *
 * Se o fone escolhido desaparecer (alguém puxou o cabo, o Bluetooth caiu), a escuta é desligada em
 * todos os canais e a faixa avisa, em vez de ficar mandando som para um aparelho que não existe.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "audio-dock.h"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <util/platform.h>

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QSpinBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QAction>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>
#include <QInputDialog>
#include <QLineEdit>

#include <atomic>
#include <algorithm>
#include <cmath>
#include <map>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "phone-source.h"
#include "somun-style.h"
#include "scene-audio.h"
#include "somun-central.h"
#include "somun-som.h"
#include "janela-som.h"
#include "efeitos-canal.h"
#include "somun-mixes.h"

namespace {

#define AUDIO_FILE "escuta.json"

const int CARD_WIDTH = 204;

class AudioDock;

QWidget *dock = nullptr;
std::vector<AudioDock *> instances;

/* ------------------------------------------------------------------------- */
/* Medidor                                                                   */

class Meter : public QWidget {
public:
	explicit Meter(QWidget *parent, bool upright = false) : QWidget(parent), upright(upright)
	{
		if (upright) {
			setFixedWidth(8);
			setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
		} else {
			setFixedHeight(7);
			setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		}
	}

	/* Pico em dB (0 é o máximo; -60 é o silêncio). */
	void setPeak(float db)
	{
		if (!std::isfinite(db)) {
			db = -60.0f;
		}
		db = std::max(-60.0f, std::min(0.0f, db));
		if (std::abs(db - peak) > 0.4f) {
			peak = db;
			update();
		}
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(SOMUN_LINE));
		qreal radius = upright ? width() / 2.0 : height() / 2.0;
		painter.drawRoundedRect(QRectF(rect()), radius, radius);
		float part = (peak + 60.0f) / 60.0f;
		/*
		 * Cinza claro no nível normal e vermelho só quando estoura (decidido por ela em 25/11): na
		 * identidade do somun, vermelho é só "no ar, atrasado ou erro", e estourar é erro.
		 */
		painter.setBrush(QColor(peak > -1.0f ? SOMUN_RED : SOMUN_GRAY2));
		if (upright) {
			int filled = (int)(height() * part);
			if (filled > 0) {
				painter.drawRoundedRect(QRectF(0, height() - filled, width(), filled), radius, radius);
			}
		} else {
			int filled = (int)(width() * part);
			if (filled > 0) {
				painter.drawRoundedRect(QRectF(0, 0, filled, height()), radius, radius);
			}
		}
	}

private:
	bool upright = false;
	float peak = -60.0f;
};

/* ------------------------------------------------------------------------- */
/* Nome que não corta: se não cabe, termina em "…" (03/12: na mesa os nomes saíam cortados) */

class NomeLabel : public QLabel {
public:
	using QLabel::QLabel;
	QSize minimumSizeHint() const override { return QSize(16, QLabel::minimumSizeHint().height()); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		QRect area = contentsRect();
		QString texto = fontMetrics().elidedText(text(), Qt::ElideRight, area.width());
		style()->drawItemText(&painter, area, (int)alignment(), palette(), isEnabled(), texto,
				      foregroundRole());
	}
};

/* abre a janela Som (onde moram os efeitos de cada canal) */
void abrirJanelaSom(QWidget *de)
{
	pl_janela_som_open(de ? de->window() : nullptr);
}

/* 03/12: a curva dos faders do programa (posição 0–1 <-> volume), para o volume do fone */
obs_fader_t *curva()
{
	static obs_fader_t *f = obs_fader_create(OBS_FADER_LOG);
	return f;
}

float posicaoParaVolume(float posicao)
{
	obs_fader_set_deflection(curva(), posicao);
	return obs_fader_get_mul(curva());
}

float volumeParaPosicao(float mul)
{
	obs_fader_set_mul(curva(), mul);
	return obs_fader_get_deflection(curva());
}

/* "−3,0 dB" do jeito do desenho da mesa (vírgula e o sinal de menos tipográfico) */
QString textoDb(float mul)
{
	float db = obs_mul_to_db(mul);
	if (!std::isfinite(db) || db < -95.0f) {
		return QString::fromUtf8("−∞");
	}
	return QString("%1 dB").arg(QString::number(db, 'f', 1).replace('.', ',').replace('-', QChar(0x2212)));
}

/* este som está num canal global (1–6 ou da placa)? */
bool ehGlobal(obs_source_t *fonte)
{
	for (int ch = 1; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		if (!pl_som_canal_global(ch)) {
			continue;
		}
		obs_source_t *g = obs_get_output_source(ch);
		bool igual = g == fonte;
		obs_source_release(g);
		if (igual) {
			return true;
		}
	}
	return false;
}

/* 05/12, pedido 07: os efeitos de um som do Programa (Projeção, vídeo, som do computador), que não
 * mora na janela Som: uma janelinha só com a linha de efeitos dele */
void abrirEfeitos(QWidget *de, obs_source_t *fonte)
{
	auto *janela = new QDialog(de ? de->window() : nullptr);
	janela->setAttribute(Qt::WA_DeleteOnClose);
	janela->setWindowTitle(
		QString::fromUtf8(obs_module_text("Som.FxTitle")).arg(QString::fromUtf8(obs_source_get_name(fonte))));
	janela->setMinimumWidth(300);
	auto *col = new QVBoxLayout(janela);
	col->setContentsMargins(14, 12, 14, 12);
	col->addWidget(pl_efeitos_canal_create(janela, fonte));
	col->addStretch(1);
	janela->show();
}

/* 05/12, pedido 07 etapa 2: "Agrupar" — escolher os canais (e o nome, se o grupo é novo). Com grupoId,
 * muda os canais de um grupo que já existe. Um canal fica em um grupo só: marcar um canal de outro grupo
 * o tira de lá. */
void dialogoAgrupar(QWidget *de, const std::string &grupoId, const std::string &canalInicial)
{
	PlGrupo atual;
	bool novo = grupoId.empty() || !pl_mix_grupo_achar(grupoId.c_str(), atual);
	QDialog dialogo(de ? de->window() : nullptr);
	dialogo.setWindowTitle(QString::fromUtf8(obs_module_text(novo ? "Som.Agrupar" : "Som.GrupoCanais")));
	dialogo.setMinimumWidth(320);
	auto *col = new QVBoxLayout(&dialogo);
	col->setContentsMargins(16, 14, 16, 12);
	col->setSpacing(8);
	QLineEdit *nome = nullptr;
	if (novo) {
		col->addWidget(new QLabel(QString::fromUtf8(obs_module_text("Som.GrupoNome")), &dialogo));
		nome = new QLineEdit(&dialogo);
		nome->setPlaceholderText(QString::fromUtf8(obs_module_text("Som.GrupoNomeEx")));
		col->addWidget(nome);
	}
	auto *dica = new QLabel(QString::fromUtf8(obs_module_text("Som.AgruparDica")), &dialogo);
	dica->setWordWrap(true);
	dica->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
	col->addWidget(dica);
	std::vector<std::pair<QCheckBox *, std::string>> caixas;
	std::vector<PlGrupo> todos = pl_mix_grupos();
	for (obs_source_t *f : pl_mix_lista_fisicos()) {
		std::string uuid = obs_source_get_uuid(f);
		QString texto = QString::fromUtf8(obs_source_get_name(f));
		std::string dono = pl_mix_grupo_do_canal(uuid.c_str());
		if (!dono.empty() && dono != grupoId) {
			for (const PlGrupo &g : todos) {
				if (g.id == dono) {
					texto += QString::fromUtf8(" · ") + QString::fromUtf8(g.nome.c_str());
				}
			}
		}
		auto *caixa = new QCheckBox(texto, &dialogo);
		caixa->setChecked(novo ? uuid == canalInicial
				       : std::find(atual.canais.begin(), atual.canais.end(), uuid) !=
						  atual.canais.end());
		col->addWidget(caixa);
		caixas.emplace_back(caixa, uuid);
		obs_source_release(f);
	}
	auto *botoes = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialogo);
	QObject::connect(botoes, &QDialogButtonBox::accepted, &dialogo, &QDialog::accept);
	QObject::connect(botoes, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
	col->addWidget(botoes);
	if (nome) {
		nome->setFocus();
	}
	if (dialogo.exec() != QDialog::Accepted) {
		return;
	}
	std::vector<std::string> escolhidos;
	for (auto &c : caixas) {
		if (c.first->isChecked()) {
			escolhidos.push_back(c.second);
		}
	}
	if (novo) {
		QString n = nome->text().trimmed();
		if (n.isEmpty()) {
			n = QString::fromUtf8(obs_module_text("Som.GrupoNomePadrao"));
		}
		if (!escolhidos.empty()) {
			pl_mix_grupo_criar(n.toUtf8().constData(), escolhidos);
		}
	} else {
		/* manter também os canais do grupo que não estão ligados agora (não aparecem na lista) */
		for (const std::string &c : atual.canais) {
			bool listado = std::any_of(caixas.begin(), caixas.end(),
						   [&](const std::pair<QCheckBox *, std::string> &p) {
							   return p.second == c;
						   });
			if (!listado) {
				escolhidos.push_back(c);
			}
		}
		pl_mix_grupo_canais_set(grupoId.c_str(), escolhidos);
	}
}

/* ------------------------------------------------------------------------- */
/* 09/12, pedido 08 etapa 3: o pan (botão redondo). Arrastar para cima/baixo; dois cliques = centro. */

class Knob : public QWidget {
public:
	explicit Knob(QWidget *parent) : QWidget(parent)
	{
		setFixedSize(28, 28);
		setCursor(Qt::SizeVerCursor);
	}

	std::function<void(float)> mudou; /* -1 (esquerda) a 1 (direita) */

	float valor() const { return atual; }
	bool arrastando() const { return segurando; }
	void setValor(float v)
	{
		v = std::max(-1.0f, std::min(1.0f, v));
		if (std::abs(v - atual) > 0.001f) {
			atual = v;
			atualizarDica();
			update();
		}
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
		p.setPen(QPen(QColor(SOMUN_LINE2), 1));
		p.setBrush(QColor(SOMUN_LINE));
		p.drawEllipse(r);
		p.translate(r.center());
		p.rotate(atual * 135.0);
		p.setPen(QPen(QColor(SOMUN_TEXT), 2, Qt::SolidLine, Qt::RoundCap));
		p.drawLine(QPointF(0, -3), QPointF(0, -r.height() / 2 + 3));
	}
	void mousePressEvent(QMouseEvent *e) override
	{
		segurando = true;
		yInicio = e->position().y();
		vInicio = atual;
	}
	void mouseMoveEvent(QMouseEvent *e) override
	{
		if (!segurando) {
			return;
		}
		float v = vInicio + (float)(yInicio - e->position().y()) / 80.0f;
		/* encosta no centro (fácil de achar o meio) */
		if (std::abs(v) < 0.04f) {
			v = 0.0f;
		}
		mudar(v);
	}
	void mouseReleaseEvent(QMouseEvent *) override { segurando = false; }
	void mouseDoubleClickEvent(QMouseEvent *) override { mudar(0.0f); }
	void wheelEvent(QWheelEvent *e) override { mudar(atual + (e->angleDelta().y() > 0 ? 0.05f : -0.05f)); }

private:
	void mudar(float v)
	{
		setValor(v);
		if (mudou) {
			mudou(atual);
		}
	}
	void atualizarDica()
	{
		int pct = (int)std::lround(std::abs(atual) * 100.0f);
		QString lado = pct == 0 ? QStringLiteral("C") : QString("%1 %2").arg(atual < 0 ? "L" : "R").arg(pct);
		setToolTip(QString::fromUtf8(obs_module_text("Som.PanTip")) + QStringLiteral(" · ") + lado);
	}

	float atual = 0.0f;
	bool segurando = false;
	double yInicio = 0.0;
	float vInicio = 0.0f;
};

/* ------------------------------------------------------------------------- */
/* Um canal                                                                  */

class Card : public QFrame {
public:
	explicit Card(QWidget *parent, bool upright = false, bool janela = false)
		: QFrame(parent),
		  upright(upright || janela),
		  janela(janela)
	{
		upright = this->upright; /* o parâmetro tem o mesmo nome do campo */
		if (this->upright) {
			buildUpright();
			return;
		}
		setFrameShape(QFrame::StyledPanel);
		setFixedWidth(CARD_WIDTH);

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(8, 6, 8, 6);
		outer->setSpacing(5);

		auto *top = new QHBoxLayout();
		top->setContentsMargins(0, 0, 0, 0);
		top->setSpacing(6);
		name = new QLabel(this);
		name->setStyleSheet("font-weight: 600;");
		top->addWidget(name, 1);
		outer->addLayout(top);

		/* Parte H1: o fader de volume, com o valor em dB do lado (o mesmo do mixer do OBS). */
		auto *faderRow = new QHBoxLayout();
		faderRow->setContentsMargins(0, 0, 0, 0);
		faderRow->setSpacing(6);
		slider = new QSlider(Qt::Horizontal, this);
		slider->setRange(0, 1000);
		slider->setPageStep(50);
		slider->setFocusPolicy(Qt::NoFocus);
		volume = new QLabel(this);
		volume->setStyleSheet("color: #8d8d98;");
		volume->setMinimumWidth(52);
		volume->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		faderRow->addWidget(slider, 1);
		faderRow->addWidget(volume);
		outer->addLayout(faderRow);
		connect(slider, &QSlider::valueChanged, this, [this](int value) {
			if (fader && !syncing) {
				pl_central_volume(uuid().c_str(), (float)value / 1000.0f, PL_ORIGEM_TELA);
			}
		});

		/*
		 * Botão direito no canal (parte H1, ajustado em 23/11 a pedido dela): abre direto a janela
		 * de filtros do próprio OBS, com todos os filtros (ela preferiu uma janela só à nossa
		 * janela simplificada). Mono, balanço e atraso ficam nos ajustes avançados do OBS.
		 */
		setContextMenuPolicy(Qt::CustomContextMenu);
		connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
			QMenu menu(this);
			QAction *filters = menu.addAction(QString::fromUtf8(obs_module_text("AudioFilters.Menu")));
			QAction *advanced =
				menu.addAction(QString::fromUtf8(obs_module_text("AudioFilters.AdvancedMenu")));
			QAction *chosen = menu.exec(mapToGlobal(pos));
			if (chosen == filters) {
				abrirJanelaSom(this); /* 03/12: os efeitos moram no canal, na janela Som */
			} else if (chosen == advanced) {
				auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
				QAction *open = main ? main->findChild<QAction *>("actionAdvAudioProperties") : nullptr;
				if (open) {
					open->trigger();
				}
			}
		});

		meter = new Meter(this);
		outer->addWidget(meter);

		tag = new QLabel(this);
		tag->setStyleSheet("color: #8d8d98;");
		outer->addWidget(tag);

		/* Só nos sons globais: este som toca na cena que está no ar? */
		scenePlay = new QCheckBox(QString::fromUtf8(obs_module_text("Audio.InScene")), this);
		scenePlay->setToolTip(QString::fromUtf8(obs_module_text("Audio.InScene.Tip")));
		scenePlay->setVisible(false);
		outer->addWidget(scenePlay);
		connect(scenePlay, &QCheckBox::clicked, this, [this](bool on) {
			obs_source_t *scene = obs_frontend_get_current_scene();
			obs_source_t *target = obs_weak_source_get_source(source);
			if (scene && target) {
				pl_scene_audio_set_silenced(scene, obs_source_get_name(target), !on);
			}
			obs_source_release(target);
			obs_source_release(scene);
		});

		auto *bottom = new QHBoxLayout();
		bottom->setContentsMargins(0, 0, 0, 0);
		bottom->setSpacing(5);
		mute = new QPushButton(QString::fromUtf8(obs_module_text("Audio.Mute")), this);
		mute->setCheckable(true);
		mute->setFixedHeight(24);
		phone = new QPushButton(QString::fromUtf8(obs_module_text("Audio.Listen")), this);
		phone->setCheckable(true);
		phone->setFixedHeight(24);
		phone->setToolTip(QString::fromUtf8(obs_module_text("Audio.Listen.Tip")));
		bottom->addWidget(mute, 1);
		bottom->addWidget(phone, 1);
		outer->addLayout(bottom);

		connect(mute, &QPushButton::clicked, this,
			[this](bool on) { pl_central_mudo(uuid().c_str(), on, PL_ORIGEM_TELA); });
		connect(phone, &QPushButton::clicked, this, [this](bool on) { setListening(on); });
	}

	~Card() override { detach(); }

	/*
	 * Canal em pé (a mesa do somun live, desenho de 24/11): o fader e o medidor colado do lado, o
	 * nome e o valor em dB embaixo. Clicar no nome cala/volta; mudo = nome apagado e "mudo" no lugar
	 * do dB. O resto (fone, filtros, toca nesta entrada) fica no botão direito.
	 */
	/*
	 * 09/12, pedido 08 etapa 3: a faixa da janela Som com cara de Reaper (desenho aprovado por ela, cores
	 * "Clara"): faixinha de cor, caixa de efeitos, pan, fader + medidor, dB, M e S, nome em até duas linhas
	 * e de onde vem. O fone do canal e a cor ficam no botão direito.
	 */
	void buildFaixa()
	{
		setFixedWidth(76);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
		setObjectName("somunFaixa");
		setStyleSheet(QString("QFrame#somunFaixa { background: %1; border-radius: 6px; }").arg(SOMUN_PANEL2));
		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(5, 6, 5, 6);
		outer->setSpacing(6);

		corFaixa = new QFrame(this);
		corFaixa->setFixedHeight(5);
		outer->addWidget(corFaixa);

		caixaFx = new QScrollArea(this);
		caixaFx->setObjectName("somunFx");
		caixaFx->setFixedHeight(84);
		caixaFx->setWidgetResizable(true);
		caixaFx->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		caixaFx->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		caixaFx->setStyleSheet(QString("QScrollArea#somunFx { background: %1; border: 1px solid %2;"
					       " border-radius: 4px; }"
					       "QScrollArea#somunFx > QWidget > QWidget { background: transparent; }")
					       .arg(QString(SOMUN_BLACK), QString(SOMUN_LINE)));
		outer->addWidget(caixaFx);

		pan = new Knob(this);
		auto *panLinha = new QHBoxLayout();
		panLinha->setContentsMargins(0, 0, 0, 0);
		panLinha->addStretch(1);
		panLinha->addWidget(pan);
		panLinha->addStretch(1);
		outer->addLayout(panLinha);
		pan->mudou = [this](float v) {
			obs_source_t *target = obs_weak_source_get_source(source);
			if (target) {
				obs_source_set_balance_value(target, (v + 1.0f) / 2.0f);
				obs_source_release(target);
				pl_som_salvar();
			}
		};

		auto *faderRow = new QHBoxLayout();
		faderRow->setContentsMargins(0, 0, 0, 0);
		faderRow->setSpacing(6);
		faderRow->addStretch(1);
		slider = new QSlider(Qt::Vertical, this);
		slider->setRange(0, 1000);
		slider->setPageStep(50);
		slider->setFocusPolicy(Qt::NoFocus);
		slider->setMinimumHeight(70);
		slider->setStyleSheet(
			QString("QSlider::groove:vertical { background: %1; width: 8px; border-radius: 4px; }"
				"QSlider::handle:vertical { background: %2; height: 14px; margin: 0 -9px;"
				" border-radius: 3px; }"
				"QSlider::add-page:vertical, QSlider::sub-page:vertical { background: transparent; }")
				.arg(QString(SOMUN_LINE))
				.arg(QString(SOMUN_WHITE)));
		faderRow->addWidget(slider);
		meter = new Meter(this, true);
		faderRow->addWidget(meter);
		faderRow->addStretch(1);
		outer->addLayout(faderRow, 1);
		connect(slider, &QSlider::valueChanged, this, [this](int value) {
			if (fader && !syncing) {
				pl_central_volume(uuid().c_str(), (float)value / 1000.0f, PL_ORIGEM_TELA);
			}
		});

		volume = new NomeLabel(this);
		volume->setAlignment(Qt::AlignCenter);
		volume->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY2));
		outer->addWidget(volume);

		/* M (mudo) e S (solo no fone): aceso = branco com letra preta (vermelho é só para o que está no ar) */
		const QString botao =
			QString("QPushButton { background: %1; border: 1px solid %2; border-radius: 3px; color: %3;"
				" font-size: 11px; font-weight: 700; }"
				"QPushButton:checked { background: %4; border-color: %4; color: %5; }")
				.arg(QString(SOMUN_PANEL2), QString(SOMUN_LINE2), QString(SOMUN_GRAY2),
				     QString(SOMUN_WHITE), QString(SOMUN_BLACK));
		auto *ms = new QHBoxLayout();
		ms->setContentsMargins(0, 0, 0, 0);
		ms->setSpacing(4);
		mute = new QPushButton(QStringLiteral("M"), this);
		mute->setCheckable(true);
		mute->setFixedHeight(22);
		mute->setAutoDefault(false);
		mute->setFocusPolicy(Qt::NoFocus);
		mute->setToolTip(QString::fromUtf8(obs_module_text("Audio.Mute")));
		mute->setStyleSheet(botao);
		solo = new QPushButton(QStringLiteral("S"), this);
		solo->setCheckable(true);
		solo->setFixedHeight(22);
		solo->setAutoDefault(false);
		solo->setFocusPolicy(Qt::NoFocus);
		solo->setToolTip(QString::fromUtf8(obs_module_text("Som.SoloTip")));
		solo->setStyleSheet(botao);
		ms->addWidget(mute, 1);
		ms->addWidget(solo, 1);
		outer->addLayout(ms);
		connect(mute, &QPushButton::clicked, this,
			[this](bool on) { pl_central_mudo(uuid().c_str(), on, PL_ORIGEM_TELA); });
		connect(solo, &QPushButton::clicked, this, [this](bool on) { pl_mix_solo_set(uuid().c_str(), on); });

		/* o nome inteiro, em até duas linhas (sem "StudioLiv…") */
		name = new QLabel(this);
		name->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
		name->setWordWrap(true);
		name->setStyleSheet("font-size: 12px; font-weight: 600;");
		name->setFixedHeight(QFontMetrics(name->font()).lineSpacing() * 2 + 4);
		name->setCursor(Qt::IBeamCursor);
		name->setToolTip(QString::fromUtf8(obs_module_text("Som.RenameHint")));
		outer->addWidget(name);
		origem = new NomeLabel(this);
		origem->setAlignment(Qt::AlignCenter);
		origem->setStyleSheet(QString("color: %1; font-size: 10px;").arg(SOMUN_GRAY));
		outer->addWidget(origem);
		name->installEventFilter(this);

		phone = new QPushButton(this);
		phone->setCheckable(true);
		phone->hide();
		tag = new QLabel(this);
		tag->hide();
		scenePlay = new QCheckBox(this);
		scenePlay->hide();

		setContextMenuPolicy(Qt::CustomContextMenu);
		connect(this, &QWidget::customContextMenuRequested, this,
			[this](const QPoint &pos) { uprightMenu(pos); });
	}

	void buildUpright()
	{
		if (janela) {
			buildFaixa();
			return;
		}
		setMinimumWidth(64);
		setMaximumWidth(128);
		setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(4, 4, 4, 2);
		outer->setSpacing(4);

		auto *faderRow = new QHBoxLayout();
		faderRow->setContentsMargins(0, 0, 0, 0);
		faderRow->setSpacing(6);
		faderRow->addStretch(1);
		slider = new QSlider(Qt::Vertical, this);
		slider->setRange(0, 1000);
		slider->setPageStep(50);
		slider->setFocusPolicy(Qt::NoFocus);
		slider->setMinimumHeight(70);
		slider->setStyleSheet(
			QString("QSlider::groove:vertical { background: %1; width: 8px; border-radius: 4px; }"
				"QSlider::handle:vertical { background: %2; height: 14px; margin: 0 -10px;"
				" border-radius: 3px; }"
				"QSlider::add-page:vertical, QSlider::sub-page:vertical { background: transparent; }")
				.arg(QString(SOMUN_LINE))
				.arg(QString(SOMUN_WHITE)));
		faderRow->addWidget(slider);
		meter = new Meter(this, true);
		faderRow->addWidget(meter);
		faderRow->addStretch(1);
		outer->addLayout(faderRow, 1);
		connect(slider, &QSlider::valueChanged, this, [this](int value) {
			if (fader && !syncing) {
				pl_central_volume(uuid().c_str(), (float)value / 1000.0f, PL_ORIGEM_TELA);
			}
		});

		name = new NomeLabel(this);
		name->setAlignment(Qt::AlignCenter);
		name->setCursor(Qt::PointingHandCursor);
		name->setToolTip(QString::fromUtf8(obs_module_text("Audio.UprightHint")));
		outer->addWidget(name);
		volume = new NomeLabel(this);
		volume->setAlignment(Qt::AlignCenter);
		volume->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		outer->addWidget(volume);
		name->installEventFilter(this);
		volume->installEventFilter(this);

		/* Os botões existem (o resto do código usa), mas na mesa moram no botão direito. */
		mute = new QPushButton(this);
		mute->setCheckable(true);
		mute->hide();
		phone = new QPushButton(this);
		phone->setCheckable(true);
		phone->hide();

		/* 03/12, janela Som: de onde vem o som, Mudo e Ouvir à vista; dois cliques no nome trocam o nome. */
		if (janela) {
			name->setCursor(Qt::IBeamCursor);
			name->setToolTip(QString::fromUtf8(obs_module_text("Som.RenameHint")));
			origem = new NomeLabel(this);
			origem->setAlignment(Qt::AlignCenter);
			origem->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY));
			outer->addWidget(origem);
			mute->setText(QString::fromUtf8(obs_module_text("Audio.Mute")));
			mute->setFixedHeight(24);
			mute->setAutoDefault(false);
			phone->setAutoDefault(false);
			mute->show();
			outer->addWidget(mute);
			connect(mute, &QPushButton::clicked, this,
				[this](bool on) { pl_central_mudo(uuid().c_str(), on, PL_ORIGEM_TELA); });
			/* 03/12, etapa 3: volume próprio deste canal no fone (decisão dela); 0 = fora do fone */
			auto *foneLinha = new QHBoxLayout();
			foneLinha->setContentsMargins(0, 0, 0, 0);
			foneLinha->setSpacing(4);
			auto *foneRotulo = new QLabel(QString::fromUtf8(obs_module_text("Som.Mix.FoneShort")), this);
			foneRotulo->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY));
			foneLinha->addWidget(foneRotulo);
			foneNivel = new QSlider(Qt::Horizontal, this);
			foneNivel->setRange(0, 1000);
			foneNivel->setPageStep(50);
			foneNivel->setFocusPolicy(Qt::NoFocus);
			foneNivel->setToolTip(QString::fromUtf8(obs_module_text("Som.Mix.FoneTip")));
			foneLinha->addWidget(foneNivel, 1);
			outer->addLayout(foneLinha);
			connect(foneNivel, &QSlider::valueChanged, this, [this](int v) {
				if (syncing) {
					return;
				}
				obs_source_t *target = obs_weak_source_get_source(source);
				if (!target) {
					return;
				}
				if (v > 0) {
					obs_source_set_monitoring_volume(target, posicaoParaVolume((float)v / 1000.0f));
				}
				bool ligado = obs_source_get_monitoring_enabled(target);
				obs_source_release(target);
				if ((v > 0) != ligado) {
					setListening(v > 0);
				}
				pl_som_salvar();
			});
		}
		tag = new QLabel(this);
		tag->hide();
		scenePlay = new QCheckBox(this);
		scenePlay->hide();

		setContextMenuPolicy(Qt::CustomContextMenu);
		connect(this, &QWidget::customContextMenuRequested, this,
			[this](const QPoint &pos) { uprightMenu(pos); });
	}

	/* 04/12: apertar para falar / calar deste canal, com o tempo de soltar */
	void apertarParaFalar()
	{
		obs_source_t *target = obs_weak_source_get_source(source);
		if (!target) {
			return;
		}
		QDialog dialogo(this);
		dialogo.setWindowTitle(QString::fromUtf8(obs_module_text("Settings.PushTitle")));
		auto *col = new QVBoxLayout(&dialogo);
		auto *dica = new QLabel(QString::fromUtf8(obs_module_text("Settings.PushHint")), &dialogo);
		dica->setWordWrap(true);
		dica->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		col->addWidget(dica);
		auto linha = [&](const char *texto, bool ligado, int atraso, QCheckBox *&caixa, QSpinBox *&tempo) {
			auto *row = new QHBoxLayout();
			caixa = new QCheckBox(QString::fromUtf8(obs_module_text(texto)), &dialogo);
			caixa->setChecked(ligado);
			tempo = new QSpinBox(&dialogo);
			tempo->setRange(0, 10000);
			tempo->setSingleStep(100);
			tempo->setSuffix(QStringLiteral(" ms"));
			tempo->setPrefix(QString::fromUtf8(obs_module_text("Settings.PushDelay")) + " ");
			tempo->setValue(atraso);
			row->addWidget(caixa);
			row->addWidget(tempo);
			row->addStretch(1);
			col->addLayout(row);
		};
		QCheckBox *falar, *calar;
		QSpinBox *tempoFalar, *tempoCalar;
		linha("Settings.PushTalk", obs_source_push_to_talk_enabled(target),
		      (int)obs_source_get_push_to_talk_delay(target), falar, tempoFalar);
		linha("Settings.PushMute", obs_source_push_to_mute_enabled(target),
		      (int)obs_source_get_push_to_mute_delay(target), calar, tempoCalar);
		auto *botoes = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialogo);
		connect(botoes, &QDialogButtonBox::accepted, &dialogo, &QDialog::accept);
		connect(botoes, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
		col->addWidget(botoes);
		if (dialogo.exec() == QDialog::Accepted) {
			obs_source_enable_push_to_talk(target, falar->isChecked());
			obs_source_set_push_to_talk_delay(target, (uint64_t)tempoFalar->value());
			obs_source_enable_push_to_mute(target, calar->isChecked());
			obs_source_set_push_to_mute_delay(target, (uint64_t)tempoCalar->value());
			pl_som_salvar();
			obs_frontend_save();
		}
		obs_source_release(target);
	}

	/* 03/12, janela Som: trocar o nome do canal (ex.: "UMC · 1" vira "Pastor") */
	void renomear()
	{
		obs_source_t *target = obs_weak_source_get_source(source);
		if (!target) {
			return;
		}
		bool ok = false;
		QString novo = QInputDialog::getText(this, QString::fromUtf8(obs_module_text("Som.RenameTitle")),
						     QString::fromUtf8(obs_module_text("Som.RenameLabel")),
						     QLineEdit::Normal, QString::fromUtf8(obs_source_get_name(target)),
						     &ok)
				       .trimmed();
		if (ok && !novo.isEmpty()) {
			obs_source_set_name(target, novo.toUtf8().constData());
			name->setText(novo);
			pl_som_salvar();
		}
		obs_source_release(target);
	}

	/* 02/12: o id fixo do canal (uuid da fonte) para a central de comandos */
	std::string uuid() const
	{
		obs_source_t *target = obs_weak_source_get_source(source);
		std::string id = target ? obs_source_get_uuid(target) : "";
		obs_source_release(target);
		return id;
	}

	void toggleMute()
	{
		pl_central_alternar_mudo(uuid().c_str(), PL_ORIGEM_TELA);
		refresh();
	}

	void uprightMenu(const QPoint &pos)
	{
		QMenu menu(this);
		QAction *muteAction = menu.addAction(QString::fromUtf8(obs_module_text("Audio.Mute")));
		muteAction->setCheckable(true);
		muteAction->setChecked(mute->isChecked());
		QAction *listen = menu.addAction(QString::fromUtf8(obs_module_text("Audio.ListenMenu")));
		listen->setCheckable(true);
		listen->setChecked(phone->isChecked());
		QAction *inScene = nullptr;
		if (isGlobal) {
			inScene = menu.addAction(QString::fromUtf8(obs_module_text("Audio.InScene")));
			inScene->setCheckable(true);
			inScene->setChecked(scenePlay->isChecked());
			inScene->setToolTip(QString::fromUtf8(obs_module_text("Audio.InScene.Tip")));
		}
		/* 04/12: apertar para falar / calar (veio das Configurações › Som do computador) */
		QAction *push = menu.addAction(QString::fromUtf8(obs_module_text("Som.PushMenu")));
		/* 04/12: na janela Som, tirar o canal (aparelho do computador ou uma entrada da placa) */
		QAction *tirarCanal = janela ? menu.addAction(QString::fromUtf8(obs_module_text("Som.RemoveChannel")))
					     : nullptr;
		/* 05/12, pedido 07 etapa 2: grupos (só na janela Som) */
		QAction *agrupar = nullptr;
		QAction *tirarGrupo = nullptr;
		std::string meuGrupo;
		if (janela) {
			menu.addSeparator();
			meuGrupo = pl_mix_grupo_do_canal(uuid().c_str());
			PlGrupo g;
			if (!meuGrupo.empty() && pl_mix_grupo_achar(meuGrupo.c_str(), g)) {
				tirarGrupo = menu.addAction(QString::fromUtf8(obs_module_text("Som.GrupoTirar"))
								    .arg(QString::fromUtf8(g.nome.c_str())));
			}
			agrupar = menu.addAction(QString::fromUtf8(obs_module_text("Som.Agrupar")));
		}
		/* 09/12, etapa 3: na faixa, o volume do fone e a cor moram aqui */
		std::vector<std::pair<QAction *, std::string>> cores;
		if (janela && caixaFx) {
			menu.addSeparator();
			auto *foneCaixa = new QWidget(&menu);
			auto *foneLinha = new QHBoxLayout(foneCaixa);
			foneLinha->setContentsMargins(12, 4, 12, 4);
			foneLinha->setSpacing(8);
			foneLinha->addWidget(
				new QLabel(QString::fromUtf8(obs_module_text("Som.Mix.FoneShort")), foneCaixa));
			auto *nivel = new QSlider(Qt::Horizontal, foneCaixa);
			nivel->setRange(0, 1000);
			nivel->setMinimumWidth(140);
			obs_source_t *alvo = obs_weak_source_get_source(source);
			if (alvo) {
				nivel->setValue(
					obs_source_get_monitoring_enabled(alvo)
						? std::max(1, (int)std::lround(
								      volumeParaPosicao(
									      obs_source_get_monitoring_volume(alvo)) *
								      1000.0f))
						: 0);
			}
			obs_source_release(alvo);
			foneLinha->addWidget(nivel, 1);
			connect(nivel, &QSlider::valueChanged, this, [this](int v) {
				obs_source_t *target = obs_weak_source_get_source(source);
				if (!target) {
					return;
				}
				if (v > 0) {
					obs_source_set_monitoring_volume(target, posicaoParaVolume((float)v / 1000.0f));
				}
				bool ligado = obs_source_get_monitoring_enabled(target);
				obs_source_release(target);
				if ((v > 0) != ligado) {
					setListening(v > 0);
				}
				pl_som_salvar();
			});
			auto *foneAcao = new QWidgetAction(&menu);
			foneAcao->setDefaultWidget(foneCaixa);
			menu.addAction(foneAcao);
			QMenu *corMenu = menu.addMenu(QString::fromUtf8(obs_module_text("Som.Cor")));
			obs_source_t *t = obs_weak_source_get_source(source);
			bool escolhida = pl_som_cor_escolhida(t);
			std::string atual = pl_som_cor(t);
			obs_source_release(t);
			for (const char *c : {"", "vozes", "instrumentos", "programa"}) {
				const char *chave = !*c                              ? "Som.CorAuto"
						    : strcmp(c, "vozes") == 0        ? "Som.CorVozes"
						    : strcmp(c, "instrumentos") == 0 ? "Som.CorInstrumentos"
										     : "Som.CorPrograma";
				QAction *a = corMenu->addAction(QString::fromUtf8(obs_module_text(chave)));
				a->setCheckable(true);
				a->setChecked(*c ? (escolhida && atual == c) : !escolhida);
				if (*c) {
					QPixmap amostra(12, 12);
					amostra.fill(QColor(pl_som_cor_hex(c)));
					a->setIcon(QIcon(amostra));
				}
				cores.emplace_back(a, c);
			}
		}
		menu.addSeparator();
		QAction *filters = menu.addAction(QString::fromUtf8(obs_module_text("AudioFilters.Menu")));
		QAction *advanced = menu.addAction(QString::fromUtf8(obs_module_text("AudioFilters.AdvancedMenu")));
		menu.setToolTipsVisible(true);
		QAction *chosen = menu.exec(mapToGlobal(pos));
		if (!chosen) {
			return;
		}
		for (auto &c : cores) {
			if (chosen == c.first) {
				obs_source_t *target = obs_weak_source_get_source(source);
				pl_som_cor_set(target, c.second.c_str());
				obs_source_release(target);
				corMostrada.clear();
				refresh();
				return;
			}
		}
		if (agrupar && chosen == agrupar) {
			dialogoAgrupar(this, std::string(), uuid());
		} else if (tirarGrupo && chosen == tirarGrupo) {
			pl_mix_grupo_tirar_canal(uuid().c_str());
		} else if (tirarCanal && chosen == tirarCanal) {
			obs_source_t *target = obs_weak_source_get_source(source);
			if (target) {
				QString pergunta = QString::fromUtf8(obs_module_text("Som.RemoveChannelAsk"))
							   .arg(QString::fromUtf8(obs_source_get_name(target)));
				if (QMessageBox::question(this, QString::fromUtf8(obs_module_text("Som.Title")),
							  pergunta) == QMessageBox::Yes &&
				    !pl_som_canal_tirar(target)) {
					QMessageBox::information(
						this, QString::fromUtf8(obs_module_text("Som.Title")),
						QString::fromUtf8(obs_module_text("Som.RemoveChannelNo")));
				}
				obs_source_release(target);
			}
		} else if (chosen == push) {
			apertarParaFalar();
		} else if (chosen == muteAction) {
			toggleMute();
		} else if (chosen == listen) {
			setListening(listen->isChecked());
		} else if (inScene && chosen == inScene) {
			obs_source_t *scene = obs_frontend_get_current_scene();
			obs_source_t *target = obs_weak_source_get_source(source);
			if (scene && target) {
				pl_scene_audio_set_silenced(scene, obs_source_get_name(target), !inScene->isChecked());
			}
			obs_source_release(target);
			obs_source_release(scene);
		} else if (chosen == filters) {
			/* 03/12: os efeitos do físico moram no canal, na janela Som; 05/12: os do Programa numa
			 * janelinha própria (eles não entram na janela Som) */
			obs_source_t *target = obs_weak_source_get_source(source);
			if (target && !janela && !pl_mix_eh_fisico(target, isGlobal)) {
				abrirEfeitos(this, target);
			} else {
				abrirJanelaSom(this);
			}
			obs_source_release(target);
		} else if (chosen == advanced) {
			auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
			QAction *open = main ? main->findChild<QAction *>("actionAdvAudioProperties") : nullptr;
			if (open) {
				open->trigger();
			}
		}
	}

	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (janela && watched == name && event->type() == QEvent::MouseButtonDblClick) {
			renomear();
			return true;
		}
		if (janela && (watched == name || watched == volume)) {
			return QFrame::eventFilter(watched, event);
		}
		if (upright && (watched == name || watched == volume) && event->type() == QEvent::MouseButtonRelease) {
			auto *mouse = static_cast<QMouseEvent *>(event);
			if (mouse->button() == Qt::LeftButton) {
				toggleMute();
				return true;
			}
		}
		return QFrame::eventFilter(watched, event);
	}

	void attach(obs_source_t *target, bool global)
	{
		detach();
		source = obs_source_get_weak_source(target);
		peakDb.store(-60.0f);
		volmeter = obs_volmeter_create(OBS_FADER_LOG);
		obs_volmeter_attach_source(volmeter, target);
		obs_volmeter_add_callback(volmeter, levelCallback, this);
		fader = obs_fader_create(OBS_FADER_LOG);
		obs_fader_attach_source(fader, target);
		name->setText(QString::fromUtf8(obs_source_get_name(target)));
		if (!upright) {
			name->setToolTip(name->text());
		} else if (!janela) {
			name->setToolTip(name->text() + QStringLiteral("\n") +
					 QString::fromUtf8(obs_module_text("Audio.UprightHint")));
		}
		/* 03/12, janela Som: os efeitos do canal, embaixo de "de onde vem" */
		if (janela && caixaFx) {
			/* 09/12, etapa 3: na caixa do topo da faixa */
			efeitos = pl_efeitos_canal_create(caixaFx, target);
			caixaFx->setWidget(efeitos); /* o antigo é apagado pela caixa */
			corMostrada.clear();
		}
		shownMuted = -1;
		isGlobal = global;
		tag->setText(QString::fromUtf8(obs_module_text(global ? "Audio.Global" : "Audio.Scene")));
		scenePlay->setVisible(global && !upright);
	}

	void detach()
	{
		if (volmeter) {
			obs_volmeter_remove_callback(volmeter, levelCallback, this);
			obs_volmeter_detach_source(volmeter);
			obs_volmeter_destroy(volmeter);
			volmeter = nullptr;
		}
		if (fader) {
			obs_fader_detach_source(fader);
			obs_fader_destroy(fader);
			fader = nullptr;
		}
		if (source) {
			obs_weak_source_release(source);
			source = nullptr;
		}
	}

	bool holds(obs_source_t *target) const { return source && obs_weak_source_references_source(source, target); }

	/* Liga ou desliga o fone neste canal, sem mexer no que vai para a live. */
	void setListening(bool on)
	{
		obs_source_t *target = obs_weak_source_get_source(source);
		if (!target) {
			return;
		}
		/* Ligado = ouvir e continuar na saída (nunca só ouvir: isso tiraria o som da live).
		 * 02/12: pela central de comandos. */
		obs_source_release(target);
		pl_central_ouvir(uuid().c_str(), on, PL_ORIGEM_TELA);
		QSignalBlocker block(phone);
		phone->setChecked(on);
	}

	bool listening() const { return phone->isChecked(); }

	void refresh()
	{
		obs_source_t *target = obs_weak_source_get_source(source);
		if (!target) {
			return;
		}
		{
			QSignalBlocker block(mute);
			mute->setChecked(obs_source_muted(target));
		}
		{
			QSignalBlocker block(phone);
			phone->setChecked(obs_source_get_monitoring_enabled(target));
		}
		/* O fader segue o volume de verdade (mudado aqui, no Modo OBS ou por atalho), menos enquanto
		 * a pessoa está arrastando. */
		if (fader && !slider->isSliderDown()) {
			int wanted = (int)std::lround(obs_fader_get_deflection(fader) * 1000.0f);
			if (slider->value() != wanted) {
				syncing = true;
				slider->setValue(wanted);
				syncing = false;
			}
		}
		float db = obs_mul_to_db(obs_source_get_volume(target));
		bool muted = obs_source_muted(target);
		QString value;
		if (upright && muted) {
			value = QString::fromUtf8(obs_module_text("Audio.Muted"));
		} else if (!std::isfinite(db) || db < -95.0f) {
			value = QString::fromUtf8("−∞");
		} else if (upright) {
			/* Do jeito do desenho: vírgula e o sinal de menos tipográfico. */
			value = QString("%1 dB").arg(
				QString::number(db, 'f', 1).replace('.', ',').replace('-', QChar(0x2212)));
		} else {
			value = QString("%1 dB").arg(QString::number(db, 'f', 1));
		}
		if (upright && !janela && obs_source_get_monitoring_enabled(target)) {
			value += QString::fromUtf8(" · ") + QString::fromUtf8(obs_module_text("Audio.ListenShort"));
		}
		/* 06/12: o que está só na prévia não vai para a live. 09/12 (pedido 08): a mídia na prévia toca só no
		 * fone, para conferir; o painel diz isso. Sem fone, nem medidor. */
		bool soPrevia = !isGlobal && !obs_source_active(target);
		bool previaNoFone = soPrevia && obs_source_get_monitoring_enabled(target);
		if (soPrevia) {
			value = QString::fromUtf8(
				obs_module_text(previaNoFone ? "Audio.OnlyPreviewPhone" : "Audio.OnlyPreview"));
		}
		if (volume->text() != value) {
			volume->setText(value);
		}
		if (origem) {
			char texto[256];
			pl_som_origem(target, texto, sizeof(texto));
			if (foneNivel && !foneNivel->isSliderDown()) {
				int quer =
					obs_source_get_monitoring_enabled(target)
						? std::max(1, (int)std::lround(volumeParaPosicao(
										       obs_source_get_monitoring_volume(
											       target)) *
									       1000.0f))
						: 0;
				if (foneNivel->value() != quer) {
					syncing = true;
					foneNivel->setValue(quer);
					syncing = false;
				}
			}
			if (origem->text() != QString::fromUtf8(texto)) {
				origem->setText(QString::fromUtf8(texto));
			}
			QString atual = QString::fromUtf8(obs_source_get_name(target));
			if (name->text() != atual) {
				name->setText(atual);
			}
		}
		if (janela && caixaFx) {
			if (!pan->arrastando()) {
				pan->setValor(obs_source_get_balance_value(target) * 2.0f - 1.0f);
			}
			{
				QSignalBlocker block(solo);
				solo->setChecked(pl_mix_solo(obs_source_get_uuid(target)));
			}
			std::string cor = pl_som_cor(target);
			if (cor != corMostrada) {
				corMostrada = cor;
				corFaixa->setStyleSheet(QString("background: %1; border-radius: 2px;")
								.arg(QString::fromUtf8(pl_som_cor_hex(cor))));
			}
		}
		if (upright && shownMuted != (int)(muted || soPrevia)) {
			shownMuted = (int)(muted || soPrevia);
			name->setStyleSheet(QString("color: %1;%2")
						    .arg(shownMuted ? SOMUN_GRAY : SOMUN_TEXT)
						    .arg(janela ? " font-size: 12px; font-weight: 600;" : ""));
		}
		obs_source_release(target);

		meter->setPeak(soPrevia && !previaNoFone ? -60.0f : peakDb.load());

		if (isGlobal) {
			obs_source_t *scene = obs_frontend_get_current_scene();
			obs_source_t *held = obs_weak_source_get_source(source);
			if (scene && held) {
				QSignalBlocker block(scenePlay);
				scenePlay->setChecked(!pl_scene_audio_is_silenced(scene, obs_source_get_name(held)));
			}
			obs_source_release(held);
			obs_source_release(scene);
		}
	}

private:
	static void levelCallback(void *data, const float magnitude[MAX_AUDIO_CHANNELS],
				  const float peak[MAX_AUDIO_CHANNELS], const float inputPeak[MAX_AUDIO_CHANNELS])
	{
		(void)magnitude;
		(void)inputPeak;
		/* Chamado numa thread do áudio: só guarda o número, a interface lê no relógio dela.
		 * O retorno de chamada sai antes de o canal ser destruído (detach), então `data` vale. */
		static_cast<Card *>(data)->peakDb.store(peak[0]);
	}

	bool upright = false;
	bool janela = false;
	QLabel *origem = nullptr;
	QWidget *efeitos = nullptr;
	QSlider *foneNivel = nullptr;
	/* 09/12, etapa 3: a faixa */
	QFrame *corFaixa = nullptr;
	QScrollArea *caixaFx = nullptr;
	Knob *pan = nullptr;
	QPushButton *solo = nullptr;
	std::string corMostrada;
	int shownMuted = -1;
	obs_weak_source_t *source = nullptr;
	obs_volmeter_t *volmeter = nullptr;
	obs_fader_t *fader = nullptr;
	QSlider *slider = nullptr;
	bool syncing = false;
	std::atomic<float> peakDb{-60.0f};
	bool isGlobal = false;
	QCheckBox *scenePlay = nullptr;
	QLabel *name = nullptr;
	QLabel *volume = nullptr;
	QLabel *tag = nullptr;
	Meter *meter = nullptr;
	QPushButton *mute = nullptr;
	QPushButton *phone = nullptr;
};

/* ------------------------------------------------------------------------- */
/* 05/12, pedido 07: o master "Mesa" (tudo que está na janela Som)            */

class MesaCard : public QFrame {
public:
	/* 05/12, etapa 2: a mesma faixa serve para um grupo (id "somun:grupo:N"), na janela Som */
	explicit MesaCard(QWidget *parent, const char *id = PL_MESA_ID) : QFrame(parent), id(id)
	{
		grupo = pl_mix_eh_grupo(id);
		setFixedWidth(96);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(4, 4, 4, 2);
		outer->setSpacing(4);

		auto *faderRow = new QHBoxLayout();
		faderRow->setContentsMargins(0, 0, 0, 0);
		faderRow->setSpacing(6);
		faderRow->addStretch(1);
		slider = new QSlider(Qt::Vertical, this);
		slider->setRange(0, 1000);
		slider->setPageStep(50);
		slider->setFocusPolicy(Qt::NoFocus);
		slider->setMinimumHeight(70);
		/* um pouco mais largo que os canais (desenho dela) */
		slider->setStyleSheet(
			QString("QSlider::groove:vertical { background: %1; width: 12px; border-radius: 6px; }"
				"QSlider::handle:vertical { background: %2; height: 16px; margin: 0 -10px;"
				" border-radius: 3px; }"
				"QSlider::add-page:vertical, QSlider::sub-page:vertical { background: transparent; }")
				.arg(QString(SOMUN_LINE))
				.arg(QString(SOMUN_WHITE)));
		faderRow->addWidget(slider);
		meter = new Meter(this, true);
		faderRow->addWidget(meter);
		faderRow->addStretch(1);
		outer->addLayout(faderRow, 1);
		connect(slider, &QSlider::valueChanged, this, [this](int value) {
			if (!syncing) {
				pl_central_volume(this->id.c_str(), (float)value / 1000.0f, PL_ORIGEM_TELA);
			}
		});

		name = new NomeLabel(QString::fromUtf8(obs_module_text("Som.Mesa")), this);
		name->setAlignment(Qt::AlignCenter);
		name->setCursor(Qt::PointingHandCursor);
		name->setToolTip(QString::fromUtf8(obs_module_text("Som.MesaTip")));
		outer->addWidget(name);
		legenda = new NomeLabel(this);
		legenda->setAlignment(Qt::AlignCenter);
		legenda->setStyleSheet(QString("color: %1; font-size: 11px;").arg(SOMUN_GRAY));
		outer->addWidget(legenda);
		if (grupo) {
			/* clicar em "▸ 3 canais" abre ou recolhe os canais do grupo */
			legenda->setCursor(Qt::PointingHandCursor);
			legenda->setToolTip(QString::fromUtf8(obs_module_text("Som.GrupoAbrirTip")));
			legenda->installEventFilter(this);
			name->setToolTip(QString::fromUtf8(obs_module_text("Som.GrupoTip")));
			setObjectName("somunGrupo");
			setStyleSheet(
				/* 09/12, etapa 3: mais claro que as faixas dos canais */
				QString("QFrame#somunGrupo { background: %1; border-radius: 6px; }").arg(SOMUN_LINE));
		}
		volume = new NomeLabel(this);
		volume->setAlignment(Qt::AlignCenter);
		volume->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY));
		outer->addWidget(volume);
		name->installEventFilter(this);
		volume->installEventFilter(this);

		setContextMenuPolicy(Qt::CustomContextMenu);
		connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
			if (grupo) {
				menuDoGrupo(pos);
				return;
			}
			QMenu menu(this);
			QAction *muda = menu.addAction(QString::fromUtf8(obs_module_text("Audio.Mute")));
			muda->setCheckable(true);
			muda->setChecked(pl_central_esta_mudo(PL_MESA_ID));
			QAction *ouvir = menu.addAction(QString::fromUtf8(obs_module_text("Som.MesaListen")));
			menu.addSeparator();
			QAction *abrir = menu.addAction(QString::fromUtf8(obs_module_text("Som.MesaOpen")));
			QAction *chosen = menu.exec(mapToGlobal(pos));
			if (chosen == muda) {
				pl_central_alternar_mudo(PL_MESA_ID, PL_ORIGEM_TELA);
			} else if (chosen == ouvir) {
				pl_central_ouvir(PL_MESA_ID, true, PL_ORIGEM_TELA);
			} else if (chosen == abrir) {
				abrirJanelaSom(this);
			}
			refresh();
		});
	}

	~MesaCard() override
	{
		soltar();
		soltarSoma();
	}

	const std::string &idDoMaster() const { return id; }

	/* 05/12, etapa 2: o menu da faixa do grupo */
	void menuDoGrupo(const QPoint &pos)
	{
		PlGrupo g;
		if (!pl_mix_grupo_achar(id.c_str(), g)) {
			return;
		}
		QMenu menu(this);
		QAction *muda = menu.addAction(QString::fromUtf8(obs_module_text("Audio.Mute")));
		muda->setCheckable(true);
		muda->setChecked(g.muda);
		QAction *ouvir = menu.addAction(QString::fromUtf8(obs_module_text("Som.GrupoListen")));
		QAction *abrir = menu.addAction(
			QString::fromUtf8(obs_module_text(g.recolhido ? "Som.GrupoAbrir" : "Som.GrupoRecolher")));
		menu.addSeparator();
		QAction *canais = menu.addAction(QString::fromUtf8(obs_module_text("Som.GrupoCanais")));
		QAction *renomear = menu.addAction(QString::fromUtf8(obs_module_text("Som.GrupoRenomear")));
		QAction *desfazer = menu.addAction(QString::fromUtf8(obs_module_text("Som.GrupoDesfazer")));
		QAction *chosen = menu.exec(mapToGlobal(pos));
		if (chosen == muda) {
			pl_central_alternar_mudo(id.c_str(), PL_ORIGEM_TELA);
		} else if (chosen == ouvir) {
			pl_central_ouvir(id.c_str(), true, PL_ORIGEM_TELA);
		} else if (chosen == abrir) {
			pl_mix_grupo_recolher(id.c_str(), !g.recolhido);
		} else if (chosen == canais) {
			dialogoAgrupar(this, id, std::string());
		} else if (chosen == renomear) {
			bool ok = false;
			QString novo = QInputDialog::getText(this,
							     QString::fromUtf8(obs_module_text("Som.GrupoRenomear")),
							     QString::fromUtf8(obs_module_text("Som.GrupoNome")),
							     QLineEdit::Normal, QString::fromUtf8(g.nome.c_str()), &ok)
					       .trimmed();
			if (ok && !novo.isEmpty()) {
				pl_mix_grupo_renomear(id.c_str(), novo.toUtf8().constData());
			}
		} else if (chosen == desfazer) {
			QString pergunta = QString::fromUtf8(obs_module_text("Som.GrupoDesfazerAsk"))
						   .arg(QString::fromUtf8(g.nome.c_str()));
			if (QMessageBox::question(this, QString::fromUtf8(obs_module_text("Som.Title")), pergunta) ==
			    QMessageBox::Yes) {
				pl_mix_grupo_apagar(id.c_str());
			}
		}
		refresh();
	}

	/* os canais físicos de agora (com referência; esta função solta) */
	void setFisicos(std::vector<obs_source_t *> &lista)
	{
		bool igual = lista.size() == fios.size();
		for (size_t i = 0; igual && i < lista.size(); i++) {
			igual = obs_weak_source_references_source(fios[i]->fonte, lista[i]);
		}
		if (!igual) {
			soltar();
			for (obs_source_t *f : lista) {
				auto *fio = new Fio();
				fio->fonte = obs_source_get_weak_source(f);
				fio->medidor = obs_volmeter_create(OBS_FADER_LOG);
				obs_volmeter_attach_source(fio->medidor, f);
				obs_volmeter_add_callback(fio->medidor, nivel, fio);
				fios.push_back(fio);
			}
			contagem = (int)lista.size();
			mostrouLegenda = -1;
		}
		for (obs_source_t *f : lista) {
			obs_source_release(f);
		}
	}

	void refresh()
	{
		bool muda = pl_mix_mesa_muda();
		float mul = pl_mix_mesa();
		int recolhido = -1;
		/* 09/12, pedido 08: vídeo com som no ar cala a Mesa (o texto diz por quê) */
		bool pelaVideo = false;
		if (grupo) {
			PlGrupo g;
			if (!pl_mix_grupo_achar(id.c_str(), g)) {
				return;
			}
			muda = g.muda;
			mul = g.vol;
			recolhido = g.recolhido ? 1 : 0;
			QString nome = QString::fromUtf8(g.nome.c_str());
			if (name->text() != nome) {
				name->setText(nome);
			}
		}
		if (!grupo && pl_mix_mesa_calada_video()) {
			pelaVideo = true;
			muda = true;
		}
		int chave = contagem * 4 + recolhido + 1;
		if (mostrouLegenda != chave) {
			mostrouLegenda = chave;
			int n = contagem;
			if (grupo) {
				QString seta = QString::fromUtf8(recolhido == 1 ? "▸ " : "▾ ");
				legenda->setText(seta +
						 (n == 1 ? QString::fromUtf8(obs_module_text("Som.GrupoSub1"))
							 : QString::fromUtf8(obs_module_text("Som.GrupoSub")).arg(n)));
			} else {
				legenda->setText(n == 1 ? QString::fromUtf8(obs_module_text("Som.MesaSub1"))
							: QString::fromUtf8(obs_module_text("Som.MesaSub")).arg(n));
			}
		}
		if (!slider->isSliderDown()) {
			int wanted = (int)std::lround(pl_central_posicao(id.c_str()) * 1000.0f);
			if (slider->value() != wanted) {
				syncing = true;
				slider->setValue(wanted);
				syncing = false;
			}
		}
		QString valor = pelaVideo ? QString::fromUtf8(obs_module_text("Som.MesaVideo"))
				: muda    ? QString::fromUtf8(obs_module_text("Audio.Muted"))
					  : textoDb(mul);
		if (!grupo && mostrouVideo != (int)pelaVideo) {
			mostrouVideo = (int)pelaVideo;
			name->setToolTip(
				QString::fromUtf8(obs_module_text(pelaVideo ? "Som.MesaVideoTip" : "Som.MesaTip")));
		}
		if (volume->text() != valor) {
			volume->setText(valor);
		}
		if (mostrouMuda != (int)muda) {
			mostrouMuda = (int)muda;
			name->setStyleSheet(
				QString("color: %1; font-weight: 700;").arg(muda ? SOMUN_GRAY : SOMUN_TEXT));
		}
		/* o medidor: o canal mais alto, depois do master. Etapa 3: no grupo, a soma (depois dos efeitos) */
		float pico = -60.0f;
		if (grupo) {
			ligarSoma();
		}
		if (somaFonte) {
			pico = somaPico.load();
		} else {
			for (Fio *fio : fios) {
				pico = std::max(pico, fio->pico.load());
			}
		}
		if (muda || mul <= 0.0f) {
			pico = -60.0f;
		} else {
			pico += obs_mul_to_db(mul);
		}
		meter->setPeak(pico);
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (grupo && watched == legenda && event->type() == QEvent::MouseButtonRelease) {
			PlGrupo g;
			if (pl_mix_grupo_achar(id.c_str(), g)) {
				pl_mix_grupo_recolher(id.c_str(), !g.recolhido);
			}
			refresh();
			return true;
		}
		if ((watched == name || watched == volume) && event->type() == QEvent::MouseButtonRelease) {
			auto *mouse = static_cast<QMouseEvent *>(event);
			if (mouse->button() == Qt::LeftButton) {
				pl_central_alternar_mudo(id.c_str(), PL_ORIGEM_TELA);
				refresh();
				return true;
			}
		}
		return QFrame::eventFilter(watched, event);
	}

private:
	struct Fio {
		obs_weak_source_t *fonte = nullptr;
		obs_volmeter_t *medidor = nullptr;
		std::atomic<float> pico{-60.0f};
	};

	static void nivel(void *data, const float magnitude[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
			  const float inputPeak[MAX_AUDIO_CHANNELS])
	{
		(void)magnitude;
		(void)inputPeak;
		static_cast<Fio *>(data)->pico.store(peak[0]);
	}

	/* 05/12, etapa 3: o grupo soma de verdade: o medidor e a linha "+ efeito" (decisão dela) são da soma */
	void ligarSoma()
	{
		obs_source_t *tx = pl_mix_grupo_fonte(id.c_str());
		if (!tx) {
			return;
		}
		if (!somaFonte || !obs_weak_source_references_source(somaFonte, tx)) {
			soltarSoma();
			somaFonte = obs_source_get_weak_source(tx);
			somaMedidor = obs_volmeter_create(OBS_FADER_LOG);
			obs_volmeter_attach_source(somaMedidor, tx);
			obs_volmeter_add_callback(somaMedidor, nivelSoma, this);
			efeitos = pl_efeitos_canal_create(this, tx);
			auto *col = static_cast<QVBoxLayout *>(layout());
			col->insertWidget(col->indexOf(legenda) + 1, efeitos);
		}
		obs_source_release(tx);
	}

	void soltarSoma()
	{
		if (somaMedidor) {
			obs_volmeter_remove_callback(somaMedidor, nivelSoma, this);
			obs_volmeter_detach_source(somaMedidor);
			obs_volmeter_destroy(somaMedidor);
			somaMedidor = nullptr;
		}
		obs_weak_source_release(somaFonte);
		somaFonte = nullptr;
		delete efeitos;
		efeitos = nullptr;
		somaPico.store(-60.0f);
	}

	static void nivelSoma(void *data, const float magnitude[MAX_AUDIO_CHANNELS],
			      const float peak[MAX_AUDIO_CHANNELS], const float inputPeak[MAX_AUDIO_CHANNELS])
	{
		(void)magnitude;
		(void)inputPeak;
		static_cast<MesaCard *>(data)->somaPico.store(peak[0]);
	}

	void soltar()
	{
		for (Fio *fio : fios) {
			obs_volmeter_remove_callback(fio->medidor, nivel, fio);
			obs_volmeter_detach_source(fio->medidor);
			obs_volmeter_destroy(fio->medidor);
			obs_weak_source_release(fio->fonte);
			delete fio;
		}
		fios.clear();
	}

	std::string id;
	bool grupo = false;
	int contagem = 0;
	int mostrouLegenda = -1;
	std::vector<Fio *> fios;
	obs_weak_source_t *somaFonte = nullptr;
	obs_volmeter_t *somaMedidor = nullptr;
	std::atomic<float> somaPico{-60.0f};
	QWidget *efeitos = nullptr;
	QSlider *slider = nullptr;
	Meter *meter = nullptr;
	QLabel *name = nullptr;
	QLabel *legenda = nullptr;
	QLabel *volume = nullptr;
	bool syncing = false;
	int mostrouMuda = -1;
	int mostrouVideo = -1;
};

/* ------------------------------------------------------------------------- */
/* O painel                                                                  */

class AudioDock : public QWidget {
public:
	explicit AudioDock(QWidget *parent, bool upright = false, bool janela = false)
		: QWidget(parent),
		  upright(upright || janela),
		  janela(janela)
	{
		upright = this->upright; /* o parâmetro tem o mesmo nome do campo */
		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(upright ? 12 : 8, upright ? 10 : 6, upright ? 12 : 8, upright ? 10 : 6);
		outer->setSpacing(6);

		auto *top = new QHBoxLayout();
		top->setContentsMargins(0, 0, 0, 0);
		top->setSpacing(6);
		if (upright) {
			/* Cabeçalho do Som na mesa: o título, a escolha do fone e o "ouvir tudo". */
			if (!janela) {
				auto *title = new QLabel(QString::fromUtf8(obs_module_text("Audio.MixerTitle")), this);
				title->setObjectName("somunPanelTitle");
				top->addWidget(title);
				/* 03/12: o painel da mesa é o resumo; a janela Som tem tudo */
				auto *abrir = new QPushButton(QString::fromUtf8(obs_module_text("Som.Open")), this);
				abrir->setToolTip(QString::fromUtf8(obs_module_text("Som.OpenTip")));
				connect(abrir, &QPushButton::clicked, this, [this]() { pl_janela_som_open(window()); });
				top->addWidget(abrir);
			}
			top->addStretch(1);
		} else {
			top->addWidget(new QLabel(QString::fromUtf8(obs_module_text("Audio.Device")), this));
		}
		devices = new QComboBox(this);
		if (upright) {
			devices->setToolTip(QString::fromUtf8(obs_module_text("Audio.Device")));
			devices->setSizeAdjustPolicy(QComboBox::AdjustToContents);
			devices->setMaximumWidth(220);
			devices->setStyleSheet(QString("QComboBox { background: transparent; border: none; color: %1;"
						       " padding: 2px 4px; }"
						       "QComboBox::drop-down { border: none; width: 14px; }")
						       .arg(QString(SOMUN_GRAY2)));
			top->addWidget(devices);
		} else {
			devices->setMinimumWidth(180);
			top->addWidget(devices, 1);
		}
		all = new QPushButton(QString::fromUtf8(obs_module_text(upright ? "Audio.AllShort" : "Audio.All")),
				      this);
		all->setCheckable(true);
		top->addWidget(all);
		if (janela) {
			/* 03/12, etapa 3: na janela Som o fone se escolhe na mistura "Fone", à direita */
			devices->hide();
			all->hide();
		}
		together = new QPushButton(QString::fromUtf8(obs_module_text("Audio.Together")), this);
		together->setToolTip(QString::fromUtf8(obs_module_text("Audio.Together.Tip")));
		together->setVisible(false);
		top->addWidget(together);
		connect(together, &QPushButton::clicked, this, []() { pl_scene_audio_bring_back(); });
		warning = new QLabel(this);
		warning->setStyleSheet(upright ? QString("color: %1;").arg(SOMUN_RED) : QString("color: #e8a33d;"));
		if (upright) {
			/* O aviso do fone que sumiu fica numa linha própria, embaixo do cabeçalho. */
			warning->setWordWrap(true);
			outer->addLayout(top);
			outer->addWidget(warning);
		} else {
			top->addWidget(warning, 2);
			outer->addLayout(top);
		}

		area = new QScrollArea(this);
		area->setWidgetResizable(true);
		area->setFrameShape(QFrame::NoFrame);
		area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		holder = new QWidget(area);
		row = new QHBoxLayout(holder);
		row->setContentsMargins(0, upright ? 8 : 0, 0, 0);
		row->setSpacing(janela ? 6 : upright ? 18 : 6);
		row->addStretch(1);
		area->setWidget(holder);
		if (upright && !janela) {
			/* 05/12, pedido 07: o master Mesa à esquerda, uma linha, e os faders do Programa */
			auto *meio = new QHBoxLayout();
			meio->setContentsMargins(0, 0, 0, 0);
			meio->setSpacing(12);
			mesa = new MesaCard(this);
			meio->addWidget(mesa);
			auto *divisa = new QFrame(this);
			divisa->setFixedWidth(1);
			divisa->setStyleSheet(QString("background: %1;").arg(SOMUN_LINE));
			meio->addWidget(divisa);
			meio->addWidget(area, 1);
			outer->addLayout(meio, 1);
		} else {
			outer->addWidget(area, 1);
		}

		connect(devices, &QComboBox::currentIndexChanged, this, [this](int index) { chooseDevice(index); });
		connect(all, &QPushButton::clicked, this, [this](bool on) {
			for (auto &card : cards) {
				if (card->isVisible()) {
					card->setListening(on);
				}
			}
			/* 05/12: os canais da Mesa não estão no painel, mas também entram no "ouvir tudo" */
			if (mesa) {
				pl_central_ouvir(PL_MESA_ID, on, PL_ORIGEM_TELA);
			}
		});

		/* Só começa quando o OBS terminar de abrir: no meio do carregamento dos módulos as
		 * cenas ainda nem existem, e perguntar as coisas do OBS nessa hora derruba o
		 * programa. */
		timer = new QTimer(this);
		timer->setInterval(200);
		connect(timer, &QTimer::timeout, this, [this]() { tick(); });
	}

	~AudioDock() override
	{
		instances.erase(std::remove(instances.begin(), instances.end(), this), instances.end());
	}

	/* O OBS acabou de abrir. */
	void start()
	{
		if (!timer->isActive()) {
			fillDevices();
			rebuild();
			timer->start();
		}
	}

private:
	/* Fones e caixas que o sistema oferece para a escuta. */
	void fillDevices()
	{
		QSignalBlocker block(devices);
		devices->clear();
		struct Collect {
			QComboBox *box;
		} collect{devices};
		obs_enum_audio_monitoring_devices(
			[](void *data, const char *name, const char *id) {
				auto *box = static_cast<Collect *>(data)->box;
				box->addItem(QString::fromUtf8(name), QString::fromUtf8(id));
				return true;
			},
			&collect);

		const char *currentName = nullptr;
		const char *currentId = nullptr;
		obs_get_audio_monitoring_device(&currentName, &currentId);
		if (pl_mix_fone_pela_placa()) {
			/* 03/12: o fone sai pela placa (janela Som) */
			char texto[256];
			pl_mix_fone_saida_texto(texto, sizeof(texto));
			devices->insertItem(0, QString::fromUtf8(texto), QString(PL_FONE_SEM_WINDOWS));
			devices->setCurrentIndex(0);
		} else if (currentId && *currentId) {
			int index = devices->findData(QString::fromUtf8(currentId));
			if (index >= 0) {
				devices->setCurrentIndex(index);
			}
		}
		if (devices->count() == 0) {
			devices->addItem(QString::fromUtf8(obs_module_text("Audio.NoDevice")), QString());
		}
	}

	void chooseDevice(int index)
	{
		if (index < 0) {
			return;
		}
		QString id = devices->itemData(index).toString();
		if (id.isEmpty() || id == PL_FONE_SEM_WINDOWS) {
			return;
		}
		/* 03/12: pela mistura do Fone (solta a placa, se o fone estava nela) */
		pl_mix_fone_saida_windows(devices->itemText(index).toUtf8().constData(), id.toUtf8().constData());
		warning->clear();
		save(devices->itemText(index), id);
	}

	void save(const QString &name, const QString &id)
	{
		char *dir = obs_module_config_path("");
		if (dir) {
			os_mkdirs(dir);
			bfree(dir);
		}
		char *path = obs_module_config_path(AUDIO_FILE);
		if (!path) {
			return;
		}
		obs_data_t *data = obs_data_create();
		obs_data_set_string(data, "fone", name.toUtf8().constData());
		obs_data_set_string(data, "fone_id", id.toUtf8().constData());
		obs_data_save_json_safe(data, path, "tmp", "bak");
		obs_data_release(data);
		bfree(path);
	}

	/* O fone escolhido ainda existe? Se não, desliga a escuta e avisa. */
	void checkDevice()
	{
		QString id = devices->currentData().toString();
		if (id.isEmpty() || id == PL_FONE_SEM_WINDOWS) {
			return;
		}
		struct Found {
			QString id;
			bool found;
		} found{id, false};
		obs_enum_audio_monitoring_devices(
			[](void *data, const char *name, const char *deviceId) {
				(void)name;
				auto *state = static_cast<Found *>(data);
				if (state->id == QString::fromUtf8(deviceId)) {
					state->found = true;
					return false;
				}
				return true;
			},
			&found);
		if (found.found) {
			return;
		}
		bool wasListening = false;
		for (auto &card : cards) {
			if (card->listening()) {
				wasListening = true;
				card->setListening(false);
			}
		}
		{
			QSignalBlocker block(all);
			all->setChecked(false);
		}
		if (wasListening) {
			warning->setText(QString::fromUtf8(obs_module_text("Audio.DeviceGone")));
		}
		fillDevices();
	}

	Card *card(size_t index)
	{
		while (cards.size() <= index) {
			auto *created = new Card(holder, upright, janela);
			row->insertWidget((int)cards.size(), created);
			cards.push_back(created);
		}
		return cards[index];
	}

	/* Monta a lista (05/12, pedido 07): na janela Som só o físico (placa, microfones, celulares); no
	 * painel da mesa o master Mesa e os faders do Programa (som do computador sempre; Projeção e
	 * vídeos quando estão na prévia ou no ar); no painel antigo, tudo. */
	/* 05/12, pedido 07 etapa 2: na janela Som, cada grupo é uma faixa larga seguida dos canais dele
	 * (escondidos quando recolhido); depois os canais sem grupo. */
	void rebuildJanela()
	{
		std::vector<obs_source_t *> lista = pl_mix_lista_fisicos();
		std::vector<PlGrupo> gs = pl_mix_grupos();
		for (auto it = grupoCards.begin(); it != grupoCards.end();) {
			bool existe =
				std::any_of(gs.begin(), gs.end(), [&](const PlGrupo &g) { return g.id == it->first; });
			if (existe) {
				++it;
			} else {
				row->removeWidget(it->second);
				it->second->deleteLater();
				it = grupoCards.erase(it);
				ordemAtual.clear();
			}
		}
		std::vector<QWidget *> ordem;
		std::vector<bool> posto(lista.size(), false);
		size_t used = 0;
		auto porCard = [&](obs_source_t *f, bool visivel) {
			Card *w = card(used++);
			if (!w->holds(f)) {
				w->attach(f, ehGlobal(f));
			}
			w->setVisible(visivel);
			ordem.push_back(w);
		};
		for (const PlGrupo &g : gs) {
			MesaCard *&gc = grupoCards[g.id];
			if (!gc) {
				gc = new MesaCard(holder, g.id.c_str());
			}
			gc->setVisible(true);
			ordem.push_back(gc);
			std::vector<obs_source_t *> membros;
			for (size_t i = 0; i < lista.size(); i++) {
				if (!posto[i] && std::find(g.canais.begin(), g.canais.end(),
							   obs_source_get_uuid(lista[i])) != g.canais.end()) {
					posto[i] = true;
					membros.push_back(obs_source_get_ref(lista[i]));
					porCard(lista[i], !g.recolhido);
				}
			}
			gc->setFisicos(membros);
		}
		for (size_t i = 0; i < lista.size(); i++) {
			if (!posto[i]) {
				porCard(lista[i], true);
			}
		}
		for (obs_source_t *f : lista) {
			obs_source_release(f);
		}
		for (size_t i = used; i < cards.size(); i++) {
			cards[i]->detach();
			cards[i]->setVisible(false);
		}
		if (ordem != ordemAtual) {
			for (size_t i = 0; i < ordem.size(); i++) {
				row->removeWidget(ordem[i]);
				row->insertWidget((int)i, ordem[i]);
			}
			ordemAtual = ordem;
		}
	}

	void rebuild()
	{
		if (janela) {
			rebuildJanela();
			return;
		}
		std::vector<obs_source_t *> lista;
		if (upright && !janela) {
			std::vector<obs_source_t *> fisicos = pl_mix_lista_fisicos();
			mesa->setFisicos(fisicos);
			lista = pl_mix_lista_programa();
		} else {
			lista = pl_mix_lista_fisicos();
			if (!janela) {
				for (obs_source_t *f : pl_mix_lista_programa()) {
					if (std::find(lista.begin(), lista.end(), f) == lista.end()) {
						lista.push_back(f);
					} else {
						obs_source_release(f);
					}
				}
			}
		}
		std::vector<std::pair<obs_source_t *, bool>> wanted;
		for (obs_source_t *f : lista) {
			wanted.emplace_back(f, ehGlobal(f));
		}

		size_t used = 0;
		for (auto &entry : wanted) {
			Card *widget = card(used++);
			if (!widget->holds(entry.first)) {
				widget->attach(entry.first, entry.second);
			}
			widget->setVisible(true);
			obs_source_release(entry.first);
		}
		for (size_t i = used; i < cards.size(); i++) {
			cards[i]->detach();
			cards[i]->setVisible(false);
		}
	}

	void tick()
	{
		/* na janela Som, abrir/recolher um grupo aparece na hora */
		if (janela && ticks % 5 != 4) {
			rebuildJanela();
		}
		if (++ticks % 5 == 0) {
			rebuild();
			checkDevice();
			/* 04/12: o fone escolhido está preso por outro programa (ex.: a placa no ASIO4ALL) */
			QString preso = QString::fromUtf8(obs_module_text("Som.Mix.Busy"));
			if (pl_mix_fone_preso()) {
				if (warning->text() != preso) {
					warning->setText(preso);
				}
			} else if (warning->text() == preso) {
				warning->clear();
			}
		}
		for (auto &entry : cards) {
			if (entry->isVisible()) {
				entry->refresh();
			}
		}
		if (mesa) {
			mesa->refresh();
		}
		for (auto &g : grupoCards) {
			g.second->refresh();
		}
		/* O botão só aparece quando a cena no ar está calando algum som. */
		together->setVisible(pl_scene_audio_has_silenced());
		together->setText(QString::fromUtf8(
			obs_module_text(pl_scene_audio_brought_back() ? "Audio.Together.Undo" : "Audio.Together")));
	}

	bool upright = false;
	bool janela = false;
	QComboBox *devices = nullptr;
	QPushButton *all = nullptr;
	QPushButton *together = nullptr;
	QLabel *warning = nullptr;
	QScrollArea *area = nullptr;
	QWidget *holder = nullptr;
	QHBoxLayout *row = nullptr;
	QTimer *timer = nullptr;
	std::vector<Card *> cards;
	MesaCard *mesa = nullptr;
	std::map<std::string, MesaCard *> grupoCards;
	std::vector<QWidget *> ordemAtual;
	int ticks = 0;
};

void frontendEvent(enum obs_frontend_event event, void *param)
{
	(void)param;
	(void)event;
	/* Qualquer aviso do OBS serve para saber que ele já abriu: start() só age na primeira vez. */
	for (AudioDock *each : instances) {
		each->start();
	}
}

} // namespace

void pl_audio_dock_load(void)
{
	auto *mainWindow = static_cast<QWidget *>(obs_frontend_get_main_window());
	if (!mainWindow) {
		return;
	}

	auto *created = new AudioDock(mainWindow);
	if (!obs_frontend_add_dock_by_id("projeto-live-som", obs_module_text("Audio.Title"), created)) {
		delete created;
		return;
	}
	dock = created;
	instances.push_back(created);
	QObject::connect(created, &QObject::destroyed, []() { dock = nullptr; });
	obs_frontend_add_event_callback(frontendEvent, nullptr);
}

void pl_audio_dock_unload(void)
{
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
}

QWidget *pl_audio_dock_create(QWidget *parent)
{
	auto *created = new AudioDock(parent);
	instances.push_back(created);
	created->start();
	return created;
}

QWidget *pl_audio_mixer_create(QWidget *parent)
{
	auto *created = new AudioDock(parent, true);
	instances.push_back(created);
	created->start();
	return created;
}

QWidget *pl_audio_janela_create(QWidget *parent)
{
	auto *created = new AudioDock(parent, true, true);
	instances.push_back(created);
	created->start();
	return created;
}
