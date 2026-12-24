/* Rwnd: one panel for Twitch, YouTube and Kick chat. GPL-2.0-or-later. */
#pragma once

#include "RwndChatClients.hpp"

#include <QHash>
#include <QList>
#include <QPointer>
#include <QWidget>

class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QTextBrowser;
class QToolButton;

class RwndChat : public QWidget {
	Q_OBJECT
	struct Service {
		QString id, name, color;
		QString channel;
		ChatState state = ChatState::Off;
		QString text;
		QPointer<ChatClient> client;
		QToolButton *chip = nullptr;
	};
	QList<Service> services;
	qint64 renewed = 0; /* when the Twitch sign-in was last renewed */
	QList<ChatMessage> messages;
	QTextBrowser *view;
	QLabel *empty;
	QPushButton *setUp, *latest, *sendButton;
	QComboBox *show;
	QLineEdit *entry;
	QWidget *writing, *filler;
	QString only;
	bool times = false, following = true;
	int size = 13;

	Service *find(const QString &id);
	QString html(const ChatMessage &m) const;
	void redraw();
	void refresh();
	void connectTo(Service &s);
	void add(const ChatMessage &m);
	void sendNow();

public:
	explicit RwndChat(QWidget *parent);
	~RwndChat() override;
	void fillMenu(QMenu *menu);
	void setup();
	void start();

signals:
	void popOut(const QString &title, const QString &url);
};
