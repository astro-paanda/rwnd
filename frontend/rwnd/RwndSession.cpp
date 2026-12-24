#include "RwndSession.hpp"
#include "RwndClean.hpp"
#include "RwndMoments.hpp"
#include "RwndOutputs.hpp"
#include "RwndSound.hpp"
#include "RwndUi.hpp"

#include <widgets/OBSBasic.hpp>
#include <util/platform.h>

#include <QDate>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <Windows.h>
#include <mmsystem.h>
#endif

#include "moc_RwndSession.cpp"

/* ---------- the notice under the header ---------- */

RwndNotice::RwndNotice(QWidget *parent) : QFrame(parent)
{
	setObjectName("rwndNotice");
	auto row = new QHBoxLayout(this);
	row->setContentsMargins(12, 6, 6, 6);
	text = new QLabel(this);
	text->setWordWrap(true);
	button = new QPushButton(this);
	auto close = new QToolButton(this);
	close->setIcon(rwnd::icon("x", QColor(0xc9, 0xc9, 0xd1)));
	close->setProperty("class", "rwnd-tool");
	close->setFixedSize(28, 28);
	close->setToolTip(tr("Close"));
	close->setAccessibleName(tr("Close"));
	row->addWidget(text, 1);
	row->addWidget(button);
	row->addWidget(close);
	connect(close, &QToolButton::clicked, this, &QWidget::hide);
	connect(button, &QPushButton::clicked, this, [this] {
		hide();
		if (action) {
			action();
		}
	});
	fade.setSingleShot(true);
	connect(&fade, &QTimer::timeout, this, &QWidget::hide);
	hide();
}

void RwndNotice::show(const QString &message, const QString &label, std::function<void()> does, bool bad)
{
	setProperty("state", bad ? "bad" : "");
	style()->unpolish(this);
	style()->polish(this);
	text->style()->unpolish(text);
	text->style()->polish(text);
	text->setText(message);
	button->setText(label);
	button->setVisible(!label.isEmpty());
	action = std::move(does);
	fade.stop();
	QFrame::show();
}

void RwndNotice::hideAfter(int ms)
{
	fade.start(ms);
}

void rwndSaid(const QString &text, bool trouble)
{
	OBSBasic *main = OBSBasic::Get();
	if (trouble) {
		main->rwndNotice->show(text, {}, {}, true);
		main->rwndSession->play(1);
	} else {
		main->RwndMessage(text);
	}
}

/* ---------- which game is on screen ---------- */

#ifdef _WIN32
static QString nameOf(DWORD pid)
{
	HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	wchar_t path[1024];
	DWORD n = 1024;
	const bool ok = p && QueryFullProcessImageNameW(p, 0, path, &n);
	if (p) {
		CloseHandle(p);
	}
	return ok ? QString::fromWCharArray(path, int(n)).section('\\', -1) : QString();
}
#endif

RwndApp RwndSession::foreground()
{
	RwndApp a;
#ifdef RWND_TEST
	QFile f(qEnvironmentVariable("RWND_GAME", "/dev/null"));
	if (f.open(QIODevice::ReadOnly)) {
		const QStringList l = QString::fromUtf8(f.readAll()).trimmed().split('|');
		a.exe = l.value(0);
		a.title = l.value(1);
		a.full = l.value(2) == "1";
	}
#elif defined(_WIN32)
	/* only asks Windows what is in front: nothing is read from the game itself */
	HWND w = GetForegroundWindow();
	DWORD pid = 0;
	if (!w || !GetWindowThreadProcessId(w, &pid)) {
		return a;
	}
	a.pid = pid;
	a.exe = nameOf(pid);
	wchar_t title[256];
	a.title = QString::fromWCharArray(title, GetWindowTextW(w, title, 256)).trimmed();
	RECT r = {};
	MONITORINFO m = {sizeof(m)};
	HMONITOR on = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
	const LONG style = GetWindowLongW(w, GWL_STYLE);
	a.full = GetWindowRect(w, &r) && GetMonitorInfoW(on, &m) && r.left <= m.rcMonitor.left && r.top <= m.rcMonitor.top &&
		 r.right >= m.rcMonitor.right && r.bottom >= m.rcMonitor.bottom && !(style & WS_CAPTION && style & WS_THICKFRAME);
#endif
	return a;
}

bool RwndSession::alive(const RwndApp &app)
{
#ifdef RWND_TEST
	return foreground().exe == app.exe || !qEnvironmentVariableIsSet("RWND_GAME") ||
	       QFile::exists(qEnvironmentVariable("RWND_GAME") + ".alive");
#elif defined(_WIN32)
	HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, DWORD(app.pid));
	const bool yes = p && WaitForSingleObject(p, 0) == WAIT_TIMEOUT;
	if (p) {
		CloseHandle(p);
	}
	return yes;
#else
	(void)app;
	return false;
#endif
}

static bool neverGame(const QString &exe, const QString &also)
{
	static const QStringList known{
		"explorer.exe", "rwnd.exe", "obs64.exe", "chrome.exe", "msedge.exe", "firefox.exe", "brave.exe", "opera.exe",
		"vlc.exe", "mpc-hc64.exe", "mpv.exe", "discord.exe", "spotify.exe", "adobe premiere pro.exe", "afterfx.exe",
		"photoshop.exe", "powerpnt.exe", "applicationframehost.exe", "searchhost.exe", "startmenuexperiencehost.exe",
		"shellexperiencehost.exe", "lockapp.exe", "steam.exe", "steamwebhelper.exe", "epicgameslauncher.exe",
		"battle.net.exe", "eadesktop.exe", "nvidia app.exe", "snippingtool.exe", "wallpaper32.exe", "wallpaper64.exe",
		"zoom.exe", "ms-teams.exe", "code.exe", "windowsterminal.exe", "claude.exe", "video.ui.exe", "netflix.exe",
		"logonui.exe", "mstsc.exe", "wmplayer.exe", "microsoft.media.player.exe", "potplayermini64.exe", "kodi.exe",
		"plex.exe", "resolve.exe", "streamlabs obs.exe", "medal.exe", "parsecd.exe", "moonlight.exe", "vmconnect.exe"};
	/* a screen saver is a full-screen program too */
	return exe.isEmpty() || exe.endsWith(".scr", Qt::CaseInsensitive) || known.contains(exe.toLower()) ||
	       also.split('|').contains(exe, Qt::CaseInsensitive);
}

/* "Call of Duty®" and "Battlefield™ 6: Redsec" have to work as folder names */
static QString tidy(QString s)
{
	s.remove(QRegularExpression("[\\x{2122}\\x{00AE}\\x{00A9}\\x{200B}]"));
	s.replace(QRegularExpression("[\\\\/:*?\"<>|\\x00-\\x1f]"), " ");
	s = s.simplified().left(60);
	while (s.endsWith('.') || s.endsWith(' ')) {
		s.chop(1);
	}
	return s;
}

std::string rwndFolder(const char *base)
{
	OBSBasic *main = OBSBasic::Get();
	const QString name = main->rwndSession ? tidy(main->rwndSession->currentGame()) : QString();
	if (!main->rwndSession || !main->rwndSession->set("Folders") || name.isEmpty()) {
		return base;
	}
	const QString path = QDir::fromNativeSeparators(QString::fromUtf8(base)) + "/" + name + "/" +
			     QDate::currentDate().toString("yyyy-MM-dd");
	/* a folder that can't be made must not cost a recording */
	return QDir().mkpath(path) ? path.toStdString() : std::string(base);
}

RwndSession::Ear::~Ear()
{
	obs_volmeter_destroy(meter);
}

RwndSession::RwndSession(OBSBasic *main_) : QObject(main_), main(main_)
{
	connect(&look, &QTimer::timeout, this, &RwndSession::watchGame);
	connect(&hear, &QTimer::timeout, this, &RwndSession::listen);
	/* an output says it stopped a moment before it counts as stopped */
	ended.setSingleShot(true);
	connect(&ended, &QTimer::timeout, this, &RwndSession::maybeWrapUp);

	connect(main, &OBSBasic::RecordingStarted, this, [this] {
		take = {};
		take.path = QDir::cleanPath(QString::fromStdString(main->outputHandler->lastRecordingPath));
		take.from = RwndRewind::now();
		if (!since) {
			since = take.from;
		}
		play(0);
	});
	connect(main, &OBSBasic::ReplayBufStopping, this, [this] { emit changed(); });
	connect(main, &OBSBasic::RecordingPaused, this, [this] { take.pausedAt = RwndRewind::now(); });
	connect(main, &OBSBasic::RecordingUnpaused, this, [this] {
		if (take.pausedAt) {
			take.pauses.emplace_back(take.pausedAt, RwndRewind::now());
			take.pausedAt = 0;
		}
	});
	connect(main, &OBSBasic::RecordingStopped, this, [this] {
		if (!take.path.isEmpty()) {
			addFile(take.path);
			/* the extra files have to be whole first, or the editor is told they are empty */
			const int64_t end = RwndRewind::now();
			auto wait = new QTimer(this);
			connect(wait, &QTimer::timeout, this, [this, wait, t = take, m = marks, end, n = 0]() mutable {
				if (main && main->rwndOutputs->closingFiles() && ++n < 260) {
					return;
				}
				wait->deleteLater();
				if (main) {
					writeMarkers(t, m, end);
				}
			});
			wait->start(250);
			take = {};
		}
		startedRecording = false;
		play(0);
		ended.start(800);
	}, Qt::QueuedConnection);
	connect(main, &OBSBasic::ReplayBufStarted, this, [this] {
		if (!since) {
			since = RwndRewind::now();
		}
		emit changed();
	});
	connect(main, &OBSBasic::ReplayBufStopped, this, [this] {
		startedRewind = false;
		emit changed();
		ended.start(800);
	}, Qt::QueuedConnection);
	connect(main, &OBSBasic::StreamingStopped, this, [this] { ended.start(800); }, Qt::QueuedConnection);
}

RwndSession::~RwndSession()
{
	shutdown();
}

void RwndSession::shutdown()
{
	look.stop();
	hear.stop();
	ended.stop();
	ears.clear();
	if (main) {
		disconnect(main, nullptr, this, nullptr);
	}
	main = nullptr;
}

bool RwndSession::set(const char *name) const
{
	return main && main->Config() && config_get_bool(main->Config(), "RwndSession", name);
}

void RwndSession::start()
{
	look.start(250);
	hear.start(100);
}

void RwndSession::watchGame()
{
	const RwndApp front = foreground();
	guard(front);
	if (game.exe.isEmpty()) {
		const QString ignored = QT_UTF8(config_get_string(main->Config(), "RwndSession", "NotGames"));
		if (front.full && !neverGame(front.exe, ignored)) {
			seen = front.exe == candidate.exe ? seen + 1 : 1;
			candidate = front;
			/* a splash screen or a video doesn't last three seconds in front */
			if (seen >= 12) {
				seen = 0;
				game = front;
				if (game.title.isEmpty()) {
					game.title = game.exe.section('.', 0, -2);
				}
				opened();
			}
		} else {
			seen = 0;
		}
		return;
	}
	if (alive(game)) {
		gone = 0;
	} else if (++gone >= 20) {
		gone = 0;
		closed();
	}
}

void RwndSession::opened()
{
	blog(LOG_INFO, "[Rwnd] Game: %s (%s)", QT_TO_UTF8(game.title), QT_TO_UTF8(game.exe));
	RwndSound::follow(game.exe);
	emit changed();
	if (!set("AutoStart")) {
		return;
	}
	const std::string scene = config_get_string(main->Config(), "RwndSession", "GameScene");
	OBSSourceAutoRelease s = scene.empty() ? nullptr : obs_get_source_by_uuid(scene.c_str());
	if (s) {
		main->SetCurrentScene(s.Get());
	}
	bool any = false;
	obs_enum_sources(
		[](void *p, obs_source_t *x) {
			*static_cast<bool *>(p) |= (obs_source_get_output_flags(x) & OBS_SOURCE_VIDEO) != 0;
			return true;
		},
		&any);
	if (!any) {
		/* starting now would only open a question box in front of the game */
		main->rwndNotice->show(tr("%1 is open, but there is nothing to record yet. Add a source first.").arg(game.title), tr("Add source"),
				       [this] { main->ui->actionAddSource->trigger(); }, true);
		return;
	}
	QString what;
	if (!main->ReplayBufferActive() && main->outputHandler->replayBuffer) {
		main->StartReplayBuffer();
		startedRewind = true;
		what = tr("Rewind is on.");
	}
	if (set("AutoRecord") && !main->RecordingActive()) {
		main->StartRecording();
		startedRecording = true;
		what = tr("Recording.");
	}
	play(0);
	if (!what.isEmpty()) {
		const QString exe = game.exe;
		main->rwndNotice->show(tr("%1 is open. %2").arg(game.title, what), tr("Not a game"), [this, exe] {
			config_t *c = main->Config();
			const QString list = QT_UTF8(config_get_string(c, "RwndSession", "NotGames"));
			config_set_string(c, "RwndSession", "NotGames", QT_TO_UTF8(QString(list.isEmpty() ? exe : list + "|" + exe)));
			config_save_safe(c, "tmp", nullptr);
			closed();
		});
		main->rwndNotice->hideAfter(12000);
	}
}

void RwndSession::closed()
{
	blog(LOG_INFO, "[Rwnd] Game closed: %s", QT_TO_UTF8(game.title));
	/* only what the game started: a stream or a recording begun by hand goes on */
	if (startedRecording && main->RecordingActive()) {
		main->StopRecording();
	}
	if (startedRewind && main->ReplayBufferActive()) {
		main->StopReplayBuffer();
	}
	game = {};
	emit changed();
}

/* viewers see another scene while something other than the game is in front */
void RwndSession::guard(const RwndApp &front)
{
	const bool on = set("TabOut") && !game.exe.isEmpty() && main->StreamingActive() && !main->IsPreviewProgramMode();
	const bool inGame = front.exe == game.exe || front.exe.isEmpty() || !front.exe.compare("rwnd.exe", Qt::CaseInsensitive);
	if (!beforeAway.empty()) {
		back = inGame || !on ? back + 1 : 0;
		if (back >= 3) {
			OBSSourceAutoRelease s = obs_get_source_by_uuid(beforeAway.c_str());
			beforeAway.clear();
			back = 0;
			if (s) {
				main->SetCurrentScene(s.Get(), true);
			}
			main->rwndClean->hold({});
		}
		return;
	}
	if (!on || inGame) {
		return;
	}
	const std::string to = config_get_string(main->Config(), "RwndSession", "AwayScene");
	OBSSourceAutoRelease there = to.empty() ? nullptr : obs_get_source_by_uuid(to.c_str());
	const OBSSource now = obs_scene_get_source(main->GetCurrentScene());
	if (!there || !now || there.Get() == now.Get()) {
		return;
	}
	beforeAway = obs_source_get_uuid(now);
	/* the recording stays where it was */
	main->rwndClean->hold(beforeAway);
	main->SetCurrentScene(there.Get(), true);
	main->RwndMessage(tr("You left the game, so viewers see “%1”.").arg(QT_UTF8(obs_source_get_name(there))));
}

/* ---------- listening: marks, suggestions and a silent mic ---------- */

static bool isMic(obs_source_t *s)
{
	const char *id = obs_source_get_unversioned_id(s);
	return !strcmp(id, "wasapi_input_capture") || !strcmp(id, "pulse_input_capture");
}

static bool isVoice(obs_source_t *s)
{
	if (isMic(s)) {
		return true;
	}
	OBSDataAutoRelease p = obs_source_get_private_settings(s);
	OBSDataAutoRelease c = obs_source_get_settings(s);
	const QString w = QString::fromUtf8(obs_data_get_string(c, "window")) + QString::fromUtf8(obs_source_get_name(s));
	static const QRegularExpression talk("discord|teamspeak|ts3client|mumble|skype|steamwebhelper", QRegularExpression::CaseInsensitiveOption);
	return obs_data_get_bool(p, "rwnd_voice") || w.contains(talk);
}

void RwndSession::openEars()
{
	std::vector<OBSSource> want;
	obs_enum_sources(
		[](void *p, obs_source_t *s) {
			if (obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO && obs_source_active(s)) {
				static_cast<std::vector<OBSSource> *>(p)->emplace_back(s);
			}
			return true;
		},
		&want);
	ears.erase(std::remove_if(ears.begin(), ears.end(),
				  [&](const auto &e) { return std::find(want.begin(), want.end(), e->source) == want.end(); }),
		   ears.end());
	for (const OBSSource &s : want) {
		if (std::any_of(ears.begin(), ears.end(), [&](const auto &e) { return e->source == s; })) {
			continue;
		}
		auto e = std::make_unique<Ear>();
		e->source = s;
		e->mic = isMic(s);
		e->since = RwndRewind::now();
		e->voice = isVoice(s);
		e->meter = obs_volmeter_create(OBS_FADER_LOG);
		obs_volmeter_add_callback(
			e->meter,
			[](void *p, const float *, const float peak[], const float[]) {
				auto ear = static_cast<Ear *>(p);
				float most = -100;
				for (int i = 0; i < MAX_AUDIO_CHANNELS; i++) {
					if (std::isfinite(peak[i])) {
						most = std::max(most, peak[i]);
					}
				}
				float was = ear->peak;
				while (most > was && !ear->peak.compare_exchange_weak(was, most)) {
				}
			},
			e.get());
		obs_volmeter_attach_source(e->meter, s);
		ears.push_back(std::move(e));
	}
}

void RwndSession::listen()
{
	const bool rewind = RwndRewind::current(), busy = rewind || main->RecordingActive() || main->StreamingActive();
	if (!busy) {
		ears.clear();
		levels.clear();
		quietSince = 0;
		saidQuiet = saidDisk = saidBlack = false;
		return;
	}
	static int turn = 0;
	if (turn++ % 20 == 0) {
		openEars();
		warn();
	}
	float level = -100, all = -100;
	for (auto &e : ears) {
		const float p = e->peak.exchange(-100.f);
		e->heard |= p > -55;
		all = std::max(all, p);
		if (e->voice) {
			level = std::max(level, p);
		}
	}
	const int64_t now = RwndRewind::now();
	levels.emplace_back(now, all);
	while (!levels.empty() && now - levels.front().first > 3700LL * 1000000) {
		levels.pop_front();
	}
	if (level > -50) {
		usual += (level - usual) * 0.004f;
	}
	/* well above how everyone usually talks, for most of a second */
	loud = loud << 1 | (level > std::max(usual + 9, -24.f));
	if (set("Suggest") && qPopulationCount(loud & 0x3ffu) >= 6 && now - lastLoud > 20 * 1000000LL && levels.size() > 100) {
		lastLoud = now;
		marks.push_back({now - 1000000, true});
	}
	const int64_t oldest = rewind ? RwndRewind::current()->range().first : now;
	const int64_t floor = take.from ? std::min(oldest, take.from) : oldest;
	marks.erase(std::remove_if(marks.begin(), marks.end(), [&](const RwndMark &m) { return m.at < floor - 5000000; }), marks.end());
}

std::vector<std::pair<int64_t, float>> RwndSession::loudness(int64_t from, int64_t to) const
{
	std::vector<std::pair<int64_t, float>> r;
	for (const auto &l : levels) {
		if (l.first >= from && l.first <= to) {
			r.push_back(l);
		}
	}
	return r;
}

/* the mistakes that cost a whole session */
void RwndSession::warn()
{
	if (!set("Warn") || main->rwndNotice->isVisible()) {
		return;
	}
	const int64_t now = RwndRewind::now();
	if (!quietSince) {
		quietSince = now;
	}
	for (auto &e : ears) {
		if (e->mic && !e->heard && !saidQuiet && now - std::max(quietSince, e->since) > 25 * 1000000LL) {
			saidQuiet = true;
			const bool muted = obs_source_muted(e->source);
			const std::string uuid = obs_source_get_uuid(e->source);
			main->rwndNotice->show(muted ? tr("“%1” is muted.").arg(QT_UTF8(obs_source_get_name(e->source)))
						     : tr("“%1” has been silent since you started.").arg(QT_UTF8(obs_source_get_name(e->source))),
					       muted ? tr("Unmute") : QString(), [uuid] {
						       OBSSourceAutoRelease s = obs_get_source_by_uuid(uuid.c_str());
						       if (s) {
							       obs_source_set_muted(s, false);
						       }
					       }, true);
			play(1);
			return;
		}
	}
	const char *folder = main->GetCurrentOutputPath();
	const uint64_t left = folder ? os_get_free_disk_space(folder) : 0;
	if (left && left < (uint64_t(15) << 30) && !saidDisk) {
		saidDisk = true;
		main->rwndNotice->show(tr("Only %1 left on the recording drive.")
					       .arg(QLocale().formattedDataSize(qint64(left), 0, QLocale::DataSizeTraditionalFormat)),
				       {}, {}, true);
		play(1);
		return;
	}
	if (!game.exe.isEmpty() && !saidBlack && now - quietSince > 15 * 1000000LL) {
		struct Look {
			bool any = false, good = false;
		} l;
		obs_enum_sources(
			[](void *p, obs_source_t *s) {
				auto k = static_cast<Look *>(p);
				const QString id = QT_UTF8(obs_source_get_unversioned_id(s));
				if (obs_source_active(s) && (id == "game_capture" || id == "window_capture" || id == "monitor_capture")) {
					k->any = true;
					k->good |= obs_source_get_width(s) > 0;
				}
				return true;
			},
			&l);
		if (l.any && !l.good) {
			saidBlack = true;
			main->rwndNotice->show(tr("%1 isn’t being captured, so the picture is empty. Add a Display Capture "
						  "for this game.")
						       .arg(game.title),
					       tr("Add source"), [this] { main->ui->actionAddSource->trigger(); }, true);
			play(1);
		}
	}
}

void RwndSession::mark()
{
	if (!RwndRewind::current() && !main->RecordingActive()) {
		main->RwndMessage(tr("Turn on Rewind or start recording to mark a moment."));
		play(1);
		return;
	}
	marks.push_back({RwndRewind::now(), false});
	obs_frontend_recording_add_chapter("Moment");
	main->RwndMessage(tr("Marked."));
	play(2);
	emit changed();
}

/* ---------- sounds ---------- */

/* true when a sound from this PC would end up in the recording, the stream or Rewind */
bool RwndSession::recorded() const
{
	if (!main->RecordingActive() && !main->StreamingActive() && !main->ReplayBufferActive()) {
		return false;
	}
	bool yes = false;
	obs_enum_sources(
		[](void *p, obs_source_t *s) {
			const char *id = obs_source_get_unversioned_id(s);
			if ((!strcmp(id, "wasapi_output_capture") || !strcmp(id, "pulse_output_capture")) && obs_source_active(s) &&
			    !obs_source_muted(s) && obs_source_get_volume(s) > 0.f) {
				*static_cast<bool *>(p) = true;
			}
			return true;
		},
		&yes);
	return yes;
}

void RwndSession::play(int kind)
{
	/* never into a video: while all desktop sound is being captured, the message in the header has to do */
	if (!set("Sounds") || recorded()) {
		return;
	}
#ifdef _WIN32
	/* a small WAV per sound, made once and kept, because Windows plays it from memory */
	static std::vector<char> waves[3];
	std::vector<char> &w = waves[kind];
	if (w.empty()) {
		const double notes[3][2] = {{660, 990}, {330, 220}, {1320, 1320}};
		const int rate = 48000, each = kind == 2 ? 2400 : 4800, n = each * 2;
		std::vector<int16_t> pcm(n);
		for (int i = 0; i < n; i++) {
			const int k = i / each, j = i % each;
			const double fade = std::min({1.0, j / 240.0, (each - j) / 1200.0});
			pcm[i] = int16_t(std::sin(2 * 3.14159265 * notes[kind][k] * j / rate) * fade * 5200);
		}
		auto put = [&w](const void *d, size_t s) { w.insert(w.end(), (const char *)d, (const char *)d + s); };
		auto u32 = [&](uint32_t v) { put(&v, 4); };
		auto u16 = [&](uint16_t v) { put(&v, 2); };
		put("RIFF", 4), u32(uint32_t(36 + n * 2)), put("WAVEfmt ", 8), u32(16), u16(1), u16(1), u32(rate), u32(rate * 2), u16(2),
			u16(16), put("data", 4), u32(uint32_t(n * 2)), put(pcm.data(), size_t(n) * 2);
	}
	PlaySoundA(w.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
#else
	blog(LOG_INFO, "[Rwnd] sound %d", kind);
#endif
}

/* ---------- after ---------- */

void RwndSession::addFile(const QString &path)
{
	const QString p = QDir::cleanPath(path);
	if (!files.contains(p)) {
		files << p;
	}
}

void RwndSession::split(const QString &finished)
{
	addFile(finished);
	take.split = true;
	take.path = QDir::cleanPath(QString::fromStdString(main->outputHandler->lastRecordingPath));
}

void RwndSession::addExtra(const QString &path, int64_t from)
{
	take.extras.emplace_back(path, from);
}

void RwndSession::maybeWrapUp()
{
	if (!main || main->isClosing() || main->RecordingActive() || main->ReplayBufferActive() || main->StreamingActive()) {
		return;
	}
	const QStringList list = files;
	files.clear();
	since = 0;
	if (!list.isEmpty() && set("WrapUp")) {
		emit wrapUp(list);
	}
}

QString rwndFileUrl(const QString &path)
{
	QString p = QDir::fromNativeSeparators(path);
	while (p.startsWith('/')) {
		p.remove(0, 1);
	}
	return "file://localhost/" + QString::fromLatin1(QUrl::toPercentEncoding(p, "/:"));
}

void rwndFileMoved(const QString &from, const QString &to)
{
	const QFileInfo a(from), b(to);
	auto url = [](const QString &path) { return ("<pathurl>" + rwndFileUrl(path) + "</pathurl>").toUtf8(); };
	const QString own = a.completeBaseName() + " (Premiere).xml";
	for (const QFileInfo &sheet : a.dir().entryInfoList({"* (Premiere).xml"}, QDir::Files)) {
		QFile f(sheet.filePath());
		if (!f.open(QIODevice::ReadOnly)) {
			continue;
		}
		const QByteArray was = f.readAll();
		f.close();
		const bool mine = sheet.fileName() == own;
		if (mine && to.isEmpty()) {
			QFile::moveToTrash(sheet.filePath()); /* it described the video that is gone */
			continue;
		}
		QByteArray text = was;
		if (to.isEmpty()) {
			/* every video has a line of its own */
			QByteArrayList lines = text.split('\n');
			lines.removeIf([&](const QByteArray &l) { return l.contains(url(from)); });
			text = lines.join('\n');
		} else {
			text.replace(url(from), url(to));
			if (mine) {
				text.replace("<name>" + a.completeBaseName().toHtmlEscaped().toUtf8() + "</name>",
					     "<name>" + b.completeBaseName().toHtmlEscaped().toUtf8() + "</name>");
			}
		}
		const QString path = mine ? b.path() + "/" + b.completeBaseName() + " (Premiere).xml" : sheet.filePath();
		if (text == was && path == sheet.filePath()) {
			continue;
		}
		QFile out(path);
		if (out.open(QIODevice::WriteOnly) && out.write(text) == text.size() && path != sheet.filePath()) {
			out.close();
			QFile::remove(sheet.filePath());
		}
	}
}

/* Final Cut Pro 7 XML, which Premiere Pro opens: the recording with its extra files lined up, and the marks */
void RwndSession::writeMarkers(const RwndTake &take, const std::vector<RwndMark> &marks, int64_t end)
{
	std::vector<RwndMark> mine;
	for (const RwndMark &m : marks) {
		if (m.at >= take.from && m.at <= end) {
			mine.push_back(m);
		}
	}
	if ((mine.empty() && take.extras.empty()) || take.split || !QFileInfo::exists(take.path)) {
		return;
	}
	obs_video_info v = {};
	obs_get_video_info(&v);
	const double fps = v.fps_den ? double(v.fps_num) / v.fps_den : 60;
	const int base = int(std::lround(fps));
	auto frames = [&](int64_t at) {
		int64_t t = at - take.from;
		for (const auto &[a, b] : take.pauses) {
			if (at > a) {
				t -= std::min(at, b) - a;
			}
		}
		return std::max<int64_t>(0, int64_t(std::llround(double(t) * fps / 1e6)));
	};
	const QString rate = QString("<rate><timebase>%1</timebase><ntsc>%2</ntsc></rate>").arg(base).arg(v.fps_den == 1001 ? "TRUE" : "FALSE");
	auto lengthOf = [&](const QString &path) { return int64_t(std::llround(double(rwndLengthOf(path)) * fps / 1e6)); };
	const int64_t length = lengthOf(take.path);
	if (!length) {
		return;
	}
	const QSize size = main->rwndClean->on() ? main->rwndClean->size() : QSize(int(v.output_width), int(v.output_height));
	QString x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE xmeml>\n<xmeml version=\"4\">\n<sequence>\n";
	const QFileInfo f(take.path);
	x += "<name>" + f.completeBaseName().toHtmlEscaped() + "</name>\n<duration>" + QString::number(length) + "</duration>\n" + rate + "\n";
	for (const RwndMark &m : mine) {
		x += QString("<marker><name>%1</name><comment></comment><in>%2</in><out>-1</out></marker>\n")
			     .arg(m.suggested ? "Loud moment" : "Moment")
			     .arg(frames(m.at));
	}
	x += QString("<media>\n<video>\n<format><samplecharacteristics>%1<width>%2</width><height>%3</height>"
		     "</samplecharacteristics></format>\n")
		     .arg(rate)
		     .arg(size.width())
		     .arg(size.height());
	int id = 0;
	auto clip = [&](const QString &path, int64_t start) {
		const QString name = QFileInfo(path).fileName().toHtmlEscaped();
		const int64_t long_ = lengthOf(path);
		id++;
		return QString("<clipitem id=\"clip-%1\"><name>%2</name><duration>%3</duration>%4<start>%5</start><end>%6</end>"
			       "<in>0</in><out>%7</out><file id=\"file-%1\"><name>%2</name><pathurl>%8</pathurl>%4<duration>%3</duration>"
			       "<media><video/><audio/></media></file></clipitem>")
			.arg(id)
			.arg(name)
			.arg(long_)
			.arg(rate)
			.arg(start)
			.arg(start + long_)
			.arg(long_)
			.arg(rwndFileUrl(path));
	};
	x += "<track>" + clip(take.path, 0) + "</track>\n";
	for (const auto &[path, from] : take.extras) {
		x += "<track>" + clip(path, frames(from)) + "</track>\n";
	}
	x += "</video>\n<audio>\n";
	const int sounds = std::max<int>(1, qPopulationCount(uint32_t(config_get_int(main->Config(), "AdvOut", "RecTracks"))));
	for (int t = 1; t <= sounds; t++) {
		x += QString("<track><clipitem id=\"sound-%1\"><name>%2</name><duration>%3</duration>%4<start>0</start><end>%3</end>"
			     "<in>0</in><out>%3</out><file id=\"file-1\"/><sourcetrack><mediatype>audio</mediatype><trackindex>%1"
			     "</trackindex></sourcetrack></clipitem></track>\n")
			     .arg(t)
			     .arg(f.fileName().toHtmlEscaped())
			     .arg(length)
			     .arg(rate);
	}
	x += "</audio>\n</media>\n</sequence>\n</xmeml>\n";
	QFile out(f.path() + "/" + f.completeBaseName() + " (Premiere).xml");
	if (out.open(QIODevice::WriteOnly)) {
		out.write(x.toUtf8());
		blog(LOG_INFO, "[Rwnd] %d moments in '%s'", int(mine.size()), QT_TO_UTF8(out.fileName()));
	}
}
