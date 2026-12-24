/* Rwnd: more places to stream to, and more files next to the recording. GPL-2.0-or-later. */
#pragma once

#include <obs.hpp>

#include <QObject>
#include <QString>
#include <QTimer>
#include <memory>
#include <mutex>
#include <vector>

class OBSBasic;

struct RwndPlace {
	QString name, server, key;
	bool on = true, vertical = false;
};

class RwndOutputs : public QObject {
	Q_OBJECT

public:
	enum State { Off, Connecting, On, Failed };
	struct Stream {
		RwndPlace place;
		OBSOutputAutoRelease output;
		OBSServiceAutoRelease service;
		State state = Off;
		QString why;
		std::vector<OBSSignal> signals_;
	};

private:
	struct File {
		QString path;
		OBSCanvas canvas;
		OBSScene scene;
		OBSEncoderAutoRelease video;
		std::vector<OBSEncoderAutoRelease> sound;
		OBSOutputAutoRelease output;
		RwndOutputs *self = nullptr;
		bool told = false;
	};
	OBSBasic *main;
	std::vector<RwndPlace> places;
	std::vector<std::unique_ptr<Stream>> streams;
	std::vector<std::unique_ptr<File>> files;
	std::weak_ptr<std::vector<std::unique_ptr<File>>> closing;
	std::mutex pointer;
	OBSCanvas tall;
	OBSScene tallScene;
	OBSEncoderAutoRelease tallStream;
	bool looking = false;
	QTimer follow; /* a game that opens or changes size needs another cut */
	QString shape;

	std::pair<OBSSource, OBSSource> tallSources() const;
	QString tallShape() const;

	QString file() const;
	void goLive();
	void endLive();
	void startFiles();
	void stopFiles();
	void pauseFiles(bool yes);
	void addFile(obs_canvas_t *canvas, obs_scene_t *scene, const QString &label);
	obs_scene_t *makeTall();
	bool openTall();
	void closeTall();
	bool wantsTall() const;

public:
	explicit RwndOutputs(OBSBasic *main);
	~RwndOutputs() override;
	void load();
	void shutdown();
	void release();
	const std::vector<RwndPlace> &all() const { return places; }
	const std::vector<std::unique_ptr<Stream>> &live() const { return streams; }
	void setPlaces(std::vector<RwndPlace> list);
	/* true while extra files are still being finished */
	bool closingFiles() const { return !closing.expired(); }
	/* starts a place again that fell away while the main stream went on */
	void retry(obs_output_t *output);
	void look(bool yes);
	bool lookedAt() const { return looking; }
	/* draws the vertical picture into the preview's area */
	bool draw(int x, int y, int cx, int cy);
	void rebuildTall();
	static QString serverFor(const QString &name);
	static bool ownFile(obs_source_t *s);
	static void setOwnFile(obs_source_t *s, bool yes);

signals:
	void changed();
};
