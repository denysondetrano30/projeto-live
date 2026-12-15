/*
 * somun live: a cor da câmera do celular pelo navegador ("Celular sem app").
 *
 * (14/12, pedido 09) O modo Cor saiu: a cor das câmeras é do operador (no app cam.). Só o Celular sem
 * app ganha, nas propriedades da própria fonte, dois faders com palavras: frio/quente e escuro/claro,
 * com o valor do lado e dois cliques voltando ao zero. Os valores ficam nas configurações da fonte
 * ("somun_cor", "somun_luz") e quem pinta é um filtro próprio na fonte ("somun cor").
 *
 * Projetos antigos: o filtro "somun cor" que o modo Cor deixou em webcams e celulares sai ao abrir.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "color-mode.h"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <graphics/vec3.h>

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QString>
#include <QWidget>

#include <cmath>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

#include "somun-style.h"

namespace {

const char *const FILTER_ID = "somun_cor_filter";
const char *const FILTER_NAME = "somun cor";
const char *const WEBCAM_ID = "somun_webcam_source";

/* A temperatura neutra e quanto o fader anda (em oitavas de Kelvin, de -100 a +100). */
const double NEUTRAL_KELVIN = 5600.0;
const double KELVIN_SPAN = 0.8;

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* ------------------------------------------------------------------------- */
/* O filtro                                                                   */

const char *const EFFECT = R"(
uniform float4x4 ViewProj;
uniform texture2d image;
uniform float3 gain;

sampler_state textureSampler {
	Filter = Linear;
	AddressU = Clamp;
	AddressV = Clamp;
};

struct VertData {
	float4 pos : POSITION;
	float2 uv : TEXCOORD0;
};

VertData VSDefault(VertData v_in)
{
	VertData v_out;
	v_out.pos = mul(float4(v_in.pos.xyz, 1.0), ViewProj);
	v_out.uv = v_in.uv;
	return v_out;
}

float4 PSCor(VertData v_in) : TARGET
{
	float4 color = image.Sample(textureSampler, v_in.uv);
	float3 light = pow(saturate(color.rgb), float3(2.2, 2.2, 2.2)) * gain;
	color.rgb = pow(saturate(light), float3(0.4545, 0.4545, 0.4545));
	return color;
}

technique Draw
{
	pass
	{
		vertex_shader = VSDefault(v_in);
		pixel_shader = PSCor(v_in);
	}
}
)";

struct CorFilter {
	obs_source_t *context = nullptr;
	gs_effect_t *effect = nullptr;
	gs_eparam_t *gainParam = nullptr;
	struct vec3 gain = {};
	bool neutral = true;
};

const char *filterName(void *)
{
	return FILTER_NAME;
}

void filterUpdate(void *data, obs_data_t *settings)
{
	auto *filter = static_cast<CorFilter *>(data);
	int cor = (int)obs_data_get_int(settings, "cor");
	int luz = (int)obs_data_get_int(settings, "luz");
	double octaves = cor / 100.0 * KELVIN_SPAN;
	double base = std::pow(2.0, luz / 100.0);
	vec3_set(&filter->gain, (float)(base * std::pow(2.0, octaves * 0.5)), (float)base,
		 (float)(base * std::pow(2.0, -octaves * 0.5)));
	filter->neutral = cor == 0 && luz == 0;
}

void *filterCreate(obs_data_t *settings, obs_source_t *source)
{
	auto *filter = new CorFilter();
	filter->context = source;
	obs_enter_graphics();
	char *errors = nullptr;
	filter->effect = gs_effect_create(EFFECT, "somun-cor.effect", &errors);
	if (filter->effect) {
		filter->gainParam = gs_effect_get_param_by_name(filter->effect, "gain");
	} else {
		blog(LOG_WARNING, "[projeto-live] filtro de cor: %s", errors ? errors : "erro no efeito");
	}
	bfree(errors);
	obs_leave_graphics();
	filterUpdate(filter, settings);
	return filter;
}

void filterDestroy(void *data)
{
	auto *filter = static_cast<CorFilter *>(data);
	obs_enter_graphics();
	gs_effect_destroy(filter->effect);
	obs_leave_graphics();
	delete filter;
}

void filterRender(void *data, gs_effect_t *)
{
	auto *filter = static_cast<CorFilter *>(data);
	if (!filter->effect || filter->neutral) {
		obs_source_skip_video_filter(filter->context);
		return;
	}
	if (!obs_source_process_filter_begin(filter->context, GS_RGBA, OBS_ALLOW_DIRECT_RENDERING)) {
		return;
	}
	gs_effect_set_vec3(filter->gainParam, &filter->gain);
	obs_source_process_filter_end(filter->context, filter->effect, 0, 0);
}

/* ------------------------------------------------------------------------- */
/* Projetos antigos e o Celular sem app                                       */

bool isWebcam(obs_source_t *source)
{
	const char *id = obs_source_get_unversioned_id(source);
	return id && strcmp(id, WEBCAM_ID) == 0;
}

/* Ao abrir um projeto: tira o filtro do modo Cor de tudo que não é Celular sem app, e no Celular sem app
 * deixa o filtro igual ao que está nas propriedades (o que o modo Cor tinha posto lá volta ao zero).
 * Primeiro junta a lista, depois mexe (tirar filtro dentro da contagem das fontes trava o programa). */
bool collectOne(void *param, obs_source_t *source)
{
	auto *list = static_cast<std::vector<obs_source_t *> *>(param);
	if (isWebcam(source)) {
		list->push_back(obs_source_get_ref(source));
		return true;
	}
	obs_source_t *filter = obs_source_get_filter_by_name(source, FILTER_NAME);
	if (filter) {
		obs_source_release(filter);
		list->push_back(obs_source_get_ref(source));
	}
	return true;
}

void syncAll()
{
	std::vector<obs_source_t *> list;
	obs_enum_sources(collectOne, &list);
	for (obs_source_t *source : list) {
		if (!source) {
			continue;
		}
		if (isWebcam(source)) {
			obs_data_t *settings = obs_source_get_settings(source);
			pl_cor_apply(source, (int)obs_data_get_int(settings, "somun_cor"),
				     (int)obs_data_get_int(settings, "somun_luz"));
			obs_data_release(settings);
		} else if (obs_source_t *filter = obs_source_get_filter_by_name(source, FILTER_NAME)) {
			obs_source_filter_remove(source, filter);
			obs_source_release(filter);
		}
		obs_source_release(source);
	}
}

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING || event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED) {
		syncAll();
	}
}

/* ------------------------------------------------------------------------- */
/* O fader com palavras                                                       */

/* Fader que volta ao zero com dois cliques. */
class ZeroSlider : public QSlider {
public:
	explicit ZeroSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent) { setFocusPolicy(Qt::NoFocus); }

	std::function<void()> reset;

protected:
	void mouseDoubleClickEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton && reset) {
			reset();
			event->accept();
			return;
		}
		QSlider::mouseDoubleClickEvent(event);
	}
};

/* palavra | fader | palavra | valor */
class WordFader : public QWidget {
public:
	WordFader(QWidget *parent, const QString &left, const QString &right, int minimum, int maximum,
		  std::function<QString(int)> format)
		: QWidget(parent),
		  format(std::move(format))
	{
		auto *row = new QHBoxLayout(this);
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(6);
		auto *leftLabel = new QLabel(left, this);
		auto *rightLabel = new QLabel(right, this);
		for (QLabel *label : {leftLabel, rightLabel}) {
			label->setStyleSheet(QString("color: %1;").arg(SOMUN_GRAY2));
		}
		leftLabel->setMinimumWidth(44);
		rightLabel->setMinimumWidth(44);
		row->addWidget(leftLabel);
		slider = new ZeroSlider(this);
		slider->setRange(minimum, maximum);
		slider->setToolTip(msg("Color.ZeroHint"));
		row->addWidget(slider, 1);
		row->addWidget(rightLabel);
		value = new QLabel(this);
		value->setMinimumWidth(62);
		value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		row->addWidget(value);
		slider->reset = [this]() {
			slider->setValue(0);
		};
		connect(slider, &QSlider::valueChanged, this, [this](int current) {
			value->setText(this->format(current));
			if (changed) {
				changed(current);
			}
		});
		value->setText(this->format(0));
	}

	void setQuietly(int current)
	{
		if (slider->isSliderDown() || slider->value() == current) {
			return;
		}
		QSignalBlocker block(slider);
		slider->setValue(current);
		value->setText(format(current));
	}

	std::function<void(int)> changed;

private:
	std::function<QString(int)> format;
	ZeroSlider *slider = nullptr;
	QLabel *value = nullptr;
};

QString kelvinText(int value)
{
	double kelvin = NEUTRAL_KELVIN * std::pow(2.0, value / 100.0 * KELVIN_SPAN);
	return QString("%1 K").arg((int)(std::lround(kelvin / 100.0) * 100));
}

QString lightText(int value)
{
	QString text = QString::number(std::abs(value) / 100.0, 'f', 1).replace('.', ',');
	if (value > 0) {
		return "+" + text;
	}
	return value < 0 ? QString::fromUtf8("−") + text : text;
}

} // namespace

void pl_color_mode_load(void)
{
	struct obs_source_info info = {};
	info.id = FILTER_ID;
	info.type = OBS_SOURCE_TYPE_FILTER;
	/* Não aparece na lista de "adicionar filtro": quem cuida dele são as propriedades do Celular sem app. */
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CAP_OBSOLETE;
	info.get_name = filterName;
	info.create = filterCreate;
	info.destroy = filterDestroy;
	info.update = filterUpdate;
	info.video_render = filterRender;
	obs_register_source(&info);
	obs_frontend_add_event_callback(frontendEvent, nullptr);
}

void pl_cor_apply(obs_source_t *source, int cor, int luz)
{
	if (!source) {
		return;
	}
	obs_source_t *filter = obs_source_get_filter_by_name(source, FILTER_NAME);
	if (cor == 0 && luz == 0) {
		/* Zerado: sem filtro nenhum. */
		if (filter) {
			obs_source_filter_remove(source, filter);
			obs_source_release(filter);
		}
		return;
	}
	if (!filter) {
		filter = obs_source_create_private(FILTER_ID, FILTER_NAME, nullptr);
		if (!filter) {
			return;
		}
		obs_source_filter_add(source, filter);
	}
	obs_data_t *settings = obs_data_create();
	obs_data_set_int(settings, "cor", cor);
	obs_data_set_int(settings, "luz", luz);
	obs_data_set_int(settings, "referencia", 0);
	obs_source_update(filter, settings);
	obs_data_release(settings);
	obs_source_release(filter);
}

QWidget *pl_cor_fader_create(QWidget *parent, bool light, int value, std::function<void(int)> changed)
{
	auto *fader = light ? new WordFader(parent, msg("Color.Dark"), msg("Color.Bright"), -PL_COR_LUZ_MAX,
					    PL_COR_LUZ_MAX, lightText)
			    : new WordFader(parent, msg("Color.Cold"), msg("Color.Warm"), -100, 100, kelvinText);
	fader->setQuietly(value);
	fader->changed = std::move(changed);
	return fader;
}
