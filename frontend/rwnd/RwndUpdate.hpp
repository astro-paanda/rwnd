/* Rwnd: finds and installs new versions from GitHub. GPL-2.0-or-later. */
#pragma once

#include <QThread>
#include <atomic>

#define RWND_REPO "astro-paanda/rwnd"

class RwndUpdate : public QThread {
	Q_OBJECT
	std::atomic_bool stop = false;
	const bool install;
	QString url, digest;

public:
	/* without a link this only looks; with one it downloads and checks the file */
	RwndUpdate(QObject *parent, const QString &url_ = {}, const QString &digest_ = {})
		: QThread(parent),
		  install(!url_.isEmpty()),
		  url(url_),
		  digest(digest_)
	{
	}
	~RwndUpdate() override
	{
		stop = true;
		wait();
	}
	void run() override;
	static bool newer(const QString &a, const QString &b);

signals:
	void found(const QString &version, const QString &url, const QString &digest);
	void none(const QString &error);
	void progress(int percent);
	void ready(const QString &path);
};
