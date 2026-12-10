#include "OBSAbout.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QDir>

#include <widgets/OBSBasic.hpp>
#include <utility/RemoteTextThread.hpp>

#include <qt-wrappers.hpp>

#include <json11.hpp>

#include "moc_OBSAbout.cpp"

using namespace json11;

extern bool steam;

OBSAbout::OBSAbout(QWidget *parent) : QDialog(parent), ui(new Ui::OBSAbout)
{
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

	ui->setupUi(this);

	QString bitness;

	if (sizeof(void *) == 4) {
		bitness = " (32 bit)";
	} else if (sizeof(void *) == 8) {
		bitness = " (64 bit)";
	}

	QString ver = obs_get_version_string();

	/* somun (10/12, pedido dela): o Sobre é do somun live — nome, versão do instalador e o crédito ao OBS
	 * Studio (exigência da licença GPL); sem o "Apoie o OBS Project" e sem a lista do Patreon deles. */
	ui->name->setText(QStringLiteral("somun live"));
	QString numero;
	{
		QFile arquivo(QDir(QCoreApplication::applicationDirPath()).filePath("../../../somun-versao.txt"));
		if (arquivo.open(QIODevice::ReadOnly)) {
			numero = QString::fromUtf8(arquivo.readAll()).trimmed();
		}
	}
	ui->version->setText(numero.isEmpty() ? QString::fromUtf8("versão de teste")
					      : QString::fromUtf8("versão %1").arg(numero));
	ui->version->setToolTip(QString::fromUtf8("OBS Studio %1%2 por baixo").arg(ver, bitness));

	ui->contribute->hide();
	ui->donate->hide();
	ui->getInvolved->hide();

	ui->about->setText("<a href='#'>" + QTStr("About") + "</a>");
	ui->authors->setText("<a href='#'>" + QTStr("About.Authors") + "</a>");
	ui->license->setText("<a href='#'>" + QTStr("About.License") + "</a>");

	ui->name->setProperty("class", "text-heading");
	ui->version->setProperty("class", "text-large");
	ui->about->setProperty("class", "bg-base");
	ui->authors->setProperty("class", "bg-base");
	ui->license->setProperty("class", "bg-base");
	ui->info->setProperty("class", "");

	connect(ui->about, &ClickableLabel::clicked, this, &OBSAbout::ShowAbout);
	connect(ui->authors, &ClickableLabel::clicked, this, &OBSAbout::ShowAuthors);
	connect(ui->license, &ClickableLabel::clicked, this, &OBSAbout::ShowLicense);

	ShowAbout();
}

void OBSAbout::ShowAbout()
{
	ui->textBrowser->setHtml(QString::fromUtf8(
		"<h1 style=\"font-weight:200;\">som<b style=\"font-weight:800;\">un</b>"
		"<span style=\"color:#E5483B;\">.</span></h1>"
		"<p style=\"font-size:16px;\">tudo que ecoa em unidade.</p>"
		"<p>Feito com o <b>OBS Studio</b> (GPL-2.0), obsproject.com — os autores estão em Autores e as "
		"licenças em Licenças.</p>"));
}

void OBSAbout::ShowAuthors()
{
	std::string path;
	QString error = QTStr("About.Error").arg("https://github.com/obsproject/obs-studio/blob/master/AUTHORS");

#ifdef __APPLE__
	if (!GetDataFilePath("AUTHORS", path)) {
#else
	if (!GetDataFilePath("authors/AUTHORS", path)) {
#endif
		ui->textBrowser->setPlainText(error);
		return;
	}

	ui->textBrowser->setPlainText(QString::fromStdString(path));

	BPtr<char> text = os_quick_read_utf8_file(path.c_str());

	if (!text || !*text) {
		ui->textBrowser->setPlainText(error);
		return;
	}

	ui->textBrowser->setPlainText(QT_UTF8(text));
}

void OBSAbout::ShowLicense()
{
	std::string path;
	QString error = QTStr("About.Error").arg("https://github.com/obsproject/obs-studio/blob/master/COPYING");

	if (!GetDataFilePath("license/gplv2.txt", path)) {
		ui->textBrowser->setPlainText(error);
		return;
	}

	BPtr<char> text = os_quick_read_utf8_file(path.c_str());

	if (!text || !*text) {
		ui->textBrowser->setPlainText(error);
		return;
	}

	ui->textBrowser->setPlainText(QT_UTF8(text));
}
