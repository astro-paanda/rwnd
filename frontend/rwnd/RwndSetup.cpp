#include "RwndSetup.hpp"
#include "RwndClean.hpp"
#include "RwndCleanDialog.hpp"
#include "RwndSession.hpp"
#include "RwndSound.hpp"
#include "RwndUi.hpp"

#include <widgets/OBSBasic.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include "moc_RwndSetup.cpp"

static QLabel *soft(const QString &text, QWidget *parent)
{
	auto l = new QLabel(text, parent);
	l->setObjectName("rwndSoft");
	l->setWordWrap(true);
	return l;
}

static QFormLayout *rwndForm()
{
	auto f = new QFormLayout();
	f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	f->setHorizontalSpacing(14);
	return f;
}

static QLabel *heading(const QString &text, QWidget *parent)
{
	auto l = new QLabel(text, parent);
	l->setObjectName("rwndHeading");
	return l;
}

RwndSetup::RwndSetup(OBSBasic *main_, Page first) : QDialog(main_), main(main_)
{
	setWindowTitle(tr("Setup"));
	setObjectName("rwndSetup");
	resize(860, 640);
	auto column = new QVBoxLayout(this);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(0);
	auto row = new QHBoxLayout();
	row->setSpacing(0);
	pages = new QListWidget(this);
	pages->setObjectName("rwndPages");
	pages->setFixedWidth(190);
	pages->setIconSize({18, 18});
	pages->setAccessibleName(tr("Pages"));
	stack = new QStackedWidget(this);
	row->addWidget(pages);
	row->addWidget(stack, 1);
	column->addLayout(row, 1);
	automatic();
	live();
	sound();
	files();
	connect(pages, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
	pages->setCurrentRow(int(first));

	auto ends = new QHBoxLayout();
	ends->setContentsMargins(16, 10, 16, 14);
	auto keys = new QPushButton(tr("All settings and hotkeys"), this);
	keys->setAutoDefault(false);
	connect(keys, &QPushButton::clicked, this, [this] {
		accept();
		main->on_action_Settings_triggered();
	});
	auto done = new QPushButton(tr("Done"), this);
	done->setObjectName("rwndPrimary");
	done->setDefault(true);
	connect(done, &QPushButton::clicked, this, &QDialog::accept);
	ends->addWidget(keys);
	ends->addStretch(1);
	ends->addWidget(done);
	column->addLayout(ends);
	connect(this, &QDialog::finished, this, [this] {
		savePlaces();
		config_save_safe(main->Config(), "tmp", nullptr);
		main->SaveProject();
		main->RwndCleanChanged();
	});
}

QVBoxLayout *RwndSetup::page(const QString &name, const QString &words)
{
	static const char *icons[] = {"loop", "cast", "vol", "clips"};
	auto item = new QListWidgetItem(rwnd::icon(icons[stack->count() % 4]), name, pages);
	item->setSizeHint({0, 40});
	auto scroll = new QScrollArea(stack);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	auto w = new QWidget;
	auto l = new QVBoxLayout(w);
	l->setContentsMargins(24, 20, 24, 16);
	l->setSpacing(12);
	auto title = new QLabel(name, w);
	title->setObjectName("rwndTitle");
	l->addWidget(title);
	if (!words.isEmpty()) {
		l->addWidget(soft(words, w));
	}
	scroll->setWidget(w);
	stack->addWidget(scroll);
	return l;
}

void RwndSetup::tick(QVBoxLayout *to, const char *section, const char *name, const QString &text, const QString &more)
{
	auto b = new QCheckBox(text, to->parentWidget());
	b->setChecked(config_get_bool(main->Config(), section, name));
	connect(b, &QCheckBox::toggled, this, [this, section, name](bool on) { config_set_bool(main->Config(), section, name, on); });
	auto both = new QVBoxLayout();
	both->setSpacing(2);
	both->addWidget(b);
	if (!more.isEmpty()) {
		auto l = soft(more, to->parentWidget());
		l->setContentsMargins(26, 0, 0, 0);
		both->addWidget(l);
	}
	to->addLayout(both);
}

static void scenes(QComboBox *box, const QString &none, const char *uuid)
{
	box->addItem(none, QString());
	obs_enum_scenes(
		[](void *p, obs_source_t *s) {
			static_cast<QComboBox *>(p)->addItem(QT_UTF8(obs_source_get_name(s)), QT_UTF8(obs_source_get_uuid(s)));
			return true;
		},
		box);
	box->setCurrentIndex(std::max(0, box->findData(QT_UTF8(uuid ? uuid : ""))));
}

void RwndSetup::restart(const QString &what)
{
	if (main->ReplayBufferActive()) {
		main->RwndMessage(what);
	}
}

/* ---------- what happens by itself ---------- */

void RwndSetup::automatic()
{
	config_t *c = main->Config();
	QVBoxLayout *l = page(tr("Automatic"), {});
	QWidget *w = l->parentWidget();

	l->addWidget(heading(tr("When a game opens"), w));
	tick(l, "RwndSession", "AutoStart", tr("Turn on Rewind"), tr("It turns off again when the game closes. A full-screen app counts as a game."));
	tick(l, "RwndSession", "AutoRecord", tr("Record the whole session too"));
	auto form = rwndForm();
	form->setVerticalSpacing(8);
	auto game = new QComboBox(w);
	scenes(game, tr("Stay on the scene I’m on"), config_get_string(c, "RwndSession", "GameScene"));
	connect(game, &QComboBox::currentIndexChanged, this, [c, game] {
		config_set_string(c, "RwndSession", "GameScene", QT_TO_UTF8(game->currentData().toString()));
	});
	form->addRow(tr("Scene"), game);

	auto keep = new QComboBox(w);
	for (const int m : {5, 10, 20, 30, 45, 60, 90, 120}) {
		keep->addItem(m < 60 ? tr("Last %1 minutes").arg(m) : m == 60 ? tr("Last hour") : tr("Last %1 hours").arg(m / 60.), m);
	}
	const int minutes = int(config_get_int(c, "RwndSession", "Minutes"));
	if (keep->findData(minutes) < 0) {
		keep->addItem(minutes == 1 ? tr("Last minute") : tr("Last %1 minutes").arg(minutes), minutes);
	}
	keep->setCurrentIndex(keep->findData(minutes));
	connect(keep, &QComboBox::currentIndexChanged, this, [this, c, keep] {
		config_set_int(c, "RwndSession", "Minutes", keep->currentData().toInt());
		restart(tr("The new length counts once Rewind is turned off and on."));
	});
	form->addRow(tr("Rewind keeps"), keep);

	const char *section = strcmp(config_get_string(c, "Output", "Mode"), "Advanced") ? "SimpleOutput" : "AdvOut";
	auto last = new QComboBox(w);
	for (const int s : {15, 30, 45, 60, 120}) {
		last->addItem(s < 60 ? tr("Last %1 seconds").arg(s) : s == 60 ? tr("Last minute") : tr("Last 2 minutes"), s);
	}
	const int now = int(config_get_int(c, section, "RecRBTime"));
	if (last->findData(now) < 0) {
		last->addItem(now % 60 ? tr("Last %1 seconds").arg(now) : tr("Last %1 minutes").arg(now / 60), now);
	}
	last->setCurrentIndex(last->findData(now));
	connect(last, &QComboBox::currentIndexChanged, this, [this, c, section, last] {
		config_set_int(c, section, "RecRBTime", last->currentData().toInt());
		main->RwndSaveLength();
	});
	form->addRow(tr("The Save button saves"), last);
	l->addLayout(form);
	l->addWidget(soft(tr("Rewind writes to the recording drive all the time while it is on, and only the newest part stays."), w));

	l->addSpacing(6);
	l->addWidget(heading(tr("While you play"), w));
	tick(l, "RwndSession", "Sounds", tr("Short sounds when something starts, saves or goes wrong"),
	     tr("They never end up in a video: while Desktop Audio is being recorded or streamed they stay silent. With each app on "
		"its own track, set up on the Sound page, you hear them all the time."));
	tick(l, "RwndSession", "Warn", tr("Warn me about a silent mic, an empty picture or a nearly full drive"));
	tick(l, "RwndSession", "Suggest", tr("Flag loud moments"), tr("Marks when you or your squad get much louder than usual."));
	auto away = new QComboBox(w);
	scenes(away, tr("Nothing changes"), config_get_string(c, "RwndSession", "AwayScene"));
	connect(away, &QComboBox::currentIndexChanged, this, [c, away] {
		const QString to = away->currentData().toString();
		config_set_string(c, "RwndSession", "AwayScene", QT_TO_UTF8(to));
		config_set_bool(c, "RwndSession", "TabOut", !to.isEmpty());
	});
	auto form2 = rwndForm();
	form2->addRow(tr("When I leave the game while live, show"), away);
	l->addLayout(form2);
	l->addWidget(soft(tr("With Clean recording on, the recording stays on the game."), w));

	l->addSpacing(6);
	l->addWidget(heading(tr("Afterwards"), w));
	tick(l, "RwndSession", "Folders", tr("Sort files into folders by game and date"));
	tick(l, "RwndSession", "WrapUp", tr("Offer to go through what I recorded"));
	auto to = new QHBoxLayout();
	auto where = new QPushButton(w);
	where->setAutoDefault(false);
	auto name = [c, where] {
		const QString f = QT_UTF8(config_get_string(c, "RwndSession", "SendTo"));
		where->setText(f.isEmpty() ? tr("Choose a folder") : QDir::toNativeSeparators(f));
	};
	name();
	connect(where, &QPushButton::clicked, this, [this, c, name] {
		const QString f = QFileDialog::getExistingDirectory(this, tr("Where should the files you keep go?"),
								    QT_UTF8(config_get_string(c, "RwndSession", "SendTo")));
		if (!f.isEmpty()) {
			config_set_string(c, "RwndSession", "SendTo", QT_TO_UTF8(f));
			name();
		}
	});
	to->addWidget(new QLabel(tr("Move what I keep to"), w));
	to->addWidget(where);
	to->addStretch(1);
	l->addLayout(to);

	const QString not_ = QT_UTF8(config_get_string(c, "RwndSession", "NotGames"));
	auto ignored = new QLineEdit(QString(not_).replace("|", ", "), w);
	ignored->setPlaceholderText(tr("Nothing yet"));
	connect(ignored, &QLineEdit::editingFinished, this, [c, ignored] {
		QStringList all;
		for (const QString &s : ignored->text().split(',')) {
			if (!s.trimmed().isEmpty()) {
				all << s.trimmed();
			}
		}
		config_set_string(c, "RwndSession", "NotGames", QT_TO_UTF8(all.join("|")));
	});
	auto form3 = rwndForm();
	form3->addRow(tr("Programs that aren’t games"), ignored);
	l->addLayout(form3);
	l->addStretch(1);
}

/* ---------- going live ---------- */

void RwndSetup::live()
{
	QVBoxLayout *l = page(tr("Go live"), tr("Everything here starts and stops together with your main stream. The extra places get the "
						"same picture and sound, so they cost upload speed and nothing else."));
	QWidget *w = l->parentWidget();
	auto first = new QHBoxLayout();
	const char *type = main->GetService() ? obs_service_get_type(main->GetService()) : "";
	OBSDataAutoRelease s = main->GetService() ? obs_service_get_settings(main->GetService()) : nullptr;
	const QString name = s && !strcmp(type, "rtmp_common") ? QT_UTF8(obs_data_get_string(s, "service")) : tr("a custom server");
	const bool ready = s && *obs_data_get_string(s, "key");
	first->addWidget(new QLabel(ready ? tr("Your main stream goes to %1.").arg(name) : tr("Your main stream isn’t set up yet."), w));
	auto change = new QPushButton(ready ? tr("Change") : tr("Set it up"), w);
	change->setAutoDefault(false);
	connect(change, &QPushButton::clicked, this, [this] {
		accept();
		main->on_action_Settings_triggered();
	});
	first->addWidget(change);
	first->addStretch(1);
	l->addLayout(first);
	l->addSpacing(4);
	l->addWidget(heading(tr("Also stream to"), w));
	places = new QVBoxLayout();
	places->setSpacing(10);
	l->addLayout(places);
	auto add = new QPushButton(rwnd::icon("plus"), tr("Add a place"), w);
	add->setAutoDefault(false);
	auto line = new QHBoxLayout();
	line->addWidget(add);
	line->addStretch(1);
	l->addLayout(line);
	upload = soft({}, w);
	l->addWidget(upload);
	l->addWidget(soft(tr("Your keys stay on this PC, in the profile’s folder. Anyone who has a key can stream to your channel, so never show "
			     "them on screen. Some sites limit streaming elsewhere at the same time, so check their rules."),
			  w));
	l->addStretch(1);
	list = main->rwndOutputs->all();
	connect(add, &QPushButton::clicked, this, [this] {
		RwndPlace p;
		for (const char *n : {"YouTube", "Twitch", "Kick"}) {
			if (std::none_of(list.begin(), list.end(), [n](const RwndPlace &x) { return x.name == n; })) {
				p.name = n;
				break;
			}
		}
		if (p.name.isEmpty()) {
			p.name = tr("Other");
		}
		p.server = RwndOutputs::serverFor(p.name);
		list.push_back(p);
		fillPlaces();
	});
	fillPlaces();
}

void RwndSetup::fillPlaces()
{
	while (QLayoutItem *i = places->takeAt(0)) {
		if (i->widget()) {
			i->widget()->hide();
			i->widget()->deleteLater();
		}
		delete i;
	}
	const bool busy = main->StreamingActive();
	for (size_t i = 0; i < list.size(); i++) {
		auto card = new QFrame(places->parentWidget());
		card->setObjectName("rwndCard");
		card->setEnabled(!busy);
		auto l = new QVBoxLayout(card);
		l->setContentsMargins(12, 10, 12, 12);
		l->setSpacing(8);
		auto top = new QHBoxLayout();
		auto on = new QCheckBox(card);
		on->setChecked(list[i].on);
		on->setAccessibleName(tr("Stream to %1").arg(list[i].name));
		auto name = new QComboBox(card);
		name->addItems({"Twitch", "YouTube", "Kick"});
		name->addItem(tr("Other"));
		name->setCurrentIndex(std::max(0, name->findText(list[i].name)));
		name->setMinimumWidth(130);
		auto tall = new QCheckBox(tr("Send the vertical version"), card);
		tall->setChecked(list[i].vertical);
		auto gone = new QToolButton(card);
		gone->setIcon(rwnd::icon("trash"));
		gone->setProperty("class", "rwnd-tool");
		gone->setFixedSize(30, 30);
		gone->setToolTip(tr("Remove %1").arg(list[i].name));
		gone->setAccessibleName(gone->toolTip());
		top->addWidget(on);
		top->addWidget(name);
		top->addWidget(tall);
		top->addStretch(1);
		top->addWidget(gone);
		l->addLayout(top);
		auto form = rwndForm();
		form->setVerticalSpacing(6);
		auto server = new QLineEdit(list[i].server, card);
		server->setPlaceholderText(list[i].name == "Kick" ? tr("Stream URL from Kick’s creator dashboard") : "rtmp://");
		auto key = new QLineEdit(list[i].key, card);
		key->setEchoMode(QLineEdit::Password);
		key->setPlaceholderText(tr("Paste it from %1").arg(list[i].name == tr("Other") ? tr("the site") : list[i].name));
		form->addRow(tr("Server"), server);
		form->addRow(tr("Stream key"), key);
		l->addLayout(form);
		places->addWidget(card);

		auto keep = [this, i](auto set) {
			set(list[i]);
			savePlaces();
		};
		connect(on, &QCheckBox::toggled, this, [keep](bool v) { keep([v](RwndPlace &p) { p.on = v; }); });
		connect(tall, &QCheckBox::toggled, this, [keep](bool v) { keep([v](RwndPlace &p) { p.vertical = v; }); });
		connect(server, &QLineEdit::textEdited, this, [this, i](const QString &v) { list[i].server = v.trimmed(); });
		connect(key, &QLineEdit::textEdited, this, [this, i](const QString &v) { list[i].key = v.trimmed(); });
		connect(name, &QComboBox::currentTextChanged, this, [this, i](const QString &v) {
			/* an address typed by hand stays */
			const bool own = !list[i].server.isEmpty() && list[i].server != RwndOutputs::serverFor(list[i].name);
			list[i].name = v;
			if (!own) {
				list[i].server = RwndOutputs::serverFor(v);
			}
			QMetaObject::invokeMethod(this, &RwndSetup::fillPlaces, Qt::QueuedConnection);
		});
		connect(gone, &QToolButton::clicked, this, [this, i] {
			list.erase(list.begin() + qsizetype(i));
			QMetaObject::invokeMethod(this, &RwndSetup::fillPlaces, Qt::QueuedConnection);
			savePlaces();
		});
	}
	savePlaces();
}

void RwndSetup::savePlaces()
{
	auto same = [](const RwndPlace &a, const RwndPlace &b) {
		return a.name == b.name && a.server == b.server && a.key == b.key && a.on == b.on && a.vertical == b.vertical;
	};
	const auto &was = main->rwndOutputs->all();
	if (was.size() != list.size() || !std::equal(was.begin(), was.end(), list.begin(), same)) {
		main->rwndOutputs->setPlaces(list);
	}
	const auto on = std::count_if(list.begin(), list.end(), [](const RwndPlace &p) { return p.on; });
	config_t *c = main->Config();
	int64_t kbps = 0;
	if (strcmp(config_get_string(c, "Output", "Mode"), "Advanced") != 0) {
		kbps = int64_t(config_get_uint(c, "SimpleOutput", "VBitrate"));
	} else {
		OBSDataAutoRelease e =
			obs_data_create_from_json_file_safe((main->GetCurrentProfile().path / "streamEncoder.json").u8string().c_str(), "bak");
		kbps = e ? obs_data_get_int(e, "bitrate") : 0;
	}
	upload->setVisible(on > 0 && kbps > 0);
	upload->setText(tr("With this you need about %1 Mbps of upload speed in all.")
				.arg(QLocale().toString(double(kbps + 160) * double(on + 1) * 1.2 / 1000, 'f', 0)));
}

/* ---------- sound ---------- */

static uint32_t firstFree(OBSBasic *main, uint32_t used)
{
	const uint32_t stream = main->rwndClean->streamTracks();
	for (int t = 0; t < MAX_AUDIO_MIXES; t++) {
		if (!((used | stream) & (1u << t))) {
			return 1u << t;
		}
	}
	return 1u << (MAX_AUDIO_MIXES - 1);
}

static uint32_t mixersOf(obs_source_t *s)
{
	OBSDataAutoRelease p = obs_source_get_private_settings(s);
	return obs_data_has_user_value(p, "rwnd_mixers") ? uint32_t(obs_data_get_int(p, "rwnd_mixers")) : obs_source_get_audio_mixers(s);
}

void RwndSetup::sound()
{
	QVBoxLayout *l = page(tr("Sound"), tr("Give each app its own volume and its own track, so you can turn down Discord without "
					      "touching the game."));
	QWidget *w = l->parentWidget();
	auto card = new QFrame(w);
	card->setObjectName("rwndCard");
	auto k = new QVBoxLayout(card);
	k->setContentsMargins(14, 12, 14, 14);
	k->addWidget(heading(tr("Set up for squad games"), card));
	k->addWidget(soft(tr("Puts the game, your mic, voice chat and music on tracks of their own, named for your editor. Desktop audio is muted, so "
			     "nothing is in there twice."),
			  card));
	auto go = new QPushButton(tr("Set it up"), card);
	go->setObjectName("rwndPrimary");
	go->setAutoDefault(false);
	go->setEnabled(!main->Active() && RwndSound::possible());
	if (main->Active()) {
		k->addWidget(soft(tr("Stop recording, streaming and Rewind first."), card));
	} else if (!RwndSound::possible()) {
		k->addWidget(soft(tr("This needs Windows 10 version 2004 or newer."), card));
	}
	connect(go, &QPushButton::clicked, this, &RwndSetup::squad);
	auto line = new QHBoxLayout();
	line->addWidget(go);
	line->addStretch(1);
	k->addLayout(line);
	l->addWidget(card);

	auto head = new QHBoxLayout();
	head->addWidget(heading(tr("Apps with sound"), w), 1);
	auto again = new QPushButton(tr("Look again"), w);
	again->setAutoDefault(false);
	connect(again, &QPushButton::clicked, this, &RwndSetup::fillSounds);
	head->addWidget(again);
	l->addLayout(head);
	sounds = new QVBoxLayout();
	sounds->setSpacing(6);
	l->addLayout(sounds);
	l->addWidget(soft(tr("Volumes are in the Audio panel of the main window. An app that hides in the tray is heard once its window opens."), w));
	auto more = new QPushButton(tr("Choose tracks and what viewers hear"), w);
	more->setAutoDefault(false);
	connect(more, &QPushButton::clicked, this, [this] {
		if (main->rwndClean->on()) {
			RwndCleanDialog(main).exec();
		} else {
			main->on_actionAdvAudioProperties_triggered();
		}
	});
	auto last = new QHBoxLayout();
	last->addWidget(more);
	last->addStretch(1);
	l->addLayout(last);
	l->addStretch(1);
	fillSounds();
}

void RwndSetup::fillSounds()
{
	while (QLayoutItem *i = sounds->takeAt(0)) {
		if (i->widget()) {
			i->widget()->hide();
			i->widget()->deleteLater();
		}
		delete i;
	}
	const auto apps = RwndSound::apps();
	for (const RwndSoundApp &a : apps) {
		auto b = new QCheckBox(a.name, sounds->parentWidget());
		b->setChecked(a.source);
		b->setToolTip(a.exe);
		b->setEnabled(RwndSound::possible());
		connect(b, &QCheckBox::toggled, this, [this, a](bool on) {
			if (on) {
				OBSSource s = RwndSound::add(a.exe, a.name);
				if (s) {
					uint32_t used = 0;
					obs_enum_sources(
						[](void *p, obs_source_t *x) {
							const uint32_t m = mixersOf(x) & 0x3f;
							if (obs_source_get_output_flags(x) & OBS_SOURCE_AUDIO && m != 0x3f) {
								*static_cast<uint32_t *>(p) |= m;
							}
							return true;
						},
						&used);
					obs_source_set_audio_mixers(s, main->rwndClean->streamTracks() | firstFree(main, used));
				}
			} else {
				for (const RwndSoundApp &x : RwndSound::apps()) {
					if (x.exe == a.exe && x.source) {
						RwndSound::remove(x.source);
					}
				}
			}
			QMetaObject::invokeMethod(this, &RwndSetup::fillSounds, Qt::QueuedConnection);
		});
		sounds->addWidget(b);
	}
	if (apps.empty()) {
		sounds->addWidget(soft(tr("No app is playing sound right now."), sounds->parentWidget()));
	}
}

/* track 1 is what viewers hear; everything else gets a track of its own */
void RwndSetup::squad()
{
	if (main->Active()) {
		return;
	}
	config_t *c = main->Config();
	rwndAdvanced(main);
	main->rwndClean->load();
	const uint32_t stream = main->rwndClean->streamTracks();
	uint32_t used = 0;
	QStringList done;
	auto put = [&](obs_source_t *s, const QString &name) {
		const uint32_t track = firstFree(main, used);
		used |= track;
		const RwndShow show = RwndClean::show(s);
		main->rwndClean->setShow(s, RwndShow::Both);
		obs_source_set_audio_mixers(s, stream | track);
		main->rwndClean->setShow(s, show);
		int t = 0;
		while (!(track & (1u << t))) {
			t++;
		}
		const std::string n = "Track" + std::to_string(t + 1);
		config_set_string(c, "AdvOut", (n + "Name").c_str(), QT_TO_UTF8(name));
		config_set_uint(c, "AdvOut", (n + "Bitrate").c_str(), 320);
		done << tr("%1 on track %2").arg(name).arg(t + 1);
	};
	/* the game's place is filled by whichever game is open */
	OBSSource game = RwndSound::add(RwndSound::gameExe, tr("Game sound"));
	if (game) {
		put(game, tr("Game"));
		const QString now = main->rwndSession->gameExe();
		if (!now.isEmpty()) {
			RwndSound::follow(now);
		}
	}
	/* a capture that also takes the game's sound would double it */
	obs_enum_sources(
		[](void *, obs_source_t *s) {
			const char *id = obs_source_get_unversioned_id(s);
			if (!strcmp(id, "game_capture") || !strcmp(id, "window_capture")) {
				OBSDataAutoRelease off = obs_data_create();
				obs_data_set_bool(off, "capture_audio", false);
				obs_source_update(s, off);
			}
			return true;
		},
		nullptr);
	for (const int i : {3, 4, 5, 6}) {
		OBSSourceAutoRelease mic = obs_get_output_source(i);
		if (mic) {
			put(mic, tr("Mic"));
			break;
		}
	}
	struct Known {
		const char *exe;
		QString name, track;
	};
	const Known voice{"Discord.exe", "Discord", tr("Voice chat")}, music{"Spotify.exe", "Spotify", tr("Music")};
	for (const Known &k : {voice, music}) {
		if (OBSSource s = RwndSound::add(k.exe, k.name)) {
			put(s, k.track);
		}
	}
	/* everything else shares one track, so it can't end up on top of the game or a voice */
	struct Rest {
		uint32_t stream, used, to;
		std::vector<OBSSource> all;
	} rest{stream, used, 0, {}};
	obs_enum_sources(
		[](void *p, obs_source_t *s) {
			auto r = static_cast<Rest *>(p);
			const char *id = obs_source_get_unversioned_id(s);
			const bool known = RwndSound::isApp(s) || !strcmp(id, "wasapi_output_capture") || !strcmp(id, "pulse_output_capture");
			bool mic = false;
			for (int i = 3; i <= 6 && !mic; i++) {
				OBSSourceAutoRelease m = obs_get_output_source(i);
				mic = m.Get() == s;
				if (mic) {
					break;
				}
			}
			if (obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO && !known && !mic && mixersOf(s) & r->used) {
				r->all.emplace_back(s);
			}
			return true;
		},
		&rest);
	if (!rest.all.empty()) {
		const uint32_t track = firstFree(main, used);
		used |= track;
		for (const OBSSource &s : rest.all) {
			const RwndShow show = RwndClean::show(s);
			const uint32_t heard = mixersOf(s) & stream;
			main->rwndClean->setShow(s, RwndShow::Both);
			obs_source_set_audio_mixers(s, heard | track);
			main->rwndClean->setShow(s, show);
		}
		for (int t = 0; t < MAX_AUDIO_MIXES; t++) {
			if (track & (1u << t)) {
				config_set_string(c, "AdvOut", ("Track" + std::to_string(t + 1) + "Name").c_str(), QT_TO_UTF8(tr("Other")));
				config_set_uint(c, "AdvOut", ("Track" + std::to_string(t + 1) + "Bitrate").c_str(), 320);
			}
		}
	}
	for (const int i : {1, 2}) {
		OBSSourceAutoRelease desktop = obs_get_output_source(i);
		if (desktop) {
			obs_source_set_muted(desktop, true);
		}
	}
	/* without a clean picture, track 1 is the finished mix, which is handy to have in the file too */
	config_set_int(c, "AdvOut", "RecTracks", used | (main->rwndClean->on() ? 0 : stream));
	if (!main->rwndClean->on()) {
		config_set_string(c, "AdvOut", "Track1Name", QT_TO_UTF8(tr("Everything")));
	}
	config_save_safe(c, "tmp", nullptr);
	main->ResetOutputs();
	main->SaveProject();
	fillSounds();
	main->rwndNotice->show(tr("Ready: %1. Desktop audio is muted.").arg(done.join(", ")));
	main->RwndMessage(tr("Squad sound is set up."));
}

/* ---------- more files ---------- */

void RwndSetup::files()
{
	config_t *c = main->Config();
	QVBoxLayout *l = page(tr("Extra files"), tr("These start, pause and stop together with your recording and are saved next to it. Each one has the first sound track of the recording."));
	QWidget *w = l->parentWidget();
	l->addWidget(heading(tr("A file of its own"), w));
	l->addWidget(soft(tr("Full size, without anything on top, so you can place your camera freely when you edit."), w));
	struct Add {
		RwndSetup *self;
		QVBoxLayout *to;
		bool cameras;
		int count;
	} add{this, l, true, 0};
	auto each = [](void *p, obs_source_t *s) {
		auto a = static_cast<Add *>(p);
		const QString id = QT_UTF8(obs_source_get_unversioned_id(s));
		const bool cam = id == "dshow_input" || id == "v4l2_input" || id == "av_capture_input";
		const bool other = RwndOutputs::ownFile(s) || id == "window_capture" || id == "game_capture" || id == "monitor_capture" ||
				   id == "ffmpeg_source" || id == "browser_source";
		if (a->cameras ? !cam : (cam || !other || a->count >= 12) || !(obs_source_get_output_flags(s) & OBS_SOURCE_VIDEO) ||
		    RwndSound::isApp(s)) {
			return true;
		}
		a->count++;
		auto b = new QCheckBox(QT_UTF8(obs_source_get_name(s)), a->to->parentWidget());
		b->setChecked(RwndOutputs::ownFile(s));
		connect(b, &QCheckBox::toggled, a->self, [uuid = std::string(obs_source_get_uuid(s))](bool on) {
			OBSSourceAutoRelease x = obs_get_source_by_uuid(uuid.c_str());
			if (x) {
				RwndOutputs::setOwnFile(x, on);
			}
		});
		a->to->addWidget(b);
		return true;
	};
	obs_enum_sources(each, &add);
	add.cameras = false;
	obs_enum_sources(each, &add);
	if (!add.count) {
		l->addWidget(soft(tr("Add a camera or capture to a scene first."), w));
	}

	l->addSpacing(8);
	l->addWidget(heading(tr("Vertical version"), w));
	l->addWidget(soft(tr("1080 × 1920, for Shorts, Reels and TikTok. Press Vertical under the preview to see it."), w));
	tick(l, "RwndTall", "Record", tr("Record a vertical version too"));
	auto form = rwndForm();
	form->setVerticalSpacing(8);
	auto style = new QComboBox(w);
	style->addItem(tr("Game fills the screen"), "fill");
	style->addItem(tr("Camera on top, game below"), "stack");
	style->addItem(tr("Whole game, black above and below"), "whole");
	style->setCurrentIndex(std::max(0, style->findData(QT_UTF8(config_get_string(c, "RwndTall", "Style")))));
	form->addRow(tr("Layout"), style);
	auto sources = [&](const char *name, const QString &none) {
		auto box = new QComboBox(w);
		box->addItem(none, QString());
		obs_enum_sources(
			[](void *p, obs_source_t *s) {
				if (obs_source_get_output_flags(s) & OBS_SOURCE_VIDEO) {
					static_cast<QComboBox *>(p)->addItem(QT_UTF8(obs_source_get_name(s)), QT_UTF8(obs_source_get_uuid(s)));
				}
				return true;
			},
			box);
		box->setCurrentIndex(std::max(0, box->findData(QT_UTF8(config_get_string(c, "RwndTall", name)))));
		connect(box, &QComboBox::currentIndexChanged, this, [this, c, box, name] {
			config_set_string(c, "RwndTall", name, QT_TO_UTF8(box->currentData().toString()));
			main->rwndOutputs->rebuildTall();
		});
		return box;
	};
	form->addRow(tr("Game"), sources("Game", tr("Find it for me")));
	auto camera = sources("Camera", tr("Find it for me"));
	form->addRow(tr("Camera"), camera);
	auto pan = new QSlider(Qt::Horizontal, w);
	pan->setRange(-100, 100);
	pan->setValue(int(config_get_int(c, "RwndTall", "Pan")));
	pan->setAccessibleName(tr("Which part of the game shows"));
	connect(pan, &QSlider::valueChanged, this, [this, c](int v) {
		config_set_int(c, "RwndTall", "Pan", std::abs(v) < 4 ? 0 : v);
		main->rwndOutputs->rebuildTall();
	});
	form->addRow(tr("Left or right"), pan);
	l->addLayout(form);
	auto fit = [form, camera, pan, style] {
		const QString s = style->currentData().toString();
		form->setRowVisible(camera, s == "stack");
		form->setRowVisible(pan, s != "whole");
	};
	fit();
	connect(style, &QComboBox::currentIndexChanged, this, [this, c, style, fit] {
		config_set_string(c, "RwndTall", "Style", QT_TO_UTF8(style->currentData().toString()));
		fit();
		main->rwndOutputs->rebuildTall();
	});

	l->addSpacing(8);
	l->addWidget(heading(tr("Clean recording"), w));
	l->addWidget(soft(tr("Leaves alerts, chat and sound effects out of the recording while viewers still get them."), w));
	auto clean = new QPushButton(tr("Open"), w);
	clean->setAutoDefault(false);
	connect(clean, &QPushButton::clicked, this, [this] { RwndCleanDialog(main).exec(); });
	auto line = new QHBoxLayout();
	line->addWidget(clean);
	line->addStretch(1);
	l->addLayout(line);
	l->addStretch(1);
}
