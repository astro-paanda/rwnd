#include "RwndChat.hpp"
#include "RwndNet.hpp"
#include "RwndUi.hpp"

#include <OBSApp.hpp>
#include <util/config-file.h>

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBrowser>
#include <QToolButton>
#include <QUrl>

#include <cmath>

#include "moc_RwndChat.cpp"

static const char *section = "RwndChat";

static QString get(const char *key)
{
	return QString::fromUtf8(config_get_string(App()->GetUserConfig(), section, key));
}

static void put(const char *key, const QString &value)
{
	config_set_string(App()->GetUserConfig(), section, key, value.toUtf8().constData());
	config_save_safe(App()->GetUserConfig(), "tmp", nullptr);
}

/* ---------- signing in to Twitch, only needed to send ---------- */

class TwitchSignIn : public QThread {
	Q_OBJECT
	QString client;
	std::atomic_bool stop = false;

	static QJsonObject json(const rwnd::Reply &r) { return QJsonDocument::fromJson(r.body).object(); }

public:
	TwitchSignIn(const QString &clientId, QObject *parent) : QThread(parent), client(clientId) {}
	~TwitchSignIn() override
	{
		stop = true;
		wait();
	}
	void run() override
	{
		const QString id = rwnd::endpoint("RWND_TWITCH_ID", "https://id.twitch.tv");
		QByteArray body = rwnd::form({{"client_id", client}, {"scopes", "chat:read chat:edit"}});
		auto r = rwnd::http(id + "/oauth2/device", {}, &body, &stop);
		const QJsonObject d = json(r);
		if (!r.ok() || d["device_code"].toString().isEmpty()) {
			emit failed(r.code == 400 ? tr("Twitch doesn’t know that Client ID.")
						  : tr("Couldn’t reach Twitch. ") + r.error);
			return;
		}
		emit code(d["user_code"].toString(), d["verification_uri"].toString());
		const QDateTime until = QDateTime::currentDateTime().addSecs(d["expires_in"].toInt(1800));
		body = rwnd::form({{"client_id", client},
				   {"scopes", "chat:read chat:edit"},
				   {"device_code", d["device_code"].toString()},
				   {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}});
		while (!stop && QDateTime::currentDateTime() < until) {
			for (int i = 0; i < d["interval"].toInt(5) * 10 && !stop; i++) {
				msleep(100);
			}
			r = rwnd::http(id + "/oauth2/token", {}, &body, &stop);
			if (stop) {
				return;
			}
			if (r.ok()) {
				const QJsonObject t = json(r);
				const QString token = t["access_token"].toString();
				const auto who = rwnd::http(id + "/oauth2/validate", {"Authorization: OAuth " + token.toUtf8()},
							    nullptr, &stop);
				const QString login = json(who)["login"].toString();
				if (stop) {
					return;
				}
				if (token.isEmpty() || login.isEmpty()) {
					emit failed(tr("Twitch signed you in but didn’t say who you are. Try again."));
					return;
				}
				emit done(login, token, t["refresh_token"].toString());
				return;
			}
		}
		if (!stop) {
			emit failed(tr("The code ran out. Try again."));
		}
	}

signals:
	void code(const QString &user, const QString &url);
	void failed(const QString &why);
	void done(const QString &login, const QString &token, const QString &refresh);
};

/* ---------- the panel ---------- */

RwndChat::RwndChat(QWidget *parent) : QWidget(parent)
{
	qRegisterMetaType<ChatMessage>();
	qRegisterMetaType<ChatState>();
	setObjectName("rwndChat");
	services = {{"twitch", "Twitch", "#a970ff"}, {"youtube", "YouTube", "#ff5c5c"}, {"kick", "Kick", "#53fc18"}};
	times = config_get_bool(App()->GetUserConfig(), section, "Times");
	if (const int s = int(config_get_int(App()->GetUserConfig(), section, "Size")); s >= 9 && s <= 32) {
		size = s;
	}

	auto column = new QVBoxLayout(this);
	column->setContentsMargins(12, 0, 12, 12);
	column->setSpacing(8);

	auto chips = new QHBoxLayout();
	chips->setSpacing(6);
	for (Service &s : services) {
		s.chip = new QToolButton(this);
		s.chip->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		s.chip->setProperty("class", "rwnd-chip");
		s.chip->setText(s.name);
		s.chip->hide();
		connect(s.chip, &QToolButton::clicked, this, &RwndChat::setup);
		chips->addWidget(s.chip);
	}
	chips->addStretch(1);
	column->addLayout(chips);

	empty = new QLabel(tr("See Twitch, YouTube and Kick chat together here."), this);
	empty->setObjectName("rwndSoft");
	empty->setWordWrap(true);
	setUp = new QPushButton(tr("Set up chat"), this);
	setUp->setObjectName("rwndPrimary");
	connect(setUp, &QPushButton::clicked, this, &RwndChat::setup);
	column->addWidget(empty);
	column->addWidget(setUp, 0, Qt::AlignLeft);

	view = new QTextBrowser(this);
	view->setObjectName("rwndMessages");
	view->setOpenLinks(false);
	view->setFrameShape(QFrame::NoFrame);
	view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	view->setAccessibleName(tr("Chat messages"));
	view->document()->setDocumentMargin(0);
	connect(view, &QTextBrowser::anchorClicked, this, [](const QUrl &url) {
		if (url.scheme() == "https" || url.scheme() == "http") {
			QDesktopServices::openUrl(url);
		}
	});
	column->addWidget(view, 1);

	latest = new QPushButton(tr("New messages below"), view);
	latest->setObjectName("rwndPrimary");
	latest->hide();
	connect(latest, &QPushButton::clicked, this, [this] {
		view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
	});
	connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int v) {
		following = v >= view->verticalScrollBar()->maximum() - 30;
		if (following) {
			latest->hide();
		}
	});

	writing = new QWidget(this);
	auto row = new QHBoxLayout(writing);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(8);
	show = new QComboBox(this);
	show->setAccessibleName(tr("Show chat from"));
	show->addItem(tr("All"), "");
	for (const Service &s : services) {
		show->addItem(s.name, s.id);
	}
	connect(show, &QComboBox::currentIndexChanged, this, [this] {
		only = show->currentData().toString();
		redraw();
	});
	entry = new QLineEdit(this);
	entry->setMaxLength(500);
	entry->setAccessibleName(tr("Send a message"));
	connect(entry, &QLineEdit::returnPressed, this, &RwndChat::sendNow);
	sendButton = new QPushButton(rwnd::icon("send", QColor(0xec, 0xec, 0xf0)), {}, this);
	sendButton->setObjectName("rwndSend");
	sendButton->setToolTip(tr("Send"));
	sendButton->setAccessibleName(tr("Send"));
	connect(sendButton, &QPushButton::clicked, this, &RwndChat::sendNow);
	row->addWidget(show);
	row->addWidget(entry, 1);
	row->addWidget(sendButton);
	column->addWidget(writing);
	column->addWidget(filler = new QWidget(this), 1);
	refresh();
}

RwndChat::~RwndChat()
{
	for (Service &s : services) {
		delete s.client;
	}
}

RwndChat::Service *RwndChat::find(const QString &id)
{
	for (Service &s : services) {
		if (s.id == id) {
			return &s;
		}
	}
	return nullptr;
}

void RwndChat::start()
{
	for (Service &s : services) {
		const QString channel = get(s.id.toUtf8().constData()).trimmed();
		if (channel != s.channel || (s.id == "twitch" && !s.client)) {
			s.channel = channel;
			connectTo(s);
		}
	}
	refresh();
}

void RwndChat::connectTo(Service &s)
{
	delete s.client;
	s.state = ChatState::Off;
	if (s.channel.isEmpty()) {
		return;
	}
	ChatClient *c;
	if (s.id == "twitch") {
		c = new TwitchChat(s.channel, get("twitch_login"), get("twitch_token"), this);
	} else if (s.id == "youtube") {
		c = new YouTubeChat(s.channel, this);
	} else {
		c = new KickChat(s.channel, this);
	}
	s.client = c;
	connect(c, &ChatClient::message, this, &RwndChat::add);
	connect(c, &ChatClient::changed, this, [this, c](const QString &id, ChatState state, const QString &text) {
		Service *now = find(id);
		if (now && now->client == c) {
			now->state = state;
			now->text = text;
			refresh();
		}
	});
	connect(c, &ChatClient::removed, this, [this](const QString &service, const QString &id, const QString &user) {
		const auto gone = messages.removeIf([&](const ChatMessage &m) {
			return m.service == service &&
			       (id.isEmpty() && user.isEmpty() ? true : id.isEmpty() ? m.user == user : m.id == id);
		});
		if (gone) {
			redraw();
		}
	});
	connect(c, &ChatClient::needsSignIn, this, [this, c] {
		/* a sign-in lasts a few hours; the refresh code gets the next one */
		const QString refreshCode = get("twitch_refresh"), client = get("twitch_client");
		put("twitch_token", "");
		if (refreshCode.isEmpty() || client.isEmpty()) {
			refresh();
			return;
		}
		/* a fresh sign-in that Twitch turns down straight away won't get better by asking again */
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		if (now - renewed < 120000) {
			put("twitch_refresh", "");
			refresh();
			return;
		}
		renewed = now;
		auto thread = QThread::create([panel = QPointer<RwndChat>(this), refreshCode, client] {
			const QByteArray body = rwnd::form({{"client_id", client},
							    {"grant_type", "refresh_token"},
							    {"refresh_token", refreshCode}});
			const auto r = rwnd::http(rwnd::endpoint("RWND_TWITCH_ID", "https://id.twitch.tv") +
							  "/oauth2/token",
						  {}, &body);
			const QJsonObject t = QJsonDocument::fromJson(r.body).object();
			QMetaObject::invokeMethod(qApp, [panel, t, bad = r.code == 400 || r.code == 401] {
				if (!panel) {
					return;
				}
				if (!t["access_token"].toString().isEmpty()) {
					put("twitch_token", t["access_token"].toString());
					put("twitch_refresh", t["refresh_token"].toString());
					panel->connectTo(*panel->find("twitch"));
				} else if (bad) {
					put("twitch_refresh", "");
				}
				panel->refresh();
			});
		});
		connect(thread, &QThread::finished, thread, &QObject::deleteLater);
		thread->start();
	});
	c->start();
}

void RwndChat::refresh()
{
	bool any = false, send = false;
	for (Service &s : services) {
		const bool on = !s.channel.isEmpty();
		any |= on;
		send |= s.client && s.client->canSend();
		s.chip->setVisible(on);
		const char *colors[] = {"#8b8b94", "#f0b43c", "#8b8b94", "#45d483", "#ff5c5c"};
		QPixmap dot(QSize(8, 8) * devicePixelRatioF());
		dot.setDevicePixelRatio(devicePixelRatioF());
		dot.fill(Qt::transparent);
		QPainter p(&dot);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(colors[int(s.state)]));
		p.drawEllipse(QRectF(0, 0, 8, 8));
		p.end();
		s.chip->setIcon(QIcon(dot));
		s.chip->setIconSize({8, 8});
		s.chip->setToolTip(s.text.isEmpty() ? s.name : s.name + ": " + s.text);
	}
	empty->setVisible(!any || messages.isEmpty());
	setUp->setVisible(!any);
	filler->setVisible(!any);
	view->setVisible(any);
	writing->setVisible(any);
	if (any) {
		QStringList lines;
		for (const Service &s : services) {
			if (!s.channel.isEmpty() && s.state != ChatState::On && !s.text.isEmpty()) {
				lines << s.name + ": " + s.text;
			}
		}
		empty->setText(lines.isEmpty() ? tr("Connected. Messages appear here.") : lines.join("\n"));
	} else {
		empty->setText(tr("See Twitch, YouTube and Kick chat together here."));
	}
	entry->setEnabled(send);
	sendButton->setEnabled(send);
	entry->setPlaceholderText(send ? tr("Send to Twitch") : tr("Sign in to Twitch to send"));
}

static QString readable(QColor c, const QString &name)
{
	static const char *spare[] = {"#8fb6ff", "#5fd6c4", "#ff8fb3", "#b69cff", "#f0b43c", "#45d483", "#ff8a8a", "#5cc8ff"};
	if (!c.isValid()) {
		c = QColor(spare[qHash(name) % 8]);
	}
	/* people pick dark blues that vanish on a dark panel */
	auto light = [](const QColor &x) {
		auto one = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
		return 0.2126 * one(x.redF()) + 0.7152 * one(x.greenF()) + 0.0722 * one(x.blueF());
	};
	float h, s, l;
	c.getHslF(&h, &s, &l);
	while (light(c) < 0.27 && l < 0.95f) {
		l += 0.03f;
		c.setHslF(std::max(h, 0.f), s, std::min(l, 1.f));
	}
	return c.name();
}

QString RwndChat::html(const ChatMessage &m) const
{
	QString t = m.text.toHtmlEscaped();
	static const QRegularExpression link("(https?://[^\\s<>\"]+)");
	t.replace(link, "<a style=\"color:#8fb6ff\" href=\"\\1\">\\1</a>");
	QString badge, color;
	for (const Service &s : services) {
		if (s.id == m.service) {
			color = s.color;
		}
	}
	const QHash<QString, QString> words{{"owner", tr("host")}, {"mod", tr("mod")}, {"vip", tr("VIP")}, {"sub", tr("member")}};
	for (const QString &r : m.roles) {
		badge += QString(" <span style=\"color:#8b8b94;font-size:%1px\">%2</span>").arg(size - 2).arg(words[r]);
	}
	QString line = QString("<div style=\"margin:0 0 7px 0;%1\">").arg(m.extra.isEmpty() ? "" : "background:#202024");
	if (times) {
		line += QString("<span style=\"color:#8b8b94;font-size:%1px\">%2 </span>")
				.arg(size - 2)
				.arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(m.time).time(), QLocale::ShortFormat));
	}
	line += QString("<span style=\"color:%1\">&#9679;</span> <b style=\"color:%2\">%3</b>%4")
			.arg(color, readable(m.color, m.name), m.name.toHtmlEscaped(), badge);
	if (!m.extra.isEmpty()) {
		line += QString(" <span style=\"color:#f0b43c\">%1</span>").arg(m.extra.toHtmlEscaped());
	}
	return line + (t.isEmpty() ? "" : "&nbsp; " + t) + "</div>";
}

void RwndChat::add(const ChatMessage &m)
{
	messages << m;
	const bool trim = messages.size() > 500;
	if (trim) {
		messages.remove(0, 100);
	}
	if (messages.size() == 1) {
		refresh();
	}
	if (!only.isEmpty() && only != m.service) {
		return;
	}
	const bool stay = following;
	const int was = view->verticalScrollBar()->value();
	if (trim) {
		redraw();
	} else {
		QTextCursor c(view->document());
		c.movePosition(QTextCursor::End);
		if (!view->document()->isEmpty()) {
			c.insertBlock();
		}
		c.insertHtml(html(m));
	}
	if (stay) {
		view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
	} else {
		view->verticalScrollBar()->setValue(was);
		latest->adjustSize();
		latest->move((view->width() - latest->width()) / 2, view->height() - latest->height() - 8);
		latest->show();
	}
}

void RwndChat::redraw()
{
	view->setStyleSheet(QString("font-size:%1px").arg(size));
	view->clear();
	QTextCursor c(view->document());
	c.beginEditBlock();
	for (const ChatMessage &m : messages) {
		if (only.isEmpty() || only == m.service) {
			if (!view->document()->isEmpty()) {
				c.insertBlock();
			}
			c.insertHtml(html(m));
		}
	}
	c.endEditBlock();
	view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
	refresh();
}

void RwndChat::sendNow()
{
	Service *s = find("twitch");
	if (s && s->client && s->client->canSend() && !entry->text().trimmed().isEmpty()) {
		s->client->send(entry->text());
		entry->clear();
	}
}

void RwndChat::fillMenu(QMenu *menu)
{
	menu->addAction(tr("Set up chat"), this, &RwndChat::setup);
	menu->addSeparator();
	const QHash<QString, QString> url{{"twitch", "https://www.twitch.tv/popout/%1/chat"},
					  {"youtube", "https://studio.youtube.com/live_chat?is_popout=1"},
					  {"kick", "https://kick.com/popout/%1/chat"}};
	for (const Service &s : services) {
		if (s.channel.isEmpty()) {
			continue;
		}
		QString u = url[s.id];
		if (u.contains("%1")) {
			u = u.arg(QString::fromUtf8(QUrl::toPercentEncoding(s.channel.section('/', -1))));
		}
		const QString title = tr("%1 chat").arg(s.name);
		menu->addAction(tr("Open %1’s own chat").arg(s.name), this, [this, title, u] { emit popOut(title, u); });
	}
	menu->addSeparator();
	auto t = menu->addAction(tr("Show times"), this, [this](bool on) {
		times = on;
		config_set_bool(App()->GetUserConfig(), section, "Times", on);
		redraw();
	});
	t->setCheckable(true);
	t->setChecked(times);
	auto resize = [this](int by) {
		size = std::clamp(size + by, 9, 32);
		config_set_int(App()->GetUserConfig(), section, "Size", size);
		redraw();
	};
	menu->addAction(tr("Larger text"), this, [resize] { resize(1); });
	menu->addAction(tr("Smaller text"), this, [resize] { resize(-1); });
	menu->addSeparator();
	menu->addAction(tr("Clear messages"), this, [this] {
		messages.clear();
		redraw();
	});
}

void RwndChat::setup()
{
	QDialog d(window());
	d.setWindowTitle(tr("Set up chat"));
	d.setMinimumWidth(460);
	auto column = new QVBoxLayout(&d);
	column->setSpacing(10);
	auto words = new QLabel(tr("Add any of your channels. Reading chat doesn’t need you to sign in."), &d);
	words->setWordWrap(true);
	column->addWidget(words);
	auto fields = new QFormLayout();
	fields->setVerticalSpacing(8);
	const QHash<QString, QString> hint{{"twitch", tr("Channel name")},
					   {"youtube", tr("@handle, channel link or stream link")},
					   {"kick", tr("Channel name")}};
	QHash<QString, QLineEdit *> edits;
	for (const Service &s : services) {
		auto e = new QLineEdit(s.channel, &d);
		e->setPlaceholderText(hint[s.id]);
		fields->addRow(s.name, e);
		edits[s.id] = e;
	}
	column->addLayout(fields);

	auto box = new QGroupBox(tr("Send messages to Twitch"), &d);
	auto inner = new QVBoxLayout(box);
	auto say = new QLabel(box);
	say->setWordWrap(true);
	say->setOpenExternalLinks(true);
	say->setTextInteractionFlags(Qt::TextBrowserInteraction);
	auto client = new QLineEdit(get("twitch_client"), box);
	client->setPlaceholderText(tr("Client ID"));
	auto buttons = new QHBoxLayout();
	auto signIn = new QPushButton(tr("Sign in"), box);
	auto signOut = new QPushButton(tr("Sign out"), box);
	buttons->addWidget(client, 1);
	buttons->addWidget(signIn);
	buttons->addWidget(signOut, 0, Qt::AlignLeft);
	inner->addWidget(say);
	inner->addLayout(buttons);
	column->addWidget(box);

	auto state = [=] {
		const QString login = get("twitch_login");
		const bool in = !login.isEmpty() && !(get("twitch_token") + get("twitch_refresh")).isEmpty();
		say->setText(in ? tr("Signed in as %1.").arg(login.toHtmlEscaped())
				: tr("Twitch asks each app for its own ID. Make a free one at "
				     "<a href=\"https://dev.twitch.tv/console/apps\">dev.twitch.tv</a>: choose "
				     "<b>Register Your Application</b>, set the redirect to <b>http://localhost</b> and the "
				     "client type to <b>Public</b>, then paste its Client ID here."));
		client->setVisible(!in);
		signIn->setVisible(!in);
		signOut->setVisible(in);
	};
	state();
	QPointer<TwitchSignIn> job;
	connect(signIn, &QPushButton::clicked, &d, [&, say, signIn, client, state] {
		const QString id = client->text().trimmed();
		if (id.isEmpty()) {
			client->setFocus();
			return;
		}
		put("twitch_client", id);
		signIn->setEnabled(false);
		delete job;
		job = new TwitchSignIn(id, &d);
		connect(job, &TwitchSignIn::code, &d, [say](const QString &code, const QString &url) {
			QGuiApplication::clipboard()->setText(code);
			const QUrl u(url);
			if (u.scheme() == "https") {
				QDesktopServices::openUrl(u);
			}
			say->setText(tr("Enter this code on the Twitch page that just opened: <b>%1</b><br>It’s copied for you. "
					"If the page didn’t open, go to <a href=\"%2\">twitch.tv/activate</a>.")
					     .arg(code.toHtmlEscaped(), url.toHtmlEscaped()));
		});
		connect(job, &TwitchSignIn::failed, &d, [say, signIn](const QString &why) {
			say->setText(why.toHtmlEscaped());
			signIn->setEnabled(true);
		});
		connect(job, &TwitchSignIn::done, &d,
			[this, signIn, state, edits](const QString &login, const QString &token, const QString &refreshCode) {
				put("twitch_login", login);
				put("twitch_token", token);
				put("twitch_refresh", refreshCode);
				signIn->setEnabled(true);
				if (edits["twitch"]->text().trimmed().isEmpty()) {
					edits["twitch"]->setText(login);
				}
				state();
				find("twitch")->channel.clear();
			});
		job->start();
	});
	connect(signOut, &QPushButton::clicked, &d, [this, state] {
		for (const char *k : {"twitch_login", "twitch_token", "twitch_refresh"}) {
			put(k, "");
		}
		find("twitch")->channel.clear();
		state();
	});

	auto ends = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save, &d);
	connect(ends, &QDialogButtonBox::accepted, &d, &QDialog::accept);
	connect(ends, &QDialogButtonBox::rejected, &d, &QDialog::reject);
	column->addWidget(ends);
	const bool saved = d.exec() == QDialog::Accepted;
	delete job;
	if (saved) {
		for (const Service &s : services) {
			put(s.id.toUtf8().constData(), edits[s.id]->text().trimmed());
		}
	}
	start();
}

#include "RwndChat.moc"
