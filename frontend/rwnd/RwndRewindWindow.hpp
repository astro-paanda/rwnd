/* Rwnd: looks back through the rewind and cuts clips out of it. GPL-2.0-or-later. */
#pragma once

#include "RwndRewind.hpp"

#include <QDialog>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>

class OBSBasic;
class QLabel;
class QPushButton;
class QToolButton;

class RwndTimeline : public QWidget {
	Q_OBJECT
	enum Grip { None, Head, In, Out, Pan };
	int64_t first = 0, last = 0; /* what there is */
	int64_t from = 0, to = 0;    /* what is shown */
	bool whole = true;
	Grip grip = None;
	QPoint pressed;
	int64_t pressedFrom = 0;
	std::vector<std::pair<int64_t, float>> levels;
	std::vector<RwndMark> marks;

	double x(int64_t at) const;
	int64_t at(double x) const;
	Grip gripAt(const QPoint &p) const;

public:
	int64_t head = 0, in = 0, out = 0;
	explicit RwndTimeline(QWidget *parent);
	void set(int64_t first, int64_t last, std::vector<std::pair<int64_t, float>> levels, std::vector<RwndMark> marks);
	void zoom(double by, double around);
	void show(int64_t a, int64_t b);
	void showAll();
	const std::vector<RwndMark> &allMarks() const { return marks; }
	QSize sizeHint() const override { return {600, 110}; }

signals:
	void moved(int64_t at);
	void changed();

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *) override;
	void mouseMoveEvent(QMouseEvent *) override;
	void mouseReleaseEvent(QMouseEvent *) override;
	void wheelEvent(QWheelEvent *) override;
};

class RwndRewindWindow : public QDialog {
	Q_OBJECT
	OBSBasic *main;
	RwndTimeline *line;
	QLabel *picture, *facts, *length, *empty;
	QPushButton *save;
	QToolButton *before, *after;
	QWidget *tools;
	QTimer tick, settle;
	QThreadPool pool;
	QImage shown;
	int64_t wanted = 0;
	bool wantExact = false, working = false, fresh = true;

	void refresh();
	void look(int64_t at, bool exact);
	void next();
	void paint();
	void toMark(int way);
	void saveClip();
	void step(int64_t by);

public:
	explicit RwndRewindWindow(OBSBasic *main);
	~RwndRewindWindow() override;
	void toLatest();

protected:
	void resizeEvent(QResizeEvent *) override;
	void showEvent(QShowEvent *) override;
	void hideEvent(QHideEvent *) override;
	void keyPressEvent(QKeyEvent *) override;
};
