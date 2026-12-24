#include "RwndMoments.hpp"
#include "RwndSession.hpp"

#include <QHash>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

#include "moc_RwndMoments.cpp"

qint64 rwndLengthOf(const QString &path)
{
	qint64 us = 0;
	AVFormatContext *file = nullptr;
	if (avformat_open_input(&file, path.toUtf8().constData(), nullptr, nullptr) >= 0) {
		if (avformat_find_stream_info(file, nullptr) >= 0 && file->duration > 0) {
			us = file->duration;
			for (unsigned i = 0; i < file->nb_streams; i++) {
				const AVStream *s = file->streams[i];
				if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && s->duration > 0) {
					us = av_rescale_q(s->duration, s->time_base, {1, AV_TIME_BASE});
				}
			}
		}
		avformat_close_input(&file);
	}
	return us;
}

/* one frame from a second or so in, small, and how long the file is */
QImage rwndFrameOf(const QString &path, qint64 &ms)
{
	QImage out;
	ms = 0;
	AVFormatContext *file = nullptr;
	if (avformat_open_input(&file, path.toUtf8().constData(), nullptr, nullptr) < 0) {
		return out;
	}
	AVCodecContext *dec = nullptr;
	AVPacket *packet = av_packet_alloc();
	AVFrame *frame = av_frame_alloc();
	const AVCodec *codec = nullptr;
	if (avformat_find_stream_info(file, nullptr) >= 0) {
		if (file->duration > 0) {
			ms = file->duration / (AV_TIME_BASE / 1000);
		}
		const int s = av_find_best_stream(file, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
		if (s >= 0 && codec && (dec = avcodec_alloc_context3(codec)) &&
		    avcodec_parameters_to_context(dec, file->streams[s]->codecpar) >= 0) {
			dec->thread_count = 2;
			dec->skip_frame = AVDISCARD_NONKEY;
			if (avcodec_open2(dec, codec, nullptr) >= 0) {
				if (ms > 3000) {
					av_seek_frame(file, -1, (file->start_time == AV_NOPTS_VALUE ? 0 : file->start_time) + ms * 300,
						      AVSEEK_FLAG_BACKWARD);
				}
				for (int n = 0; n < 900 && out.isNull(); n++) {
					const bool end = av_read_frame(file, packet) < 0;
					if (end || packet->stream_index == s) {
						avcodec_send_packet(dec, end ? nullptr : packet);
						if (avcodec_receive_frame(dec, frame) >= 0 && frame->width > 0) {
							const int w = 256, h = std::clamp(w * frame->height / frame->width, 2, 512);
							SwsContext *sws = sws_getContext(frame->width, frame->height,
											 AVPixelFormat(frame->format), w, h,
											 AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr,
											 nullptr, nullptr);
							if (sws) {
								QImage image(w, h, QImage::Format_RGB32);
								uint8_t *to[] = {image.bits()};
								int line[] = {int(image.bytesPerLine())};
								sws_scale(sws, frame->data, frame->linesize, 0, frame->height, to, line);
								sws_freeContext(sws);
								out = image;
							}
						}
					}
					av_packet_unref(packet);
					if (end) {
						break;
					}
				}
			}
		}
	}
	avcodec_free_context(&dec);
	av_frame_free(&frame);
	av_packet_free(&packet);
	avformat_close_input(&file);
	return out;
}

static QIcon tile(const QImage &image)
{
	const QSize size(112, 63);
	QPixmap px(size * 2);
	px.setDevicePixelRatio(2);
	px.fill(Qt::transparent);
	QPainter p(&px);
	p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0x0b, 0x0b, 0x0d));
	p.drawRoundedRect(QRectF(QPointF(), size), 6, 6);
	if (!image.isNull()) {
		QPainterPath clip;
		clip.addRoundedRect(QRectF(QPointF(), size), 6, 6);
		p.setClipPath(clip);
		const QSizeF fit = QSizeF(image.size()).scaled(size, Qt::KeepAspectRatio);
		p.drawImage(QRectF(QPointF((size.width() - fit.width()) / 2, (size.height() - fit.height()) / 2), fit), image);
	}
	return QIcon(px);
}

/* the name, and the facts under it in a softer colour */
class Row : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;
	void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		QStyleOptionViewItem o = option;
		initStyleOption(&o, index);
		const QStringList lines = index.data(Qt::DisplayRole).toString().split('\n');
		const QIcon icon = o.icon;
		o.text.clear();
		o.icon = QIcon();
		const QWidget *w = o.widget;
		(w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &o, p, w);
		const QRect r = o.rect.adjusted(6, 0, -8, 0);
		const QRect picture(r.left(), r.top() + (r.height() - 63) / 2, 112, 63);
		icon.paint(p, picture);
		const int x = picture.right() + 12, wide = r.right() - x;
		QFont name = o.font, facts = o.font;
		name.setBold(true);
		const QFontMetrics fm(name);
		p->save();
		p->setFont(name);
		p->setPen(QColor(0xec, 0xec, 0xf0));
		p->drawText(QRect(x, r.center().y() - fm.height() - 1, wide, fm.height()), Qt::AlignVCenter,
			    fm.elidedText(lines.value(0), Qt::ElideMiddle, wide));
		facts.setPointSizeF(facts.pointSizeF() * 0.9);
		p->setFont(facts);
		p->setPen(QColor(0xa1, 0xa1, 0xaa));
		int y = r.center().y() + 3;
		const QFontMetrics fs(facts);
		/* a narrow panel gets the facts on two lines */
		QStringList parts = lines.value(1).split("  ·  ");
		QString line = parts.join("  ·  ");
		if (fs.horizontalAdvance(line) > wide && parts.size() > 1) {
			p->drawText(QRect(x, y, wide, fs.height()), Qt::AlignVCenter, parts.takeFirst());
			y += fs.height();
			line = parts.join("  ·  ");
		}
		p->drawText(QRect(x, y, wide, fs.height()), Qt::AlignVCenter, fs.elidedText(line, Qt::ElideRight, wide));
		p->restore();
	}
};

RwndMoments::RwndMoments(QWidget *parent) : QWidget(parent)
{
	setObjectName("rwndMoments");
	pool.setMaxThreadCount(1);
	pool.setThreadPriority(QThread::LowestPriority);
	auto column = new QVBoxLayout(this);
	column->setContentsMargins(12, 0, 12, 12);
	column->setSpacing(8);
	search = new QLineEdit(this);
	search->setPlaceholderText(tr("Search recordings"));
	search->setClearButtonEnabled(true);
	column->addWidget(search);
	empty = new QLabel(tr("Recordings and saved replays appear here."), this);
	empty->setObjectName("rwndSoft");
	empty->setWordWrap(true);
	column->addWidget(empty);
	list = new QListWidget(this);
	list->setObjectName("rwndMomentsList");
	list->setIconSize({112, 63});
	list->setItemDelegate(new Row(list));
	list->setUniformItemSizes(true);
	list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	list->setContextMenuPolicy(Qt::CustomContextMenu);
	list->setAccessibleName(tr("Recordings"));
	column->addWidget(list, 1);

	soon.setSingleShot(true);
	soon.setInterval(700);
	connect(&soon, &QTimer::timeout, this, &RwndMoments::refresh);
	connect(&watcher, &QFileSystemWatcher::directoryChanged, &soon, qOverload<>(&QTimer::start));
	connect(search, &QLineEdit::textChanged, this, &RwndMoments::refresh);
	connect(list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
		const QString path = item->data(Qt::UserRole).toString();
		if (path != busy) {
			QDesktopServices::openUrl(QUrl::fromLocalFile(path));
		}
	});
	connect(list, &QListWidget::customContextMenuRequested, this, &RwndMoments::menuFor);
}

RwndMoments::~RwndMoments()
{
	pool.clear();
	pool.waitForDone();
}

QString RwndMoments::chosen() const
{
	const auto item = list->currentItem();
	return item ? item->data(Qt::UserRole).toString() : QString();
}

void RwndMoments::setFolder(const QString &path)
{
	const QString clean = path.isEmpty() ? QString() : QDir::cleanPath(path);
	if (clean == folder) {
		return;
	}
	if (!watcher.directories().isEmpty()) {
		watcher.removePaths(watcher.directories());
	}
	folder = clean;
	if (!folder.isEmpty() && QDir(folder).exists()) {
		watcher.addPath(folder);
	}
	refresh();
}

void RwndMoments::setBusy(const QString &path)
{
	const QString clean = path.isEmpty() ? QString() : QDir::cleanPath(path);
	if (clean != busy) {
		busy = clean;
		soon.start();
	}
}

void RwndMoments::openFolder()
{
	if (!folder.isEmpty()) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
	}
}

void RwndMoments::describe(QListWidgetItem *item)
{
	const QFileInfo f(item->data(Qt::UserRole).toString());
	const Shot shot = shots.value(f.filePath());
	const QDateTime when = f.lastModified();
	const qint64 days = when.date().daysTo(QDate::currentDate());
	const QString day = days == 0 ? tr("Today") : days == 1 ? tr("Yesterday")
						  : QLocale().toString(when.date(), days < 300 ? "d MMM" : "d MMM yyyy");
	QStringList facts{day + " " + QLocale().toString(when.time(), QLocale::ShortFormat)};
	if (f.filePath() == busy) {
		facts = QStringList{tr("Recording now")};
	} else {
		if (!shot.length.isEmpty()) {
			facts << shot.length;
		}
		facts << QLocale().formattedDataSize(f.size(), 1, QLocale::DataSizeTraditionalFormat);
	}
	/* Files still named by the clock say what they are; the day and time are on the line below anyway. Without
	 * this a recording and its camera file read the same once the name is cut to fit. */
	static const QRegularExpression stamped(
		"^(Replay )?\\d{4}-\\d{2}-\\d{2} \\d{2}-\\d{2}-\\d{2}(?: - (.+))?$");
	const QRegularExpressionMatch m = stamped.match(f.completeBaseName());
	const QString title = !m.hasMatch()             ? f.completeBaseName()
			      : !m.captured(2).isEmpty() ? m.captured(2)
			      : !m.captured(1).isEmpty() ? tr("Replay")
							 : tr("Recording");
	item->setText(title + "\n" + facts.join("  ·  "));
	item->setToolTip(f.fileName());
	item->setIcon(shot.picture.isNull() ? tile({}) : shot.picture);
}

void RwndMoments::refresh()
{
	const QString was = chosen();
	const int scroll = list->verticalScrollBar()->value();
	list->clear();
	pool.clear();
	const QStringList kinds{"*.mkv", "*.mp4", "*.mov", "*.flv", "*.ts", "*.webm", "*.avi", "*.m4v"};
	QDir dir(folder);
	QFileInfoList files;
	if (!folder.isEmpty()) {
		files = dir.entryInfoList(kinds, QDir::Files | QDir::Readable, QDir::Time);
		/* and the folders Rwnd sorts into: game, then date */
		static const QRegularExpression day("^\\d{4}-\\d\\d-\\d\\d$");
		QStringList watch{folder};
		for (const QFileInfo &g : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
			for (const QFileInfo &d : QDir(g.filePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
				if (day.match(d.fileName()).hasMatch() && files.size() < 2000) {
					files += QDir(d.filePath()).entryInfoList(kinds, QDir::Files | QDir::Readable, QDir::Time);
					if (d.fileName() == QDate::currentDate().toString("yyyy-MM-dd")) {
						watch << g.filePath() << d.filePath();
					}
				}
			}
		}
		/* newest first, with a recording's camera and other extra files right under it */
		QHash<QString, QDateTime> mains;
		for (const QFileInfo &f : files) {
			mains.insert(f.absolutePath() + "/" + f.completeBaseName(), f.lastModified());
		}
		struct Key {
			QDateTime when;
			QString group;
			bool extra;
		};
		auto key = [&mains](const QFileInfo &f) {
			const QString own = f.absolutePath() + "/" + f.completeBaseName();
			const int cut = own.lastIndexOf(" - ");
			const QString of = cut > 0 ? own.left(cut) : QString();
			return !of.isEmpty() && mains.contains(of) ? Key{mains.value(of), of, true}
								   : Key{f.lastModified(), own, false};
		};
		std::sort(files.begin(), files.end(), [&key](const QFileInfo &a, const QFileInfo &b) {
			const Key x = key(a), y = key(b);
			if (x.when != y.when) {
				return x.when > y.when;
			}
			if (x.group != y.group) {
				return x.group < y.group;
			}
			if (x.extra != y.extra) {
				return !x.extra;
			}
			return a.fileName() < b.fileName();
		});
		for (const QString &w : watch) {
			if (!watcher.directories().contains(w)) {
				watcher.addPath(w);
			}
		}
	}
	int shown = 0;
	for (const QFileInfo &f : files) {
		if (!f.fileName().contains(search->text().trimmed(), Qt::CaseInsensitive)) {
			continue;
		}
		if (++shown > 200) {
			break;
		}
		auto item = new QListWidgetItem(list);
		const QString path = f.filePath();
		item->setData(Qt::UserRole, path);
		item->setSizeHint({0, 77});
		describe(item);
		if (path == was) {
			list->setCurrentItem(item);
		}
		const QString key = QString::number(f.size()) + "/" + QString::number(f.lastModified().toMSecsSinceEpoch());
		if (path == busy || shots.value(path).key == key) {
			continue;
		}
		pool.start([this, path, key] {
			qint64 ms;
			const QImage image = rwndFrameOf(path, ms);
			QMetaObject::invokeMethod(
				this,
				[this, path, key, image, ms] {
					Shot shot;
					shot.key = key;
					shot.picture = tile(image);
					if (ms > 0) {
						const qint64 s = (ms + 500) / 1000;
						shot.length = s >= 3600 ? QString("%1:%2:%3")
										  .arg(s / 3600)
										  .arg(s / 60 % 60, 2, 10, QChar('0'))
										  .arg(s % 60, 2, 10, QChar('0'))
									: QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
					}
					shots[path] = shot;
					for (int i = 0; i < list->count(); i++) {
						if (list->item(i)->data(Qt::UserRole).toString() == path) {
							describe(list->item(i));
						}
					}
				},
				Qt::QueuedConnection);
		});
	}
	list->verticalScrollBar()->setValue(scroll);
	list->setVisible(shown);
	empty->setVisible(!shown);
	search->setVisible(!files.isEmpty());
	empty->setText(files.isEmpty() ? tr("Recordings and saved replays appear here.") : tr("Nothing matches."));
}

void RwndMoments::menuFor(const QPoint &where)
{
	const auto item = list->itemAt(where);
	if (!item) {
		return;
	}
	const QString path = item->data(Qt::UserRole).toString();
	const bool free = path != busy;
	QMenu menu(this);
	menu.addAction(tr("Play"), this, [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); })->setEnabled(free);
	menu.addAction(tr("Show in folder"), this, [this, path] {
#ifdef _WIN32
		QProcess explorer;
		explorer.setProgram("explorer.exe");
		explorer.setNativeArguments("/select,\"" + QDir::toNativeSeparators(path) + "\"");
		explorer.startDetached();
#else
		openFolder();
#endif
	});
	menu.addSeparator();
	menu.addAction(tr("Copy file"), this, [path] {
		auto data = new QMimeData;
		data->setUrls({QUrl::fromLocalFile(path)});
		QGuiApplication::clipboard()->setMimeData(data);
	})->setEnabled(free);
	menu.addAction(tr("Copy path"), this,
		       [path] { QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(path)); });
	menu.addSeparator();
	menu.addAction(tr("Rename"), this, [this, path] { renameFile(path); })->setEnabled(free);
	menu.addAction(tr("Move to Recycle Bin"), this, [this, path] { removeFile(path); })->setEnabled(free);
	menu.exec(list->viewport()->mapToGlobal(where));
}

void RwndMoments::renameFile(const QString &path)
{
	const QFileInfo f(path);
	bool ok = false;
	const QString name =
		QInputDialog::getText(window(), tr("Rename"), tr("Name"), QLineEdit::Normal, f.completeBaseName(), &ok).trimmed();
	if (!ok || name.isEmpty() || name == f.completeBaseName()) {
		return;
	}
	static const QRegularExpression bad("[\\\\/:*?\"<>|]");
	const QString to = f.dir().filePath(name + "." + f.suffix());
	if (name.contains(bad)) {
		QMessageBox::warning(window(), tr("Rename"), tr("A name can’t contain \\ / : * ? \" < > or |."));
	} else if (QFileInfo::exists(to)) {
		QMessageBox::warning(window(), tr("Rename"), tr("There’s already a file with that name."));
	} else if (!QFile::rename(path, to)) {
		QMessageBox::warning(window(), tr("Rename"), tr("Couldn’t rename it. It may be open in another app."));
	} else {
		rwndFileMoved(path, to);
	}
	refresh();
}

void RwndMoments::removeFile(const QString &path)
{
	if (!QFile::moveToTrash(path)) {
		QMessageBox::warning(window(), tr("Move to Recycle Bin"),
				     tr("Couldn’t move it. It may be open in another app."));
	} else {
		rwndFileMoved(path, {});
	}
	refresh();
}
