/* Rwnd: what happens by itself around a game: starting, sorting, marking, warning. GPL-2.0-or-later. */
#pragma once

#include "RwndRewind.hpp"

#include <QFrame>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <atomic>
#include <deque>

class OBSBasic;
class QLabel;
class QPushButton;

struct RwndApp {
	QString exe, title; /* "bf6.exe", "Battlefield 6" */
	bool full = false;
	qint64 pid = 0;
};

/* where files go right now: the recording folder, or the game's folder inside it */
std::string rwndFolder(const char *base);
/* a line in the header; trouble also stays under it until it is closed */
void rwndSaid(const QString &text, bool trouble = false);

/* how a video is named inside a Premiere file */
QString rwndFileUrl(const QString &path);

/* keeps the Premiere files right when a video is renamed (or, with an empty `to`, deleted) */
void rwndFileMoved(const QString &from, const QString &to);
/* a message with a button, under the header */
class RwndNotice : public QFrame {
	Q_OBJECT
	QLabel *text;
	QPushButton *button;
	std::function<void()> action;
	QTimer fade;

public:
	explicit RwndNotice(QWidget *parent);
	void show(const QString &message, const QString &label = {}, std::function<void()> does = {}, bool bad = false);
	void hideAfter(int ms);
};

/* one stretch of a recording, for the markers file */
struct RwndTake {
	QString path;
	int64_t from = 0;
	std::vector<std::pair<int64_t, int64_t>> pauses;
	int64_t pausedAt = 0;
	/* files that belong to it, with when their first picture was */
	std::vector<std::pair<QString, int64_t>> extras;
	bool split = false;
};

class RwndSession : public QObject {
	Q_OBJECT
	OBSBasic *main;
	QTimer look, hear, ended;
	RwndApp game;
	int seen = 0, gone = 0, away = 0, back = 0;
	RwndApp candidate;
	std::string beforeAway;
	QStringList files;
	int64_t since = 0;
	bool startedRewind = false, startedRecording = false;

	struct Ear {
		OBSSource source;
		obs_volmeter_t *meter = nullptr;
		std::atomic<float> peak = -100.f;
		bool mic = false, voice = false, heard = false;
		int64_t since = 0; /* a mic that joins later gets the same patience */
		~Ear();
	};
	std::vector<std::unique_ptr<Ear>> ears;
	std::deque<std::pair<int64_t, float>> levels;
	std::vector<RwndMark> marks;
	float usual = -35;
	uint32_t loud = 0;
	int64_t lastLoud = 0, quietSince = 0;
	bool saidQuiet = false, saidDisk = false, saidBlack = false;
	RwndTake take;

	void watchGame();
	void listen();
	void openEars();
	void warn();
	void guard(const RwndApp &front);
	void opened();
	void closed();
	void maybeWrapUp();
	void writeMarkers(const RwndTake &take, const std::vector<RwndMark> &marks, int64_t end);
	bool recorded() const;

public:
	explicit RwndSession(OBSBasic *main);
	~RwndSession() override;
	void start();
	bool set(const char *name) const;
	QString currentGame() const { return game.title; }
	QString gameExe() const { return game.exe; }
	static RwndApp foreground();
	static bool alive(const RwndApp &app);
	void mark();
	void play(int kind); /* 0 good, 1 bad, 2 marked */
	const std::vector<RwndMark> &marked() const { return marks; }
	std::vector<std::pair<int64_t, float>> loudness(int64_t from, int64_t to) const;
	void addFile(const QString &path);
	/* the recording went on in a new file; this one is finished */
	void split(const QString &finished);
	void addExtra(const QString &path, int64_t from);
	const RwndTake &recording() const { return take; }
	/* lets go of every source while a scene collection is swapped */
	void release() { ears.clear(); }
	void shutdown();

signals:
	void changed();
	void wrapUp(const QStringList &files);
};
