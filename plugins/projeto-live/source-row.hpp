/*
 * Projeto Live: a linha de uma fonte nas listas de fontes (horizontal e vertical) e os botões de ícone,
 * com a mesma cara do painel Fontes do OBS: o nome, o olho (mostrar/esconder) e o cadeado (travar).
 * Os ícones vêm do tema do OBS (as mesmas classes que o painel Fontes usa).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include "somun-style.h"

#include <QCheckBox>
#include <QGraphicsOpacityEffect>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QSizePolicy>
#include <QString>
#include <QStyle>
#include <QToolButton>
#include <QWidget>

#include <functional>
#include <utility>

class PLSourceRow : public QWidget {
public:
	/* Live 13 (26/12): com "sub" (tipo/origem, ex.: "celular · Ana") e "withThumb" a linha ganha a
	 * miniatura à esquerda e o tipo embaixo do nome ("Fontes desta entrada"). */
	PLSourceRow(QWidget *parent, const QString &name, bool visible, bool locked,
		    std::function<void(bool)> onVisible, std::function<void(bool)> onLock,
		    const QString &sub = QString(), bool withThumb = false)
		: QWidget(parent),
		  visibleChanged(std::move(onVisible)),
		  lockChanged(std::move(onLock))
	{
		auto *layout = new QHBoxLayout(this);
		layout->setContentsMargins(4, withThumb ? 3 : 0, 4, withThumb ? 3 : 0);
		layout->setSpacing(withThumb ? 8 : 6);

		if (withThumb) {
			thumb = new QLabel(this);
			thumb->setFixedSize(64, 36);
			thumb->setAttribute(Qt::WA_TransparentForMouseEvents);
			thumb->setStyleSheet(
				QStringLiteral("background: #000000; border: 1px solid #2A2A2A; border-radius: 4px;"));
			thumb->setAlignment(Qt::AlignCenter);
			layout->addWidget(thumb);
		}

		auto *texts = new QVBoxLayout();
		texts->setContentsMargins(0, 0, 0, 0);
		texts->setSpacing(0);
		label = new QLabel(name, this);
		label->setAttribute(Qt::WA_TransparentForMouseEvents);
		texts->addWidget(label);
		if (!sub.isEmpty()) {
			subLabel = new QLabel(sub, this);
			subLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
			subLabel->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px;"));
			texts->addWidget(subLabel);
		}
		layout->addLayout(texts, 1);

		/* Live 12: olho e cadeado no traço fino comum (somun_icon) */
		eye = makeToggle("eye", visible);
		layout->addWidget(eye);
		lock = makeToggle("lock", locked);
		layout->addWidget(lock);
		/* Live 13: na lista com miniatura o cadeado só aparece travado (travar fica no botão direito). */
		if (withThumb) {
			lock->setVisible(locked);
		}

		setMuted(!visible);
		connect(eye, &QToolButton::toggled, this, [this](bool on) {
			setMuted(!on);
			if (visibleChanged) {
				visibleChanged(on);
			}
		});
		connect(lock, &QToolButton::toggled, this, [this](bool on) {
			if (lockChanged) {
				lockChanged(on);
			}
		});
	}

private:
	QToolButton *makeToggle(const char *icon, bool checked)
	{
		auto *button = new QToolButton(this);
		button->setCheckable(true);
		button->setChecked(checked);
		button->setIcon(somun_icon(QString::fromLatin1(icon)));
		button->setIconSize(QSize(18, 18));
		button->setFixedSize(22, 22);
		button->setCursor(Qt::PointingHandCursor);
		button->setStyleSheet(
			QStringLiteral("QToolButton { margin: 0; padding: 0; border: none; background: transparent; }"
				       "QToolButton:hover { background: #2A2A2A; border-radius: 5px; }"));
		return button;
	}

	/* Fonte escondida: nome apagado, como no OBS. */
	void setMuted(bool muted)
	{
		label->setEnabled(!muted);
		if (subLabel) {
			subLabel->setEnabled(!muted);
		}
		if (thumb) {
			auto *fade = qobject_cast<QGraphicsOpacityEffect *>(thumb->graphicsEffect());
			if (!fade) {
				fade = new QGraphicsOpacityEffect(thumb);
				thumb->setGraphicsEffect(fade);
			}
			fade->setOpacity(muted ? 0.35 : 1.0);
		}
	}

public:
	QLabel *thumb = nullptr;

private:
	QLabel *subLabel = nullptr;

	std::function<void(bool)> visibleChanged;
	std::function<void(bool)> lockChanged;
	QLabel *label = nullptr;
	QToolButton *eye = nullptr;
	QToolButton *lock = nullptr;
};

/* Botão só de ícone, como os da barra do painel Fontes do OBS ("icon-plus", "icon-gear"...). */
/* Botão só de ícone (+, engrenagem...). Live 12: o desenho de traço fino comum (somun_icon_button);
 * themeClass/resource ficam só para quem chama não precisar mudar. */
inline QToolButton *plIconButton(QWidget *parent, const char *themeClass, const char *resource, const QString &tip)
{
	(void)resource;
	QString name = QString::fromUtf8(themeClass);
	if (name.startsWith(QLatin1String("icon-"))) {
		name = name.mid(5);
	}
	return somun_icon_button(parent, name, tip);
}
