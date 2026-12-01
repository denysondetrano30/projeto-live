/*
 * somun live (01/12): Stream Deck e Companion.
 *
 * Os dois falam com o live pelo obs-websocket. O "Iniciar/Parar transmissão" e o "Gravar/Pausar"
 * deles ligavam a transmissão e a gravação antigas; agora o obs-websocket (SomunPonte.h) pergunta e
 * pede por estes procedimentos, e tudo vira o clique nos nossos botões (decisões dela, 01/12):
 *  - o botão Transmitir normal deles liga a nossa lista de destinos;
 *  - parar pergunta na tela, igual ao nosso botão;
 *  - Gravar e Pausar usam a nossa gravação (respeita horizontal/vertical).
 * A luz do botão deles acende pelos sinais "somun_stream_state" / "somun_record_state".
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "stream-deck.h"
#include "multistream.h"
#include "studio-window.h"
#include "vertical-record.h"

#include <obs-module.h>
#include <callback/calldata.h>
#include <callback/proc.h>
#include <callback/signal.h>

#include <QApplication>
#include <QPointer>
#include <QTimer>

#include <string>

namespace {

bool ligado = false;
QPointer<QTimer> vigia;
bool estavaNoAr = false;
bool estavaGravandoSo = false;
bool estavaPausadoSo = false;

void streamStatus(void *, calldata_t *cd)
{
	bool noAr = ligado && pl_multistream_active();
	calldata_set_bool(cd, "active", noAr);
	calldata_set_bool(cd, "paused", false);
	calldata_set_int(cd, "duration_ms", noAr ? (long long)pl_multistream_seconds() * 1000 : 0);
}

void recordStatus(void *, calldata_t *cd)
{
	calldata_set_bool(cd, "active", ligado && pl_record_active());
	calldata_set_bool(cd, "paused", ligado && pl_record_paused());
	calldata_set_int(cd, "duration_ms", 0);
}

/* O pedido chega na linha do obs-websocket; o clique acontece na linha da tela. */
void naTela(calldata_t *cd, void (*fazer)(const char *))
{
	const char *acao = calldata_string(cd, "action");
	std::string copia = acao ? acao : "toggle";
	if (!ligado || !qApp) {
		return;
	}
	QMetaObject::invokeMethod(
		qApp,
		[copia, fazer]() {
			if (ligado) {
				fazer(copia.c_str());
			}
		},
		Qt::QueuedConnection);
}

void streamRequest(void *, calldata_t *cd)
{
	naTela(cd, pl_studio_deck_stream);
}

void recordRequest(void *, calldata_t *cd)
{
	naTela(cd, pl_studio_deck_record);
}

void avisar(const char *sinal, const char *estado)
{
	calldata_t cd = {0};
	calldata_set_string(&cd, "state", estado);
	signal_handler_signal(obs_get_signal_handler(), sinal, &cd);
	calldata_free(&cd);
}

/* A cada meio segundo: se o nosso Transmitir (ou a gravação só do vertical) mudou, avisa o Stream Deck.
 * A gravação com o horizontal usa a gravação do próprio programa, que já avisa sozinha. */
void conferir()
{
	bool noAr = pl_multistream_active();
	if (noAr != estavaNoAr) {
		estavaNoAr = noAr;
		avisar("somun_stream_state", noAr ? "started" : "stopped");
	}
	bool gravandoSo = pl_record_solo_active();
	bool pausadoSo = gravandoSo && pl_record_paused();
	if (gravandoSo != estavaGravandoSo) {
		estavaGravandoSo = gravandoSo;
		estavaPausadoSo = false;
		avisar("somun_record_state", gravandoSo ? "started" : "stopped");
	}
	if (gravandoSo && pausadoSo != estavaPausadoSo) {
		estavaPausadoSo = pausadoSo;
		avisar("somun_record_state", pausadoSo ? "paused" : "resumed");
	}
}

} // namespace

void pl_stream_deck_load(void)
{
	signal_handler_t *sh = obs_get_signal_handler();
	signal_handler_add(sh, "void somun_stream_state(string state)");
	signal_handler_add(sh, "void somun_record_state(string state)");

	proc_handler_t *ph = obs_get_proc_handler();
	proc_handler_add(ph, "void somun_stream_status(out bool active, out bool paused, out int duration_ms)",
			 streamStatus, nullptr);
	proc_handler_add(ph, "void somun_stream_request(in string action)", streamRequest, nullptr);
	proc_handler_add(ph, "void somun_record_status(out bool active, out bool paused, out int duration_ms)",
			 recordStatus, nullptr);
	proc_handler_add(ph, "void somun_record_request(in string action)", recordRequest, nullptr);
	ligado = true;

	vigia = new QTimer();
	vigia->setInterval(500);
	QObject::connect(vigia, &QTimer::timeout, []() { conferir(); });
	vigia->start();
}

void pl_stream_deck_unload(void)
{
	/* O libobs não tira procedimentos; eles ficam respondendo "desligado". */
	ligado = false;
	if (vigia) {
		vigia->stop();
		delete vigia.data();
	}
}
