#include "RwndRewind.hpp"
#include "RwndSession.hpp"

#include <widgets/OBSBasic.hpp>

#include <util/dstr.hpp>
#include <util/platform.h>
#include <util/threading.h>

#include <QCoreApplication>
#include <QDir>
#include <QMetaObject>
#include <atomic>

#ifdef _WIN32
#include <Windows.h>
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

static std::atomic<RwndRewind *> running = nullptr;
#ifdef RWND_TEST
static constexpr uint32_t chunkSize = 1u << 20;
#else
static constexpr uint32_t chunkSize = 256u << 20;
#endif
static constexpr size_t mostWaiting = size_t(512) << 20;

/* one file of the buffer; it goes when the last packet in it does */
struct RwndRewind::Chunk {
	std::string path;
	FILE *file = nullptr;
	uint32_t used = 0;    /* handed out */
	uint32_t written = 0; /* on disk */
	~Chunk()
	{
		if (file) {
			fclose(file);
		}
		os_unlink(path.c_str());
	}
};

RwndRewind *RwndRewind::current()
{
	return running;
}

int64_t RwndRewind::now()
{
	return int64_t(os_gettime_ns() / 1000);
}

RwndRewind::RwndRewind(obs_output_t *output_) : output(output_) {}

RwndRewind::~RwndRewind()
{
	stop();
	for (auto &[t, over] : saves) {
		t.join();
	}
}

bool RwndRewind::describe()
{
	tracks.clear();
	obs_encoder_t *v = obs_output_get_video_encoder(output);
	video_t *video = v ? obs_encoder_video(v) : nullptr;
	if (!video) {
		return false;
	}
	auto header = [](obs_encoder_t *e, Track &t) {
		uint8_t *data = nullptr;
		size_t n = 0;
		if (obs_encoder_get_extra_data(e, &data, &n)) {
			t.header.assign(data, data + n);
		}
	};
	const video_output_info *info = video_output_get_info(video);
	Track p;
	p.codec = obs_encoder_get_codec(v);
	p.width = int(obs_encoder_get_width(v));
	p.height = int(obs_encoder_get_height(v));
	p.fpsNum = int(info->fps_num);
	p.fpsDen = int(info->fps_den);
	p.range = info->range == VIDEO_RANGE_FULL ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
	switch (info->colorspace) {
	case VIDEO_CS_601:
		p.primaries = AVCOL_PRI_SMPTE170M, p.transfer = AVCOL_TRC_SMPTE170M, p.space = AVCOL_SPC_SMPTE170M;
		break;
	case VIDEO_CS_2100_PQ:
		p.primaries = AVCOL_PRI_BT2020, p.transfer = AVCOL_TRC_SMPTE2084, p.space = AVCOL_SPC_BT2020_NCL;
		break;
	case VIDEO_CS_2100_HLG:
		p.primaries = AVCOL_PRI_BT2020, p.transfer = AVCOL_TRC_ARIB_STD_B67, p.space = AVCOL_SPC_BT2020_NCL;
		break;
	case VIDEO_CS_SRGB:
		p.primaries = AVCOL_PRI_BT709, p.transfer = AVCOL_TRC_IEC61966_2_1, p.space = AVCOL_SPC_BT709;
		break;
	default:
		p.primaries = AVCOL_PRI_BT709, p.transfer = AVCOL_TRC_BT709, p.space = AVCOL_SPC_BT709;
	}
	header(v, p);
	tracks.push_back(p);
	for (size_t i = 0; i < MAX_OUTPUT_AUDIO_ENCODERS; i++) {
		obs_encoder_t *a = obs_output_get_audio_encoder(output, i);
		if (!a) {
			break;
		}
		Track t;
		t.codec = obs_encoder_get_codec(a);
		t.name = obs_encoder_get_name(a);
		t.rate = int(obs_encoder_get_sample_rate(a));
		t.channels = int(audio_output_get_channels(obs_encoder_audio(a)));
		t.frame = int(obs_encoder_get_frame_size(a));
		OBSDataAutoRelease s = obs_encoder_get_settings(a);
		t.bitrate = int(obs_data_get_int(s, "bitrate"));
		header(a, t);
		tracks.push_back(t);
	}
	return true;
}

bool RwndRewind::start()
{
	if (!obs_output_can_begin_data_capture(output, 0) || !obs_output_initialize_encoders(output, 0)) {
		return false;
	}
	stop(); /* after an error the last run may still be winding down */
	OBSDataAutoRelease s = obs_output_get_settings(output);
	folder = std::string(obs_data_get_string(s, "directory")) + "/.rwnd-rewind";
	os_mkdirs(folder.c_str());
#ifdef _WIN32
	SetFileAttributesW(QString::fromStdString(folder).toStdWString().c_str(), FILE_ATTRIBUTE_HIDDEN);
#endif
	/* what a crash left behind */
	QDir old(QString::fromStdString(folder));
	for (const QString &f : old.entryList({"rewind-*.bin"}, QDir::Files)) {
		old.remove(f);
	}
	{
		std::lock_guard<std::mutex> l(lock);
		packets.clear();
		queue.clear();
		tracks.clear();
		chunk.reset();
		queued = 0;
		bytes = wrote = 0;
		quit = trouble = gap = tight = false;
		turn = 0;
		active = true;
		const int64_t minutes = obs_data_get_int(s, "rewind_minutes");
		keep = std::max<int64_t>(minutes * 60, obs_data_get_int(s, "max_time_sec")) * 1000000;
	}
	writer = std::thread([this] { write(); });
	running = this;
	if (!obs_output_begin_data_capture(output, 0)) {
		stop();
		return false;
	}
	return true;
}

void RwndRewind::stop()
{
	if (running == this) {
		running = nullptr;
	}
	{
		std::lock_guard<std::mutex> l(lock);
		active = false;
		quit = true;
	}
	wake.notify_all();
	if (writer.joinable()) {
		writer.join();
	}
	std::lock_guard<std::mutex> l(lock);
	packets.clear();
	chunk.reset();
}

/* the disk is written on its own thread, so a slow drive never holds up the encoder */
void RwndRewind::write()
{
	os_set_thread_name("rwnd: rewind");
	std::unique_lock<std::mutex> l(lock);
	while (true) {
		wake.wait(l, [this] { return quit || !queue.empty(); });
		if (queue.empty()) {
			return;
		}
		auto [to, data] = std::move(queue.front());
		queue.pop_front();
		l.unlock();
		if (!to->file) {
			to->file = os_fopen(to->path.c_str(), "wb");
		}
		const bool ok = to->file && fwrite(data.data(), 1, data.size(), to->file) == data.size();
		/* readers open the file themselves, so what is reported as written has to be there */
		if (ok) {
			fflush(to->file);
		}
		l.lock();
		queued -= data.size();
		if (!ok && !trouble) {
			trouble = true;
			blog(LOG_ERROR, "[Rwnd] Couldn't write the rewind buffer");
			obs_output_set_last_error(output, "Couldn’t write to the recording drive.");
			obs_output_signal_stop(output, OBS_OUTPUT_NO_SPACE);
		}
		to->written += uint32_t(data.size());
		written.notify_all();
	}
}

void RwndRewind::flush(std::unique_lock<std::mutex> &l)
{
	written.wait_for(l, std::chrono::seconds(10), [this] { return queue.empty() && !queued; });
}

void RwndRewind::feed(encoder_packet *packet)
{
	if (!packet) {
		blog(LOG_WARNING, "[Rwnd] Rewind stopped: the encoder failed");
		obs_output_signal_stop(output, OBS_OUTPUT_ENCODE_ERROR);
		return;
	}
	std::lock_guard<std::mutex> l(lock);
	if (active && !trouble) {
		add(packet);
	}
}

void RwndRewind::add(encoder_packet *packet)
{
	if (tracks.empty() && !describe()) {
		return;
	}
	const uint8_t track = packet->type == OBS_ENCODER_VIDEO ? 0 : uint8_t(packet->track_idx + 1);
	if (track >= tracks.size()) {
		return;
	}
	/* A drive that can't keep up loses packets. The picture then waits for the next whole one, because
	 * anything in between would show as smeared blocks. */
	if (queued + packet->size > mostWaiting) {
		if (!gap) {
			blog(LOG_WARNING, "[Rwnd] The recording drive is too slow for Rewind, so a stretch is missing");
		}
		gap = true;
		return;
	}
	if (gap && track == 0) {
		if (!packet->keyframe) {
			return;
		}
		gap = false;
	}
	if (packets.empty() && (track || !packet->keyframe)) {
		return; /* begin on a whole picture */
	}
	tracks[track].num = packet->timebase_num;
	tracks[track].den = packet->timebase_den;
	if (!chunk || uint64_t(chunk->used) + packet->size > chunkSize) {
		chunk = std::make_shared<Chunk>();
		chunk->path = folder + "/rewind-" + std::to_string(number++) + ".bin";
	}
	Packet p;
	p.t = packet->sys_dts_usec;
	p.pts = packet->pts;
	p.dts = packet->dts;
	p.chunk = chunk;
	p.offset = chunk->used;
	p.size = uint32_t(packet->size);
	p.track = track;
	p.key = packet->keyframe;
	chunk->used += p.size;
	bytes += p.size;
	wrote += p.size;
	queue.emplace_back(chunk, std::vector<uint8_t>(packet->data, packet->data + packet->size));
	queued += packet->size;
	packets.push_back(std::move(p));
	wake.notify_one();
	if (track == 0 && packet->keyframe) {
		trim();
	}
}

/* drops whole stretches from the front, up to a keyframe */
void RwndRewind::trim()
{
	const int64_t oldest = packets.back().t - keep;
	/* a drive that is nearly full keeps less */
	if (++turn % 16 == 0) {
		tight = os_get_free_disk_space(folder.c_str()) < (uint64_t(8) << 30);
	}
	const int64_t limit = tight ? std::max<int64_t>(oldest, packets.back().t - 60 * 1000000LL) : oldest;
	size_t cut = 0;
	for (size_t i = 0; i < packets.size() && packets[i].t <= limit; i++) {
		if (packets[i].key && packets[i].track == 0) {
			cut = i;
		}
	}
	while (cut--) {
		bytes -= packets.front().size;
		packets.pop_front();
	}
}

std::pair<int64_t, int64_t> RwndRewind::range() const
{
	std::lock_guard<std::mutex> l(lock);
	return packets.empty() ? std::make_pair(int64_t(0), int64_t(0)) : std::make_pair(packets.front().t, packets.back().t);
}

uint64_t RwndRewind::size() const
{
	std::lock_guard<std::mutex> l(lock);
	return bytes;
}

std::vector<std::string> RwndRewind::trackNames() const
{
	std::lock_guard<std::mutex> l(lock);
	std::vector<std::string> n;
	for (size_t i = 1; i < tracks.size(); i++) {
		n.push_back(tracks[i].name);
	}
	return n;
}

/* Windows can't delete a file that is open, so the reader closes with its job */
struct RwndRewind::Reader {
	std::string open;
	FILE *file = nullptr;
	~Reader()
	{
		if (file) {
			fclose(file);
		}
	}
	bool get(const Packet &p, std::vector<uint8_t> &to)
	{
		if (open != p.chunk->path) {
			if (file) {
				fclose(file);
			}
			file = os_fopen(p.chunk->path.c_str(), "rb");
			open = file ? p.chunk->path : "";
		}
		to.assign(p.size + AV_INPUT_BUFFER_PADDING_SIZE, 0);
		return file && !os_fseeki64(file, p.offset, SEEK_SET) && fread(to.data(), 1, p.size, file) == p.size;
	}
};

static AVCodecParameters *params(const std::string &codec, const std::vector<uint8_t> &header)
{
	const AVCodecDescriptor *d = avcodec_descriptor_get_by_name(codec.c_str());
	if (!d) {
		return nullptr;
	}
	AVCodecParameters *c = avcodec_parameters_alloc();
	c->codec_type = d->type;
	c->codec_id = d->id;
	if (!header.empty()) {
		c->extradata = static_cast<uint8_t *>(av_mallocz(header.size() + AV_INPUT_BUFFER_PADDING_SIZE));
		memcpy(c->extradata, header.data(), header.size());
		c->extradata_size = int(header.size());
	}
	return c;
}

bool RwndRewind::mux(const std::vector<Packet> &list, const std::vector<Track> &kinds, const std::string &path)
{
	AVFormatContext *f = nullptr;
	if (avformat_alloc_output_context2(&f, nullptr, nullptr, path.c_str()) < 0 || !f) {
		return false;
	}
	bool ok = true;
	const bool mov = !strcmp(f->oformat->name, "mp4") || !strcmp(f->oformat->name, "mov");
	for (const Track &t : kinds) {
		AVStream *s = avformat_new_stream(f, nullptr);
		AVCodecParameters *c = params(t.codec, t.header);
		if (!s || !c) {
			avcodec_parameters_free(&c);
			ok = false;
			break;
		}
		if (c->codec_type == AVMEDIA_TYPE_VIDEO) {
			c->width = t.width;
			c->height = t.height;
			c->color_primaries = AVColorPrimaries(t.primaries);
			c->color_trc = AVColorTransferCharacteristic(t.transfer);
			c->color_space = AVColorSpace(t.space);
			c->color_range = AVColorRange(t.range);
			if (mov && c->codec_id == AV_CODEC_ID_HEVC) {
				c->codec_tag = MKTAG('h', 'v', 'c', '1');
			}
			s->avg_frame_rate = s->r_frame_rate = AVRational{t.fpsNum, t.fpsDen};
			s->time_base = AVRational{t.fpsDen, t.fpsNum};
		} else {
			c->sample_rate = t.rate;
			c->frame_size = t.frame;
			c->bit_rate = int64_t(t.bitrate) * 1000;
			av_channel_layout_default(&c->ch_layout, t.channels);
			s->time_base = AVRational{1, t.rate};
			av_dict_set(&s->metadata, "title", t.name.c_str(), 0);
			av_dict_set(&s->metadata, "handler_name", t.name.c_str(), 0);
		}
		avcodec_parameters_copy(s->codecpar, c);
		avcodec_parameters_free(&c);
	}
	ok = ok && avio_open(&f->pb, path.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(f, nullptr) >= 0;
	const bool started = ok;
	AVPacket *out = av_packet_alloc();
	std::vector<uint8_t> data;
	Reader reader;
	/* every time counts from the first picture */
	const Packet &zero = list.front();
	const AVRational zeroBase{kinds[0].num, kinds[0].den};
	for (const Packet &p : list) {
		if (!ok) {
			break;
		}
		if (!reader.get(p, data)) {
			ok = false;
			break;
		}
		const Track &t = kinds[p.track];
		const AVRational base{t.num, t.den};
		const int64_t from = av_rescale_q(zero.pts, zeroBase, base);
		if (p.track && p.pts < from) {
			continue;
		}
		av_packet_unref(out);
		out->data = data.data();
		out->size = int(p.size);
		out->stream_index = p.track;
		out->flags = p.key || p.track ? AV_PKT_FLAG_KEY : 0;
		out->pts = p.pts - from;
		out->dts = p.dts - from;
		out->duration = p.track ? t.frame : 1;
		av_packet_rescale_ts(out, p.track ? AVRational{1, t.rate} : base, f->streams[p.track]->time_base);
		ok = av_interleaved_write_frame(f, out) >= 0;
	}
	av_packet_free(&out);
	if (started) {
		ok = av_write_trailer(f) >= 0 && ok;
	}
	if (f->pb) {
		ok = avio_closep(&f->pb) >= 0 && ok;
	}
	avformat_free_context(f);
	return ok;
}

std::string RwndRewind::makePath() const
{
	OBSDataAutoRelease s = obs_output_get_settings(output);
	std::string dir = rwndFolder(obs_data_get_string(s, "directory"));
	std::string ext = obs_data_get_string(s, "extension");
	if (ext != "mkv" && ext != "mov") {
		ext = "mp4";
	}
	BPtr<char> name = os_generate_formatted_filename(ext.c_str(), obs_data_get_bool(s, "allow_spaces"),
							 obs_data_get_string(s, "format"));
	QString path = QDir::fromNativeSeparators(QString::fromStdString(dir)) + "/" + QString::fromUtf8(name.Get());
	const QFileInfo f(path);
	QDir().mkpath(f.path());
	for (int i = 2; QFileInfo::exists(path); i++) {
		path = f.path() + "/" + f.completeBaseName() + QString(" (%1).").arg(i) + f.suffix();
	}
	return path.toStdString();
}

void RwndRewind::save(int64_t from, int64_t to, const std::string &path, std::function<void(const QString &)> done)
{
	std::vector<Packet> list;
	std::vector<Track> kinds;
	{
		std::unique_lock<std::mutex> l(lock);
		size_t first = 0;
		for (size_t i = 0; i < packets.size() && packets[i].t <= from; i++) {
			if (packets[i].track == 0 && packets[i].key) {
				first = i;
			}
		}
		for (size_t i = first; i < packets.size(); i++) {
			if (packets[i].t > to + 500000) {
				break;
			}
			if (packets[i].t <= to || packets[i].track) {
				list.push_back(packets[i]);
			}
		}
		kinds = tracks;
	}
	if (list.empty()) {
		done({});
		return;
	}
	for (auto i = saves.begin(); i != saves.end();) {
		if (*i->second) {
			i->first.join();
			i = saves.erase(i);
		} else {
			++i;
		}
	}
	auto over = std::make_shared<std::atomic_bool>(false);
	saves.emplace_back(std::thread([this, over, list = std::move(list), kinds = std::move(kinds), path, done]() mutable {
		os_set_thread_name("rwnd: save clip");
		{
			std::unique_lock<std::mutex> l(lock);
			flush(l);
		}
		const bool ok = mux(list, kinds, path);
		blog(ok ? LOG_INFO : LOG_ERROR, "[Rwnd] %s '%s'", ok ? "Saved" : "Couldn't save", path.c_str());
		if (!ok) {
			os_unlink(path.c_str());
		}
		list.clear();
		const QString file = ok ? QString::fromStdString(path) : QString();
		QMetaObject::invokeMethod(qApp, [done, file] { done(file); }, Qt::QueuedConnection);
		*over = true;
	}), over);
}

void RwndRewind::saveLast(int seconds)
{
	const auto [a, b] = range();
	obs_output_t *o = output;
	signal_handler_t *sh = obs_output_get_signal_handler(o);
	calldata_t cd = {};
	calldata_set_ptr(&cd, "output", o);
	signal_handler_signal(sh, "saving", &cd);
	calldata_free(&cd);
	/* A weak hold: a strong one would travel into the saving thread, and if that thread let go of the
	 * output last, the buffer would be taken down on the thread it then waits for. */
	OBSWeakOutputAutoRelease weak = obs_output_get_weak_output(o);
	save(std::max(a, b - int64_t(seconds) * 1000000), b, makePath(), [this, weak = OBSWeakOutput(weak)](const QString &file) {
		OBSOutputAutoRelease keepAlive = obs_weak_output_get_output(weak);
		if (!keepAlive) {
			return; /* the buffer is gone, and `this` with it */
		}
		if (file.isEmpty()) {
			rwndSaid(QCoreApplication::translate("Rwnd", "Couldn’t save that. Is the drive full?"), true);
			return;
		}
		lastSaved = file.toStdString();
		OBSBasic::Get()->RwndSaved(file);
		calldata_t d = {};
		signal_handler_signal(obs_output_get_signal_handler(keepAlive), "saved", &d);
		calldata_free(&d);
	});
}

std::function<QImage()> RwndRewind::frame(int64_t at, int width, bool exact) const
{
	std::vector<Packet> list;
	Track kind;
	{
		std::lock_guard<std::mutex> l(lock);
		if (tracks.empty()) {
			return {};
		}
		kind = tracks[0];
		/* packets are in time order, so a binary search finds the spot in an hour of them */
		auto it = std::upper_bound(packets.begin(), packets.end(), at, [](int64_t v, const Packet &p) { return v < p.t; });
		size_t end = size_t(it - packets.begin());
		size_t i = end;
		while (i && !(packets[i - 1].track == 0 && packets[i - 1].key)) {
			i--;
		}
		if (!i) {
			return {};
		}
		for (size_t k = i - 1; k < (exact ? end : i); k++) {
			if (packets[k].track == 0) {
				if (packets[k].offset + packets[k].size > packets[k].chunk->written) {
					break;
				}
				list.push_back(packets[k]);
			}
		}
	}
	return [list = std::move(list), kind, width] {
		QImage image;
		AVCodecParameters *c = params(kind.codec, kind.header);
		const AVCodec *codec = c ? avcodec_find_decoder(c->codec_id) : nullptr;
		AVCodecContext *dec = codec ? avcodec_alloc_context3(codec) : nullptr;
		AVFrame *frame = av_frame_alloc(), *best = av_frame_alloc();
		AVPacket *in = av_packet_alloc();
		if (dec) {
			c->width = kind.width;
			c->height = kind.height;
			avcodec_parameters_to_context(dec, c);
			dec->thread_count = 4;
			dec->thread_type = FF_THREAD_SLICE;
			if (avcodec_open2(dec, codec, nullptr) >= 0) {
				std::vector<uint8_t> data;
				Reader reader;
				auto take = [&] {
					while (avcodec_receive_frame(dec, frame) >= 0) {
						av_frame_unref(best);
						av_frame_move_ref(best, frame);
					}
				};
				for (const Packet &p : list) {
					if (!reader.get(p, data)) {
						break;
					}
					in->data = data.data();
					in->size = int(p.size);
					in->pts = p.pts;
					in->dts = p.dts;
					avcodec_send_packet(dec, in);
					take();
				}
				avcodec_send_packet(dec, nullptr);
				take();
			}
		}
		if (best->width > 0) {
			const int h = std::max(2, width * best->height / best->width / 2 * 2);
			SwsContext *sws = sws_getContext(best->width, best->height, AVPixelFormat(best->format), width, h,
							 AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
			if (sws) {
				image = QImage(width, h, QImage::Format_RGB32);
				uint8_t *to[] = {image.bits()};
				int line[] = {int(image.bytesPerLine())};
				sws_scale(sws, best->data, best->linesize, 0, best->height, to, line);
				sws_freeContext(sws);
			}
		}
		av_packet_free(&in);
		av_frame_free(&frame);
		av_frame_free(&best);
		avcodec_free_context(&dec);
		avcodec_parameters_free(&c);
		return image;
	};
}

/* ---------- as an OBS output ---------- */

void RwndRewind::registerOutput()
{
	obs_output_info info = {};
	info.id = "rwnd_rewind";
	info.flags = OBS_OUTPUT_AV | OBS_OUTPUT_ENCODED | OBS_OUTPUT_MULTI_TRACK | OBS_OUTPUT_CAN_PAUSE;
	info.get_name = [](void *) { return "Rewind"; };
	info.create = [](obs_data_t *, obs_output_t *o) -> void * {
		auto self = new RwndRewind(o);
		signal_handler_t *sh = obs_output_get_signal_handler(o);
		signal_handler_add(sh, "void saved()");
		signal_handler_add(sh, "void saving(ptr output)");
		proc_handler_t *ph = obs_output_get_proc_handler(o);
		proc_handler_add(
			ph, "void save()",
			[](void *p, calldata_t *) {
				auto r = static_cast<RwndRewind *>(p);
				OBSDataAutoRelease s = obs_output_get_settings(r->output);
				const int n = int(obs_data_get_int(s, "max_time_sec"));
				QMetaObject::invokeMethod(qApp, [r, n] {
					if (RwndRewind::current() == r) {
						r->saveLast(n);
					}
				});
			},
			self);
		proc_handler_add(
			ph, "void get_last_replay(out string path)",
			[](void *p, calldata_t *cd) {
				calldata_set_string(cd, "path", static_cast<RwndRewind *>(p)->lastSaved.c_str());
			},
			self);
		return self;
	};
	info.destroy = [](void *p) { delete static_cast<RwndRewind *>(p); };
	info.start = [](void *p) { return static_cast<RwndRewind *>(p)->start(); };
	info.stop = [](void *p, uint64_t) {
		auto r = static_cast<RwndRewind *>(p);
		obs_output_end_data_capture(r->output);
		r->stop();
	};
	info.encoded_packet = [](void *p, encoder_packet *packet) { static_cast<RwndRewind *>(p)->feed(packet); };
	info.get_total_bytes = [](void *p) { return static_cast<RwndRewind *>(p)->wrote; };
	info.get_defaults = [](obs_data_t *s) {
		obs_data_set_default_int(s, "max_time_sec", 30);
		obs_data_set_default_int(s, "rewind_minutes", 20);
		obs_data_set_default_string(s, "format", "%CCYY-%MM-%DD %hh-%mm-%ss");
		obs_data_set_default_string(s, "extension", "mp4");
		obs_data_set_default_bool(s, "allow_spaces", true);
	};
	obs_register_output_s(&info, sizeof(info));
}
