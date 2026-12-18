/*
 * Projeto Live: destinos extras e gravação vertical dentro das Configurações do OBS, e bolinhas
 * na barra de baixo.
 *
 * (O nome do arquivo ficou da época do painel "Transmissão", que saiu em 07/11.)
 *
 * - Aba Transmissão do OBS: no alto continua a transmissão principal do próprio OBS (com o login
 *   do YouTube etc.); embaixo, na mesma aba, entram os destinos horizontais (YouTube, Facebook ou
 *   outro endereço) e os verticais (Instagram, TikTok ou outro endereço). Tudo fica numa área com
 *   rolagem.
 * - Aba Saída do OBS: no fim, a caixa "Tela vertical": gravação vertical (ligar, pasta e qualidade)
 *   e a transição do vertical (acompanha a do Programa ou uma só dele).
 * - As mudanças só valem no "Aplicar" ou "OK", como o resto das Configurações.
 * - Barra de baixo do OBS: uma bolinha por destino marcado enquanto a transmissão está no ar
 *   (verde no ar, amarelo ligando ou reconectando, vermelho com erro); passar o mouse mostra o
 *   detalhe e a velocidade.
 *
 * O trabalho de verdade fica em multistream.c e vertical-record.c.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "stream-dock.h"
#include "pl-account.h"
#include "somun-faixas.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <util/platform.h>

#include <curl/curl.h>

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QAction>
#include <QBrush>
#include <QColor>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QBoxLayout>
#include <QFormLayout>
#include <QMouseEvent>
#include <QInputDialog>
#include <QGuiApplication>
#include <QGridLayout>
#include <QContextMenuEvent>
#include <QClipboard>
#include <QFrame>
#include <QProgressBar>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QStatusBar>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

#include "intercom-audio.h"
#include "intercom.h"
#include "multistream.h"
#include "phone-source.h"
#include "somun-style.h"
#include "vertical-record.h"
#include "vertical.h"

namespace {

QString moduleText(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString mbps(double kbps)
{
	return QString::number(kbps / 1000.0, 'f', 1);
}

void copyText(char *out, size_t size, const QString &text)
{
	QByteArray bytes = text.toUtf8();
	size_t length = std::min((size_t)bytes.size(), size - 1);
	memcpy(out, bytes.constData(), length);
	out[length] = 0;
}

/* ------------------------------------------------------------------------- */
/* Plataformas                                                                */

struct Platform {
	const char *id;
	const char *textKey;
	const char *helpKey;
	bool horizontal;
	bool vertical;
};

const Platform platforms[] = {
	{"youtube", "Stream.Platform.YouTube", "Stream.Help.YouTube", true, false},
	{"facebook", "Stream.Platform.Facebook", "Stream.Help.Facebook", true, false},
	{"instagram", "Stream.Platform.Instagram", "Stream.Help.Instagram", false, true},
	{"tiktok", "Stream.Platform.TikTok", "Stream.Help.TikTok", false, true},
	{"custom", "Stream.Platform.Custom", "Stream.Help.Custom", true, true},
};

const Platform &findPlatform(const char *id)
{
	for (const Platform &platform : platforms) {
		if (strcmp(platform.id, id) == 0) {
			return platform;
		}
	}
	return platforms[4];
}

/* ------------------------------------------------------------------------- */
/* Janela para adicionar ou mudar um destino                                  */

class DestinationDialog : public QDialog {
public:
	DestinationDialog(QWidget *parent, const pl_dest_info &start, bool editing) : QDialog(parent), original(start)
	{
		setWindowTitle(moduleText(editing ? "Stream.EditTitle" : "Stream.AddTitle"));
		setMinimumWidth(480);
		auto *layout = new QVBoxLayout(this);
		auto *form = new QFormLayout();

		platform = new QComboBox(this);
		for (const Platform &item : platforms) {
			platform->addItem(moduleText(item.textKey), QString::fromUtf8(item.id));
		}
		/* Horizontal recebe o No ar; vertical, o No ar vertical. */
		format = new QComboBox(this);
		format->addItem(moduleText("Stream.Format.Horizontal"), false);
		format->addItem(moduleText("Stream.Format.Vertical"), true);
		name = new QLineEdit(this);
		name->setMaxLength(PL_DEST_NAME_MAX - 1);
		server = new QLineEdit(this);
		server->setMaxLength(PL_DEST_TEXT_MAX - 1);
		key = new QLineEdit(this);
		key->setMaxLength(PL_DEST_TEXT_MAX - 1);
		key->setEchoMode(QLineEdit::Password);
		auto *showKey = new QCheckBox(moduleText("Stream.ShowKey"), this);
		connect(showKey, &QCheckBox::toggled, this,
			[this](bool on) { key->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password); });

		form->addRow(moduleText("Stream.Platform"), platform);
		/* "Outro": a lista de serviços conhecidos (a mesma da transmissão antiga) preenche o servidor. */
		serviceList = new QComboBox(this);
		serviceList->addItem(moduleText("Stream.ServiceNone"), QString());
		serverList = new QComboBox(this);
		form->addRow(moduleText("Stream.Service"), serviceList);
		form->addRow(moduleText("Stream.ServiceServer"), serverList);
		connect(serviceList, &QComboBox::currentIndexChanged, this, [this](int) { serviceChosen(); });
		connect(serverList, &QComboBox::currentIndexChanged, this, [this](int) {
			QString url = serverList->currentData().toString();
			if (!url.isEmpty()) {
				server->setText(url);
			}
		});
		form->addRow(moduleText("Stream.Format"), format);
		form->addRow(moduleText("Stream.Name"), name);
		form->addRow(moduleText("Stream.Server"), server);
		/* Parte G4: chave persistente (YouTube, chave persistente do Instagram) nunca fica "velha". */
		keyFixed = new QCheckBox(moduleText("Stream.KeyFixed"), this);
		keyFixed->setToolTip(moduleText("Stream.KeyFixedHelp"));
		keyFixed->setChecked(start.key_fixed);
		connect(keyFixed, &QCheckBox::toggled, this, [this](bool) { keyFixedTouched = true; });

		form->addRow(moduleText("Stream.Key"), key);
		form->addRow(QString(), showKey);
		form->addRow(QString(), keyFixed);
		layout->addLayout(form);
		formLayout = form;

		/* A explicação de onde achar a chave fica na dica do mouse, no campo da chave. */
		help = new QLabel(this);
		help->hide();

		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		connect(buttons, &QDialogButtonBox::accepted, this, [this]() { tryAccept(); });
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
		layout->addWidget(buttons);

		/* Preenche com o destino atual. */
		int index = platform->findData(QString::fromUtf8(start.platform));
		platform->setCurrentIndex(index < 0 ? 0 : index);
		format->setCurrentIndex(start.vertical ? 1 : 0);
		lastPlatform = platform->currentData().toString();
		name->setText(QString::fromUtf8(start.name));
		server->setText(QString::fromUtf8(start.server));
		key->setText(QString::fromUtf8(start.key));
		if (!editing) {
			applyPlatformDefaults(QString());
		}
		updateHelp();
		showServiceRows();

		connect(platform, &QComboBox::currentIndexChanged, this, [this](int) {
			applyPlatformDefaults(lastPlatform);
			lastPlatform = platform->currentData().toString();
			updateHelp();
			showServiceRows();
		});
	}

	pl_dest_info result() const
	{
		pl_dest_info info = original;
		copyText(info.platform, sizeof(info.platform), platform->currentData().toString());
		copyText(info.name, sizeof(info.name), name->text().trimmed());
		copyText(info.server, sizeof(info.server), server->text().trimmed());
		copyText(info.key, sizeof(info.key), key->text().trimmed());
		info.vertical = format->currentData().toBool();
		info.key_fixed = keyFixed->isChecked();
		return info;
	}

private:
	/* Ao trocar de plataforma, troca o nome, o endereço e o formato se ainda eram os da anterior. */
	void applyPlatformDefaults(const QString &previous)
	{
		QByteArray id = platform->currentData().toString().toUtf8();
		const Platform &now = findPlatform(id.constData());

		QString previousName;
		QString previousServer;
		if (!previous.isEmpty()) {
			QByteArray previousId = previous.toUtf8();
			previousName = moduleText(findPlatform(previousId.constData()).textKey);
			previousServer = QString::fromUtf8(pl_multistream_default_server(previousId.constData()));
		}
		if (name->text().trimmed().isEmpty() || name->text() == previousName) {
			name->setText(strcmp(now.id, "custom") == 0 ? QString() : moduleText(now.textKey));
		}
		if (server->text().trimmed().isEmpty() || server->text() == previousServer) {
			server->setText(QString::fromUtf8(pl_multistream_default_server(now.id)));
		}
		/* YouTube e Facebook são horizontais; Instagram e TikTok, verticais; "outro" fica como está. */
		if (now.horizontal != now.vertical) {
			format->setCurrentIndex(now.vertical ? 1 : 0);
		}
		/* YouTube, Facebook e Instagram: chave persistente (não muda); TikTok muda a cada live. */
		if (!keyFixedTouched) {
			QSignalBlocker block(keyFixed);
			keyFixed->setChecked(strcmp(now.id, "tiktok") != 0 && strcmp(now.id, "custom") != 0);
		}
	}

	/* As linhas de serviço só aparecem no "Outro"; a lista é lida na primeira vez. */
	void showServiceRows()
	{
		bool custom = platform->currentData().toString() == QStringLiteral("custom");
		if (custom && serviceList->count() == 1) {
			fillServices();
		}
		formLayout->setRowVisible(serviceList, custom);
		formLayout->setRowVisible(serverList, custom && serverList->count() > 0);
	}

	void fillServices()
	{
		obs_properties_t *props = obs_get_service_properties("rtmp_common");
		if (!props) {
			return;
		}
		obs_data_t *settings = obs_data_create();
		obs_data_set_bool(settings, "show_all", true);
		if (obs_property_t *all = obs_properties_get(props, "show_all")) {
			obs_property_modified(all, settings);
		}
		QSignalBlocker block(serviceList);
		obs_property_t *list = obs_properties_get(props, "service");
		for (size_t i = 0; list && i < obs_property_list_item_count(list); i++) {
			const char *value = obs_property_list_item_string(list, i);
			if (value && *value && !obs_property_list_item_disabled(list, i)) {
				serviceList->addItem(QString::fromUtf8(obs_property_list_item_name(list, i)),
						     QString::fromUtf8(value));
			}
		}
		obs_data_release(settings);
		obs_properties_destroy(props);
	}

	/* Escolheu um serviço: lista os servidores dele (só os rtmp/rtmps, que a nossa transmissão usa). */
	void serviceChosen()
	{
		QSignalBlocker block(serverList);
		serverList->clear();
		QString chosen = serviceList->currentData().toString();
		if (!chosen.isEmpty()) {
			obs_properties_t *props = obs_get_service_properties("rtmp_common");
			obs_data_t *settings = obs_data_create();
			QByteArray serviceName = chosen.toUtf8();
			obs_data_set_bool(settings, "show_all", true);
			obs_data_set_string(settings, "service", serviceName.constData());
			obs_property_t *serviceProp = props ? obs_properties_get(props, "service") : nullptr;
			if (serviceProp) {
				obs_property_modified(serviceProp, settings);
			}
			obs_property_t *servers = props ? obs_properties_get(props, "server") : nullptr;
			for (size_t i = 0; servers && i < obs_property_list_item_count(servers); i++) {
				QString url = QString::fromUtf8(obs_property_list_item_string(servers, i));
				if (url.startsWith(QStringLiteral("rtmp://")) ||
				    url.startsWith(QStringLiteral("rtmps://"))) {
					serverList->addItem(QString::fromUtf8(obs_property_list_item_name(servers, i)),
							    url);
				}
			}
			obs_data_release(settings);
			if (props) {
				obs_properties_destroy(props);
			}
			if (serverList->count() == 0) {
				QMessageBox::information(this, windowTitle(), moduleText("Stream.ServiceNoRtmp"));
			} else {
				QString lastName = serviceList->property("lastName").toString();
				if (name->text().trimmed().isEmpty() || name->text() == lastName) {
					name->setText(serviceList->currentText());
				}
				serviceList->setProperty("lastName", serviceList->currentText());
				server->setText(serverList->currentData().toString());
			}
		}
		showServiceRows();
	}

	void updateHelp()
	{
		QByteArray id = platform->currentData().toString().toUtf8();
		help->setText(moduleText(findPlatform(id.constData()).helpKey));
		key->setToolTip(help->text());
		server->setToolTip(help->text());
	}

	void tryAccept()
	{
		if (name->text().trimmed().isEmpty() || server->text().trimmed().isEmpty() ||
		    key->text().trimmed().isEmpty()) {
			QMessageBox::warning(this, windowTitle(), moduleText("Stream.FillAll"));
			return;
		}
		/* Parte G4: o endereço do servidor colado no lugar da chave (aconteceu no teste de 22/11). */
		pl_dest_info check = result();
		if (pl_multistream_key_state(&check) == PL_KEY_ADDRESS &&
		    QMessageBox::warning(this, windowTitle(), moduleText("Stream.KeyLooksLikeAddress"),
					 QMessageBox::Save | QMessageBox::Cancel,
					 QMessageBox::Cancel) != QMessageBox::Save) {
			return;
		}
		accept();
	}

	pl_dest_info original;
	QComboBox *platform = nullptr;
	QComboBox *format = nullptr;
	QLineEdit *name = nullptr;
	QLineEdit *server = nullptr;
	QLineEdit *key = nullptr;
	QCheckBox *keyFixed = nullptr;
	bool keyFixedTouched = false;
	QLabel *help = nullptr;
	QString lastPlatform;
	QComboBox *serviceList = nullptr;
	QComboBox *serverList = nullptr;
	QFormLayout *formLayout = nullptr;
};

/* ------------------------------------------------------------------------- */
/* A lista de destinos (uma só, horizontais e verticais juntos)               */

/* "Qualidade: 6,0 Mb/s (a da aba Saída das Configurações)". */
QString qualityText()
{
	QString value = QString::number(pl_multistream_quality_kbps() / 1000.0, 'f', 1).replace('.', ',');
	return moduleText("Multistream.QualityFromObs").arg(value);
}

/* ------------------------------------------------------------------------- */
/* Conferir (parte G4): a chave de cada destino e a internet                  */

/*
 * A marca da chave na lista ("chave de hoje", "chave velha", "chave fixa", "sem chave", "parece um
 * endereço"). problem = true quando a live pode morrer por causa dela (fica em vermelho). Um
 * destino novo, ainda sem data, conta como "de hoje" (a data entra no Salvar).
 */
QString keyTag(const pl_dest_info &info, bool &problem)
{
	pl_dest_info check = info;
	if (!*check.key_date) {
		QByteArray today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")).toUtf8();
		copyText(check.key_date, sizeof(check.key_date), QString::fromUtf8(today));
	}
	switch (pl_multistream_key_state(&check)) {
	case PL_KEY_EMPTY:
		problem = true;
		return moduleText("Check.KeyEmpty");
	case PL_KEY_ADDRESS:
		problem = true;
		return moduleText("Check.KeyAddress");
	case PL_KEY_FIXED:
		return moduleText("Check.KeyFixed");
	case PL_KEY_TODAY:
		return moduleText("Check.KeyToday");
	case PL_KEY_OLD:
	default: {
		problem = true;
		QDate pasted = QDate::fromString(QString::fromUtf8(info.key_date), QStringLiteral("yyyy-MM-dd"));
		return pasted.isValid() ? moduleText("Check.KeyOldDate").arg(pasted.toString(QStringLiteral("dd/MM")))
					: moduleText("Check.KeyOld");
	}
	}
}

/* Os destinos marcados com problema de chave, um por linha ("Instagram: chave velha (21/11)"). */
QStringList keyProblems()
{
	QStringList lines;
	for (size_t i = 0; i < pl_multistream_count(); i++) {
		pl_dest_info info;
		if (!pl_multistream_get(i, &info) || !info.enabled || !pl_multistream_dest_in_format(&info) ||
		    pl_multistream_dest_skipped(&info)) {
			continue;
		}
		bool problem = false;
		QString tag = keyTag(info, problem);
		if (problem) {
			lines.append(QString::fromUtf8(info.name) + QStringLiteral(": ") + tag);
		}
	}
	return lines;
}

/*
 * Teste de internet (upload). 30/11: 6 envios ao mesmo tempo para o medidor gratuito da Cloudflare,
 * cada um na sua linha de trabalho com curl_easy_perform (igual ao curl.exe, que deu 263 Mb/s no PC
 * dela). Antes era um laço com curl_multi_poll: no Windows ele ficava esperando o tempo todo entre um
 * pedaço e outro e cada conexão mandava só ~2 Mb/s. Uns 9 s; o primeiro segundo não conta. Cada envio
 * manda 25 MB e recomeça. `progress` recebe os Mb/s até agora e quanto falta (0..1); `done` recebe o
 * resultado (0 = não conseguiu); `stop` para antes. Nada da pessoa vai junto: só bytes sem significado.
 */
struct UploadConn {
	std::atomic<int64_t> finished{0};
	std::atomic<int64_t> now{0};
	std::atomic<bool> dead{false};
	std::atomic<bool> *quit = nullptr;
};

size_t uploadRead(char *buffer, size_t size, size_t count, void *)
{
	static const std::vector<char> block = []() {
		std::vector<char> b(64 * 1024);
		for (size_t i = 0; i < b.size(); i++) {
			b[i] = (char)(i * 131 + 7);
		}
		return b;
	}();
	size_t bytes = size * count;
	for (size_t done = 0; done < bytes;) {
		size_t part = std::min(bytes - done, block.size());
		memcpy(buffer + done, block.data(), part);
		done += part;
	}
	return bytes;
}

int uploadProgress(void *param, curl_off_t, curl_off_t, curl_off_t, curl_off_t ulnow)
{
	auto *c = static_cast<UploadConn *>(param);
	c->now = (int64_t)ulnow;
	return c->quit->load() ? 1 : 0;
}

void uploadWorker(UploadConn *c, int index)
{
	CURL *curl = curl_easy_init();
	if (!curl) {
		c->dead = true;
		return;
	}
	curl_easy_setopt(curl, CURLOPT_URL, "https://speed.cloudflare.com/__up");
	curl_easy_setopt(curl, CURLOPT_POST, 1L);
	curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)25 * 1024 * 1024);
	curl_easy_setopt(curl, CURLOPT_READFUNCTION, uploadRead);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, uploadProgress);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, c);
	curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
#if defined(_WIN32) && defined(CURLSSLOPT_NATIVE_CA)
	curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
#endif
	while (!c->quit->load()) {
		c->now = 0;
		CURLcode result = curl_easy_perform(curl);
		int64_t sentNow = c->now.load();
		c->finished += sentNow;
		c->now = 0;
		if (c->quit->load()) {
			break;
		}
		long code = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
		/* Terminou os 25 MB: recomeça. Erro ou resposta sem enviar quase nada: desiste deste envio. */
		if (result != CURLE_OK || sentNow < 1024 * 1024) {
			blog(LOG_INFO, "[projeto-live] Conferir: envio %d parou (curl %d, http %ld, %.1f MB)", index,
			     (int)result, code, (double)sentNow / 1e6);
			c->dead = true;
			break;
		}
	}
	curl_easy_cleanup(curl);
}

void measureUpload(QPointer<QObject> receiver, std::shared_ptr<std::atomic<bool>> stop,
		   std::function<void(double, double)> progress, std::function<void(double)> done)
{
	std::thread([receiver, stop, progress, done]() {
		const int count = 6;
		const double warm = 1.0, total = 9.0;
		auto post = [receiver](std::function<void()> fn) {
			QMetaObject::invokeMethod(
				qApp,
				[receiver, fn]() {
					if (receiver) {
						fn();
					}
				},
				Qt::QueuedConnection);
		};
		std::atomic<bool> quit{false};
		UploadConn conns[count];
		std::vector<std::thread> workers;
		for (int i = 0; i < count; i++) {
			conns[i].quit = &quit;
			workers.emplace_back(uploadWorker, &conns[i], i);
		}
		auto sent = [&conns]() {
			double sum = 0.0;
			for (UploadConn &c : conns) {
				sum += (double)(c.finished.load() + c.now.load());
			}
			return sum;
		};
		uint64_t start = os_gettime_ns(), lastReport = 0;
		double warmBytes = -1.0, warmAt = 0.0, rate = 0.0, elapsed = 0.0;
		for (;;) {
			os_sleep_ms(50);
			uint64_t now = os_gettime_ns();
			elapsed = (double)(now - start) / 1e9;
			double bytes = sent();
			if (warmBytes < 0.0 && elapsed >= warm && bytes > 0.0) {
				warmBytes = bytes;
				warmAt = elapsed;
			}
			if (warmBytes >= 0.0 && elapsed - warmAt >= 0.25) {
				rate = (bytes - warmBytes) * 8.0 / 1e6 / (elapsed - warmAt);
			} else if (elapsed >= 0.3) {
				rate = bytes * 8.0 / 1e6 / elapsed;
			}
			if (now - lastReport >= 250000000ULL) {
				lastReport = now;
				double r = rate, f = std::min(elapsed / total, 1.0);
				post([progress, r, f]() { progress(r, f); });
			}
			bool alive = false;
			for (UploadConn &c : conns) {
				alive = alive || !c.dead.load();
			}
			if (elapsed >= total || stop->load() || !alive) {
				break;
			}
		}
		double finalBytes = sent();
		quit = true;
		for (std::thread &w : workers) {
			w.join();
		}
		double result = finalBytes > 0.0 && elapsed >= 0.3 ? rate : 0.0;
		for (int i = 0; i < count; i++) {
			blog(LOG_INFO, "[projeto-live] Conferir: envio %d mandou %.1f MB%s", i,
			     (double)conns[i].finished.load() / 1e6, conns[i].dead.load() ? " (desistiu)" : "");
		}
		blog(LOG_INFO, "[projeto-live] Conferir: upload %.1f Mb/s (%.1f s, %d envios)", result, elapsed, count);
		post([done, result]() { done(result); });
	}).detach();
}

/* "Internet: envia 18,4 Mb/s · dá para 2 destinos a 6,0 Mb/s" (+ aviso se marcou mais que isso). */
/*
 * "Transmitir e gravar" (29/11): a qualidade da transmissão e a gravação na mesma janela dos destinos.
 * Por baixo continua a aba Saída do OBS (decisão dela de 22/11): modo Simples (SimpleOutput) ou
 * Avançado (AdvOut + streamEncoder.json / recordEncoder.json). Depois de gravar, o OBS refaz as
 * saídas (PlResetOutputs, no OBSBasic) para a gravação já usar o novo.
 */
const int QUALITY_KBPS[3] = {3000, 6000, 9000};

/* Pedido 11 (18/12): o último teste de internet fica guardado para o topo da aba Transmissão. */
void saveInternetTest(double mbps)
{
	config_t *c = obs_frontend_get_user_config();
	if (!c || mbps <= 0.0) {
		return;
	}
	config_set_double(c, "Somun", "InternetMbps", mbps);
	QByteArray when = QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8();
	config_set_string(c, "Somun", "InternetWhen", when.constData());
	config_save_safe(c, "tmp", nullptr);
}

/* Destinos marcados no formato de agora (cada um manda a própria cópia). */
int markedDestinations()
{
	int marked = 0;
	for (size_t i = 0; i < pl_multistream_count(); i++) {
		pl_dest_info info;
		if (pl_multistream_get(i, &info) && info.enabled && pl_multistream_dest_in_format(&info) &&
		    !pl_multistream_dest_skipped(&info)) {
			marked++;
		}
	}
	return marked;
}

/* "testada hoje 15:10" e "subida 18 Mb/s · aguenta a qualidade Alta e 3 destinos". */
void internetSummary(QString &when, QString &result, bool &bad)
{
	bad = false;
	config_t *c = obs_frontend_get_user_config();
	double mbps = c ? config_get_double(c, "Somun", "InternetMbps") : 0.0;
	const char *raw = c ? config_get_string(c, "Somun", "InternetWhen") : nullptr;
	QDateTime at = QDateTime::fromString(QString::fromUtf8(raw ? raw : ""), Qt::ISODate);
	if (mbps <= 0.0 || !at.isValid()) {
		when = moduleText("Net.Never");
		result.clear();
		return;
	}
	QString time = at.toString(QStringLiteral("HH:mm"));
	when = at.date() == QDate::currentDate()
		       ? moduleText("Net.Today").arg(time)
		       : moduleText("Net.Day").arg(at.toString(QStringLiteral("dd/MM")), time);
	QString speed = mbps >= 10.0 ? QString::number((int)std::lround(mbps))
				     : QString::number(mbps, 'f', 1).replace('.', ',');
	double usable = mbps * 0.75;
	int copies = std::max(markedDestinations(), 1);
	int best = -1;
	for (int i = 0; i < 3; i++) {
		if (copies * (QUALITY_KBPS[i] / 1000.0 + 0.2) <= usable) {
			best = i;
		}
	}
	const char *names[3] = {"Out.Light", "Out.Good", "Out.High"};
	if (best < 0) {
		bad = true;
		result = moduleText("Net.Weak").arg(speed);
		return;
	}
	int many = (int)(usable / (QUALITY_KBPS[best] / 1000.0 + 0.2));
	result = moduleText("Net.Fits").arg(speed, moduleText(names[best])).arg(many);
}

struct EncoderChoice {
	QString label;
	QString simple; /* nome no modo Simples (x264, nvenc, qsv, amd) */
	QString id;     /* id do codificador (modo Avançado) */
};

bool encoderAvailable(const char *id)
{
	return id && *id && obs_get_encoder_codec(id) != nullptr;
}

std::vector<EncoderChoice> encoderChoices()
{
	std::vector<EncoderChoice> list;
	list.push_back({moduleText("Out.EncoderCpu"), QStringLiteral("x264"), QStringLiteral("obs_x264")});
	const char *nvenc[] = {"obs_nvenc_h264_tex", "jim_nvenc", "ffmpeg_nvenc"};
	for (const char *id : nvenc) {
		if (encoderAvailable(id)) {
			list.push_back(
				{moduleText("Out.EncoderNvidia"), QStringLiteral("nvenc"), QString::fromUtf8(id)});
			break;
		}
	}
	const char *qsv = encoderAvailable("obs_qsv11_v2") ? "obs_qsv11_v2" : "obs_qsv11";
	if (encoderAvailable(qsv)) {
		list.push_back({moduleText("Out.EncoderIntel"), QStringLiteral("qsv"), QString::fromUtf8(qsv)});
	}
	if (encoderAvailable("h264_texture_amf")) {
		list.push_back(
			{moduleText("Out.EncoderAmd"), QStringLiteral("amd"), QStringLiteral("h264_texture_amf")});
	}
	return list;
}

bool outAdvanced()
{
	config_t *profile = obs_frontend_get_profile_config();
	const char *mode = profile ? config_get_string(profile, "Output", "Mode") : nullptr;
	return mode && strcmp(mode, "Advanced") == 0;
}

QString profileFile(const char *name)
{
	char *dir = obs_frontend_get_current_profile_path();
	QString path = dir ? QString::fromUtf8(dir) + QStringLiteral("/") + QString::fromUtf8(name) : QString();
	bfree(dir);
	return path;
}

obs_data_t *loadJson(const QString &path)
{
	obs_data_t *data = path.isEmpty() ? nullptr : obs_data_create_from_json_file(path.toUtf8().constData());
	return data ? data : obs_data_create();
}

/* O nome da predefinição no codificador: "preset2" (NVENC novo) ou "preset" (x264 e outros). */
QString presetKey(const QString &id)
{
	obs_properties_t *props = obs_get_encoder_properties(id.toUtf8().constData());
	QString key;
	if (props) {
		if (obs_properties_get(props, "preset2")) {
			key = QStringLiteral("preset2");
		} else if (obs_properties_get(props, "preset")) {
			key = QStringLiteral("preset");
		}
		obs_properties_destroy(props);
	}
	return key;
}

struct OutSettings {
	QString encoderId;
	int kbps = 6000;
	QString preset;
	int audio = 160;
	int recQuality = 1; /* 0 a mesma da transmissão, 1 Alta, 2 Máxima */
	QString recPath;
	QString recFormat;
};

OutSettings readOut()
{
	OutSettings out;
	config_t *profile = obs_frontend_get_profile_config();
	if (!profile) {
		return out;
	}
	if (outAdvanced()) {
		out.encoderId = QString::fromUtf8(config_get_string(profile, "AdvOut", "Encoder"));
		obs_data_t *json = loadJson(profileFile("streamEncoder.json"));
		obs_data_t *defaults = obs_encoder_defaults(out.encoderId.toUtf8().constData());
		if (defaults) {
			obs_data_apply(defaults, json);
			obs_data_release(json);
			json = defaults;
		}
		out.kbps = (int)obs_data_get_int(json, "bitrate");
		QString key = presetKey(out.encoderId);
		if (!key.isEmpty()) {
			out.preset = QString::fromUtf8(obs_data_get_string(json, key.toUtf8().constData()));
		}
		obs_data_release(json);
		int track = (int)config_get_int(profile, "AdvOut", "TrackIndex");
		track = track < 1 || track > 6 ? 1 : track;
		out.audio = (int)config_get_int(profile, "AdvOut",
						QStringLiteral("Track%1Bitrate").arg(track).toUtf8().constData());
		const char *recEncoder = config_get_string(profile, "AdvOut", "RecEncoder");
		if (!recEncoder || !*recEncoder || strcmp(recEncoder, "none") == 0) {
			out.recQuality = 0;
		} else {
			obs_data_t *rec = loadJson(profileFile("recordEncoder.json"));
			out.recQuality = obs_data_get_int(rec, "bitrate") >= 30000 ? 2 : 1;
			obs_data_release(rec);
		}
		out.recPath = QString::fromUtf8(config_get_string(profile, "AdvOut", "RecFilePath"));
		out.recFormat = QString::fromUtf8(config_get_string(profile, "AdvOut", "RecFormat2"));
	} else {
		QString simple = QString::fromUtf8(config_get_string(profile, "SimpleOutput", "StreamEncoder"));
		for (const EncoderChoice &e : encoderChoices()) {
			if (e.simple == simple ||
			    (simple == QStringLiteral("x264_lowcpu") && e.simple == QStringLiteral("x264"))) {
				out.encoderId = e.id;
			}
		}
		out.kbps = (int)config_get_int(profile, "SimpleOutput", "VBitrate");
		const char *presetName = out.encoderId.contains(QStringLiteral("nvenc")) ? "NVENCPreset2" : "Preset";
		out.preset = QString::fromUtf8(config_get_string(profile, "SimpleOutput", presetName));
		out.audio = (int)config_get_int(profile, "SimpleOutput", "ABitrate");
		QString quality = QString::fromUtf8(config_get_string(profile, "SimpleOutput", "RecQuality"));
		out.recQuality = quality == QStringLiteral("Stream") ? 0 : quality == QStringLiteral("Small") ? 1 : 2;
		out.recPath = QString::fromUtf8(config_get_string(profile, "SimpleOutput", "FilePath"));
		out.recFormat = QString::fromUtf8(config_get_string(profile, "SimpleOutput", "RecFormat2"));
	}
	if (out.encoderId.isEmpty() || !encoderAvailable(out.encoderId.toUtf8().constData())) {
		out.encoderId = encoderChoices().back().id;
	}
	if (out.kbps <= 0) {
		out.kbps = 6000;
	}
	if (out.audio <= 0) {
		out.audio = 160;
	}
	if (out.recFormat.isEmpty()) {
		out.recFormat = QStringLiteral("mkv");
	}
	return out;
}

void writeOut(const OutSettings &out)
{
	config_t *profile = obs_frontend_get_profile_config();
	if (!profile) {
		return;
	}
	QByteArray id = out.encoderId.toUtf8();
	QString key = presetKey(out.encoderId);
	if (outAdvanced()) {
		QString oldId = QString::fromUtf8(config_get_string(profile, "AdvOut", "Encoder"));
		config_set_string(profile, "AdvOut", "Encoder", id.constData());
		/* Trocou de codificador: as opções antigas não servem para o novo. */
		obs_data_t *json = oldId == out.encoderId ? loadJson(profileFile("streamEncoder.json"))
							  : obs_data_create();
		obs_data_set_int(json, "bitrate", out.kbps);
		if (!*obs_data_get_string(json, "rate_control")) {
			obs_data_set_string(json, "rate_control", "CBR");
		}
		if (!key.isEmpty() && !out.preset.isEmpty()) {
			obs_data_set_string(json, key.toUtf8().constData(), out.preset.toUtf8().constData());
		}
		obs_data_save_json_safe(json, profileFile("streamEncoder.json").toUtf8().constData(), "tmp", "bak");
		obs_data_release(json);
		int track = (int)config_get_int(profile, "AdvOut", "TrackIndex");
		track = track < 1 || track > 6 ? 1 : track;
		config_set_int(profile, "AdvOut", QStringLiteral("Track%1Bitrate").arg(track).toUtf8().constData(),
			       out.audio);

		if (out.recQuality == 0) {
			config_set_string(profile, "AdvOut", "RecEncoder", "none");
		} else {
			/* Gravação própria: o mesmo codificador, com bem mais Mb/s que a transmissão. */
			config_set_string(profile, "AdvOut", "RecEncoder", id.constData());
			obs_data_t *rec = obs_data_create();
			obs_data_set_string(rec, "rate_control", "CBR");
			obs_data_set_int(rec, "bitrate",
					 out.recQuality == 2 ? 40000
							     : std::min(std::max(out.kbps * 5 / 2, 15000), 25000));
			if (!key.isEmpty() && !out.preset.isEmpty()) {
				obs_data_set_string(rec, key.toUtf8().constData(), out.preset.toUtf8().constData());
			}
			obs_data_save_json_safe(rec, profileFile("recordEncoder.json").toUtf8().constData(), "tmp",
						"bak");
			obs_data_release(rec);
		}
		config_set_string(profile, "AdvOut", "RecFilePath", out.recPath.toUtf8().constData());
		config_set_string(profile, "AdvOut", "RecFormat2", out.recFormat.toUtf8().constData());
	} else {
		QString simple = QStringLiteral("x264");
		for (const EncoderChoice &e : encoderChoices()) {
			if (e.id == out.encoderId) {
				simple = e.simple;
			}
		}
		QByteArray simpleName = simple.toUtf8();
		config_set_string(profile, "SimpleOutput", "StreamEncoder", simpleName.constData());
		config_set_int(profile, "SimpleOutput", "VBitrate", out.kbps);
		if (!out.preset.isEmpty() && (simple == QStringLiteral("x264") || simple == QStringLiteral("nvenc"))) {
			config_set_string(profile, "SimpleOutput",
					  simple == QStringLiteral("nvenc") ? "NVENCPreset2" : "Preset",
					  out.preset.toUtf8().constData());
		}
		config_set_int(profile, "SimpleOutput", "ABitrate", out.audio);
		static const char *quality[] = {"Stream", "Small", "HQ"};
		config_set_string(profile, "SimpleOutput", "RecQuality", quality[std::clamp(out.recQuality, 0, 2)]);
		if (out.recQuality > 0) {
			config_set_string(profile, "SimpleOutput", "RecEncoder", simpleName.constData());
		}
		config_set_string(profile, "SimpleOutput", "FilePath", out.recPath.toUtf8().constData());
		config_set_string(profile, "SimpleOutput", "RecFormat2", out.recFormat.toUtf8().constData());
	}
	/* MKV não se perde se o computador travar; no fim o OBS converte sozinho para MP4. */
	if (out.recFormat == QStringLiteral("mkv")) {
		config_set_bool(profile, "Video", "AutoRemux", true);
	}
	config_save_safe(profile, "tmp", nullptr);
	if (QObject *main = static_cast<QObject *>(obs_frontend_get_main_window())) {
		QMetaObject::invokeMethod(main, "PlResetOutputs", Qt::QueuedConnection);
	}
}

/* ---------- Pedido 11 (18/12): nome do arquivo da gravação ---------- */

const char *DATE_NAME = "%CCYY-%MM-%DD %hh-%mm-%ss";

/* O nome do culto de hoje (do Diretor), sem o que não pode em nome de arquivo. */
QString cultoForFile()
{
	PLRoteiro r;
	if (!pl_account_roteiro(r)) {
		return QString();
	}
	QString name = r.nome;
	for (QChar bad : QStringLiteral("\\/:*?\"<>|%")) {
		name.remove(bad);
	}
	return name.simplified();
}

/* "culto" (Culto + data, o padrão), "date" (Data e hora) ou "custom" (Personalizado). */
QString recNameMode()
{
	config_t *p = obs_frontend_get_profile_config();
	if (!p) {
		return QStringLiteral("culto");
	}
	const char *mode = config_get_string(p, "SomunOut", "RecName");
	if (mode && *mode) {
		return QString::fromUtf8(mode);
	}
	/* Antes do pedido 11: quem já tinha um nome próprio fica no Personalizado. */
	const char *now = config_get_string(p, "Output", "FilenameFormatting");
	if (config_has_user_value(p, "Output", "FilenameFormatting") && now && *now && strcmp(now, DATE_NAME) != 0) {
		return QStringLiteral("custom");
	}
	return QStringLiteral("culto");
}

QString recNameFormat(const QString &mode, const QString &custom)
{
	if (mode == QStringLiteral("custom")) {
		return custom.trimmed().isEmpty() ? QString::fromUtf8(DATE_NAME) : custom.trimmed();
	}
	if (mode == QStringLiteral("culto")) {
		QString culto = cultoForFile();
		if (!culto.isEmpty()) {
			return culto + QStringLiteral(" %CCYY-%MM-%DD %hh-%mm");
		}
	}
	return QString::fromUtf8(DATE_NAME);
}

/* Na hora de gravar: põe o nome do culto de agora no nome do arquivo. */
void applyRecName()
{
	config_t *p = obs_frontend_get_profile_config();
	if (!p) {
		return;
	}
	QString mode = recNameMode();
	config_set_string(p, "SomunOut", "RecName", mode.toUtf8().constData());
	if (mode != QStringLiteral("custom")) {
		config_set_string(p, "Output", "FilenameFormatting",
				  recNameFormat(mode, QString()).toUtf8().constData());
	}
}

/*
 * A parte "Qualidade" + "Gravação" da janela. Lê a aba Saída ao abrir; commit() grava de volta.
 */
class OutSection : public QWidget {
public:
	OutSection(QWidget *parent, std::function<void()> onChange) : QWidget(parent), changed(onChange)
	{
		out = readOut();
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(8);

		layout->addWidget(sectionTitle(moduleText("Out.QualityTitle")));
		auto *row = new QHBoxLayout();
		row->setSpacing(0);
		qualityGroup = new QButtonGroup(this);
		const char *names[3] = {"Out.Light", "Out.Good", "Out.High"};
		for (int i = 0; i < 3; i++) {
			auto *b = segment(moduleText(names[i]) + QStringLiteral("\n") +
						  QString::number(QUALITY_KBPS[i] / 1000) + QStringLiteral(" Mb/s"),
					  i, 3);
			qualityGroup->addButton(b, i);
			row->addWidget(b, 1);
		}
		layout->addLayout(row);
		qualityHint = new QLabel(this);
		qualityHint->setWordWrap(true);
		qualityHint->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		layout->addWidget(qualityHint);

		/* Pedido 11 (18/12): taxa de bits, codificador, predefinição e som vão para a aba Avançado. */
		advanced = new QWidget(this);
		advLayout = new QVBoxLayout(advanced);
		advLayout->setContentsMargins(0, 0, 0, 0);
		advLayout->setSpacing(2);
		QFormLayout *form = drawer(advLayout, advanced, "Out.DrawerImage");
		bitrate = new QSpinBox(advanced);
		bitrate->setRange(500, 50000);
		bitrate->setSingleStep(500);
		bitrate->setSuffix(QStringLiteral(" kb/s"));
		bitrate->setValue(out.kbps);
		encoder = new QComboBox(advanced);
		for (const EncoderChoice &e : encoderChoices()) {
			encoder->addItem(e.label, e.id);
		}
		encoder->setCurrentIndex(std::max(0, encoder->findData(out.encoderId)));
		preset = new QComboBox(advanced);
		audio = new QComboBox(advanced);
		for (int kbps : {96, 128, 160, 192, 256, 320}) {
			audio->addItem(QStringLiteral("%1 kb/s").arg(kbps), kbps);
		}
		if (audio->findData(out.audio) < 0) {
			audio->addItem(QStringLiteral("%1 kb/s").arg(out.audio), out.audio);
		}
		audio->setCurrentIndex(audio->findData(out.audio));
		form->addRow(moduleText("Out.Bitrate"), bitrate);
		form->addRow(moduleText("Out.Encoder"), encoder);
		form->addRow(moduleText("Out.Preset"), preset);
		form->addRow(moduleText("Out.Audio"), audio);
		addStreamExtras(advLayout, advanced);
		/* advanced fica fora deste layout: a janela põe na aba Avançado. */
		fillPresets(out.preset);

		connect(qualityGroup, &QButtonGroup::idClicked, this,
			[this](int i) { bitrate->setValue(QUALITY_KBPS[i]); });
		connect(bitrate, &QSpinBox::valueChanged, this, [this](int) {
			showQuality();
			changed();
		});
		connect(encoder, &QComboBox::currentIndexChanged, this, [this](int) {
			fillPresets(QString());
			changed();
		});
		connect(preset, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		connect(audio, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		showQuality();

		/* Gravação. */
		recordBox = new QWidget(this);
		auto *rec = new QVBoxLayout(recordBox);
		rec->setContentsMargins(0, 0, 0, 0);
		rec->setSpacing(8);
		rec->addWidget(sectionTitle(moduleText("Out.QualityTitle")));
		auto *recRow = new QHBoxLayout();
		recRow->setSpacing(0);
		recGroup = new QButtonGroup(this);
		const char *recNames[3][2] = {{"Out.RecSame", "Out.RecSameHint"},
					      {"Out.RecHigh", "Out.RecHighHint"},
					      {"Out.RecMax", "Out.RecMaxHint"}};
		for (int i = 0; i < 3; i++) {
			auto *b = segment(
				moduleText(recNames[i][0]) + QStringLiteral("\n") + moduleText(recNames[i][1]), i, 3);
			recGroup->addButton(b, i);
			recRow->addWidget(b, 1);
		}
		recGroup->button(std::clamp(out.recQuality, 0, 2))->setChecked(true);
		connect(recGroup, &QButtonGroup::idClicked, this, [this](int) { changed(); });
		rec->addLayout(recRow);

		auto *recForm = new QFormLayout();
		recForm->setVerticalSpacing(10);
		auto *pathRow = new QHBoxLayout();
		path = new QLineEdit(QDir::toNativeSeparators(out.recPath), recordBox);
		path->setReadOnly(true);
		auto *change = new QPushButton(moduleText("Out.Change"), recordBox);
		auto *open = new QPushButton(moduleText("Out.Open"), recordBox);
		pathRow->addWidget(path, 1);
		pathRow->addWidget(change);
		pathRow->addWidget(open);
		recForm->addRow(moduleText("Out.Folder"), pathRow);

		/* Nome do arquivo: Culto + data / Data e hora / Personalizado, com o exemplo embaixo. */
		config_t *profile = obs_frontend_get_profile_config();
		QString mode = recNameMode();
		const char *savedCustom = profile ? config_get_string(profile, "SomunOut", "RecNameCustom") : nullptr;
		const char *nowName = profile ? config_get_string(profile, "Output", "FilenameFormatting") : nullptr;
		QString customStart = savedCustom && *savedCustom                   ? QString::fromUtf8(savedCustom)
				      : mode == QStringLiteral("custom") && nowName ? QString::fromUtf8(nowName)
										    : QString::fromUtf8(DATE_NAME);
		auto *nameBox = new QVBoxLayout();
		nameBox->setSpacing(6);
		nameGroup = chipRow(nameBox, {moduleText("Out.NameCulto"), moduleText("Out.NameDate"),
					      moduleText("Out.NameCustom")});
		nameGroup->button(mode == QStringLiteral("date")     ? 1
				  : mode == QStringLiteral("custom") ? 2
								     : 0)
			->setChecked(true);
		customName = new QLineEdit(customStart, recordBox);
		nameBox->addWidget(customName);
		customHint = new QLabel(moduleText("Out.FileNameHint"), recordBox);
		customHint->setWordWrap(true);
		customHint->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px;"));
		nameBox->addWidget(customHint);
		example = new QLabel(recordBox);
		example->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		example->setTextInteractionFlags(Qt::TextSelectableByMouse);
		nameBox->addWidget(example);
		recForm->addRow(moduleText("Out.NameTitle"), nameBox);
		connect(nameGroup, &QButtonGroup::idClicked, this, [this](int) {
			showName();
			changed();
		});
		connect(customName, &QLineEdit::textEdited, this, [this](const QString &) {
			showName();
			changed();
		});
		extraSaves.push_back([this]() {
			config_t *c = obs_frontend_get_profile_config();
			if (!c) {
				return;
			}
			static const char *modes[3] = {"culto", "date", "custom"};
			int at = std::clamp(nameGroup->checkedId(), 0, 2);
			QString format = recNameFormat(QString::fromUtf8(modes[at]), customName->text());
			config_set_string(c, "SomunOut", "RecName", modes[at]);
			config_set_string(c, "SomunOut", "RecNameCustom",
					  customName->text().trimmed().toUtf8().constData());
			config_set_string(c, "Output", "FilenameFormatting", format.toUtf8().constData());
		});

		/* Formato: MP4 seguro (não perde se a luz cair) ou MKV. */
		auto *formatBox = new QVBoxLayout();
		formatGroup = chipRow(formatBox, {moduleText("Out.FormatSafe"), moduleText("Out.FormatMkv")});
		formatGroup->button(0)->setToolTip(moduleText("Out.FormatSafeTip"));
		if (out.recFormat == QStringLiteral("mkv")) {
			formatGroup->button(1)->setChecked(true);
		} else if (out.recFormat == QStringLiteral("hybrid_mp4") || out.recFormat == QStringLiteral("mp4")) {
			formatGroup->button(0)->setChecked(true);
		}
		recForm->addRow(moduleText("Out.Format"), formatBox);
		connect(formatGroup, &QButtonGroup::idClicked, this, [this](int) {
			showName();
			changed();
		});

		/* Tamanho: igual à transmissão ou 720p (o "gravar em outra resolução"). */
		auto *sizeBox = new QVBoxLayout();
		sizeGroup = chipRow(sizeBox, {moduleText("Out.SizeSame"), moduleText("Out.Size720")});
		recForm->addRow(moduleText("Out.SizeTitle"), sizeBox);

		vertical = new QCheckBox(moduleText("Out.RecordVertical"), recordBox);
		vertical->setChecked(pl_vertical_pref("record"));
		recForm->addRow(QString(), vertical);

		addSom(recForm, recordBox);
		addReplay(recForm, recordBox);

		auto *fix = new QPushButton(moduleText("Out.Fix"), recordBox);
		auto *fixRow = new QHBoxLayout();
		fixRow->addWidget(fix);
		fixRow->addStretch(1);
		recForm->addRow(moduleText("Out.Stuck"), fixRow);
		rec->addLayout(recForm);
		/* O que é raro na gravação vai para as gavetas do Avançado. */
		addRecordExtras(advLayout, advanced);
		sizeGroup->button(rescaleOn->isChecked() ? 1 : 0)->setChecked(true);
		connect(sizeGroup, &QButtonGroup::idClicked, this, [this](int i) {
			rescaleOn->setChecked(i == 1);
			if (i == 1 && rescaleRes) {
				rescaleRes->setCurrentText(QStringLiteral("1280x720"));
			}
			changed();
		});
		showName();

		connect(change, &QPushButton::clicked, this, [this]() {
			QString dir = QFileDialog::getExistingDirectory(this, moduleText("Out.Folder"), out.recPath);
			if (!dir.isEmpty()) {
				out.recPath = dir;
				path->setText(QDir::toNativeSeparators(dir));
				changed();
			}
		});
		connect(open, &QPushButton::clicked, this,
			[this]() { QDesktopServices::openUrl(QUrl::fromLocalFile(out.recPath)); });
		connect(vertical, &QCheckBox::toggled, this, [this](bool) { changed(); });
		connect(fix, &QPushButton::clicked, this, []() {
			if (QObject *main = static_cast<QObject *>(obs_frontend_get_main_window())) {
				QMetaObject::invokeMethod(main, "on_actionRemux_triggered", Qt::QueuedConnection);
			}
		});
	}

	QWidget *recordPart() const { return recordBox; }
	QWidget *advancedPart() const { return advanced; }

	/* O Conferir já gravou esta qualidade ("Usar Alta"): só mostra, sem marcar como mudada. */
	void qualitySaved(int kbps)
	{
		out.kbps = kbps;
		QSignalBlocker block(bitrate);
		bitrate->setValue(kbps);
		showQuality();
	}

	void commit()
	{
		/* 02/12: as opções a mais (atraso, volta sozinha, rede, últimos minutos, nomes, faixas...);
		 * antes do writeOut, que grava o perfil e refaz as saídas. */
		for (auto &save : extraSaves) {
			save();
		}
		/* Tamanho só da gravação e gravação personalizada só existem no modo completo da saída. */
		/* Som gravado com faixa a mais: os nomes e as faixas com a qualidade da live também pedem o modo
		 * completo. */
		PlFaixasEscolha som = somEscolhido();
		if (((rescaleOn && rescaleOn->isChecked()) || (customOn && customOn->isChecked()) ||
		     pl_faixas_tem_extra(som)) &&
		    !outAdvanced()) {
			switchToAdvanced();
		}
		pl_faixas_gravar(som);
		out.kbps = bitrate->value();
		out.encoderId = encoder->currentData().toString();
		out.preset = preset->currentData().toString();
		out.audio = audio->currentData().toInt();
		out.recQuality = recGroup->checkedId() < 0 ? 1 : recGroup->checkedId();
		if (formatGroup->checkedId() >= 0) {
			out.recFormat = formatGroup->checkedId() == 1 ? QStringLiteral("mkv")
								      : QStringLiteral("hybrid_mp4");
		}
		writeOut(out);
		pl_vertical_set_pref("record", vertical->isChecked());
	}

private:
	QLabel *sectionTitle(const QString &text)
	{
		auto *label = new QLabel(text, this);
		label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px; letter-spacing: 1px;"));
		return label;
	}

	/* ---------- 02/12: o resto da aba Saída antiga, no nosso layout ---------- */

	std::vector<std::function<void()>> extraSaves;

	static bool profileBool(const char *section, const char *key, bool fallback)
	{
		config_t *p = obs_frontend_get_profile_config();
		if (!p) {
			return fallback;
		}
		return config_has_user_value(p, section, key) || !fallback ? config_get_bool(p, section, key)
									   : fallback;
	}

	static int profileInt(const char *section, const char *key, int fallback)
	{
		config_t *p = obs_frontend_get_profile_config();
		if (!p) {
			return fallback;
		}
		int value = (int)config_get_int(p, section, key);
		return config_has_user_value(p, section, key) || value != 0 ? value : fallback;
	}

	QCheckBox *extraBool(QFormLayout *form, QWidget *parent, const char *section, const char *key, const char *text,
			     bool fallback = false)
	{
		auto *box = new QCheckBox(moduleText(text), parent);
		box->setChecked(profileBool(section, key, fallback));
		box->setStyleSheet(QStringLiteral("QCheckBox { color: #F2F2F2; }"));
		form->addRow(QString(), box);
		connect(box, &QCheckBox::toggled, this, [this](bool) { changed(); });
		extraSaves.push_back([box, section, key]() {
			if (config_t *p = obs_frontend_get_profile_config()) {
				config_set_bool(p, section, key, box->isChecked());
			}
		});
		return box;
	}

	QSpinBox *extraInt(QFormLayout *form, QWidget *parent, const char *section, const char *key, const char *title,
			   int minimum, int maximum, const QString &suffix, int fallback = 0)
	{
		auto *spin = new QSpinBox(parent);
		spin->setRange(minimum, maximum);
		spin->setSuffix(suffix);
		spin->setValue(profileInt(section, key, fallback));
		spin->setMaximumWidth(160);
		form->addRow(moduleText(title), spin);
		connect(spin, &QSpinBox::valueChanged, this, [this](int) { changed(); });
		extraSaves.push_back([spin, section, key]() {
			if (config_t *p = obs_frontend_get_profile_config()) {
				config_set_int(p, section, key, spin->value());
			}
		});
		return spin;
	}

	QLineEdit *extraText(QFormLayout *form, QWidget *parent, const char *section, const char *key,
			     const char *title)
	{
		config_t *p = obs_frontend_get_profile_config();
		const char *raw = p ? config_get_string(p, section, key) : nullptr;
		auto *edit = new QLineEdit(QString::fromUtf8(raw ? raw : ""), parent);
		form->addRow(moduleText(title), edit);
		connect(edit, &QLineEdit::textEdited, this, [this](const QString &) { changed(); });
		extraSaves.push_back([edit, section, key]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_string(c, section, key, edit->text().toUtf8().constData());
			}
		});
		return edit;
	}

	QComboBox *extraChoice(QFormLayout *form, QWidget *parent, const char *section, const char *key,
			       const char *title, const std::vector<std::pair<QString, QString>> &items)
	{
		config_t *p = obs_frontend_get_profile_config();
		const char *raw = p ? config_get_string(p, section, key) : nullptr;
		QString start = QString::fromUtf8(raw ? raw : "");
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
		form->addRow(moduleText(title), combo);
		connect(combo, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		extraSaves.push_back([combo, section, key]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_string(c, section, key,
						  combo->currentData().toString().toUtf8().constData());
			}
		});
		return combo;
	}

	QLabel *extraHint(QFormLayout *form, QWidget *parent, const char *text)
	{
		auto *label = new QLabel(moduleText(text), parent);
		label->setWordWrap(true);
		label->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		/* 10/12 (varredura): sem frase de ajuda, a linha nem entra */
		if (!label->text().isEmpty()) {
			form->addRow(QString(), label);
		} else {
			label->hide();
		}
		return label;
	}

	QLabel *extraTitle(QFormLayout *form, QWidget *parent, const char *text)
	{
		auto *label = new QLabel(moduleText(text), parent);
		label->setStyleSheet(
			QStringLiteral("color: #8C8C8C; font-size: 11px; letter-spacing: 1px; padding-top: 8px;"));
		form->addRow(label);
		return label;
	}

	/* Som gravado (etapa 3): Transmissão sempre; Só a Mesa; Pastor separado; outros canais ou grupos. */
	void addSom(QFormLayout *form, QWidget *parent)
	{
		canais = pl_faixas_canais();
		PlFaixasEscolha e = pl_faixas_ler();
		auto *box = new QVBoxLayout();
		box->setSpacing(6);
		auto *live = new QCheckBox(moduleText("Rec.Live"), parent);
		live->setChecked(true);
		live->setEnabled(false);
		box->addWidget(live);
		mesaBox = new QCheckBox(moduleText("Rec.Mesa"), parent);
		mesaBox->setChecked(e.mesa);
		box->addWidget(mesaBox);
		auto *pastorRow = new QHBoxLayout();
		pastorBox = new QCheckBox(moduleText("Rec.Pastor"), parent);
		pastorBox->setChecked(!e.pastor.empty());
		pastorCombo = new QComboBox(parent);
		fillChannels(pastorCombo, e.pastor);
		pastorRow->addWidget(pastorBox);
		pastorRow->addWidget(pastorCombo, 1);
		box->addLayout(pastorRow);
		outrosBox = new QVBoxLayout();
		outrosBox->setSpacing(6);
		box->addLayout(outrosBox);
		addOutro = new QPushButton(moduleText("Rec.AddOther"), parent);
		addOutro->setFlat(true);
		addOutro->setCursor(Qt::PointingHandCursor);
		addOutro->setStyleSheet(
			QStringLiteral("QPushButton { color: #A8A8A8; border: none; text-align: left; padding: 2px 0; }"
				       "QPushButton:hover { color: #F2F2F2; }"));
		auto *addRow = new QHBoxLayout();
		addRow->addWidget(addOutro);
		addRow->addStretch(1);
		box->addLayout(addRow);
		form->addRow(moduleText("Rec.Title"), box);
		for (const std::string &id : e.outros) {
			addOtherRow(id);
		}
		showSom();

		connect(mesaBox, &QCheckBox::toggled, this, [this](bool) {
			showSom();
			changed();
		});
		connect(pastorBox, &QCheckBox::toggled, this, [this](bool) {
			showSom();
			changed();
		});
		connect(pastorCombo, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		connect(addOutro, &QPushButton::clicked, this, [this]() {
			addOtherRow(std::string());
			showSom();
			changed();
		});
	}

	void fillChannels(QComboBox *combo, const std::string &want)
	{
		for (const PlFaixaCanal &c : canais) {
			combo->addItem(QString::fromStdString(c.nome), QString::fromStdString(c.id));
		}
		int at = combo->findData(QString::fromStdString(want));
		combo->setCurrentIndex(at >= 0 ? at : 0);
	}

	void addOtherRow(const std::string &id)
	{
		auto *row = new QWidget(recordBox);
		auto *layout = new QHBoxLayout(row);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *combo = new QComboBox(row);
		fillChannels(combo, id);
		auto *remove = new QPushButton(moduleText("Rec.Remove"), row);
		remove->setFlat(true);
		remove->setStyleSheet(
			QStringLiteral("QPushButton { color: #A8A8A8; border: none; padding: 2px 6px; }"));
		layout->addWidget(combo, 1);
		layout->addWidget(remove);
		outrosBox->addWidget(row);
		outros.push_back(combo);
		connect(combo, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		connect(remove, &QPushButton::clicked, this, [this, row, combo]() {
			outros.erase(std::remove(outros.begin(), outros.end(), combo), outros.end());
			row->deleteLater();
			showSom();
			changed();
		});
	}

	void showSom()
	{
		bool temCanal = !canais.empty();
		pastorBox->setEnabled(temCanal);
		pastorCombo->setEnabled(temCanal && pastorBox->isChecked());
		int usadas = (mesaBox->isChecked() ? 1 : 0) + (pastorBox->isChecked() ? 1 : 0) + (int)outros.size();
		addOutro->setVisible(temCanal && usadas < PL_FAIXAS_LIVRES);
	}

	PlFaixasEscolha somEscolhido() const
	{
		PlFaixasEscolha e;
		e.mesa = mesaBox->isChecked();
		if (pastorBox->isChecked() && pastorCombo->currentIndex() >= 0) {
			e.pastor = pastorCombo->currentData().toString().toStdString();
		}
		for (QComboBox *combo : outros) {
			std::string id = combo->currentData().toString().toStdString();
			if (!id.empty() && id != e.pastor &&
			    std::find(e.outros.begin(), e.outros.end(), id) == e.outros.end()) {
				e.outros.push_back(id);
			}
		}
		return e;
	}

	/* Uma gaveta fechada do Avançado: o título com a setinha; clicar abre. */
	QFormLayout *drawer(QVBoxLayout *into, QWidget *parent, const char *title)
	{
		auto *head = new QToolButton(parent);
		head->setText(moduleText(title));
		head->setCheckable(true);
		head->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		head->setArrowType(Qt::RightArrow);
		head->setStyleSheet(QStringLiteral(
			"QToolButton { border: none; color: #F2F2F2; font-weight: 600; padding: 8px 0 4px 0; }"));
		into->addWidget(head);
		auto *box = new QWidget(parent);
		auto *form = new QFormLayout(box);
		form->setContentsMargins(20, 0, 0, 8);
		box->hide();
		into->addWidget(box);
		connect(head, &QToolButton::toggled, this, [head, box](bool open) {
			head->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
			box->setVisible(open);
		});
		return form;
	}

	/* Escolhas em pílulas, uma do lado da outra (só uma marcada). */
	QButtonGroup *chipRow(QVBoxLayout *into, const QStringList &labels)
	{
		auto *row = new QHBoxLayout();
		row->setSpacing(6);
		auto *group = new QButtonGroup(this);
		for (int i = 0; i < labels.size(); i++) {
			auto *b = new QPushButton(labels[i], this);
			b->setCheckable(true);
			b->setMinimumHeight(30);
			b->setStyleSheet(QStringLiteral(
				"QPushButton{background:#232323;color:#F2F2F2;border:1px solid #3A3A3A;border-radius:15px;padding:4px 14px;}"
				"QPushButton:checked{background:#FFFFFF;color:#141414;border-color:#FFFFFF;}"));
			group->addButton(b, i);
			row->addWidget(b);
		}
		row->addStretch(1);
		into->addLayout(row);
		return group;
	}

	/* O exemplo do nome ("Culto de Domingo 2026-12-20 19-00.mp4") e o campo do Personalizado. */
	void showName()
	{
		static const char *modes[3] = {"culto", "date", "custom"};
		int at = std::clamp(nameGroup->checkedId(), 0, 2);
		customName->setVisible(at == 2);
		customHint->setVisible(at == 2 && !customHint->text().isEmpty());
		QString format = recNameFormat(QString::fromUtf8(modes[at]), customName->text());
		const char *ext = formatGroup->checkedId() == 1 ? "mkv" : "mp4";
		char *name = os_generate_formatted_filename(ext, true, format.toUtf8().constData());
		example->setText(QString::fromUtf8(name ? name : ""));
		bfree(name);
	}

	/* Replay: ligar e quanto tempo guarda (15, 30 ou 60 s). */
	void addReplay(QFormLayout *form, QWidget *parent)
	{
		const char *section = outAdvanced() ? "AdvOut" : "SimpleOutput";
		auto *box = new QVBoxLayout();
		box->setSpacing(6);
		auto *on = new QCheckBox(moduleText("Out.ReplayOn"), parent);
		on->setChecked(profileBool(section, "RecRB", false));
		on->setStyleSheet(QStringLiteral("QCheckBox { color: #F2F2F2; }"));
		box->addWidget(on);
		QButtonGroup *time =
			chipRow(box, {QStringLiteral("15 s"), QStringLiteral("30 s"), QStringLiteral("60 s")});
		static const int seconds[3] = {15, 30, 60};
		int now = profileInt(section, "RecRBTime", 20);
		for (int i = 0; i < 3; i++) {
			if (seconds[i] == now) {
				time->button(i)->setChecked(true);
			}
		}
		auto *hint = new QLabel(moduleText("Out.ReplayHint"), parent);
		hint->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px;"));
		hint->setVisible(!hint->text().isEmpty());
		box->addWidget(hint);
		form->addRow(moduleText("Out.ReplayTitle"), box);
		auto showOn = [on, time, hint]() {
			for (QAbstractButton *b : time->buttons()) {
				b->setEnabled(on->isChecked());
			}
			hint->setEnabled(on->isChecked());
			/* Ligou sem tempo escolhido: 30 s. */
			if (on->isChecked() && time->checkedId() < 0) {
				time->button(1)->setChecked(true);
			}
		};
		showOn();
		connect(on, &QCheckBox::toggled, this, [this, showOn](bool) {
			showOn();
			changed();
		});
		connect(time, &QButtonGroup::idClicked, this, [this](int) { changed(); });
		extraSaves.push_back([on, time, section]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_bool(c, section, "RecRB", on->isChecked());
				if (time->checkedId() >= 0) {
					config_set_int(c, section, "RecRBTime", seconds[time->checkedId()]);
				}
			}
		});
	}

	/* Avançado › Quando a internet falha, Atraso e Rede (a nossa transmissão lê de "SomunOut"). */
	void addStreamExtras(QVBoxLayout *into, QWidget *parent)
	{
		QFormLayout *form = drawer(into, parent, "Out.DrawerNet");
		extraBool(form, parent, "SomunOut", "Reconnect", "Out.Reconnect", true);
		extraInt(form, parent, "SomunOut", "RetryDelay", "Out.RetryDelay", 1, 30, QStringLiteral(" s"), 10);
		extraInt(form, parent, "SomunOut", "MaxRetries", "Out.MaxRetries", 1, 10000, QString(), 20);
		extraBool(form, parent, "Output", "DynamicBitrate", "Out.DynBitrate");
#ifdef _WIN32
		extraBool(form, parent, "Output", "LowLatencyEnable", "Out.LowLatency");
		extraBool(form, parent, "Output", "NewSocketLoopEnable", "Out.NewSocket");
#endif

		form = drawer(into, parent, "Out.DrawerDelay");
		extraBool(form, parent, "Output", "DelayEnable", "Out.Delay");
		extraInt(form, parent, "Output", "DelaySec", "Out.DelaySec", 1, 1800, QStringLiteral(" s"), 20);
		extraBool(form, parent, "Output", "DelayPreserve", "Out.DelayPreserve", true);
		extraHint(form, parent, "Out.DelayHint");

		form = drawer(into, parent, "Out.DrawerNetwork");
		std::vector<std::pair<QString, QString>> addresses = {
			{moduleText("Out.BindDefault"), QStringLiteral("default")}};
		obs_properties_t *props = obs_get_output_properties("rtmp_output");
		obs_property_t *bind = props ? obs_properties_get(props, "bind_ip") : nullptr;
		for (size_t i = 0; bind && i < obs_property_list_item_count(bind); i++) {
			QString value = QString::fromUtf8(obs_property_list_item_string(bind, i));
			if (value != QStringLiteral("default")) {
				addresses.emplace_back(QString::fromUtf8(obs_property_list_item_name(bind, i)), value);
			}
		}
		if (props) {
			obs_properties_destroy(props);
		}
		extraChoice(form, parent, "Output", "BindIP", "Out.BindIP", addresses);
		extraChoice(form, parent, "Output", "IPFamily", "Out.IPFamily",
			    {{moduleText("Out.IPBoth"), QStringLiteral("IPv4+IPv6")},
			     {QStringLiteral("IPv4"), QStringLiteral("IPv4")},
			     {QStringLiteral("IPv6"), QStringLiteral("IPv6")}});
		extraHint(form, parent, "Out.NetworkHint");
	}

	/* Avançado › Arquivos de gravação e Gravação personalizada. */
	void addRecordExtras(QVBoxLayout *into, QWidget *parent)
	{
		bool advancedMode = outAdvanced();
		const char *section = advancedMode ? "AdvOut" : "SimpleOutput";
		QFormLayout *form = drawer(into, parent, "Out.DrawerFiles");
		QWidget *box = parent;

		/* Dividir a gravação: só existe no modo de saída avançado. */
		if (advancedMode) {
			extraBool(form, box, "AdvOut", "RecSplitFile", "Out.Split");
			extraChoice(form, box, "AdvOut", "RecSplitFileType", "Out.SplitType",
				    {{moduleText("Out.SplitTime"), QStringLiteral("Time")},
				     {moduleText("Out.SplitSize"), QStringLiteral("Size")},
				     {moduleText("Out.SplitManual"), QStringLiteral("Manual")}});
			extraInt(form, box, "AdvOut", "RecSplitFileTime", "Out.SplitMinutes", 1, 525600,
				 QStringLiteral(" min"), 15);
			extraInt(form, box, "AdvOut", "RecSplitFileSize", "Out.SplitMegs", 20, 8192000,
				 QStringLiteral(" MB"), 2048);
		}
		extraBool(form, box, "Output", "OverwriteIfExists", "Out.Overwrite");
		extraInt(form, box, section, "RecRBSize", "Out.ReplaySize", 10, 32768, QStringLiteral(" MB"), 512);
		extraText(form, box, "SimpleOutput", "RecRBPrefix", "Out.ReplayPrefix");
		extraText(form, box, "SimpleOutput", "RecRBSuffix", "Out.ReplaySuffix");
		addRescale(form, box);

		addCustomRecording(drawer(into, parent, "Out.DrawerCustom"), parent);
	}

	/* Do modo simples para o completo: leva junto o que a pessoa já tinha escolhido na gravação. */
	static void switchToAdvanced()
	{
		config_t *p = obs_frontend_get_profile_config();
		if (!p) {
			return;
		}
		const char *pairs[][2] = {{"RecRB", "RecRB"},
					  {"RecRBTime", "RecRBTime"},
					  {"RecRBSize", "RecRBSize"},
					  {"FileNameWithoutSpace", "RecFileNameWithoutSpace"},
					  {"RecTracks", "RecTracks"}};
		for (const auto &pair : pairs) {
			const char *value = config_get_string(p, "SimpleOutput", pair[0]);
			if (value && *value) {
				config_set_string(p, "AdvOut", pair[1], value);
			}
		}
		config_set_string(p, "Output", "Mode", "Advanced");
	}

	/* Lista que aceita digitar: grava o valor do item escolhido ou o texto digitado. */
	QComboBox *extraEditable(QFormLayout *form, QWidget *parent, const char *section, const char *key,
				 const char *title, const std::vector<std::pair<QString, QString>> &items,
				 const QString &fallback = QString())
	{
		config_t *p = obs_frontend_get_profile_config();
		const char *raw = p ? config_get_string(p, section, key) : nullptr;
		QString start = raw && *raw ? QString::fromUtf8(raw) : fallback;
		auto *combo = new QComboBox(parent);
		combo->setEditable(true);
		for (const auto &item : items) {
			combo->addItem(item.first, item.second);
		}
		int at = combo->findData(start);
		if (at >= 0) {
			combo->setCurrentIndex(at);
		} else {
			combo->setCurrentText(start);
		}
		form->addRow(moduleText(title), combo);
		connect(combo, &QComboBox::currentTextChanged, this, [this](const QString &) { changed(); });
		extraSaves.push_back([combo, section, key]() {
			int index = combo->currentIndex();
			QString value = index >= 0 && combo->itemText(index) == combo->currentText()
						? combo->itemData(index).toString()
						: combo->currentText().trimmed();
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_string(c, section, key, value.toUtf8().constData());
			}
		});
		return combo;
	}

	/* Seis caixinhas, uma por faixa de som (um bit por faixa). */
	void extraTrackBits(QFormLayout *form, QWidget *parent, const char *section, const char *key, const char *title)
	{
		config_t *p = obs_frontend_get_profile_config();
		int bits = p ? (int)config_get_int(p, section, key) : 1;
		auto *row = new QHBoxLayout();
		std::vector<QCheckBox *> boxes;
		for (int i = 0; i < 6; i++) {
			auto *t = new QCheckBox(QString::number(i + 1), parent);
			t->setChecked((bits & (1 << i)) != 0);
			t->setStyleSheet(QStringLiteral("QCheckBox { color: #F2F2F2; }"));
			connect(t, &QCheckBox::toggled, this, [this](bool) { changed(); });
			row->addWidget(t);
			boxes.push_back(t);
		}
		row->addStretch(1);
		form->addRow(moduleText(title), row);
		extraSaves.push_back([boxes, section, key]() {
			int value = 0;
			for (size_t i = 0; i < boxes.size(); i++) {
				if (boxes[i]->isChecked()) {
					value |= 1 << i;
				}
			}
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_int(c, section, key, value ? value : 1);
			}
		});
	}

	static std::vector<std::pair<QString, QString>> sizeItems()
	{
		std::vector<std::pair<QString, QString>> items;
		for (const char *size : {"1920x1080", "1600x900", "1280x720", "960x540", "854x480", "640x360"}) {
			items.emplace_back(QString::fromUtf8(size), QString::fromUtf8(size));
		}
		return items;
	}

	/* Gravar num tamanho diferente da imagem (a escolha "720p (menor)" da aba Gravação). */
	void addRescale(QFormLayout *form, QWidget *parent)
	{
		int filter = profileInt("AdvOut", "RecRescaleFilter", OBS_SCALE_DISABLE);
		rescaleOn = new QCheckBox(parent);
		rescaleOn->setChecked(outAdvanced() && filter != OBS_SCALE_DISABLE);
		rescaleOn->hide();
		QCheckBox *on = rescaleOn;
		extraSaves.push_back([on, filter]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				int value = on->isChecked()
						    ? (filter != OBS_SCALE_DISABLE ? filter : (int)OBS_SCALE_BICUBIC)
						    : (int)OBS_SCALE_DISABLE;
				config_set_int(c, "AdvOut", "RecRescaleFilter", value);
			}
		});
		rescaleRes = extraEditable(form, parent, "AdvOut", "RecRescaleRes", "Out.RescaleSize", sizeItems(),
					   QStringLiteral("1280x720"));
	}

	/* Gravação personalizada (FFmpeg): outro formato, outro codificador ou mandar para um endereço. */
	void addCustomRecording(QFormLayout *form, QWidget *parent)
	{
		config_t *p = obs_frontend_get_profile_config();
		const char *type = p ? config_get_string(p, "AdvOut", "RecType") : nullptr;
		customOn = new QCheckBox(moduleText("Out.FFOn"), parent);
		customOn->setChecked(outAdvanced() && type && strcmp(type, "FFmpeg") == 0);
		customOn->setStyleSheet(QStringLiteral("QCheckBox { color: #F2F2F2; }"));
		form->addRow(QString(), customOn);
		extraHint(form, parent, "Out.FFHint");
		QCheckBox *on = customOn;
		extraSaves.push_back([on]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_string(c, "AdvOut", "RecType", on->isChecked() ? "FFmpeg" : "Standard");
			}
		});

		auto *ff = new QWidget(parent);
		auto *ffForm = new QFormLayout(ff);
		ffForm->setContentsMargins(0, 0, 0, 0);
		form->addRow(ff);
		ff->setVisible(customOn->isChecked());
		connect(customOn, &QCheckBox::toggled, this, [this, ff](bool open) {
			ff->setVisible(open);
			changed();
		});

		/* Para onde: arquivo numa pasta ou um endereço de rede. */
		auto *target = new QComboBox(ff);
		target->addItem(moduleText("Out.FFToFile"), true);
		target->addItem(moduleText("Out.FFToUrl"), false);
		target->setCurrentIndex(profileBool("AdvOut", "FFOutputToFile", true) ? 0 : 1);
		ffForm->addRow(moduleText("Out.FFTarget"), target);
		connect(target, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		extraSaves.push_back([target]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_bool(c, "AdvOut", "FFOutputToFile", target->currentData().toBool());
			}
		});

		const char *rawPath = p ? config_get_string(p, "AdvOut", "FFFilePath") : nullptr;
		QString startPath = rawPath && *rawPath ? QString::fromUtf8(rawPath) : out.recPath;
		auto *pathEdit = new QLineEdit(QDir::toNativeSeparators(startPath), ff);
		pathEdit->setReadOnly(true);
		auto *pick = new QPushButton(moduleText("Out.Change"), ff);
		auto *pathRow = new QHBoxLayout();
		pathRow->addWidget(pathEdit, 1);
		pathRow->addWidget(pick);
		ffForm->addRow(moduleText("Out.Folder"), pathRow);
		connect(pick, &QPushButton::clicked, this, [this, pathEdit]() {
			QString dir = QFileDialog::getExistingDirectory(this, moduleText("Out.Folder"),
									QDir::fromNativeSeparators(pathEdit->text()));
			if (!dir.isEmpty()) {
				pathEdit->setText(QDir::toNativeSeparators(dir));
				changed();
			}
		});
		extraSaves.push_back([pathEdit]() {
			if (config_t *c = obs_frontend_get_profile_config()) {
				QString dir = QDir::fromNativeSeparators(pathEdit->text());
				config_set_string(c, "AdvOut", "FFFilePath", dir.toUtf8().constData());
			}
		});
		QLineEdit *url = extraText(ffForm, ff, "AdvOut", "FFURL", "Out.FFUrl");
		url->setPlaceholderText(QStringLiteral("udp://… / srt://… / rtmp://…"));
		auto showTarget = [target, pathEdit, pick, url]() {
			bool file = target->currentData().toBool();
			pathEdit->setEnabled(file);
			pick->setEnabled(file);
			url->setEnabled(!file);
		};
		connect(target, &QComboBox::currentIndexChanged, this, [showTarget](int) { showTarget(); });
		showTarget();

		/* Formato do arquivo (nome no FFmpeg, tipo e extensão). */
		struct Format {
			const char *label, *name, *mime, *ext;
		};
		static const Format formats[] = {{"MP4", "mp4", "video/mp4", "mp4"},
						 {"MKV (Matroska)", "matroska", "video/x-matroska", "mkv"},
						 {"MOV (QuickTime)", "mov", "video/quicktime", "mov"},
						 {"FLV", "flv", "video/x-flv", "flv"},
						 {"MPEG-TS", "mpegts", "video/MP2T", "ts"},
						 {"WebM", "webm", "video/webm", "webm"},
						 {"AVI", "avi", "video/x-msvideo", "avi"},
						 {"MP3 (só som)", "mp3", "audio/mpeg", "mp3"},
						 {"WAV (só som)", "wav", "audio/x-wav", "wav"}};
		auto *formatBox = new QComboBox(ff);
		const char *nowFormat = p ? config_get_string(p, "AdvOut", "FFFormat") : nullptr;
		int formatAt = 0;
		for (int i = 0; i < (int)(sizeof(formats) / sizeof(formats[0])); i++) {
			formatBox->addItem(QString::fromUtf8(formats[i].label), i);
			if (nowFormat && strcmp(nowFormat, formats[i].name) == 0) {
				formatAt = i;
			}
		}
		formatBox->setCurrentIndex(formatAt);
		ffForm->addRow(moduleText("Out.Format"), formatBox);
		connect(formatBox, &QComboBox::currentIndexChanged, this, [this](int) { changed(); });
		extraSaves.push_back([formatBox]() {
			const Format &chosen = formats[std::clamp(formatBox->currentData().toInt(), 0,
								  (int)(sizeof(formats) / sizeof(formats[0])) - 1)];
			if (config_t *c = obs_frontend_get_profile_config()) {
				config_set_string(c, "AdvOut", "FFFormat", chosen.name);
				config_set_string(c, "AdvOut", "FFFormatMimeType", chosen.mime);
				config_set_string(c, "AdvOut", "FFExtension", chosen.ext);
			}
		});
		extraText(ffForm, ff, "AdvOut", "FFMCustom", "Out.FFMuxer");

		/* Imagem. */
		extraTitle(ffForm, ff, "Out.FFVideoTitle");
		extraEditable(ffForm, ff, "AdvOut", "FFVEncoder", "Out.FFEncoder",
			      {{moduleText("Out.FFDefault"), QString()},
			       {QStringLiteral("H.264 (libx264)"), QStringLiteral("libx264")},
			       {QStringLiteral("H.264 NVIDIA (h264_nvenc)"), QStringLiteral("h264_nvenc")},
			       {QStringLiteral("H.264 Intel (h264_qsv)"), QStringLiteral("h264_qsv")},
			       {QStringLiteral("H.264 AMD (h264_amf)"), QStringLiteral("h264_amf")},
			       {QStringLiteral("HEVC NVIDIA (hevc_nvenc)"), QStringLiteral("hevc_nvenc")},
			       {QStringLiteral("VP9 (libvpx-vp9)"), QStringLiteral("libvpx-vp9")},
			       {QStringLiteral("AV1 (libsvtav1)"), QStringLiteral("libsvtav1")},
			       {QStringLiteral("ProRes (prores_ks)"), QStringLiteral("prores_ks")},
			       {QStringLiteral("MPEG-4 (mpeg4)"), QStringLiteral("mpeg4")}});
		extraInt(ffForm, ff, "AdvOut", "FFVBitrate", "Out.FFVBitrate", 0, 1000000, QStringLiteral(" kb/s"),
			 6000);
		extraInt(ffForm, ff, "AdvOut", "FFVGOPSize", "Out.FFGop", 0, 1000000, QString(), 250);
		extraText(ffForm, ff, "AdvOut", "FFVCustom", "Out.FFVCustom");
		extraBool(ffForm, ff, "AdvOut", "FFRescale", "Out.FFRescale");
		extraEditable(ffForm, ff, "AdvOut", "FFRescaleRes", "Out.RescaleSize", sizeItems(),
			      QStringLiteral("1280x720"));
		extraBool(ffForm, ff, "AdvOut", "FFIgnoreCompat", "Out.FFIgnoreCompat");

		/* Som. */
		extraTitle(ffForm, ff, "Out.FFAudioTitle");
		extraEditable(ffForm, ff, "AdvOut", "FFAEncoder", "Out.FFEncoder",
			      {{moduleText("Out.FFDefault"), QString()},
			       {QStringLiteral("AAC (aac)"), QStringLiteral("aac")},
			       {QStringLiteral("Opus (libopus)"), QStringLiteral("libopus")},
			       {QStringLiteral("MP3 (libmp3lame)"), QStringLiteral("libmp3lame")},
			       {QStringLiteral("FLAC (flac)"), QStringLiteral("flac")},
			       {QStringLiteral("WAV 16 bits (pcm_s16le)"), QStringLiteral("pcm_s16le")}});
		extraInt(ffForm, ff, "AdvOut", "FFABitrate", "Out.FFABitrate", 0, 10000, QStringLiteral(" kb/s"), 160);
		extraTrackBits(ffForm, ff, "AdvOut", "FFAudioMixes", "Out.Tracks");
		extraText(ffForm, ff, "AdvOut", "FFACustom", "Out.FFACustom");
		extraBool(ffForm, ff, "AdvOut", "FFFileNameWithoutSpace", "Out.NoSpace");
	}

	/* Um pedaço da escolha (Leve | Boa | Alta): o marcado fica branco com letra preta. */
	QPushButton *segment(const QString &text, int index, int count)
	{
		auto *b = new QPushButton(text, this);
		b->setCheckable(true);
		b->setMinimumHeight(46);
		QString corners =
			index == 0 ? QStringLiteral("border-top-left-radius:8px;border-bottom-left-radius:8px;")
			: index == count - 1
				? QStringLiteral("border-top-right-radius:8px;border-bottom-right-radius:8px;")
				: QString();
		b->setStyleSheet(
			QStringLiteral(
				"QPushButton{background:#232323;color:#F2F2F2;border:1px solid #3A3A3A;border-radius:0;%1padding:4px 6px;}"
				"QPushButton:checked{background:#FFFFFF;color:#141414;}")
				.arg(corners));
		return b;
	}

	void fillPresets(const QString &want)
	{
		QSignalBlocker block(preset);
		preset->clear();
		QString id = encoder->currentData().toString();
		QString key = presetKey(id);
		obs_properties_t *props = key.isEmpty() ? nullptr : obs_get_encoder_properties(id.toUtf8().constData());
		obs_property_t *p = props ? obs_properties_get(props, key.toUtf8().constData()) : nullptr;
		if (p && obs_property_get_type(p) == OBS_PROPERTY_LIST) {
			for (size_t i = 0; i < obs_property_list_item_count(p); i++) {
				preset->addItem(QString::fromUtf8(obs_property_list_item_name(p, i)),
						QString::fromUtf8(obs_property_list_item_string(p, i)));
			}
		}
		if (props) {
			obs_properties_destroy(props);
		}
		QString value = want;
		if (value.isEmpty()) {
			obs_data_t *defaults = obs_encoder_defaults(id.toUtf8().constData());
			if (defaults && !key.isEmpty()) {
				value = QString::fromUtf8(obs_data_get_string(defaults, key.toUtf8().constData()));
			}
			obs_data_release(defaults);
		}
		int at = preset->findData(value);
		preset->setCurrentIndex(at >= 0 ? at : 0);
		preset->setEnabled(preset->count() > 0);
	}

	void showQuality()
	{
		int kbps = bitrate->value(), at = -1;
		for (int i = 0; i < 3; i++) {
			if (QUALITY_KBPS[i] == kbps) {
				at = i;
			}
		}
		qualityGroup->setExclusive(false);
		for (int i = 0; i < 3; i++) {
			qualityGroup->button(i)->setChecked(i == at);
		}
		qualityGroup->setExclusive(true);
		const char *hints[3] = {"Out.LightHint", "Out.GoodHint", "Out.HighHint"};
		qualityHint->setText(at >= 0 ? moduleText(hints[at])
					     : moduleText("Out.Custom").arg(mbps(kbps).replace('.', ',')));
	}

	std::function<void()> changed;
	OutSettings out;
	QButtonGroup *qualityGroup = nullptr;
	QButtonGroup *recGroup = nullptr;
	QLabel *qualityHint = nullptr;
	QSpinBox *bitrate = nullptr;
	QComboBox *encoder = nullptr;
	QComboBox *preset = nullptr;
	QComboBox *audio = nullptr;
	QWidget *advanced = nullptr;
	QWidget *recordBox = nullptr;
	QLineEdit *path = nullptr;
	QVBoxLayout *advLayout = nullptr;
	QButtonGroup *nameGroup = nullptr;
	QButtonGroup *formatGroup = nullptr;
	QButtonGroup *sizeGroup = nullptr;
	QLineEdit *customName = nullptr;
	QLabel *customHint = nullptr;
	QLabel *example = nullptr;
	QComboBox *rescaleRes = nullptr;
	std::vector<PlFaixaCanal> canais;
	QCheckBox *mesaBox = nullptr;
	QCheckBox *pastorBox = nullptr;
	QComboBox *pastorCombo = nullptr;
	QVBoxLayout *outrosBox = nullptr;
	QPushButton *addOutro = nullptr;
	std::vector<QComboBox *> outros;
	QCheckBox *vertical = nullptr;
	QCheckBox *rescaleOn = nullptr;
	QCheckBox *customOn = nullptr;
};

/*
 * Parte G5: o Wi-Fi dos celulares, para o Conferir. Cada fonte "Celular": sinal bom ou fraco (ping
 * pelo canal de controle e pausas na imagem), Mb/s e o total que eles usam do roteador. Quantos o
 * roteador aguenta é só estimado: vários celulares fracos ao mesmo tempo = Wi-Fi no limite.
 */
QString wifiText()
{
	struct Phone {
		QString name;
		pl_phone_status status;
	};
	std::vector<Phone> phones;
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			if (pl_phone_is_source(source)) {
				Phone phone;
				phone.name = QString::fromUtf8(obs_source_get_name(source));
				if (pl_phone_get_status(source, &phone.status)) {
					static_cast<std::vector<Phone> *>(param)->push_back(phone);
				}
			}
			return true;
		},
		&phones);

	auto number = [](double value) {
		return QString::number(value, 'f', 1).replace('.', ',');
	};
	auto red = [](const QString &text) {
		return QStringLiteral("<span style='color:%1'>%2</span>").arg(QString(SOMUN_RED), text);
	};

	if (phones.empty()) {
		return moduleText("Check.WifiNone");
	}

	QStringList lines;
	int totalKbps = 0;
	int weak = 0;
	int onWifi = 0;
	for (const Phone &phone : phones) {
		QString name = phone.name.toHtmlEscaped();
		const pl_phone_status &status = phone.status;
		if (!status.has_image) {
			lines.append(moduleText("Check.WifiOff").arg(name));
			continue;
		}
		if (status.usb) {
			lines.append(moduleText("Check.WifiCable").arg(name));
			continue;
		}
		onWifi++;
		totalKbps += status.kbps;
		QString ping = status.rtt_ms >= 0 ? moduleText("Check.WifiPing").arg(status.rtt_ms) : QString();
		if (status.weak) {
			weak++;
			QString detail = ping;
			if (status.recent_gaps > 0) {
				detail += (detail.isEmpty() ? QString() : QStringLiteral(" · ")) +
					  moduleText("Check.WifiGaps").arg(status.recent_gaps);
			}
			lines.append(red(moduleText("Check.WifiWeak").arg(name, detail)));
		} else {
			lines.append(moduleText("Check.WifiGood").arg(name, number(status.kbps / 1000.0), ping));
		}
	}

	QString text = moduleText("Check.WifiTitle").arg(number(totalKbps / 1000.0)).arg(onWifi);
	text += QStringLiteral("<br>") + lines.join(QStringLiteral("<br>"));
	if (weak >= 2) {
		text += QStringLiteral("<br>") + red(moduleText("Check.WifiLimit"));
	}
	return text;
}

/*
 * Mexe numa cópia de trabalho: nada vale até quem a usa chamar pl_multistream_set_all (o Salvar da
 * janela Destinos ou o Aplicar das Configurações). Arrastar muda a ordem; botão direito na linha:
 * Mudar e Remover; dois cliques: Mudar. Com `status`, cada linha mostra o estado do destino no ar.
 */
class DestinationsList : public QWidget {
public:
	DestinationsList(QWidget *parent, std::vector<pl_dest_info> &list, std::function<void()> onChange, bool status)
		: QWidget(parent),
		  dests(list),
		  changed(std::move(onChange))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		view = new QListWidget(this);
		view->setMinimumHeight(140);
		view->setDragDropMode(QAbstractItemView::InternalMove);
		view->setDefaultDropAction(Qt::MoveAction);
		view->setContextMenuPolicy(Qt::CustomContextMenu);
		layout->addWidget(view);

		connect(view, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
			if (rebuilding) {
				return;
			}
			int index = item->data(Qt::UserRole).toInt();
			if (index >= 0 && index < (int)dests.size()) {
				dests[index].enabled = item->checkState() == Qt::Checked;
				changed();
			}
		});
		connect(view, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) { edit(item); });
		connect(view->model(), &QAbstractItemModel::rowsMoved, this, [this]() { syncOrder(); });
		connect(view, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
			QListWidgetItem *item = view->itemAt(pos);
			QMenu menu(this);
			QAction *editAction = nullptr;
			QAction *removeAction = nullptr;
			if (item && item->data(Qt::UserRole).toInt() >= 0) {
				editAction = menu.addAction(moduleText("Stream.Edit"));
				removeAction = menu.addAction(moduleText("Stream.Remove"));
				menu.addSeparator();
			}
			QAction *addAction = menu.addAction(moduleText("Stream.Add"));
			QAction *chosen = menu.exec(view->viewport()->mapToGlobal(pos));
			if (!chosen) {
				return;
			}
			if (chosen == editAction) {
				edit(item);
			} else if (chosen == removeAction) {
				removeDestination(item);
			} else if (chosen == addAction) {
				addDestination();
			}
		});

		auto *add = new QPushButton(moduleText("Stream.Add"), this);
		connect(add, &QPushButton::clicked, this, [this]() { addDestination(); });
		auto *buttons = new QHBoxLayout();
		buttons->addWidget(add);
		buttons->addStretch(1);
		layout->addLayout(buttons);
		rebuild();

		if (status) {
			auto *timer = new QTimer(this);
			connect(timer, &QTimer::timeout, this, [this]() { refreshStatus(); });
			timer->start(1000);
		}
	}

	void rebuild()
	{
		rebuilding = true;
		view->clear();
		for (size_t i = 0; i < dests.size(); i++) {
			auto *item = new QListWidgetItem(rowText(dests[i], QString()));
			item->setFlags((item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled) &
				       ~Qt::ItemIsDropEnabled);
			item->setCheckState(dests[i].enabled ? Qt::Checked : Qt::Unchecked);
			item->setData(Qt::UserRole, (int)i);
			view->addItem(item);
		}
		if (dests.empty()) {
			auto *item = new QListWidgetItem(moduleText("Multistream.EmptyList"));
			item->setFlags(Qt::NoItemFlags);
			item->setData(Qt::UserRole, -1);
			view->addItem(item);
		}
		rebuilding = false;
		refreshStatus();
	}

private:
	static QString rowText(const pl_dest_info &info, const QString &state)
	{
		QString platformName = moduleText(findPlatform(info.platform).textKey);
		QString text = QString::fromUtf8(info.name) + QStringLiteral("   ·   ") +
			       moduleText(info.vertical ? "Stream.Format.VerticalTag" : "Stream.Format.HorizontalTag");
		if (strcmp(info.platform, "custom") != 0 && QString::fromUtf8(info.name) != platformName) {
			text += QStringLiteral("   ·   ") + platformName;
		}
		if (!pl_multistream_dest_in_format(&info)) {
			text += QStringLiteral("   ·   ") +
				moduleText(info.vertical ? "Format.OutVertical" : "Format.OutHorizontal");
		} else if (!state.isEmpty()) {
			text += QStringLiteral("   ·   ") + state;
		} else {
			bool problem = false;
			text += QStringLiteral("   ·   ") + keyTag(info, problem);
		}
		return text;
	}

	/* O estado de cada destino já salvo (os novos só ganham estado depois do Salvar). */
	QString stateOf(const pl_dest_info &info, bool &red) const
	{
		red = false;
		if (!pl_multistream_active() || !*info.id) {
			return QString();
		}
		for (size_t i = 0; i < pl_multistream_count(); i++) {
			pl_dest_info saved;
			if (!pl_multistream_get(i, &saved) || strcmp(saved.id, info.id) != 0) {
				continue;
			}
			pl_dest_status status;
			pl_multistream_get_status(i, &status);
			switch (status.state) {
			case PL_DEST_LIVE:
				red = true;
				return moduleText("Stream.State.Live");
			case PL_DEST_CONNECTING:
				return moduleText("Stream.State.Connecting");
			case PL_DEST_RECONNECTING:
				red = true;
				return moduleText("Stream.State.Reconnecting");
			case PL_DEST_ERROR:
				red = true;
				return QString::fromUtf8(status.error);
			case PL_DEST_PAUSED:
				return moduleText("Stream.State.Paused");
			default:
				return QString();
			}
		}
		return QString();
	}

	void refreshStatus()
	{
		for (int row = 0; row < view->count(); row++) {
			QListWidgetItem *item = view->item(row);
			int index = item->data(Qt::UserRole).toInt();
			if (index < 0 || index >= (int)dests.size()) {
				continue;
			}
			bool red = false;
			QString state = stateOf(dests[index], red);
			if (state.isEmpty()) {
				keyTag(dests[index], red);
			}
			QString text = rowText(dests[index], state);
			/* Fora do formato escolhido no topo (30/11): cinza, não liga no Transmitir. */
			QBrush brush = red                                             ? QBrush(QColor(SOMUN_RED))
				       : !pl_multistream_dest_in_format(&dests[index]) ? QBrush(QColor("#8C8C8C"))
										       : QBrush();
			if (item->text() != text || item->foreground() != brush) {
				QSignalBlocker block(view);
				item->setText(text);
				item->setToolTip(state);
				item->setForeground(brush);
			}
		}
	}

	/* Depois de arrastar: a ordem da lista na tela vira a ordem da cópia de trabalho. */
	void syncOrder()
	{
		std::vector<pl_dest_info> ordered;
		for (int row = 0; row < view->count(); row++) {
			int index = view->item(row)->data(Qt::UserRole).toInt();
			if (index >= 0 && index < (int)dests.size()) {
				ordered.push_back(dests[index]);
			}
		}
		if (ordered.size() != dests.size()) {
			return;
		}
		dests = ordered;
		QTimer::singleShot(0, this, [this]() { rebuild(); });
		changed();
	}

	void addDestination()
	{
		pl_dest_info start = {};
		snprintf(start.platform, sizeof(start.platform), "%s", "youtube");
		start.vertical = false;
		start.enabled = true;
		DestinationDialog dialog(this, start, false);
		if (dialog.exec() == QDialog::Accepted) {
			dests.push_back(dialog.result());
			rebuild();
			changed();
		}
	}

	void edit(QListWidgetItem *item)
	{
		int index = item ? item->data(Qt::UserRole).toInt() : -1;
		if (index < 0 || index >= (int)dests.size()) {
			return;
		}
		DestinationDialog dialog(this, dests[index], true);
		if (dialog.exec() == QDialog::Accepted) {
			dests[index] = dialog.result();
			rebuild();
			changed();
		}
	}

	void removeDestination(QListWidgetItem *item)
	{
		int index = item ? item->data(Qt::UserRole).toInt() : -1;
		if (index < 0 || index >= (int)dests.size()) {
			return;
		}
		QString question = moduleText("Stream.RemoveQuestion").arg(QString::fromUtf8(dests[index].name));
		if (QMessageBox::question(this, moduleText("Stream.Remove"), question) == QMessageBox::Yes) {
			dests.erase(dests.begin() + index);
			rebuild();
			changed();
		}
	}

	std::vector<pl_dest_info> &dests;
	std::function<void()> changed;
	QListWidget *view = nullptr;
	bool rebuilding = false;
};

/* ------------------------------------------------------------------------- */
/* Os destinos em cartões (pedido 10, 18/12)                                  */

/* O fim da chave, para conferir sem mostrar a chave inteira ("…1&s_o"). */
QString keyEnd(const pl_dest_info &info)
{
	QString key = QString::fromUtf8(info.key).trimmed();
	if (key.isEmpty()) {
		return QString();
	}
	return QStringLiteral("…") + key.right(std::min<qsizetype>(5, key.size() / 3 + 1));
}

/* A chave muda a cada live (TikTok, ou outro sem "chave fixa") e a de hoje ainda não foi colada. */
bool needsTodayKey(const pl_dest_info &info)
{
	if (info.key_fixed) {
		return false;
	}
	pl_dest_info check = info;
	if (!*check.key_date && *check.key) {
		return false; /* acabou de colar: a data entra no Salvar */
	}
	enum pl_key_state state = pl_multistream_key_state(&check);
	return state == PL_KEY_OLD || state == PL_KEY_EMPTY;
}

/* Um cartão: clique liga/desliga (ou "configurar"); botão direito: trocar chave, remover. */
class DestinationCard : public QFrame {
public:
	DestinationCard(QWidget *parent, std::function<void()> onClick, std::function<void(const QPoint &)> onMenu)
		: QFrame(parent),
		  clicked(std::move(onClick)),
		  menu(std::move(onMenu))
	{
		setObjectName("plDestCard");
		setCursor(Qt::PointingHandCursor);
		setMinimumHeight(78);
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(8, 10, 8, 10);
		layout->setSpacing(3);
		name = new QLabel(this);
		name->setAlignment(Qt::AlignCenter);
		QFont bold = name->font();
		bold.setBold(true);
		name->setFont(bold);
		layout->addWidget(name);
		state = new QLabel(this);
		state->setAlignment(Qt::AlignCenter);
		state->setWordWrap(true);
		layout->addWidget(state);
		key = new QLabel(this);
		key->setAlignment(Qt::AlignCenter);
		key->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px;"));
		layout->addWidget(key);
		layout->addStretch(1);
		action = new QPushButton(this);
		action->setCursor(Qt::PointingHandCursor);
		action->hide();
		layout->addWidget(action);
		connect(action, &QPushButton::clicked, this, [this]() {
			if (actionClicked) {
				actionClicked();
			}
		});
	}

	/* nome; "formato · estado"; embaixo o fim da chave (ou um lembrete); um botão ("colar chave"). */
	void setLook(const QString &title, const QString &stateText, const char *stateColor, const QString &keyText,
		     const char *border, const QString &actionText, std::function<void()> onAction)
	{
		name->setText(title);
		state->setText(stateText);
		state->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(QString::fromUtf8(stateColor)));
		key->setText(keyText);
		key->setVisible(!keyText.isEmpty());
		QString style =
			QStringLiteral(
				"#plDestCard { background: #232323; border: 1px solid %1; border-radius: 10px; }")
				.arg(QString::fromUtf8(border));
		if (styleSheet() != style) {
			setStyleSheet(style);
		}
		action->setText(actionText);
		action->setVisible(!actionText.isEmpty());
		actionClicked = std::move(onAction);
	}

protected:
	void mouseReleaseEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
			clicked();
		}
		QFrame::mouseReleaseEvent(event);
	}

	void contextMenuEvent(QContextMenuEvent *event) override { menu(event->globalPos()); }

private:
	std::function<void()> clicked;
	std::function<void(const QPoint &)> menu;
	std::function<void()> actionClicked;
	QLabel *name = nullptr;
	QLabel *state = nullptr;
	QLabel *key = nullptr;
	QPushButton *action = nullptr;
};

class DestinationCards : public QWidget {
public:
	DestinationCards(QWidget *parent, std::vector<pl_dest_info> &list, std::function<void()> onChange)
		: QWidget(parent),
		  dests(list),
		  changed(std::move(onChange))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(10);
		grid = new QGridLayout();
		grid->setSpacing(8);
		for (int column = 0; column < 4; column++) {
			grid->setColumnStretch(column, 1);
		}
		layout->addLayout(grid);
		auto *other = new QPushButton(moduleText("Dest.Other"), this);
		other->setFlat(true);
		other->setCursor(Qt::PointingHandCursor);
		other->setStyleSheet(QStringLiteral("QPushButton { border: none; color: #A8A8A8; padding: 0; }"
						    "QPushButton:hover { color: #FFFFFF; }"));
		connect(other, &QPushButton::clicked, this, [this]() { configure("custom"); });
		layout->addWidget(other, 0, Qt::AlignLeft);
		rebuild();

		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this]() { refresh(); });
		timer->start(1000);
	}

	void rebuild()
	{
		for (DestinationCard *card : cards) {
			card->deleteLater();
		}
		cards.clear();
		places.clear();
		/* Os quatro cartões fixos (um de cada rede) e, depois, os outros destinos. */
		static const char *fixed[] = {"youtube", "facebook", "instagram", "tiktok"};
		std::vector<bool> used(dests.size(), false);
		for (const char *id : fixed) {
			int found = -1;
			for (size_t i = 0; i < dests.size(); i++) {
				if (!used[i] && strcmp(dests[i].platform, id) == 0) {
					found = (int)i;
					break;
				}
			}
			if (found >= 0) {
				used[found] = true;
			}
			places.push_back({id, found});
		}
		for (size_t i = 0; i < dests.size(); i++) {
			if (!used[i]) {
				places.push_back({dests[i].platform, (int)i});
			}
		}
		for (size_t n = 0; n < places.size(); n++) {
			auto *card = new DestinationCard(
				this, [this, n]() { cardClicked(n); },
				[this, n](const QPoint &where) { cardMenu(n, where); });
			grid->addWidget(card, (int)n / 4, (int)n % 4);
			cards.push_back(card);
		}
		refresh();
	}

private:
	struct Slot {
		std::string platform;
		int index; /* -1 = ainda não configurado */
	};

	QString stateOf(const pl_dest_info &info, bool &red) const
	{
		red = false;
		if (!pl_multistream_active() || !*info.id) {
			return QString();
		}
		for (size_t i = 0; i < pl_multistream_count(); i++) {
			pl_dest_info saved;
			if (!pl_multistream_get(i, &saved) || strcmp(saved.id, info.id) != 0) {
				continue;
			}
			pl_dest_status status;
			pl_multistream_get_status(i, &status);
			switch (status.state) {
			case PL_DEST_LIVE:
				red = true;
				return moduleText("Stream.State.Live");
			case PL_DEST_CONNECTING:
				return moduleText("Stream.State.Connecting");
			case PL_DEST_RECONNECTING:
				red = true;
				return moduleText("Stream.State.Reconnecting");
			case PL_DEST_ERROR:
				red = true;
				return QString::fromUtf8(status.error);
			case PL_DEST_PAUSED:
				return moduleText("Stream.State.Paused");
			default:
				return QString();
			}
		}
		return QString();
	}

	void refresh()
	{
		for (size_t n = 0; n < places.size() && n < cards.size(); n++) {
			const Slot &slot = places[n];
			const Platform &platform = findPlatform(slot.platform.c_str());
			DestinationCard *card = cards[n];
			if (slot.index < 0 || slot.index >= (int)dests.size()) {
				/* Primeira vez: "configurar" (Facebook e Instagram: lembrar da chave persistente). */
				bool vertical = platform.vertical && !platform.horizontal;
				QString text = moduleText(vertical ? "Stream.Format.VerticalTag"
								   : "Stream.Format.HorizontalTag");
				QString hint;
				if (slot.platform == "facebook" || slot.platform == "instagram") {
					hint = moduleText("Dest.Persistent");
				}
				card->setLook(moduleText(platform.textKey), text, "#8C8C8C", hint, "#2A2A2A",
					      moduleText("Dest.Configure"),
					      [this, id = slot.platform]() { configure(id.c_str()); });
				continue;
			}
			const pl_dest_info &info = dests[slot.index];
			bool red = false;
			QString live = stateOf(info, red);
			QString text = moduleText(info.vertical ? "Stream.Format.VerticalTag"
								: "Stream.Format.HorizontalTag") +
				       QStringLiteral(" · ");
			const char *color = "#A8A8A8";
			const char *border = "#3A3A3A";
			QString actionText;
			std::function<void()> onAction;
			int index = slot.index;
			if (!info.enabled) {
				text += moduleText("Stream.State.Off");
				color = "#8C8C8C";
				border = "#2A2A2A";
			} else if (!pl_multistream_dest_in_format(&info)) {
				text += moduleText(info.vertical ? "Format.OutVertical" : "Format.OutHorizontal");
				color = "#8C8C8C";
			} else if (!live.isEmpty()) {
				text += live;
				border = "#FFFFFF";
				if (red) {
					color = SOMUN_RED;
					border = SOMUN_RED;
				}
			} else if (needsTodayKey(info)) {
				text += moduleText("Dest.TodayKey");
				color = SOMUN_RED;
				border = "#FFFFFF";
				actionText = moduleText("Dest.PasteKey");
				onAction = [this, index]() {
					changeKey(index, true);
				};
			} else {
				bool problem = false;
				QString tag = keyTag(info, problem);
				text += problem ? tag : moduleText("Dest.On");
				color = problem ? SOMUN_RED : "#F2F2F2";
				border = "#FFFFFF";
			}
			QString title = QString::fromUtf8(info.name);
			if (title.isEmpty()) {
				title = moduleText(platform.textKey);
			}
			card->setLook(title, text, color, keyEnd(info), border, actionText, onAction);
		}
	}

	void cardClicked(size_t n)
	{
		if (n >= places.size()) {
			return;
		}
		int index = places[n].index;
		if (index < 0 || index >= (int)dests.size()) {
			configure(places[n].platform.c_str());
			return;
		}
		dests[index].enabled = !dests[index].enabled;
		changed();
		refresh();
	}

	void cardMenu(size_t n, const QPoint &where)
	{
		if (n >= places.size()) {
			return;
		}
		int index = places[n].index;
		QMenu menu(this);
		if (index < 0 || index >= (int)dests.size()) {
			QAction *setup = menu.addAction(moduleText("Dest.Configure"));
			if (menu.exec(where) == setup) {
				configure(places[n].platform.c_str());
			}
			return;
		}
		QAction *key = menu.addAction(moduleText("Dest.ChangeKey"));
		QAction *edit = menu.addAction(moduleText("Stream.Edit"));
		menu.addSeparator();
		QAction *remove = menu.addAction(moduleText("Stream.Remove"));
		QAction *chosen = menu.exec(where);
		if (chosen == key) {
			changeKey(index, false);
		} else if (chosen == edit) {
			DestinationDialog dialog(this, dests[index], true);
			if (dialog.exec() == QDialog::Accepted) {
				dests[index] = dialog.result();
				rebuild();
				changed();
			}
		} else if (chosen == remove) {
			QString question =
				moduleText("Stream.RemoveQuestion").arg(QString::fromUtf8(dests[index].name));
			if (QMessageBox::question(this, moduleText("Stream.Remove"), question) == QMessageBox::Yes) {
				dests.erase(dests.begin() + index);
				rebuild();
				changed();
			}
		}
	}

	/* "configurar": a janela de sempre, já com a rede escolhida (o servidor vem preenchido). */
	void configure(const char *platformId)
	{
		const Platform &platform = findPlatform(platformId);
		pl_dest_info start = {};
		snprintf(start.platform, sizeof(start.platform), "%s", platformId);
		start.vertical = platform.vertical && !platform.horizontal;
		start.enabled = true;
		DestinationDialog dialog(this, start, false);
		if (dialog.exec() == QDialog::Accepted) {
			dests.push_back(dialog.result());
			rebuild();
			changed();
		}
	}

	/* Trocar a chave (ou colar a de hoje, já pegando o que estiver copiado). */
	void changeKey(int index, bool fromClipboard)
	{
		if (index < 0 || index >= (int)dests.size()) {
			return;
		}
		QString start;
		if (fromClipboard) {
			start = QGuiApplication::clipboard()->text().trimmed();
			if (start.contains(QLatin1Char('\n')) || start.size() >= PL_DEST_TEXT_MAX) {
				start.clear();
			}
		}
		bool ok = false;
		QString key = QInputDialog::getText(this, QString::fromUtf8(dests[index].name),
						    moduleText("Stream.Key"), QLineEdit::Password, start, &ok)
				      .trimmed();
		if (!ok || key.isEmpty()) {
			return;
		}
		copyText(dests[index].key, sizeof(dests[index].key), key);
		QByteArray today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")).toUtf8();
		copyText(dests[index].key_date, sizeof(dests[index].key_date), QString::fromUtf8(today));
		dests[index].enabled = true;
		changed();
		refresh();
	}

	std::vector<pl_dest_info> &dests;
	std::function<void()> changed;
	QGridLayout *grid = nullptr;
	std::vector<DestinationCard *> cards;
	std::vector<Slot> places;
};

std::vector<pl_dest_info> savedDestinations()
{
	std::vector<pl_dest_info> list;
	for (size_t i = 0; i < pl_multistream_count(); i++) {
		pl_dest_info info;
		if (pl_multistream_get(i, &info)) {
			list.push_back(info);
		}
	}
	return list;
}

/*
 * A transmissão do somun live, no alto da aba Transmissão (parte G): a qualidade (a da aba Saída,
 * só mostrada aqui) e a lista de destinos. O "Transmitir" da tela Operar liga todos os marcados.
 * A transmissão do próprio OBS fica embaixo, valendo só no Modo OBS.
 */
class DestinationsSection : public QWidget {
public:
	DestinationsSection(QWidget *parent, std::function<void()> onChange) : QWidget(parent), changed(onChange)
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 8);
		dests = savedDestinations();

		auto *title = new QLabel(moduleText("Multistream.Title"), this);
		title->setTextFormat(Qt::RichText);
		title->setWordWrap(true);
		layout->addWidget(title);

		quality = new QLabel(qualityText(), this);
		quality->setWordWrap(true);
		quality->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		layout->addWidget(quality);

		setToolTip(moduleText("Multistream.Help"));
		list = new DestinationsList(this, dests, changed, false);
		layout->addWidget(list);

		auto *obsTitle = new QLabel(moduleText("Multistream.ObsOnly"), this);
		obsTitle->setTextFormat(Qt::RichText);
		obsTitle->setWordWrap(true);
		obsTitle->setContentsMargins(0, 12, 0, 0);
		layout->addWidget(obsTitle);
	}

	void commit()
	{
		pl_multistream_set_all(dests.data(), dests.size());
		/* Os destinos novos ganharam identificador ao salvar: relê para o próximo "Aplicar". */
		dests = savedDestinations();
		list->rebuild();
		/* A taxa de bits pode ter mudado na aba Saída no mesmo "Aplicar" (o OBS salva depois). */
		QPointer<QLabel> label(quality);
		QTimer::singleShot(500, this, [label]() {
			if (label) {
				label->setText(qualityText());
			}
		});
	}

private:
	std::function<void()> changed;
	std::vector<pl_dest_info> dests;
	QLabel *quality = nullptr;
	DestinationsList *list = nullptr;
};

/*
 * A janela "Destinos" do somun live (botão direito no Transmitir, ou "⋯ › Destinos..."): a mesma
 * lista, com o estado de cada destino no ar. As mudanças só valem no Salvar.
 */
class DestinationsWindow : public QDialog {
public:
	explicit DestinationsWindow(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(moduleText("Destinations.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		setMinimumSize(600, 560);
		resize(660, 760);
		dests = savedDestinations();

		/* Pedido 11 (18/12): três abas — Transmissão (a do domingo), Gravação e Avançado. */
		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(0, 0, 0, 16);
		tabs = new QTabWidget(this);
		tabs->setDocumentMode(true);
		outer->addWidget(tabs, 1);

		outSection = new OutSection(this, [this]() {
			dirty = true;
			outDirty = true;
		});

		/* Aba Transmissão: o teste de internet, os destinos e a qualidade. */
		QVBoxLayout *stream = page(moduleText("Tab.Stream"));
		auto *net = new QFrame(this);
		net->setObjectName("plNetBox");
		net->setStyleSheet(QStringLiteral("#plNetBox { background: #232323; border-radius: 9px; }"));
		auto *netRow = new QHBoxLayout(net);
		netRow->setContentsMargins(12, 10, 12, 10);
		auto *netText = new QVBoxLayout();
		netText->setSpacing(2);
		netWhen = new QLabel(net);
		netWhen->setTextFormat(Qt::RichText);
		netResult = new QLabel(net);
		netResult->setWordWrap(true);
		netText->addWidget(netWhen);
		netText->addWidget(netResult);
		netRow->addLayout(netText, 1);
		netButton = new QPushButton(net);
		netButton->setObjectName("plCheckButton");
		netRow->addWidget(netButton, 0, Qt::AlignVCenter);
		connect(netButton, &QPushButton::clicked, this, [this]() { pl_destinations_check(this); });
		stream->addWidget(net);

		stream->addSpacing(6);
		stream->addWidget(sectionTitle(moduleText("Out.DestTitle")));
		list = new DestinationCards(this, dests, [this]() { dirty = true; });
		stream->addWidget(list);
		stream->addSpacing(6);
		stream->addWidget(outSection);
		stream->addStretch(1);
		refreshInternet();
		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this]() { refreshInternet(); });
		timer->start(1000);

		/* Aba Gravação. */
		QVBoxLayout *record = page(moduleText("Tab.Record"));
		record->addWidget(outSection->recordPart());
		record->addStretch(1);

		/* Aba Avançado: os números finos (já vêm certos). */
		QVBoxLayout *advanced = page(moduleText("Tab.Advanced"));
		auto *careful = new QLabel(moduleText("Tab.AdvancedNote"), this);
		careful->setWordWrap(true);
		careful->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		careful->setVisible(!careful->text().isEmpty());
		advanced->addWidget(careful);
		advanced->addWidget(outSection->advancedPart());
		advanced->addStretch(1);

		auto *buttons = new QHBoxLayout();
		buttons->setContentsMargins(16, 0, 16, 0);
		buttons->addStretch(1);
		auto *cancel = new QPushButton(moduleText("Destinations.Cancel"), this);
		auto *save = new QPushButton(moduleText("Destinations.Save"), this);
		somun_make_primary(save);
		buttons->addWidget(cancel);
		buttons->addWidget(save);
		outer->addLayout(buttons);

		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		connect(save, &QPushButton::clicked, this, [this]() {
			pl_multistream_set_all(dests.data(), dests.size());
			if (outDirty) {
				outSection->commit();
			}
			dirty = false;
			accept();
		});
	}

	void reject() override
	{
		if (dirty && QMessageBox::question(this, windowTitle(), moduleText("Destinations.Discard")) !=
				     QMessageBox::Yes) {
			return;
		}
		QDialog::reject();
	}

	void qualitySaved(int kbps)
	{
		if (outSection) {
			outSection->qualitySaved(kbps);
		}
	}

	void showRecording()
	{
		QTimer::singleShot(0, this, [this]() { tabs->setCurrentIndex(1); });
	}

private:
	/* Uma aba com rolagem (tela pequena); devolve onde pôr as coisas. */
	QVBoxLayout *page(const QString &title)
	{
		auto *scroll = new QScrollArea(tabs);
		scroll->setWidgetResizable(true);
		scroll->setFrameShape(QFrame::NoFrame);
		auto *body = new QWidget(scroll);
		scroll->setWidget(body);
		auto *layout = new QVBoxLayout(body);
		layout->setContentsMargins(18, 18, 18, 8);
		layout->setSpacing(8);
		tabs->addTab(scroll, title);
		return layout;
	}

	QLabel *sectionTitle(const QString &text)
	{
		auto *label = new QLabel(text, this);
		label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px; letter-spacing: 1px;"));
		return label;
	}

	/* O resultado do último teste ("testada hoje 15:10 · subida 18 Mb/s · aguenta..."). */
	void refreshInternet()
	{
		QString when;
		QString result;
		bool bad = false;
		internetSummary(when, result, bad);
		QString top = QStringLiteral("<b>%1</b> <span style='color:#8C8C8C; font-size:11px'>%2</span>")
				      .arg(moduleText("Net.Title"), when);
		if (netWhen->text() != top) {
			netWhen->setText(top);
		}
		if (netResult->text() != result) {
			netResult->setText(result);
		}
		netResult->setVisible(!result.isEmpty());
		netResult->setStyleSheet(
			QStringLiteral("color: %1;").arg(bad ? QString(SOMUN_RED) : QStringLiteral("#C8C8C8")));
		QString button = moduleText(result.isEmpty() ? "Check.Button" : "Net.Again");
		if (netButton->text() != button) {
			netButton->setText(button);
		}
	}

	std::vector<pl_dest_info> dests;
	DestinationCards *list = nullptr;
	OutSection *outSection = nullptr;
	QTabWidget *tabs = nullptr;
	QLabel *netWhen = nullptr;
	QLabel *netResult = nullptr;
	QPushButton *netButton = nullptr;
	bool dirty = false;
	bool outDirty = false;
};

QPointer<DestinationsWindow> destinationsWindow;

/*
 * 29/11: a janelinha do Conferir (os dois botões Conferir abrem esta). Mede o envio com o número
 * subindo, diz a qualidade que cabe para os destinos marcados, "Usar <qualidade>" troca na hora, e
 * embaixo o Wi-Fi dos celulares.
 */
class CheckDialog : public QDialog {
public:
	explicit CheckDialog(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(moduleText("Check.Title"));
		setAttribute(Qt::WA_DeleteOnClose);
		setMinimumWidth(440);
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(18, 16, 18, 16);
		layout->setSpacing(6);

		layout->addWidget(title(moduleText("Check.UploadTitle")));
		number = new QLabel(this);
		number->setTextFormat(Qt::RichText);
		number->setStyleSheet(QStringLiteral("font-size: 34px; font-weight: 600;"));
		layout->addWidget(number);
		bar = new QProgressBar(this);
		bar->setRange(0, 100);
		bar->setTextVisible(false);
		bar->setFixedHeight(6);
		bar->setStyleSheet(QStringLiteral("QProgressBar{background:%1;border:none;border-radius:3px;}"
						  "QProgressBar::chunk{background:#FFFFFF;border-radius:3px;}")
					   .arg(QString(SOMUN_LINE)));
		layout->addWidget(bar);
		sentence = new QLabel(this);
		sentence->setWordWrap(true);
		sentence->setTextFormat(Qt::RichText);
		layout->addWidget(sentence);

		auto *row = new QHBoxLayout();
		row->setSpacing(6);
		for (int i = 0; i < 3; i++) {
			levels[i] = new QLabel(this);
			levels[i]->setAlignment(Qt::AlignCenter);
			levels[i]->setMinimumHeight(44);
			row->addWidget(levels[i], 1);
		}
		levelsBox = new QWidget(this);
		levelsBox->setLayout(row);
		row->setContentsMargins(0, 6, 0, 0);
		layout->addWidget(levelsBox);
		current = new QLabel(this);
		current->setTextFormat(Qt::RichText);
		current->setStyleSheet(QStringLiteral("color: #8C8C8C;"));
		layout->addWidget(current);

		auto *line = new QWidget(this);
		line->setFixedHeight(1);
		line->setAttribute(Qt::WA_StyledBackground, true);
		line->setStyleSheet(QStringLiteral("background: %1;").arg(QString(SOMUN_LINE)));
		layout->addSpacing(8);
		layout->addWidget(line);
		layout->addSpacing(8);
		layout->addWidget(title(moduleText("Check.WifiHead")));
		wifi = new QLabel(this);
		wifi->setWordWrap(true);
		wifi->setTextFormat(Qt::RichText);
		layout->addWidget(wifi);

		auto *buttons = new QHBoxLayout();
		buttons->setContentsMargins(0, 14, 0, 0);
		buttons->addStretch(1);
		stopButton = new QPushButton(moduleText("Check.Stop"), this);
		again = new QPushButton(moduleText("Check.Again"), this);
		use = new QPushButton(this);
		use->setStyleSheet(
			QStringLiteral("QPushButton{background:#FFFFFF;color:#141414;border:1px solid #FFFFFF;"
				       "border-radius:6px;padding:5px 14px;font-weight:600;}"));
		for (QPushButton *b : {stopButton, again, use}) {
			buttons->addWidget(b);
		}
		layout->addLayout(buttons);

		connect(stopButton, &QPushButton::clicked, this, [this]() {
			if (stop) {
				stop->store(true);
			}
		});
		connect(again, &QPushButton::clicked, this, [this]() { start(); });
		connect(use, &QPushButton::clicked, this, [this]() {
			if (best < 0) {
				return;
			}
			OutSettings out = readOut();
			out.kbps = QUALITY_KBPS[best];
			writeOut(out);
			if (destinationsWindow) {
				destinationsWindow->qualitySaved(out.kbps);
			}
			showResult(lastMbps);
		});
		start();
	}

	~CheckDialog()
	{
		if (stop) {
			stop->store(true);
		}
	}

	void start()
	{
		if (measuring) {
			return;
		}
		measuring = true;
		/* O Wi-Fi dos celulares é olhado antes: o teste de internet ocupa o roteador. */
		wifi->setText(wifiText());
		stop = std::make_shared<std::atomic<bool>>(false);
		number->setText(bigNumber(0.0));
		bar->setValue(0);
		bar->show();
		sentence->setText(
			QStringLiteral("<span style='color:#8C8C8C'>%1</span>").arg(moduleText("Check.Measuring")));
		levelsBox->hide();
		current->hide();
		again->hide();
		use->hide();
		stopButton->show();
		measureUpload(
			this, stop,
			[this](double mbps, double part) {
				number->setText(bigNumber(mbps));
				bar->setValue((int)(part * 100.0));
			},
			[this](double mbps) {
				measuring = false;
				showResult(mbps);
			});
	}

private:
	QLabel *title(const QString &text)
	{
		auto *label = new QLabel(text, this);
		label->setStyleSheet(QStringLiteral("color: #8C8C8C; font-size: 11px; letter-spacing: 1px;"));
		return label;
	}

	static QString bigNumber(double mbps)
	{
		QString value = mbps <= 0.0    ? QStringLiteral("—")
				: mbps >= 10.0 ? QString::number((int)std::lround(mbps))
					       : QString::number(mbps, 'f', 1).replace('.', ',');
		return value +
		       QStringLiteral(" <span style='font-size:14px; font-weight:400; color:#A8A8A8'>Mb/s</span>");
	}

	static QString levelName(int i)
	{
		const char *names[3] = {"Out.Light", "Out.Good", "Out.High"};
		return moduleText(names[std::clamp(i, 0, 2)]);
	}

	void showResult(double mbps)
	{
		lastMbps = mbps;
		saveInternetTest(mbps);
		number->setText(bigNumber(mbps));
		bar->hide();
		stopButton->hide();
		again->show();
		if (mbps <= 0.0) {
			sentence->setText(QStringLiteral("<span style='color:%1'>%2</span>")
						  .arg(QString(SOMUN_RED), moduleText("Check.InternetFailed")));
			levelsBox->hide();
			current->hide();
			use->hide();
			best = -1;
			return;
		}

		int marked = 0;
		for (size_t i = 0; i < pl_multistream_count(); i++) {
			pl_dest_info info;
			if (pl_multistream_get(i, &info) && info.enabled && pl_multistream_dest_in_format(&info)) {
				marked++;
			}
		}
		/* Cada destino manda a própria cópia (vídeo + som); 25% de folga para a internet oscilar. */
		int copies = std::max(marked, 1);
		double usable = mbps * 0.75;
		auto fits = [copies, usable](int kbps) {
			return copies * (kbps / 1000.0 + 0.2) <= usable;
		};
		best = -1;
		for (int i = 0; i < 3; i++) {
			if (fits(QUALITY_KBPS[i])) {
				best = i;
			}
		}
		/* 29/11 (desenho dela): cada qualidade mostra até quantos destinos aguenta; vermelho = não
		 * aguenta os destinos marcados; borda branca = a sugerida (a maior que ainda cabe). */
		if (best < 0) {
			sentence->setText(QStringLiteral("<span style='color:%1'>%2</span>")
						  .arg(QString(SOMUN_RED), moduleText("Check.FitsNone").arg(copies)));
		} else {
			sentence->setText(moduleText("Check.Capacity"));
		}
		for (int i = 0; i < 3; i++) {
			int many = (int)(usable / (QUALITY_KBPS[i] / 1000.0 + 0.2));
			bool ok = many >= copies;
			QString below = moduleText("Check.Destinations");
			if (i == best) {
				below += QStringLiteral(" · ") + moduleText("Check.LevelBest");
			}
			levels[i]->setText(
				QStringLiteral("%1<br><span style='font-size:20px; font-weight:600; color:%2'>%3</span>"
					       "<br><span style='color:#8C8C8C; font-size:11px'>%4</span>")
					.arg(levelName(i), ok ? QStringLiteral("#F2F2F2") : QString(SOMUN_RED))
					.arg(many)
					.arg(below));
			levels[i]->setTextFormat(Qt::RichText);
			levels[i]->setMinimumHeight(72);
			levels[i]->setStyleSheet(
				QStringLiteral("border:1px solid %1; border-radius:6px;")
					.arg(i == best ? QStringLiteral("#FFFFFF") : QStringLiteral("#3A3A3A")));
		}
		levelsBox->show();

		int kbps = readOut().kbps, now = -1;
		for (int i = 0; i < 3; i++) {
			if (QUALITY_KBPS[i] == kbps) {
				now = i;
			}
		}
		QString rate = QString::number(kbps / 1000.0, 'f', kbps % 1000 ? 1 : 0).replace('.', ',');
		QString name = now >= 0 ? levelName(now) + QStringLiteral(" (") + rate + QStringLiteral(" Mb/s)")
					: moduleText("Check.Custom").arg(rate);
		QString text = (marked == 0 ? moduleText("Check.MarkedNone") : moduleText("Check.Marked").arg(marked)) +
			       QStringLiteral(" · ") + moduleText("Check.Current").arg(name);
		if (!fits(kbps)) {
			text += QStringLiteral(" · <span style='color:%1'>%2</span>")
					.arg(QString(SOMUN_RED), moduleText("Check.CurrentNo"));
		}
		current->setText(text);
		current->show();
		use->setText(best >= 0 ? moduleText("Check.Use").arg(levelName(best)) : QString());
		/* Já está numa qualidade maior que a sugerida e ela cabe: não oferece baixar. */
		use->setVisible(best >= 0 && best != now && !(fits(kbps) && kbps >= QUALITY_KBPS[best]));
	}

	QLabel *number = nullptr;
	QProgressBar *bar = nullptr;
	QLabel *sentence = nullptr;
	QWidget *levelsBox = nullptr;
	QLabel *levels[3] = {nullptr, nullptr, nullptr};
	QLabel *current = nullptr;
	QLabel *wifi = nullptr;
	QPushButton *stopButton = nullptr;
	QPushButton *again = nullptr;
	QPushButton *use = nullptr;
	std::shared_ptr<std::atomic<bool>> stop;
	bool measuring = false;
	double lastMbps = 0.0;
	int best = -1;
};

QPointer<CheckDialog> checkDialog;

/* A caixa "Tela vertical" (gravação e transição do vertical), no fim da aba Saída. */
class RecordSection : public QGroupBox {
public:
	RecordSection(QWidget *parent, std::function<void()> onChange)
		: QGroupBox(moduleText("Multistream.Record"), parent),
		  changed(onChange)
	{
		auto *form = new QFormLayout(this);
		recordOn = new QCheckBox(moduleText("Multistream.Record.Enable"), this);
		recordOn->setChecked(pl_vertical_pref("record"));
		folder = new QLineEdit(QString::fromUtf8(pl_vertical_pref_string("record_folder")), this);
		folder->setPlaceholderText(moduleText("Multistream.Record.FolderHint"));
		auto *browse = new QPushButton(moduleText("Multistream.Record.Browse"), this);
		auto *folderLine = new QHBoxLayout();
		folderLine->addWidget(folder, 1);
		folderLine->addWidget(browse);
		recordKbps = new QDoubleSpinBox(this);
		recordKbps->setRange(1.0, 50.0);
		recordKbps->setSingleStep(1.0);
		recordKbps->setDecimals(1);
		recordKbps->setSuffix(" Mbps");
		int kbps = pl_vertical_pref_int("record_kbps");
		recordKbps->setValue(kbps > 0 ? kbps / 1000.0 : 10.0);
		form->addRow(recordOn);
		form->addRow(moduleText("Multistream.Record.Folder"), folderLine);
		form->addRow(moduleText("Multistream.Record.Quality"), recordKbps);

		/* Transição do vertical: acompanha a do Programa (padrão) ou uma só dele. */
		transitionType = new QComboBox(this);
		transitionType->addItem(moduleText("Vertical.Transition.Follow"), QString());
		const char *id;
		for (size_t i = 0; obs_enum_transition_types(i, &id); i++) {
			if (obs_get_source_output_flags(id) & (OBS_SOURCE_DEPRECATED | OBS_SOURCE_CAP_DISABLED)) {
				continue;
			}
			const char *label = obs_source_get_display_name(id);
			transitionType->addItem(QString::fromUtf8(label ? label : id), QString::fromUtf8(id));
		}
		int chosen = 0;
		if (pl_vertical_pref("transition_own")) {
			chosen = transitionType->findData(QString::fromUtf8(pl_vertical_pref_string("transition_id")));
		}
		transitionType->setCurrentIndex(chosen < 0 ? 0 : chosen);
		transitionMs = new QSpinBox(this);
		transitionMs->setRange(50, 20000);
		transitionMs->setSingleStep(50);
		transitionMs->setSuffix(" ms");
		transitionMs->setValue(pl_vertical_pref_int("transition_ms"));
		auto *transitionProps = new QPushButton(QString::fromUtf8("⚙"), this);
		transitionProps->setToolTip(moduleText("Vertical.Transition.Properties"));
		auto *transitionLine = new QHBoxLayout();
		transitionLine->addWidget(transitionType, 1);
		transitionLine->addWidget(transitionMs);
		transitionLine->addWidget(transitionProps);
		form->addRow(moduleText("Vertical.Transition"), transitionLine);
		auto updateTransition = [this, transitionProps]() {
			bool own = transitionType->currentIndex() > 0;
			transitionMs->setEnabled(own);
			/* As propriedades são da transição que já está valendo (depois do Aplicar). */
			transitionProps->setEnabled(own && pl_vertical_pref("transition_own"));
		};
		updateTransition();
		connect(transitionType, &QComboBox::currentIndexChanged, this, [this, updateTransition](int) {
			updateTransition();
			changed();
		});
		connect(transitionMs, &QSpinBox::valueChanged, this, [this](int) { changed(); });
		connect(transitionProps, &QPushButton::clicked, this, []() {
			obs_source_t *current = pl_vertical_get_transition();
			if (current) {
				obs_frontend_open_source_properties(current);
			}
			obs_source_release(current);
		});

		connect(browse, &QPushButton::clicked, this, [this]() {
			QString dir = QFileDialog::getExistingDirectory(this, moduleText("Multistream.Record.Browse"),
									folder->text());
			if (!dir.isEmpty()) {
				folder->setText(dir);
				changed();
			}
		});
		connect(recordOn, &QCheckBox::toggled, this, [this](bool) { changed(); });
		connect(folder, &QLineEdit::textEdited, this, [this](const QString &) { changed(); });
		connect(recordKbps, &QDoubleSpinBox::valueChanged, this, [this](double) { changed(); });
	}

	void commit()
	{
		pl_vertical_set_pref("record", recordOn->isChecked());
		QByteArray path = folder->text().trimmed().toUtf8();
		pl_vertical_set_pref_string("record_folder", path.constData());
		pl_vertical_set_pref_int("record_kbps", (int)(recordKbps->value() * 1000.0 + 0.5));

		QByteArray transitionId = transitionType->currentData().toString().toUtf8();
		bool own = !transitionId.isEmpty();
		pl_vertical_set_pref("transition_own", own);
		if (own) {
			pl_vertical_set_pref_string("transition_id", transitionId.constData());
		}
		pl_vertical_set_pref_int("transition_ms", transitionMs->value());
		pl_vertical_transition_changed();
	}

private:
	std::function<void()> changed;
	QCheckBox *recordOn = nullptr;
	QLineEdit *folder = nullptr;
	QDoubleSpinBox *recordKbps = nullptr;
	QComboBox *transitionType = nullptr;
	QSpinBox *transitionMs = nullptr;
};

/* Configurações › Áudio › Intercom: o fone, o microfone e o volume do diretor (antes ficavam no
 * painel Equipe; a Equipe da tela Operar ficou só com a lista de nomes). */
class IntercomSection : public QGroupBox {
public:
	IntercomSection(QWidget *parent, std::function<void()> onChange)
		: QGroupBox(moduleText("Intercom.SettingsTitle"), parent),
		  changed(onChange)
	{
		auto *form = new QFormLayout(this);
		microphone = new QComboBox(this);
		headset = new QComboBox(this);
		volume = new QSlider(Qt::Horizontal, this);
		volume->setRange(0, 200);
		form->addRow(moduleText("Intercom.Microphone"), microphone);
		form->addRow(moduleText("Intercom.Headset"), headset);
		form->addRow(moduleText("Intercom.Volume"), volume);
		setToolTip(moduleText("Intercom.DevicesHelp"));

		char capture[256];
		char playback[256];
		float level = 1.0f;
		pl_intercom_get_devices(capture, sizeof(capture), playback, sizeof(playback), &level);
		fill(microphone, true, capture);
		fill(headset, false, playback);
		volume->setValue((int)(level * 100.0f + 0.5f));

		connect(microphone, &QComboBox::activated, this, [this](int) { changed(); });
		connect(headset, &QComboBox::activated, this, [this](int) { changed(); });
		connect(volume, &QSlider::valueChanged, this, [this](int) { changed(); });
	}

	void commit()
	{
		QByteArray capture = microphone->currentData().toString().toUtf8();
		QByteArray playback = headset->currentData().toString().toUtf8();
		pl_intercom_set_devices(capture.constData(), playback.constData(), (float)volume->value() / 100.0f);
	}

private:
	static void addName(void *param, const char *name, bool)
	{
		static_cast<QStringList *>(param)->append(QString::fromUtf8(name));
	}

	/* Lista os aparelhos de som e marca o escolhido ("" = padrão do sistema). */
	static void fill(QComboBox *combo, bool capture, const char *current)
	{
		QStringList names;
		pl_audio_enum_devices(capture, addName, &names);
		combo->addItem(moduleText("Intercom.SystemDefault"), QString());
		for (const QString &name : names) {
			combo->addItem(name, name);
		}
		QString chosen = QString::fromUtf8(current);
		int index = 0;
		if (!chosen.isEmpty()) {
			index = combo->findData(chosen);
			if (index < 0) {
				/* Escolhido antes, mas desligado agora: continua na lista para não se perder. */
				combo->addItem(chosen + " (?)", chosen);
				index = combo->count() - 1;
			}
		}
		combo->setCurrentIndex(index);
	}

	std::function<void()> changed;
	QComboBox *microphone = nullptr;
	QComboBox *headset = nullptr;
	QSlider *volume = nullptr;
};

/* Põe a seção Intercom na aba Áudio, logo depois dos dispositivos de áudio globais. */
IntercomSection *addIntercomSection(QDialog *dialog, std::function<void()> onChange)
{
	auto *devices = dialog->findChild<QWidget *>("audioDevicesGroupBox");
	QWidget *holder = devices ? devices->parentWidget() : nullptr;
	auto *layout = holder ? qobject_cast<QBoxLayout *>(holder->layout()) : nullptr;
	if (!layout) {
		blog(LOG_WARNING, "[projeto-live] não achei a aba Áudio das Configurações");
		return nullptr;
	}
	auto *section = new IntercomSection(holder, onChange);
	layout->insertWidget(layout->indexOf(devices) + 1, section);
	return section;
}

/* Põe as partes do Projeto Live nas abas Transmissão e Saída quando as Configurações abrem. */
class SettingsInjector : public QObject {
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		if (event->type() == QEvent::Show && object->objectName() == QStringLiteral("OBSBasicSettings") &&
		    !object->property("projetoLive").toBool()) {
			if (auto *dialog = qobject_cast<QDialog *>(object)) {
				dialog->setProperty("projetoLive", true);
				inject(dialog);
			}
		}
		return QObject::eventFilter(object, event);
	}

private:
	/*
	 * A aba Transmissão não tem rolagem: o que já está nela vai para dentro de uma área com
	 * rolagem, e os destinos entram embaixo.
	 */
	static void wrapInScroll(QWidget *page, QWidget *extra)
	{
		QLayout *old = page->layout();
		if (!old) {
			return;
		}
		auto *scroll = new QScrollArea(page);
		scroll->setWidgetResizable(true);
		scroll->setFrameShape(QFrame::NoFrame);
		auto *content = new QWidget(scroll);
		auto *layout = new QVBoxLayout(content);
		layout->setContentsMargins(old->contentsMargins());
		/* A nossa transmissão vem primeiro; a do OBS (só Modo OBS) fica embaixo. */
		extra->setParent(content);
		layout->addWidget(extra);
		while (QLayoutItem *item = old->takeAt(0)) {
			if (item->spacerItem()) {
				/* As molas do fim empurravam tudo para cima: aqui a rolagem cuida disso. */
				delete item;
				continue;
			}
			if (QWidget *widget = item->widget()) {
				layout->addWidget(widget);
			} else if (QLayout *inner = item->layout()) {
				layout->addLayout(inner);
			}
			delete item;
		}
		layout->addStretch(1);
		scroll->setWidget(content);
		old->setContentsMargins(0, 0, 0, 0);
		old->addWidget(scroll);
	}

	static void inject(QDialog *dialog)
	{
		auto *streamPage = dialog->findChild<QWidget *>("streamPage");
		auto *outputPage = dialog->findChild<QWidget *>("outputPage");
		auto *buttons = dialog->findChild<QDialogButtonBox *>("buttonBox");
		if (!streamPage || !outputPage || !buttons || !outputPage->layout()) {
			blog(LOG_WARNING, "[projeto-live] não achei as partes da janela de Configurações");
			return;
		}

		auto enableApply = [buttons]() {
			if (QAbstractButton *apply = buttons->button(QDialogButtonBox::Apply)) {
				apply->setEnabled(true);
			}
		};
		auto *destinations = new DestinationsSection(streamPage, enableApply);
		wrapInScroll(streamPage, destinations);

		auto *record = new RecordSection(outputPage, enableApply);
		outputPage->layout()->addWidget(record);

		QPointer<IntercomSection> intercom(addIntercomSection(dialog, enableApply));

		QObject::connect(buttons, &QDialogButtonBox::clicked, destinations,
				 [buttons, destinations, record, intercom](QAbstractButton *button) {
					 QDialogButtonBox::ButtonRole role = buttons->buttonRole(button);
					 if (role == QDialogButtonBox::ApplyRole ||
					     role == QDialogButtonBox::AcceptRole) {
						 destinations->commit();
						 record->commit();
						 if (intercom) {
							 intercom->commit();
						 }
					 }
				 });
	}
};

/* ------------------------------------------------------------------------- */
/* Bolinhas na barra de baixo                                                 */

class StatusDots : public QWidget {
public:
	explicit StatusDots(QWidget *parent) : QWidget(parent)
	{
		label = new QLabel(this);
		label->setTextFormat(Qt::RichText);
		auto *layout = new QHBoxLayout(this);
		layout->setContentsMargins(6, 0, 6, 0);
		layout->addWidget(label);
		hide();
	}

	void refresh()
	{
		bool live = pl_multistream_active();
		QStringList parts;
		QStringList tips;
		qint64 now = QDateTime::currentMSecsSinceEpoch();

		for (size_t i = 0; i < pl_multistream_count(); i++) {
			pl_dest_info info;
			pl_dest_status status;
			if (!pl_multistream_get(i, &info) || !info.enabled || !pl_multistream_dest_in_format(&info)) {
				continue;
			}
			pl_multistream_get_status(i, &status);
			if (!live && (status.state == PL_DEST_OFF || status.state == PL_DEST_WAITING)) {
				continue;
			}

			/* Velocidade real: bytes enviados desde a última olhada. */
			Speed &speed = speeds[std::string(info.id)];
			if (status.total_bytes < speed.bytes || !status.total_bytes) {
				speed.kbps = 0.0;
			} else if (speed.ms && now - speed.ms >= 500) {
				double kbps =
					(double)(status.total_bytes - speed.bytes) * 8.0 / (double)(now - speed.ms);
				speed.kbps = speed.kbps > 0.0 ? speed.kbps * 0.6 + kbps * 0.4 : kbps;
			}
			if (!speed.ms || now - speed.ms >= 500 || status.total_bytes < speed.bytes) {
				speed.bytes = status.total_bytes;
				speed.ms = now;
			}

			QString color = QStringLiteral("#8a8a8a");
			QString state = moduleText("Stream.State.Waiting");
			switch (status.state) {
			case PL_DEST_LIVE:
				color = QStringLiteral("#3fb950");
				state = moduleText("Director.OnAir") + QString::fromUtf8(" · ") + mbps(speed.kbps) +
					QStringLiteral(" Mbps");
				break;
			case PL_DEST_CONNECTING:
				color = QStringLiteral("#e0a800");
				state = moduleText("Stream.State.Connecting");
				break;
			case PL_DEST_RECONNECTING:
				color = QStringLiteral("#e0a800");
				state = moduleText("Stream.State.Reconnecting");
				break;
			case PL_DEST_ERROR:
				color = QStringLiteral("#e5484d");
				state = QString::fromUtf8(status.error);
				break;
			default:
				break;
			}
			QString name = QString::fromUtf8(info.name).toHtmlEscaped();
			parts.append(QStringLiteral("<span style='color:%1'>&#9679;</span> %2").arg(color, name));
			tips.append(QString::fromUtf8(info.name) + QStringLiteral(": ") + state);
		}

		if (parts.isEmpty()) {
			hide();
			return;
		}
		label->setText(parts.join(QStringLiteral("&nbsp;&nbsp;")));
		setToolTip(tips.join(QStringLiteral("\n")));
		show();
	}

private:
	struct Speed {
		uint64_t bytes = 0;
		qint64 ms = 0;
		double kbps = 0.0;
	};

	QLabel *label = nullptr;
	std::map<std::string, Speed> speeds;
};

SettingsInjector *injector = nullptr;
StatusDots *dots = nullptr;
QTimer *timer = nullptr;

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_RECORDING_STARTING || event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING) {
		applyRecName();
	}
	if (event == OBS_FRONTEND_EVENT_EXIT) {
		if (timer) {
			timer->stop();
		}
		if (injector) {
			qApp->removeEventFilter(injector);
		}
	}
}

} // namespace

void pl_multistream_ui_load(void)
{
	auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!mainWindow) {
		return;
	}

	injector = new SettingsInjector(mainWindow);
	qApp->installEventFilter(injector);

	if (QStatusBar *bar = mainWindow->statusBar()) {
		dots = new StatusDots(bar);
		bar->insertPermanentWidget(0, dots);
		QObject::connect(dots, &QObject::destroyed, []() { dots = nullptr; });
	}

	timer = new QTimer(mainWindow);
	QObject::connect(timer, &QTimer::timeout, []() {
		if (dots) {
			dots->refresh();
		}
	});
	timer->start(1000);
	obs_frontend_add_event_callback(frontendEvent, nullptr);
	pl_faixas_load();
}

void pl_destinations_window_open(QWidget *parent)
{
	if (destinationsWindow) {
		destinationsWindow->raise();
		destinationsWindow->activateWindow();
		return;
	}
	destinationsWindow = new DestinationsWindow(parent);
	destinationsWindow->show();
}

void pl_record_window_open(QWidget *parent)
{
	pl_destinations_window_open(parent);
	if (destinationsWindow) {
		destinationsWindow->showRecording();
	}
}

void pl_destinations_check(QWidget *parent)
{
	if (checkDialog) {
		checkDialog->raise();
		checkDialog->activateWindow();
		checkDialog->start();
		return;
	}
	checkDialog = new CheckDialog(parent);
	checkDialog->show();
}

QString pl_destinations_key_problems(void)
{
	return keyProblems().join(QStringLiteral("\n"));
}

QString pl_destinations_skipped(void)
{
	QStringList names;
	for (size_t i = 0; i < pl_multistream_count(); i++) {
		pl_dest_info info;
		if (pl_multistream_get(i, &info) && pl_multistream_dest_in_format(&info) &&
		    pl_multistream_dest_skipped(&info)) {
			names.append(moduleText("Dest.SkippedOne").arg(QString::fromUtf8(info.name)));
		}
	}
	return names.join(QStringLiteral("\n"));
}
