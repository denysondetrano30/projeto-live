/*
 * Projeto Live: janelinha das transições.
 *
 * Abre pela engrenagem pequena do meio da janela Projeto Live e some quando é fechada (não fica
 * nenhum painel fixo como no OBS). Nela: a lista das transições (clicar escolhe a que está em uso),
 * a duração, o "+" para criar uma transição nova (Stinger, Deslizar...), dois cliques para as opções
 * dela e o botão direito para renomear ou apagar. Criar, renomear e apagar passam pelo próprio OBS
 * (OBSBasic::PLAddTransition etc.), para as listas e as transições por cena continuarem certas.
 *
 * "Transição desta entrada": o mesmo que o OBS guarda por cena (configurações privadas "transition"
 * e "transition_duration"), no botão direito de cada Entrada.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-style.h"
#include "transitions-dialog.h"
#include "source-row.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include <QGridLayout>
#include <QMouseEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace {

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QWidget *obsMain()
{
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

struct TransitionInfo {
	QString name;
	QString uuid;
	bool configurable = false;
	bool fixed = false;
};

std::vector<TransitionInfo> listTransitions()
{
	std::vector<TransitionInfo> list;
	obs_frontend_source_list transitions = {};
	obs_frontend_get_transitions(&transitions);
	for (size_t i = 0; i < transitions.sources.num; i++) {
		obs_source_t *each = transitions.sources.array[i];
		TransitionInfo info;
		info.name = QString::fromUtf8(obs_source_get_name(each));
		info.uuid = QString::fromUtf8(obs_source_get_uuid(each));
		info.configurable = obs_source_configurable(each);
		info.fixed = obs_transition_fixed(each);
		list.push_back(info);
	}
	obs_frontend_source_list_free(&transitions);
	return list;
}

/* Nova referência da transição com esse uuid (ou nullptr). */
obs_source_t *findTransition(const QString &uuid)
{
	obs_source_t *found = nullptr;
	obs_frontend_source_list transitions = {};
	obs_frontend_get_transitions(&transitions);
	for (size_t i = 0; i < transitions.sources.num && !found; i++) {
		obs_source_t *each = transitions.sources.array[i];
		if (uuid == QString::fromUtf8(obs_source_get_uuid(each))) {
			found = obs_source_get_ref(each);
		}
	}
	obs_frontend_source_list_free(&transitions);
	return found;
}

QString currentUuid()
{
	obs_source_t *current = obs_frontend_get_current_transition();
	QString uuid = current ? QString::fromUtf8(obs_source_get_uuid(current)) : QString();
	obs_source_release(current);
	return uuid;
}

void callObs(const char *slot, const QString &value)
{
	if (QWidget *main = obsMain()) {
		QMetaObject::invokeMethod(main, slot, Qt::QueuedConnection, Q_ARG(QString, value));
	}
}

/* Live 12 (ela, 21/12): cada transição é um cartão; dois cliques abrem as opções. */
class TransitionCard : public QPushButton {
public:
	using QPushButton::QPushButton;
	std::function<void()> onDoubleClick;

protected:
	void mouseDoubleClickEvent(QMouseEvent *event) override
	{
		if (onDoubleClick) {
			onDoubleClick();
		}
		QPushButton::mouseDoubleClickEvent(event);
	}
};

QString cardStyle()
{
	return QStringLiteral(
		"QPushButton { margin: 0; min-height: 0; background: #232323; color: #F2F2F2; border: 1px solid #3A3A3A;"
		" border-radius: 10px; padding: 6px 8px; }"
		"QPushButton:hover { border-color: #8C8C8C; }"
		"QPushButton:checked { border-color: #FFFFFF; }"
		"QPushButton#somunCardAdd { color: #8C8C8C; }"
		"QPushButton#somunCardAdd:hover { color: #F2F2F2; }");
}

const int PRESET_MS[3] = {300, 500, 1000};

class TransitionsDialog : public QDialog {
public:
	explicit TransitionsDialog(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(text("Transitions.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		setObjectName(QStringLiteral("somunWindow"));
		setStyleSheet(somun_window_style());
		setMinimumWidth(340);

		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(16, 16, 16, 12);
		layout->setSpacing(8);

		layout->addWidget(somun_section(this, text("Transitions.Type")));
		cardsBox = new QWidget(this);
		cards = new QGridLayout(cardsBox);
		cards->setContentsMargins(0, 0, 0, 0);
		cards->setSpacing(8);
		layout->addWidget(cardsBox);

		layout->addSpacing(8);
		durationLabel = somun_section(this, text("Transitions.Duration"));
		layout->addWidget(durationLabel);
		auto *segRow = new QHBoxLayout();
		segRow->setSpacing(0);
		QStringList names = {QStringLiteral("300 ms"), QStringLiteral("500 ms"), QStringLiteral("1 s"),
				     text("Transitions.DurationOther")};
		for (int i = 0; i < 4; i++) {
			seg[i] = somun_segment(this, names[i], i, 4);
			segRow->addWidget(seg[i], 1);
			connect(seg[i], &QPushButton::clicked, this, [this, i]() {
				if (i < 3) {
					otherOpen = false;
					obs_frontend_set_transition_duration(PRESET_MS[i]);
				} else {
					otherOpen = true;
					duration->setFocus();
				}
				refresh();
			});
		}
		layout->addLayout(segRow);

		duration = new QSpinBox(this);
		duration->setRange(50, 20000);
		duration->setSingleStep(50);
		duration->setSuffix(" ms");
		connect(duration, &QSpinBox::valueChanged, this,
			[](int value) { obs_frontend_set_transition_duration(value); });
		layout->addWidget(duration);
		layout->addStretch(1);

		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
		somun_footer(buttons);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
		layout->addWidget(buttons);

		timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this]() { refresh(); });
		timer->start(400);
		refresh();
	}

private:
	void rebuildCards()
	{
		while (QLayoutItem *item = cards->takeAt(0)) {
			delete item->widget();
			delete item;
		}
		cardButtons.clear();
		int n = 0;
		for (const TransitionInfo &each : transitions) {
			auto *card = new TransitionCard(each.name, cardsBox);
			card->setCheckable(true);
			card->setFixedHeight(44);
			card->setCursor(Qt::PointingHandCursor);
			card->setStyleSheet(cardStyle());
			card->setToolTip(text("Transitions.ListTip"));
			card->setContextMenuPolicy(Qt::CustomContextMenu);
			QString uuid = each.uuid;
			connect(card, &QPushButton::clicked, this, [this, uuid]() { choose(uuid); });
			card->onDoubleClick = [this, uuid]() {
				openOptions(uuid);
			};
			connect(card, &QWidget::customContextMenuRequested, this,
				[this, card, uuid](const QPoint &pos) { itemMenu(uuid, card->mapToGlobal(pos)); });
			cards->addWidget(card, n / 3, n % 3);
			cardButtons.push_back(card);
			n++;
		}
		auto *add = new QPushButton(text("Transitions.AddCard"), cardsBox);
		add->setObjectName(QStringLiteral("somunCardAdd"));
		add->setFixedHeight(44);
		add->setCursor(Qt::PointingHandCursor);
		add->setStyleSheet(cardStyle());
		add->setToolTip(text("Transitions.Add"));
		connect(add, &QPushButton::clicked, this, [this, add]() { addMenu(add); });
		cards->addWidget(add, n / 3, n % 3);
		for (int c = 0; c < 3; c++) {
			cards->setColumnStretch(c, 1);
		}
	}

	void refresh()
	{
		std::vector<TransitionInfo> now = listTransitions();
		QString current = currentUuid();

		QStringList signature;
		for (const TransitionInfo &each : now) {
			signature << each.uuid + "|" + each.name;
		}
		if (signature != shown) {
			shown = signature;
			transitions = now;
			rebuildCards();
		}

		bool fixed = false;
		for (size_t i = 0; i < transitions.size() && i < cardButtons.size(); i++) {
			bool on = transitions[i].uuid == current;
			if (on) {
				fixed = transitions[i].fixed;
			}
			if (cardButtons[i]->isChecked() != on) {
				cardButtons[i]->setChecked(on);
			}
		}

		int ms = obs_frontend_get_transition_duration();
		int preset = -1;
		for (int i = 0; i < 3; i++) {
			if (ms == PRESET_MS[i]) {
				preset = i;
			}
		}
		if (preset < 0) {
			otherOpen = true;
		}
		for (int i = 0; i < 4; i++) {
			seg[i]->setChecked(otherOpen ? i == 3 : i == preset);
			seg[i]->setEnabled(!fixed);
		}
		durationLabel->setEnabled(!fixed);
		duration->setEnabled(!fixed);
		duration->setVisible(otherOpen);
		if (duration->value() != ms && !duration->hasFocus()) {
			QSignalBlocker block(duration);
			duration->setValue(ms);
		}
	}

	void choose(const QString &uuid)
	{
		obs_source_t *transition = findTransition(uuid);
		if (transition) {
			obs_frontend_set_current_transition(transition);
			obs_source_release(transition);
		}
		refresh();
	}
	/* "+": os tipos de transição que têm opções (Deslizar, Passar, Stinger, Para a cor...). */
	void addMenu(QWidget *button)
	{
		QMenu menu(this);
		size_t index = 0;
		const char *id = nullptr;
		while (obs_enum_transition_types(index++, &id)) {
			if (!obs_is_source_configurable(id)) {
				continue;
			}
			QString type = QString::fromUtf8(id);
			QAction *action = menu.addAction(QString::fromUtf8(obs_source_get_display_name(id)));
			connect(action, &QAction::triggered, this, [type]() { callObs("PLAddTransition", type); });
		}
		menu.exec(button->mapToGlobal(QPoint(0, button->height())));
	}

	void openOptions(const QString &uuid)
	{
		obs_source_t *transition = findTransition(uuid);
		if (transition && obs_source_configurable(transition)) {
			obs_frontend_open_source_properties(transition);
		}
		obs_source_release(transition);
	}

	void itemMenu(const QString &uuid, const QPoint &globalPos)
	{
		obs_source_t *transition = findTransition(uuid);
		bool configurable = transition && obs_source_configurable(transition);
		obs_source_release(transition);
		if (!configurable) {
			return;
		}

		QMenu menu(this);
		QAction *options = menu.addAction(text("Transitions.Options"));
		QAction *rename = menu.addAction(text("Transitions.Rename"));
		menu.addSeparator();
		QAction *remove = menu.addAction(text("Transitions.Remove"));
		QAction *chosen = menu.exec(globalPos);
		if (chosen == options) {
			openOptions(uuid);
		} else if (chosen == rename) {
			callObs("PLRenameTransition", uuid);
		} else if (chosen == remove) {
			callObs("PLRemoveTransition", uuid);
		}
	}

	QWidget *cardsBox = nullptr;
	QGridLayout *cards = nullptr;
	std::vector<QPushButton *> cardButtons;
	QPushButton *seg[4] = {};
	bool otherOpen = false;
	QLabel *durationLabel = nullptr;
	QSpinBox *duration = nullptr;
	QTimer *timer = nullptr;
	QStringList shown;
	std::vector<TransitionInfo> transitions;
};

QPointer<TransitionsDialog> openDialog;

/* Lê e grava a transição própria de uma cena (o mesmo lugar onde o OBS guarda). */
void setEntryTransition(obs_weak_source_t *weak, const QString &name)
{
	obs_source_t *scene = obs_weak_source_get_source(weak);
	if (!scene) {
		return;
	}
	obs_data_t *data = obs_source_get_private_settings(scene);
	obs_data_set_string(data, "transition", name.toUtf8().constData());
	obs_data_release(data);
	obs_source_release(scene);
}

void setEntryDuration(obs_weak_source_t *weak, int ms)
{
	obs_source_t *scene = obs_weak_source_get_source(weak);
	if (!scene) {
		return;
	}
	obs_data_t *data = obs_source_get_private_settings(scene);
	obs_data_set_int(data, "transition_duration", ms);
	obs_data_release(data);
	obs_source_release(scene);
}

} // namespace

void pl_transitions_dialog_show(QWidget *parent)
{
	if (!openDialog) {
		openDialog = new TransitionsDialog(parent);
	}
	openDialog->show();
	openDialog->raise();
	openDialog->activateWindow();
}

void pl_entry_transition_menu(QMenu *menu, obs_source_t *scene)
{
	if (!menu || !scene) {
		return;
	}
	QMenu *sub = menu->addMenu(text("Transitions.Entry"));

	obs_data_t *data = obs_source_get_private_settings(scene);
	obs_data_set_default_int(data, "transition_duration", 300);
	QString chosen = QString::fromUtf8(obs_data_get_string(data, "transition"));
	int ms = (int)obs_data_get_int(data, "transition_duration");
	obs_data_release(data);

	std::shared_ptr<obs_weak_source_t> weak(obs_source_get_weak_source(scene), obs_weak_source_release);

	auto addChoice = [&](const QString &label, const QString &name) {
		QAction *action = sub->addAction(label);
		action->setCheckable(true);
		action->setChecked(name == chosen);
		QObject::connect(action, &QAction::triggered, sub,
				 [weak, name]() { setEntryTransition(weak.get(), name); });
	};
	addChoice(text("Transitions.EntryDefault"), QString());
	for (const TransitionInfo &each : listTransitions()) {
		addChoice(each.name, each.name);
	}

	sub->addSeparator();
	auto *spin = new QSpinBox(sub);
	spin->setRange(50, 20000);
	spin->setSingleStep(50);
	spin->setSuffix(" ms");
	spin->setPrefix(text("Transitions.EntryDuration"));
	spin->setValue(ms);
	QObject::connect(spin, &QSpinBox::valueChanged, sub,
			 [weak](int value) { setEntryDuration(weak.get(), value); });
	auto *spinAction = new QWidgetAction(sub);
	spinAction->setDefaultWidget(spin);
	sub->addAction(spinAction);
}
