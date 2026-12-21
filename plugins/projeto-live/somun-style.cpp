/*
 * somun live: a cara do somun nas nossas janelas.
 *
 * A fonte Outfit (licença livre SIL OFL 1.1, arquivo OFL.txt ao lado) vem na pasta data/fonts do
 * plugin e é carregada só para o programa, sem instalar nada no Windows.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-style.h"

#include <obs-module.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QToolButton>
#include <QtMath>
#include <QFontDatabase>
#include <QLabel>
#include <QHBoxLayout>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include <memory>

QString somun_font_family()
{
	static bool tried = false;
	static QString family;
	if (tried) {
		return family;
	}
	tried = true;

	const char *files[] = {"fonts/Outfit-ExtraLight.ttf", "fonts/Outfit-Regular.ttf", "fonts/Outfit-Medium.ttf",
			       "fonts/Outfit-SemiBold.ttf", "fonts/Outfit-ExtraBold.ttf"};
	for (const char *file : files) {
		char *path = obs_module_file(file);
		if (!path) {
			continue;
		}
		int id = QFontDatabase::addApplicationFont(QString::fromUtf8(path));
		bfree(path);
		if (id >= 0 && family.isEmpty()) {
			QStringList names = QFontDatabase::applicationFontFamilies(id);
			if (!names.isEmpty()) {
				family = names.first();
			}
		}
	}
	if (family.isEmpty()) {
		family = QFont().family();
	}
	return family;
}

QString somun_window_style()
{
	QString font = somun_font_family();
	/* Só as nossas janelas: o tema do OBS continua valendo no Modo OBS. */
	return QString("QWidget#somunWindow { background: %1; }"
		       "QWidget#somunWindow, QWidget#somunWindow QWidget { font-family: '%2'; color: %3; }"
		       "QWidget#somunWindow QLabel { background: transparent; }"
		       "QWidget#somunWindow QPushButton, QWidget#somunWindow QToolButton {"
		       "  background: %4; color: %3; border: 1px solid %5; border-radius: 6px; padding: 4px 10px; }"
		       "QWidget#somunWindow QPushButton:hover, QWidget#somunWindow QToolButton:hover {"
		       "  background: %6; }"
		       "QWidget#somunWindow QPushButton:disabled { color: %7; }"
		       "QWidget#somunWindow QToolButton::menu-indicator { image: none; width: 0; }"
		       "QWidget#somunWindow QScrollArea { background: transparent; }"
		       "QWidget#somunWindow QScrollArea > QWidget > QWidget { background: transparent; }"
		       "QFrame#somunPanel { background: %8; border: 1px solid %9; border-radius: 8px; }"
		       "QLabel#somunPanelTitle { color: %10; font-size: 12px; font-weight: 600; }")
		.arg(QString(SOMUN_BLACK))
		.arg(font)
		.arg(QString(SOMUN_TEXT))
		.arg(QString(SOMUN_PANEL2))
		.arg(QString(SOMUN_LINE2))
		.arg(QString("#2C2C2C"))
		.arg(QString(SOMUN_GRAY))
		.arg(QString(SOMUN_PANEL))
		.arg(QString(SOMUN_LINE))
		.arg(QString(SOMUN_GRAY));
}

QLabel *somun_brand_label(QWidget *parent, const QString &word, int pixelSize)
{
	auto *label = new QLabel(parent);
	label->setTextFormat(Qt::RichText);
	label->setText(QString("<span style=\"font-family:'%1'; font-weight:800; font-size:%2px; color:%3;\">%4"
			       "<span style=\"color:%5;\">.</span></span>")
			       .arg(somun_font_family())
			       .arg(pixelSize)
			       .arg(QString(SOMUN_WHITE))
			       .arg(word.toHtmlEscaped())
			       .arg(QString(SOMUN_RED)));
	return label;
}

void somun_make_primary(QWidget *button)
{
	button->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: none; border-radius: 6px;"
				      " font-weight: 600; padding: 6px 14px; }"
				      "QPushButton:hover { background: #E6E6E6; }"
				      "QPushButton:pressed { background: #CFCFCF; }")
				      .arg(QString(SOMUN_WHITE))
				      .arg(QString(SOMUN_BLACK)));
}

QDialog *somun_dialog(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence,
		      const QStringList &buttons)
{
	auto *dialog = new QDialog(parent);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setObjectName("somunWindow");
	dialog->setStyleSheet(somun_window_style());
	/* Rótulo de menu com "…" vira título sem as reticências. */
	QString cleanTitle = windowTitle;
	if (cleanTitle.endsWith(QString::fromUtf8("…"))) {
		cleanTitle.chop(1);
	}
	dialog->setWindowTitle(cleanTitle);
	dialog->setWindowFlag(Qt::WindowContextHelpButtonHint, false);

	auto *outer = new QVBoxLayout(dialog);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);

	auto *body = new QWidget(dialog);
	auto *bodyLayout = new QVBoxLayout(body);
	bodyLayout->setContentsMargins(18, 18, 18, 18);
	bodyLayout->setSpacing(6);
	auto *big = new QLabel(title, body);
	big->setWordWrap(true);
	big->setStyleSheet("font-size: 16px; font-weight: 600;");
	bodyLayout->addWidget(big);
	if (!sentence.isEmpty()) {
		auto *small = new QLabel(sentence, body);
		small->setWordWrap(true);
		small->setStyleSheet(QString("font-size: 13px; color: %1;").arg(QString(SOMUN_GRAY)));
		bodyLayout->addWidget(small);
	}
	outer->addWidget(body);

	auto *foot = new QWidget(dialog);
	foot->setStyleSheet(QString("QWidget#somunFoot { border-top: 1px solid %1; }").arg(QString(SOMUN_LINE)));
	foot->setObjectName("somunFoot");
	auto *footLayout = new QHBoxLayout(foot);
	footLayout->setContentsMargins(14, 12, 14, 12);
	footLayout->setSpacing(8);
	footLayout->addStretch(1);
	QString cancel = QString::fromUtf8(obs_module_text("Somun.Cancel"));
	for (int i = 0; i < buttons.size(); i++) {
		auto *button = new QPushButton(buttons[i], foot);
		button->setAutoDefault(false);
		button->setMinimumWidth(88);
		if (i == buttons.size() - 1) {
			somun_make_primary(button);
			button->setDefault(true);
		}
		/* done(0) é cancelar (igual a Esc e ao X); o botão i devolve i + 1. */
		int code = buttons[i] == cancel ? 0 : i + 1;
		QObject::connect(button, &QPushButton::clicked, dialog, [dialog, code]() { dialog->done(code); });
		footLayout->addWidget(button);
	}
	outer->addWidget(foot);

	dialog->setMinimumWidth(380);
	dialog->setMaximumWidth(520);
	return dialog;
}

int somun_choose(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence,
		 const QStringList &buttons)
{
	QDialog *dialog = somun_dialog(parent, windowTitle, title, sentence, buttons);
	dialog->setAttribute(Qt::WA_DeleteOnClose, false);
	int result = dialog->exec();
	delete dialog;
	return result - 1;
}

bool somun_ask(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence,
	       const QString &action)
{
	return somun_choose(parent, windowTitle, title, sentence,
			    {QString::fromUtf8(obs_module_text("Somun.Cancel")), action}) == 1;
}

void somun_tell(QWidget *parent, const QString &windowTitle, const QString &title, const QString &sentence)
{
	somun_choose(parent, windowTitle, title, sentence, {QStringLiteral("OK")});
}

void somun_footer(QDialogButtonBox *buttons)
{
	if (QPushButton *save = buttons->button(QDialogButtonBox::Ok)) {
		save->setText(QString::fromUtf8(obs_module_text("Somun.Save")));
		somun_make_primary(save);
	}
	if (QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel)) {
		cancel->setText(QString::fromUtf8(obs_module_text("Somun.Cancel")));
	}
	if (QPushButton *close = buttons->button(QDialogButtonBox::Close)) {
		close->setText(QString::fromUtf8(obs_module_text("Somun.Close")));
		somun_make_primary(close);
	}
}

QLabel *somun_section(QWidget *parent, const QString &text)
{
	auto *label = new QLabel(text, parent);
	label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 12px; font-weight: 600;"));
	return label;
}

QPushButton *somun_segment(QWidget *parent, const QString &text, int index, int count, int height)
{
	auto *b = new QPushButton(text, parent);
	b->setCheckable(true);
	b->setFixedHeight(height);
	b->setCursor(Qt::PointingHandCursor);
	QString corners = count == 1   ? QStringLiteral("border-radius:8px;")
			  : index == 0 ? QStringLiteral("border-top-left-radius:8px;border-bottom-left-radius:8px;")
			  : index == count - 1
				  ? QStringLiteral("border-top-right-radius:8px;border-bottom-right-radius:8px;")
				  : QString();
	b->setStyleSheet(
		QStringLiteral(
			"QPushButton{margin:0;min-height:0;background:#232323;color:#F2F2F2;border:1px solid #3A3A3A;"
			"border-radius:0;%1padding:2px 10px;}"
			"QPushButton:checked{background:#FFFFFF;color:#141414;}"
			"QPushButton:disabled{color:#8C8C8C;}"
			"QPushButton:checked:disabled{background:#A8A8A8;color:#141414;}")
			.arg(corners));
	return b;
}

QPushButton *somun_more(QWidget *parent, QWidget *box, bool *open)
{
	auto *toggle = new QPushButton(parent);
	toggle->setFlat(true);
	toggle->setCursor(Qt::PointingHandCursor);
	toggle->setStyleSheet(QStringLiteral("QPushButton { border: none; background: transparent; color: #A8A8A8;"
					     " text-align: left; padding: 6px 0; font-weight: 600; }"
					     "QPushButton:hover { color: #FFFFFF; }"));
	auto state = std::make_shared<bool>(open ? *open : false);
	auto paint = [toggle, box, state, open]() {
		toggle->setText((*state ? QStringLiteral("\u25BE  ") : QStringLiteral("\u25B8  ")) +
				QString::fromUtf8(obs_module_text("Somun.MoreOptions")));
		box->setVisible(*state);
		if (open) {
			*open = *state;
		}
	};
	paint();
	QObject::connect(toggle, &QPushButton::clicked, toggle, [state, paint]() {
		*state = !*state;
		paint();
	});
	return toggle;
}

QString somun_list_style()
{
	return QStringLiteral(
		"QListWidget { background: transparent; border: none; outline: none; }"
		"QListWidget::item { background: #232323; border: 1px solid #232323; border-radius: 8px;"
		" margin-bottom: 6px; color: #F2F2F2; }"
		"QListWidget::item:hover { border-color: #3A3A3A; }"
		"QListWidget::item:selected { background: #2A2A2A; border-color: #8C8C8C; color: #FFFFFF; }");
}

QPushButton *somun_toggle_icon(QWidget *parent, const QString &text, const QString &tip)
{
	auto *b = new QPushButton(text, parent);
	b->setCheckable(true);
	b->setFixedSize(30, 30);
	b->setCursor(Qt::PointingHandCursor);
	b->setToolTip(tip);
	b->setStyleSheet(
		QStringLiteral("QPushButton { margin: 0; min-height: 0; padding: 0; background: transparent;"
			       " color: #A8A8A8; border: 1px solid #3A3A3A; border-radius: 7px;"
			       " font-weight: 800; font-size: 14px; }"
			       "QPushButton:hover { color: #F2F2F2; }"
			       "QPushButton:checked { background: #FFFFFF; color: #141414; border-color: #FFFFFF; }"));
	return b;
}

namespace {

QPixmap drawIcon(const QString &name, bool on)
{
	const qreal ratio = 2.0;
	QPixmap pix(int(32 * ratio), int(32 * ratio));
	pix.setDevicePixelRatio(ratio);
	pix.fill(Qt::transparent);
	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing);
	QColor color = on ? QColor("#E6E6E6") : QColor("#8C8C8C");
	QPen pen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	if (name == QLatin1String("plus")) {
		p.drawLine(QPointF(16, 9), QPointF(16, 23));
		p.drawLine(QPointF(9, 16), QPointF(23, 16));
	} else if (name == QLatin1String("gear")) {
		QPainterPath path;
		const int teeth = 8;
		for (int i = 0; i < teeth * 4; i++) {
			qreal angle = (i - 0.5) * (2 * 3.14159265358979 / (teeth * 4));
			qreal r = (i % 4 == 1 || i % 4 == 2) ? 7.6 : 5.6;
			QPointF pt(16 + r * qCos(angle), 16 + r * qSin(angle));
			if (i == 0) {
				path.moveTo(pt);
			} else {
				path.lineTo(pt);
			}
		}
		path.closeSubpath();
		p.drawPath(path);
		p.drawEllipse(QPointF(16, 16), 2.4, 2.4);
	} else if (name == QLatin1String("more")) {
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		for (qreal x : {10.0, 16.0, 22.0}) {
			p.drawEllipse(QPointF(x, 16), 1.5, 1.5);
		}
	} else if (name == QLatin1String("eye")) {
		QPainterPath path;
		path.moveTo(7, 16);
		path.quadTo(16, 7, 25, 16);
		path.quadTo(16, 25, 7, 16);
		p.drawPath(path);
		p.drawEllipse(QPointF(16, 16), 2.6, 2.6);
		if (!on) {
			p.drawLine(QPointF(9, 23), QPointF(23, 9));
		}
	} else if (name == QLatin1String("lock")) {
		p.drawRoundedRect(QRectF(10, 15, 12, 9), 2, 2);
		QPainterPath shackle;
		shackle.moveTo(12.5, 15);
		shackle.lineTo(12.5, 12);
		shackle.arcTo(QRectF(12.5, 8.5, 7, 7), 180, -180);
		shackle.lineTo(19.5, on ? 15 : 11);
		p.drawPath(shackle);
	}
	return pix;
}

} // namespace

QIcon somun_icon(const QString &name)
{
	QIcon icon;
	icon.addPixmap(drawIcon(name, true), QIcon::Normal, QIcon::On);
	icon.addPixmap(drawIcon(name, false), QIcon::Normal, QIcon::Off);
	if (name != QLatin1String("eye") && name != QLatin1String("lock")) {
		/* Ícone comum (sem liga/desliga): sempre na cor clara. */
		QIcon plain;
		plain.addPixmap(drawIcon(name, true));
		return plain;
	}
	return icon;
}

QToolButton *somun_icon_button(QWidget *parent, const QString &icon, const QString &tip)
{
	auto *button = new QToolButton(parent);
	button->setIcon(somun_icon(icon));
	button->setIconSize(QSize(20, 20));
	button->setFixedSize(28, 28);
	button->setToolTip(tip);
	button->setCursor(Qt::PointingHandCursor);
	button->setStyleSheet(QStringLiteral("QToolButton { margin: 0; padding: 0; background: transparent;"
					     " border: 1px solid #3A3A3A; border-radius: 7px; }"
					     "QToolButton:hover { background: #2A2A2A; }"
					     "QToolButton:pressed { background: #3A3A3A; }"
					     "QToolButton::menu-indicator { image: none; width: 0; }"));
	return button;
}
