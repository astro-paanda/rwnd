/* Rwnd: reads Twitch, YouTube and Kick chat. GPL-2.0-or-later. */
#pragma once

#include <QColor>
#include <QMutex>
#include <QStringList>
#include <QThread>
#include <atomic>

struct ChatMessage {
	QString service; /* twitch, youtube, kick */
	QString id;
	QString user;    /* what deletions refer to */
	QString name;
	QString text;
	QColor color;
	QStringList roles; /* owner, mod, vip, sub */
	QString extra;     /* "$5.00", "raided with 40 viewers" and so on */
	qint64 time = 0;
	bool own = false;
};
Q_DECLARE_METATYPE(ChatMessage)

enum class ChatState { Off, Connecting, Waiting, On, Failed };
Q_DECLARE_METATYPE(ChatState)

class ChatClient : public QThread {
	Q_OBJECT

protected:
	std::atomic_bool stop = false;
	QString target;
	void nap(int ms);
	void say(ChatState state, const QString &text) { emit changed(service, state, text); }

public:
	const QString service;
	ChatClient(const QString &service_, const QString &target_, QObject *parent)
		: QThread(parent),
		  target(target_),
		  service(service_)
	{
	}
	~ChatClient() override { finish(); }
	void finish()
	{
		stop = true;
		wait();
	}
	virtual bool canSend() const { return false; }
	virtual void send(const QString &) {}

signals:
	void message(const ChatMessage &m);
	/* one of the two is set; both empty clears everything from this service */
	void removed(const QString &service, const QString &id, const QString &user);
	void changed(const QString &service, ChatState state, const QString &text);
	void needsSignIn();
};

class TwitchChat : public ChatClient {
	Q_OBJECT
	QString login, token;
	QMutex lock;
	QStringList out;
	std::atomic_bool in = false;
	void line(const QByteArray &raw);
	QString myName;
	QColor myColor;

public:
	TwitchChat(const QString &channel, const QString &login_, const QString &token_, QObject *parent);
	/* stop the thread before the queue and the lock it uses are gone; the base class would be too late */
	~TwitchChat() override { finish(); }
	void run() override;
	bool canSend() const override { return in; }
	void send(const QString &text) override;
};

class YouTubeChat : public ChatClient {
	Q_OBJECT
	QString findVideo(QString &why);
	bool follow(const QString &video);
	void item(const QJsonObject &action);

public:
	YouTubeChat(const QString &where, QObject *parent) : ChatClient("youtube", where.trimmed(), parent) {}
	~YouTubeChat() override { finish(); }
	void run() override;
};

class KickChat : public ChatClient {
	Q_OBJECT
public:
	KickChat(const QString &channel, QObject *parent) : ChatClient("kick", channel, parent) {}
	~KickChat() override { finish(); }
	void run() override;
};
