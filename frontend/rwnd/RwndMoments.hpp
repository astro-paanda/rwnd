/* Rwnd: recordings and saved replays, newest first. GPL-2.0-or-later. */
#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QIcon>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>

/* one picture out of a video, and how long it is */
/* microseconds of picture in a file, or 0 */
qint64 rwndLengthOf(const QString &path);
QImage rwndFrameOf(const QString &path, qint64 &ms);

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;

class RwndMoments : public QWidget {
	Q_OBJECT
	struct Shot {
		QIcon picture;
		QString length;
		QString key;
	};
	QListWidget *list;
	QLineEdit *search;
	QLabel *empty;
	QFileSystemWatcher watcher;
	QTimer soon;
	QThreadPool pool;
	QHash<QString, Shot> shots;
	QString folder, busy;

	QString chosen() const;
	void describe(QListWidgetItem *item);
	void menuFor(const QPoint &where);
	void renameFile(const QString &path);
	void removeFile(const QString &path);

public:
	explicit RwndMoments(QWidget *parent);
	~RwndMoments() override;
	void setFolder(const QString &path);
	/* the file being written, which can't be played or moved yet */
	void setBusy(const QString &path);
	void refresh();
	void openFolder();
};
