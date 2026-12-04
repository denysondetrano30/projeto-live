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

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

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

/* ---- os aparelhos do computador (04/12: vieram das Configurações › Som do computador) ---- */

#ifdef _WIN32
const char *const ID_COMPUTADOR = "wasapi_output_capture";
const char *const ID_MICROFONE = "wasapi_input_capture";
#elif defined(__APPLE__)
const char *const ID_COMPUTADOR = "coreaudio_output_capture";
const char *const ID_MICROFONE = "coreaudio_input_capture";
#else
const char *const ID_COMPUTADOR = "pulse_output_capture";
const char *const ID_MICROFONE = "pulse_input_capture";
#endif

/* canais: 1–2 som do computador, 3–6 microfones */
bool ehComputador(int canal)
{
	return canal <= 2;
}

const char *idDoCanal(int canal)
{
	return ehComputador(canal) ? ID_COMPUTADOR : ID_MICROFONE;
}

/* nome e id de cada aparelho do Windows de um tipo */
std::vector<std::pair<QString, QString>> aparelhosDoTipo(const char *id)
{
	std::vector<std::pair<QString, QString>> lista;
	obs_properties_t *props = obs_get_source_properties(id);
	obs_property_t *p = props ? obs_properties_get(props, "device_id") : nullptr;
	size_t n = p ? obs_property_list_item_count(p) : 0;
	for (size_t i = 0; i < n; i++) {
		const char *dev = obs_property_list_item_string(p, i);
		const char *nome = obs_property_list_item_name(p, i);
		if (dev && *dev) {
			lista.emplace_back(QString::fromUtf8(nome ? nome : dev), QString::fromUtf8(dev));
		}
	}
	obs_properties_destroy(props);
	return lista;
}

QString aparelhoDoCanal(int canal)
{
	obs_source_t *f = obs_get_output_source(canal);
	QString dev;
	if (f) {
		obs_data_t *s = obs_source_get_settings(f);
		dev = QString::fromUtf8(obs_data_get_string(s, "device_id"));
		obs_data_release(s);
		obs_source_release(f);
	}
	return dev;
}

QString nomeDoCanal(int canal)
{
	if (ehComputador(canal)) {
		return canal == 1 ? msg("Settings.SoundDesktopName") : msg("Settings.SoundDesktop2");
	}
	int numero = 1;
	for (int c = 3; c < canal; c++) {
		obs_source_t *f = obs_get_output_source(c);
		numero += f ? 1 : 0;
		obs_source_release(f);
	}
	return numero == 1 ? msg("Settings.SoundMicName") : msg("Settings.SoundMicN").arg(numero);
}

/* põe o aparelho no canal (troca o da entrada que já existe ou cria uma), ou tira com dev vazio */
void porAparelho(int canal, const QString &dev)
{
	const char *id = idDoCanal(canal);
	obs_source_t *f = obs_get_output_source(canal);
	if (dev.isEmpty()) {
		if (f) {
			obs_set_output_source(canal, nullptr);
		}
	} else if (f && strcmp(obs_source_get_unversioned_id(f), id) == 0) {
		obs_data_t *s = obs_data_create();
		obs_data_set_string(s, "device_id", dev.toUtf8().constData());
		obs_source_update(f, s);
		obs_data_release(s);
	} else {
		std::string base = nomeDoCanal(canal).toStdString();
		std::string nome = base;
		for (int n = 2;; n++) {
			obs_source_t *igual = obs_get_source_by_name(nome.c_str());
			if (!igual) {
				break;
			}
			obs_source_release(igual);
			nome = base + " " + std::to_string(n);
		}
		obs_data_t *s = obs_data_create();
		obs_data_set_string(s, "device_id", dev.toUtf8().constData());
		obs_source_t *nova = obs_source_create(id, nome.c_str(), s, nullptr);
		obs_data_release(s);
		if (nova) {
			obs_set_output_source(canal, nova);
			obs_source_release(nova);
		}
	}
	obs_source_release(f);
	obs_frontend_save();
}

int canalLivre(bool computador)
{
	for (int c = computador ? 1 : 3; c <= (computador ? 2 : 6); c++) {
		obs_source_t *f = obs_get_output_source(c);
		bool usado = f != nullptr;
		obs_source_release(f);
		if (!usado) {
			return c;
		}
	}
	return -1;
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
		/* 04/12: a taxa abre a qualidade do som (veio das Configurações) */
		taxa = new QPushButton(this);
		taxa->setAutoDefault(false);
		taxa->setToolTip(msg("Settings.SoundQuality"));
		taxa->setStyleSheet(QString("QPushButton { background: transparent; border: none; color: %1; }"
					    "QPushButton:hover { color: %2; }")
					    .arg(QString(SOMUN_GRAY), QString(SOMUN_TEXT)));
		connect(taxa, &QPushButton::clicked, this, [this]() { menuQualidade(); });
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
		QString textoTaxa = hz > 0 ? msg("Som.Rate").arg(QString::number(hz / 1000.0, 'f', hz % 1000 ? 1 : 0)) +
						     QString::fromUtf8(" ▾")
					   : QString();
		if (taxa->text() != textoTaxa) {
			taxa->setText(textoTaxa);
		}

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
		/* 04/12: cada aparelho do computador é um botão (clique troca o aparelho ou tira) */
		for (int ch = 1; ch <= 6; ch++) {
			obs_source_t *f = obs_get_output_source(ch);
			if (f) {
				lista.emplace_back(nomeDoCanal(ch), QString("#%1").arg(ch));
				obs_source_release(f);
			}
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
			if (driver.startsWith("#")) {
				int canal = driver.mid(1).toInt();
				b->setToolTip(msg("Som.DeviceTip"));
				connect(b, &QPushButton::clicked, this, [this, b, canal]() { menuDoCanal(b, canal); });
			} else if (!driver.isEmpty()) {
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
		/* 04/12: som do computador e microfones (vieram das Configurações) */
		for (bool computador : {true, false}) {
			QMenu *sub = menu.addMenu(msg(computador ? "Som.AddComputer" : "Som.AddMicDevice"));
			int canal = canalLivre(computador);
			if (canal < 0) {
				sub->addAction(msg("Som.NoFreeChannel"))->setEnabled(false);
				continue;
			}
			for (auto &a : aparelhosDoTipo(computador ? ID_COMPUTADOR : ID_MICROFONE)) {
				QString dev = a.second;
				connect(sub->addAction(a.first), &QAction::triggered, this, [this, canal, dev]() {
					porAparelho(canal, dev);
					mostrados.clear();
					atualizarTopo();
				});
			}
			if (sub->isEmpty()) {
				sub->addAction(msg("Som.NoDevice"))->setEnabled(false);
			}
		}
		menu.addSeparator();
		QAction *mic = menu.addAction(msg("Som.AddMic"));
		connect(mic, &QAction::triggered, this, []() { pl_audio_wizard_open(); });
		menu.exec(botao->mapToGlobal(QPoint(0, botao->height())));
	}

	/* um aparelho do computador: trocar por outro ou tirar */
	void menuDoCanal(QPushButton *b, int canal)
	{
		QMenu menu(this);
		QString atual = aparelhoDoCanal(canal);
		for (auto &a : aparelhosDoTipo(idDoCanal(canal))) {
			QAction *acao = menu.addAction(a.first);
			acao->setCheckable(true);
			acao->setChecked(a.second == atual);
			QString dev = a.second;
			connect(acao, &QAction::triggered, this, [canal, dev]() { porAparelho(canal, dev); });
		}
		menu.addSeparator();
		QAction *tirar = menu.addAction(msg("Som.RemoveDevice"));
		connect(tirar, &QAction::triggered, this, [this, canal]() {
			porAparelho(canal, QString());
			mostrados.clear();
			atualizarTopo();
		});
		menu.exec(b->mapToGlobal(QPoint(0, b->height())));
	}

	/* a qualidade do som (vale depois de fechar e abrir o live) */
	void menuQualidade()
	{
		config_t *perfil = obs_frontend_get_profile_config();
		config_t *usuario = obs_frontend_get_user_config();
		config_t *app = obs_frontend_get_app_config();
		QMenu menu(this);
		auto escolha = [&](QMenu *sub, config_t *cfg, const char *chave, const QString &texto,
				   const QString &valor) {
			QAction *a = sub->addAction(texto);
			a->setCheckable(true);
			const char *agora = cfg ? config_get_string(cfg, "Audio", chave) : nullptr;
			a->setChecked(agora && valor == QString::fromUtf8(agora));
			std::string k = chave;
			connect(a, &QAction::triggered, this, [this, cfg, k, valor]() {
				if (cfg) {
					config_set_string(cfg, "Audio", k.c_str(), valor.toUtf8().constData());
					config_save_safe(cfg, "tmp", nullptr);
					avisarReabrir();
				}
			});
		};
		QMenu *taxaMenu = menu.addMenu(msg("Settings.SampleRate"));
		escolha(taxaMenu, perfil, "SampleRate", QStringLiteral("48 kHz — ") + msg("Settings.Usual"),
			QStringLiteral("48000"));
		escolha(taxaMenu, perfil, "SampleRate", QStringLiteral("44,1 kHz"), QStringLiteral("44100"));
		QMenu *canais = menu.addMenu(msg("Settings.Channels"));
		escolha(canais, perfil, "ChannelSetup", msg("Settings.Stereo"), QStringLiteral("Stereo"));
		escolha(canais, perfil, "ChannelSetup", msg("Settings.Mono"), QStringLiteral("Mono"));
		for (const char *c : {"2.1", "4.0", "4.1", "5.1", "7.1"}) {
			escolha(canais, perfil, "ChannelSetup", QString::fromUtf8(c), QString::fromUtf8(c));
		}
		menu.addSeparator();
		auto liga = [&](config_t *cfg, const char *chave, const char *texto, const char *dica) {
			QAction *a = menu.addAction(msg(texto));
			a->setCheckable(true);
			a->setToolTip(msg(dica));
			a->setChecked(cfg && config_get_bool(cfg, "Audio", chave));
			std::string k = chave;
			connect(a, &QAction::toggled, this, [this, cfg, k](bool on) {
				if (cfg) {
					config_set_bool(cfg, "Audio", k.c_str(), on);
					config_save_safe(cfg, "tmp", nullptr);
					avisarReabrir();
				}
			});
		};
		liga(usuario, "LowLatencyAudioBuffering", "Settings.LowLatencyAudio", "Settings.LowLatencyAudioHint");
#ifdef _WIN32
		liga(app, "DisableAudioDucking", "Settings.NoDucking", "Settings.NoDuckingHint");
#else
		(void)app;
#endif
		menu.setToolTipsVisible(true);
		menu.exec(taxa->mapToGlobal(QPoint(0, taxa->height())));
	}

	void avisarReabrir() { QMessageBox::information(this, msg("Som.Title"), msg("Settings.RestartNow")); }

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
		bool preso = pl_mix_fone_preso();
		QString t = preso                       ? msg("Som.Mix.Busy")
			    : !pl_mix_fone_pela_placa() ? msg("Som.Mix.DelayWindows")
			    : ms < 0                    ? QString()
							: msg("Som.Mix.Delay").arg(ms);
		if (atraso->text() != t) {
			atraso->setText(t);
		}
		/* vermelho para erro (preso) e para atraso acima da meta (15 ms) */
		atraso->setStyleSheet(
			QString("color: %1; font-size: 11px;").arg(preso || ms > 15 ? SOMUN_RED : SOMUN_GRAY));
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
	QPushButton *taxa = nullptr;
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
