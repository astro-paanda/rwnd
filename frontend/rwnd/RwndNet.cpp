#include "RwndNet.hpp"

#include <util/curl/curl-helper.h>

#include <QCryptographicHash>
#include <QFile>
#include <QRandomGenerator>
#include <QUrl>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/select.h>
#endif

namespace rwnd {

static const char *agent =
	"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36";

static size_t toBytes(char *ptr, size_t size, size_t count, void *out)
{
	auto body = static_cast<QByteArray *>(out);
	if (body->size() > 32 * 1024 * 1024) {
		return 0;
	}
	body->append(ptr, qsizetype(size * count));
	return size * count;
}

static int stopped(void *flag, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	auto stop = static_cast<const std::atomic_bool *>(flag);
	return stop && *stop;
}

static void common(CURL *c, char *error)
{
	curl_easy_setopt(c, CURLOPT_USERAGENT, agent);
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
	curl_easy_setopt(c, CURLOPT_ERRORBUFFER, error);
	curl_obs_set_revoke_setting(c);
}

Reply http(const QString &url, const Headers &headers, const QByteArray *body, const std::atomic_bool *stop)
{
	Reply r;
	char error[CURL_ERROR_SIZE] = {};
	CURL *c = curl_easy_init();
	if (!c) {
		r.error = "Could not start a connection.";
		return r;
	}
	common(c, error);
	curl_slist *list = nullptr;
	for (const QByteArray &h : headers) {
		list = curl_slist_append(list, h.constData());
	}
	const QByteArray u = url.toUtf8();
	curl_easy_setopt(c, CURLOPT_URL, u.constData());
	curl_easy_setopt(c, CURLOPT_HTTPHEADER, list);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 40L);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, toBytes);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &r.body);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, stopped);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, stop);
	if (body) {
		curl_easy_setopt(c, CURLOPT_POST, 1L);
		curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, long(body->size()));
		curl_easy_setopt(c, CURLOPT_POSTFIELDS, body->constData());
	}
	const CURLcode code = curl_easy_perform(c);
	if (code != CURLE_OK) {
		r.error = QString::fromUtf8(*error ? error : curl_easy_strerror(code));
	}
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &r.code);
	if (code != CURLE_OK) {
		r.code = 0;
	}
	curl_slist_free_all(list);
	curl_easy_cleanup(c);
	return r;
}

struct Saving {
	QFile file;
	QCryptographicHash hash{QCryptographicHash::Sha256};
	std::function<void(int)> percent;
	const std::atomic_bool *stop;
	int last = -1;
};

QString download(const QString &url, const QString &path, QByteArray &sha256, const std::function<void(int)> &percent,
		 const std::atomic_bool *stop)
{
	Saving s;
	s.file.setFileName(path);
	s.percent = percent;
	s.stop = stop;
	if (!s.file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return s.file.errorString();
	}
	char error[CURL_ERROR_SIZE] = {};
	CURL *c = curl_easy_init();
	if (!c) {
		s.file.remove();
		return "Could not start a connection.";
	}
	common(c, error);
	const QByteArray u = url.toUtf8();
	curl_easy_setopt(c, CURLOPT_URL, u.constData());
	curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &s);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, +[](char *ptr, size_t size, size_t count, void *out) -> size_t {
		auto save = static_cast<Saving *>(out);
		const QByteArrayView view(ptr, qsizetype(size * count));
		save->hash.addData(QByteArray(ptr, qsizetype(size * count)));
		return save->file.write(view.data(), view.size()) == view.size() ? size * count : 0;
	});
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, &s);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION,
			 +[](void *out, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) -> int {
				 auto save = static_cast<Saving *>(out);
				 const int p = total > 0 ? int(now * 100 / total) : 0;
				 if (p != save->last && save->percent) {
					 save->percent(save->last = p);
				 }
				 return save->stop && *save->stop;
			 });
	const CURLcode code = curl_easy_perform(c);
	curl_easy_cleanup(c);
	s.file.close();
	if (code != CURLE_OK || s.file.error() != QFile::NoError) {
		s.file.remove();
		return QString::fromUtf8(*error ? error : curl_easy_strerror(code));
	}
	sha256 = s.hash.result().toHex();
	return {};
}

QByteArray form(const QList<QPair<QByteArray, QString>> &fields)
{
	QByteArray out;
	for (const auto &[key, value] : fields) {
		if (!out.isEmpty()) {
			out += '&';
		}
		out += key + '=' + QUrl::toPercentEncoding(value);
	}
	return out;
}

bool Tls::open(const QString &host, int port, QString &error)
{
	close();
	char text[CURL_ERROR_SIZE] = {};
	CURL *c = curl_easy_init();
	common(c, text);
	const char *scheme = "https";
#ifdef RWND_TEST
	if (host.startsWith("127.")) {
		scheme = "http";
	}
#endif
	const QByteArray url = QString("%1://%2:%3").arg(scheme, host).arg(port).toUtf8();
	curl_easy_setopt(c, CURLOPT_URL, url.constData());
	curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 1L);
	/* this isn't HTTP, so don't offer HTTP/2 while connecting */
	curl_easy_setopt(c, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
	curl_easy_setopt(c, CURLOPT_SSL_ENABLE_ALPN, 0L);
	const CURLcode code = curl_easy_perform(c);
	curl_easy_setopt(c, CURLOPT_ERRORBUFFER, nullptr);
	if (code != CURLE_OK) {
		error = QString::fromUtf8(*text ? text : curl_easy_strerror(code));
		curl_easy_cleanup(c);
		return false;
	}
	curl = c;
	return true;
}

void Tls::close()
{
	if (curl) {
		curl_easy_cleanup(static_cast<CURL *>(curl));
	}
	curl = nullptr;
}

static bool waitFor(CURL *c, bool toRead, int ms)
{
	curl_socket_t s = CURL_SOCKET_BAD;
	if (curl_easy_getinfo(c, CURLINFO_ACTIVESOCKET, &s) != CURLE_OK || s == CURL_SOCKET_BAD) {
		return false;
	}
	fd_set set, bad;
	FD_ZERO(&set);
	FD_ZERO(&bad);
	FD_SET(s, &set);
	FD_SET(s, &bad);
	timeval t{ms / 1000, (ms % 1000) * 1000};
	return select(int(s) + 1, toRead ? &set : nullptr, toRead ? nullptr : &set, &bad, &t) >= 0;
}

bool Tls::send(const QByteArray &data)
{
	qsizetype done = 0;
	int tries = 0;
	while (curl && done < data.size()) {
		size_t n = 0;
		const CURLcode code = curl_easy_send(static_cast<CURL *>(curl), data.constData() + done,
						     size_t(data.size() - done), &n);
		done += qsizetype(n);
		if (code == CURLE_AGAIN) {
			if (++tries > 100 || !waitFor(static_cast<CURL *>(curl), false, 100)) {
				return false;
			}
		} else if (code != CURLE_OK) {
			return false;
		}
	}
	return curl != nullptr;
}

int Tls::recv(char *buf, int size, int waitMs)
{
	if (!curl) {
		return -1;
	}
	for (int pass = 0; pass < 2; pass++) {
		size_t n = 0;
		const CURLcode code = curl_easy_recv(static_cast<CURL *>(curl), buf, size_t(size), &n);
		if (code == CURLE_OK) {
			return n ? int(n) : -1;
		}
		if (code != CURLE_AGAIN) {
			return -1;
		}
		if (pass == 0 && !waitFor(static_cast<CURL *>(curl), true, waitMs)) {
			return -1;
		}
	}
	return 0;
}

bool WebSocket::open(const QString &host, const QString &path, QString &error)
{
	in.clear();
	part.clear();
	int port = 443;
	QString name = host;
	if (const int colon = host.indexOf(':'); colon > 0) {
		port = host.mid(colon + 1).toInt();
		name = host.left(colon);
	}
	if (!tls.open(name, port, error)) {
		return false;
	}
	QByteArray key(16, 0);
	for (char &c : key) {
		c = char(QRandomGenerator::system()->bounded(256));
	}
	tls.send("GET " + path.toUtf8() + " HTTP/1.1\r\nHost: " + name.toUtf8() +
		 "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " +
		 key.toBase64() + "\r\n\r\n");
	char buf[4096];
	for (int i = 0; i < 40; i++) {
		const int n = tls.recv(buf, sizeof(buf), 250);
		if (n < 0) {
			break;
		}
		in.append(buf, n);
		const qsizetype end = in.indexOf("\r\n\r\n");
		if (end > 0) {
			const bool ok = in.startsWith("HTTP/1.1 101");
			in.remove(0, end + 4);
			if (!ok) {
				error = "The chat server refused the connection.";
			}
			return ok;
		}
	}
	error = "The chat server did not answer.";
	return false;
}

bool WebSocket::frame(int opcode, const QByteArray &payload)
{
	QByteArray f;
	f += char(0x80 | opcode);
	const qsizetype n = payload.size();
	if (n < 126) {
		f += char(0x80 | n);
	} else if (n < 65536) {
		f += char(0x80 | 126);
		f += char(n >> 8);
		f += char(n & 255);
	} else {
		return false;
	}
	char mask[4];
	for (char &c : mask) {
		c = char(QRandomGenerator::global()->bounded(256));
	}
	f.append(mask, 4);
	for (qsizetype i = 0; i < n; i++) {
		f += char(payload[i] ^ mask[i & 3]);
	}
	return tls.send(f);
}

int WebSocket::next(QByteArray &message, int waitMs)
{
	char buf[16384];
	for (int pass = 0; pass < 2; pass++) {
		while (in.size() >= 2) {
			const auto b = reinterpret_cast<const uchar *>(in.constData());
			const int opcode = b[0] & 15;
			const bool last = b[0] & 128;
			quint64 n = b[1] & 127;
			qsizetype head = 2;
			if (n == 126) {
				head = 4;
				if (in.size() < head) {
					break;
				}
				n = quint64(b[2]) << 8 | b[3];
			} else if (n == 127) {
				head = 10;
				if (in.size() < head) {
					break;
				}
				n = 0;
				for (int i = 2; i < 10; i++) {
					n = n << 8 | b[i];
				}
			}
			if (n > 8u * 1024 * 1024) {
				return -1;
			}
			if (in.size() < head + qsizetype(n)) {
				break;
			}
			const QByteArray data = in.mid(head, qsizetype(n));
			in.remove(0, head + qsizetype(n));
			if (opcode == 8) {
				return -1;
			} else if (opcode == 9) {
				frame(10, data);
			} else if (opcode <= 2) {
				part += data;
				if (last) {
					message = part;
					part.clear();
					return 1;
				}
			}
		}
		if (pass) {
			break;
		}
		const int n = tls.recv(buf, sizeof(buf), waitMs);
		if (n < 0) {
			return -1;
		}
		in.append(buf, n);
	}
	return 0;
}

} // namespace rwnd
