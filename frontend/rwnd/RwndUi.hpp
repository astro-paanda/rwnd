/* Rwnd: the pieces of the main window that OBS doesn't have. GPL-2.0-or-later. */
#pragma once

#include <QDockWidget>
#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>

class QHBoxLayout;

namespace rwnd {
/* the icon is drawn in `color` at whatever size is asked for */
QIcon icon(const char *name, const QColor &color = QColor(0xc9, 0xc9, 0xd1), const QColor &on = QColor());
extern const char *version;
} // namespace rwnd

class RwndHeader : public QFrame {
	Q_OBJECT
	QLabel *status;

public:
	QPushButton *add, *setup, *update;
	QToolButton *undo, *redo, *studio, *preview, *full, *settings, *more;
	RwndHeader(QWidget *parent, QAction *undoAction, QAction *redoAction);
	void setStatus(const QString &text);
};

/* Rewind, save, screenshot on the left; go live and record on the right */
class RwndBar : public QFrame {
	Q_OBJECT

public:
	QPushButton *replay, *save, *lengths, *look_, *mark, *shot, *clean, *split, *pause, *live, *rec;
	explicit RwndBar(QWidget *parent);
	static void look(QPushButton *b, const char *state);
};

/* a dock's title with its buttons on the same line */
class RwndDockTitle : public QFrame {
	Q_OBJECT
	QHBoxLayout *row;
	QLabel *name;

public:
	RwndDockTitle(QDockWidget *dock, bool card);
	QToolButton *button(const char *iconName, const QString &tip);
	void refresh();
};
