/* Rwnd: small HTTP, TLS and WebSocket helpers on top of libcurl. GPL-2.0-or-later. */
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <atomic>
#include <functional>

namespace rwnd {

/* the real address, unless this is a test build */
inline QString endpoint(const char *test, const char *real)
{
#ifdef RWND_TEST
	return qEnvironmentVariable(test, real);
#else
	Q_UNUSED(test);
	return QString::fromLatin1(real);
#endif
}

struct Reply {
	long code = 0;
	QByteArray body;
	QString error;
	bool ok() const { return code >= 200 && code < 300; }
};

using Headers = QList<QByteArray>;

/* body == nullptr is a GET, anything else a POST. `stop` ends the request early. */
Reply http(const QString &url, const Headers &headers = {}, const QByteArray *body = nullptr,
	   const std::atomic_bool *stop = nullptr);
/* Saves to `path` and gives the SHA-256 of what was written. */
QString download(const QString &url, const QString &path, QByteArray &sha256, const std::function<void(int)> &percent,
		 const std::atomic_bool *stop = nullptr);
QByteArray form(const QList<QPair<QByteArray, QString>> &fields);

/* A raw encrypted connection, for protocols that aren't HTTP. */
class Tls {
	void *curl = nullptr;

public:
	~Tls() { close(); }
	bool open(const QString &host, int port, QString &error);
	void close();
	bool send(const QByteArray &data);
	/* >0 bytes read, 0 nothing yet, -1 closed */
	int recv(char *buf, int size, int waitMs);
};

class WebSocket {
	Tls tls;
	QByteArray in, part;
	bool frame(int opcode, const QByteArray &payload);

public:
	bool open(const QString &host, const QString &path, QString &error);
	bool sendText(const QByteArray &text) { return frame(1, text); }
	bool ping() { return frame(9, {}); }
	/* 1 a message, 0 nothing yet, -1 closed */
	int next(QByteArray &message, int waitMs);
};

} // namespace rwnd
