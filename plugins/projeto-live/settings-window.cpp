/*
 * somun live (01/12): a nossa janela de Configurações.
 *
 * O ⋯ › Configurações abria a janela do OBS (8 abas). Decisões dela (01/12):
 *  - entram só Imagem, Som do computador, Teclas de atalho e Geral (transmissão e gravação já moram
 *    em "Transmitir e gravar");
 *  - lista das partes à esquerda (como a janela antiga), uma parte por vez;
 *  - um link "Ajustes avançados" no pé abre a janela antiga (provisório, como o Layout clássico).
 *
 * Tudo grava nos mesmos lugares que a janela antiga usa (perfil, config do usuário, teclas), para as
 * duas continuarem combinando enquanto a antiga existir.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "settings-window.h"
#include "audio-wizard.h"
#include "multistream.h"
#include "studio-window.h"
#include "vertical-record.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <util/dstr.h>

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFrame>
#include <QFile>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#endif

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QWidget *obsWindow()
{
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

/* ---------- As teclas dos nossos botões (Transmitir, Gravar, Pausar) ---------- */

const char *const SAVE_KEYS = "somun_atalhos";
struct OurKey {
	const char *name;
	const char *text;
	const char *action;
	bool stream;
	obs_hotkey_id id;
};
OurKey ourKeys[3] = {
	{"somun.transmitir", "Settings.KeyStream", "toggle", true, OBS_INVALID_HOTKEY_ID},
	{"somun.gravar", "Settings.KeyRecord", "toggle", false, OBS_INVALID_HOTKEY_ID},
	{"somun.pausar", "Settings.KeyPause", "toggle_pause", false, OBS_INVALID_HOTKEY_ID},
};
bool keysOn = false;

void ourKeyPressed(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed || !keysOn || !qApp) {
		return;
	}
	auto *key = static_cast<OurKey *>(data);
	/* A tecla chega na linha das teclas; o clique acontece na linha da tela. */
	QMetaObject::invokeMethod(
		qApp,
		[key]() {
			if (!keysOn) {
				return;
			}
			if (key->stream) {
				pl_studio_deck_stream(key->action);
			} else {
				pl_studio_deck_record(key->action);
			}
		},
		Qt::QueuedConnection);
}

void saveLoadKeys(obs_data_t *data, bool saving, void *)
{
	if (saving) {
		obs_data_t *all = obs_data_create();
		for (OurKey &k : ourKeys) {
			obs_data_array_t *array = obs_hotkey_save(k.id);
			obs_data_set_array(all, k.name, array);
			obs_data_array_release(array);
		}
		obs_data_set_obj(data, SAVE_KEYS, all);
		obs_data_release(all);
		return;
	}
	obs_data_t *all = obs_data_get_obj(data, SAVE_KEYS);
	for (OurKey &k : ourKeys) {
		obs_data_array_t *array = all ? obs_data_get_array(all, k.name) : nullptr;
		if (array) {
			obs_hotkey_load(k.id, array);
			obs_data_array_release(array);
		} else {
			obs_hotkey_load_bindings(k.id, nullptr, 0);
		}
	}
	obs_data_release(all);
}

/* ---------- Ajudas ---------- */

bool sameCombo(const obs_key_combination_t &a, const obs_key_combination_t &b)
{
	return a.key == b.key && a.modifiers == b.modifiers;
}

bool emptyCombo(const obs_key_combination_t &c)
{
	return c.key == OBS_KEY_NONE && c.modifiers == 0;
}

QString comboText(const obs_key_combination_t &c)
{
	if (emptyCombo(c)) {
		return msg("Settings.NoKey");
	}
	struct dstr text = {0};
	obs_key_combination_to_str(c, &text);
	QString result = QString::fromUtf8(text.array ? text.array : "");
	dstr_free(&text);
	return result;
}

QLabel *sectionTitle(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text.toUpper(), parent);
	label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px; letter-spacing: 1px;"));
	return label;
}

QLabel *hintLabel(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
	label->setWordWrap(true);
	label->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
	return label;
}

/* Um pedaço da escolha (1080p | 720p): o marcado fica branco com letra preta. */
QPushButton *segment(const QString &text, int index, int count, QWidget *parent)
{
	auto *b = new QPushButton(text, parent);
	b->setCheckable(true);
	b->setMinimumHeight(46);
	QString corners = index == 0 ? QStringLiteral("border-top-left-radius:8px;border-bottom-left-radius:8px;")
			  : index == count - 1 ? QStringLiteral("border-top-right-radius:8px;border-bottom-right-radius:8px;")
					       : QString();
	b->setStyleSheet(QStringLiteral("QPushButton{background:#232323;color:#F2F2F2;border:1px solid #3A3A3A;border-radius:0;%1padding:4px 6px;}"
					"QPushButton:checked{background:#FFFFFF;color:#141414;}"
					"QPushButton:disabled{color:#8C8C8C;}"
					"QPushButton:checked:disabled{background:#A8A8A8;color:#141414;}")
				 .arg(corners));
	return b;
}

bool somethingOnAir()
{
	return obs_video_active() || pl_multistream_active() || pl_record_active();
}

/* ---------- Som: aparelhos ---------- */

#ifdef _WIN32
const char *const DESKTOP_ID = "wasapi_output_capture";
const char *const MIC_ID = "wasapi_input_capture";
#elif defined(__APPLE__)
const char *const DESKTOP_ID = "coreaudio_output_capture";
const char *const MIC_ID = "coreaudio_input_capture";
#else
const char *const DESKTOP_ID = "pulse_output_capture";
const char *const MIC_ID = "pulse_input_capture";
#endif
const int DESKTOP_CHANNEL = 1;
const int FIRST_MIC_CHANNEL = 3;
const int LAST_MIC_CHANNEL = 6;

void fillDevices(QComboBox *combo, const char *sourceId, const QString &current)
{
	combo->addItem(msg("Settings.SoundOff"), QString());
	obs_properties_t *props = obs_get_source_properties(sourceId);
	obs_property_t *p = props ? obs_properties_get(props, "device_id") : nullptr;
	size_t count = p ? obs_property_list_item_count(p) : 0;
	for (size_t i = 0; i < count; i++) {
		const char *id = obs_property_list_item_string(p, i);
		const char *name = obs_property_list_item_name(p, i);
		if (id && *id) {
			combo->addItem(QString::fromUtf8(name ? name : id), QString::fromUtf8(id));
		}
	}
	obs_properties_destroy(props);
	int found = combo->findData(current);
	if (found < 0 && !current.isEmpty()) {
		combo->addItem(msg("Settings.SoundMissing"), current);
		found = combo->count() - 1;
	}
	combo->setCurrentIndex(found < 0 ? 0 : found);
}

/* O aparelho da entrada global num canal (vazio = canal sem entrada). */
QString deviceOf(int channel)
{
	obs_source_t *source = obs_get_output_source(channel);
	QString id;
	if (source) {
		obs_data_t *settings = obs_source_get_settings(source);
		id = QString::fromUtf8(obs_data_get_string(settings, "device_id"));
		obs_data_release(settings);
		obs_source_release(source);
	}
	return id;
}

int firstMicChannel()
{
	for (int channel = FIRST_MIC_CHANNEL; channel <= LAST_MIC_CHANNEL; channel++) {
		obs_source_t *source = obs_get_output_source(channel);
		bool used = source != nullptr;
		obs_source_release(source);
		if (used) {
			return channel;
		}
	}
	return -1;
}

std::string freeSourceName(const QString &base)
{
	std::string name = base.toStdString();
	for (int n = 2;; n++) {
		obs_source_t *existing = obs_get_source_by_name(name.c_str());
		if (!existing) {
			return name;
		}
		obs_source_release(existing);
		name = (base + QStringLiteral(" %1").arg(n)).toStdString();
	}
}

/* Põe o aparelho no canal: troca o aparelho da entrada que já existe, cria uma nova ou tira. */
void setDevice(int channel, const char *sourceId, const QString &device, const QString &baseName)
{
	obs_source_t *source = obs_get_output_source(channel);
	if (device.isEmpty()) {
		if (source) {
			obs_set_output_source(channel, nullptr);
		}
	} else if (source && strcmp(obs_source_get_unversioned_id(source), sourceId) == 0) {
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "device_id", device.toUtf8().constData());
		obs_source_update(source, settings);
		obs_data_release(settings);
	} else {
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "device_id", device.toUtf8().constData());
		std::string name = freeSourceName(baseName);
		obs_source_t *created = obs_source_create(sourceId, name.c_str(), settings, nullptr);
		obs_data_release(settings);
		if (created) {
			obs_set_output_source(channel, created);
			obs_source_release(created);
		}
	}
	obs_source_release(source);
}

/* ---------- Teclas ---------- */

struct KeyRow {
	obs_hotkey_id id = OBS_INVALID_HOTKEY_ID;
	int group = 0;
	int order = 0;
	QString label;
	std::string name;
	bool obsFrontend = false; /* tecla do próprio programa: guardada no perfil, como a janela antiga */
	obs_key_combination_t combo = {0, OBS_KEY_NONE};
	bool changed = false;
};

const char *const GROUP_KEYS[6] = {"Settings.KeysLive", "Settings.KeysScenes", "Settings.KeysArtes",
				   "Settings.KeysVertical", "Settings.KeysIntercom", "Settings.KeysPhones"};

std::vector<KeyRow> collectKeys()
{
	/* A ordem das cenas é a da lista de cenas. */
	std::vector<std::string> scenes;
	struct obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; i++) {
		scenes.emplace_back(obs_source_get_name(list.sources.array[i]));
	}
	obs_frontend_source_list_free(&list);

	struct Ctx {
		std::vector<KeyRow> rows;
		std::vector<std::string> *scenes;
	} ctx;
	ctx.scenes = &scenes;

	obs_enum_hotkeys(
		[](void *data, obs_hotkey_id id, obs_hotkey_t *key) {
			auto *ctx = static_cast<Ctx *>(data);
			const char *rawName = obs_hotkey_get_name(key);
			std::string name = rawName ? rawName : "";
			const char *rawDesc = obs_hotkey_get_description(key);
			QString desc = QString::fromUtf8(rawDesc ? rawDesc : "");
			KeyRow row;
			row.id = id;
			row.name = name;
			auto starts = [&name](const char *prefix) {
				return name.rfind(prefix, 0) == 0;
			};

			obs_hotkey_registerer_t type = obs_hotkey_get_registerer_type(key);
			if (type == OBS_HOTKEY_REGISTERER_FRONTEND) {
				if (starts("somun.transmitir") || starts("somun.gravar") || starts("somun.pausar")) {
					row.group = 0;
					row.order = starts("somun.transmitir") ? 0 : starts("somun.gravar") ? 1 : 2;
					row.label = desc;
				} else if (name == "OBSBasic.Transition") {
					row.group = 1;
					row.order = -1;
					row.label = msg("Settings.KeyTransition");
					row.obsFrontend = true;
				} else if (starts("somun.arte.")) {
					row.group = 2;
					row.label = desc;
				} else if (starts("somun.vertical.")) {
					row.group = 3;
					row.label = desc;
				} else if (starts("projeto_live.intercom.")) {
					row.group = 4;
					row.label = desc;
				} else {
					return true;
				}
			} else if (type == OBS_HOTKEY_REGISTERER_SOURCE) {
				auto *weak = static_cast<obs_weak_source_t *>(obs_hotkey_get_registerer(key));
				obs_source_t *source = weak ? obs_weak_source_get_source(weak) : nullptr;
				if (!source) {
					return true;
				}
				std::string sourceName = obs_source_get_name(source) ? obs_source_get_name(source) : "";
				obs_source_release(source);
				if (name == "OBSBasic.SelectScene") {
					auto it = std::find(ctx->scenes->begin(), ctx->scenes->end(), sourceName);
					if (it == ctx->scenes->end()) {
						return true;
					}
					row.group = 1;
					row.order = (int)(it - ctx->scenes->begin());
					row.label = QString::fromStdString(sourceName);
				} else if (starts("projeto_live.")) {
					row.group = 5;
					row.label = QString::fromStdString(sourceName) + QStringLiteral(": ") + desc;
				} else {
					return true;
				}
			} else {
				return true;
			}
			ctx->rows.push_back(row);
			return true;
		},
		&ctx);

	/* A tecla atual de cada uma (a primeira, se tiver mais de uma). */
	obs_enum_hotkey_bindings(
		[](void *data, size_t, obs_hotkey_binding_t *binding) {
			auto *rows = static_cast<std::vector<KeyRow> *>(data);
			obs_hotkey_id id = obs_hotkey_binding_get_hotkey_id(binding);
			for (KeyRow &row : *rows) {
				if (row.id == id && emptyCombo(row.combo)) {
					row.combo = obs_hotkey_binding_get_key_combination(binding);
				}
			}
			return true;
		},
		&ctx.rows);

	std::stable_sort(ctx.rows.begin(), ctx.rows.end(), [](const KeyRow &a, const KeyRow &b) {
		if (a.group != b.group) {
			return a.group < b.group;
		}
		if (a.order != b.order) {
			return a.order < b.order;
		}
		return a.label.localeAwareCompare(b.label) < 0;
	});
	return ctx.rows;
}

/* O botão da tecla: clique e aperte a tecla; Apagar (Backspace) tira; Esc desiste. */
class KeyButton : public QPushButton {
public:
	std::function<void(const obs_key_combination_t &)> onSet;
	obs_key_combination_t combo = {0, OBS_KEY_NONE};

	explicit KeyButton(QWidget *parent) : QPushButton(parent)
	{
		setFixedWidth(180);
		setFocusPolicy(Qt::StrongFocus);
		connect(this, &QPushButton::clicked, this, [this]() {
			capturing = true;
			setText(msg("Settings.PressKey"));
			setFocus();
		});
	}

	void showCombo()
	{
		capturing = false;
		setText(comboText(combo));
	}

protected:
	bool event(QEvent *e) override
	{
		/* O Tab também vale como tecla enquanto espera. */
		if (capturing && e->type() == QEvent::KeyPress) {
			keyPressEvent(static_cast<QKeyEvent *>(e));
			return true;
		}
		return QPushButton::event(e);
	}

	void keyPressEvent(QKeyEvent *e) override
	{
		if (!capturing) {
			QPushButton::keyPressEvent(e);
			return;
		}
		int k = e->key();
		if (k == Qt::Key_Shift || k == Qt::Key_Control || k == Qt::Key_Alt || k == Qt::Key_Meta ||
		    k == Qt::Key_AltGr) {
			return;
		}
		Qt::KeyboardModifiers mods = e->modifiers();
		if (k == Qt::Key_Escape && mods == Qt::NoModifier) {
			showCombo();
			return;
		}
		obs_key_combination_t c = {0, OBS_KEY_NONE};
		if (!((k == Qt::Key_Backspace || k == Qt::Key_Delete) && mods == Qt::NoModifier)) {
			c.key = obs_key_from_virtual_key((int)e->nativeVirtualKey());
			if (c.key == OBS_KEY_NONE) {
				showCombo();
				return;
			}
			if (mods & Qt::ShiftModifier) {
				c.modifiers |= INTERACT_SHIFT_KEY;
			}
			if (mods & Qt::ControlModifier) {
				c.modifiers |= INTERACT_CONTROL_KEY;
			}
			if (mods & Qt::AltModifier) {
				c.modifiers |= INTERACT_ALT_KEY;
			}
			if (mods & Qt::MetaModifier) {
				c.modifiers |= INTERACT_COMMAND_KEY;
			}
		}
		combo = c;
		showCombo();
		if (onSet) {
			onSet(c);
		}
	}

	void focusOutEvent(QFocusEvent *e) override
	{
		if (capturing) {
			showCombo();
		}
		QPushButton::focusOutEvent(e);
	}

private:
	bool capturing = false;
};

/* ---------- Abrir com o Windows ---------- */

#ifdef _WIN32
QString startupLinkPath()
{
	return QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation) +
	       QStringLiteral("/Startup/somun live.lnk");
}

bool startupOn()
{
	return QFile::exists(startupLinkPath());
}

/* Atalho na pasta Inicializar, com a pasta do programa como pasta de trabalho (como o do Menu Iniciar). */
bool setStartup(bool on)
{
	QString path = startupLinkPath();
	if (!on) {
		return !QFile::exists(path) || QFile::remove(path);
	}
	IShellLinkW *link = nullptr;
	if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
				    reinterpret_cast<void **>(&link)))) {
		return false;
	}
	std::wstring exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
	std::wstring dir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath()).toStdWString();
	link->SetPath(exe.c_str());
	link->SetWorkingDirectory(dir.c_str());
	link->SetDescription(L"somun live");
	IPersistFile *file = nullptr;
	bool ok = false;
	if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&file)))) {
		std::wstring target = QDir::toNativeSeparators(path).toStdWString();
		ok = SUCCEEDED(file->Save(target.c_str(), TRUE));
		file->Release();
	}
	link->Release();
	return ok;
}
#endif

/* ---------- A janela ---------- */

class SettingsWindow : public QDialog {
public:
	explicit SettingsWindow(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(msg("Settings.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		setMinimumSize(640, 480);
		resize(720, 560);

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(0, 0, 0, 14);
		outer->setSpacing(0);

		auto *middle = new QHBoxLayout();
		middle->setContentsMargins(0, 0, 0, 0);
		middle->setSpacing(0);
		outer->addLayout(middle, 1);

		/* À esquerda, as partes (decisão dela: lista ao lado). */
		parts = new QListWidget(this);
		parts->setFixedWidth(170);
		parts->setFocusPolicy(Qt::NoFocus);
		parts->setStyleSheet(QStringLiteral(
			"QListWidget { background: #1C1C1C; border: none; border-right: 1px solid #2A2A2A; padding: 10px 8px; }"
			"QListWidget::item { color: #A8A8A8; padding: 8px 10px; border-radius: 6px; margin-bottom: 2px; }"
			"QListWidget::item:selected { background: #2C2C2C; color: #FFFFFF; }"
			"QListWidget::item:hover:!selected { background: #232323; }"));
		middle->addWidget(parts);

		pages = new QStackedWidget(this);
		middle->addWidget(pages, 1);

		addPage(msg("Settings.Image"), buildImage());
		addPage(msg("Settings.Sound"), buildSound());
		addPage(msg("Settings.Keys"), buildKeys());
		addPage(msg("Settings.General"), buildGeneral());
		connect(parts, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
		parts->setCurrentRow(0);

		/* Pé: o link provisório para a janela antiga, Cancelar e Salvar. */
		auto *line = new QFrame(this);
		line->setFixedHeight(1);
		line->setStyleSheet(QStringLiteral("background: #2A2A2A;"));
		outer->addWidget(line);
		outer->addSpacing(12);
		auto *foot = new QHBoxLayout();
		foot->setContentsMargins(16, 0, 16, 0);
		auto *advanced = new QPushButton(msg("Settings.Advanced"), this);
		advanced->setFlat(true);
		advanced->setCursor(Qt::PointingHandCursor);
		advanced->setToolTip(msg("Settings.AdvancedHint"));
		advanced->setStyleSheet(QStringLiteral(
			"QPushButton { border: none; background: transparent; color: #8C8C8C; text-decoration: underline; padding: 0; }"
			"QPushButton:hover { color: #F2F2F2; }"));
		foot->addWidget(advanced);
		foot->addStretch(1);
		auto *cancel = new QPushButton(msg("Settings.Cancel"), this);
		auto *save = new QPushButton(msg("Settings.Save"), this);
		save->setDefault(true);
		save->setStyleSheet(QStringLiteral("QPushButton { background: #FFFFFF; color: #141414; border: none; border-radius: 6px;"
						   " font-weight: 600; padding: 6px 14px; }"
						   "QPushButton:hover { background: #E6E6E6; }"));
		foot->addWidget(cancel);
		foot->addWidget(save);
		outer->addLayout(foot);

		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		connect(save, &QPushButton::clicked, this, [this]() {
			if (apply()) {
				accept();
			}
		});
		connect(advanced, &QPushButton::clicked, this, [this]() {
			close();
			QWidget *main = obsWindow();
			QAction *action = main ? main->findChild<QAction *>("action_Settings") : nullptr;
			if (action) {
				action->trigger();
			}
		});
	}

private:
	QListWidget *parts = nullptr;
	QStackedWidget *pages = nullptr;

	/* Imagem */
	QButtonGroup *sizeGroup = nullptr;
	QButtonGroup *fpsGroup = nullptr;
	int startSize = -1;
	int startFps = -1;

	/* Som */
	QComboBox *desktop = nullptr;
	QComboBox *mic = nullptr;
	QString startDesktop;
	QString startMic;

	/* Teclas */
	std::vector<KeyRow> keys;
	std::vector<KeyButton *> keyButtons;
	QLabel *keyNote = nullptr;

	/* Geral */
	QCheckBox *confirm = nullptr;
	QCheckBox *startup = nullptr;

	void addPage(const QString &name, QWidget *page)
	{
		parts->addItem(name);
		auto *scroll = new QScrollArea(pages);
		scroll->setWidgetResizable(true);
		scroll->setFrameShape(QFrame::NoFrame);
		scroll->setWidget(page);
		pages->addWidget(scroll);
	}

	QWidget *newPage(QVBoxLayout *&layout)
	{
		auto *page = new QWidget();
		layout = new QVBoxLayout(page);
		layout->setContentsMargins(20, 18, 20, 12);
		layout->setSpacing(10);
		return page;
	}

	QWidget *buildImage()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);

		struct obs_video_info ovi = {};
		obs_get_video_info(&ovi);

		layout->addWidget(sectionTitle(msg("Settings.ImageSize"), page));
		auto *sizeRow = new QHBoxLayout();
		sizeRow->setSpacing(0);
		sizeGroup = new QButtonGroup(page);
		const char *sizes[2] = {"Settings.Size1080", "Settings.Size720"};
		for (int i = 0; i < 2; i++) {
			auto *b = segment(msg(sizes[i]), i, 2, page);
			sizeGroup->addButton(b, i);
			sizeRow->addWidget(b, 1);
		}
		layout->addLayout(sizeRow);
		if (ovi.output_width == 1920 && ovi.output_height == 1080) {
			startSize = 0;
		} else if (ovi.output_width == 1280 && ovi.output_height == 720) {
			startSize = 1;
		}
		if (startSize >= 0) {
			sizeGroup->button(startSize)->setChecked(true);
		} else {
			layout->addWidget(hintLabel(msg("Settings.SizeOther").arg(ovi.output_width).arg(ovi.output_height), page));
		}
		layout->addWidget(hintLabel(msg("Settings.SizeHint"), page));

		layout->addSpacing(8);
		layout->addWidget(sectionTitle(msg("Settings.ImageFps"), page));
		auto *fpsRow = new QHBoxLayout();
		fpsRow->setSpacing(0);
		fpsGroup = new QButtonGroup(page);
		const char *fpsNames[2] = {"Settings.Fps30", "Settings.Fps60"};
		for (int i = 0; i < 2; i++) {
			auto *b = segment(msg(fpsNames[i]), i, 2, page);
			fpsGroup->addButton(b, i);
			fpsRow->addWidget(b, 1);
		}
		layout->addLayout(fpsRow);
		double fps = ovi.fps_den ? (double)ovi.fps_num / (double)ovi.fps_den : 0.0;
		if (std::fabs(fps - 30.0) < 0.5) {
			startFps = 0;
		} else if (std::fabs(fps - 60.0) < 0.5) {
			startFps = 1;
		}
		if (startFps >= 0) {
			fpsGroup->button(startFps)->setChecked(true);
		} else {
			layout->addWidget(hintLabel(msg("Settings.FpsOther").arg(QString::number(fps, 'f', 2)), page));
		}
		layout->addWidget(hintLabel(msg("Settings.FpsHint"), page));

		if (somethingOnAir()) {
			for (QAbstractButton *b : sizeGroup->buttons()) {
				b->setEnabled(false);
			}
			for (QAbstractButton *b : fpsGroup->buttons()) {
				b->setEnabled(false);
			}
			auto *busy = new QLabel(msg("Settings.ImageBusy"), page);
			busy->setWordWrap(true);
			busy->setStyleSheet(QStringLiteral("color: #F2F2F2;"));
			layout->addWidget(busy);
		}
		layout->addStretch(1);
		return page;
	}

	QWidget *buildSound()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);

		layout->addWidget(sectionTitle(msg("Settings.SoundDesktop"), page));
		desktop = new QComboBox(page);
		startDesktop = deviceOf(DESKTOP_CHANNEL);
		fillDevices(desktop, DESKTOP_ID, startDesktop);
		layout->addWidget(desktop);
		layout->addWidget(hintLabel(msg("Settings.SoundDesktopHint"), page));

		layout->addSpacing(8);
		layout->addWidget(sectionTitle(msg("Settings.SoundMic"), page));
		mic = new QComboBox(page);
		int micChannel = firstMicChannel();
		startMic = micChannel > 0 ? deviceOf(micChannel) : QString();
		fillDevices(mic, MIC_ID, startMic);
		layout->addWidget(mic);
		layout->addWidget(hintLabel(msg("Settings.SoundMicHint"), page));

		auto *wizardRow = new QHBoxLayout();
		auto *wizard = new QPushButton(msg("Settings.SoundWizard"), page);
		wizardRow->addWidget(wizard);
		wizardRow->addStretch(1);
		layout->addLayout(wizardRow);
		connect(wizard, &QPushButton::clicked, this, [this]() {
			close();
			pl_audio_wizard_open();
		});

		layout->addStretch(1);
		return page;
	}

	QWidget *buildKeys()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);
		layout->addWidget(hintLabel(msg("Settings.KeysHint"), page));

		keys = collectKeys();
		int lastGroup = -1;
		for (size_t i = 0; i < keys.size(); i++) {
			KeyRow &row = keys[i];
			if (row.group != lastGroup) {
				lastGroup = row.group;
				layout->addSpacing(8);
				layout->addWidget(sectionTitle(msg(GROUP_KEYS[row.group]), page));
			}
			auto *line = new QHBoxLayout();
			auto *label = new QLabel(row.label, page);
			label->setWordWrap(true);
			line->addWidget(label, 1);
			auto *button = new KeyButton(page);
			button->combo = row.combo;
			button->showCombo();
			button->onSet = [this, i](const obs_key_combination_t &c) { setKey(i, c); };
			keyButtons.push_back(button);
			line->addWidget(button);
			layout->addLayout(line);
		}
		if (keys.empty()) {
			layout->addWidget(hintLabel(msg("Settings.KeysNone"), page));
		}
		keyNote = hintLabel(QString(), page);
		keyNote->setVisible(false);
		layout->addWidget(keyNote);
		layout->addStretch(1);
		return page;
	}

	/* Uma tecla só faz uma coisa: se já era de outra, sai de lá (e avisa). */
	void setKey(size_t index, const obs_key_combination_t &c)
	{
		keys[index].combo = c;
		keys[index].changed = true;
		QStringList moved;
		if (!emptyCombo(c)) {
			for (size_t j = 0; j < keys.size(); j++) {
				if (j != index && sameCombo(keys[j].combo, c)) {
					keys[j].combo = {0, OBS_KEY_NONE};
					keys[j].changed = true;
					keyButtons[j]->combo = keys[j].combo;
					keyButtons[j]->showCombo();
					moved << keys[j].label;
				}
			}
		}
		if (!moved.isEmpty()) {
			keyNote->setText(msg("Settings.KeyMoved").arg(comboText(c), moved.join(QStringLiteral(", "))));
			keyNote->setVisible(true);
		}
	}

	QWidget *buildGeneral()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);

		config_t *user = obs_frontend_get_user_config();
		confirm = new QCheckBox(msg("Settings.ConfirmExit"), page);
		confirm->setChecked(user && config_get_bool(user, "General", "ConfirmOnExit"));
		layout->addWidget(confirm);
		layout->addWidget(hintLabel(msg("Settings.ConfirmExitHint"), page));

#ifdef _WIN32
		layout->addSpacing(8);
		startup = new QCheckBox(msg("Settings.Startup"), page);
		startup->setChecked(startupOn());
		layout->addWidget(startup);
		layout->addWidget(hintLabel(msg("Settings.StartupHint"), page));
#endif
		layout->addStretch(1);
		return page;
	}

	bool apply()
	{
		/* Imagem: só quando mudou, e com nada no ar (o programa não troca a imagem com saída ligada). */
		int size = sizeGroup->checkedId();
		int fps = fpsGroup->checkedId();
		bool imageChanged = (size >= 0 && size != startSize) || (fps >= 0 && fps != startFps);
		if (imageChanged) {
			if (somethingOnAir()) {
				QMessageBox::information(this, msg("Settings.Title"), msg("Settings.ImageBusy"));
				parts->setCurrentRow(0);
				return false;
			}
			config_t *profile = obs_frontend_get_profile_config();
			if (profile) {
				if (size >= 0 && size != startSize) {
					config_set_uint(profile, "Video", "OutputCX", size == 0 ? 1920 : 1280);
					config_set_uint(profile, "Video", "OutputCY", size == 0 ? 1080 : 720);
				}
				if (fps >= 0 && fps != startFps) {
					config_set_uint(profile, "Video", "FPSType", 0);
					config_set_string(profile, "Video", "FPSCommon", fps == 0 ? "30" : "60");
				}
				config_save_safe(profile, "tmp", nullptr);
				obs_frontend_reset_video();
				blog(LOG_INFO, "[projeto-live] configurações: imagem %s, %s quadros",
				     size == 1 ? "720p" : "1080p", fps == 1 ? "60" : "30");
			}
		}

		/* Som */
		QString wantDesktop = desktop->currentData().toString();
		if (wantDesktop != startDesktop) {
			setDevice(DESKTOP_CHANNEL, DESKTOP_ID, wantDesktop, msg("Settings.SoundDesktopName"));
		}
		QString wantMic = mic->currentData().toString();
		if (wantMic != startMic) {
			int channel = firstMicChannel();
			setDevice(channel > 0 ? channel : FIRST_MIC_CHANNEL, MIC_ID, wantMic, msg("Settings.SoundMicName"));
		}

		/* Teclas */
		config_t *profile = obs_frontend_get_profile_config();
		for (KeyRow &row : keys) {
			if (!row.changed) {
				continue;
			}
			obs_key_combination_t c = row.combo;
			obs_hotkey_load_bindings(row.id, emptyCombo(c) ? nullptr : &c, emptyCombo(c) ? 0 : 1);
			if (row.obsFrontend && profile) {
				/* Como a janela antiga guarda as teclas do próprio programa. */
				obs_data_array_t *array = obs_hotkey_save(row.id);
				obs_data_t *data = obs_data_create();
				obs_data_set_array(data, "bindings", array);
				config_set_string(profile, "Hotkeys", row.name.c_str(), obs_data_get_json(data));
				obs_data_release(data);
				obs_data_array_release(array);
			}
		}
		if (profile) {
			config_save_safe(profile, "tmp", nullptr);
		}

		/* Geral */
		config_t *user = obs_frontend_get_user_config();
		if (user) {
			config_set_bool(user, "General", "ConfirmOnExit", confirm->isChecked());
			config_save_safe(user, "tmp", nullptr);
		}
#ifdef _WIN32
		if (startup && startup->isChecked() != startupOn() && !setStartup(startup->isChecked())) {
			QMessageBox::warning(this, msg("Settings.Title"), msg("Settings.StartupFailed"));
		}
#endif

		obs_frontend_save();
		return true;
	}
};

QPointer<SettingsWindow> window;

} // namespace

void pl_settings_window_open(QWidget *parent)
{
	if (window) {
		window->raise();
		window->activateWindow();
		return;
	}
	window = new SettingsWindow(parent);
	window->show();
}

void pl_settings_window_load(void)
{
	for (OurKey &k : ourKeys) {
		k.id = obs_hotkey_register_frontend(k.name, obs_module_text(k.text), ourKeyPressed, &k);
	}
	keysOn = true;
	obs_frontend_add_save_callback(saveLoadKeys, nullptr);
}

void pl_settings_window_unload(void)
{
	keysOn = false;
	obs_frontend_remove_save_callback(saveLoadKeys, nullptr);
	for (OurKey &k : ourKeys) {
		obs_hotkey_unregister(k.id);
		k.id = OBS_INVALID_HOTKEY_ID;
	}
}
