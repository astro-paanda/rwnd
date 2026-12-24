#include "RwndUi.hpp"
#include "RwndIconData.inc"

#include <QDockWidget>
#include <QTimer>
#include <QPointer>
#include <QMainWindow>
#include <QAction>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QPainter>
#include <QStyle>
#include <QSvgRenderer>

#include "moc_RwndUi.cpp"

namespace rwnd {

#ifndef RWND_VERSION
#define RWND_VERSION "2.0.0"
#endif
const char *version = RWND_VERSION;

class Engine : public QIconEngine {
	QString body;
	QColor off, on;

public:
	Engine(const QString &b, const QColor &c, const QColor &o) : body(b), off(c), on(o) {}
	QIconEngine *clone() const override { return new Engine(*this); }
	void paint(QPainter *p, const QRect &r, QIcon::Mode mode, QIcon::State state) override
	{
		QColor c = state == QIcon::On && on.isValid() ? on : off;
		if (mode == QIcon::Disabled) {
			c.setAlphaF(0.35f);
		}
		/* shapes marked "d" have a faint fill behind the outline */
		QString faint = body;
		faint.replace("class=\"d\"", QString("fill=\"%1\" fill-opacity=\"%2\"")
						     .arg(c.name())
						     .arg(0.16 * c.alphaF()));
		const QString svg = QString("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" "
					    "stroke=\"%1\" stroke-opacity=\"%2\" stroke-width=\"%4\" stroke-linecap=\"round\" "
					    "stroke-linejoin=\"round\">%3</svg>")
					    .arg(c.name())
					    .arg(c.alphaF())
					    .arg(faint)
					    .arg(body.contains("h.01") && body.size() < 60 ? "2.6" : "1.6");
		QSvgRenderer(svg.toUtf8()).render(p, QRectF(r));
	}
	QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
	{
		QPixmap px(size);
		px.fill(Qt::transparent);
		QPainter p(&px);
		paint(&p, QRect(QPoint(), size), mode, state);
		return px;
	}
};

QIcon icon(const char *name, const QColor &color, const QColor &on)
{
	for (const auto &i : icons) {
		if (!strcmp(i.name, name)) {
			return QIcon(new Engine(QString::fromUtf8(i.svg), color, on));
		}
	}
	return {};
}

} // namespace rwnd

static QToolButton *tool(QWidget *parent, const char *iconName, const QString &tip)
{
	auto b = new QToolButton(parent);
	b->setIcon(rwnd::icon(iconName, QColor(0xa1, 0xa1, 0xaa), QColor(0x4c, 0x8d, 0xff)));
	b->setIconSize({18, 18});
	b->setFixedSize(32, 32);
	b->setToolTip(tip);
	b->setAccessibleName(tip);
	b->setProperty("class", "rwnd-tool");
	b->setFocusPolicy(Qt::TabFocus);
	return b;
}

RwndHeader::RwndHeader(QWidget *parent, QAction *undoAction, QAction *redoAction) : QFrame(parent)
{
	setObjectName("rwndHeader");
	auto row = new QHBoxLayout(this);
	row->setContentsMargins(4, 10, 2, 10);
	row->setSpacing(2);
	auto logo = new QLabel(this);
	logo->setPixmap(QIcon(":/rwnd/rwnd.png").pixmap(QSize(32, 32), devicePixelRatioF()));
	logo->setFixedSize(32, 32);
	auto name = new QLabel("Rwnd", this);
	name->setObjectName("rwndName");
	status = new QLabel(this);
	status->setObjectName("rwndStatus");
	status->setMinimumWidth(1);
	auto words = new QVBoxLayout();
	words->setSpacing(0);
	words->addWidget(name);
	words->addWidget(status);
	row->addWidget(logo);
	row->addSpacing(10);
	row->addLayout(words, 1);
	update = new QPushButton(this);
	update->setObjectName("rwndUpdate");
	update->hide();
	row->addWidget(update);
	row->addSpacing(6);
	add = new QPushButton(rwnd::icon("plus", QColor(0xec, 0xec, 0xf0)), tr("Add source"), this);
	add->setObjectName("rwndAdd");
	add->setIconSize({18, 18});
	row->addWidget(add);
	setup = new QPushButton(rwnd::icon("bolt", QColor(0xec, 0xec, 0xf0)), tr("Setup"), this);
	setup->setObjectName("rwndAdd");
	setup->setIconSize({18, 18});
	setup->setToolTip(tr("Rewind, going live in several places, sound and extra files"));
	row->addSpacing(6);
	row->addWidget(setup);
	row->addSpacing(8);
	undo = tool(this, "undo", tr("Undo"));
	redo = tool(this, "redo", tr("Redo"));
	studio = tool(this, "split", tr("Studio mode"));
	studio->setCheckable(true);
	preview = tool(this, "eye", tr("Preview on or off"));
	full = tool(this, "full", tr("Full screen (F11)"));
	settings = tool(this, "gear", tr("Settings"));
	more = tool(this, "more", tr("Menu"));
	more->setPopupMode(QToolButton::InstantPopup);
	for (auto b : {undo, redo, studio, preview, full, settings, more}) {
		row->addWidget(b);
	}
	const QList<QPair<QToolButton *, QAction *>> pairs{{undo, undoAction}, {redo, redoAction}};
	for (const auto &[b, a] : pairs) {
		QToolButton *button = b;
		QAction *action = a;
		connect(button, &QToolButton::clicked, action, &QAction::trigger);
		auto sync = [button, action] {
			button->setEnabled(action->isEnabled());
			button->setToolTip(action->text().remove('&') + " (" +
					   action->shortcut().toString(QKeySequence::NativeText) + ")");
		};
		connect(action, &QAction::changed, button, sync);
		sync();
	}
}

void RwndHeader::setStatus(const QString &text)
{
	if (status->text() != text) {
		status->setText(text);
	}
}

RwndBar::RwndBar(QWidget *parent) : QFrame(parent)
{
	setObjectName("rwndBar");
	auto row = new QHBoxLayout(this);
	row->setContentsMargins(8, 8, 8, 8);
	row->setSpacing(8);
	const QColor text(0xec, 0xec, 0xf0);
	auto make = [&](const char *iconName, const QString &label, const char *id) {
		auto b = new QPushButton(rwnd::icon(iconName, text), label, this);
		b->setIconSize({18, 18});
		b->setObjectName(id);
		b->setFocusPolicy(Qt::TabFocus);
		return b;
	};
	replay = make("loop", tr("Rewind"), "rwndReplay");
	save = make("cut", {}, "rwndSave");
	lengths = make("down", {}, "rwndSmall");
	lengths->setToolTip(tr("Save a longer stretch"));
	lengths->setAccessibleName(lengths->toolTip());
	look_ = make("clips", {}, "rwndSmall");
	look_->setToolTip(tr("Look back and cut a clip"));
	look_->setAccessibleName(look_->toolTip());
	mark = make("flag", {}, "rwndSmall");
	mark->setToolTip(tr("Mark this moment"));
	mark->setAccessibleName(mark->toolTip());
	shot = make("photo", {}, "rwndShot");
	shot->setToolTip(tr("Take a screenshot"));
	shot->setAccessibleName(shot->toolTip());
	clean = make("clean", tr("Clean"), "rwndClean");
	clean->setToolTip(tr("Record a clean picture while the stream keeps its overlays"));
	split = make("split", tr("Split"), "rwndSplit");
	split->setToolTip(tr("Carry on recording in a new file"));
	pause = make("pause", tr("Pause"), "rwndPause");
	live = make("cast", tr("Go live"), "rwndLive");
	rec = new QPushButton(tr("Record"), this);
	rec->setObjectName("rwndRec");
	rec->setFocusPolicy(Qt::TabFocus);
	row->addWidget(replay);
	auto joined = new QHBoxLayout();
	joined->setSpacing(2);
	joined->addWidget(save);
	joined->addWidget(lengths);
	row->addLayout(joined);
	row->addWidget(look_);
	row->addWidget(mark);
	row->addWidget(shot);
	row->addWidget(clean);
	row->addStretch(1);
	row->addWidget(split);
	row->addWidget(pause);
	row->addWidget(live);
	row->addWidget(rec);
	split->hide();
	pause->hide();
}

void RwndBar::look(QPushButton *b, const char *state)
{
	b->setProperty("state", state);
	b->style()->unpolish(b);
	b->style()->polish(b);
}

RwndDockTitle::RwndDockTitle(QDockWidget *dock, bool card) : QFrame(dock)
{
	setObjectName(card ? "rwndCardTitle" : "rwndPlainTitle");
	row = new QHBoxLayout(this);
	row->setContentsMargins(12, 6, 8, 4);
	row->setSpacing(0);
	name = new QLabel(dock->windowTitle(), this);
	name->setObjectName("rwndDockName");
	row->addWidget(name);
	row->addStretch(1);
	setMinimumHeight(38);
	connect(dock, &QDockWidget::windowTitleChanged, name, &QLabel::setText);

	/* A dock that shares its place with others already has its name on the tab above it. Closing or moving
	 * one dock changes this for its neighbours too, so every title looks again. */
	static QList<QPointer<RwndDockTitle>> titles;
	titles.removeAll(nullptr);
	titles.append(this);
	auto all = [] {
		for (const QPointer<RwndDockTitle> &t : titles) {
			if (t) {
				QTimer::singleShot(0, t, &RwndDockTitle::refresh);
			}
		}
	};
	connect(dock, &QDockWidget::visibilityChanged, this, all);
	connect(dock, &QDockWidget::topLevelChanged, this, all);
	connect(dock, &QDockWidget::dockLocationChanged, this, all);
}

void RwndDockTitle::refresh()
{
	auto dock = qobject_cast<QDockWidget *>(parentWidget());
	auto window = dock ? qobject_cast<QMainWindow *>(dock->parentWidget()) : nullptr;
	bool tabbed = false;
	if (window && !dock->isFloating()) {
		for (QDockWidget *other : window->tabifiedDockWidgets(dock)) {
			tabbed = tabbed || !other->isHidden();
		}
	}
	name->setVisible(!tabbed);
}

QToolButton *RwndDockTitle::button(const char *iconName, const QString &tip)
{
	auto b = tool(this, iconName, tip);
	b->setFixedSize(28, 28);
	b->setIconSize({16, 16});
	row->addWidget(b);
	return b;
}
