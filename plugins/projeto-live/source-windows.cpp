/*
 * somun live (01/12): as nossas janelas de Propriedades e de Filtros das entradas.
 *
 * Decisões dela (01/12):
 *  - Propriedades: o principal de cada tipo em cima e o resto numa seção "Mais opções" (fechada, abre
 *    com um clique). Revisto por ela 02/12: as nossas janelas têm TODAS as funções e as antigas vão
 *    sendo desligadas; sem link para a janela antiga. Tipos fora da lista mostram tudo aberto.
 *  - Filtros: uma lista só (som e imagem juntos) à esquerda, com caixinha de liga/desliga e arrastar
 *    para reordenar; prévia da imagem; os ajustes do filtro escolhido embaixo da prévia. O "+" mostra
 *    Cor, Recorte, Fundo verde, Tirar ruído, Segurar picos, Ganho e Compressor; o resto em "Mais
 *    filtros...". O LUT fica de fora (é o Look das Artes, por cima de tudo).
 *  - As duas: muda na hora; Cancelar desfaz, Salvar guarda.
 *
 * O programa (frontend/widgets/OBSBasic_MainControls.cpp) pergunta pelos procs "somun_open_properties"
 * e "somun_open_filters" antes de abrir as janelas antigas, então todo lugar que abre Propriedades ou
 * Filtros (botão direito, duplo clique, ...) cai aqui.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "source-windows.h"
#include "somun-style.h"
#include "color-mode.h"
#include "phone-source.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>
#include <graphics/graphics.h>

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QApplication>
#include <QButtonGroup>
#include <QPainter>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFontDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QWidget *obsWindow()
{
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

const char *const COLOR_FILTER_ID = "somun_cor_filter"; /* a cor do Celular sem app (color-mode.cpp) */

/* ---------- O principal de cada tipo (aprovado por ela 01/12) ---------- */

const std::map<std::string, std::vector<std::string>> &mainKeys()
{
	static const std::map<std::string, std::vector<std::string>> keys = {
		{"projeto_live_phone_source",
		 {"connection", "sync_delay_auto", "sync_delay_ms", "sync_latency", "phone_audio", "somun_cor",
		  "somun_luz"}},
		{"dshow_input", {"video_device_id", "res_type", "resolution"}},
		{"ffmpeg_source", {"local_file", "looping", "restart_on_activate"}},
		{"image_source", {"file"}},
		{"text_gdiplus", {"text", "font", "color"}},
		{"text_ft2_source", {"text", "font", "color1"}},
		{"browser_source", {"url"}},
		{"monitor_capture", {"monitor_id", "monitor"}},
		{"window_capture", {"window"}},
		/* Filtros (o principal de cada um; o resto em "Mais opções"). */
		{"color_filter", {"brightness", "contrast", "saturation"}},
		{"crop_filter", {"left", "top", "right", "bottom"}},
		{"chroma_key_filter", {"key_color_type", "key_color", "similarity", "smoothness"}},
		{"noise_suppress_filter", {"method", "suppress_level"}},
		{"limiter_filter", {"threshold", "release_time"}},
		{"gain_filter", {"db"}},
		{"compressor_filter", {"ratio", "threshold"}},
		{"noise_gate_filter", {"open_threshold", "close_threshold"}},
		{"basic_eq_filter", {"low", "mid", "high"}},
	};
	return keys;
}

const std::vector<std::string> *keysFor(obs_source_t *source)
{
	const char *id = obs_source_get_unversioned_id(source);
	auto it = mainKeys().find(id ? id : "");
	return it == mainKeys().end() ? nullptr : &it->second;
}

/* Fonte de um combo, caixa etc. com a cara do somun. */
QString formStyle()
{
	return QStringLiteral(
		"QLabel { color: #F2F2F2; }"
		"QLineEdit, QPlainTextEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #232323; color: #F2F2F2;"
		" border: 1px solid #3A3A3A; border-radius: 6px; padding: 4px 6px; }"
		"QComboBox QAbstractItemView { background: #232323; color: #F2F2F2; selection-background-color: #3A3A3A; }"
		"QCheckBox { color: #F2F2F2; }"
		"QPushButton { background: #232323; color: #F2F2F2; border: 1px solid #3A3A3A; border-radius: 6px;"
		" padding: 5px 12px; }"
		"QPushButton:hover { background: #2C2C2C; }"
		"QPushButton:disabled, QLabel:disabled, QCheckBox:disabled { color: #8C8C8C; }");
}

QPushButton *primaryButton(const QString &text, QWidget *parent)
{
	auto *save = new QPushButton(text, parent);
	save->setDefault(true);
	save->setStyleSheet(
		QStringLiteral("QPushButton { background: #FFFFFF; color: #141414; border: none; border-radius: 6px;"
			       " font-weight: 600; padding: 6px 14px; }"
			       "QPushButton:hover { background: #E6E6E6; }"));
	return save;
}

/* Cor do OBS (0xAABBGGRR) <-> QColor. */
QColor toQColor(long long value)
{
	uint32_t v = (uint32_t)value;
	return QColor(v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF);
}

long long fromQColor(const QColor &c, bool alpha)
{
	uint32_t a = alpha ? (uint32_t)c.alpha() : 0xFFu;
	return (long long)((a << 24) | ((uint32_t)c.blue() << 16) | ((uint32_t)c.green() << 8) | (uint32_t)c.red());
}

/* ---------- Os ajustes de uma fonte ou filtro, desenhados por nós ---------- */

/* Mostra as propriedades de "source" (todas, ou só as de "only"). Cada mudança vale na hora. */
/* ---------- Molde novo (21/12, como a janela da cam. aprovada por ela) ---------- */

/* Liga/desliga em forma de chave. */
class Switch : public QAbstractButton {
public:
	explicit Switch(QWidget *parent = nullptr) : QAbstractButton(parent)
	{
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFixedSize(46, 26);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		bool on = isChecked();
		painter.setOpacity(isEnabled() ? 1.0 : 0.4);
		painter.setBrush(QColor(on ? SOMUN_WHITE : SOMUN_LINE2));
		painter.drawRoundedRect(QRectF(rect()), 13, 13);
		painter.setBrush(QColor(on ? SOMUN_BLACK : SOMUN_GRAY));
		painter.drawEllipse(QRectF(on ? 23 : 3, 3, 20, 20));
	}
};

/* Pílulas: escolha curta (até 3 opções), a escolhida em branco. */
QString pillStyle()
{
	/* 21/12: com o nome do objeto (somunPill), para o tema do programa não deixar a pílula quadrada */
	return QStringLiteral(
		/* raio maior que metade da altura faz o Qt desenhar quadrado: margem zero e raio 15 em 34 px */
		"QPushButton#somunPill { margin: 0px; padding: 0 16px; min-height: 0px;"
		" border-radius: 15px; border: 1px solid #3A3A3A; background: #232323; color: #A8A8A8;"
		" font-size: 14px; }"
		"QPushButton#somunPill:hover { color: #F2F2F2; }"
		"QPushButton#somunPill:checked { background: #FFFFFF; color: #141414; border-color: #FFFFFF;"
		" font-weight: 600; }");
}

class PropsView : public QScrollArea {
public:
	PropsView(QWidget *parent, obs_source_t *source, const std::vector<std::string> *only,
		  std::set<std::string> hide = {})
		: QScrollArea(parent),
		  source(obs_source_get_ref(source)),
		  hidden(std::move(hide))
	{
		if (only) {
			allowed.insert(only->begin(), only->end());
			filtered = true;
		}
		setWidgetResizable(true);
		setFrameShape(QFrame::NoFrame);
		setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }") + formStyle());
		reload();
	}

	~PropsView() override
	{
		if (props) {
			obs_properties_destroy(props);
		}
		obs_source_release(source);
	}

	/* Quantos ajustes apareceram (0 = este tipo não tem nada para mostrar aqui). */
	int shown() const { return shownCount; }

private:
	obs_source_t *source = nullptr;
	obs_properties_t *props = nullptr;
	std::set<std::string> allowed;
	std::set<std::string> hidden; /* ajustes que a janela mostra em outro lugar (ex.: Novo QR code) */
	bool filtered = false;
	int shownCount = 0;
	bool rebuildQueued = false;
	bool moreOpen = false;

	/* Pede as propriedades de novo à fonte (depois de um botão, que pode mudar textos). */
	void reload()
	{
		if (props) {
			obs_properties_destroy(props);
		}
		props = obs_source_properties(source);
		if (props) {
			obs_data_t *settings = obs_source_get_settings(source);
			obs_properties_apply_settings(props, settings);
			obs_data_release(settings);
		}
		rebuild();
	}

	void queueRebuild(bool fresh)
	{
		if (rebuildQueued) {
			return;
		}
		rebuildQueued = true;
		QTimer::singleShot(0, this, [this, fresh]() {
			rebuildQueued = false;
			int scroll = verticalScrollBar() ? verticalScrollBar()->value() : 0;
			if (fresh) {
				reload();
			} else {
				rebuild();
			}
			if (verticalScrollBar()) {
				verticalScrollBar()->setValue(scroll);
			}
		});
	}

	/* Uma propriedade mudou: guarda, avisa a fonte e redesenha se ela pedir.
	 * (05/12) Na mesma ordem do OBS: primeiro a fonte recebe a mudança, depois o "modified" olha o
	 * estado dela. Ao contrário, o VST ainda não tinha carregado o plugin quando o "modified" perguntava,
	 * e o botão "Abrir interface do plugin" ficava escondido. */
	void changed(obs_property_t *p, obs_data_t *settings)
	{
		obs_source_update(source, settings);
		if (obs_property_modified(p, settings)) {
			queueRebuild(false);
		}
	}

	void rebuild()
	{
		auto *page = new QWidget();
		page->setStyleSheet(QStringLiteral("background: transparent;"));
		auto *column = new QVBoxLayout(page);
		column->setContentsMargins(18, 16, 18, 16);
		column->setSpacing(12);
		shownCount = 0;
		if (props) {
			obs_data_t *settings = obs_source_get_settings(source);
			if (!filtered) {
				addAll(props, column, settings, SHOW_ALL);
			} else {
				/* O principal em cima; o resto numa seção "Mais opções" que abre com um clique. */
				addAll(props, column, settings, SHOW_MAIN);
				int before = shownCount;
				auto *more = new QWidget();
				auto *moreColumn = new QVBoxLayout(more);
				moreColumn->setContentsMargins(0, 4, 0, 0);
				moreColumn->setSpacing(12);
				addAll(props, moreColumn, settings, SHOW_REST);
				if (shownCount > before) {
					auto *toggle = new QPushButton();
					toggle->setFlat(true);
					toggle->setCursor(Qt::PointingHandCursor);
					toggle->setStyleSheet(QStringLiteral(
						"QPushButton { border: none; background: transparent; color: #A8A8A8;"
						" text-align: left; padding: 6px 0; font-weight: 600; }"
						"QPushButton:hover { color: #FFFFFF; }"));
					auto paint = [toggle, more](bool open) {
						toggle->setText(msg("SourceWin.MoreOptions") +
								(open ? QStringLiteral("  \u25BE")
								      : QStringLiteral("  \u25B8")));
						more->setVisible(open);
					};
					paint(moreOpen);
					connect(toggle, &QPushButton::clicked, this, [this, paint]() {
						moreOpen = !moreOpen;
						paint(moreOpen);
					});
					if (before > 0) {
						auto *line = new QFrame();
						line->setFixedHeight(1);
						line->setStyleSheet(QStringLiteral("background: #2A2A2A;"));
						column->addWidget(line);
					}
					column->addWidget(toggle);
					column->addWidget(more);
				} else {
					delete more;
				}
			}
			obs_data_release(settings);
		}
		if (shownCount == 0) {
			auto *none = new QLabel(msg("SourceWin.NoSettings"));
			none->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
			column->addWidget(none);
		}
		column->addStretch(1);
		setWidget(page); /* apaga a página antiga */
	}

	enum { SHOW_ALL, SHOW_MAIN, SHOW_REST };

	void addAll(obs_properties_t *group, QVBoxLayout *column, obs_data_t *settings, int mode)
	{
		obs_property_t *p = obs_properties_first(group);
		while (p) {
			const char *name = obs_property_name(p);
			bool isMain = allowed.count(name ? name : "") > 0;
			bool ok = obs_property_visible(p) && !hidden.count(name ? name : "") &&
				  (mode == SHOW_ALL || (mode == SHOW_MAIN && isMain) || (mode == SHOW_REST && !isMain));
			if (ok) {
				addOne(p, column, settings);
			}
			obs_property_next(&p);
		}
	}

	QLabel *caption(obs_property_t *p, QWidget *parent)
	{
		auto *label = new QLabel(QString::fromUtf8(obs_property_description(p)), parent);
		label->setWordWrap(true);
		label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 12px; font-weight: 600;"));
		return label;
	}

	/* Uma linha: nome em cima, controle embaixo. */
	void addRow(obs_property_t *p, QVBoxLayout *column, QWidget *control, bool withCaption = true)
	{
		auto *row = new QWidget();
		auto *v = new QVBoxLayout(row);
		v->setContentsMargins(0, 0, 0, 0);
		v->setSpacing(8);
		const char *description = obs_property_description(p);
		if (withCaption && description && *description) {
			v->addWidget(caption(p, row));
		}
		v->addWidget(control);
		const char *tip = obs_property_long_description(p);
		if (tip && *tip) {
			row->setToolTip(QString::fromUtf8(tip));
		}
		row->setEnabled(obs_property_enabled(p));
		column->addWidget(row);
		shownCount++;
	}

	void addOne(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		switch (obs_property_get_type(p)) {
		case OBS_PROPERTY_BOOL: {
			/* 21/12: liga/desliga é uma chave, com o nome do lado */
			auto *wrap = new QWidget();
			auto *h = new QHBoxLayout(wrap);
			h->setContentsMargins(0, 0, 0, 0);
			auto *label = new QLabel(QString::fromUtf8(obs_property_description(p)), wrap);
			label->setWordWrap(true);
			auto *box = new Switch(wrap);
			box->setChecked(obs_data_get_bool(settings, name));
			box->setAccessibleName(label->text());
			h->addWidget(label, 1);
			h->addWidget(box);
			connect(box, &QAbstractButton::toggled, this, [this, p](bool on) {
				obs_data_t *s = obs_source_get_settings(source);
				obs_data_set_bool(s, obs_property_name(p), on);
				changed(p, s);
				obs_data_release(s);
			});
			addRow(p, column, wrap, false);
			break;
		}
		case OBS_PROPERTY_INT:
			addInt(p, column, settings);
			break;
		case OBS_PROPERTY_FLOAT:
			addFloat(p, column, settings);
			break;
		case OBS_PROPERTY_TEXT:
			addText(p, column, settings);
			break;
		case OBS_PROPERTY_PATH:
			addPath(p, column, settings);
			break;
		case OBS_PROPERTY_LIST:
			addList(p, column, settings);
			break;
		case OBS_PROPERTY_COLOR:
		case OBS_PROPERTY_COLOR_ALPHA:
			addColor(p, column, settings, obs_property_get_type(p) == OBS_PROPERTY_COLOR_ALPHA);
			break;
		case OBS_PROPERTY_FONT:
			addFont(p, column, settings);
			break;
		case OBS_PROPERTY_BUTTON: {
			auto *button = new QPushButton(QString::fromUtf8(obs_property_description(p)));
			connect(button, &QPushButton::clicked, this, [this, p]() {
				if (obs_property_button_clicked(p, source)) {
					queueRebuild(true);
				}
			});
			auto *wrap = new QWidget();
			auto *h = new QHBoxLayout(wrap);
			h->setContentsMargins(0, 0, 0, 0);
			h->addWidget(button);
			h->addStretch(1);
			addRow(p, column, wrap, false);
			break;
		}
		case OBS_PROPERTY_GROUP:
			addGroup(p, column, settings);
			break;
		case OBS_PROPERTY_EDITABLE_LIST:
			addEditableList(p, column, settings);
			break;
		case OBS_PROPERTY_FRAME_RATE:
			addFrameRate(p, column, settings);
			break;
		default:
			blog(LOG_INFO, "[projeto-live] propriedade '%s' sem desenho nosso (tipo %d)", name ? name : "",
			     (int)obs_property_get_type(p));
			break;
		}
	}

	/* 02/12: quadros por segundo (câmeras USB, placas de captura): uma lista com as opções da
	 * entrada ("Igual à saída"...) e os valores comuns que cabem nas faixas que a entrada aceita. */
	void addFrameRate(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		media_frames_per_second now = {0, 0};
		const char *nowOption = nullptr;
		obs_data_get_frames_per_second(settings, name, &now, &nowOption);

		auto *combo = new QComboBox();
		combo->setMinimumWidth(220);
		int current = -1;
		/* Itens: opção (texto) ou valor (num/den) em "o:nome" ou "f:num/den". */
		for (size_t i = 0; i < obs_property_frame_rate_options_count(p); i++) {
			const char *option = obs_property_frame_rate_option_name(p, i);
			const char *text = obs_property_frame_rate_option_description(p, i);
			combo->addItem(QString::fromUtf8(text ? text : option),
				       QStringLiteral("o:") + QString::fromUtf8(option));
			if (nowOption && option && strcmp(nowOption, option) == 0) {
				current = combo->count() - 1;
			}
		}
		struct Common {
			uint32_t num, den;
			const char *text;
		};
		static const Common common[] = {{60, 1, "60"}, {60000, 1001, "59,94"},  {50, 1, "50"},
						{30, 1, "30"}, {30000, 1001, "29,97"},  {25, 1, "25"},
						{24, 1, "24"}, {24000, 1001, "23,976"}, {15, 1, "15"},
						{10, 1, "10"}};
		size_t ranges = obs_property_frame_rate_fps_ranges_count(p);
		for (const Common &c : common) {
			double fps = (double)c.num / c.den;
			bool fits = ranges == 0;
			for (size_t r = 0; r < ranges && !fits; r++) {
				media_frames_per_second lo = obs_property_frame_rate_fps_range_min(p, r);
				media_frames_per_second hi = obs_property_frame_rate_fps_range_max(p, r);
				double low = lo.denominator ? (double)lo.numerator / lo.denominator : 0.0;
				double high = hi.denominator ? (double)hi.numerator / hi.denominator : 0.0;
				fits = fps >= low - 0.001 && fps <= high + 0.001;
			}
			if (!fits) {
				continue;
			}
			combo->addItem(QString::fromUtf8(c.text), QStringLiteral("f:%1/%2").arg(c.num).arg(c.den));
			if (!nowOption && now.denominator &&
			    (uint64_t)now.numerator * c.den == (uint64_t)c.num * now.denominator) {
				current = combo->count() - 1;
			}
		}
		if (current < 0 && !nowOption && now.denominator) {
			combo->addItem(QString::number((double)now.numerator / now.denominator, 'f', 3),
				       QStringLiteral("f:%1/%2").arg(now.numerator).arg(now.denominator));
			current = combo->count() - 1;
		}
		combo->setCurrentIndex(current);
		connect(combo, &QComboBox::currentIndexChanged, this, [this, p, combo](int) {
			QString data = combo->currentData().toString();
			if (data.isEmpty()) {
				return;
			}
			obs_data_t *s = obs_source_get_settings(source);
			media_frames_per_second fps = {0, 0};
			QByteArray option;
			if (data.startsWith(QStringLiteral("o:"))) {
				option = data.mid(2).toUtf8();
			} else {
				QStringList parts = data.mid(2).split(QLatin1Char('/'));
				fps.numerator = parts.value(0).toUInt();
				fps.denominator = parts.value(1).toUInt();
			}
			obs_data_set_frames_per_second(s, obs_property_name(p), fps,
						       option.isEmpty() ? nullptr : option.constData());
			changed(p, s);
			obs_data_release(s);
		});
		addRow(p, column, combo);
	}

	void addInt(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		int minimum = obs_property_int_min(p), maximum = obs_property_int_max(p);
		int step = std::max(obs_property_int_step(p), 1);
		int value = (int)obs_data_get_int(settings, name);
		QString suffix = QString::fromUtf8(obs_property_int_suffix(p));
		auto setInt = [this, p](int v) {
			obs_data_t *s = obs_source_get_settings(source);
			obs_data_set_int(s, obs_property_name(p), v);
			changed(p, s);
			obs_data_release(s);
		};
		/* 14/12: a cor do Celular sem app (frio | quente, escuro | claro; dois cliques zeram). */
		if (strcmp(name, "somun_cor") == 0 || strcmp(name, "somun_luz") == 0) {
			addRow(p, column, pl_cor_fader_create(nullptr, strcmp(name, "somun_luz") == 0, value, setInt));
			return;
		}
		if (obs_property_int_type(p) == OBS_NUMBER_SLIDER) {
			auto *wrap = new QWidget();
			auto *h = new QHBoxLayout(wrap);
			h->setContentsMargins(0, 0, 0, 0);
			auto *slider = new QSlider(Qt::Horizontal, wrap);
			slider->setRange(minimum, maximum);
			slider->setSingleStep(step);
			slider->setPageStep(step);
			slider->setValue(value);
			auto *shown = new QLabel(QString::number(value) + suffix, wrap);
			shown->setMinimumWidth(60);
			shown->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
			h->addWidget(slider, 1);
			h->addWidget(shown);
			connect(slider, &QSlider::valueChanged, this, [shown, suffix, setInt](int v) {
				shown->setText(QString::number(v) + suffix);
				setInt(v);
			});
			addRow(p, column, wrap);
		} else {
			auto *spin = new QSpinBox();
			spin->setRange(minimum, maximum);
			spin->setSingleStep(step);
			spin->setSuffix(suffix);
			spin->setValue(value);
			spin->setMaximumWidth(160);
			connect(spin, &QSpinBox::valueChanged, this, setInt);
			addRow(p, column, spin);
		}
	}

	void addFloat(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		double minimum = obs_property_float_min(p), maximum = obs_property_float_max(p);
		double step = obs_property_float_step(p);
		if (step <= 0.0) {
			step = 0.01;
		}
		double value = obs_data_get_double(settings, name);
		QString suffix = QString::fromUtf8(obs_property_float_suffix(p));
		auto setDouble = [this, p](double v) {
			obs_data_t *s = obs_source_get_settings(source);
			obs_data_set_double(s, obs_property_name(p), v);
			changed(p, s);
			obs_data_release(s);
		};
		int decimals = step >= 1.0 ? 0 : step >= 0.1 ? 1 : step >= 0.01 ? 2 : 3;
		if (obs_property_float_type(p) == OBS_NUMBER_SLIDER) {
			int steps = (int)std::min(10000.0, (maximum - minimum) / step + 0.5);
			if (steps >= 10000) {
				step = (maximum - minimum) / steps; /* passo fininho demais: a barra usa 10000 pontos */
			}
			auto *wrap = new QWidget();
			auto *h = new QHBoxLayout(wrap);
			h->setContentsMargins(0, 0, 0, 0);
			auto *slider = new QSlider(Qt::Horizontal, wrap);
			slider->setRange(0, std::max(steps, 1));
			slider->setValue((int)((value - minimum) / step + 0.5));
			auto *shown = new QLabel(QString::number(value, 'f', decimals) + suffix, wrap);
			shown->setMinimumWidth(60);
			shown->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
			h->addWidget(slider, 1);
			h->addWidget(shown);
			connect(slider, &QSlider::valueChanged, this,
				[shown, suffix, setDouble, minimum, maximum, step, decimals](int v) {
					double d = std::min(maximum, minimum + v * step);
					shown->setText(QString::number(d, 'f', decimals) + suffix);
					setDouble(d);
				});
			addRow(p, column, wrap);
		} else {
			auto *spin = new QDoubleSpinBox();
			spin->setRange(minimum, maximum);
			spin->setSingleStep(step);
			spin->setDecimals(decimals);
			spin->setSuffix(suffix);
			spin->setValue(value);
			spin->setMaximumWidth(160);
			connect(spin, &QDoubleSpinBox::valueChanged, this, setDouble);
			addRow(p, column, spin);
		}
	}

	void addText(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		QString value = QString::fromUtf8(obs_data_get_string(settings, name));
		auto setText = [this, p](const QString &text) {
			obs_data_t *s = obs_source_get_settings(source);
			obs_data_set_string(s, obs_property_name(p), text.toUtf8().constData());
			changed(p, s);
			obs_data_release(s);
		};
		switch (obs_property_text_type(p)) {
		case OBS_TEXT_INFO: {
			/* Texto só para ler (ex.: o endereço deste computador no Celular). */
			QString text = QString::fromUtf8(obs_property_description(p));
			if (!value.isEmpty()) {
				text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + value;
			}
			auto *label = new QLabel(text);
			label->setWordWrap(true);
			label->setTextInteractionFlags(Qt::TextSelectableByMouse);
			label->setStyleSheet(obs_property_text_info_type(p) == OBS_TEXT_INFO_ERROR
						     ? QStringLiteral("color: #E5483B;")
						     : QStringLiteral("color: #A8A8A8;"));
			addRow(p, column, label, false);
			break;
		}
		case OBS_TEXT_MULTILINE: {
			auto *edit = new QPlainTextEdit(value);
			edit->setMinimumHeight(90);
			edit->setMaximumHeight(160);
			connect(edit, &QPlainTextEdit::textChanged, this,
				[edit, setText]() { setText(edit->toPlainText()); });
			addRow(p, column, edit);
			break;
		}
		default: {
			auto *edit = new QLineEdit(value);
			if (obs_property_text_type(p) == OBS_TEXT_PASSWORD) {
				edit->setEchoMode(QLineEdit::Password);
			}
			connect(edit, &QLineEdit::textChanged, this, setText);
			addRow(p, column, edit);
			break;
		}
		}
	}

	void addPath(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		auto *wrap = new QWidget();
		auto *h = new QHBoxLayout(wrap);
		h->setContentsMargins(0, 0, 0, 0);
		auto *edit = new QLineEdit(QString::fromUtf8(obs_data_get_string(settings, name)), wrap);
		auto *choose = new QPushButton(msg("SourceWin.Choose"), wrap);
		h->addWidget(edit, 1);
		h->addWidget(choose);
		auto setPath = [this, p](const QString &path) {
			obs_data_t *s = obs_source_get_settings(source);
			obs_data_set_string(s, obs_property_name(p), path.toUtf8().constData());
			changed(p, s);
			obs_data_release(s);
		};
		connect(edit, &QLineEdit::editingFinished, this, [edit, setPath]() { setPath(edit->text()); });
		connect(choose, &QPushButton::clicked, this, [this, p, edit, setPath]() {
			QString start = edit->text();
			if (start.isEmpty()) {
				start = QString::fromUtf8(obs_property_path_default_path(p));
			}
			QString filter = QString::fromUtf8(obs_property_path_filter(p));
			QString title = QString::fromUtf8(obs_property_description(p));
			QString chosen;
			switch (obs_property_path_type(p)) {
			case OBS_PATH_DIRECTORY:
				chosen = QFileDialog::getExistingDirectory(this, title, start);
				break;
			case OBS_PATH_FILE_SAVE:
				chosen = QFileDialog::getSaveFileName(this, title, start, filter);
				break;
			default:
				chosen = QFileDialog::getOpenFileName(this, title, start, filter);
				break;
			}
			if (!chosen.isEmpty()) {
				edit->setText(chosen);
				setPath(chosen);
			}
		});
		addRow(p, column, wrap);
	}

	void addList(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		obs_combo_format format = obs_property_list_format(p);
		auto *combo = new QComboBox();
		combo->setMinimumWidth(220);
		bool editable = obs_property_list_type(p) == OBS_COMBO_TYPE_EDITABLE;
		combo->setEditable(editable && format == OBS_COMBO_FORMAT_STRING);
		size_t count = obs_property_list_item_count(p);
		int current = -1;
		for (size_t i = 0; i < count; i++) {
			QString itemName = QString::fromUtf8(obs_property_list_item_name(p, i));
			QVariant data;
			bool same = false;
			switch (format) {
			case OBS_COMBO_FORMAT_INT: {
				long long v = obs_property_list_item_int(p, i);
				data = QVariant(v);
				same = v == obs_data_get_int(settings, name);
				break;
			}
			case OBS_COMBO_FORMAT_FLOAT: {
				double v = obs_property_list_item_float(p, i);
				data = QVariant(v);
				same = v == obs_data_get_double(settings, name);
				break;
			}
			case OBS_COMBO_FORMAT_BOOL: {
				bool v = obs_property_list_item_bool(p, i);
				data = QVariant(v);
				same = v == obs_data_get_bool(settings, name);
				break;
			}
			default: {
				const char *v = obs_property_list_item_string(p, i);
				data = QVariant(QString::fromUtf8(v ? v : ""));
				const char *now = obs_data_get_string(settings, name);
				same = strcmp(v ? v : "", now ? now : "") == 0;
				break;
			}
			}
			combo->addItem(itemName, data);
			if (obs_property_list_item_disabled(p, i)) {
				if (auto *model = qobject_cast<QStandardItemModel *>(combo->model())) {
					if (QStandardItem *item = model->item((int)i)) {
						item->setEnabled(false);
					}
				}
			}
			if (same && current < 0) {
				current = (int)i;
			}
		}
		if (current >= 0) {
			combo->setCurrentIndex(current);
		} else if (combo->isEditable()) {
			combo->setEditText(QString::fromUtf8(obs_data_get_string(settings, name)));
		} else {
			combo->setCurrentIndex(-1);
		}
		auto apply = [this, p, combo, format]() {
			obs_data_t *s = obs_source_get_settings(source);
			const char *key = obs_property_name(p);
			QVariant data = combo->currentData();
			switch (format) {
			case OBS_COMBO_FORMAT_INT:
				obs_data_set_int(s, key, data.toLongLong());
				break;
			case OBS_COMBO_FORMAT_FLOAT:
				obs_data_set_double(s, key, data.toDouble());
				break;
			case OBS_COMBO_FORMAT_BOOL:
				obs_data_set_bool(s, key, data.toBool());
				break;
			default: {
				QString text = data.toString();
				if (combo->isEditable() &&
				    (combo->currentIndex() < 0 ||
				     combo->currentText() != combo->itemText(combo->currentIndex()))) {
					text = combo->currentText(); /* escrito à mão */
				}
				obs_data_set_string(s, key, text.toUtf8().constData());
				break;
			}
			}
			changed(p, s);
			obs_data_release(s);
		};
		/* 21/12: escolha curta (2 ou 3 opções, nomes curtos) vira pílulas; a lista fica escondida e
		 * guarda o valor. */
		bool pills = !combo->isEditable() && count >= 2 && count <= 3;
		for (size_t i = 0; pills && i < count; i++) {
			const char *text = obs_property_list_item_name(p, i);
			pills = !obs_property_list_item_disabled(p, i) && text &&
				QString::fromUtf8(text).length() <= 18;
		}
		if (pills) {
			auto *wrap = new QWidget();
			auto *h = new QHBoxLayout(wrap);
			h->setContentsMargins(0, 0, 0, 0);
			h->setSpacing(8);
			auto *group = new QButtonGroup(wrap);
			group->setExclusive(true);
			for (int i = 0; i < combo->count(); i++) {
				auto *pill = new QPushButton(combo->itemText(i), wrap);
				pill->setCheckable(true);
				pill->setCursor(Qt::PointingHandCursor);
				pill->setObjectName(QStringLiteral("somunPill"));
				pill->setStyleSheet(pillStyle());
				pill->setFixedHeight(
					34); /* 21/12: a altura na própria pílula (no estilo, cortava embaixo) */
				pill->setChecked(i == combo->currentIndex());
				group->addButton(pill, i);
				h->addWidget(pill);
			}
			h->addStretch(1);
			combo->setParent(wrap);
			combo->hide();
			connect(group, &QButtonGroup::idClicked, this, [combo, apply](int id) {
				combo->setCurrentIndex(id);
				apply();
			});
			addRow(p, column, wrap);
			return;
		}
		connect(combo, &QComboBox::activated, this, apply);
		if (combo->isEditable()) {
			connect(combo->lineEdit(), &QLineEdit::editingFinished, this, apply);
		}
		addRow(p, column, combo);
	}

	void addColor(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings, bool alpha)
	{
		const char *name = obs_property_name(p);
		auto *button = new QPushButton();
		button->setFixedSize(120, 30);
		auto paint = [button](const QColor &c) {
			button->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid #3A3A3A;"
							     " border-radius: 6px; }")
						      .arg(c.name(QColor::HexRgb)));
		};
		paint(toQColor(obs_data_get_int(settings, name)));
		connect(button, &QPushButton::clicked, this, [this, p, alpha, paint]() {
			obs_data_t *s = obs_source_get_settings(source);
			QColor start = toQColor(obs_data_get_int(s, obs_property_name(p)));
			QColorDialog::ColorDialogOptions options;
			if (alpha) {
				options |= QColorDialog::ShowAlphaChannel;
			}
			QColor chosen = QColorDialog::getColor(start, this,
							       QString::fromUtf8(obs_property_description(p)), options);
			if (chosen.isValid()) {
				paint(chosen);
				obs_data_set_int(s, obs_property_name(p), fromQColor(chosen, alpha));
				changed(p, s);
			}
			obs_data_release(s);
		});
		auto *wrap = new QWidget();
		auto *h = new QHBoxLayout(wrap);
		h->setContentsMargins(0, 0, 0, 0);
		h->addWidget(button);
		h->addStretch(1);
		addRow(p, column, wrap);
	}

	static QString fontText(obs_data_t *font)
	{
		if (!font) {
			return QString();
		}
		return QStringLiteral("%1 · %2")
			.arg(QString::fromUtf8(obs_data_get_string(font, "face")))
			.arg(obs_data_get_int(font, "size"));
	}

	void addFont(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		obs_data_t *font = obs_data_get_obj(settings, name);
		auto *button = new QPushButton(fontText(font));
		obs_data_release(font);
		connect(button, &QPushButton::clicked, this, [this, p, button]() {
			obs_data_t *s = obs_source_get_settings(source);
			obs_data_t *current = obs_data_get_obj(s, obs_property_name(p));
			QFont start;
			if (current) {
				start.setFamily(QString::fromUtf8(obs_data_get_string(current, "face")));
				start.setStyleName(QString::fromUtf8(obs_data_get_string(current, "style")));
				int size = (int)obs_data_get_int(current, "size");
				if (size > 0) {
					start.setPointSize(size);
				}
				uint32_t flags = (uint32_t)obs_data_get_int(current, "flags");
				start.setBold(flags & OBS_FONT_BOLD);
				start.setItalic(flags & OBS_FONT_ITALIC);
				start.setUnderline(flags & OBS_FONT_UNDERLINE);
				start.setStrikeOut(flags & OBS_FONT_STRIKEOUT);
				obs_data_release(current);
			}
			bool ok = false;
			QFont chosen =
				QFontDialog::getFont(&ok, start, this, QString::fromUtf8(obs_property_description(p)));
			if (ok) {
				obs_data_t *font = obs_data_create();
				obs_data_set_string(font, "face", chosen.family().toUtf8().constData());
				obs_data_set_string(font, "style", chosen.styleName().toUtf8().constData());
				obs_data_set_int(font, "size", chosen.pointSize() > 0 ? chosen.pointSize() : 36);
				uint32_t flags = (chosen.bold() ? OBS_FONT_BOLD : 0) |
						 (chosen.italic() ? OBS_FONT_ITALIC : 0) |
						 (chosen.underline() ? OBS_FONT_UNDERLINE : 0) |
						 (chosen.strikeOut() ? OBS_FONT_STRIKEOUT : 0);
				obs_data_set_int(font, "flags", flags);
				obs_data_set_obj(s, obs_property_name(p), font);
				button->setText(fontText(font));
				obs_data_release(font);
				changed(p, s);
			}
			obs_data_release(s);
		});
		auto *wrap = new QWidget();
		auto *h = new QHBoxLayout(wrap);
		h->setContentsMargins(0, 0, 0, 0);
		h->addWidget(button);
		h->addStretch(1);
		addRow(p, column, wrap);
	}

	/* Lista de itens (ex.: arquivos de uma apresentação de imagens): caixinha mostra/esconde, arrastar
	 * reordena, duplo clique edita, "+ Adicionar" e "Tirar". */
	void addEditableList(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		const char *name = obs_property_name(p);
		auto *wrap = new QWidget();
		auto *v = new QVBoxLayout(wrap);
		v->setContentsMargins(0, 0, 0, 0);
		v->setSpacing(6);
		auto *items = new QListWidget(wrap);
		items->setDragDropMode(QAbstractItemView::InternalMove);
		items->setDefaultDropAction(Qt::MoveAction);
		items->setMinimumHeight(110);
		items->setMaximumHeight(200);
		items->setStyleSheet(QStringLiteral(
			"QListWidget { background: #232323; color: #F2F2F2; border: 1px solid #3A3A3A; border-radius: 6px; }"
			"QListWidget::item { padding: 4px 6px; }"
			"QListWidget::item:selected { background: #3A3A3A; }"));
		obs_data_array_t *array = obs_data_get_array(settings, name);
		size_t count = array ? obs_data_array_count(array) : 0;
		for (size_t i = 0; i < count; i++) {
			obs_data_t *entry = obs_data_array_item(array, i);
			auto *item = new QListWidgetItem(QString::fromUtf8(obs_data_get_string(entry, "value")));
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable |
				       Qt::ItemIsDragEnabled);
			item->setCheckState(obs_data_get_bool(entry, "hidden") ? Qt::Unchecked : Qt::Checked);
			item->setSelected(obs_data_get_bool(entry, "selected"));
			items->addItem(item);
			obs_data_release(entry);
		}
		obs_data_array_release(array);
		v->addWidget(items);

		auto save = [this, p, items]() {
			obs_data_array_t *out = obs_data_array_create();
			for (int i = 0; i < items->count(); i++) {
				QListWidgetItem *item = items->item(i);
				obs_data_t *entry = obs_data_create();
				obs_data_set_string(entry, "value", item->text().toUtf8().constData());
				obs_data_set_bool(entry, "selected", item->isSelected());
				obs_data_set_bool(entry, "hidden", item->checkState() != Qt::Checked);
				obs_data_array_push_back(out, entry);
				obs_data_release(entry);
			}
			obs_data_t *s = obs_source_get_settings(source);
			obs_data_set_array(s, obs_property_name(p), out);
			obs_data_array_release(out);
			changed(p, s);
			obs_data_release(s);
		};
		auto addText = [items](const QString &text) {
			auto *item = new QListWidgetItem(text);
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable |
				       Qt::ItemIsDragEnabled);
			item->setCheckState(Qt::Checked);
			items->addItem(item);
		};
		connect(items->model(), &QAbstractItemModel::rowsMoved, this, [save]() { save(); });
		connect(items, &QListWidget::itemChanged, this, [save](QListWidgetItem *) { save(); });
		connect(items, &QListWidget::itemDoubleClicked, this, [this, save](QListWidgetItem *item) {
			bool ok = false;
			QString text = QInputDialog::getText(this, msg("SourceWin.EditItem"), msg("SourceWin.Item"),
							     QLineEdit::Normal, item->text(), &ok);
			if (ok && !text.trimmed().isEmpty()) {
				item->setText(text.trimmed());
				save();
			}
		});

		auto *buttons = new QHBoxLayout();
		buttons->setContentsMargins(0, 0, 0, 0);
		auto *add = new QPushButton(msg("SourceWin.AddItem"), wrap);
		auto *remove = new QPushButton(msg("SourceWin.RemoveItem"), wrap);
		buttons->addWidget(add);
		buttons->addWidget(remove);
		buttons->addStretch(1);
		v->addLayout(buttons);

		connect(remove, &QPushButton::clicked, this, [items, save]() {
			qDeleteAll(items->selectedItems());
			save();
		});
		connect(add, &QPushButton::clicked, this, [this, p, add, addText, save]() {
			obs_editable_list_type type = obs_property_editable_list_type(p);
			QString filter = QString::fromUtf8(obs_property_editable_list_filter(p));
			QString start = QString::fromUtf8(obs_property_editable_list_default_path(p));
			auto askText = [this, addText, save]() {
				bool ok = false;
				QString text = QInputDialog::getText(this, msg("SourceWin.AddItem"),
								     msg("SourceWin.Item"), QLineEdit::Normal,
								     QString(), &ok);
				if (ok && !text.trimmed().isEmpty()) {
					addText(text.trimmed());
					save();
				}
			};
			if (type == OBS_EDITABLE_LIST_TYPE_STRINGS) {
				askText();
				return;
			}
			QMenu menu(this);
			menu.addAction(msg("SourceWin.AddFiles"), this, [this, filter, start, addText, save]() {
				QStringList files =
					QFileDialog::getOpenFileNames(this, msg("SourceWin.AddFiles"), start, filter);
				for (const QString &file : files) {
					addText(file);
				}
				if (!files.isEmpty()) {
					save();
				}
			});
			menu.addAction(msg("SourceWin.AddFolder"), this, [this, start, addText, save]() {
				QString dir =
					QFileDialog::getExistingDirectory(this, msg("SourceWin.AddFolder"), start);
				if (!dir.isEmpty()) {
					addText(dir);
					save();
				}
			});
			if (type == OBS_EDITABLE_LIST_TYPE_FILES_AND_URLS) {
				menu.addAction(msg("SourceWin.AddUrl"), this, askText);
			}
			menu.exec(add->mapToGlobal(QPoint(0, add->height())));
		});
		addRow(p, column, wrap);
	}

	void addGroup(obs_property_t *p, QVBoxLayout *column, obs_data_t *settings)
	{
		obs_properties_t *content = obs_property_group_content(p);
		auto *box = new QFrame();
		box->setStyleSheet(QStringLiteral("QFrame#grupo { border: 1px solid #2A2A2A; border-radius: 8px; }"));
		box->setObjectName(QStringLiteral("grupo"));
		auto *v = new QVBoxLayout(box);
		v->setContentsMargins(12, 10, 12, 10);
		v->setSpacing(10);
		bool open = true;
		if (obs_property_group_type(p) == OBS_GROUP_CHECKABLE) {
			const char *name = obs_property_name(p);
			open = obs_data_get_bool(settings, name);
			auto *check = new QCheckBox(QString::fromUtf8(obs_property_description(p)), box);
			check->setChecked(open);
			connect(check, &QCheckBox::toggled, this, [this, p](bool on) {
				obs_data_t *s = obs_source_get_settings(source);
				obs_data_set_bool(s, obs_property_name(p), on);
				changed(p, s);
				obs_data_release(s);
				queueRebuild(false);
			});
			v->addWidget(check);
		} else {
			auto *title = new QLabel(QString::fromUtf8(obs_property_description(p)), box);
			title->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 12px; font-weight: 600;"));
			v->addWidget(title);
		}
		if (open && content) {
			addAll(content, v, settings, SHOW_ALL);
		}
		box->setEnabled(obs_property_enabled(p));
		column->addWidget(box);
		shownCount++;
	}
};

/* ---------- Guardar e desfazer ---------- */

std::string settingsJson(obs_source_t *source)
{
	obs_data_t *settings = obs_source_get_settings(source);
	const char *json = settings ? obs_data_get_json(settings) : nullptr;
	std::string text = json ? json : "{}";
	obs_data_release(settings);
	return text;
}

void restoreSettings(obs_source_t *source, const std::string &json)
{
	obs_data_t *old = obs_data_create_from_json(json.c_str());
	if (old) {
		obs_source_reset_settings(source, old);
		obs_data_release(old);
	}
}

QFrame *footLine(QWidget *parent)
{
	auto *line = new QFrame(parent);
	line->setFixedHeight(1);
	line->setStyleSheet(QStringLiteral("background: #2A2A2A;"));
	return line;
}

/* ---------- Prévia da imagem na janela de Filtros ---------- */

class PreviewView : public QWidget {
public:
	PreviewView(QWidget *parent, obs_source_t *source) : QWidget(parent)
	{
		weak = obs_source_get_weak_source(source);
		setAttribute(Qt::WA_PaintOnScreen);
		setAttribute(Qt::WA_StaticContents);
		setAttribute(Qt::WA_NoSystemBackground);
		setAttribute(Qt::WA_OpaquePaintEvent);
		setAttribute(Qt::WA_DontCreateNativeAncestors);
		setAttribute(Qt::WA_NativeWindow);
		setMinimumSize(200, 120);
		if (QWindow *window = windowHandle()) {
			connect(window, &QWindow::visibleChanged, this, [this](bool visible) {
				if (visible) {
					createDisplay();
					resizeDisplay();
				}
			});
		}
	}

	~PreviewView() override
	{
		if (display) {
			obs_display_remove_draw_callback(display, draw, this);
			obs_display_destroy(display);
		}
		obs_weak_source_release(weak);
	}

	QPaintEngine *paintEngine() const override { return nullptr; }

protected:
	void paintEvent(QPaintEvent *event) override
	{
		createDisplay();
		QWidget::paintEvent(event);
	}

	void resizeEvent(QResizeEvent *event) override
	{
		QWidget::resizeEvent(event);
		createDisplay();
		resizeDisplay();
	}

private:
	obs_weak_source_t *weak = nullptr;
	obs_display_t *display = nullptr;

	static void draw(void *data, uint32_t cx, uint32_t cy)
	{
		auto *self = static_cast<PreviewView *>(data);
		obs_source_t *source = obs_weak_source_get_source(self->weak);
		if (!source) {
			return;
		}
		uint32_t w = obs_source_get_width(source);
		uint32_t h = obs_source_get_height(source);
		if (w && h && cx && cy) {
			float scale = std::min((float)cx / (float)w, (float)cy / (float)h);
			int vw = std::max((int)(w * scale), 1);
			int vh = std::max((int)(h * scale), 1);
			int x = ((int)cx - vw) / 2;
			int y = ((int)cy - vh) / 2;
			gs_viewport_push();
			gs_projection_push();
			gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);
			gs_set_viewport(x, y, vw, vh);
			obs_source_video_render(source);
			gs_projection_pop();
			gs_viewport_pop();
		}
		obs_source_release(source);
	}

	QSize pixelSize() const
	{
		qreal ratio = devicePixelRatioF();
		return QSize((int)(width() * ratio), (int)(height() * ratio));
	}

	void createDisplay()
	{
		if (display || !windowHandle() || !windowHandle()->isExposed()) {
			return;
		}
		QSize size = pixelSize();
		gs_init_data info = {};
		info.cx = (uint32_t)std::max(size.width(), 1);
		info.cy = (uint32_t)std::max(size.height(), 1);
		info.format = GS_BGRA;
		info.zsformat = GS_ZS_NONE;
#ifdef _WIN32
		info.window.hwnd = (void *)windowHandle()->winId();
#elif defined(__APPLE__)
		info.window.view = (id)windowHandle()->winId();
#else
		if (obs_get_nix_platform() != OBS_NIX_PLATFORM_X11_EGL) {
			return;
		}
		info.window.id = (uint32_t)windowHandle()->winId();
		info.window.display = obs_get_nix_platform_display();
#endif
		display = obs_display_create(&info, 0xFF141414);
		if (display) {
			obs_display_add_draw_callback(display, draw, this);
		}
	}

	void resizeDisplay()
	{
		if (display && isVisible()) {
			QSize size = pixelSize();
			obs_display_resize(display, (uint32_t)std::max(size.width(), 1),
					   (uint32_t)std::max(size.height(), 1));
		}
	}
};

/* ---------- Janela de Propriedades ---------- */

/* 21/12 (ela): a imagem ao vivo à esquerda só onde ajuda: câmeras, captura de tela/janela e vídeo. */
bool wantsPreview(obs_source_t *source)
{
	static const char *const ids[] = {"projeto_live_phone_source",
					  "somun_webcam_source",
					  "dshow_input",
					  "av_capture_input",
					  "v4l2_input",
					  "monitor_capture",
					  "screen_capture",
					  "xshm_input",
					  "window_capture",
					  "game_capture",
					  "ffmpeg_source",
					  "vlc_source",
					  "macos_avcapture",
					  "macos_screen_capture"};
	const char *id = obs_source_get_unversioned_id(source);
	if (!id || !(obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO)) {
		return false;
	}
	for (const char *known : ids) {
		if (strcmp(id, known) == 0) {
			return true;
		}
	}
	return false;
}

bool isPhone(obs_source_t *source)
{
	const char *id = obs_source_get_unversioned_id(source);
	return id && strcmp(id, "projeto_live_phone_source") == 0;
}

class PropertiesWindow : public QDialog {
public:
	PropertiesWindow(QWidget *parent, obs_source_t *source)
		: QDialog(parent),
		  source(obs_source_get_ref(source)),
		  start(settingsJson(source)),
		  startName(QString::fromUtf8(obs_source_get_name(source)))
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(msg("SourceWin.PropertiesTitle").arg(startName));
		setStyleSheet(QStringLiteral("QDialog { background: #1C1C1C; }"));
		bool preview = wantsPreview(source);
		bool phone = isPhone(source);

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(0, 0, 0, 14);
		outer->setSpacing(0);

		/* Em cima: a palavra do tipo e o nome (troca ao salvar). */
		auto *head = new QWidget(this);
		head->setFixedHeight(56);
		auto *hl = new QHBoxLayout(head);
		hl->setContentsMargins(20, 0, 20, 0);
		hl->setSpacing(14);
		if (phone) {
			hl->addWidget(somun_brand_label(head, QStringLiteral("cam"), 22));
		} else {
			const char *type = obs_source_get_display_name(obs_source_get_id(source));
			auto *word = new QLabel(QString::fromUtf8(type ? type : "").toLower(), head);
			word->setStyleSheet(QStringLiteral("color: #F2F2F2; font-size: 20px; font-weight: 800;"));
			hl->addWidget(word);
		}
		auto *nameLabel = new QLabel(msg("SourceWin.NewName"), head);
		nameLabel->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 13px;"));
		nameEdit = new QLineEdit(startName, head);
		nameEdit->setFixedWidth(220);
		nameEdit->setStyleSheet(formStyle());
		hl->addWidget(nameLabel);
		hl->addWidget(nameEdit);
		hl->addStretch(1);
		outer->addWidget(head);
		outer->addWidget(footLine(this));

		auto *body = new QHBoxLayout();
		body->setContentsMargins(preview ? 20 : 0, preview ? 20 : 0, 0, 0);
		body->setSpacing(preview ? 8 : 0);
		if (preview) {
			auto *left = new QVBoxLayout();
			left->setSpacing(10);
			auto *image = new PreviewView(this, source);
			image->setFixedSize(520, 293);
			left->addWidget(image);
			auto *under = new QHBoxLayout();
			under->setSpacing(10);
			status = new QLabel(this);
			status->setStyleSheet(QStringLiteral("color: #A8A8A8; font-size: 13px;"));
			under->addWidget(status, 1);
			if (phone) {
				auto *newCode = new QPushButton(msg("NewQrCode"), this);
				newCode->setCursor(Qt::PointingHandCursor);
				newCode->setObjectName(QStringLiteral("somunPill"));
				newCode->setStyleSheet(pillStyle());
				newCode->setFixedHeight(
					34); /* 21/12: a altura na própria pílula (no estilo, cortava embaixo) */
				newCode->setToolTip(msg("NewQrCode.ToolTip"));
				connect(newCode, &QPushButton::clicked, this, [this]() {
					obs_properties_t *props = obs_source_properties(this->source);
					obs_property_t *button = props ? obs_properties_get(props, "new_qr_code")
								       : nullptr;
					if (button) {
						obs_property_button_clicked(button, this->source);
					}
					obs_properties_destroy(props);
				});
				under->addWidget(newCode);
			}
			left->addLayout(under);
			left->addStretch(1);
			body->addLayout(left);
			if (phone) {
				auto *timer = new QTimer(this);
				connect(timer, &QTimer::timeout, this, [this]() { refreshStatus(); });
				timer->start(1000);
				refreshStatus();
			}
		}
		std::set<std::string> hide;
		if (phone) {
			hide.insert("new_qr_code");
		}
		view = new PropsView(this, source, keysFor(source), hide);
		body->addWidget(view, 1);
		outer->addLayout(body, 1);
		outer->addWidget(footLine(this));
		outer->addSpacing(12);

		auto *foot = new QHBoxLayout();
		foot->setContentsMargins(16, 0, 16, 0);
		foot->addStretch(1);
		auto *cancel = new QPushButton(msg("Settings.Cancel"), this);
		cancel->setStyleSheet(formStyle());
		auto *save = primaryButton(msg("Settings.Save"), this);
		foot->addWidget(cancel);
		foot->addWidget(save);
		outer->addLayout(foot);

		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		connect(save, &QPushButton::clicked, this, &QDialog::accept);

		setMinimumSize(preview ? 860 : 420, preview ? 460 : 300);
		resize(preview ? 960 : 520, preview ? 540 : 480);
	}

	~PropertiesWindow() override { obs_source_release(source); }

	void accept() override
	{
		kept = true;
		QString name = nameEdit->text().trimmed();
		if (!name.isEmpty() && name != startName) {
			QByteArray bytes = name.toUtf8();
			obs_source_t *other = obs_get_source_by_name(bytes.constData());
			if (!other) {
				obs_source_set_name(source, bytes.constData());
			}
			obs_source_release(other);
		}
		obs_frontend_save();
		QDialog::accept();
	}

	void reject() override
	{
		if (!kept) {
			restoreSettings(source, start);
		}
		QDialog::reject();
	}

protected:
	void closeEvent(QCloseEvent *event) override
	{
		if (!kept) {
			restoreSettings(source, start);
			kept = true;
		}
		QDialog::closeEvent(event);
	}

private:
	obs_source_t *source = nullptr;
	std::string start;
	QString startName;
	QLineEdit *nameEdit = nullptr;
	QLabel *status = nullptr;
	PropsView *view = nullptr;
	bool kept = false;

	/* Embaixo da imagem do cam.: por onde o celular chegou (app ou página) e o atraso dele. */
	void refreshStatus()
	{
		if (!status) {
			return;
		}
		QString text;
		if (obs_source_t *web = pl_phone_web_ref(source)) {
			obs_source_release(web);
			text = msg("Cam.ViaPage");
		} else {
			struct pl_phone_status st;
			if (pl_phone_get_status(source, &st) && st.has_image) {
				text = msg("Cam.ViaApp");
				if (st.volunteer[0]) {
					text += QStringLiteral(" · ") + QString::fromUtf8(st.volunteer);
				}
				if (st.latency_ms >= 0) {
					text += QStringLiteral(" · ") +
						QString::number(st.latency_ms / 1000.0, 'f', 2) + QStringLiteral(" s");
				}
			}
		}
		if (status->text() != text) {
			status->setText(text);
		}
	}
};

QPointer<PropertiesWindow> propertiesWindow;

/* ---------- Janela de Filtros ---------- */

struct QuickFilter {
	const char *id;
	const char *text;
	bool audio;
};
const QuickFilter quickFilters[] = {
	{"color_filter_v2", "SourceWin.FilterColor", false},
	{"crop_filter", "SourceWin.FilterCrop", false},
	{"chroma_key_filter_v2", "SourceWin.FilterChroma", false},
	{"noise_suppress_filter_v2", "SourceWin.FilterNoise", true},
	{"limiter_filter", "SourceWin.FilterLimiter", true},
	{"gain_filter", "SourceWin.FilterGain", true},
	{"compressor_filter", "SourceWin.FilterCompressor", true},
};

/* Filtros que são nossos por dentro (cor do Celular sem app, Look) não aparecem na lista.
 * (Não dá para usar obs_obj_is_private: o programa marca TODO filtro como privado.) */
bool isOurInternal(obs_source_t *filter)
{
	const char *id = obs_source_get_unversioned_id(filter);
	if (id && strcmp(id, COLOR_FILTER_ID) == 0) {
		return true;
	}
	const char *name = obs_source_get_name(filter);
	return name && (strcmp(name, "somun look") == 0 || strcmp(name, "somun cor look") == 0);
}

std::vector<obs_source_t *> allFilters(obs_source_t *source)
{
	std::vector<obs_source_t *> list;
	obs_source_enum_filters(
		source,
		[](obs_source_t *, obs_source_t *child, void *param) {
			static_cast<std::vector<obs_source_t *> *>(param)->push_back(child);
		},
		&list);
	return list; /* na ordem em que são aplicados (o primeiro primeiro) */
}

/* Põe os filtros na ordem pedida (ordem de aplicação, o primeiro primeiro). */
void setFilterOrder(obs_source_t *source, const std::vector<obs_source_t *> &order)
{
	size_t n = order.size();
	for (size_t j = 0; j < n; j++) {
		obs_source_filter_set_index(source, order[n - 1 - j], j);
	}
}

bool filterFits(uint32_t sourceFlags, uint32_t filterFlags)
{
	bool video = (sourceFlags & OBS_SOURCE_VIDEO) != 0;
	bool audio = (sourceFlags & OBS_SOURCE_AUDIO) != 0;
	bool async = (sourceFlags & OBS_SOURCE_ASYNC) != 0;
	bool fVideo = (filterFlags & OBS_SOURCE_VIDEO) != 0;
	bool fAudio = (filterFlags & OBS_SOURCE_AUDIO) != 0;
	bool fAsync = (filterFlags & OBS_SOURCE_ASYNC) != 0;
	if (fAudio) {
		return audio;
	}
	if (fVideo && fAsync) {
		return async;
	}
	return fVideo && video;
}

struct FilterSnap {
	obs_source_t *filter; /* com referência */
	std::string name;
	std::string json;
	bool enabled;
};

class FiltersWindow : public QDialog {
public:
	FiltersWindow(QWidget *parent, obs_source_t *source) : QDialog(parent), source(obs_source_get_ref(source))
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(msg("SourceWin.FiltersTitle").arg(QString::fromUtf8(obs_source_get_name(source))));
		setMinimumSize(720, 480);
		resize(900, 620);
		setStyleSheet(QStringLiteral("QDialog { background: #1C1C1C; }"));

		for (obs_source_t *f : allFilters(source)) {
			if (!isOurInternal(f)) {
				snaps.push_back({obs_source_get_ref(f), obs_source_get_name(f), settingsJson(f),
						 obs_source_enabled(f)});
			}
		}

		uint32_t flags = obs_source_get_output_flags(source);
		hasVideo = (flags & OBS_SOURCE_VIDEO) != 0;
		if (hasVideo) {
			obs_source_inc_showing(source);
		}

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(0, 0, 0, 14);
		outer->setSpacing(0);
		auto *middle = new QHBoxLayout();
		middle->setContentsMargins(0, 0, 0, 0);
		middle->setSpacing(0);
		outer->addLayout(middle, 1);

		/* À esquerda: a lista (som e imagem juntos) e o "+". */
		auto *left = new QWidget(this);
		left->setFixedWidth(220);
		left->setStyleSheet(
			QStringLiteral("QWidget#esquerda { background: #1C1C1C; border-right: 1px solid #2A2A2A; }"));
		left->setObjectName(QStringLiteral("esquerda"));
		auto *leftColumn = new QVBoxLayout(left);
		leftColumn->setContentsMargins(8, 10, 8, 10);
		leftColumn->setSpacing(8);
		list = new QListWidget(left);
		list->setFocusPolicy(Qt::NoFocus);
		list->setDragDropMode(QAbstractItemView::InternalMove);
		list->setDefaultDropAction(Qt::MoveAction);
		list->setContextMenuPolicy(Qt::CustomContextMenu);
		list->setStyleSheet(QStringLiteral(
			"QListWidget { background: transparent; border: none; }"
			"QListWidget::item { color: #A8A8A8; padding: 7px 6px; border-radius: 6px; margin-bottom: 2px; }"
			"QListWidget::item:selected { background: #2C2C2C; color: #FFFFFF; }"
			"QListWidget::item:hover:!selected { background: #232323; }"));
		leftColumn->addWidget(list, 1);
		auto *add = new QPushButton(msg("SourceWin.AddFilter"), left);
		add->setStyleSheet(formStyle());
		leftColumn->addWidget(add);
		middle->addWidget(left);

		/* À direita: a prévia e os ajustes do filtro escolhido. */
		auto *right = new QVBoxLayout();
		right->setContentsMargins(0, 0, 0, 0);
		right->setSpacing(0);
		if (hasVideo) {
			auto *previewBox = new QWidget(this);
			auto *pv = new QVBoxLayout(previewBox);
			pv->setContentsMargins(16, 14, 16, 6);
			preview = new PreviewView(previewBox, source);
			preview->setMinimumHeight(220);
			pv->addWidget(preview);
			right->addWidget(previewBox, 5);
		}
		holder = new QWidget(this);
		holderLayout = new QVBoxLayout(holder);
		holderLayout->setContentsMargins(0, 0, 0, 0);
		right->addWidget(holder, 6);
		middle->addLayout(right, 1);

		outer->addWidget(footLine(this));
		outer->addSpacing(12);
		auto *foot = new QHBoxLayout();
		foot->setContentsMargins(16, 0, 16, 0);
		foot->addStretch(1);
		auto *cancel = new QPushButton(msg("Settings.Cancel"), this);
		cancel->setStyleSheet(formStyle());
		auto *save = primaryButton(msg("Settings.Save"), this);
		foot->addWidget(cancel);
		foot->addWidget(save);
		outer->addLayout(foot);

		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		connect(save, &QPushButton::clicked, this, &QDialog::accept);
		connect(add, &QPushButton::clicked, this, [this, add]() { showAddMenu(add); });
		connect(list, &QListWidget::currentRowChanged, this, [this](int) { showSelected(); });
		connect(list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
			if (filling) {
				return;
			}
			obs_source_t *f = filterOf(item);
			if (f) {
				obs_source_set_enabled(f, item->checkState() == Qt::Checked);
			}
		});
		connect(list->model(), &QAbstractItemModel::rowsMoved, this,
			[this]() { QTimer::singleShot(0, this, [this]() { applyListOrder(); }); });
		connect(list, &QListWidget::customContextMenuRequested, this,
			[this](const QPoint &pos) { showItemMenu(pos); });

		fillList(nullptr);

		signal_handler_t *sh = obs_source_get_signal_handler(source);
		signal_handler_connect(sh, "filter_add", sourceFiltersChanged, this);
		signal_handler_connect(sh, "filter_remove", sourceFiltersChanged, this);
		signal_handler_connect(sh, "reorder_filters", sourceFiltersChanged, this);
	}

	~FiltersWindow() override
	{
		signal_handler_t *sh = obs_source_get_signal_handler(source);
		signal_handler_disconnect(sh, "filter_add", sourceFiltersChanged, this);
		signal_handler_disconnect(sh, "filter_remove", sourceFiltersChanged, this);
		signal_handler_disconnect(sh, "reorder_filters", sourceFiltersChanged, this);
		if (hasVideo) {
			obs_source_dec_showing(source);
		}
		for (FilterSnap &s : snaps) {
			obs_source_release(s.filter);
		}
		for (obs_source_t *f : held) {
			obs_source_release(f);
		}
		obs_source_release(source);
	}

	void accept() override
	{
		kept = true;
		obs_frontend_save();
		QDialog::accept();
	}

	void reject() override
	{
		undo();
		QDialog::reject();
	}

protected:
	void closeEvent(QCloseEvent *event) override
	{
		undo();
		QDialog::closeEvent(event);
	}

private:
	obs_source_t *source = nullptr;
	std::vector<FilterSnap> snaps;
	std::vector<obs_source_t *> held; /* referências dos filtros que estão na lista */
	bool hasVideo = false;
	bool kept = false;
	bool filling = false;
	QListWidget *list = nullptr;
	PreviewView *preview = nullptr;
	QWidget *holder = nullptr;
	QVBoxLayout *holderLayout = nullptr;
	QWidget *current = nullptr;
	obs_source_t *shownFilter = nullptr; /* o filtro cujos ajustes estão na tela (só para comparar) */
	bool refreshQueued = false;

	/* A lista de filtros da entrada mudou (por aqui ou por outro lugar): redesenha a lista. */
	static void sourceFiltersChanged(void *data, calldata_t *)
	{
		auto *self = static_cast<FiltersWindow *>(data);
		QMetaObject::invokeMethod(
			self,
			[self]() {
				if (self->refreshQueued) {
					return;
				}
				self->refreshQueued = true;
				QTimer::singleShot(0, self, [self]() {
					self->refreshQueued = false;
					if (!self->kept) {
						self->fillList(self->filterOf(self->list->currentItem()));
					}
				});
			},
			Qt::QueuedConnection);
	}

	obs_source_t *filterOf(QListWidgetItem *item)
	{
		return item ? reinterpret_cast<obs_source_t *>(item->data(Qt::UserRole).value<quintptr>()) : nullptr;
	}

	void fillList(obs_source_t *select)
	{
		filling = true;
		QSignalBlocker block(list);
		for (obs_source_t *f : held) {
			obs_source_release(f);
		}
		held.clear();
		list->clear();
		int selectRow = -1;
		for (obs_source_t *f : allFilters(source)) {
			if (isOurInternal(f)) {
				continue;
			}
			held.push_back(obs_source_get_ref(f));
			auto *item = new QListWidgetItem(QString::fromUtf8(obs_source_get_name(f)));
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable |
				       Qt::ItemIsDragEnabled);
			item->setCheckState(obs_source_enabled(f) ? Qt::Checked : Qt::Unchecked);
			item->setData(Qt::UserRole, QVariant::fromValue((quintptr)f));
			list->addItem(item);
			if (f == select) {
				selectRow = list->count() - 1;
			}
		}
		if (list->count() > 0) {
			list->setCurrentRow(selectRow >= 0 ? selectRow : 0);
		}
		filling = false;
		block.unblock();
		blog(LOG_INFO, "[projeto-live] janela de filtros de '%s': %d filtro(s) na lista",
		     obs_source_get_name(source), list->count());
		showSelected();
	}

	void showSelected()
	{
		obs_source_t *f = filterOf(list->currentItem());
		if (current && f && f == shownFilter) {
			return; /* o mesmo filtro: deixa os ajustes como estão */
		}
		if (current) {
			current->deleteLater();
			current = nullptr;
		}
		shownFilter = f;
		if (!f) {
			auto *empty = new QLabel(msg("SourceWin.NoFilters"), holder);
			empty->setAlignment(Qt::AlignCenter);
			empty->setWordWrap(true);
			empty->setStyleSheet(QStringLiteral("color: #8C8C8C; padding: 20px;"));
			current = empty;
		} else {
			current = new PropsView(holder, f, keysFor(f));
		}
		holderLayout->addWidget(current);
	}

	void applyListOrder()
	{
		std::vector<obs_source_t *> visible;
		for (int i = 0; i < list->count(); i++) {
			visible.push_back(filterOf(list->item(i)));
		}
		std::vector<obs_source_t *> all = allFilters(source);
		size_t k = 0;
		for (obs_source_t *&f : all) {
			if (!isOurInternal(f) && k < visible.size()) {
				f = visible[k++];
			}
		}
		setFilterOrder(source, all);
	}

	QString uniqueName(const QString &base)
	{
		QString name = base;
		for (int n = 2;; n++) {
			obs_source_t *existing = obs_source_get_filter_by_name(source, name.toUtf8().constData());
			if (!existing) {
				return name;
			}
			obs_source_release(existing);
			name = QStringLiteral("%1 %2").arg(base).arg(n);
		}
	}

	void addFilter(const char *id, const QString &label)
	{
		QString name = uniqueName(label);
		obs_source_t *filter = obs_source_create(id, name.toUtf8().constData(), nullptr, nullptr);
		if (!filter) {
			blog(LOG_WARNING, "[projeto-live] não consegui criar o filtro '%s'", id);
			return;
		}
		obs_source_filter_add(source, filter);
		blog(LOG_INFO, "[projeto-live] filtro '%s' (%s) posto em '%s'", name.toUtf8().constData(), id,
		     obs_source_get_name(source));
		fillList(filter);
		obs_source_release(filter);
	}

	void showAddMenu(QWidget *anchor)
	{
		uint32_t sourceFlags = obs_source_get_output_flags(source);
		QMenu menu(this);
		menu.setStyleSheet(QStringLiteral(
			"QMenu { background: #232323; color: #F2F2F2; border: 1px solid #3A3A3A; padding: 4px; }"
			"QMenu::item { padding: 6px 18px; border-radius: 4px; }"
			"QMenu::item:selected { background: #3A3A3A; }"
			"QMenu::separator { height: 1px; background: #3A3A3A; margin: 4px 6px; }"));
		std::set<std::string> quickIds;
		bool lastAudio = false;
		bool any = false;
		for (const QuickFilter &q : quickFilters) {
			quickIds.insert(q.id);
			uint32_t f = obs_get_source_output_flags(q.id);
			if (!f || !filterFits(sourceFlags, f)) {
				continue;
			}
			if (any && q.audio != lastAudio) {
				menu.addSeparator();
			}
			lastAudio = q.audio;
			any = true;
			QString label = msg(q.text);
			const char *id = q.id;
			menu.addAction(label, this, [this, id, label]() { addFilter(id, label); });
		}

		/* Mais filtros...: o resto que serve nesta entrada, pelo nome. */
		std::vector<std::pair<QString, std::string>> others;
		const char *id = nullptr;
		for (size_t i = 0; obs_enum_filter_types(i, &id); i++) {
			if (!id || quickIds.count(id) || strcmp(id, COLOR_FILTER_ID) == 0 ||
			    strcmp(id, "clut_filter") == 0) {
				continue;
			}
			uint32_t caps = obs_get_source_output_flags(id);
			if (caps & (OBS_SOURCE_CAP_DISABLED | OBS_SOURCE_CAP_OBSOLETE | OBS_SOURCE_DEPRECATED)) {
				continue;
			}
			if (!filterFits(sourceFlags, caps)) {
				continue;
			}
			const char *display = obs_source_get_display_name(id);
			if (!display || !*display) {
				continue;
			}
			others.emplace_back(QString::fromUtf8(display), id);
		}
		std::sort(others.begin(), others.end(),
			  [](const auto &a, const auto &b) { return a.first.localeAwareCompare(b.first) < 0; });
		if (!others.empty()) {
			if (any) {
				menu.addSeparator();
			}
			/* (02/12, pedido dela) a lista toda no mesmo menu: os principais em cima, o resto embaixo. */
			for (auto &o : others) {
				std::string oid = o.second;
				QString label = o.first;
				menu.addAction(label, this, [this, oid, label]() { addFilter(oid.c_str(), label); });
			}
		}
		menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
	}

	/* Botão direito no filtro: Renomear e Tirar (o resto da tela fica limpo). */
	void showItemMenu(const QPoint &pos)
	{
		QListWidgetItem *item = list->itemAt(pos);
		obs_source_t *f = filterOf(item);
		if (!f) {
			return;
		}
		QMenu menu(this);
		menu.setStyleSheet(QStringLiteral(
			"QMenu { background: #232323; color: #F2F2F2; border: 1px solid #3A3A3A; padding: 4px; }"
			"QMenu::item { padding: 6px 18px; border-radius: 4px; }"
			"QMenu::item:selected { background: #3A3A3A; }"));
		QAction *rename = menu.addAction(msg("SourceWin.Rename"));
		QAction *remove = menu.addAction(msg("SourceWin.RemoveFilter"));
		QAction *chosen = menu.exec(list->viewport()->mapToGlobal(pos));
		if (chosen == rename) {
			bool ok = false;
			QString now = QString::fromUtf8(obs_source_get_name(f));
			QString name = QInputDialog::getText(this, msg("SourceWin.Rename"), msg("SourceWin.NewName"),
							     QLineEdit::Normal, now, &ok)
					       .trimmed();
			if (ok && !name.isEmpty() && name != now) {
				obs_source_t *existing =
					obs_source_get_filter_by_name(source, name.toUtf8().constData());
				if (existing) {
					obs_source_release(existing);
				} else {
					obs_source_set_name(f, name.toUtf8().constData());
					item->setText(name);
				}
			}
		} else if (chosen == remove) {
			obs_source_t *keep = obs_source_get_ref(f);
			obs_source_filter_remove(source, keep);
			obs_source_release(keep);
			fillList(nullptr);
		}
	}

	/* Cancelar: volta a lista, a ordem, os nomes, os ajustes e o liga/desliga de quando abriu. */
	void undo()
	{
		if (kept) {
			return;
		}
		kept = true;
		std::set<obs_source_t *> before;
		for (FilterSnap &s : snaps) {
			before.insert(s.filter);
		}
		for (obs_source_t *f : allFilters(source)) {
			if (!isOurInternal(f) && !before.count(f)) {
				obs_source_t *keep = obs_source_get_ref(f);
				obs_source_filter_remove(source, keep);
				obs_source_release(keep);
			}
		}
		for (FilterSnap &s : snaps) {
			if (obs_filter_get_parent(s.filter) != source) {
				obs_source_filter_add(source, s.filter);
			}
			if (s.name != obs_source_get_name(s.filter)) {
				obs_source_set_name(s.filter, s.name.c_str());
			}
			if (settingsJson(s.filter) != s.json) {
				restoreSettings(s.filter, s.json);
			}
			obs_source_set_enabled(s.filter, s.enabled);
		}
		std::vector<obs_source_t *> all = allFilters(source);
		size_t k = 0;
		for (obs_source_t *&f : all) {
			if (!isOurInternal(f) && k < snaps.size()) {
				f = snaps[k++].filter;
			}
		}
		setFilterOrder(source, all);
	}
};

QPointer<FiltersWindow> filtersWindow;

/* ---------- Os procs que o programa chama ---------- */

void openProperties(void *, calldata_t *cd)
{
	obs_source_t *source = (obs_source_t *)calldata_ptr(cd, "source");
	bool handled = false;
	obs_source_type type = source ? obs_source_get_type(source) : OBS_SOURCE_TYPE_SCENE;
	/* 03/12: também os efeitos de som (filtros), que agora se ajustam pela janela Som */
	if (source &&
	    (type == OBS_SOURCE_TYPE_INPUT || type == OBS_SOURCE_TYPE_TRANSITION || type == OBS_SOURCE_TYPE_FILTER)) {
		if (propertiesWindow) {
			propertiesWindow->close();
		}
		propertiesWindow = new PropertiesWindow(obsWindow(), source);
		propertiesWindow->show();
		propertiesWindow->raise();
		propertiesWindow->activateWindow();
		handled = true;
	}
	calldata_set_bool(cd, "handled", handled);
}

void openFilters(void *, calldata_t *cd)
{
	obs_source_t *source = (obs_source_t *)calldata_ptr(cd, "source");
	bool handled = false;
	obs_source_type type = source ? obs_source_get_type(source) : OBS_SOURCE_TYPE_FILTER;
	if (source && (type == OBS_SOURCE_TYPE_INPUT || type == OBS_SOURCE_TYPE_SCENE)) {
		if (filtersWindow) {
			filtersWindow->close();
		}
		filtersWindow = new FiltersWindow(obsWindow(), source);
		filtersWindow->show();
		filtersWindow->raise();
		filtersWindow->activateWindow();
		handled = true;
	}
	calldata_set_bool(cd, "handled", handled);
}

} // namespace

void pl_source_windows_load(void)
{
	proc_handler_t *ph = obs_get_proc_handler();
	proc_handler_add(ph, "void somun_open_properties(in ptr source, out bool handled)", openProperties, nullptr);
	proc_handler_add(ph, "void somun_open_filters(in ptr source, out bool handled)", openFilters, nullptr);
}

void pl_source_windows_unload(void)
{
	if (propertiesWindow) {
		propertiesWindow->close();
	}
	if (filtersWindow) {
		filtersWindow->close();
	}
}
