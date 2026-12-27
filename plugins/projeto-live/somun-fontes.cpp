/*
 * somun live — pedido 13 (aprovado 26/12, desenho https://claude.ai/artifact/75SGyLGRzeyUqsVpeLGsxv).
 *
 *  1. Miniaturas: uma foto pequena de cada fonte, tirada no quadro do OBS (como o "Captura de tela").
 *  2. "Adicionar fonte" nosso, no lugar da lista do OBS: grupos com ícones grandes — Câmeras (os 4 tipos
 *     decididos por ela: Celular, Webcam ou placa, Mesa de corte, Virtual), somun tela, Mídia/tela/texto,
 *     "▸ Mais (raro)" e "Já existe nesta coleção" em miniaturas. Áudio já saiu (pedido 08).
 *  3. Assistente da primeira vez (4 passos: câmeras, som, destinos com as chaves, somun tela) e a tela
 *     final com o que foi montado e o QR da Câmera 1. Abre depois da abertura; reabre pelo ⋯.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-fontes.h"
#include "somun-style.h"
#include "phone-source.h"
#include "somun-som.h"
#include "janela-som.h"
#include "multistream.h"
#include "stream-dock.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <util/config-file.h>

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDate>
#include <QDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QDateTime>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

/* ========================================================================= */
/* 1. Miniaturas                                                              */

namespace {

class PlSnap {
public:
	PlSnap(obs_source_t *source, QSize size, QObject *context, std::function<void(const QImage &)> done)
		: weak(obs_source_get_weak_source(source)),
		  w(std::max(size.width(), 8)),
		  h(std::max(size.height(), 8)),
		  ctx(context),
		  cb(std::move(done))
	{
		obs_add_tick_callback(tick, this);
	}

private:
	~PlSnap() { obs_weak_source_release(weak); }

	static void tick(void *param, float)
	{
		auto *self = static_cast<PlSnap *>(param);
		obs_enter_graphics();
		bool end = self->step();
		obs_leave_graphics();
		if (end) {
			obs_remove_tick_callback(tick, self);
			QImage image = self->image;
			QPointer<QObject> ctx = self->ctx;
			auto cb = self->cb;
			if (ctx) {
				QMetaObject::invokeMethod(
					ctx,
					[ctx, cb, image]() {
						if (ctx && cb) {
							cb(image);
						}
					},
					Qt::QueuedConnection);
			}
			delete self;
		}
	}

	/* true = terminou */
	bool step()
	{
		switch (stage) {
		case 0:
			stage = render() ? 1 : 3;
			return stage == 3;
		case 1:
			gs_stage_texture(surface, gs_texrender_get_texture(texture));
			stage = 2;
			return false;
		case 2:
			copy();
			stage = 3;
			return true;
		default:
			return true;
		}
	}

	bool render()
	{
		obs_source_t *source = obs_weak_source_get_source(weak);
		if (!source) {
			return false;
		}
		uint32_t sw = obs_source_get_width(source);
		uint32_t sh = obs_source_get_height(source);
		if (!sw || !sh) {
			obs_source_release(source);
			return false;
		}
		texture = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
		surface = gs_stagesurface_create((uint32_t)w, (uint32_t)h, GS_RGBA);
		if (gs_texrender_begin(texture, (uint32_t)w, (uint32_t)h)) {
			vec4 zero;
			vec4_zero(&zero);
			gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
			float scale = std::min((float)w / (float)sw, (float)h / (float)sh);
			int cx = (int)(scale * (float)sw);
			int cy = (int)(scale * (float)sh);
			int x = (w - cx) / 2;
			int y = (h - cy) / 2;
			gs_viewport_push();
			gs_projection_push();
			gs_ortho(0.0f, (float)sw, 0.0f, (float)sh, -100.0f, 100.0f);
			gs_set_viewport(x, y, cx, cy);
			gs_blend_state_push();
			gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
			obs_source_inc_showing(source);
			obs_source_video_render(source);
			obs_source_dec_showing(source);
			gs_blend_state_pop();
			gs_projection_pop();
			gs_viewport_pop();
			gs_texrender_end(texture);
		}
		obs_source_release(source);
		return true;
	}

	void copy()
	{
		uint8_t *data = nullptr;
		uint32_t linesize = 0;
		if (surface && gs_stagesurface_map(surface, &data, &linesize)) {
			image = QImage(w, h, QImage::Format_RGBA8888);
			int bytes = std::min((int)linesize, (int)image.bytesPerLine());
			for (int y = 0; y < h; y++) {
				memcpy(image.scanLine(y), data + (size_t)y * linesize, (size_t)bytes);
			}
			gs_stagesurface_unmap(surface);
		}
		gs_stagesurface_destroy(surface);
		surface = nullptr;
		gs_texrender_destroy(texture);
		texture = nullptr;
	}

	obs_weak_source_t *weak = nullptr;
	int w = 64;
	int h = 36;
	QPointer<QObject> ctx;
	std::function<void(const QImage &)> cb;
	int stage = 0;
	gs_texrender_t *texture = nullptr;
	gs_stagesurf_t *surface = nullptr;
	QImage image;
};

QString T(const char *text)
{
	return QString::fromUtf8(text);
}

bool typeExists(const char *id)
{
	return id && obs_source_get_display_name(id) != nullptr;
}

} // namespace

void pl_snapshot(obs_source_t *source, QSize size, QObject *context, std::function<void(const QImage &)> done)
{
	if (!source) {
		return;
	}
	new PlSnap(source, size, context, std::move(done));
}

QString pl_source_kind(obs_source_t *source)
{
	if (!source) {
		return QString();
	}
	const char *idc = obs_source_get_unversioned_id(source);
	std::string id = idc ? idc : "";
	if (id == PL_PHONE_SOURCE_ID) {
		struct pl_phone_status st = {};
		if (pl_phone_get_status(source, &st) && st.volunteer[0]) {
			return T("celular · ") + QString::fromUtf8(st.volunteer);
		}
		return T("celular");
	}
	if (id == "somun_webcam_source") {
		return T("celular · navegador");
	}
	if (id == "projeto_live_mirror") {
		return T("somun tela");
	}
	if (id == "projeto_live_mirror_vertical") {
		return T("somun tela · vertical");
	}
	if (id == "projeto_live_caption") {
		return T("somun tela · legenda");
	}
	if (id == "decklink-input") {
		return T("placa Blackmagic");
	}
	if (id == "dshow_input" || id == "av_capture_input" || id == "macos-avcapture" || id == "v4l2_input") {
		return T("webcam ou placa");
	}
	if (id == "ndi_source") {
		return T("virtual · NDI");
	}
	if (id == "ffmpeg_source" || id == "vlc_source") {
		return T("vídeo");
	}
	if (id == "image_source" || id == "slideshow" || id == "slideshow_v2") {
		return T("imagem");
	}
	if (id == "browser_source") {
		return T("site");
	}
	if (id == "monitor_capture" || id == "screen_capture" || id == "xshm_input" || id == "display_capture") {
		return T("tela do PC");
	}
	if (id == "window_capture" || id == "game_capture") {
		return T("janela de programa");
	}
	if (id == "text_gdiplus" || id == "text_ft2_source") {
		return T("texto");
	}
	if (id == "color_source" || id == "color_source_v3") {
		return T("cor");
	}
	if (id == "scene" || id == "group") {
		return T("entrada");
	}
	const char *name = obs_source_get_display_name(idc);
	return name ? QString::fromUtf8(name).toLower() : QString();
}

/* ========================================================================= */
/* Ícones de traço fino (desenhados aqui, na cor clara)                       */

namespace {

QPixmap drawKind(const QString &name, int size)
{
	qreal ratio = qApp ? qApp->devicePixelRatio() : 1.0;
	QPixmap pm((int)(size * ratio), (int)(size * ratio));
	pm.setDevicePixelRatio(ratio);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	p.scale(size / 24.0, size / 24.0);
	QPen pen(QColor(SOMUN_TEXT), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	if (name == "celular") {
		p.drawRoundedRect(QRectF(7, 3, 10, 18), 2, 2);
		p.drawLine(QPointF(11, 18), QPointF(13, 18));
	} else if (name == "webcam") {
		p.drawEllipse(QPointF(12, 10), 6, 6);
		p.drawEllipse(QPointF(12, 10), 2, 2);
		p.drawLine(QPointF(8, 21), QPointF(16, 21));
		p.drawLine(QPointF(12, 16), QPointF(12, 21));
	} else if (name == "mesa") {
		p.drawRoundedRect(QRectF(3, 7, 18, 10), 2, 2);
		for (int i = 0; i < 4; i++) {
			p.drawEllipse(QPointF(6.5 + i * 3.7, 12), 1.1, 1.1);
		}
	} else if (name == "virtual") {
		p.drawRoundedRect(QRectF(3, 6, 13, 12), 2, 2);
		QPainterPath tri;
		tri.moveTo(16, 10);
		tri.lineTo(21, 7);
		tri.lineTo(21, 17);
		tri.lineTo(16, 14);
		p.drawPath(tri);
	} else if (name == "projecao" || name == "vertical" || name == "legenda") {
		QRectF r = name == "vertical" ? QRectF(8, 3, 8, 18) : QRectF(3, 5, 18, 12);
		p.drawRoundedRect(r, 2, 2);
		if (name == "legenda") {
			p.drawLine(QPointF(6, 14), QPointF(18, 14));
		} else {
			p.drawLine(QPointF(9, 21), QPointF(15, 21));
		}
	} else if (name == "video") {
		p.drawRoundedRect(QRectF(3, 5, 18, 14), 2, 2);
		QPainterPath tri;
		tri.moveTo(10, 9);
		tri.lineTo(15, 12);
		tri.lineTo(10, 15);
		tri.closeSubpath();
		p.drawPath(tri);
	} else if (name == "imagem") {
		p.drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
		p.drawEllipse(QPointF(15, 9), 1.5, 1.5);
		QPainterPath m;
		m.moveTo(3, 17);
		m.lineTo(9, 11);
		m.lineTo(15, 17);
		p.drawPath(m);
	} else if (name == "site") {
		p.drawEllipse(QPointF(12, 12), 9, 9);
		p.drawLine(QPointF(3, 12), QPointF(21, 12));
		p.drawEllipse(QPointF(12, 12), 4, 9);
	} else if (name == "tela" || name == "computador") {
		p.drawRoundedRect(QRectF(3, 4, 18, 12), 2, 2);
		p.drawLine(QPointF(8, 20), QPointF(16, 20));
		p.drawLine(QPointF(12, 16), QPointF(12, 20));
	} else if (name == "texto") {
		p.drawLine(QPointF(6, 5), QPointF(18, 5));
		p.drawLine(QPointF(12, 5), QPointF(12, 19));
	} else if (name == "rede") {
		p.drawEllipse(QPointF(12, 18), 1.2, 1.2);
		p.drawArc(QRectF(7, 11, 10, 10), 45 * 16, 90 * 16);
		p.drawArc(QRectF(3, 7, 18, 18), 45 * 16, 90 * 16);
	} else if (name == "nao") {
		p.drawEllipse(QPointF(12, 12), 8, 8);
		p.drawLine(QPointF(6.5, 17.5), QPointF(17.5, 6.5));
	} else if (name == "som") {
		for (int i = 0; i < 3; i++) {
			double x = 7 + i * 5;
			p.drawLine(QPointF(x, 4), QPointF(x, 20));
			p.drawRect(QRectF(x - 1.5, 8 + i * 3, 3, 3));
		}
	} else if (name == "placa") {
		p.drawRoundedRect(QRectF(3, 8, 18, 8), 2, 2);
		p.drawEllipse(QPointF(8, 12), 1.5, 1.5);
		p.drawEllipse(QPointF(16, 12), 1.5, 1.5);
	} else if (name == "microfone") {
		p.drawRoundedRect(QRectF(9, 3, 6, 11), 3, 3);
		p.drawArc(QRectF(6, 7, 12, 10), 180 * 16, 180 * 16);
		p.drawLine(QPointF(12, 17), QPointF(12, 21));
	} else if (name == "par") {
		p.drawLine(QPointF(4, 12), QPointF(13, 12));
		p.drawLine(QPointF(4, 16), QPointF(13, 16));
		p.drawRoundedRect(QRectF(13, 9, 7, 10), 2, 2);
	} else if (name == "youtube") {
		p.drawRoundedRect(QRectF(3, 6, 18, 12), 4, 4);
		QPainterPath tri;
		tri.moveTo(10.5, 9.5);
		tri.lineTo(14.5, 12);
		tri.lineTo(10.5, 14.5);
		tri.closeSubpath();
		p.drawPath(tri);
	} else if (name == "facebook") {
		p.drawEllipse(QPointF(12, 12), 9, 9);
		p.drawLine(QPointF(13, 21), QPointF(13, 10));
		p.drawArc(QRectF(13, 6, 5, 6), 90 * 16, 90 * 16);
		p.drawLine(QPointF(10, 13), QPointF(16, 13));
	} else if (name == "instagram") {
		p.drawRoundedRect(QRectF(4, 4, 16, 16), 5, 5);
		p.drawEllipse(QPointF(12, 12), 3.5, 3.5);
		p.drawEllipse(QPointF(16.5, 7.5), 0.6, 0.6);
	} else if (name == "tiktok") {
		p.drawEllipse(QPointF(9, 16), 3, 3);
		p.drawLine(QPointF(12, 16), QPointF(12, 4));
		p.drawArc(QRectF(12, 1, 7, 7), 180 * 16, 90 * 16);
	} else if (name == "gravar") {
		p.drawEllipse(QPointF(12, 12), 8, 8);
		p.setBrush(QColor(SOMUN_TEXT));
		p.drawEllipse(QPointF(12, 12), 3, 3);
	} else if (name == "mais") {
		p.drawEllipse(QPointF(6, 12), 1, 1);
		p.drawEllipse(QPointF(12, 12), 1, 1);
		p.drawEllipse(QPointF(18, 12), 1, 1);
	} else {
		p.drawRoundedRect(QRectF(4, 4, 16, 16), 3, 3);
	}
	return pm;
}

/* Cartão grande: ícone, nome e (opcional) a frase curta embaixo — ou uma miniatura com o nome.
 * 27/12: desenhado à mão (antes era um QPushButton com textos dentro, e o estilo geral do live achatava
 * o botão: os títulos de baixo caíam por cima dos cartões). */
class PlCard : public QAbstractButton {
public:
	PlCard(QWidget *parent, const QString &iconName, const QString &title, const QString &desc, int w, int h)
		: QAbstractButton(parent),
		  name(title),
		  sub(desc)
	{
		if (!iconName.isEmpty()) {
			icon = drawKind(iconName, 30);
		}
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFixedSize(w, h);
		setAttribute(Qt::WA_Hover);
	}

	void setThumb(const QImage &image)
	{
		thumb = image;
		hasThumb = true;
		update();
	}
	void useThumb()
	{
		hasThumb = true;
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		bool on = isChecked();
		QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
		p.setPen(QPen(QColor(on ? "#FFFFFF" : (underMouse() ? "#8C8C8C" : "#2A2A2A")), on ? 2 : 1));
		p.setBrush(QColor(on ? "#2A2A2A" : "#1C1C1C"));
		p.drawRoundedRect(r, 10, 10);

		QFont base = font();
		if (hasThumb) {
			QRect img(6, 6, width() - 12, height() - 34);
			QPainterPath clip;
			clip.addRoundedRect(QRectF(img), 5, 5);
			p.fillPath(clip, QColor("#000000"));
			if (!thumb.isNull()) {
				p.save();
				p.setClipPath(clip);
				QImage scaled = thumb.scaled(img.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
				p.drawImage(img.x() + (img.width() - scaled.width()) / 2,
					    img.y() + (img.height() - scaled.height()) / 2, scaled);
				p.restore();
			}
			QFont f = base;
			f.setPixelSize(11);
			p.setFont(f);
			p.setPen(QColor(SOMUN_TEXT));
			QRect text(8, height() - 26, width() - 16, 20);
			p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
				   QFontMetrics(f).elidedText(name, Qt::ElideRight, text.width()));
			return;
		}

		int y = sub.isEmpty() ? 16 : 14;
		if (!icon.isNull()) {
			qreal ratio = icon.devicePixelRatio();
			int iw = (int)(icon.width() / ratio);
			p.drawPixmap((width() - iw) / 2, y, icon);
			y += (int)(icon.height() / ratio) + 10;
		}
		QFont bold = base;
		bold.setPixelSize(13);
		bold.setWeight(QFont::DemiBold);
		p.setFont(bold);
		p.setPen(QColor(SOMUN_TEXT));
		QRect title(8, y, width() - 16, 34);
		QRect used = p.boundingRect(title, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, name);
		p.drawText(title, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, name);
		if (!sub.isEmpty()) {
			QFont small = base;
			small.setPixelSize(11);
			p.setFont(small);
			p.setPen(QColor("#8C8C8C"));
			p.drawText(QRect(8, used.bottom() + 6, width() - 16, 30),
				   Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, sub);
		}
	}

private:
	QString name;
	QString sub;
	QPixmap icon;
	QImage thumb;
	bool hasThumb = false;
};

PlCard *card(QWidget *parent, const QString &icon, const QString &title, const QString &desc, int width = 150)
{
	return new PlCard(parent, icon, title, desc, width, desc.isEmpty() ? 96 : 118);
}

QLabel *groupTitle(QWidget *parent, const QString &text)
{
	auto *l = new QLabel(text, parent);
	l->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 12px; margin-top: 6px;"));
	return l;
}

QString uniqueName(const QString &base)
{
	std::string b = base.toStdString();
	std::string name = b;
	for (int n = 2; n < 1000; n++) {
		obs_source_t *taken = obs_get_source_by_name(name.c_str());
		if (!taken) {
			break;
		}
		obs_source_release(taken);
		name = b + " " + std::to_string(n);
	}
	return QString::fromStdString(name);
}

/* A fonte enche a entrada sem deformar (câmeras, vídeo, imagem, tela). */
void fitItem(obs_sceneitem_t *item)
{
	if (!item) {
		return;
	}
	obs_video_info ovi = {};
	if (!obs_get_video_info(&ovi)) {
		return;
	}
	vec2 bounds;
	vec2_set(&bounds, (float)ovi.base_width, (float)ovi.base_height);
	obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
	obs_sceneitem_set_bounds(item, &bounds);
	obs_sceneitem_set_bounds_alignment(item, OBS_ALIGN_CENTER);
}

/* Cria a fonte, põe na entrada e devolve (com referência: soltar depois). */
obs_source_t *createInScene(obs_source_t *sceneSource, const char *id, const QString &base, obs_data_t *settings,
			    bool fit)
{
	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	if (!scene || !typeExists(id)) {
		return nullptr;
	}
	QString name = uniqueName(base);
	obs_source_t *src = obs_source_create(id, name.toUtf8().constData(), settings, nullptr);
	if (!src) {
		return nullptr;
	}
	obs_sceneitem_t *item = obs_scene_add(scene, src);
	if (fit) {
		fitItem(item);
	}
	blog(LOG_INFO, "[projeto-live] fonte '%s' (%s) posta em '%s'", name.toUtf8().constData(), id,
	     obs_source_get_name(sceneSource));
	return src;
}

/* ---------- aparelhos de vídeo (webcam, placa, Blackmagic, mesa de corte, virtual) ---------- */

struct Device {
	QString name;
	const char *type;
	const char *key;
	QString value;
};

void listDevices(const char *type, const char *key, std::vector<Device> &out)
{
	if (!typeExists(type)) {
		return;
	}
	obs_properties_t *props = obs_get_source_properties(type);
	obs_property_t *p = props ? obs_properties_get(props, key) : nullptr;
	size_t n = p ? obs_property_list_item_count(p) : 0;
	for (size_t i = 0; i < n; i++) {
		const char *value = obs_property_list_item_string(p, i);
		const char *name = obs_property_list_item_name(p, i);
		if (value && *value) {
			out.push_back(
				{QString::fromUtf8(name && *name ? name : value), type, key, QString::fromUtf8(value)});
		}
	}
	obs_properties_destroy(props);
}

std::vector<Device> videoDevices()
{
	std::vector<Device> blackmagic;
	listDevices("decklink-input", "device_hash", blackmagic);
	std::vector<Device> all;
	listDevices("dshow_input", "video_device_id", all);
	if (all.empty()) {
		listDevices("macos-avcapture", "device", all);
	}
	if (all.empty()) {
		listDevices("av_capture_input", "device", all);
	}
	if (all.empty()) {
		listDevices("v4l2_input", "device_id", all);
	}
	std::vector<Device> out;
	for (auto &d : all) {
		QString low = d.name.toLower();
		/* a Blackmagic entra pela fonte própria dela (melhor imagem e som) */
		if (!blackmagic.empty() && (low.contains("decklink") || low.contains("blackmagic"))) {
			continue;
		}
		/* a nossa câmera virtual não é câmera de entrada */
		if (low.contains("obs virtual") || low.contains("somun")) {
			continue;
		}
		out.push_back(d);
	}
	out.insert(out.end(), blackmagic.begin(), blackmagic.end());
	return out;
}

bool isVirtualName(const QString &name)
{
	QString low = name.toLower();
	return low.contains("virtual") || low.contains("ndi") || low.contains("vmix") || low.contains("xsplit");
}

bool isSwitcherName(const QString &name)
{
	QString low = name.toLower();
	return low.contains("atem") || low.contains("web presenter") || low.contains("roland") ||
	       low.contains("switcher");
}

obs_source_t *createFromDevice(obs_source_t *scene, const Device &d, const QString &base)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, d.key, d.value.toUtf8().constData());
	obs_source_t *src = createInScene(scene, d.type, base, s, true);
	obs_data_release(s);
	return src;
}

/* O tipo de vídeo do sistema (para quando não acha nenhum aparelho). */
const char *platformVideoType()
{
	for (const char *id : {"dshow_input", "macos-avcapture", "av_capture_input", "v4l2_input"}) {
		if (typeExists(id)) {
			return id;
		}
	}
	return nullptr;
}

/* ---------- janelinha para escolher o aparelho ---------- */

class DeviceChooser : public QDialog {
public:
	DeviceChooser(QWidget *parent, const QString &title, const std::vector<Device> &list, bool withNdi)
		: QDialog(parent)
	{
		setWindowTitle(title);
		setStyleSheet(somun_window_style());
		auto *l = new QVBoxLayout(this);
		l->setContentsMargins(18, 16, 18, 16);
		l->setSpacing(8);
		auto *head = new QLabel(T("Qual aparelho?"), this);
		head->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600; color: #F2F2F2;"));
		l->addWidget(head);
		if (list.empty() && !withNdi) {
			auto *none = new QLabel(T("Nenhum aparelho encontrado. Confira o cabo e tente de novo."), this);
			none->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
			l->addWidget(none);
		}
		int i = 0;
		for (auto &d : list) {
			auto *b = new QPushButton(d.name, this);
			b->setMinimumHeight(38);
			b->setCursor(Qt::PointingHandCursor);
			int index = i++;
			connect(b, &QPushButton::clicked, this, [this, index]() {
				chosen = index;
				accept();
			});
			l->addWidget(b);
		}
		if (withNdi) {
			auto *b = new QPushButton(T("NDI® (vem pela rede)"), this);
			b->setMinimumHeight(38);
			connect(b, &QPushButton::clicked, this, [this]() {
				chosen = -2;
				accept();
			});
			l->addWidget(b);
		}
		auto *cancel = new QPushButton(T("Cancelar"), this);
		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		l->addSpacing(6);
		l->addWidget(cancel, 0, Qt::AlignRight);
		resize(380, sizeHint().height());
	}
	int chosen = -1;
};

/* Câmeras: põe a do tipo escolhido na entrada (escolhe sozinho quando só há um aparelho). */
void addCamera(QWidget *parent, obs_source_t *scene, const QString &kind)
{
	if (kind == "celular") {
		obs_source_t *src = createInScene(scene, PL_PHONE_SOURCE_ID, T("Celular"), nullptr, true);
		obs_source_release(src);
		return;
	}
	std::vector<Device> all = videoDevices();
	std::vector<Device> list;
	bool ndi = false;
	if (kind == "virtual") {
		for (auto &d : all) {
			if (isVirtualName(d.name)) {
				list.push_back(d);
			}
		}
		ndi = typeExists("ndi_source");
	} else {
		for (auto &d : all) {
			if (!isVirtualName(d.name)) {
				list.push_back(d);
			}
		}
		if (kind == "mesa") {
			std::stable_sort(list.begin(), list.end(), [](const Device &a, const Device &b) {
				return isSwitcherName(a.name) && !isSwitcherName(b.name);
			});
		}
	}
	QString base = kind == "mesa" ? T("Mesa de corte") : kind == "virtual" ? T("Virtual") : T("Câmera");

	if (list.size() == 1 && !ndi) {
		obs_source_t *src = createFromDevice(scene, list[0], base);
		obs_source_release(src);
		return;
	}
	if (list.empty() && ndi) {
		obs_source_t *src = createInScene(scene, "ndi_source", base, nullptr, true);
		if (src) {
			obs_frontend_open_source_properties(src);
		}
		obs_source_release(src);
		return;
	}
	if (list.empty()) {
		/* sem aparelho à vista: cria assim mesmo e abre as Propriedades para escolher depois */
		const char *type = platformVideoType();
		obs_source_t *src = type ? createInScene(scene, type, base, nullptr, true) : nullptr;
		if (src) {
			obs_frontend_open_source_properties(src);
		}
		obs_source_release(src);
		return;
	}
	DeviceChooser chooser(parent,
			      kind == "mesa"      ? T("Mesa de corte")
			      : kind == "virtual" ? T("Virtual")
						  : T("Webcam ou placa"),
			      list, ndi);
	if (chooser.exec() != QDialog::Accepted) {
		return;
	}
	obs_source_t *src = nullptr;
	if (chooser.chosen == -2) {
		src = createInScene(scene, "ndi_source", base, nullptr, true);
		if (src) {
			obs_frontend_open_source_properties(src);
		}
	} else if (chooser.chosen >= 0 && chooser.chosen < (int)list.size()) {
		src = createFromDevice(scene, list[(size_t)chooser.chosen], base);
	}
	obs_source_release(src);
}

/* ========================================================================= */
/* 2. Adicionar fonte                                                         */

struct Simple {
	const char *icon;
	const char *title;
	std::vector<const char *> ids; /* o primeiro que existir neste sistema */
	const char *base;
	bool fit;
	bool properties; /* abre as Propriedades logo (para escolher arquivo, site, texto...) */
};

const char *firstType(const std::vector<const char *> &ids)
{
	for (const char *id : ids) {
		if (typeExists(id)) {
			return id;
		}
	}
	return nullptr;
}

class AddSourceDialog : public QDialog {
public:
	AddSourceDialog(QWidget *parent, obs_source_t *sceneSource) : QDialog(parent)
	{
		weak = obs_source_get_weak_source(sceneSource);
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(T("Adicionar fonte"));
		setStyleSheet(somun_window_style());
		resize(880, 680);

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(0, 0, 0, 0);
		auto *scroll = new QScrollArea(this);
		scroll->setWidgetResizable(true);
		scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		scroll->setFrameShape(QFrame::NoFrame);
		outer->addWidget(scroll);
		auto *page = new QWidget(scroll);
		scroll->setWidget(page);
		auto *l = new QVBoxLayout(page);
		l->setContentsMargins(20, 16, 20, 20);
		l->setSpacing(8);

		auto *entry = new QLabel(T("Em: ") + QString::fromUtf8(obs_source_get_name(sceneSource)), page);
		entry->setStyleSheet(QStringLiteral("color: #A8A8A8;"));
		l->addWidget(entry);

		/* Câmeras */
		l->addWidget(groupTitle(page, T("Câmeras")));
		auto *cams = new QHBoxLayout();
		cams->setSpacing(10);
		struct Cam {
			const char *kind;
			const char *icon;
			const char *title;
			const char *desc;
		};
		const Cam camList[] = {{"celular", "celular", "Celular", "aponte para o QR"},
				       {"webcam", "webcam", "Webcam ou placa", "ligada no computador"},
				       {"mesa", "mesa", "Mesa de corte", "o que sai da sua mesa"},
				       {"virtual", "virtual", "Virtual", "vem de outro programa"}};
		for (const Cam &c : camList) {
			QAbstractButton *b = card(page, T(c.icon), T(c.title), T(c.desc));
			b->setCheckable(false);
			QString kind = T(c.kind);
			connect(b, &QPushButton::clicked, this, [this, kind]() {
				withScene([this, kind](obs_source_t *scene) { addCamera(this, scene, kind); });
			});
			cams->addWidget(b);
		}
		cams->addStretch(1);
		l->addLayout(cams);

		/* somun tela */
		l->addWidget(groupTitle(page, T("somun tela")));
		addRow(l, page,
		       {{"projecao", "Projeção", {"projeto_live_mirror"}, "Projeção", true, false},
			{"vertical",
			 "Projeção vertical",
			 {"projeto_live_mirror_vertical"},
			 "Projeção vertical",
			 true,
			 false},
			{"legenda", "Legenda", {"projeto_live_caption"}, "Legenda", false, false}});

		/* Mídia, tela e texto */
		l->addWidget(groupTitle(page, T("Mídia, tela e texto")));
		addRow(l, page,
		       {{"video", "Vídeo", {"ffmpeg_source"}, "Vídeo", true, true},
			{"imagem", "Imagem", {"image_source"}, "Imagem", true, true},
			{"site", "Site", {"browser_source"}, "Site", false, true},
			{"tela",
			 "Tela do PC",
			 {"monitor_capture", "screen_capture", "xshm_input"},
			 "Tela do PC",
			 true,
			 true},
			{"texto", "Texto", {"text_gdiplus", "text_ft2_source"}, "Texto", false, true}},
		       true);

		/* Já existe nesta coleção */
		existingTitle = groupTitle(page, T("Já existe nesta coleção"));
		l->addWidget(existingTitle);
		existingGrid = new QGridLayout();
		existingGrid->setSpacing(10);
		existingGrid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
		l->addLayout(existingGrid);
		fillExisting(page);

		l->addStretch(1);
		/* 27/12: nunca rolar para o lado (cortava a esquerda): a janela fica larga o bastante */
		setMinimumWidth(page->minimumSizeHint().width() + 24);
	}

	~AddSourceDialog() override { obs_weak_source_release(weak); }

private:
	void withScene(const std::function<void(obs_source_t *)> &fn)
	{
		obs_source_t *scene = obs_weak_source_get_source(weak);
		if (!scene) {
			close();
			return;
		}
		fn(scene);
		obs_source_release(scene);
		close();
	}

	void addRow(QVBoxLayout *l, QWidget *page, const std::vector<Simple> &items, bool others = false)
	{
		auto *row = new QHBoxLayout();
		row->setSpacing(10);
		int shown = 0;
		for (const Simple &it : items) {
			const char *type = firstType(it.ids);
			if (!type) {
				continue;
			}
			QAbstractButton *b = card(page, T(it.icon), T(it.title), QString(), 122);
			b->setCheckable(false);
			std::string id = type;
			QString base = T(it.base);
			bool fit = it.fit;
			bool props = it.properties;
			connect(b, &QPushButton::clicked, this, [this, id, base, fit, props]() {
				withScene([id, base, fit, props](obs_source_t *scene) {
					obs_source_t *src = createInScene(scene, id.c_str(), base, nullptr, fit);
					if (src && props) {
						obs_frontend_open_source_properties(src);
					}
					obs_source_release(src);
				});
			});
			row->addWidget(b);
			shown++;
		}
		/* 27/12 (ela): no lugar do "▸ Mais (raro)", um cartão "Outros" com um menu curto */
		if (others) {
			QAbstractButton *b = card(page, T("mais"), T("Outros"), QString(), 122);
			b->setCheckable(false);
			connect(b, &QAbstractButton::clicked, this, [this, b]() { showOthers(b); });
			row->addWidget(b);
		}
		row->addStretch(1);
		if (shown) {
			l->addLayout(row);
		}
	}

	void fillExisting(QWidget *page)
	{
		struct Ctx {
			std::vector<obs_source_t *> list;
		} ctx;
		obs_enum_sources(
			[](void *param, obs_source_t *src) {
				uint32_t flags = obs_source_get_output_flags(src);
				if ((flags & OBS_SOURCE_VIDEO) && !obs_source_is_group(src)) {
					obs_source_get_ref(src);
					static_cast<Ctx *>(param)->list.push_back(src);
				}
				return true;
			},
			&ctx);
		int col = 0;
		int rowIndex = 0;
		for (obs_source_t *src : ctx.list) {
			auto *b = new PlCard(page, QString(), QString::fromUtf8(obs_source_get_name(src)), QString(),
					     128, 100);
			b->setCheckable(false);
			b->useThumb();
			QPointer<PlCard> target(b);
			pl_snapshot(src, QSize(232, 128), b, [target](const QImage &image) {
				if (target && !image.isNull()) {
					target->setThumb(image);
				}
			});
			obs_weak_source_t *w = obs_source_get_weak_source(src);
			connect(b, &QPushButton::clicked, this, [this, w]() {
				obs_source_t *existing = obs_weak_source_get_source(w);
				if (existing) {
					withScene([existing](obs_source_t *scene) {
						obs_scene_t *s = obs_scene_from_source(scene);
						if (s && existing != scene) {
							obs_scene_add(s, existing);
						}
					});
					obs_source_release(existing);
				}
			});
			connect(b, &QObject::destroyed, [w]() { obs_weak_source_release(w); });
			existingGrid->addWidget(b, rowIndex, col);
			if (++col >= 6) {
				col = 0;
				rowIndex++;
			}
			obs_source_release(src);
		}
		existingTitle->setVisible(!ctx.list.empty());
	}

	void showOthers(QWidget *anchor)
	{
		QMenu menu;
		menu.setStyleSheet(somun_window_style());
		struct Rare {
			const char *title;
			std::vector<const char *> ids;
			bool fit;
		};
		const std::vector<Rare> rare = {{"Janela de um programa", {"window_capture"}, true},
						{"Captura de jogo", {"game_capture"}, true},
						{"Vídeo do VLC", {"vlc_source"}, true},
						{"Cor sólida", {"color_source_v3", "color_source"}, false},
						{"Apresentação de slides", {"slideshow_v2", "slideshow"}, true}};
		std::vector<std::string> listed = {"projeto_live_mirror",
						   "projeto_live_mirror_vertical",
						   "projeto_live_caption",
						   "ffmpeg_source",
						   "image_source",
						   "browser_source",
						   "monitor_capture",
						   "screen_capture",
						   "xshm_input",
						   "text_gdiplus",
						   "text_ft2_source",
						   PL_PHONE_SOURCE_ID,
						   "somun_webcam_source",
						   "dshow_input",
						   "macos-avcapture",
						   "av_capture_input",
						   "v4l2_input",
						   "decklink-input",
						   "ndi_source",
						   "scene",
						   "group"};
		auto addButton = [this, &menu](const QString &title, const std::string &id, bool fit) {
			QAction *b = menu.addAction(title);
			connect(b, &QAction::triggered, this, [this, id, title, fit]() {
				withScene([id, title, fit](obs_source_t *scene) {
					obs_source_t *src = createInScene(scene, id.c_str(), title, nullptr, fit);
					if (src) {
						obs_frontend_open_source_properties(src);
					}
					obs_source_release(src);
				});
			});
		};
		for (const Rare &r : rare) {
			const char *type = firstType(r.ids);
			if (type) {
				addButton(T(r.title), type, r.fit);
				for (const char *id : r.ids) {
					listed.push_back(id);
				}
			}
		}
		/* uma entrada dentro da outra */
		std::vector<obs_weak_source_t *> weaks;
		QMenu *scenesMenu = menu.addMenu(T("Entrada (cena)"));
		obs_frontend_source_list scenes = {};
		obs_frontend_get_scenes(&scenes);
		for (size_t i = 0; i < scenes.sources.num; i++) {
			obs_source_t *sc = scenes.sources.array[i];
			obs_weak_source_t *w = obs_source_get_weak_source(sc);
			weaks.push_back(w);
			QAction *a = scenesMenu->addAction(QString::fromUtf8(obs_source_get_name(sc)));
			connect(a, &QAction::triggered, this, [this, w]() {
				obs_source_t *chosen = obs_weak_source_get_source(w);
				if (chosen) {
					withScene([chosen](obs_source_t *scene) {
						obs_scene_t *sc2 = obs_scene_from_source(scene);
						if (sc2 && chosen != scene) {
							obs_scene_add(sc2, chosen);
						}
					});
					obs_source_release(chosen);
				}
			});
		}
		obs_frontend_source_list_free(&scenes);
		menu.addSeparator();

		/* antigos e o resto (sem os só de som: o som fica no mixer) */
		const char *id = nullptr;
		const char *unversioned = nullptr;
		for (size_t i = 0; obs_enum_input_types2(i, &id, &unversioned); i++) {
			const char *uid = unversioned ? unversioned : id;
			uint32_t flags = obs_get_source_output_flags(id);
			if (!(flags & OBS_SOURCE_VIDEO) || (flags & OBS_SOURCE_CAP_DISABLED)) {
				continue;
			}
			if (std::find(listed.begin(), listed.end(), std::string(uid)) != listed.end()) {
				continue;
			}
			const char *name = obs_source_get_display_name(id);
			if (!name) {
				continue;
			}
			QString title = QString::fromUtf8(name);
			if (flags & OBS_SOURCE_DEPRECATED) {
				title += T(" (antigo)");
			}
			listed.push_back(uid);
			addButton(title, id, true);
		}
		menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
		for (obs_weak_source_t *w : weaks) {
			obs_weak_source_release(w);
		}
	}

	obs_weak_source_t *weak = nullptr;
	QLabel *existingTitle = nullptr;
	QGridLayout *existingGrid = nullptr;
};

} // namespace

void pl_add_source_open(QWidget *parent, obs_source_t *scene)
{
	if (!scene) {
		return;
	}
	auto *dialog = new AddSourceDialog(parent, scene);
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
}

/* ========================================================================= */
/* 3. Assistente da primeira vez                                              */

namespace {

/* Uma tela do OBS mostrando uma fonte (o QR do celular na tela final). */
class SourceView : public QWidget {
public:
	SourceView(QWidget *parent, obs_source_t *source) : QWidget(parent)
	{
		weak = obs_source_get_weak_source(source);
		setAttribute(Qt::WA_PaintOnScreen);
		setAttribute(Qt::WA_StaticContents);
		setAttribute(Qt::WA_NoSystemBackground);
		setAttribute(Qt::WA_OpaquePaintEvent);
		setAttribute(Qt::WA_DontCreateNativeAncestors);
		setAttribute(Qt::WA_NativeWindow);
		setFixedSize(320, 180);
	}
	~SourceView() override
	{
		destroyDisplay();
		obs_weak_source_release(weak);
	}
	QPaintEngine *paintEngine() const override { return nullptr; }

protected:
	void paintEvent(QPaintEvent *) override { createDisplay(); }
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		createDisplay();
	}
	void resizeEvent(QResizeEvent *e) override
	{
		QWidget::resizeEvent(e);
		if (display) {
			QSize s = size() * devicePixelRatioF();
			obs_display_resize(display, (uint32_t)s.width(), (uint32_t)s.height());
		}
	}

private:
	void createDisplay()
	{
		if (display || !windowHandle() || !isVisible()) {
			return;
		}
		QSize s = size() * devicePixelRatioF();
		gs_init_data info = {};
		info.cx = (uint32_t)s.width();
		info.cy = (uint32_t)s.height();
		info.format = GS_BGRA;
		info.zsformat = GS_ZS_NONE;
#ifdef _WIN32
		info.window.hwnd = (void *)windowHandle()->winId();
#elif defined(__APPLE__)
		info.window.view = (id)windowHandle()->winId();
#else
		/* Linux: as miniaturas do live também não desenham fora do Windows e do Mac */
		return;
#endif
		display = obs_display_create(&info, 0x141414);
		if (display) {
			obs_display_add_draw_callback(display, draw, this);
		}
	}
	void destroyDisplay()
	{
		if (display) {
			obs_display_remove_draw_callback(display, draw, this);
			obs_display_destroy(display);
			display = nullptr;
		}
	}
	static void draw(void *data, uint32_t cx, uint32_t cy)
	{
		auto *self = static_cast<SourceView *>(data);
		obs_source_t *src = obs_weak_source_get_source(self->weak);
		if (!src) {
			return;
		}
		uint32_t sw = obs_source_get_width(src);
		uint32_t sh = obs_source_get_height(src);
		if (sw && sh) {
			float scale = std::min((float)cx / (float)sw, (float)cy / (float)sh);
			int w = (int)(sw * scale);
			int h = (int)(sh * scale);
			gs_viewport_push();
			gs_projection_push();
			gs_ortho(0.0f, (float)sw, 0.0f, (float)sh, -100.0f, 100.0f);
			gs_set_viewport(((int)cx - w) / 2, ((int)cy - h) / 2, w, h);
			obs_source_video_render(src);
			gs_projection_pop();
			gs_viewport_pop();
		}
		obs_source_release(src);
	}

	obs_weak_source_t *weak = nullptr;
	obs_display_t *display = nullptr;
};

const char *const SECAO = "somun";
const char *const CHAVE = "assistente_visto";

struct Rede {
	const char *platform;
	const char *name;
	const char *icon;
	const char *where;
	bool changes; /* a chave muda a cada live (TikTok) */
};

const Rede REDES[] = {
	{"youtube", "YouTube", "youtube", "YouTube Studio › Criar › Transmitir ao vivo › Chave da transmissão.", false},
	{"facebook", "Facebook", "facebook", "Ao vivo › ligue \"Usar chave persistente\" e copie a chave.", false},
	{"instagram", "Instagram", "instagram",
	 "instagram.com › Criar › Vídeo ao vivo › \"Gerenciar chave persistente\".", false},
	{"tiktok", "TikTok", "tiktok", "A chave do TikTok muda a cada live: cole no dia do culto.", true},
};

QString mascarar(const QString &key)
{
	if (key.isEmpty()) {
		return QString();
	}
	return T("•••• ") + key.right(4);
}

class Assistente : public QDialog {
public:
	explicit Assistente(QWidget *parent) : QDialog(parent)
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(T("Primeira vez"));
		setStyleSheet(somun_window_style());
		resize(760, 560);

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(24, 18, 24, 18);
		outer->setSpacing(12);

		auto *top = new QHBoxLayout();
		top->addWidget(somun_brand_label(this, T("live"), 20));
		top->addStretch(1);
		dots = new QLabel(this);
		dots->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		top->addWidget(dots);
		outer->addLayout(top);

		pages = new QStackedWidget(this);
		outer->addWidget(pages, 1);
		pages->addWidget(pageCameras());
		pages->addWidget(pageSom());
		pages->addWidget(pageDestinos());
		pages->addWidget(pageChaves());
		pages->addWidget(pageTela());
		pages->addWidget(fim = new QWidget(this));

		auto *foot = new QHBoxLayout();
		pular = new QPushButton(T("Pular — montar sozinho"), this);
		pular->setFlat(true);
		pular->setStyleSheet(
			QStringLiteral("QPushButton { border: none; color: #A8A8A8; background: transparent; }"
				       "QPushButton:hover { color: #F2F2F2; }"));
		foot->addWidget(pular);
		foot->addStretch(1);
		voltar = new QPushButton(T("Voltar"), this);
		proximo = new QPushButton(T("Próximo"), this);
		somun_make_primary(proximo);
		foot->addWidget(voltar);
		foot->addWidget(proximo);
		outer->addLayout(foot);

		connect(pular, &QPushButton::clicked, this, [this]() {
			if (pages->currentIndex() == 0) {
				/* montar sozinho: um celular e a Projeção */
				cams[0]->setChecked(true);
				nCelulares = 1;
				tela = 0;
			}
			montar();
		});
		connect(voltar, &QPushButton::clicked, this, [this]() { ir(anterior(pages->currentIndex())); });
		connect(proximo, &QPushButton::clicked, this, [this]() {
			int i = pages->currentIndex();
			if (i == 4) {
				montar();
			} else {
				ir(seguinte(i));
			}
		});
		ir(0);
	}

private:
	/* ---------- páginas ---------- */
	QLabel *pergunta(QWidget *parent, const QString &text)
	{
		auto *l = new QLabel(text, parent);
		l->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600; color: #F2F2F2;"));
		return l;
	}

	QWidget *pageCameras()
	{
		auto *w = new QWidget(this);
		auto *l = new QVBoxLayout(w);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(14);
		l->addWidget(pergunta(w, T("Quais câmeras você tem?")));
		auto *row = new QHBoxLayout();
		row->setSpacing(10);
		const char *icons[] = {"celular", "webcam", "mesa", "virtual"};
		const char *titles[] = {"Celular", "Webcam ou placa", "Mesa de corte", "Virtual"};
		const char *descs[] = {"aponte para o QR", "ligada no computador", "o que sai da sua mesa",
				       "vem de outro programa"};
		for (int i = 0; i < 4; i++) {
			cams[i] = card(w, T(icons[i]), T(titles[i]), T(descs[i]), 160);
			row->addWidget(cams[i]);
		}
		row->addStretch(1);
		l->addLayout(row);
		/* 27/12 (ela): ( − ) 2 ( + ) no lugar da caixinha com setinhas */
		auto *qty = new QHBoxLayout();
		qty->setSpacing(12);
		qty->addWidget(new QLabel(T("Quantos celulares?"), w));
		auto roundButton = [w](const QString &text) {
			auto *b = new QToolButton(w);
			b->setText(text);
			b->setFixedSize(34, 34);
			b->setCursor(Qt::PointingHandCursor);
			b->setStyleSheet(QStringLiteral(
				"QToolButton { background: #232323; color: #F2F2F2; border: 1px solid #3A3A3A;"
				" border-radius: 17px; font-size: 18px; padding: 0; }"
				"QToolButton:hover { border-color: #8C8C8C; }"
				"QToolButton:disabled { color: #3A3A3A; }"));
			return b;
		};
		QToolButton *menos = roundButton(T("−"));
		celularesLabel = new QLabel(w);
		celularesLabel->setFixedWidth(28);
		celularesLabel->setAlignment(Qt::AlignCenter);
		celularesLabel->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600; color: #F2F2F2;"));
		QToolButton *mais = roundButton(T("+"));
		qty->addWidget(menos);
		qty->addWidget(celularesLabel);
		qty->addWidget(mais);
		qty->addStretch(1);
		auto atualizar = [this, menos, mais]() {
			celularesLabel->setText(QString::number(nCelulares));
			menos->setEnabled(nCelulares > 1);
			mais->setEnabled(nCelulares < 8);
		};
		connect(menos, &QToolButton::clicked, this, [this, atualizar]() {
			nCelulares = std::max(1, nCelulares - 1);
			atualizar();
		});
		connect(mais, &QToolButton::clicked, this, [this, atualizar]() {
			nCelulares = std::min(8, nCelulares + 1);
			atualizar();
		});
		atualizar();
		auto *qtyBox = new QWidget(w);
		qtyBox->setLayout(qty);
		qtyBox->setVisible(false);
		l->addWidget(qtyBox);
		connect(cams[0], &QPushButton::toggled, qtyBox, &QWidget::setVisible);
		l->addStretch(1);
		return w;
	}

	QWidget *pageSom()
	{
		auto *w = new QWidget(this);
		auto *l = new QVBoxLayout(w);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(14);
		l->addWidget(pergunta(w, T("De onde vem o som?")));
		auto *row = new QHBoxLayout();
		row->setSpacing(10);
		auto *group = new QButtonGroup(w);
		const char *icons[] = {"som", "placa", "microfone", "par"};
		const char *titles[] = {"Mesa com USB", "Placa de áudio", "Microfone do PC", "Recebo pronto"};
		for (int i = 0; i < 4; i++) {
			som[i] = card(w, T(icons[i]), T(titles[i]), QString(), 150);
			group->addButton(som[i], i);
			row->addWidget(som[i]);
		}
		row->addStretch(1);
		l->addLayout(row);
		/* 27/12: a placa de verdade primeiro (ASIO4ALL e parecidos por último) e, com mais de uma, escolher */
		auto *achada = new QHBoxLayout();
		achada->setSpacing(10);
		mesaAchada = new QLabel(w);
		mesaAchada->setStyleSheet(QStringLiteral("color: #A8A8A8;"));
		achada->addWidget(mesaAchada);
		placaEscolha = new QComboBox(w);
		placaEscolha->setMinimumWidth(260);
		achada->addWidget(placaEscolha);
		achada->addStretch(1);
		l->addLayout(achada);
		escolherCanais = new QCheckBox(T("Escolher canais"), w);
		escolherCanais->setChecked(true);
		l->addWidget(escolherCanais);
		mesaAchada->setVisible(false);
		placaEscolha->setVisible(false);
		escolherCanais->setVisible(false);
		connect(placaEscolha, &QComboBox::currentTextChanged, this, [this](const QString &t) { placa = t; });
		connect(group, &QButtonGroup::idClicked, this, [this](int id) {
			placa.clear();
			bool usb = id == 0 || id == 1;
			QStringList proprias;
			QStringList genericas;
			for (size_t i = 0; usb && i < pl_som_placas_total(); i++) {
				char nome[256] = {0};
				if (pl_som_placa_nome(i, nome, sizeof(nome))) {
					QString n = QString::fromUtf8(nome);
					QString low = n.toLower();
					bool generica = low.contains("asio4all") || low.contains("flexasio") ||
							low.contains("generic low latency") ||
							low.contains("asio link");
					(generica ? genericas : proprias) << n;
				}
			}
			QStringList todas = proprias + genericas;
			{
				QSignalBlocker block(placaEscolha);
				placaEscolha->clear();
				placaEscolha->addItems(todas);
			}
			if (!todas.isEmpty()) {
				placa = todas.first();
			}
			mesaAchada->setVisible(usb);
			placaEscolha->setVisible(usb && todas.size() > 1);
			if (todas.isEmpty()) {
				mesaAchada->setText(T("Nenhuma mesa ou placa encontrada. Ligue o cabo USB."));
			} else if (todas.size() == 1) {
				mesaAchada->setText((id == 0 ? T("Mesa: ") : T("Placa: ")) + placa);
			} else {
				mesaAchada->setText(id == 0 ? T("Mesa:") : T("Placa:"));
			}
			escolherCanais->setVisible(usb && !placa.isEmpty());
		});
		l->addStretch(1);
		return w;
	}

	QWidget *pageDestinos()
	{
		auto *w = new QWidget(this);
		auto *l = new QVBoxLayout(w);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(14);
		l->addWidget(pergunta(w, T("Para onde transmite?")));
		auto *row = new QHBoxLayout();
		row->setSpacing(10);
		for (int i = 0; i < 4; i++) {
			redes[i] = card(w, T(REDES[i].icon), T(REDES[i].name), i < 2 ? T("horizontal") : T("vertical"),
					140);
			row->addWidget(redes[i]);
			connect(redes[i], &QPushButton::toggled, this, [this](bool on) {
				if (on) {
					soGravar->setChecked(false);
				}
			});
		}
		row->addStretch(1);
		l->addLayout(row);
		soGravar = new QCheckBox(T("Só gravar, sem transmitir"), w);
		connect(soGravar, &QCheckBox::toggled, this, [this](bool on) {
			if (on) {
				for (auto *r : redes) {
					r->setChecked(false);
				}
			}
		});
		l->addWidget(soGravar);
		l->addStretch(1);
		return w;
	}

	QWidget *pageChaves()
	{
		auto *w = new QWidget(this);
		auto *l = new QVBoxLayout(w);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(10);
		l->addWidget(pergunta(w, T("Cole as chaves")));
		for (int i = 0; i < 4; i++) {
			auto *box = new QFrame(w);
			box->setStyleSheet(QStringLiteral(
				"QFrame { background: #1C1C1C; border: 1px solid #2A2A2A; border-radius: 8px; }"
				"QLabel { border: none; background: transparent; }"));
			auto *bl = new QVBoxLayout(box);
			bl->setContentsMargins(12, 10, 12, 10);
			bl->setSpacing(6);
			auto *head = new QHBoxLayout();
			auto *ic = new QLabel(box);
			ic->setPixmap(drawKind(T(REDES[i].icon), 20));
			head->addWidget(ic);
			head->addWidget(new QLabel(T(REDES[i].name), box), 1);
			auto *onde = new QPushButton(T("Onde acho a chave?"), box);
			onde->setFlat(true);
			onde->setStyleSheet(
				QStringLiteral("QPushButton { border: none; color: #A8A8A8; background: transparent; }"
					       "QPushButton:hover { color: #F2F2F2; }"));
			head->addWidget(onde);
			bl->addLayout(head);
			auto *field = new QHBoxLayout();
			chaves[i] = new QLineEdit(box);
			chaves[i]->setEchoMode(QLineEdit::Password);
			chaves[i]->setPlaceholderText(REDES[i].changes
							      ? T("Colar chave (opcional: cole no dia do culto)")
							      : T("Colar chave"));
			field->addWidget(chaves[i], 1);
			auto *depois = new QCheckBox(T("colar depois"), box);
			field->addWidget(depois);
			bl->addLayout(field);
			auto *dica = new QLabel(T(REDES[i].where), box);
			dica->setWordWrap(true);
			dica->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px;"));
			dica->setVisible(REDES[i].changes);
			bl->addWidget(dica);
			connect(onde, &QPushButton::clicked, dica, [dica]() { dica->setVisible(!dica->isVisible()); });
			connect(depois, &QCheckBox::toggled, chaves[i], [this, i](bool on) {
				chaves[i]->setEnabled(!on);
				if (on) {
					chaves[i]->clear();
				}
			});
			chaveBox[i] = box;
			l->addWidget(box);
		}
		l->addStretch(1);
		return w;
	}

	QWidget *pageTela()
	{
		auto *w = new QWidget(this);
		auto *l = new QVBoxLayout(w);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(14);
		l->addWidget(pergunta(w, T("O somun tela está neste computador?")));
		auto *row = new QHBoxLayout();
		row->setSpacing(10);
		auto *group = new QButtonGroup(w);
		const char *icons[] = {"computador", "rede", "nao"};
		const char *titles[] = {"Neste computador", "Em outro computador", "Não uso"};
		const char *descs[] = {"conecta sozinho", "pela rede", ""};
		for (int i = 0; i < 3; i++) {
			telas[i] = card(w, T(icons[i]), T(titles[i]), T(descs[i]), 170);
			group->addButton(telas[i], i);
			row->addWidget(telas[i]);
		}
		telas[0]->setChecked(true);
		connect(group, &QButtonGroup::idClicked, this, [this](int id) { tela = id; });
		row->addStretch(1);
		l->addLayout(row);
		l->addStretch(1);
		return w;
	}

	/* ---------- navegação ---------- */
	bool temRede() const
	{
		for (auto *r : redes) {
			if (r->isChecked()) {
				return true;
			}
		}
		return false;
	}
	int seguinte(int i) const
	{
		if (i == 2 && !temRede()) {
			return 4;
		}
		return i + 1;
	}
	int anterior(int i) const
	{
		if (i == 4 && !temRede()) {
			return 2;
		}
		return std::max(0, i - 1);
	}
	void ir(int i)
	{
		pages->setCurrentIndex(i);
		if (i == 3) {
			for (int k = 0; k < 4; k++) {
				chaveBox[k]->setVisible(redes[k]->isChecked());
			}
		}
		bool final = i == 5;
		voltar->setVisible(i > 0 && !final);
		pular->setVisible(!final);
		proximo->setVisible(!final);
		proximo->setText(i == 4 ? T("Montar") : T("Próximo"));
		int passo = i <= 1 ? i + 1 : (i <= 3 ? 3 : 4);
		dots->setText(final ? QString() : QString("%1 de 4").arg(passo));
	}

	/* ---------- montar ---------- */
	obs_source_t *novaEntrada(const QString &base)
	{
		QString name = uniqueName(base);
		obs_scene_t *scene = obs_scene_create(name.toUtf8().constData());
		return scene ? obs_scene_get_source(scene) : nullptr; /* referência do obs_scene_create */
	}

	void montar()
	{
		QStringList feito;
		obs_source_t *primeiroCelular = nullptr;
		int n = 1;
		auto camera = [&](const QString &kind) {
			obs_source_t *entry = novaEntrada(T("Câmera %1").arg(n++));
			if (!entry) {
				return;
			}
			if (kind == "celular") {
				obs_source_t *src =
					createInScene(entry, PL_PHONE_SOURCE_ID, T("Celular"), nullptr, true);
				if (src && !primeiroCelular) {
					primeiroCelular = src;
					obs_source_get_ref(src);
				}
				obs_source_release(src);
			} else {
				std::vector<Device> all = videoDevices();
				std::vector<Device> list;
				for (auto &d : all) {
					bool virt = isVirtualName(d.name);
					if ((kind == "virtual") == virt && !usados.contains(d.value)) {
						list.push_back(d);
					}
				}
				if (kind == "mesa") {
					std::stable_sort(
						list.begin(), list.end(), [](const Device &a, const Device &b) {
							return isSwitcherName(a.name) && !isSwitcherName(b.name);
						});
				}
				obs_source_t *src = nullptr;
				if (!list.empty()) {
					usados << list[0].value;
					src = createFromDevice(entry, list[0],
							       kind == "mesa" ? T("Mesa de corte") : T("Câmera"));
				} else if (kind == "virtual" && typeExists("ndi_source")) {
					src = createInScene(entry, "ndi_source", T("Virtual"), nullptr, true);
				} else if (const char *type = platformVideoType()) {
					src = createInScene(entry, type, T("Câmera"), nullptr, true);
				}
				obs_source_release(src);
			}
			feito << QString::fromUtf8(obs_source_get_name(entry));
			obs_source_release(entry);
		};
		if (cams[0]->isChecked()) {
			for (int i = 0; i < nCelulares; i++) {
				camera(T("celular"));
			}
		}
		if (cams[1]->isChecked()) {
			camera(T("webcam"));
		}
		if (cams[2]->isChecked()) {
			camera(T("mesa"));
		}
		if (cams[3]->isChecked()) {
			camera(T("virtual"));
		}

		/* somun tela */
		if (tela == 0 || tela == 1) {
			obs_source_t *existing = obs_get_source_by_name("Projeção");
			if (existing) {
				obs_source_release(existing);
			} else if (obs_source_t *entry = novaEntrada(T("Projeção"))) {
				obs_source_t *src =
					createInScene(entry, "projeto_live_mirror", T("Telão"), nullptr, true);
				obs_source_release(src);
				obs_source_release(entry);
			}
			feito << (tela == 0 ? T("Projeção (somun tela neste computador)")
					    : T("Projeção (somun tela pela rede)"));
		}

		/* som */
		QString somFeito;
		int somId = -1;
		for (int i = 0; i < 4; i++) {
			if (som[i]->isChecked()) {
				somId = i;
			}
		}
		bool abrirCanais = false;
		if ((somId == 0 || somId == 1) && !placa.isEmpty()) {
			int canais = pl_som_placa_ligar(placa.toUtf8().constData());
			somFeito = (somId == 0 ? T("Mesa: ") : T("Placa: ")) + placa;
			(void)canais;
			abrirCanais = escolherCanais->isChecked();
		} else if (somId == 2 || somId == 3) {
			somFeito = porMicrofone(somId == 2 ? T("Microfone") : T("Som da mesa"));
		}
		if (!somFeito.isEmpty()) {
			feito << T("Canais: ") + somFeito;
		}

		/* destinos */
		QStringList semChave;
		QStringList destinos;
		guardarDestinos(destinos, semChave);
		if (soGravar->isChecked()) {
			feito << T("Só gravar");
		}
		for (const QString &d : destinos) {
			feito << d;
		}

		obs_frontend_save();
		mostrarFim(feito, semChave, primeiroCelular, abrirCanais);
		obs_source_release(primeiroCelular);
	}

	QString porMicrofone(const QString &nome)
	{
#ifdef _WIN32
		const char *id = "wasapi_input_capture";
#elif defined(__APPLE__)
		const char *id = "coreaudio_input_capture";
#else
		const char *id = "pulse_input_capture";
#endif
		for (int canal = 3; canal <= 6; canal++) {
			obs_source_t *f = obs_get_output_source(canal);
			if (f) {
				obs_source_release(f);
				continue;
			}
			obs_data_t *s = obs_data_create();
			obs_data_set_string(s, "device_id", "default");
			QString name = uniqueName(nome);
			obs_source_t *nova = obs_source_create(id, name.toUtf8().constData(), s, nullptr);
			obs_data_release(s);
			if (nova) {
				pl_som_tipo_set(nova, "microfone");
				obs_set_output_source(canal, nova);
				obs_source_release(nova);
				return name;
			}
			break;
		}
		return QString();
	}

	void guardarDestinos(QStringList &feito, QStringList &semChave)
	{
		size_t count = pl_multistream_count();
		std::vector<pl_dest_info> infos(count);
		for (size_t i = 0; i < count; i++) {
			pl_multistream_get(i, &infos[i]);
		}
		bool mudou = false;
		QString hoje = QDate::currentDate().toString(Qt::ISODate);
		for (int k = 0; k < 4; k++) {
			if (!redes[k]->isChecked()) {
				continue;
			}
			const Rede &r = REDES[k];
			pl_dest_info *info = nullptr;
			for (auto &d : infos) {
				if (strcmp(d.platform, r.platform) == 0) {
					info = &d;
					break;
				}
			}
			if (!info) {
				infos.emplace_back();
				info = &infos.back();
				memset(info, 0, sizeof(*info));
				snprintf(info->id, sizeof(info->id), "somun-%s-%lld", r.platform,
					 (long long)QDateTime::currentMSecsSinceEpoch());
				snprintf(info->name, sizeof(info->name), "%s", r.name);
				snprintf(info->platform, sizeof(info->platform), "%s", r.platform);
				const char *server = pl_multistream_default_server(r.platform);
				snprintf(info->server, sizeof(info->server), "%s", server ? server : "");
				info->vertical = pl_multistream_platform_vertical(r.platform);
			}
			info->enabled = true;
			QString key = chaves[k]->text().trimmed();
			if (!key.isEmpty()) {
				snprintf(info->key, sizeof(info->key), "%s", key.toUtf8().constData());
				snprintf(info->key_date, sizeof(info->key_date), "%s", hoje.toUtf8().constData());
				info->key_fixed = !r.changes;
				feito << T(r.name) + T(" · chave ") + mascarar(key);
			} else if (!info->key[0]) {
				semChave << T(r.name);
				feito << T(r.name) + T(" · sem chave");
			} else {
				feito << T(r.name) + T(" · chave ") + mascarar(QString::fromUtf8(info->key));
			}
			mudou = true;
		}
		if (mudou) {
			pl_multistream_set_all(infos.data(), infos.size());
		}
	}

	void mostrarFim(const QStringList &feito, const QStringList &semChave, obs_source_t *celular, bool abrirCanais)
	{
		config_t *app = obs_frontend_get_app_config();
		if (app) {
			config_set_bool(app, SECAO, CHAVE, true);
			config_save_safe(app, "tmp", nullptr);
		}
		auto *l = new QVBoxLayout(fim);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(10);
		l->addWidget(pergunta(fim, T("Pronto, a mesa está montada")));
		auto *row = new QHBoxLayout();
		row->setSpacing(20);
		auto *lista = new QLabel(fim);
		QString texto;
		for (const QString &f : feito) {
			texto += T("•  ") + f + T("\n");
		}
		lista->setText(texto.isEmpty() ? T("Nada novo. Monte as entradas quando quiser.") : texto);
		lista->setStyleSheet(QStringLiteral("color: #A8A8A8; line-height: 150%;"));
		lista->setAlignment(Qt::AlignTop | Qt::AlignLeft);
		row->addWidget(lista, 1);
		if (celular) {
			auto *qrBox = new QVBoxLayout();
			auto *qrTitle = new QLabel(T("Conecte a Câmera 1"), fim);
			qrTitle->setStyleSheet(QStringLiteral("color: #F2F2F2; font-weight: 600;"));
			qrBox->addWidget(qrTitle);
			qrBox->addWidget(new SourceView(fim, celular));
			qrBox->addStretch(1);
			row->addLayout(qrBox);
		}
		l->addLayout(row, 1);
		auto *botoes = new QHBoxLayout();
		botoes->addStretch(1);
		if (!semChave.isEmpty()) {
			auto *colar = new QPushButton(T("Colar chaves"), fim);
			QPointer<QWidget> dono(parentWidget());
			connect(colar, &QPushButton::clicked, this,
				[this, dono]() { pl_destinations_window_open(dono ? dono.data() : this); });
			botoes->addWidget(colar);
		}
		auto *abrir = new QPushButton(T("Abrir a mesa"), fim);
		somun_make_primary(abrir);
		QPointer<QWidget> dono(parentWidget());
		connect(abrir, &QPushButton::clicked, this, [this, dono, abrirCanais]() {
			close();
			if (abrirCanais && dono) {
				pl_janela_som_open(dono);
			}
		});
		botoes->addWidget(abrir);
		l->addLayout(botoes);
		ir(5);
	}

	QStackedWidget *pages = nullptr;
	QWidget *fim = nullptr;
	QLabel *dots = nullptr;
	QPushButton *pular = nullptr;
	QPushButton *voltar = nullptr;
	QPushButton *proximo = nullptr;
	QAbstractButton *cams[4] = {};
	int nCelulares = 2;
	QLabel *celularesLabel = nullptr;
	QAbstractButton *som[4] = {};
	QLabel *mesaAchada = nullptr;
	QComboBox *placaEscolha = nullptr;
	QCheckBox *escolherCanais = nullptr;
	QString placa;
	QAbstractButton *redes[4] = {};
	QCheckBox *soGravar = nullptr;
	QLineEdit *chaves[4] = {};
	QFrame *chaveBox[4] = {};
	QAbstractButton *telas[3] = {};
	int tela = 0;
	QStringList usados;
};

} // namespace

void pl_assistente_open(QWidget *parent)
{
	auto *a = new Assistente(parent ? parent : static_cast<QWidget *>(obs_frontend_get_main_window()));
	a->show();
	a->raise();
	a->activateWindow();
}

/* Chamado pela abertura (primeira vez), depois da apresentação das janelas. */
extern "C" void pl_assistente_primeira_vez(QWidget *parent)
{
	config_t *app = obs_frontend_get_app_config();
	if (!app || config_get_bool(app, SECAO, CHAVE)) {
		return;
	}
	pl_assistente_open(parent);
}
