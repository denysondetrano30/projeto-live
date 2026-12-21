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
#include <QFontDatabase>
#include <QLabel>
#include <QHBoxLayout>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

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
		       "QLabel#somunPanelTitle { color: %10; }")
		.arg(QString(SOMUN_BLACK))
		.arg(font)
		.arg(QString(SOMUN_TEXT))
		.arg(QString(SOMUN_PANEL2))
		.arg(QString(SOMUN_LINE2))
		.arg(QString("#2C2C2C"))
		.arg(QString(SOMUN_GRAY))
		.arg(QString(SOMUN_PANEL))
		.arg(QString(SOMUN_LINE))
		.arg(QString(SOMUN_GRAY2));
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
