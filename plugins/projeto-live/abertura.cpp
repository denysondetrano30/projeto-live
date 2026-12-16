/*
 * somun live — abertura (16/12/2026, desenho aprovado por ela: https://claude.ai/artifact/PJT5SULxXBzrPMj1oKT7yT).
 * Só na primeira vez: três telas de tutorial (Prévia e No ar, Mixer, Transmitir) com "Pular", e depois o
 * login da conta da igreja ("Agora não" abre o live normal). No lugar do antigo assistente de som.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "abertura.h"
#include "pl-account.h"
#include "somun-style.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

#include <algorithm>

#include <QApplication>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

const char *const SECAO = "somun";
const char *const CHAVE = "abertura_vista";

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QFont fonte(int px, int peso)
{
	QFont f(somun_font_family());
	f.setPixelSize(px);
	f.setWeight(QFont::Weight(peso));
	return f;
}

/* Os desenhos simples das três telas (sem prints). */
class Desenho : public QWidget {
public:
	Desenho(QWidget *parent, int pagina) : QWidget(parent), pagina(pagina) { setMinimumHeight(190); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		QPointF c = rect().center();
		if (pagina == 0) {
			previaNoAr(p, c);
		} else if (pagina == 1) {
			mixer(p, c);
		} else {
			destinos(p, c);
		}
	}

private:
	void tela(QPainter &p, QRectF r, const QColor &borda, const QString &rotulo)
	{
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0, QColor("#2C2C2C"));
		g.setColorAt(1, QColor("#1F1F1F"));
		p.setPen(QPen(borda, 2));
		p.setBrush(g);
		p.drawRoundedRect(r, 6, 6);
		p.setPen(borda == QColor(SOMUN_RED) ? QColor(SOMUN_RED) : QColor(SOMUN_GRAY2));
		p.setFont(fonte(13, 400));
		p.drawText(QPointF(r.left(), r.top() - 8), rotulo);
	}

	void botao(QPainter &p, QRectF r, bool branco, const QString &texto, int px)
	{
		p.setPen(branco ? Qt::NoPen : QPen(QColor(SOMUN_LINE2), 1));
		p.setBrush(branco ? QColor(SOMUN_WHITE) : Qt::transparent);
		p.drawRoundedRect(r, 7, 7);
		p.setPen(branco ? QColor(SOMUN_BLACK) : QColor(SOMUN_TEXT));
		p.setFont(fonte(px, 600));
		p.drawText(r, Qt::AlignCenter, texto);
	}

	void previaNoAr(QPainter &p, QPointF c)
	{
		const double w = 180, h = w * 9 / 16, meio = 110;
		double top = c.y() - h / 2 + 8;
		tela(p, QRectF(c.x() - meio / 2 - 16 - w, top, w, h), QColor(SOMUN_WHITE), msg("Studio.Preview"));
		tela(p, QRectF(c.x() + meio / 2 + 16, top, w, h), QColor(SOMUN_RED), msg("Studio.Program"));
		botao(p, QRectF(c.x() - meio / 2, top + h / 2 - 34, meio, 36), true, msg("Studio.Cut"), 13);
		botao(p, QRectF(c.x() - meio / 2 + 8, top + h / 2 + 8, meio - 16, 26), false, msg("Abertura.Fade"), 11);
	}

	void fader(QPainter &p, double x, double base, double y, const QString &nome, bool forte)
	{
		const double alto = 130;
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(SOMUN_LINE));
		p.drawRoundedRect(QRectF(x - 4, base - alto, 8, alto), 4, 4);
		p.setBrush(QColor(SOMUN_WHITE));
		p.drawRoundedRect(QRectF(x - 11, base - alto + alto * y, 22, 12), 3, 3);
		p.setPen(forte ? QColor(SOMUN_TEXT) : QColor(SOMUN_GRAY2));
		p.setFont(fonte(13, forte ? 600 : 400));
		p.drawText(QRectF(x - 40, base + 6, 80, 20), Qt::AlignCenter, nome);
	}

	void mixer(QPainter &p, QPointF c)
	{
		double base = c.y() + 60;
		fader(p, c.x() - 120, base, 0.35, msg("Abertura.Video"), false);
		fader(p, c.x() - 60, base, 0.28, QString::fromUtf8("tela"), false);
		p.setPen(QPen(QColor(SOMUN_LINE2), 1));
		p.drawLine(QPointF(c.x() - 15, base - 140), QPointF(c.x() - 15, base + 10));
		fader(p, c.x() + 35, base, 0.15, msg("Som.Mix.Stream"), true);
		fader(p, c.x() + 100, base, 0.22, msg("Som.Mix.Fone"), true);
	}

	void destinos(QPainter &p, QPointF c)
	{
		const double w = 270, h = 36, gap = 9;
		double y = c.y() - (3 * h + 2 * gap) / 2;
		const char *nomes[2] = {"YouTube", "Instagram"};
		const char *jeito[2] = {"Abertura.Horizontal", "Abertura.Vertical"};
		for (int i = 0; i < 2; i++) {
			QRectF r(c.x() - w / 2, y, w, h);
			p.setPen(QPen(QColor(SOMUN_LINE), 1));
			p.setBrush(QColor(SOMUN_PANEL));
			p.drawRoundedRect(r, 8, 8);
			p.setPen(QColor(SOMUN_TEXT));
			p.setFont(fonte(14, 400));
			p.drawText(r.adjusted(14, 0, -14, 0), Qt::AlignVCenter | Qt::AlignLeft, nomes[i]);
			p.setPen(QColor(SOMUN_GRAY));
			p.setFont(fonte(12, 400));
			p.drawText(r.adjusted(14, 0, -14, 0), Qt::AlignVCenter | Qt::AlignRight, msg(jeito[i]));
			y += h + gap;
		}
		botao(p, QRectF(c.x() - w / 2, y, w, h), true, msg("Abertura.Stream"), 14);
	}

	int pagina;
};

/* Os pontinhos de "em que tela estou". */
class Pontos : public QWidget {
public:
	explicit Pontos(QWidget *parent) : QWidget(parent) { setFixedSize(40, 12); }
	void marcar(int i)
	{
		atual = i;
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		for (int i = 0; i < 3; i++) {
			p.setBrush(i == atual ? QColor(SOMUN_WHITE) : QColor(SOMUN_LINE2));
			p.drawEllipse(QRectF(i * 13 + 1, 2, 7, 7));
		}
	}

private:
	int atual = 0;
};

class Abertura : public QDialog {
public:
	explicit Abertura(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(QString::fromUtf8("somun live"));
		setAttribute(Qt::WA_DeleteOnClose);
		setModal(true);
		setFixedSize(760, 480);
		setStyleSheet(QString("QDialog { background: %1; } QLabel { color: %2; }"
				      "QLineEdit { background: %3; color: %2; border: 1px solid %4; border-radius: 8px;"
				      " padding: 8px 12px; font-size: 14px; }"
				      "QPushButton#leve { background: transparent; border: none; color: %5; font-size: 14px; }"
				      "QPushButton#leve:hover { color: %2; }")
				      .arg(QString(SOMUN_BLACK), QString(SOMUN_TEXT), QString(SOMUN_PANEL),
					   QString(SOMUN_LINE2), QString(SOMUN_GRAY2)));

		auto *fora = new QVBoxLayout(this);
		fora->setContentsMargins(28, 20, 28, 22);
		fora->setSpacing(10);

		auto *topo = new QHBoxLayout();
		marca = somun_brand_label(this, QString::fromUtf8("live"), 26);
		topo->addWidget(marca);
		topo->addStretch(1);
		pular = new QPushButton(msg("Abertura.Skip"), this);
		pular->setObjectName("leve");
		pular->setCursor(Qt::PointingHandCursor);
		pular->setAutoDefault(false);
		topo->addWidget(pular);
		fora->addLayout(topo);

		paginas = new QStackedWidget(this);
		const char *frases[3] = {"Abertura.Page1", "Abertura.Page2", "Abertura.Page3"};
		for (int i = 0; i < 3; i++) {
			auto *pagina = new QWidget(paginas);
			auto *col = new QVBoxLayout(pagina);
			col->setContentsMargins(0, 0, 0, 0);
			col->addWidget(new Desenho(pagina, i), 1);
			auto *frase = new QLabel(msg(frases[i]), pagina);
			frase->setFont(fonte(26, 600));
			frase->setWordWrap(true);
			col->addWidget(frase);
			paginas->addWidget(pagina);
		}
		paginas->addWidget(montarLogin());
		fora->addWidget(paginas, 1);

		auto *pe = new QHBoxLayout();
		pontos = new Pontos(this);
		pe->addWidget(pontos);
		pe->addStretch(1);
		proximo = new QPushButton(msg("Abertura.Next"), this);
		proximo->setMinimumHeight(36);
		proximo->setMinimumWidth(110);
		proximo->setDefault(true);
		somun_make_primary(proximo);
		pe->addWidget(proximo);
		fora->addLayout(pe);

		connect(pular, &QPushButton::clicked, this, [this]() { irPara(3); });
		connect(proximo, &QPushButton::clicked, this, [this]() { irPara(paginas->currentIndex() + 1); });
		irPara(0);
	}

private:
	QWidget *montarLogin()
	{
		auto *pagina = new QWidget(paginas);
		auto *col = new QVBoxLayout(pagina);
		col->setSpacing(10);
		col->addStretch(1);
		auto *logo = somun_brand_label(pagina, QString::fromUtf8("live"), 40);
		logo->setAlignment(Qt::AlignCenter);
		col->addWidget(logo);
		col->addSpacing(6);
		email = new QLineEdit(pagina);
		email->setPlaceholderText(msg("Abertura.Email"));
		senha = new QLineEdit(pagina);
		senha->setPlaceholderText(msg("Account.Password"));
		senha->setEchoMode(QLineEdit::Password);
		entrar = new QPushButton(msg("Account.SignIn"), pagina);
		entrar->setMinimumHeight(38);
		somun_make_primary(entrar);
		aviso = new QLabel(pagina);
		aviso->setAlignment(Qt::AlignCenter);
		aviso->setStyleSheet(QString("color: %1;").arg(SOMUN_RED));
		aviso->hide();
		auto *agoraNao = new QPushButton(msg("Account.ReplyNotNow"), pagina);
		agoraNao->setObjectName("leve");
		agoraNao->setCursor(Qt::PointingHandCursor);
		agoraNao->setAutoDefault(false);
		for (QWidget *w : {(QWidget *)email, (QWidget *)senha, (QWidget *)entrar, (QWidget *)aviso,
				   (QWidget *)agoraNao}) {
			w->setFixedWidth(280);
			col->addWidget(w, 0, Qt::AlignHCenter);
		}
		col->addStretch(1);
		connect(entrar, &QPushButton::clicked, this, [this]() { fazerLogin(); });
		connect(senha, &QLineEdit::returnPressed, this, [this]() { fazerLogin(); });
		connect(email, &QLineEdit::returnPressed, senha, qOverload<>(&QWidget::setFocus));
		connect(agoraNao, &QPushButton::clicked, this, &QDialog::accept);
		return pagina;
	}

	void irPara(int i)
	{
		/* Com a conta já ligada não precisa do login: o "Começar" fecha. */
		if (i >= 3 && pl_account_logged_in()) {
			accept();
			return;
		}
		i = std::min(i, 3);
		paginas->setCurrentIndex(i);
		bool login = i == 3;
		pular->setVisible(!login);
		pontos->setVisible(!login);
		proximo->setVisible(!login);
		marca->setVisible(!login);
		proximo->setText(msg(i == 2 ? "Abertura.Start" : "Abertura.Next"));
		if (login) {
			entrar->setDefault(true);
			email->setFocus();
		}
	}

	void fazerLogin()
	{
		if (email->text().trimmed().isEmpty() || senha->text().isEmpty()) {
			mostrarAviso(msg("Account.ErrEmpty"));
			return;
		}
		entrar->setEnabled(false);
		entrar->setText(msg("Account.Entering"));
		aviso->hide();
		QPointer<Abertura> self(this);
		pl_account_sign_in(email->text().trimmed(), senha->text(), [self](QString erro) {
			if (!self) {
				return;
			}
			if (erro.isEmpty()) {
				self->accept();
				return;
			}
			self->entrar->setEnabled(true);
			self->entrar->setText(msg("Account.SignIn"));
			self->mostrarAviso(erro);
		});
	}

	void mostrarAviso(const QString &texto)
	{
		aviso->setText(texto);
		aviso->show();
	}

	QLabel *marca = nullptr;
	QPushButton *pular = nullptr;
	QStackedWidget *paginas = nullptr;
	Pontos *pontos = nullptr;
	QPushButton *proximo = nullptr;
	QLineEdit *email = nullptr;
	QLineEdit *senha = nullptr;
	QPushButton *entrar = nullptr;
	QLabel *aviso = nullptr;
};

/* A janela que está à vista (a nossa, por cima da do OBS). */
QWidget *janelaDaFrente()
{
	if (QWidget *ativa = QApplication::activeWindow()) {
		return ativa;
	}
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

void mostrar()
{
	config_t *app = obs_frontend_get_app_config();
	if (!app || config_get_bool(app, SECAO, CHAVE)) {
		return;
	}
	/* marca já: fechar no X também conta como vista */
	config_set_bool(app, SECAO, CHAVE, true);
	config_save_safe(app, "tmp", nullptr);
	auto *abertura = new Abertura(janelaDaFrente());
	abertura->show();
	abertura->raise();
	abertura->activateWindow();
}

void evento(enum obs_frontend_event e, void *)
{
	if (e == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		/* depois da nossa janela aparecer */
		QTimer::singleShot(1500, static_cast<QWidget *>(obs_frontend_get_main_window()), []() { mostrar(); });
	}
}

} // namespace

void pl_abertura_load(void)
{
	obs_frontend_add_event_callback(evento, nullptr);
}

void pl_abertura_unload(void)
{
	obs_frontend_remove_event_callback(evento, nullptr);
}
