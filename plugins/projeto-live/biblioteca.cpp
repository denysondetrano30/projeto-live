/*
 * somun live (06/12): a biblioteca de arquivos de fora (VST e LUT). Ver biblioteca.h.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "biblioteca.h"
#include "artes.h"

#include <obs-module.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSet>
#include <QStringList>
#include <QtEndian>

#include <algorithm>
#include <cstring>

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

const char *titulo(PlBibTipo tipo)
{
	return tipo == PL_BIB_VST ? "Bib.AddVstTitle" : "Bib.AddLutTitle";
}

QStringList filtros(PlBibTipo tipo)
{
	if (tipo == PL_BIB_VST) {
		return {QStringLiteral("*.dll")};
	}
	return {QStringLiteral("*.cube"), QStringLiteral("*.png")};
}

/* As pastas comuns de VST do Windows (as mesmas que o obs-vst procura, versão de 64 bits). */
QStringList pastasDoWindows()
{
	QStringList lista;
#ifdef _WIN32
	QString pf = QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles"));
	QString cpf = QDir::fromNativeSeparators(qEnvironmentVariable("CommonProgramFiles"));
	lista << pf + "/Steinberg/VstPlugins/" << cpf + "/Steinberg/Shared Components/" << cpf + "/VST2"
	      << cpf + "/Steinberg/VST2" << cpf + "/VSTPlugins/" << pf + "/VSTPlugins/";
#endif
	return lista;
}

void juntar(std::vector<PlBibItem> &lista, QSet<QString> &vistos, PlBibTipo tipo, const QString &pasta, bool nosso)
{
	if (!QDir(pasta).exists()) {
		return;
	}
	QDirIterator it(pasta, filtros(tipo), QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
	std::vector<PlBibItem> daqui;
	while (it.hasNext()) {
		QString caminho = it.next();
		QFileInfo info(caminho);
		PlBibItem item;
		item.nome = info.completeBaseName();
		item.caminho = info.absoluteFilePath();
		item.nosso = nosso;
		item.bits32 = tipo == PL_BIB_VST && pl_bib_dll_bits(caminho) == 32;
		QString chave = item.nome.toLower() + (item.bits32 ? QStringLiteral("|32") : QStringLiteral("|64"));
		if (vistos.contains(chave)) {
			continue; /* o mesmo plugin em outra pasta: fica o primeiro (o da biblioteca) */
		}
		vistos.insert(chave);
		daqui.push_back(item);
	}
	std::sort(daqui.begin(), daqui.end(), [](const PlBibItem &a, const PlBibItem &b) {
		int c = a.nome.compare(b.nome, Qt::CaseInsensitive);
		return c != 0 ? c < 0 : (!a.bits32 && b.bits32);
	});
	lista.insert(lista.end(), daqui.begin(), daqui.end());
}

} // namespace

QString pl_bib_pasta(PlBibTipo tipo)
{
	return QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA")) +
	       (tipo == PL_BIB_VST ? QStringLiteral("/somun/VST/") : QStringLiteral("/somun/LUT/"));
}

int pl_bib_dll_bits(const QString &arquivo)
{
	QFile f(arquivo);
	if (!f.open(QFile::ReadOnly)) {
		return 0;
	}
	QByteArray h = f.read(4096);
	if (h.size() < 64 || h[0] != 'M' || h[1] != 'Z') {
		return 0;
	}
	quint32 pe = qFromLittleEndian<quint32>(h.constData() + 60);
	if ((qint64)pe + 6 > h.size() || memcmp(h.constData() + pe, "PE\0\0", 4) != 0) {
		return 0;
	}
	return qFromLittleEndian<quint16>(h.constData() + pe + 4) == 0x014c ? 32 : 64;
}

std::vector<PlBibItem> pl_bib_lista(PlBibTipo tipo)
{
	std::vector<PlBibItem> lista;
	QSet<QString> vistos;
	juntar(lista, vistos, tipo, pl_bib_pasta(tipo), true);
	if (tipo == PL_BIB_VST) {
		for (const QString &pasta : pastasDoWindows()) {
			juntar(lista, vistos, tipo, pasta, false);
		}
	}
	return lista;
}

QString pl_bib_adicionar(PlBibTipo tipo, QWidget *parent, const QString &arquivo)
{
	QString escolhido = arquivo;
	if (escolhido.isEmpty()) {
		escolhido = QFileDialog::getOpenFileName(parent, msg(titulo(tipo)), QString(),
							 msg(tipo == PL_BIB_VST ? "Bib.VstFilter" : "Bib.LutFilter"));
		if (escolhido.isEmpty()) {
			return QString();
		}
	}
	QFileInfo origem(escolhido);
	if (tipo == PL_BIB_VST) {
		int bits = pl_bib_dll_bits(escolhido);
		if (bits != 64) {
			QMessageBox::warning(parent, msg(titulo(tipo)),
					     msg(bits == 32 ? "Bib.Vst32" : "Bib.VstNotDll"));
			return QString();
		}
	} else {
		QString ext = origem.suffix().toLower();
		if (ext != "cube" && ext != "png") {
			QMessageBox::warning(parent, msg(titulo(tipo)), msg("Bib.LutNotLut"));
			return QString();
		}
	}

	QString pasta = pl_bib_pasta(tipo);
	QDir().mkpath(pasta);
	QString destino = pasta + origem.fileName();
	QString jaLa = QFileInfo(destino).absoluteFilePath();
	if (origem.absoluteFilePath().compare(jaLa, Qt::CaseInsensitive) != 0) {
		/* já existe com o mesmo nome: troca pelo novo; se estiver em uso, fica o que já está lá */
		if (QFile::exists(destino)) {
			QFile::remove(destino);
		}
		if (!QFile::exists(destino) && !QFile::copy(escolhido, destino)) {
			QMessageBox::warning(parent, msg(titulo(tipo)), msg("Bib.CopyFailed"));
			return QString();
		}
	}
	blog(LOG_INFO, "[projeto-live] biblioteca: adicionado %s", destino.toUtf8().constData());
	return QFileInfo(destino).absoluteFilePath();
}

bool pl_bib_tirar(PlBibTipo tipo, const PlBibItem &item, QWidget *parent)
{
	if (!item.nosso) {
		return false;
	}
	QString look = pl_look_file();
	if (tipo == PL_BIB_LUT && !look.isEmpty() &&
	    QFileInfo(look).absoluteFilePath().compare(item.caminho, Qt::CaseInsensitive) == 0) {
		QMessageBox::information(parent, msg("Bib.Title"), msg("Bib.LutInUse"));
		return false;
	}
	if (!QFile::remove(item.caminho)) {
		/* um .dll aberto num canal não pode ser apagado pelo Windows */
		QMessageBox::information(parent, msg("Bib.Title"), msg("Bib.VstInUse"));
		return false;
	}
	blog(LOG_INFO, "[projeto-live] biblioteca: tirado %s", item.caminho.toUtf8().constData());
	return true;
}
