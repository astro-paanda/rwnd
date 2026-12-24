/* Rwnd: keeps the last minutes of the recording on disk. GPL-2.0-or-later.
 *
 * It stands in for OBS's replay buffer, which holds everything in memory. Packets from the recording's
 * encoders go straight into chunk files, and saving copies the wanted stretch without encoding again. */
#pragma once

#include <obs.hpp>

#include <QImage>
#include <QString>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct RwndMark {
	int64_t at;       /* microseconds on the os_gettime_ns clock */
	bool suggested;   /* found by loudness, not marked by hand */
};

class RwndRewind {
	struct Chunk;
	struct Packet {
		int64_t t; /* like RwndMark::at */
		int64_t pts, dts;
		std::shared_ptr<Chunk> chunk;
		uint32_t offset, size;
		uint8_t track; /* 0 is the picture, sounds count from 1 */
		bool key;
	};
	struct Track {
		std::string codec, name;
		std::vector<uint8_t> header;
		int num = 1, den = 1000;
		int width = 0, height = 0, fpsNum = 60, fpsDen = 1;
		int rate = 0, channels = 0, frame = 0, bitrate = 0;
		int primaries = 2, transfer = 2, space = 2, range = 0;
	};

	obs_output_t *output;
	mutable std::mutex lock;
	std::condition_variable wake, written;
	std::deque<Packet> packets;
	std::deque<std::pair<std::shared_ptr<Chunk>, std::vector<uint8_t>>> queue;
	std::shared_ptr<Chunk> chunk;
	std::vector<Track> tracks;
	std::thread writer;
	std::vector<std::pair<std::thread, std::shared_ptr<std::atomic_bool>>> saves;
	std::string folder, lastSaved;
	size_t queued = 0;
	int64_t keep = 0;
	uint64_t bytes = 0, wrote = 0;
	int number = 0;
	bool active = false, quit = false, trouble = false;
	bool gap = false, tight = false; /* picture packets were skipped; the drive is nearly full */
	int turn = 0;

	bool describe();
	void write();
	void trim();
	void add(encoder_packet *packet);
	struct Reader;
	bool mux(const std::vector<Packet> &list, const std::vector<Track> &kinds, const std::string &path);
	void flush(std::unique_lock<std::mutex> &l);

public:
	explicit RwndRewind(obs_output_t *output);
	~RwndRewind();
	bool start();
	void stop();
	void feed(encoder_packet *packet);

	static void registerOutput();
	/* the buffer that is running, if any. Hold the pointer only briefly, on the interface thread */
	static RwndRewind *current();
	static int64_t now();

	std::pair<int64_t, int64_t> range() const;
	uint64_t size() const;
	uint64_t totalBytes() const { return wrote; }
	/* saves in the background; `done` comes on the interface thread with the file, or empty */
	void save(int64_t from, int64_t to, const std::string &path, std::function<void(const QString &)> done);
	void saveLast(int seconds);
	std::string makePath() const;
	const std::string &last() const { return lastSaved; }
	/* a picture near a moment; exact decodes up to it, otherwise the keyframe before it is used */
	std::function<QImage()> frame(int64_t at, int width, bool exact) const;
	std::vector<std::string> trackNames() const;
};
