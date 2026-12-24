#include "RwndChatClients.hpp"
#include "RwndNet.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrl>

#include "moc_RwndChatClients.cpp"

using rwnd::http;

static qint64 now()
{
	return QDateTime::currentMSecsSinceEpoch();
}

#ifdef RWND_TEST
static QString test(const char *name, const QString &real)
{
	return qEnvironmentVariable(name, real);
}
#else
static QString test(const char *, const QString &real)
{
	return real;
}
#endif

void ChatClient::nap(int ms)
{
	for (int t = 0; t < ms && !stop; t += 100) {
		msleep(100);
	}
}

/* ---------- Twitch: chat over IRC. Reading needs no account. ---------- */

TwitchChat::TwitchChat(const QString &channel, const QString &login_, const QString &token_, QObject *parent)
	: ChatClient("twitch", channel, parent),
	  login(login_.trimmed()),
	  token(login_.trimmed().isEmpty() ? QString() : token_)
{
	/* without a name the sign-in can only be refused, over and over; read along instead */
}

void TwitchChat::send(const QString &text)
{
	QString t = text;
	t.replace(QRegularExpression("[\\r\\n]+"), " ");
	t = t.trimmed().left(500);
	if (!t.isEmpty()) {
		QMutexLocker l(&lock);
		out << t;
	}
}

static QString untag(QString v)
{
	QString r;
	for (int i = 0; i < v.size(); i++) {
		if (v[i] != '\\' || i + 1 >= v.size()) {
			r += v[i];
			continue;
		}
		const QChar c = v[++i];
		r += c == 's' ? QChar(' ') : c == ':' ? QChar(';') : c == 'n' || c == 'r' ? QChar(' ') : c;
	}
	return r;
}

void TwitchChat::line(const QByteArray &raw)
{
	QString s = QString::fromUtf8(raw);
	QHash<QString, QString> tags;
	if (s.startsWith('@')) {
		const int end = s.indexOf(' ');
		for (const QString &p : s.mid(1, end - 1).split(';')) {
			const int eq = p.indexOf('=');
			tags[p.left(eq)] = eq < 0 ? QString() : untag(p.mid(eq + 1));
		}
		s = s.mid(end + 1);
	}
	QString from;
	if (s.startsWith(':')) {
		const int end = s.indexOf(' ');
		from = s.mid(1, end - 1).section('!', 0, 0);
		s = s.mid(end + 1);
	}
	const QString command = s.section(' ', 0, 0);
	const int colon = s.indexOf(" :");
	const QString text = colon < 0 ? QString() : s.mid(colon + 2);

	if (command == "PRIVMSG" || command == "USERNOTICE") {
		ChatMessage m;
		m.service = service;
		m.id = tags[QLatin1String("id")];
		m.user = tags["user-id"];
		m.name = tags["display-name"].isEmpty() ? from : tags["display-name"];
		m.color = QColor(tags[QLatin1String("color")]);
		m.time = tags["tmi-sent-ts"].isEmpty() ? now() : tags["tmi-sent-ts"].toLongLong();
		m.text = text;
		if (m.text.startsWith("\x01"
				      "ACTION ")) {
			m.text = m.text.mid(8).remove(QChar(1));
		}
		const QString badges = tags[QLatin1String("badges")];
		if (badges.contains("broadcaster/")) {
			m.roles << "owner";
		}
		if (badges.contains("moderator/")) {
			m.roles << "mod";
		}
		if (badges.contains("vip/")) {
			m.roles << "vip";
		}
		if (badges.contains("subscriber/") || badges.contains("founder/")) {
			m.roles << "sub";
		}
		if (command == "USERNOTICE") {
			m.extra = tags["system-msg"];
		} else if (!tags[QLatin1String("bits")].isEmpty()) {
			m.extra = tags[QLatin1String("bits")] + (tags[QLatin1String("bits")] == "1" ? " bit" : " bits");
		}
		emit message(m);
	} else if (command == "CLEARMSG") {
		emit removed(service, tags["target-msg-id"], {});
	} else if (command == "CLEARCHAT") {
		emit removed(service, {}, tags["target-user-id"]);
	} else if (command == "GLOBALUSERSTATE" || command == "USERSTATE") {
		if (!tags["display-name"].isEmpty()) {
			myName = tags["display-name"];
			myColor = QColor(tags[QLatin1String("color")]);
		}
	} else if (command == "NOTICE" && text.startsWith("Login")) {
		token.clear();
		in = false;
		emit needsSignIn();
	} else if (command == "NOTICE" && !text.isEmpty()) {
		say(ChatState::On, text);
	} else if (command == "366") {
		in = !token.isEmpty();
		say(ChatState::On, "#" + target);
	}
}

void TwitchChat::run()
{
	target = target.trimmed().toLower();
	target.remove(QRegularExpression("^(https?://)?(www\\.)?twitch\\.tv/"));
	target.remove(QRegularExpression("[^a-z0-9_]"));
	int pause = 2000;
	while (!stop && !target.isEmpty()) {
		say(ChatState::Connecting, "Connecting");
		rwnd::Tls net;
		QString error;
		const QString where = test("RWND_TWITCH", "irc.chat.twitch.tv:6697");
		if (net.open(where.section(':', 0, 0), where.section(':', 1).toInt(), error)) {
			const QByteArray nick =
				token.isEmpty() ? "justinfan" + QByteArray::number(
								10000 + QRandomGenerator::global()->bounded(80000))
						: login.toUtf8();
			net.send("CAP REQ :twitch.tv/tags twitch.tv/commands\r\n" +
				 (token.isEmpty() ? QByteArray() : "PASS oauth:" + token.toUtf8() + "\r\n") + "NICK " +
				 nick + "\r\nJOIN #" + target.toUtf8() + "\r\n");
			QByteArray buf;
			char chunk[8192];
			qint64 heard = now(), pinged = 0;
			const QString was = token;
			while (!stop && was == token) {
				const int n = net.recv(chunk, sizeof(chunk), 250);
				if (n < 0) {
					break;
				}
				if (n) {
					heard = now();
					pause = 2000;
				} else if (now() - heard > 330000) {
					break;
				} else if (now() - heard > 300000 && now() - pinged > 60000) {
					pinged = now();
					net.send("PING :rwnd\r\n");
				}
				buf.append(chunk, n);
				if (buf.size() > 256 * 1024) {
					break; /* no line is this long; not a chat server */
				}
				qsizetype end;
				while ((end = buf.indexOf("\r\n")) >= 0) {
					const QByteArray l = buf.left(end);
					buf.remove(0, end + 2);
					if (l.startsWith("PING")) {
						net.send("PONG" + l.mid(4) + "\r\n");
					} else if (l == ":tmi.twitch.tv RECONNECT") {
						net.close();
					} else {
						line(l);
					}
				}
				QStringList queue;
				{
					QMutexLocker lk(&lock);
					queue.swap(out);
				}
				for (const QString &t : queue) {
					if (!in || !net.send("PRIVMSG #" + target.toUtf8() + " :" + t.toUtf8() + "\r\n")) {
						continue;
					}
					/* Twitch doesn't send your own messages back */
					ChatMessage m;
					m.service = service;
					m.name = myName.isEmpty() ? login : myName;
					m.color = myColor;
					m.text = t;
					m.time = now();
					m.own = true;
					emit message(m);
				}
			}
		}
		in = false;
		if (!stop) {
			say(ChatState::Failed, error.isEmpty() ? "Lost the connection. Trying again" : error);
			nap(pause);
			pause = std::min(pause * 2, 60000);
		}
	}
	say(ChatState::Off, {});
}

/* ---------- YouTube: the same public feed the chat pop-out page uses ---------- */

static QJsonObject embedded(const QByteArray &page, const QByteArray &name)
{
	qsizetype at = page.indexOf(name);
	while (at >= 0) {
		const qsizetype open = page.indexOf('{', at);
		if (open < 0 || open - at > 40) {
			at = page.indexOf(name, at + 1);
			continue;
		}
		int depth = 0;
		bool quoted = false;
		for (qsizetype i = open; i < page.size(); i++) {
			const char c = page[i];
			if (quoted) {
				if (c == '\\') {
					i++;
				} else if (c == '"') {
					quoted = false;
				}
			} else if (c == '"') {
				quoted = true;
			} else if (c == '{') {
				depth++;
			} else if (c == '}' && --depth == 0) {
				return QJsonDocument::fromJson(page.mid(open, i - open + 1)).object();
			}
		}
		break;
	}
	return {};
}

static QString between(const QByteArray &page, const char *pattern)
{
	return QRegularExpression(pattern).match(QString::fromUtf8(page)).captured(1);
}

static QString yt(const QString &path)
{
	return test("RWND_YOUTUBE", "https://www.youtube.com") + path;
}

static const rwnd::Headers english{"Accept-Language: en-US,en;q=0.9"};

QString YouTubeChat::findVideo(QString &why)
{
	static const QRegularExpression video(
		"(?:[?&]v=|youtu\\.be/|/live/|/video/|/shorts/)([A-Za-z0-9_-]{11})(?:[^A-Za-z0-9_-]|$)");
	const auto m = video.match(target);
	if (m.hasMatch()) {
		return m.captured(1);
	}
	QString path = target;
	path.remove(QRegularExpression("^(https?://)?(www\\.|m\\.)?youtube\\.com/", QRegularExpression::CaseInsensitiveOption));
	path = path.section('?', 0, 0);
	path.remove(QRegularExpression("/+$"));
	if (QRegularExpression("^UC[A-Za-z0-9_-]{22}$").match(path).hasMatch()) {
		path = "channel/" + path;
	} else if (!path.contains('/') && !path.startsWith('@')) {
		path = "@" + path;
	}
	path = path.section('/', 0, path.startsWith('@') ? 0 : 1);
	const auto page = http(yt("/" + QString::fromUtf8(QUrl::toPercentEncoding(path, "/@")) + "/live"), english, nullptr,
			       &stop);
	if (page.code == 404) {
		why = "No YouTube channel by that name.";
		return {};
	}
	if (!page.ok()) {
		why = page.error.isEmpty() ? QString("YouTube answered with error %1.").arg(page.code) : page.error;
		return {};
	}
	const QString id = between(page.body, "<link rel=\"canonical\" href=\"[^\"]*[?&]v=([A-Za-z0-9_-]{11})\"");
	if (id.isEmpty() || !(page.body.contains("\"isLive\":true") || page.body.contains("\"isLiveNow\":true"))) {
		return {}; /* not live right now */
	}
	return id;
}

static QString runs(const QJsonObject &text)
{
	if (text.contains("simpleText")) {
		return text[QLatin1String("simpleText")].toString();
	}
	QString out;
	for (const QJsonValue &v : text[QLatin1String("runs")].toArray()) {
		const QJsonObject r = v.toObject();
		if (r.contains("text")) {
			out += r[QLatin1String("text")].toString();
		} else {
			const QJsonObject e = r[QLatin1String("emoji")].toObject();
			out += e[QLatin1String("isCustomEmoji")].toBool() ? e[QLatin1String("shortcuts")].toArray().at(0).toString()
							   : e[QLatin1String("emojiId")].toString();
		}
	}
	return out;
}

void YouTubeChat::item(const QJsonObject &action)
{
	if (action.contains("removeChatItemAction")) {
		emit removed(service, action[QLatin1String("removeChatItemAction")][QLatin1String("targetItemId")].toString(), {});
		return;
	}
	if (action.contains("markChatItemAsDeletedAction")) {
		emit removed(service, action[QLatin1String("markChatItemAsDeletedAction")][QLatin1String("targetItemId")].toString(), {});
		return;
	}
	const char *byAuthor[] = {"markChatItemsByAuthorAsDeletedAction", "removeChatItemByAuthorAction"};
	for (const char *key : byAuthor) {
		if (action.contains(QLatin1String(key))) {
			emit removed(service, {}, action[QLatin1String(key)][QLatin1String("externalChannelId")].toString());
			return;
		}
	}
	const QJsonObject holder = action[QLatin1String("addChatItemAction")][QLatin1String("item")].toObject();
	if (holder.isEmpty()) {
		return;
	}
	const QString kind = holder.keys().at(0);
	const QJsonObject r = holder[kind].toObject();
	ChatMessage m;
	m.service = service;
	m.id = r[QLatin1String("id")].toString();
	m.user = r[QLatin1String("authorExternalChannelId")].toString();
	m.name = runs(r[QLatin1String("authorName")].toObject());
	m.text = runs(r[QLatin1String("message")].toObject());
	m.time = r[QLatin1String("timestampUsec")].toString().toLongLong() / 1000;
	for (const QJsonValue &b : r[QLatin1String("authorBadges")].toArray()) {
		const QJsonObject badge = b.toObject()[QLatin1String("liveChatAuthorBadgeRenderer")].toObject();
		const QString icon = badge[QLatin1String("icon")][QLatin1String("iconType")].toString();
		if (icon == "OWNER") {
			m.roles << "owner";
		} else if (icon == "MODERATOR") {
			m.roles << "mod";
		} else if (badge.contains("customThumbnail")) {
			m.roles << "sub";
		}
	}
	if (kind == "liveChatPaidMessageRenderer" || kind == "liveChatPaidStickerRenderer") {
		m.extra = runs(r[QLatin1String("purchaseAmountText")].toObject());
	} else if (kind == "liveChatMembershipItemRenderer") {
		m.extra = runs(r[QLatin1String("headerPrimaryText")].toObject());
		if (m.extra.isEmpty()) {
			m.extra = runs(r[QLatin1String("headerSubtext")].toObject());
		}
	} else if (kind != "liveChatTextMessageRenderer") {
		return;
	}
	if (!m.name.isEmpty()) {
		emit message(m);
	}
}

/* true: the stream ended, so look for the next one */
bool YouTubeChat::follow(const QString &video)
{
	const auto page = http(yt("/live_chat?is_popout=1&v=" + video), english, nullptr, &stop);
	if (!page.ok()) {
		say(ChatState::Failed, page.error.isEmpty() ? QString("YouTube answered with error %1.").arg(page.code)
							    : page.error);
		return false;
	}
	const QString key = between(page.body, "\"INNERTUBE_API_KEY\":\"([^\"]+)\""),
		      version = between(page.body, "\"INNERTUBE_CLIENT_VERSION\":\"([^\"]+)\"");
	const QJsonObject live = embedded(page.body, "ytInitialData")[QLatin1String("contents")][QLatin1String("liveChatRenderer")].toObject();
	QString next = live[QLatin1String("continuations")].toArray().at(0).toObject().begin() !=
				       live[QLatin1String("continuations")].toArray().at(0).toObject().end()
			       ? live[QLatin1String("continuations")].toArray().at(0).toObject().begin()->toObject()[QLatin1String("continuation")].toString()
			       : QString();
	/* the page starts on "Top chat", which hides messages; the second choice is everything */
	const QJsonArray views = live[QLatin1String("header")][QLatin1String("liveChatHeaderRenderer")][QLatin1String("viewSelector")][QLatin1String("sortFilterSubMenuRenderer")]
				     [QLatin1String("subMenuItems")]
					     .toArray();
	if (views.size() > 1) {
		const QString all =
			views.at(1).toObject()[QLatin1String("continuation")][QLatin1String("reloadContinuationData")][QLatin1String("continuation")].toString();
		if (!all.isEmpty()) {
			next = all;
		}
	}
	if (next.isEmpty() || version.isEmpty()) {
		say(ChatState::Waiting, "Chat is turned off for this stream.");
		return true;
	}
	say(ChatState::On, "Live");
	int bad = 0;
	bool first = true;
	while (!stop) {
		const QJsonObject body{
			{"context", QJsonObject{{"client", QJsonObject{{"clientName", "WEB"}, {"clientVersion", version}}}}},
			{"continuation", next}};
		const QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);
		const auto r = http(yt("/youtubei/v1/live_chat/get_live_chat?prettyPrint=false" +
				       (key.isEmpty() ? QString() : "&key=" + key)),
				    {"Content-Type: application/json"}, &json, &stop);
		if (stop) {
			break;
		}
		if (!r.ok()) {
			if (++bad > 5) {
				say(ChatState::Failed, "Lost YouTube chat. Trying again");
				return false;
			}
			nap(3000 * bad);
			continue;
		}
		bad = 0;
		const QJsonObject c = QJsonDocument::fromJson(r.body)
					      .object()[QLatin1String("continuationContents")][QLatin1String("liveChatContinuation")]
					      .toObject();
		const QJsonArray actions = c[QLatin1String("actions")].toArray();
		/* the first answer is history: a little context is enough */
		for (qsizetype i = first ? std::max<qsizetype>(0, actions.size() - 25) : 0; i < actions.size(); i++) {
			item(actions.at(i).toObject());
		}
		first = false;
		const QJsonObject after = c[QLatin1String("continuations")].toArray().at(0).toObject();
		if (after.isEmpty()) {
			return true;
		}
		const QJsonObject data = after.begin()->toObject();
		next = data[QLatin1String("continuation")].toString();
		if (next.isEmpty()) {
			return true;
		}
		nap(std::clamp(data[QLatin1String("timeoutMs")].toInt(4000), 1000, 5000));
	}
	return false;
}

void YouTubeChat::run()
{
	while (!stop && !target.isEmpty()) {
		say(ChatState::Connecting, "Connecting");
		QString why;
		const QString id = findVideo(why);
		if (stop) {
			break;
		}
		if (!why.isEmpty()) {
			say(ChatState::Failed, why);
			nap(60000);
		} else if (id.isEmpty()) {
			say(ChatState::Waiting, "Not live yet. Chat joins by itself when you are.");
			nap(30000);
		} else {
			follow(id);
			nap(10000);
		}
	}
	say(ChatState::Off, {});
}

/* ---------- Kick ---------- */

void KickChat::run()
{
	target = target.trimmed().toLower();
	target.remove(QRegularExpression("^(https?://)?(www\\.)?kick\\.com/"));
	target.remove(QRegularExpression("[^a-z0-9_-]"));
	int pause = 3000;
	QString room;
	while (!stop && !target.isEmpty()) {
		say(ChatState::Connecting, "Connecting");
		QString error;
		if (room.isEmpty()) {
			const auto r = http(test("RWND_KICK", "https://kick.com") + "/api/v2/channels/" + target,
					    {"Accept: application/json"}, nullptr, &stop);
			if (stop) {
				break;
			}
			const qint64 id = QJsonDocument::fromJson(r.body).object()[QLatin1String("chatroom")][QLatin1String("id")].toInteger();
			if (id) {
				room = QString::number(id);
			} else {
				error = r.code == 404   ? "No Kick channel by that name."
					: r.code == 403 ? "Kick is blocking the lookup right now. Trying again"
					: r.error.isEmpty() ? QString("Kick answered with error %1.").arg(r.code)
							    : r.error;
			}
		}
		rwnd::WebSocket ws;
		if (!room.isEmpty() &&
		    ws.open(test("RWND_KICK_WS", "ws-us2.pusher.com"),
			    "/app/32cbd69e4b950bf97679?protocol=7&client=js&version=8.4.0&flash=false", error)) {
			ws.sendText("{\"event\":\"pusher:subscribe\",\"data\":{\"auth\":\"\",\"channel\":\"chatrooms." +
				    room.toUtf8() + ".v2\"}}");
			QByteArray raw;
			qint64 heard = now(), pinged = 0;
			int n;
			while (!stop && (n = ws.next(raw, 250)) >= 0) {
				if (!n) {
					if (now() - heard > 180000) {
						break;
					}
					if (now() - heard > 100000 && now() - pinged > 30000) {
						pinged = now();
						ws.sendText("{\"event\":\"pusher:ping\",\"data\":{}}");
					}
					continue;
				}
				heard = now();
				const QJsonObject e = QJsonDocument::fromJson(raw).object();
				const QString event = e[QLatin1String("event")].toString().section('\\', -1);
				const QJsonObject d =
					e[QLatin1String("data")].isString()
						? QJsonDocument::fromJson(e[QLatin1String("data")].toString().toUtf8()).object()
						: e[QLatin1String("data")].toObject();
				if (event == "pusher:ping") {
					ws.sendText("{\"event\":\"pusher:pong\",\"data\":{}}");
				} else if (event == "pusher_internal:subscription_succeeded") {
					pause = 3000;
					say(ChatState::On, target);
				} else if (event == "ChatMessageEvent") {
					ChatMessage m;
					m.service = service;
					m.id = d[QLatin1String("id")].toString();
					m.user = QString::number(d[QLatin1String("sender")][QLatin1String("id")].toInteger());
					m.name = d[QLatin1String("sender")][QLatin1String("username")].toString();
					m.color = QColor(d[QLatin1String("sender")][QLatin1String("identity")][QLatin1String("color")].toString());
					m.text = d[QLatin1String("content")].toString();
					/* [emote:123:name] */
					m.text.replace(QRegularExpression("\\[emote:\\d+:([^\\]]*)\\]"), ":\\1:");
					m.time = now();
					for (const QJsonValue &b : d[QLatin1String("sender")][QLatin1String("identity")][QLatin1String("badges")].toArray()) {
						const QString t = b.toObject()[QLatin1String("type")].toString();
						if (t == "broadcaster") {
							m.roles << "owner";
						} else if (t == "moderator") {
							m.roles << "mod";
						} else if (t == "vip") {
							m.roles << "vip";
						} else if (t == "subscriber" || t == "founder") {
							m.roles << "sub";
						}
					}
					emit message(m);
				} else if (event == "MessageDeletedEvent") {
					emit removed(service, d[QLatin1String("message")][QLatin1String("id")].toString(), {});
				} else if (event == "UserBannedEvent") {
					emit removed(service, {}, QString::number(d[QLatin1String("user")][QLatin1String("id")].toInteger()));
				} else if (event == "ChatroomClearEvent") {
					emit removed(service, {}, {});
				} else if (event == "SubscriptionEvent") {
					ChatMessage m;
					m.service = service;
					m.name = d[QLatin1String("username")].toString();
					m.extra = QString("Subscribed for %1 month%2")
							  .arg(d[QLatin1String("months")].toInt())
							  .arg(d[QLatin1String("months")].toInt() == 1 ? "" : "s");
					m.time = now();
					emit message(m);
				}
			}
		}
		if (!stop) {
			say(ChatState::Failed, error.isEmpty() ? "Lost the connection. Trying again" : error);
			nap(pause);
			pause = std::min(pause * 2, 60000);
		}
	}
	say(ChatState::Off, {});
}
