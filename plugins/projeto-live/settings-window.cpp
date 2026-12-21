/*
 * somun live (01/12): a nossa janela de Configurações.
 *
 * O ⋯ › Configurações abria a janela do OBS (8 abas). Decisões dela (01/12):
 *  - entram só Imagem, Som do computador, Teclas de atalho e Geral (transmissão e gravação já moram
 *    em "Transmitir e gravar"); 04/12: "Som do computador" saiu — tudo dele foi para a janela Som;
 *  - lista das partes à esquerda (como a janela antiga), uma parte por vez;
 *  - um link "Ajustes avançados" no pé abria a janela antiga (provisório).
 * 02/12 (direção nova dela): a nossa janela tem TODAS as funções da antiga, sem link para ela. Cada
 * parte tem o principal em cima e "Mais opções" (fechado) com o resto. O que só servia no layout
 * antigo (tema, multiview, bandeja, cores dos medidores) saiu, por decisão dela.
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
#include "biblioteca.h"
#include "audio-wizard.h"
#include "multistream.h"
#include "studio-window.h"
#include "vertical-record.h"
#include "mesa-teste.h"
#include "somun-style.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <util/dstr.h>

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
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
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QStringList>
#include <QTimer>
#include <QSpinBox>
#include <QStandardPaths>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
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
	auto *label = new QLabel(text, parent);
	label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 12px; font-weight: 600;"));
	return label;
}

QLabel *hintLabel(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
	label->setWordWrap(true);
	label->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
	/* 09/12 (varredura de textos): sem frase de ajuda, o rótulo some e não deixa espaço */
	label->setVisible(!text.isEmpty());
	return label;
}

/* Um pedaço da escolha (1080p | 720p): o marcado fica branco com letra preta. */
QPushButton *segment(const QString &text, int index, int count, QWidget *parent)
{
	auto *b = new QPushButton(text, parent);
	b->setCheckable(true);
	b->setMinimumHeight(46);
	QString corners = index == 0 ? QStringLiteral("border-top-left-radius:8px;border-bottom-left-radius:8px;")
			  : index == count - 1
				  ? QStringLiteral("border-top-right-radius:8px;border-bottom-right-radius:8px;")
				  : QString();
	b->setStyleSheet(
		QStringLiteral(
			"QPushButton{background:#232323;color:#F2F2F2;border:1px solid #3A3A3A;border-radius:0;%1padding:4px 6px;}"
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

const char *const GROUP_KEYS[7] = {"Settings.KeysLive",     "Settings.KeysScenes",   "Settings.KeysArtes",
				   "Settings.KeysVertical", "Settings.KeysIntercom", "Settings.KeysPhones",
				   "Settings.KeysOther"};
const int OTHER_KEYS = 6; /* 02/12: todas as outras teclas do programa, em "Mais opções" */

/* Teclas do programa que fariam o mesmo que as nossas por outro caminho (a transmissão antiga não é a
 * nossa; gravar já tem a nossa tecla): não aparecem, para não confundir. */
bool duplicateOfOurs(const std::string &name)
{
	return name.find("Streaming") != std::string::npos || name.find("Recording") != std::string::npos;
}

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
				} else if (!duplicateOfOurs(name) && !desc.isEmpty()) {
					row.group = OTHER_KEYS;
					row.label = desc;
					row.obsFrontend = !starts("somun.") && !starts("projeto_live.");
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
				bool internal = obs_obj_is_private(source); /* nossas cenas internas (Artes, Cor) */
				obs_source_release(source);
				if (internal) {
					return true;
				}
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
				} else if (!desc.isEmpty()) {
					row.group = OTHER_KEYS;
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

/* ---------- Prioridade do programa (Windows) ---------- */

/* 02/12: "Prioridade do programa" das Configurações. A janela antiga só aplicava com algo no ar pelo
 * caminho dela; a nossa transmissão é outra, então aplica logo (ao abrir e ao salvar). */
void applyPriority()
{
#ifdef _WIN32
	config_t *app = obs_frontend_get_app_config();
	const char *priority = app ? config_get_string(app, "General", "ProcessPriority") : nullptr;
	if (!priority || !*priority) {
		return;
	}
	DWORD value = NORMAL_PRIORITY_CLASS;
	if (strcmp(priority, "High") == 0) {
		value = HIGH_PRIORITY_CLASS;
	} else if (strcmp(priority, "AboveNormal") == 0) {
		value = ABOVE_NORMAL_PRIORITY_CLASS;
	} else if (strcmp(priority, "BelowNormal") == 0) {
		value = BELOW_NORMAL_PRIORITY_CLASS;
	} else if (strcmp(priority, "Idle") == 0) {
		value = IDLE_PRIORITY_CLASS;
	}
	SetPriorityClass(GetCurrentProcess(), value);
#endif
}

/* ---------- Tamanhos ("1920x1080") ---------- */

bool parseSize(const QString &text, uint32_t &cx, uint32_t &cy)
{
	QStringList parts = text.trimmed().toLower().split(QLatin1Char('x'));
	if (parts.size() != 2) {
		return false;
	}
	bool okX = false, okY = false;
	int x = parts[0].trimmed().toInt(&okX);
	int y = parts[1].trimmed().toInt(&okY);
	if (!okX || !okY || x < 32 || y < 32 || x > 16384 || y > 16384) {
		return false;
	}
	cx = (uint32_t)x;
	cy = (uint32_t)y;
	return true;
}

QString sizeText(uint32_t cx, uint32_t cy)
{
	return QStringLiteral("%1x%2").arg(cx).arg(cy);
}

/* ---------- A janela ---------- */

enum Where { USER, APP, PROFILE };
enum Effect { FX_NONE = 0, FX_VIDEO = 1, FX_RESTART = 2, FX_UI = 4, FX_PRIORITY = 8 };

config_t *configOf(Where where)
{
	switch (where) {
	case USER:
		return obs_frontend_get_user_config();
	case APP:
		return obs_frontend_get_app_config();
	default:
		return obs_frontend_get_profile_config();
	}
}

class SettingsWindow : public QDialog {
public:
	explicit SettingsWindow(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(msg("Settings.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		setMinimumSize(640, 480);
		resize(760, 600);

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
		/* 04/12: "Som do computador" saiu (decisão dela de 02/12): tudo dele está na janela Som */
		addPage(msg("Settings.Keys"), buildKeys());
		addPage(msg("Settings.General"), buildGeneral());
		/* 06/12 (pedido dela): os arquivos de fora — VST para o som e LUT para a cor */
		addPage(msg("Bib.Title"), buildPlugins());
		/* 09/12 (ela): o que era o "Avançado" (menus do OBS) mora aqui */
		addPage(msg("Sys.Title"), buildSystem());
		connect(parts, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
		parts->setCurrentRow(0);

		/* Pé: Cancelar e Salvar (02/12: sem o link para a janela antiga). */
		auto *line = new QFrame(this);
		line->setFixedHeight(1);
		line->setStyleSheet(QStringLiteral("background: #2A2A2A;"));
		outer->addWidget(line);
		outer->addSpacing(12);
		auto *foot = new QHBoxLayout();
		foot->setContentsMargins(16, 0, 16, 0);
		foot->addStretch(1);
		auto *cancel = new QPushButton(msg("Settings.Cancel"), this);
		auto *save = new QPushButton(msg("Settings.Save"), this);
		save->setDefault(true);
		save->setStyleSheet(QStringLiteral(
			"QPushButton { background: #FFFFFF; color: #141414; border: none; border-radius: 6px;"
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
	}

private:
	/* Uma opção ligada a um lugar das configurações: sabe se mudou e como gravar. */
	struct Option {
		std::function<bool()> changed;
		std::function<void()> save;
		int effect = FX_NONE;
		int page = 0;
	};
	std::vector<Option> options;
	int buildingPage = 0;

	QListWidget *parts = nullptr;
	QStackedWidget *pages = nullptr;

	/* Imagem */
	QButtonGroup *sizeGroup = nullptr;
	QButtonGroup *fpsGroup = nullptr;
	QComboBox *outSize = nullptr;
	QComboBox *fpsCommon = nullptr;
	QString startOutSize;
	QString startFps; /* "custom" = número inteiro ou fração, escrito em fpsCustom */
	QLineEdit *fpsCustom = nullptr;
	QString startFpsText;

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
		buildingPage = pages->count();
		auto *page = new QWidget();
		layout = new QVBoxLayout(page);
		layout->setContentsMargins(20, 18, 20, 12);
		layout->setSpacing(10);
		return page;
	}

	/* "Mais opções ▸": fechado; um clique abre o resto (decisão dela de 02/12). */
	QVBoxLayout *addMore(QVBoxLayout *layout, QWidget *page)
	{
		layout->addSpacing(10);
		auto *line = new QFrame(page);
		line->setFixedHeight(1);
		line->setStyleSheet(QStringLiteral("background: #2A2A2A;"));
		layout->addWidget(line);
		auto *toggle = new QToolButton(page);
		toggle->setText(msg("Settings.MoreOptions"));
		toggle->setCheckable(true);
		toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		toggle->setArrowType(Qt::RightArrow);
		toggle->setCursor(Qt::PointingHandCursor);
		toggle->setStyleSheet(
			QStringLiteral("QToolButton { border: none; color: #A8A8A8; font-weight: 600; padding: 4px 0; }"
				       "QToolButton:hover { color: #FFFFFF; }"));
		layout->addWidget(toggle);
		auto *box = new QWidget(page);
		auto *inner = new QVBoxLayout(box);
		inner->setContentsMargins(0, 4, 0, 0);
		inner->setSpacing(10);
		box->setVisible(false);
		layout->addWidget(box);
		connect(toggle, &QToolButton::toggled, box, [toggle, box](bool open) {
			toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
			box->setVisible(open);
		});
		return inner;
	}

	QLabel *fieldLabel(const QString &text, QWidget *parent)
	{
		auto *label = new QLabel(text, parent);
		label->setStyleSheet(QStringLiteral("color: #A8A8A8;"));
		return label;
	}

	void addOption(std::function<bool()> changed, std::function<void()> save, int effect)
	{
		options.push_back({std::move(changed), std::move(save), effect, buildingPage});
	}

	QCheckBox *addBool(QVBoxLayout *layout, QWidget *parent, Where where, const char *section, const char *key,
			   const char *text, int effect, const char *hint = nullptr)
	{
		config_t *config = configOf(where);
		bool start = config && config_get_bool(config, section, key);
		auto *box = new QCheckBox(msg(text), parent);
		box->setChecked(start);
		layout->addWidget(box);
		if (hint) {
			layout->addWidget(hintLabel(msg(hint), parent));
		}
		addOption([box, start]() { return box->isChecked() != start; },
			  [box, where, section, key]() {
				  if (config_t *c = configOf(where)) {
					  config_set_bool(c, section, key, box->isChecked());
				  }
			  },
			  effect);
		return box;
	}

	/* Uma lista de escolhas gravada como texto (o .ini guarda tudo como texto, números também). */
	QComboBox *addChoice(QVBoxLayout *layout, QWidget *parent, Where where, const char *section, const char *key,
			     const char *title, const std::vector<std::pair<QString, QString>> &items, int effect,
			     const char *hint = nullptr)
	{
		config_t *config = configOf(where);
		const char *raw = config ? config_get_string(config, section, key) : nullptr;
		QString start = QString::fromUtf8(raw ? raw : "");
		layout->addWidget(fieldLabel(msg(title), parent));
		auto *combo = new QComboBox(parent);
		for (const auto &item : items) {
			combo->addItem(item.first, item.second);
		}
		int at = combo->findData(start);
		if (at < 0 && !start.isEmpty()) {
			combo->addItem(start, start);
			at = combo->count() - 1;
		}
		combo->setCurrentIndex(std::max(at, 0));
		QString shown = combo->currentData().toString();
		layout->addWidget(combo);
		if (hint) {
			layout->addWidget(hintLabel(msg(hint), parent));
		}
		addOption([combo, shown]() { return combo->currentData().toString() != shown; },
			  [combo, where, section, key]() {
				  if (config_t *c = configOf(where)) {
					  config_set_string(c, section, key,
							    combo->currentData().toString().toUtf8().constData());
				  }
			  },
			  effect);
		return combo;
	}

	QSpinBox *addNumber(QVBoxLayout *layout, QWidget *parent, Where where, const char *section, const char *key,
			    const char *title, int minimum, int maximum, const QString &suffix, int effect,
			    bool asDouble = false, const char *hint = nullptr)
	{
		config_t *config = configOf(where);
		int start = 0;
		if (config) {
			start = asDouble ? (int)std::lround(config_get_double(config, section, key))
					 : (int)config_get_int(config, section, key);
		}
		layout->addWidget(fieldLabel(msg(title), parent));
		auto *spin = new QSpinBox(parent);
		spin->setRange(minimum, maximum);
		spin->setSuffix(suffix);
		spin->setValue(start);
		spin->setMaximumWidth(180);
		int shown = spin->value();
		layout->addWidget(spin);
		if (hint) {
			layout->addWidget(hintLabel(msg(hint), parent));
		}
		addOption([spin, shown]() { return spin->value() != shown; },
			  [spin, where, section, key, asDouble]() {
				  if (config_t *c = configOf(where)) {
					  if (asDouble) {
						  config_set_double(c, section, key, (double)spin->value());
					  } else {
						  config_set_int(c, section, key, spin->value());
					  }
				  }
			  },
			  effect);
		return spin;
	}

	/* ---------- Imagem ---------- */

	QWidget *buildImage()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);

		struct obs_video_info ovi = {};
		obs_get_video_info(&ovi);
		config_t *profile = obs_frontend_get_profile_config();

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
		layout->addWidget(hintLabel(msg("Settings.FpsHint"), page));

		QVBoxLayout *more = addMore(layout, page);

		/* Tamanho da imagem (outros tamanhos): os dois botões de cima escrevem aqui. */
		more->addWidget(fieldLabel(msg("Settings.OutputSize"), page));
		outSize = new QComboBox(page);
		outSize->setEditable(true);
		for (const char *s :
		     {"1920x1080", "1600x900", "1280x720", "1152x648", "1024x576", "854x480", "640x360"}) {
			outSize->addItem(QString::fromUtf8(s));
		}
		startOutSize = sizeText(ovi.output_width, ovi.output_height);
		outSize->setCurrentText(startOutSize);
		outSize->setMaximumWidth(220);
		more->addWidget(outSize);
		more->addWidget(hintLabel(msg("Settings.OutputSizeHint"), page));

		/* Tamanho da tela de trabalho (base). */
		more->addWidget(fieldLabel(msg("Settings.BaseSize"), page));
		auto *baseSize = new QComboBox(page);
		baseSize->setEditable(true);
		for (const char *s : {"1920x1080", "2560x1440", "3840x2160", "1280x720"}) {
			baseSize->addItem(QString::fromUtf8(s));
		}
		QString startBase = sizeText(ovi.base_width, ovi.base_height);
		baseSize->setCurrentText(startBase);
		baseSize->setMaximumWidth(220);
		more->addWidget(baseSize);
		more->addWidget(hintLabel(msg("Settings.BaseSizeHint"), page));
		addOption([baseSize, startBase]() { return baseSize->currentText().trimmed() != startBase; },
			  [baseSize]() {
				  uint32_t cx, cy;
				  config_t *p = obs_frontend_get_profile_config();
				  if (p && parseSize(baseSize->currentText(), cx, cy)) {
					  config_set_uint(p, "Video", "BaseCX", cx);
					  config_set_uint(p, "Video", "BaseCY", cy);
				  }
			  },
			  FX_VIDEO);

		/* Quadros por segundo (outros valores). */
		more->addWidget(fieldLabel(msg("Settings.FpsOtherTitle"), page));
		fpsCommon = new QComboBox(page);
		for (const char *f : {"10", "20", "24 NTSC", "25 PAL", "29.97", "30", "48", "50 PAL", "59.94", "60"}) {
			QString name = QString::fromUtf8(f);
			fpsCommon->addItem(QString(name)
						   .replace(QStringLiteral(" NTSC"), QString())
						   .replace(QStringLiteral(" PAL"), QString()),
					   name);
		}
		/* "Outro valor": um número inteiro (50) ou uma fração (30000/1001), como na janela antiga. */
		fpsCommon->addItem(msg("Settings.FpsCustom"), QStringLiteral("custom"));
		uint64_t fpsType = profile ? config_get_uint(profile, "Video", "FPSType") : 0;
		startFps = fpsType == 0 && profile ? QString::fromUtf8(config_get_string(profile, "Video", "FPSCommon"))
						   : QString();
		if (startFps.isEmpty() || fpsCommon->findData(startFps) < 0) {
			startFps = QStringLiteral("custom");
			if (fpsType == 1 && profile) {
				startFpsText = QString::number(config_get_uint(profile, "Video", "FPSInt"));
			} else if (fpsType == 2 && profile) {
				startFpsText = QStringLiteral("%1/%2")
						       .arg(config_get_uint(profile, "Video", "FPSNum"))
						       .arg(config_get_uint(profile, "Video", "FPSDen"));
			} else if (ovi.fps_den == 1) {
				startFpsText = QString::number(ovi.fps_num);
			} else {
				startFpsText = QStringLiteral("%1/%2").arg(ovi.fps_num).arg(ovi.fps_den);
			}
		}
		fpsCommon->setCurrentIndex(std::max(0, fpsCommon->findData(startFps)));
		fpsCommon->setMaximumWidth(220);
		more->addWidget(fpsCommon);
		fpsCustom = new QLineEdit(startFpsText, page);
		fpsCustom->setPlaceholderText(msg("Settings.FpsCustomHint"));
		fpsCustom->setToolTip(msg("Settings.FpsCustomHint"));
		fpsCustom->setMaximumWidth(220);
		fpsCustom->setVisible(startFps == QStringLiteral("custom"));
		more->addWidget(fpsCustom);
		connect(fpsCommon, &QComboBox::currentIndexChanged, this, [this](int) {
			fpsCustom->setVisible(fpsCommon->currentData().toString() == QStringLiteral("custom"));
		});

		/* Os botões de cima e as listas de "Mais opções" andam juntos. */
		auto syncTop = [this]() {
			QString size = outSize->currentText().trimmed();
			sizeGroup->setExclusive(false);
			sizeGroup->button(0)->setChecked(size == QStringLiteral("1920x1080"));
			sizeGroup->button(1)->setChecked(size == QStringLiteral("1280x720"));
			sizeGroup->setExclusive(true);
			QString fps = fpsCommon->currentData().toString();
			fpsGroup->setExclusive(false);
			fpsGroup->button(0)->setChecked(fps == QStringLiteral("30"));
			fpsGroup->button(1)->setChecked(fps == QStringLiteral("60"));
			fpsGroup->setExclusive(true);
		};
		connect(sizeGroup, &QButtonGroup::idClicked, this, [this](int id) {
			outSize->setCurrentText(id == 0 ? QStringLiteral("1920x1080") : QStringLiteral("1280x720"));
		});
		connect(fpsGroup, &QButtonGroup::idClicked, this, [this](int id) {
			fpsCommon->setCurrentIndex(
				fpsCommon->findData(id == 0 ? QStringLiteral("30") : QStringLiteral("60")));
		});
		connect(outSize, &QComboBox::currentTextChanged, this, [syncTop](const QString &) { syncTop(); });
		connect(fpsCommon, &QComboBox::currentIndexChanged, this, [syncTop](int) { syncTop(); });
		syncTop();

		addChoice(more, page, PROFILE, "Video", "ScaleType", "Settings.ScaleType",
			  {{msg("Settings.ScaleBilinear"), QStringLiteral("bilinear")},
			   {msg("Settings.ScaleArea"), QStringLiteral("area")},
			   {msg("Settings.ScaleBicubic"), QStringLiteral("bicubic")},
			   {msg("Settings.ScaleLanczos"), QStringLiteral("lanczos")}},
			  FX_VIDEO, "Settings.ScaleTypeHint");

		more->addSpacing(6);
		more->addWidget(sectionTitle(msg("Settings.ColorTitle"), page));
		addChoice(more, page, PROFILE, "Video", "ColorFormat", "Settings.ColorFormat",
			  {{QStringLiteral("NV12 (8 bits) — ") + msg("Settings.Usual"), QStringLiteral("NV12")},
			   {QStringLiteral("I420 (8 bits)"), QStringLiteral("I420")},
			   {QStringLiteral("I444 (8 bits)"), QStringLiteral("I444")},
			   {QStringLiteral("P010 (10 bits)"), QStringLiteral("P010")},
			   {QStringLiteral("I010 (10 bits)"), QStringLiteral("I010")},
			   {QStringLiteral("P216 (16 bits)"), QStringLiteral("P216")},
			   {QStringLiteral("P416 (16 bits)"), QStringLiteral("P416")},
			   {QStringLiteral("BGRA (8 bits)"), QStringLiteral("RGB")}},
			  FX_VIDEO);
		addChoice(more, page, PROFILE, "Video", "ColorSpace", "Settings.ColorSpace",
			  {{QStringLiteral("Rec. 709 — ") + msg("Settings.Usual"), QStringLiteral("709")},
			   {QStringLiteral("Rec. 601"), QStringLiteral("601")},
			   {QStringLiteral("sRGB"), QStringLiteral("sRGB")},
			   {QStringLiteral("Rec. 2100 (PQ)"), QStringLiteral("2100PQ")},
			   {QStringLiteral("Rec. 2100 (HLG)"), QStringLiteral("2100HLG")}},
			  FX_VIDEO);
		addChoice(more, page, PROFILE, "Video", "ColorRange", "Settings.ColorRange",
			  {{msg("Settings.RangePartial"), QStringLiteral("Partial")},
			   {msg("Settings.RangeFull"), QStringLiteral("Full")}},
			  FX_VIDEO);
		addNumber(more, page, PROFILE, "Video", "SdrWhiteLevel", "Settings.SdrWhite", 80, 480,
			  QStringLiteral(" nits"), FX_VIDEO);
		addNumber(more, page, PROFILE, "Video", "HdrNominalPeakLevel", "Settings.HdrPeak", 400, 10000,
			  QStringLiteral(" nits"), FX_VIDEO, false, "Settings.HdrHint");
#ifdef _WIN32
		more->addSpacing(6);
		addChoice(more, page, APP, "Video", "Renderer", "Settings.Renderer",
			  {{QStringLiteral("Direct3D 11 — ") + msg("Settings.Usual"), QStringLiteral("Direct3D 11")},
			   { QStringLiteral("OpenGL"),
			     QStringLiteral("OpenGL") }},
			  FX_RESTART, "Settings.RestartHint");
#endif

		if (somethingOnAir()) {
			auto *busy = new QLabel(msg("Settings.ImageBusy"), page);
			busy->setWordWrap(true);
			busy->setStyleSheet(QStringLiteral("color: #F2F2F2;"));
			layout->insertWidget(0, busy);
		}
		layout->addStretch(1);
		return page;
	}

	/* ---------- Som ---------- */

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

		QVBoxLayout *more = addMore(layout, page);

		/* Os outros aparelhos: o 2º som do computador (canal 2) e mais 3 microfones (os canais
		 * de microfone que não são o principal). */
		more->addWidget(sectionTitle(msg("Settings.MoreDevices"), page));
		addDevice(more, page, 2, DESKTOP_ID, msg("Settings.SoundDesktop2"));
		int primary = micChannel > 0 ? micChannel : FIRST_MIC_CHANNEL;
		int number = 2;
		for (int channel = FIRST_MIC_CHANNEL; channel <= LAST_MIC_CHANNEL; channel++) {
			if (channel != primary) {
				addDevice(more, page, channel, MIC_ID, msg("Settings.SoundMicN").arg(number++));
			}
		}

		/* Ouvir pelo (fone do operador). */
		if (obs_audio_monitoring_available()) {
			more->addSpacing(6);
			more->addWidget(sectionTitle(msg("Settings.Monitoring"), page));
			auto *monitor = new QComboBox(page);
			monitor->addItem(msg("Settings.MonitoringDefault"), QStringLiteral("default"));
			obs_enum_audio_monitoring_devices(
				[](void *data, const char *name, const char *id) {
					static_cast<QComboBox *>(data)->addItem(QString::fromUtf8(name),
										QString::fromUtf8(id));
					return true;
				},
				monitor);
			config_t *profile = obs_frontend_get_profile_config();
			const char *id = profile ? config_get_string(profile, "Audio", "MonitoringDeviceId") : nullptr;
			int at = monitor->findData(QString::fromUtf8(id && *id ? id : "default"));
			monitor->setCurrentIndex(std::max(at, 0));
			QString start = monitor->currentData().toString();
			more->addWidget(monitor);
			more->addWidget(hintLabel(msg("Settings.MonitoringHint"), page));
			addOption(
				[monitor, start]() { return monitor->currentData().toString() != start; },
				[monitor]() {
					QByteArray name = monitor->currentText().toUtf8();
					QByteArray devId = monitor->currentData().toString().toUtf8();
					if (config_t *p = obs_frontend_get_profile_config()) {
						config_set_string(p, "Audio", "MonitoringDeviceName", name.constData());
						config_set_string(p, "Audio", "MonitoringDeviceId", devId.constData());
					}
					obs_set_audio_monitoring_device(name.constData(), devId.constData());
				},
				FX_NONE);
		}

		more->addSpacing(6);
		more->addWidget(sectionTitle(msg("Settings.SoundQuality"), page));
		addChoice(more, page, PROFILE, "Audio", "SampleRate", "Settings.SampleRate",
			  {{QStringLiteral("48 kHz — ") + msg("Settings.Usual"), QStringLiteral("48000")},
			   {QStringLiteral("44,1 kHz"), QStringLiteral("44100")}},
			  FX_RESTART);
		addChoice(more, page, PROFILE, "Audio", "ChannelSetup", "Settings.Channels",
			  {{msg("Settings.Stereo"), QStringLiteral("Stereo")},
			   {msg("Settings.Mono"), QStringLiteral("Mono")},
			   {QStringLiteral("2.1"), QStringLiteral("2.1")},
			   {QStringLiteral("4.0"), QStringLiteral("4.0")},
			   {QStringLiteral("4.1"), QStringLiteral("4.1")},
			   {QStringLiteral("5.1"), QStringLiteral("5.1")},
			   {QStringLiteral("7.1"), QStringLiteral("7.1")}},
			  FX_RESTART);
		addBool(more, page, USER, "Audio", "LowLatencyAudioBuffering", "Settings.LowLatencyAudio", FX_RESTART,
			"Settings.LowLatencyAudioHint");
#ifdef _WIN32
		addBool(more, page, APP, "Audio", "DisableAudioDucking", "Settings.NoDucking", FX_RESTART,
			"Settings.NoDuckingHint");
#endif
		more->addWidget(hintLabel(msg("Settings.RestartHint"), page));

		/* Apertar para falar / para calar, por entrada de som. */
		more->addSpacing(6);
		more->addWidget(sectionTitle(msg("Settings.PushTitle"), page));
		more->addWidget(hintLabel(msg("Settings.PushHint"), page));
		std::vector<std::string> names;
		obs_enum_sources(
			[](void *data, obs_source_t *source) {
				if ((obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO) &&
				    !obs_obj_is_private(source)) {
					static_cast<std::vector<std::string> *>(data)->emplace_back(
						obs_source_get_name(source));
				}
				return true;
			},
			&names);
		for (int channel = 1; channel <= 6; channel++) {
			obs_source_t *source = obs_get_output_source(channel);
			if (source) {
				std::string name = obs_source_get_name(source);
				if (std::find(names.begin(), names.end(), name) == names.end()) {
					names.push_back(name);
				}
				obs_source_release(source);
			}
		}
		std::sort(names.begin(), names.end());
		for (const std::string &name : names) {
			addPush(more, page, name);
		}

		layout->addStretch(1);
		return page;
	}

	void addDevice(QVBoxLayout *layout, QWidget *page, int channel, const char *sourceId, const QString &title)
	{
		layout->addWidget(fieldLabel(title, page));
		auto *combo = new QComboBox(page);
		QString start = deviceOf(channel);
		fillDevices(combo, sourceId, start);
		layout->addWidget(combo);
		QString shown = combo->currentData().toString();
		addOption([combo, shown]() { return combo->currentData().toString() != shown; },
			  [combo, channel, sourceId, title]() {
				  setDevice(channel, sourceId, combo->currentData().toString(), title);
			  },
			  FX_NONE);
	}

	void addPush(QVBoxLayout *layout, QWidget *page, const std::string &name)
	{
		obs_source_t *source = obs_get_source_by_name(name.c_str());
		if (!source) {
			for (int channel = 1; channel <= 6 && !source; channel++) {
				obs_source_t *global = obs_get_output_source(channel);
				if (global && name == obs_source_get_name(global)) {
					source = global;
				} else {
					obs_source_release(global);
				}
			}
		}
		if (!source) {
			return;
		}
		bool talkOn = obs_source_push_to_talk_enabled(source);
		bool muteOn = obs_source_push_to_mute_enabled(source);
		int talkDelay = (int)obs_source_get_push_to_talk_delay(source);
		int muteDelay = (int)obs_source_get_push_to_mute_delay(source);
		obs_weak_source_t *weak = obs_source_get_weak_source(source);
		obs_source_release(source);

		layout->addWidget(fieldLabel(QString::fromStdString(name), page));
		auto makeRow = [&](const char *text, bool on, int delay, QCheckBox *&box, QSpinBox *&spin) {
			auto *row = new QHBoxLayout();
			box = new QCheckBox(msg(text), page);
			box->setChecked(on);
			spin = new QSpinBox(page);
			spin->setRange(0, 10000);
			spin->setSingleStep(100);
			spin->setSuffix(QStringLiteral(" ms"));
			spin->setPrefix(msg("Settings.PushDelay") + QStringLiteral(" "));
			spin->setValue(delay);
			row->addWidget(box);
			row->addWidget(spin);
			row->addStretch(1);
			layout->addLayout(row);
		};
		QCheckBox *talk, *mute;
		QSpinBox *talkSpin, *muteSpin;
		makeRow("Settings.PushTalk", talkOn, talkDelay, talk, talkSpin);
		makeRow("Settings.PushMute", muteOn, muteDelay, mute, muteSpin);
		auto ref = std::shared_ptr<obs_weak_source_t>(weak,
							      [](obs_weak_source_t *w) { obs_weak_source_release(w); });
		addOption(
			[=]() {
				return talk->isChecked() != talkOn || mute->isChecked() != muteOn ||
				       talkSpin->value() != talkDelay || muteSpin->value() != muteDelay;
			},
			[=]() {
				obs_source_t *s = obs_weak_source_get_source(ref.get());
				if (!s) {
					return;
				}
				obs_source_enable_push_to_talk(s, talk->isChecked());
				obs_source_set_push_to_talk_delay(s, (uint64_t)talkSpin->value());
				obs_source_enable_push_to_mute(s, mute->isChecked());
				obs_source_set_push_to_mute_delay(s, (uint64_t)muteSpin->value());
				obs_source_release(s);
			},
			FX_NONE);
	}

	/* ---------- Teclas ---------- */

	/* Plugins (06/12): duas listas, Som (VST) e Cor (LUT). "+ adicionar" copia para a biblioteca; botão
	 * direito › Tirar (só o que foi adicionado pelo live). Vale na hora, sem esperar o Salvar. VST de
	 * outra pasta do computador fica em cinza; .dll de 32 bits em vermelho. */
	/* 09/12: Configurações › Sistema — perfil, coleção de cenas, gravações, pastas, registros e programa.
	 * Os botões chamam as mesmas ações do OBS (não são cópias). */
	static void acaoDoObs(const char *nome)
	{
		auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
		QAction *a = main ? main->findChild<QAction *>(nome) : nullptr;
		if (a) {
			QMetaObject::invokeMethod(a, "trigger", Qt::QueuedConnection);
		} else {
			blog(LOG_WARNING, "[projeto-live] Sistema: ação %s não encontrada", nome);
		}
	}

	QComboBox *perfis = nullptr;
	QComboBox *colecoes = nullptr;

	void encherListas()
	{
		auto encher = [](QComboBox *box, char **lista, char *atual) {
			QSignalBlocker block(box);
			box->clear();
			for (char **n = lista; n && *n; n++) {
				box->addItem(QString::fromUtf8(*n));
			}
			box->setCurrentText(QString::fromUtf8(atual ? atual : ""));
			bfree(lista);
			bfree(atual);
		};
		encher(perfis, obs_frontend_get_profiles(), obs_frontend_get_current_profile());
		encher(colecoes, obs_frontend_get_scene_collections(), obs_frontend_get_current_scene_collection());
	}

	QWidget *buildSystem()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);
		const QString estiloBotao = QStringLiteral(
			"QPushButton { background: #232323; border: 1px solid #3A3A3A; border-radius: 6px; padding: 5px 12px; }"
			"QPushButton:hover { background: #2C2C2C; }");
		auto linha = [&](const char *titulo, QComboBox **combo,
				 std::vector<std::pair<const char *, std::function<void()>>> botoes) {
			layout->addWidget(sectionTitle(msg(titulo), page));
			auto *row = new QHBoxLayout();
			row->setSpacing(6);
			if (combo) {
				*combo = new QComboBox(page);
				(*combo)->setMinimumWidth(200);
				row->addWidget(*combo);
			}
			for (auto &b : botoes) {
				auto *btn = new QPushButton(msg(b.first), page);
				btn->setStyleSheet(estiloBotao);
				btn->setAutoDefault(false);
				auto fn = b.second;
				connect(btn, &QPushButton::clicked, this, [this, fn]() {
					fn();
					/* a ação do OBS abre a janela dela; a lista se acerta depois */
					QTimer::singleShot(800, this, [this]() { encherListas(); });
				});
				row->addWidget(btn);
			}
			row->addStretch(1);
			layout->addLayout(row);
			layout->addSpacing(8);
		};
		auto obs = [](const char *nome) {
			return [nome]() {
				acaoDoObs(nome);
			};
		};

		/* Live 12 (ela, 21/12): Perfil e Coleção = lista + "⋯" (as 6 ações num menu); uma largura só. */
		auto mais = [&](QHBoxLayout *row, std::vector<std::pair<const char *, std::function<void()>>> itens) {
			auto *dots = new QToolButton(page);
			dots->setText(QString::fromUtf8("⋯"));
			dots->setPopupMode(QToolButton::InstantPopup);
			dots->setCursor(Qt::PointingHandCursor);
			dots->setFixedSize(30, 30);
			dots->setStyleSheet(QStringLiteral(
				"QToolButton { background: #232323; border: 1px solid #3A3A3A; border-radius: 6px;"
				" color: #C8C8C8; font-size: 15px; }"
				"QToolButton:hover { background: #2C2C2C; }"
				"QToolButton::menu-indicator { image: none; width: 0; }"));
			auto *menu = new QMenu(dots);
			for (auto &item : itens) {
				auto fn = item.second;
				menu->addAction(msg(item.first), this, [this, fn]() {
					fn();
					QTimer::singleShot(800, this, [this]() { encherListas(); });
				});
			}
			dots->setMenu(menu);
			row->addWidget(dots);
		};
		auto lista = [&](const char *titulo, QComboBox **combo) {
			layout->addWidget(sectionTitle(msg(titulo), page));
			auto *row = new QHBoxLayout();
			row->setSpacing(6);
			*combo = new QComboBox(page);
			(*combo)->setMinimumWidth(240);
			row->addWidget(*combo, 1);
			layout->addLayout(row);
			return row;
		};

		QHBoxLayout *perfilRow = lista("Sys.Profile", &perfis);
		mais(perfilRow, {{"Sys.New", obs("actionNewProfile")},
				 {"Sys.Duplicate", obs("actionDupProfile")},
				 {"Sys.Rename", obs("actionRenameProfile")},
				 {"Sys.Remove", obs("actionRemoveProfile")},
				 {"Sys.Import", obs("actionImportProfile")},
				 {"Sys.Export", obs("actionExportProfile")}});
		perfilRow->addStretch(1);
		layout->addSpacing(8);

		QHBoxLayout *colecaoRow = lista("Sys.Collection", &colecoes);
		mais(colecaoRow, {{"Sys.NewF", obs("actionNewSceneCollection")},
				  {"Sys.Duplicate", obs("actionDupSceneCollection")},
				  {"Sys.Rename", obs("actionRenameSceneCollection")},
				  {"Sys.Remove", obs("actionRemoveSceneCollection")},
				  {"Sys.Import", obs("actionImportSceneCollection")},
				  {"Sys.Export", obs("actionExportSceneCollection")}});
		{
			auto *missing = new QPushButton(msg("Sys.Missing"), page);
			missing->setStyleSheet(estiloBotao);
			missing->setAutoDefault(false);
			connect(missing, &QPushButton::clicked, this, [obs]() { obs("actionShowMissingFiles")(); });
			colecaoRow->addWidget(missing);
		}
		colecaoRow->addStretch(1);
		layout->addSpacing(8);

		linha("Sys.Recordings", nullptr,
		      {{"Sys.ShowRecordings", obs("actionShow_Recordings")}, {"Sys.Remux", obs("actionRemux")}});
		linha("Sys.Folders", nullptr,
		      {{"Sys.SettingsFolder", obs("actionShowSettingsFolder")},
		       {"Sys.ProfileFolder", obs("actionShowProfileFolder")},
		       {"Sys.CrashLogs", obs("actionShowCrashLogs")}});
		/* "Registros…" no fim da linha das pastas: menu com abrir a pasta e ver o registro atual */
		{
			auto *row = static_cast<QHBoxLayout *>(layout->itemAt(layout->count() - 2)->layout());
			auto *logs = new QPushButton(msg("Sys.Logs"), page);
			logs->setStyleSheet(estiloBotao +
					    QStringLiteral("QPushButton::menu-indicator { image: none; width: 0; }"));
			logs->setAutoDefault(false);
			auto *menu = new QMenu(logs);
			menu->addAction(msg("Sys.ShowLogs"), this, [obs]() { obs("actionShowLogs")(); });
			menu->addAction(msg("Sys.CurrentLog"), this, [obs]() { obs("actionViewCurrentLog")(); });
			logs->setMenu(menu);
			if (row) {
				row->insertWidget(row->count() - 1, logs);
			}
		}
		linha("Sys.Program", nullptr,
		      {{"Sys.Repair", obs("actionRepair")},
		       {"Sys.SafeMode", obs("actionRestartSafe")},
		       {"Sys.TestDesk",
			[this]() {
				pl_mesa_teste_open(this);
			}},
		       {"Sys.About", obs("actionShowAbout")}});
		layout->addStretch(1);

		encherListas();
		/* trocar de perfil ou de coleção vale na hora (como no menu do OBS) */
		connect(perfis, &QComboBox::textActivated, this, [this](const QString &n) {
			obs_frontend_set_current_profile(n.toUtf8().constData());
			QTimer::singleShot(800, this, [this]() { encherListas(); });
		});
		connect(colecoes, &QComboBox::textActivated, this, [this](const QString &n) {
			obs_frontend_set_current_scene_collection(n.toUtf8().constData());
			QTimer::singleShot(800, this, [this]() { encherListas(); });
		});
		return page;
	}

	QWidget *buildPlugins()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);
		addLibrary(layout, page, PL_BIB_VST, "Bib.VstTitle", "Bib.VstHint", "Bib.AddVstButton");
		layout->addSpacing(14);
		addLibrary(layout, page, PL_BIB_LUT, "Bib.LutTitle", "Bib.LutHint", "Bib.AddLutButton");
		layout->addStretch(1);
		return page;
	}

	void addLibrary(QVBoxLayout *layout, QWidget *page, PlBibTipo tipo, const char *title, const char *hint,
			const char *addText)
	{
		layout->addWidget(sectionTitle(msg(title), page));
		layout->addWidget(hintLabel(msg(hint), page));
		auto *list = new QListWidget(page);
		list->setMinimumHeight(150);
		list->setFocusPolicy(Qt::NoFocus);
		list->setSelectionMode(QAbstractItemView::NoSelection);
		list->setContextMenuPolicy(Qt::CustomContextMenu);
		list->setStyleSheet(QStringLiteral(
			"QListWidget { background: #1C1C1C; border: 1px solid #2A2A2A; border-radius: 6px; padding: 4px; }"
			"QListWidget::item { padding: 6px 8px; border-radius: 4px; }"
			"QListWidget::item:hover { background: #232323; }"));
		layout->addWidget(list);

		auto items = std::make_shared<std::vector<PlBibItem>>();
		auto fill = [list, items, tipo]() {
			list->clear();
			*items = pl_bib_lista(tipo);
			for (const PlBibItem &item : *items) {
				QString text = item.nome;
				if (item.bits32) {
					text += QStringLiteral("  ·  ") + msg("Bib.Bits32");
				} else if (!item.nosso) {
					text += QStringLiteral("  ·  ") + msg("Bib.OtherFolder");
				}
				auto *row = new QListWidgetItem(text, list);
				row->setToolTip(QDir::toNativeSeparators(item.caminho));
				row->setForeground(QColor(item.bits32  ? "#E5483B"
							  : item.nosso ? "#F2F2F2"
								       : "#8C8C8C"));
			}
			if (items->empty()) {
				auto *row = new QListWidgetItem(msg("Bib.Empty"), list);
				row->setForeground(QColor("#8C8C8C"));
				row->setFlags(Qt::NoItemFlags);
			}
		};
		fill();

		connect(list, &QListWidget::customContextMenuRequested, list,
			[this, list, items, tipo, fill](QPoint at) {
				int row = list->row(list->itemAt(at));
				if (row < 0 || row >= (int)items->size()) {
					return;
				}
				PlBibItem item = (*items)[row];
				QMenu menu(list);
				QAction *remove = menu.addAction(msg(item.nosso ? "Bib.Remove" : "Bib.RemoveOther"));
				remove->setEnabled(item.nosso);
				if (menu.exec(list->viewport()->mapToGlobal(at)) == remove &&
				    pl_bib_tirar(tipo, item, this)) {
					fill();
				}
			});

		auto *add = new QPushButton(msg(addText), page);
		connect(add, &QPushButton::clicked, page, [this, tipo, fill]() {
			if (!pl_bib_adicionar(tipo, this).isEmpty()) {
				fill();
			}
		});
		auto *row = new QHBoxLayout();
		row->addWidget(add);
		row->addStretch(1);
		layout->addLayout(row);
	}

	QWidget *buildKeys()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);
		layout->addWidget(hintLabel(msg("Settings.KeysHint"), page));

		keys = collectKeys();
		QVBoxLayout *more = nullptr;
		int lastGroup = -1;
		for (size_t i = 0; i < keys.size(); i++) {
			KeyRow &row = keys[i];
			QVBoxLayout *target = layout;
			if (row.group == OTHER_KEYS) {
				if (!more) {
					more = addMore(layout, page);
					addChoice(more, page, USER, "General", "HotkeyFocusType", "Settings.KeysFocus",
						  {{msg("Settings.KeysFocusAlways"),
						    QStringLiteral("NeverDisableHotkeys")},
						   {msg("Settings.KeysFocusOutside"),
						    QStringLiteral("DisableHotkeysInFocus")},
						   {msg("Settings.KeysFocusInside"),
						    QStringLiteral("DisableHotkeysOutOfFocus")}},
						  FX_UI);
				}
				target = more;
			}
			if (row.group != lastGroup) {
				lastGroup = row.group;
				target->addSpacing(8);
				target->addWidget(sectionTitle(msg(GROUP_KEYS[row.group]), page));
			}
			auto *line = new QHBoxLayout();
			auto *label = new QLabel(row.label, page);
			label->setWordWrap(true);
			line->addWidget(label, 1);
			auto *button = new KeyButton(page);
			button->combo = row.combo;
			button->showCombo();
			button->onSet = [this, i](const obs_key_combination_t &c) {
				setKey(i, c);
			};
			keyButtons.push_back(button);
			line->addWidget(button);
			target->addLayout(line);
		}
		if (keys.empty()) {
			layout->addWidget(hintLabel(msg("Settings.KeysNone"), page));
		}
		if (!more) {
			more = addMore(layout, page);
			addChoice(more, page, USER, "General", "HotkeyFocusType", "Settings.KeysFocus",
				  {{msg("Settings.KeysFocusAlways"), QStringLiteral("NeverDisableHotkeys")},
				   {msg("Settings.KeysFocusOutside"), QStringLiteral("DisableHotkeysInFocus")},
				   {msg("Settings.KeysFocusInside"), QStringLiteral("DisableHotkeysOutOfFocus")}},
				  FX_UI);
		}
		keyNote = hintLabel(QString(), page);
		keyNote->setVisible(false);
		layout->insertWidget(1, keyNote);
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

	/* ---------- Geral ---------- */

	QWidget *buildGeneral()
	{
		QVBoxLayout *layout;
		QWidget *page = newPage(layout);

		config_t *user = obs_frontend_get_user_config();
		layout->addWidget(sectionTitle(msg("Settings.CloseOpenTitle"), page));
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

		/* Live 12 (ela, 21/12): "Ímã na prévia" à vista, com botões; outro valor de distância no Mais opções. */
		layout->addSpacing(8);
		layout->addWidget(sectionTitle(msg("Settings.MagnetTitle"), page));
		layout->addWidget(hintLabel(msg("Settings.MagnetText"), page));
		auto *magnetRow = new QHBoxLayout();
		magnetRow->setSpacing(0);
		const char *magnetKeys[3] = {"ScreenSnapping", "SourceSnapping", "CenterSnapping"};
		const char *magnetTexts[4] = {"Settings.MagnetEdges", "Settings.SnapSources", "Settings.SnapCenter",
					      "Settings.MagnetOff"};
		bool snapOn = user && config_get_bool(user, "BasicWindow", "SnappingEnabled");
		bool startPlaces[3];
		QPushButton *magnet[4];
		for (int i = 0; i < 4; i++) {
			magnet[i] = segment(msg(magnetTexts[i]), i, 4, page);
			magnet[i]->setMinimumHeight(34);
			magnetRow->addWidget(magnet[i], 1);
			if (i < 3) {
				startPlaces[i] = user && config_get_bool(user, "BasicWindow", magnetKeys[i]);
				magnet[i]->setChecked(snapOn && startPlaces[i]);
			}
		}
		magnet[3]->setChecked(!snapOn);
		magnetRow->addStretch(0);
		layout->addLayout(magnetRow);
		auto syncOff = [magnet]() {
			bool any = magnet[0]->isChecked() || magnet[1]->isChecked() || magnet[2]->isChecked();
			magnet[3]->setChecked(!any);
		};
		for (int i = 0; i < 3; i++) {
			connect(magnet[i], &QPushButton::clicked, this, syncOff);
		}
		connect(magnet[3], &QPushButton::clicked, this, [magnet]() {
			for (int i = 0; i < 3; i++) {
				magnet[i]->setChecked(false);
			}
			magnet[3]->setChecked(true);
		});
		std::array<QPushButton *, 4> magnetButtons = {magnet[0], magnet[1], magnet[2], magnet[3]};
		std::array<bool, 3> startArr = {startPlaces[0], startPlaces[1], startPlaces[2]};
		addOption(
			[magnetButtons, snapOn, startArr]() {
				bool off = magnetButtons[3]->isChecked();
				if (off != !snapOn) {
					return true;
				}
				for (int i = 0; i < 3 && !off; i++) {
					if (magnetButtons[i]->isChecked() != startArr[i]) {
						return true;
					}
				}
				return false;
			},
			[magnetButtons, magnetKeys]() {
				config_t *c = obs_frontend_get_user_config();
				if (!c) {
					return;
				}
				bool off = magnetButtons[3]->isChecked();
				config_set_bool(c, "BasicWindow", "SnappingEnabled", !off);
				/* desligado: guarda os lugares como estavam, para voltar igual */
				for (int i = 0; i < 3 && !off; i++) {
					config_set_bool(c, "BasicWindow", magnetKeys[i], magnetButtons[i]->isChecked());
				}
			},
			FX_UI);

		auto *distRow = new QHBoxLayout();
		distRow->setSpacing(0);
		distRow->addWidget(fieldLabel(msg("Settings.MagnetDistance"), page));
		distRow->addSpacing(12);
		const int distValues[3] = {3, 5, 10};
		QPushButton *dist[3];
		for (int i = 0; i < 3; i++) {
			dist[i] = segment(QStringLiteral("%1 px").arg(distValues[i]), i, 3, page);
			dist[i]->setMinimumHeight(34);
			dist[i]->setFixedWidth(72);
			distRow->addWidget(dist[i]);
		}
		distRow->addStretch(1);
		layout->addLayout(distRow);

		QVBoxLayout *more = addMore(layout, page);

		more->addWidget(sectionTitle(msg("Settings.LiveTitle"), page));
		addBool(more, page, USER, "BasicWindow", "WarnBeforeStartingStream", "Settings.WarnStart", FX_NONE);
		addBool(more, page, USER, "BasicWindow", "WarnBeforeStoppingRecord", "Settings.WarnStopRecord",
			FX_NONE);
		addBool(more, page, USER, "BasicWindow", "RecordWhenStreaming", "Settings.RecordWithStream", FX_NONE);
		addBool(more, page, USER, "BasicWindow", "KeepRecordingWhenStreamStops", "Settings.KeepRecording",
			FX_NONE);

		more->addSpacing(6);
		more->addWidget(sectionTitle(msg("Settings.PreviewTitle"), page));
		QSpinBox *distSpin = addNumber(more, page, USER, "BasicWindow", "SnapDistance", "Settings.SnapDistance",
					       0, 100, QStringLiteral(" px"), FX_UI, true);
		auto showDist = [dist, distValues, distSpin]() {
			for (int i = 0; i < 3; i++) {
				dist[i]->setChecked(distSpin->value() == distValues[i]);
			}
		};
		showDist();
		connect(distSpin, &QSpinBox::valueChanged, this, showDist);
		for (int i = 0; i < 3; i++) {
			int value = distValues[i];
			connect(dist[i], &QPushButton::clicked, this, [distSpin, value, showDist]() {
				distSpin->setValue(value);
				showDist();
			});
		}

		addBool(more, page, USER, "BasicWindow", "ShowSafeAreas", "Settings.SafeAreas", FX_UI,
			"Settings.SafeAreasHint");
		addBool(more, page, USER, "BasicWindow", "SpacingHelpersEnabled", "Settings.SpacingHelpers", FX_UI,
			"Settings.SpacingHelpersHint");
		addBool(more, page, USER, "BasicWindow", "OverflowHidden", "Settings.OverflowHidden", FX_UI);
		addBool(more, page, USER, "BasicWindow", "OverflowAlwaysVisible", "Settings.OverflowAlways", FX_UI);
		addBool(more, page, USER, "BasicWindow", "OverflowSelectionHidden", "Settings.OverflowSelection",
			FX_UI);

		more->addSpacing(6);
		more->addWidget(sectionTitle(msg("Settings.ProjectorsTitle"), page));
		more->addWidget(hintLabel(msg("Settings.ProjectorsHint"), page));
		addBool(more, page, USER, "BasicWindow", "HideProjectorCursor", "Settings.ProjectorCursor", FX_UI);
		addBool(more, page, USER, "BasicWindow", "ProjectorAlwaysOnTop", "Settings.ProjectorTop", FX_UI);
		addBool(more, page, USER, "BasicWindow", "SaveProjectors", "Settings.ProjectorSave", FX_UI);
		addBool(more, page, USER, "BasicWindow", "CloseExistingProjectors", "Settings.ProjectorOne", FX_UI);

		more->addSpacing(6);
		more->addWidget(sectionTitle(msg("Settings.ProgramTitle"), page));
		addChoice(more, page, USER, "General", "Language", "Settings.Language",
			  {{QStringLiteral("Português (Brasil)"), QStringLiteral("pt-BR")},
			   {QStringLiteral("English"), QStringLiteral("en-US")}},
			  FX_RESTART);
#ifdef _WIN32
		addBool(more, page, USER, "BasicWindow", "HideOBSWindowsFromCapture", "Settings.HideFromCapture", FX_UI,
			"Settings.HideFromCaptureHint");
		addChoice(more, page, APP, "General", "ProcessPriority", "Settings.Priority",
			  {{msg("Settings.PriorityNormal"), QStringLiteral("Normal")},
			   {msg("Settings.PriorityAbove"), QStringLiteral("AboveNormal")},
			   {msg("Settings.PriorityHigh"), QStringLiteral("High")},
			   {msg("Settings.PriorityBelow"), QStringLiteral("BelowNormal")},
			   { msg("Settings.PriorityIdle"),
			     QStringLiteral("Idle") }},
			  FX_PRIORITY, "Settings.PriorityHint");
#endif
		addBool(more, page, APP, "General", "BrowserHWAccel", "Settings.BrowserAccel", FX_RESTART,
			"Settings.BrowserAccelHint");
		more->addWidget(hintLabel(msg("Settings.RestartHint"), page));

		layout->addStretch(1);
		return page;
	}

	bool apply()
	{
		/* Imagem: só com nada no ar (o programa não troca a imagem com saída ligada). */
		uint32_t cx = 0, cy = 0;
		QString wantSize = outSize->currentText().trimmed();
		bool sizeChanged = wantSize != startOutSize;
		if (sizeChanged && !parseSize(wantSize, cx, cy)) {
			parts->setCurrentRow(0);
			somun_tell(this, msg("Settings.Title"), msg("Settings.BadSize"));
			return false;
		}
		QString wantFps = fpsCommon->currentData().toString();
		QString wantFpsText = fpsCustom->text().trimmed();
		bool fpsCustomOn = wantFps == QStringLiteral("custom");
		bool fpsChanged = wantFps != startFps || (fpsCustomOn && wantFpsText != startFpsText);
		uint32_t fpsNum = 0, fpsDen = 1;
		if (fpsChanged && fpsCustomOn) {
			QStringList piece = wantFpsText.split('/');
			bool okNum = false, okDen = true;
			fpsNum = piece.value(0).trimmed().toUInt(&okNum);
			if (piece.size() == 2) {
				fpsDen = piece.value(1).trimmed().toUInt(&okDen);
			}
			if (piece.size() > 2 || !okNum || !okDen || !fpsNum || !fpsDen || fpsNum / fpsDen > 1000) {
				parts->setCurrentRow(0);
				somun_tell(this, msg("Settings.Title"), msg("Settings.BadFps"));
				return false;
			}
		}

		int effects = 0;
		for (const Option &o : options) {
			if (o.changed()) {
				effects |= o.effect;
			}
		}
		bool videoChanged = sizeChanged || fpsChanged || (effects & FX_VIDEO);
		if (videoChanged && somethingOnAir()) {
			somun_tell(this, msg("Settings.Title"), msg("Settings.ImageBusy"));
			parts->setCurrentRow(0);
			return false;
		}

		config_t *profile = obs_frontend_get_profile_config();
		if (profile && sizeChanged) {
			config_set_uint(profile, "Video", "OutputCX", cx);
			config_set_uint(profile, "Video", "OutputCY", cy);
		}
		if (profile && fpsChanged && !fpsCustomOn) {
			config_set_uint(profile, "Video", "FPSType", 0);
			config_set_string(profile, "Video", "FPSCommon", wantFps.toUtf8().constData());
		} else if (profile && fpsChanged && fpsDen == 1 && !wantFpsText.contains('/')) {
			config_set_uint(profile, "Video", "FPSType", 1);
			config_set_uint(profile, "Video", "FPSInt", fpsNum);
		} else if (profile && fpsChanged) {
			config_set_uint(profile, "Video", "FPSType", 2);
			config_set_uint(profile, "Video", "FPSNum", fpsNum);
			config_set_uint(profile, "Video", "FPSDen", fpsDen);
		}

		/* Tudo de "Mais opções" (e o resto ligado a um lugar das configurações). */
		for (const Option &o : options) {
			if (o.changed()) {
				o.save();
			}
		}

		/* Som (04/12: a página saiu — só quando ela existe; sem isto o Salvar derrubava o live) */
		QString wantDesktop = desktop ? desktop->currentData().toString() : startDesktop;
		if (wantDesktop != startDesktop) {
			setDevice(DESKTOP_CHANNEL, DESKTOP_ID, wantDesktop, msg("Settings.SoundDesktopName"));
		}
		QString wantMic = mic ? mic->currentData().toString() : startMic;
		if (wantMic != startMic) {
			int channel = firstMicChannel();
			setDevice(channel > 0 ? channel : FIRST_MIC_CHANNEL, MIC_ID, wantMic,
				  msg("Settings.SoundMicName"));
		}

		/* Teclas */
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

		/* Geral */
		config_t *user = obs_frontend_get_user_config();
		if (user) {
			config_set_bool(user, "General", "ConfirmOnExit", confirm->isChecked());
		}
#ifdef _WIN32
		if (startup && startup->isChecked() != startupOn() && !setStartup(startup->isChecked())) {
			somun_tell(this, msg("Settings.Title"), msg("Settings.StartupFailed"));
		}
#endif

		if (profile) {
			config_save_safe(profile, "tmp", nullptr);
		}
		if (user) {
			config_save_safe(user, "tmp", nullptr);
		}
		if (config_t *app = obs_frontend_get_app_config()) {
			config_save_safe(app, "tmp", nullptr);
		}

		if (videoChanged) {
			obs_frontend_reset_video();
			blog(LOG_INFO, "[projeto-live] configurações: imagem %s, quadros %s",
			     wantSize.toUtf8().constData(),
			     wantFps.isEmpty() ? "(como estava)" : wantFps.toUtf8().constData());
		}
		if (effects & FX_UI) {
			if (QObject *main = static_cast<QObject *>(obs_frontend_get_main_window())) {
				QMetaObject::invokeMethod(main, "PlApplyUiSettings", Qt::QueuedConnection);
			}
		}
		if (effects & FX_PRIORITY) {
			applyPriority();
		}
		obs_frontend_save();
		if (effects & FX_RESTART) {
			somun_tell(this, msg("Settings.Title"), msg("Settings.RestartNow"));
		}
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
	applyPriority();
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
