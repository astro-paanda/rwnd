#include "RwndRewindWindow.hpp"
#include "RwndSession.hpp"
#include "RwndUi.hpp"

#include <widgets/OBSBasic.hpp>

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "moc_RwndRewindWindow.cpp"

static constexpr int64_t second = 1000000;
static const QColor blue(76, 141, 255), soft(161, 161, 170), card(23, 23, 26), warm(240, 180, 60);

static QString length_(int64_t us, bool tenths = false)
{
	const int64_t t = std::max<int64_t>(0, us) / (second / 10), s = t / 10;
	QString r = s >= 3600 ? QString("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'))
			      : QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
	return tenths ? r + "." + QString::number(t % 10) : r;
}

/* ---------- the timeline ---------- */

RwndTimeline::RwndTimeline(QWidget *parent) : QWidget(parent)
{
	setMouseTracking(true);
	setMinimumHeight(110);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setAccessibleName(tr("Timeline"));
}

double RwndTimeline::x(int64_t at_) const
{
	return to > from ? 8 + double(at_ - from) / double(to - from) * (width() - 16) : 8;
}

int64_t RwndTimeline::at(double x_) const
{
	return from + int64_t(std::clamp((x_ - 8) / std::max(1, width() - 16), 0., 1.) * double(to - from));
}

void RwndTimeline::set(int64_t a, int64_t b, std::vector<std::pair<int64_t, float>> l, std::vector<RwndMark> m)
{
	first = a;
	last = b;
	levels = std::move(l);
	marks = std::move(m);
	if (whole) {
		from = a;
		to = b;
	} else {
		show(from, to);
	}
	head = std::clamp(head, a, b);
	in = std::clamp(in, a, b);
	out = std::clamp(out, in, b);
	update();
}

void RwndTimeline::show(int64_t a, int64_t b)
{
	const int64_t all = last - first, span = std::clamp<int64_t>(b - a, std::min(all, 5 * second), std::max<int64_t>(all, 1));
	whole = span >= all;
	from = std::clamp(a, first, std::max(first, last - span));
	to = from + span;
	update();
}

void RwndTimeline::showAll()
{
	show(first, last);
}

void RwndTimeline::zoom(double by, double around)
{
	const int64_t mid = at(around);
	const double part = to > from ? double(mid - from) / double(to - from) : 0.5;
	const int64_t span = int64_t(double(to - from) * by);
	show(mid - int64_t(part * double(span)), mid + int64_t((1 - part) * double(span)));
}

void RwndTimeline::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF box(0, 22, width(), height() - 22);
	p.setPen(Qt::NoPen);
	p.setBrush(card);
	p.drawRoundedRect(box, 8, 8);
	if (to <= from) {
		return;
	}
	/* times count back from now, because that is how a moment is remembered */
	const double wide = width() - 16;
	static const int steps[] = {1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800};
	int64_t step = 3600 * second;
	for (const int s : steps) {
		if (double(s * second) / double(to - from) * wide > 74) {
			step = s * second;
			break;
		}
	}
	QFont f = font();
	f.setPointSizeF(8);
	p.setFont(f);
	for (int64_t t = (last - to) / step * step; last - t >= from; t += step) {
		const double at_ = x(last - t);
		if (last - t > to) {
			continue;
		}
		p.setPen(soft);
		const QString text = t ? "-" + length_(t) : tr("now");
		const double w = p.fontMetrics().horizontalAdvance(text);
		p.drawText(QPointF(std::clamp(at_ - w / 2, 2., width() - w - 2), 14), text);
		p.setPen(QColor(255, 255, 255, 14));
		p.drawLine(QPointF(at_, 24), QPointF(at_, height()));
	}
	/* how loud everyone was */
	if (!levels.empty()) {
		const double mid = box.center().y() + 4, tall = box.height() / 2 - 12;
		std::vector<float> column(size_t(std::max(1., wide / 3)), -100.f);
		for (const auto &[t, db] : levels) {
			if (t >= from && t <= to) {
				auto &c = column[std::min(column.size() - 1, size_t(double(t - from) / double(to - from) * double(column.size())))];
				c = std::max(c, db);
			}
		}
		p.setPen(Qt::NoPen);
		for (size_t i = 0; i < column.size(); i++) {
			const double h = std::max(1., std::clamp((column[i] + 55) / 55., 0., 1.) * tall), px = 8 + double(i) * 3;
			const bool inside = px >= x(in) && px <= x(out);
			p.setBrush(inside ? QColor(143, 182, 255) : QColor(88, 88, 98));
			p.drawRoundedRect(QRectF(px, mid - h, 2, h * 2), 1, 1);
		}
	}
	/* what gets saved */
	const double a = x(in), b = x(out);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(76, 141, 255, 38));
	p.drawRect(QRectF(a, 24, b - a, box.height() - 4));
	p.setBrush(blue);
	p.drawRoundedRect(QRectF(a - 5, 24, 5, box.height() - 4), 2, 2);
	p.drawRoundedRect(QRectF(b, 24, 5, box.height() - 4), 2, 2);
	for (const RwndMark &m : marks) {
		if (m.at < from || m.at > to) {
			continue;
		}
		const double at_ = x(m.at);
		p.setPen(QPen(m.suggested ? soft : warm, 1.5));
		p.drawLine(QPointF(at_, 34), QPointF(at_, height() - 6));
		p.setPen(Qt::NoPen);
		p.setBrush(m.suggested ? soft : warm);
		QPainterPath flag;
		flag.moveTo(at_ - 0.7, 27);
		flag.lineTo(at_ + 10, 31);
		flag.lineTo(at_ - 0.7, 36);
		p.drawPath(flag);
	}
	p.setPen(QPen(Qt::white, 2));
	p.drawLine(QPointF(x(head), 22), QPointF(x(head), height()));
}

RwndTimeline::Grip RwndTimeline::gripAt(const QPoint &p) const
{
	if (std::abs(p.x() - (x(in) - 2)) < 7) {
		return In;
	}
	return std::abs(p.x() - (x(out) + 2)) < 7 ? Out : Head;
}

void RwndTimeline::mousePressEvent(QMouseEvent *e)
{
	pressed = e->pos();
	pressedFrom = from;
	if (e->button() == Qt::MiddleButton) {
		grip = Pan;
		return;
	}
	if (e->button() != Qt::LeftButton) {
		return;
	}
	grip = gripAt(e->pos());
	if (grip == Head) {
		/* a click close to a flag means the flag */
		int64_t to_ = at(e->pos().x());
		for (const RwndMark &m : marks) {
			if (std::abs(x(m.at) + 4 - e->pos().x()) < 9 && e->pos().y() < 40) {
				to_ = m.at;
			}
		}
		head = to_;
		emit moved(head);
		update();
	}
}

void RwndTimeline::mouseMoveEvent(QMouseEvent *e)
{
	if (grip == None) {
		setCursor(gripAt(e->pos()) == Head ? Qt::ArrowCursor : Qt::SizeHorCursor);
		return;
	}
	if (grip == Pan) {
		const int64_t by = int64_t(double(pressed.x() - e->pos().x()) / std::max(1, width() - 16) * double(to - from));
		show(pressedFrom + by, pressedFrom + by + (to - from));
		return;
	}
	const int64_t t = at(e->pos().x());
	if (grip == In) {
		in = std::min(t, out - second / 2);
	} else if (grip == Out) {
		out = std::max(t, in + second / 2);
	}
	head = grip == In ? in : grip == Out ? out : t;
	emit moved(head);
	emit changed();
	update();
}

void RwndTimeline::mouseReleaseEvent(QMouseEvent *)
{
	grip = None;
}

void RwndTimeline::wheelEvent(QWheelEvent *e)
{
	const QPoint d = e->angleDelta();
	if (e->modifiers() & Qt::ShiftModifier || std::abs(d.x()) > std::abs(d.y())) {
		const int64_t by = int64_t(double(-(d.x() ? d.x() : d.y())) / 1200 * double(to - from));
		show(from + by, to + by);
	} else if (d.y()) {
		zoom(std::pow(0.8, d.y() / 120.), e->position().x());
	}
	e->accept();
}

/* ---------- the window ---------- */

RwndRewindWindow::RwndRewindWindow(OBSBasic *main_) : QDialog(main_), main(main_)
{
	setWindowTitle(tr("Rewind"));
	setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowMinMaxButtonsHint);
	resize(980, 760);
	pool.setMaxThreadCount(1);
	auto column = new QVBoxLayout(this);
	column->setContentsMargins(16, 16, 16, 16);
	column->setSpacing(12);
	picture = new QLabel(this);
	picture->setObjectName("rwndPicture");
	picture->setAlignment(Qt::AlignCenter);
	picture->setMinimumSize(320, 180);
	picture->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
	column->addWidget(picture, 1);
	empty = new QLabel(this);
	empty->setAlignment(Qt::AlignCenter);
	empty->setWordWrap(true);
	column->addWidget(empty, 1);

	line = new RwndTimeline(this);
	column->addWidget(line);

	tools = new QWidget(this);
	auto row = new QHBoxLayout(tools);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(6);
	auto tool = [&](const char *icon, const QString &tip) {
		auto b = new QToolButton(tools);
		b->setIcon(rwnd::icon(icon));
		b->setIconSize({18, 18});
		b->setFixedSize(34, 34);
		b->setToolTip(tip);
		b->setAccessibleName(tip);
		b->setProperty("class", "rwnd-tool");
		row->addWidget(b);
		return b;
	};
	auto button = [&](const QString &text, const QString &tip) {
		auto b = new QPushButton(text, tools);
		b->setToolTip(tip);
		b->setAutoDefault(false);
		row->addWidget(b);
		return b;
	};
	before = tool("back", tr("Previous mark (Page Up)"));
	after = tool("forward", tr("Next mark (Page Down)"));
	row->addSpacing(8);
	connect(button(tr("Start here"), tr("The clip starts at the white line (I)")), &QPushButton::clicked, this, [this] {
		line->in = line->head;
		line->out = std::max(line->out, line->in + second);
		refresh();
	});
	connect(button(tr("End here"), tr("The clip ends at the white line (O)")), &QPushButton::clicked, this, [this] {
		line->out = line->head;
		line->in = std::min(line->in, line->out - second);
		refresh();
	});
	connect(button(tr("Zoom to clip"), tr("Turn the mouse wheel to zoom anywhere (F)")), &QPushButton::clicked, this, [this] {
		const int64_t room = (line->out - line->in) / 4;
		line->show(line->in - room, line->out + room);
	});
	connect(button(tr("Show all"), tr("Show everything there is (A)")), &QPushButton::clicked, line, &RwndTimeline::showAll);
	facts = new QLabel(tools);
	facts->setObjectName("rwndSoft");
	facts->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	facts->setMinimumWidth(1);
	row->addWidget(facts, 1);
	row->addSpacing(8);
	length = new QLabel(tools);
	row->addWidget(length);
	save = button(tr("Save clip"), tr("Save from the first blue edge to the second (S)"));
	save->setObjectName("rwndPrimary");
	column->addWidget(tools);

	connect(before, &QToolButton::clicked, this, [this] { toMark(-1); });
	connect(after, &QToolButton::clicked, this, [this] { toMark(1); });
	connect(save, &QPushButton::clicked, this, &RwndRewindWindow::saveClip);
	connect(line, &RwndTimeline::moved, this, [this](int64_t at) {
		look(at, false);
		settle.start(160);
	});
	connect(line, &RwndTimeline::changed, this, &RwndRewindWindow::refresh);
	settle.setSingleShot(true);
	connect(&settle, &QTimer::timeout, this, [this] { look(line->head, true); });
	connect(&tick, &QTimer::timeout, this, &RwndRewindWindow::refresh);
}

RwndRewindWindow::~RwndRewindWindow()
{
	pool.clear();
	pool.waitForDone();
}

void RwndRewindWindow::toLatest()
{
	fresh = true;
	refresh();
}

void RwndRewindWindow::refresh()
{
	RwndRewind *r = RwndRewind::current();
	const auto [a, b] = r ? r->range() : std::pair<int64_t, int64_t>{};
	const bool any = r && b > a;
	picture->setVisible(any);
	line->setVisible(any);
	tools->setVisible(any);
	empty->setVisible(!any);
	if (!any) {
		empty->setText(r ? tr("Just started. The first pictures appear in a moment.")
				 : tr("Turn on Rewind to keep the last minutes ready. Then you can look back and save any part."));
		fresh = true;
		return;
	}
	if (fresh) {
		fresh = false;
		line->out = b;
		line->in = std::max(a, b - 30 * second);
		line->head = line->in;
		settle.start(10);
	}
	auto session = main->rwndSession;
	line->set(a, b, session->loudness(a, b), session->marked());
	length->setText(tr("Clip %1").arg(length_(line->out - line->in, true)));
	facts->setText(tr("%1 kept, %2 on disk")
			       .arg(length_(b - a), QLocale().formattedDataSize(qint64(r->size()), 1, QLocale::DataSizeTraditionalFormat)));
	const bool marks = !line->allMarks().empty();
	before->setEnabled(marks);
	after->setEnabled(marks);
}

/* only the newest request counts: while one picture is made, later ones replace each other */
void RwndRewindWindow::look(int64_t at, bool exact)
{
	wanted = at;
	wantExact = exact;
	if (!working) {
		next();
	}
}

void RwndRewindWindow::next()
{
	RwndRewind *r = RwndRewind::current();
	if (!wanted || !r) {
		return;
	}
	const int wide = std::clamp(int(picture->width() * devicePixelRatioF()), 320, 1920) / 4 * 4;
	auto make = r->frame(wanted, wantExact ? wide : std::min(wide, 960), wantExact);
	wanted = 0;
	if (!make) {
		return;
	}
	working = true;
	pool.start([this, make] {
		const QImage image = make();
		QMetaObject::invokeMethod(this, [this, image] {
			working = false;
			if (!image.isNull()) {
				shown = image;
				paint();
			}
			next();
		});
	});
}

void RwndRewindWindow::paint()
{
	if (shown.isNull()) {
		return;
	}
	const double k = devicePixelRatioF();
	QPixmap px = QPixmap::fromImage(shown.scaled(picture->size() * k, Qt::KeepAspectRatio, Qt::SmoothTransformation));
	px.setDevicePixelRatio(k);
	picture->setPixmap(px);
}

void RwndRewindWindow::step(int64_t by)
{
	const auto r = RwndRewind::current();
	if (r) {
		const auto [a, b] = r->range();
		line->head = std::clamp(line->head + by, a, b);
		look(line->head, false);
		settle.start(160);
		line->update();
	}
}

/* a mark is made after the fact, so the clip around it is mostly before it */
void RwndRewindWindow::toMark(int way)
{
	std::vector<RwndMark> m = line->allMarks();
	std::sort(m.begin(), m.end(), [](const RwndMark &a, const RwndMark &b) { return a.at < b.at; });
	const int64_t now = line->head;
	int64_t to = 0;
	for (const RwndMark &k : m) {
		if (way > 0 && k.at > now + second / 10) {
			to = k.at;
			break;
		}
		if (way < 0 && k.at < now - second / 10) {
			to = k.at;
		}
	}
	const auto r = RwndRewind::current();
	if (!to || !r) {
		return;
	}
	const auto [a, b] = r->range();
	line->head = to;
	line->in = std::max(a, to - 20 * second);
	line->out = std::min(b, to + 5 * second);
	look(to, true);
	refresh();
}

void RwndRewindWindow::saveClip()
{
	RwndRewind *r = RwndRewind::current();
	if (!r) {
		return;
	}
	save->setEnabled(false);
	save->setText(tr("Saving"));
	QPointer<RwndRewindWindow> self = this;
	r->save(line->in, line->out, r->makePath(), [self, m = main](const QString &file) {
		if (self) {
			self->save->setEnabled(true);
			self->save->setText(tr("Save clip"));
		}
		if (file.isEmpty()) {
			rwndSaid(tr("Couldn’t save that. Is the drive full?"), true);
			return;
		}
		m->RwndSaved(file);
	});
}

void RwndRewindWindow::resizeEvent(QResizeEvent *e)
{
	QDialog::resizeEvent(e);
	paint();
}

void RwndRewindWindow::showEvent(QShowEvent *e)
{
	QDialog::showEvent(e);
	tick.start(500);
	refresh();
}

void RwndRewindWindow::hideEvent(QHideEvent *e)
{
	QDialog::hideEvent(e);
	tick.stop();
	shown = {};
	picture->clear();
	fresh = true;
}

void RwndRewindWindow::keyPressEvent(QKeyEvent *e)
{
	const bool leap = e->modifiers() & Qt::ShiftModifier;
	switch (e->key()) {
	case Qt::Key_Left:
		return step(leap ? -10 * second : -second);
	case Qt::Key_Right:
		return step(leap ? 10 * second : second);
	case Qt::Key_Comma:
		return step(-second / 60);
	case Qt::Key_Period:
		return step(second / 60);
	case Qt::Key_PageUp:
		return toMark(-1);
	case Qt::Key_PageDown:
		return toMark(1);
	case Qt::Key_I:
		line->in = line->head;
		line->out = std::max(line->out, line->in + second);
		return refresh();
	case Qt::Key_O:
		line->out = line->head;
		line->in = std::min(line->in, line->out - second);
		return refresh();
	case Qt::Key_F: {
		const int64_t room = (line->out - line->in) / 4;
		return line->show(line->in - room, line->out + room);
	}
	case Qt::Key_A:
		return line->showAll();
	case Qt::Key_S:
		return save->click();
	}
	QDialog::keyPressEvent(e);
}
