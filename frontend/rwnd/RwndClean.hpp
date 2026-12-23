/* Rwnd: records a second, clean picture while the stream keeps its overlays. GPL-2.0-or-later.
 *
 * The recording gets a canvas of its own with a mirror of the live scene. The mirror holds the same
 * sources, so a game is captured once, and it is brought up to date before every frame. */
#pragma once

#include <obs.hpp>

#include <QObject>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

class OBSBasic;
struct RwndMirror;

enum class RwndShow { Both, Stream, Recording };

class RwndClean : public QObject {
	Q_OBJECT
	OBSBasic *main;
	std::recursive_mutex lock;  /* everything below that isn't atomic */
	std::mutex pointer;         /* only `canvas`, and only for a moment */
	OBSCanvas canvas;
	std::unique_ptr<RwndMirror> mirror;
	bool asleep = false;
	std::string held;           /* while viewers see another scene, or empty */
	std::string only;           /* a scene to record whatever is live, or empty */
	std::atomic_bool enabled = false, running = false, watching = false;
	std::atomic<uint32_t> stream = 1; /* the audio tracks viewers hear */

	void sync();
	static void tick(void *param, float);
	bool video(obs_video_info &v) const;

public:
	explicit RwndClean(OBSBasic *main);
	~RwndClean() override;
	/* reads the profile again: after a profile, video or output change */
	void load();
	void shutdown();
	/* lets go of every scene and source, while a scene collection is swapped */
	void sleep(bool yes);
	bool on() const { return enabled; }
	/* why a separate picture can't be recorded with the current settings, or empty */
	QString blocked() const;
	uint32_t streamTracks() const { return stream; }
	QSize size() const;

	/* keeps recording this scene until it is called with nothing */
	void hold(const std::string &scene);

	/* what the recording's encoder should be fed */
	video_t *feed();
	/* call right before a recording or replay buffer starts, and once both have ended */
	void begin();
	void end();
	/* shows the clean picture in the preview */
	void watch(bool yes);
	bool watched() const { return watching && enabled; }
	bool draw();

	static RwndShow show(obs_source_t *source);
	void setShow(obs_source_t *source, RwndShow show);
	/* the eye in the source list: for a source that is only recorded it means the recording */
	static bool itemOn(obs_sceneitem_t *item);
	static bool setItemOn(obs_sceneitem_t *item, bool on);

signals:
	void changed();
};
