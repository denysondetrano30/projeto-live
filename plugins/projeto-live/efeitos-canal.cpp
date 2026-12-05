/*
 * somun live — efeitos dentro do canal (veja efeitos-canal.h). Pedido 05, etapa 2 (03/12/2026).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "efeitos-canal.h"
#include "somun-som.h"
#include "somun-style.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>

#include <QAbstractItemModel>
#include <QApplication>
#include <QColor>
#include <QFont>
#include <QEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QSizePolicy>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QtEndian>
#include <QTimer>
#include <QVBoxLayout>

#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

QString msg(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* Os efeitos soltos do "+ efeito", na ordem do menu (decisão dela: sem prontos por tipo) */
struct Efeito {
	const char *id;
	const char *texto;
};

const std::vector<Efeito> &principais()
{
	static const std::vector<Efeito> lista = {
		{"noise_suppress_filter_v2", "Som.Fx.Noise"},
		{"compressor_filter", "Som.Fx.Compressor"},
		{"basic_eq_filter", "Som.Fx.Eq"},
		{"limiter_filter", "Som.Fx.Limiter"},
		{"noise_gate_filter", "Som.Fx.Gate"},
	};
	return lista;
}

const char *const VST_ID = "vst_filter";

/* (05/12) Pasta onde o "Instalar um VST…" guarda os plugins (o obs-vst também procura nela). */
QString pastaVst()
{
	return QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA")) + "/somun/VST/";
}

/* 32 = .dll de 32 bits (não abre no live, que é 64 bits); 64 = ok; 0 = não é um .dll do Windows. */
int bitsDaDll(const QString &arquivo)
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

class EfeitosCanal : public QWidget {
public:
	EfeitosCanal(QWidget *parent, obs_source_t *canal) : QWidget(parent), fonte(obs_source_get_weak_source(canal))
	{
		auto *col = new QVBoxLayout(this);
		col->setContentsMargins(0, 2, 0, 2);
		col->setSpacing(3);

		lista = new QListWidget(this);
		/* 03/12: o arrastar é nosso (o da lista não mudava a ordem); a linha não cresce para não roubar
		 * espaço do fader */
		setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		lista->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		lista->setDragDropMode(QAbstractItemView::NoDragDrop);
		lista->setSelectionMode(QAbstractItemView::SingleSelection);
		lista->setMouseTracking(true);
		lista->viewport()->installEventFilter(this);
		lista->setFocusPolicy(Qt::NoFocus);
		lista->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		lista->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		lista->setTextElideMode(Qt::ElideRight);
		lista->setSpacing(1);
		lista->setToolTip(msg("Som.Fx.Tip"));
		lista->setContextMenuPolicy(Qt::CustomContextMenu);
		lista->setStyleSheet(
			QString("QListWidget { background: transparent; border: none; outline: none; }"
				"QListWidget::item { background: %1; border: 1px solid %2; border-radius: 9px;"
				" padding: 1px 6px; font-size: 11px; color: %3; }"
				"QListWidget::item:selected, QListWidget::item:hover { background: %4; color: %3; }")
				.arg(QString(SOMUN_PANEL2), QString(SOMUN_LINE2), QString(SOMUN_TEXT),
				     QString(SOMUN_LINE)));
		col->addWidget(lista);

		mais = new QPushButton(msg("Som.AddEffect"), this);
		mais->setAutoDefault(false);
		mais->setFixedHeight(22);
		mais->setStyleSheet(QString("QPushButton { background: transparent; border: 1px dashed %1;"
					    " border-radius: 9px; color: %2; font-size: 11px; padding: 0 6px; }"
					    "QPushButton:hover { color: %3; }")
					    .arg(QString(SOMUN_LINE2), QString(SOMUN_GRAY), QString(SOMUN_TEXT)));
		col->addWidget(mais);

		connect(mais, &QPushButton::clicked, this, [this]() { menuMais(); });
		connect(lista, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
			menuEfeito(lista->itemAt(pos), lista->viewport()->mapToGlobal(pos));
		});

		auto *relogio = new QTimer(this);
		relogio->setInterval(700);
		connect(relogio, &QTimer::timeout, this, [this]() { atualizar(); });
		relogio->start();
		atualizar();
	}

	~EfeitosCanal() override { obs_weak_source_release(fonte); }

protected:
	/* clicar ajusta; segurar e arrastar até outra etiqueta muda a ordem */
	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		if (obj != lista->viewport()) {
			return QWidget::eventFilter(obj, ev);
		}
		if (ev->type() == QEvent::MouseButtonPress) {
			auto *m = static_cast<QMouseEvent *>(ev);
			if (m->button() == Qt::LeftButton) {
				pegada = lista->row(lista->itemAt(m->position().toPoint()));
				inicio = m->position().toPoint();
				arrastando = false;
				return pegada >= 0;
			}
		} else if (ev->type() == QEvent::MouseMove && pegada >= 0) {
			auto *m = static_cast<QMouseEvent *>(ev);
			QPoint aqui = m->position().toPoint();
			if (!arrastando && (aqui - inicio).manhattanLength() >= QApplication::startDragDistance()) {
				arrastando = true;
				lista->viewport()->setCursor(Qt::ClosedHandCursor);
			}
			if (arrastando) {
				int alvo = linhaAlvo(aqui);
				/* a etiqueta onde vai cair fica marcada */
				lista->clearSelection();
				if (alvo >= 0 && alvo != pegada) {
					lista->item(alvo)->setSelected(true);
				}
			}
			return true;
		} else if (ev->type() == QEvent::MouseButtonRelease && pegada >= 0) {
			auto *m = static_cast<QMouseEvent *>(ev);
			int de = pegada;
			pegada = -1;
			lista->viewport()->unsetCursor();
			lista->clearSelection();
			if (arrastando) {
				arrastando = false;
				int para = linhaAlvo(m->position().toPoint());
				if (para != de) {
					mover(de, para);
				} else {
					mostrada.clear();
					atualizar();
				}
			} else {
				ajustar(lista->item(de));
			}
			return true;
		}
		return QWidget::eventFilter(obj, ev);
	}

private:
	struct Visto {
		std::string nome;
		bool ligado;
	};

	static void juntar(obs_source_t *, obs_source_t *filtro, void *param)
	{
		auto *v = static_cast<std::vector<Visto> *>(param);
		v->push_back({obs_source_get_name(filtro), obs_source_enabled(filtro)});
	}

	std::vector<Visto> efeitosAgora()
	{
		std::vector<Visto> v;
		obs_source_t *canal = obs_weak_source_get_source(fonte);
		if (canal) {
			obs_source_enum_filters(canal, juntar, &v);
			obs_source_release(canal);
		}
		return v;
	}

	/* refaz as etiquetas só quando algo mudou (efeito posto, tirado, renomeado, ligado/desligado) */
	/* a etiqueta embaixo do ponteiro (acima da primeira = primeira; abaixo da última = última) */
	int linhaAlvo(const QPoint &p)
	{
		int n = lista->count();
		if (n == 0) {
			return -1;
		}
		QListWidgetItem *item = lista->itemAt(QPoint(lista->viewport()->width() / 2, p.y()));
		if (item) {
			return lista->row(item);
		}
		return p.y() < lista->visualItemRect(lista->item(0)).top() ? 0 : n - 1;
	}

	/* muda o efeito da posição "de" para "para" na corrente do canal */
	void mover(int de, int para)
	{
		obs_source_t *canal = obs_weak_source_get_source(fonte);
		obs_source_t *filtro = filtroDo(lista->item(de), canal);
		obs_source_t *outro = filtroDo(lista->item(para), canal);
		if (filtro && outro) {
			int destino = obs_source_filter_get_index(canal, outro);
			if (destino >= 0) {
				obs_source_filter_set_index(canal, filtro, (size_t)destino);
				guardar();
			}
		}
		obs_source_release(outro);
		obs_source_release(filtro);
		obs_source_release(canal);
		mostrada.clear();
		atualizar();
	}

	void atualizar()
	{
		if (pegada >= 0) {
			return; /* no meio de um arrastar: não refaz a lista embaixo do dedo */
		}
		std::vector<Visto> v = efeitosAgora();
		QStringList assinatura;
		for (const Visto &e : v) {
			assinatura << QString::fromUtf8(e.nome.c_str()) + (e.ligado ? "|1" : "|0");
		}
		if (montada && assinatura == mostrada) {
			return;
		}
		mostrada = assinatura;
		montada = true; /* 03/12: sem isto, canal sem efeito ficava com a lista vazia de ~190 px */
		montando = true;
		lista->clear();
		for (const Visto &e : v) {
			QString nome = QString::fromUtf8(e.nome.c_str());
			auto *item = new QListWidgetItem(nome, lista);
			item->setData(Qt::UserRole, nome);
			item->setToolTip(e.ligado ? nome : nome + " · " + msg("Som.Fx.OffShort"));
			if (!e.ligado) {
				item->setForeground(QColor(SOMUN_GRAY));
				QFont f = item->font();
				f.setStrikeOut(true);
				item->setFont(f);
			}
		}
		montando = false;
		int linha = lista->count() ? lista->sizeHintForRow(0) + 2 * lista->spacing() + 2 : 0;
		lista->setFixedHeight(lista->count() * linha + (lista->count() ? 2 : 0));
		lista->setVisible(lista->count() > 0);
	}

	obs_source_t *filtroDo(QListWidgetItem *item, obs_source_t *canal)
	{
		if (!item || !canal) {
			return nullptr;
		}
		QByteArray nome = item->data(Qt::UserRole).toString().toUtf8();
		return obs_source_get_filter_by_name(canal, nome.constData());
	}

	void ajustar(QListWidgetItem *item)
	{
		obs_source_t *canal = obs_weak_source_get_source(fonte);
		obs_source_t *filtro = filtroDo(item, canal);
		if (filtro) {
			obs_frontend_open_source_properties(filtro);
			obs_source_release(filtro);
		}
		obs_source_release(canal);
		lista->clearSelection();
	}

	void menuEfeito(QListWidgetItem *item, const QPoint &onde)
	{
		obs_source_t *canal = obs_weak_source_get_source(fonte);
		obs_source_t *filtro = filtroDo(item, canal);
		if (!filtro) {
			obs_source_release(canal);
			return;
		}
		QMenu menu(this);
		QAction *ligado = menu.addAction(msg("Som.Fx.On"));
		ligado->setCheckable(true);
		ligado->setChecked(obs_source_enabled(filtro));
		QAction *ajuste = menu.addAction(msg("Som.Fx.Adjust"));
		menu.addSeparator();
		QAction *tirar = menu.addAction(msg("Som.Fx.Remove"));
		QAction *escolha = menu.exec(onde);
		if (escolha == ligado) {
			obs_source_set_enabled(filtro, ligado->isChecked());
			guardar();
		} else if (escolha == ajuste) {
			obs_frontend_open_source_properties(filtro);
		} else if (escolha == tirar) {
			obs_source_filter_remove(canal, filtro);
			guardar();
		}
		obs_source_release(filtro);
		obs_source_release(canal);
		atualizar();
	}

	void menuMais()
	{
		QMenu menu(this);
		std::set<std::string> jaNoMenu;
		for (const Efeito &e : principais()) {
			jaNoMenu.insert(e.id);
			if (!obs_get_source_output_flags(e.id)) {
				continue; /* este efeito não veio no programa */
			}
			QString id = e.id;
			connect(menu.addAction(msg(e.texto)), &QAction::triggered, this,
				[this, id, e]() { porEfeito(id, msg(e.texto), false); });
		}
		menu.addSeparator();
		jaNoMenu.insert(VST_ID);
		if (obs_get_source_output_flags(VST_ID)) {
			connect(menu.addAction(msg("Som.Fx.Vst")), &QAction::triggered, this,
				[this]() { porEfeito(VST_ID, msg("Som.Fx.VstName"), true); });
			connect(menu.addAction(msg("Som.Fx.VstInstall")), &QAction::triggered, this,
				[this]() { instalarVst(); });
		}
		/* o resto dos efeitos de som do programa, para nada ficar de fora */
		QMenu *outros = menu.addMenu(msg("Som.Fx.Others"));
		const char *id = nullptr;
		for (size_t i = 0; obs_enum_filter_types(i, &id); i++) {
			uint32_t flags = obs_get_source_output_flags(id);
			if (!(flags & OBS_SOURCE_AUDIO) || (flags & OBS_SOURCE_VIDEO) ||
			    (flags & (OBS_SOURCE_CAP_DISABLED | OBS_SOURCE_CAP_OBSOLETE)) || jaNoMenu.count(id)) {
				continue;
			}
			QString qid = QString::fromUtf8(id);
			QString nome = QString::fromUtf8(obs_source_get_display_name(id));
			connect(outros->addAction(nome), &QAction::triggered, this,
				[this, qid, nome]() { porEfeito(qid, nome, false); });
		}
		outros->setEnabled(!outros->isEmpty());
		menu.exec(mais->mapToGlobal(QPoint(0, mais->height())));
	}

	/* põe o efeito no fim da corrente; o VST já abre o ajuste (é preciso escolher qual plugin) */
	/* (05/12, pedido dela) "Instalar um VST…": escolhe o .dll, o live copia para a pasta dele (sem
	 * administrador) e já põe o efeito neste canal com o plugin escolhido. 32 bits é recusado com aviso. */
	void instalarVst()
	{
		QString arquivo = QFileDialog::getOpenFileName(this, msg("Som.Fx.VstInstallTitle"), QString(),
							       msg("Som.Fx.VstInstallFilter"));
		if (arquivo.isEmpty()) {
			return;
		}
		int bits = bitsDaDll(arquivo);
		if (bits != 64) {
			QMessageBox::warning(this, msg("Som.Fx.VstInstallTitle"),
					     msg(bits == 32 ? "Som.Fx.Vst32" : "Som.Fx.VstNotDll"));
			return;
		}
		QString pasta = pastaVst();
		QDir().mkpath(pasta);
		QFileInfo origem(arquivo);
		QString destino = pasta + origem.fileName();
		QString jaLa = QFileInfo(destino).absoluteFilePath();
		if (origem.absoluteFilePath().compare(jaLa, Qt::CaseInsensitive) != 0) {
			/* já instalado: troca pelo novo; se estiver em uso (aberto em outro canal), fica o que já está lá */
			if (QFile::exists(destino)) {
				QFile::remove(destino);
			}
			if (!QFile::exists(destino) && !QFile::copy(arquivo, destino)) {
				QMessageBox::warning(this, msg("Som.Fx.VstInstallTitle"), msg("Som.Fx.VstCopyFailed"));
				return;
			}
		}
		blog(LOG_INFO, "[projeto-live] VST instalado: %s", destino.toUtf8().constData());
		obs_data_t *ajustes = obs_data_create();
		obs_data_set_string(ajustes, "plugin_path", destino.toUtf8().constData());
		porEfeito(VST_ID, origem.completeBaseName(), true, ajustes);
		obs_data_release(ajustes);
	}

	void porEfeito(const QString &id, const QString &texto, bool abrirAjuste, obs_data_t *ajustes = nullptr)
	{
		obs_source_t *canal = obs_weak_source_get_source(fonte);
		if (!canal) {
			return;
		}
		QString nome = texto;
		for (int n = 2;; n++) {
			obs_source_t *igual = obs_source_get_filter_by_name(canal, nome.toUtf8().constData());
			if (!igual) {
				break;
			}
			obs_source_release(igual);
			nome = QString("%1 %2").arg(texto).arg(n);
		}
		obs_source_t *filtro =
			obs_source_create(id.toUtf8().constData(), nome.toUtf8().constData(), ajustes, nullptr);
		if (filtro) {
			obs_source_filter_add(canal, filtro);
			guardar();
			if (abrirAjuste) {
				obs_frontend_open_source_properties(filtro);
			}
			obs_source_release(filtro);
		}
		obs_source_release(canal);
		atualizar();
	}

	/* os canais da placa moram em somun-som.json; os outros na coleção de cenas */
	void guardar()
	{
		pl_som_salvar();
		obs_frontend_save();
	}

	obs_weak_source_t *fonte = nullptr;
	QListWidget *lista = nullptr;
	QPushButton *mais = nullptr;
	QStringList mostrada;
	bool montando = false;
	bool montada = false;
	int pegada = -1;
	QPoint inicio;
	bool arrastando = false;
};

} // namespace

QWidget *pl_efeitos_canal_create(QWidget *parent, struct obs_source *canal)
{
	return new EfeitosCanal(parent, canal);
}
