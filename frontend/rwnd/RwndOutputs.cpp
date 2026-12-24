#include "RwndOutputs.hpp"
#include "RwndClean.hpp"
#include "RwndSession.hpp"

#include <widgets/OBSBasic.hpp>

#include <QFileInfo>
#include <algorithm>

#include "moc_RwndOutputs.cpp"

RwndOutputs::RwndOutputs(OBSBasic *main_) : QObject(main_), main(main_)
{
	follow.setInterval(1000);
	connect(&follow, &QTimer::timeout, this, [this] {
		if (tallScene && tallShape() != shape) {
			rebuildTall();
		}
	});
	connect(main, &OBSBasic::StreamingStarted, this, &RwndOutputs::goLive, Qt::QueuedConnection);
	connect(main, &OBSBasic::StreamingStopping, this, &RwndOutputs::endLive);
	connect(main, &OBSBasic::StreamingStopped, this, &RwndOutputs::endLive);
	connect(main, &OBSBasic::RecordingStarted, this, &RwndOutputs::startFiles);
	connect(main, &OBSBasic::RecordingStopping, this, &RwndOutputs::stopFiles);
	connect(main, &OBSBasic::RecordingStopped, this, &RwndOutputs::stopFiles);
	connect(main, &OBSBasic::RecordingPaused, this, [this] { pauseFiles(true); });
	connect(main, &OBSBasic::RecordingUnpaused, this, [this] { pauseFiles(false); });
}

RwndOutputs::~RwndOutputs() {}

/* ---------- places to stream to ---------- */

QString RwndOutputs::serverFor(const QString &name)
{
	/* Kick gives every channel its own address, so there is nothing to fill in for it */
	return name == "Twitch"    ? "rtmp://live.twitch.tv/app"
	       : name == "YouTube" ? "rtmps://a.rtmps.youtube.com:443/live2"
				   : "";
}

QString RwndOutputs::file() const
{
	return QString::fromStdString((main->GetCurrentProfile().path / "rwnd-places.json").u8string());
}

void RwndOutputs::load()
{
	places.clear();
	OBSDataAutoRelease d = obs_data_create_from_json_file_safe(QT_TO_UTF8(file()), "bak");
	OBSDataArrayAutoRelease a = d ? obs_data_get_array(d, "places") : nullptr;
	for (size_t i = 0; i < obs_data_array_count(a); i++) {
		OBSDataAutoRelease o = obs_data_array_item(a, i);
		places.push_back({obs_data_get_string(o, "name"), obs_data_get_string(o, "server"), obs_data_get_string(o, "key"),
				  obs_data_get_bool(o, "on"), obs_data_get_bool(o, "vertical")});
	}
	if (looking && !main->Active()) {
		look(true);
	}
	emit changed();
}

void RwndOutputs::setPlaces(std::vector<RwndPlace> list)
{
	places = std::move(list);
	OBSDataAutoRelease d = obs_data_create();
	OBSDataArrayAutoRelease a = obs_data_array_create();
	for (const RwndPlace &p : places) {
		OBSDataAutoRelease o = obs_data_create();
		obs_data_set_string(o, "name", QT_TO_UTF8(p.name));
		obs_data_set_string(o, "server", QT_TO_UTF8(p.server));
		obs_data_set_string(o, "key", QT_TO_UTF8(p.key));
		obs_data_set_bool(o, "on", p.on);
		obs_data_set_bool(o, "vertical", p.vertical);
		obs_data_array_push_back(a, o);
	}
	obs_data_set_array(d, "places", a);
	obs_data_save_json_safe(d, QT_TO_UTF8(file()), "tmp", "bak");
	emit changed();
}

/* The extra places get the very packets the main stream gets, so they cost upload and nothing else. */
void RwndOutputs::goLive()
{
	OBSOutputAutoRelease first = main->outputHandler ? main->outputHandler->StreamingOutput() : OBSOutputAutoRelease();
	if (!streams.empty() || !first || !obs_output_active(first)) {
		return;
	}
	obs_encoder_t *video = obs_output_get_video_encoder(first), *sound = obs_output_get_audio_encoder(first, 0);
	for (const RwndPlace &p : places) {
		if (!p.on || p.key.trimmed().isEmpty() || p.server.trimmed().isEmpty()) {
			continue;
		}
		obs_encoder_t *use = video;
		if (p.vertical) {
			if (!openTall()) {
				continue;
			}
			if (!tallStream) {
				OBSDataAutoRelease s = obs_encoder_get_settings(video);
				OBSDataAutoRelease copy = obs_data_create();
				obs_data_apply(copy, s);
				tallStream = obs_video_encoder_create(obs_encoder_get_id(video), "rwnd_vertical_stream", copy, nullptr);
				obs_encoder_set_video(tallStream, obs_canvas_get_video(tall));
			}
			use = tallStream;
		}
		auto s = std::make_unique<Stream>();
		s->place = p;
		OBSDataAutoRelease where = obs_data_create();
		obs_data_set_string(where, "server", QT_TO_UTF8(p.server.trimmed()));
		obs_data_set_string(where, "key", QT_TO_UTF8(p.key.trimmed()));
		s->service = obs_service_create_private("rtmp_custom", QT_TO_UTF8(QString("Rwnd " + p.name)), where);
		s->output = obs_output_create("rtmp_output", QT_TO_UTF8(QString("Rwnd " + p.name)), nullptr, nullptr);
		if (!s->service || !s->output || !use || !sound) {
			continue;
		}
		obs_output_set_video_encoder(s->output, use);
		obs_output_set_audio_encoder(s->output, sound, 0);
		obs_output_set_service(s->output, s->service);
		obs_output_set_reconnect_settings(s->output, 20, 3);
		s->state = Connecting;
		signal_handler_t *sh = obs_output_get_signal_handler(s->output);
		struct Told {
			const char *name;
			State state;
		};
		static const Told told[] = {{"start", On}, {"reconnect", Connecting}, {"reconnect_success", On}, {"stop", Failed}};
		for (const Told &t : told) {
			auto report = [](void *data, calldata_t *cd, State to) {
				auto self = static_cast<RwndOutputs *>(data);
				auto o = static_cast<obs_output_t *>(calldata_ptr(cd, "output"));
				const int code = int(calldata_int(cd, "code"));
				QMetaObject::invokeMethod(self, [self, o, to, code] {
					for (auto &x : self->streams) {
						if (x->output.Get() != o) {
							continue;
						}
						x->state = to == Failed && code == OBS_OUTPUT_SUCCESS ? Off : to;
						if (x->state == Failed) {
							x->why = code == OBS_OUTPUT_INVALID_STREAM || code == OBS_OUTPUT_BAD_PATH
									 ? tr("the address or key isn’t right")
									 : tr("it couldn’t connect");
							self->main->rwndNotice->show(tr("%1 isn’t live: %2. Your other streams go on.")
											     .arg(x->place.name, x->why),
										     tr("Try again"), [self, o] { self->retry(o); }, true);
							self->main->rwndSession->play(1);
						}
						emit self->changed();
					}
				});
			};
			static decltype(report) f = report;
			signal_callback_t cb = t.state == On           ? [](void *d, calldata_t *c) { f(d, c, On); }
					       : t.state == Connecting ? [](void *d, calldata_t *c) { f(d, c, Connecting); }
								       : [](void *d, calldata_t *c) { f(d, c, Failed); };
			s->signals_.emplace_back(sh, t.name, cb, this);
		}
		if (!obs_output_start(s->output)) {
			s->state = Failed;
			rwndSaid(tr("%1 couldn’t start.").arg(p.name), true);
		}
		streams.push_back(std::move(s));
	}
	emit changed();
}

void RwndOutputs::retry(obs_output_t *output)
{
	if (!main->StreamingActive()) {
		return;
	}
	for (auto &s : streams) {
		if (s->output.Get() == output && s->state == Failed && !obs_output_active(output)) {
			s->state = obs_output_start(output) ? Connecting : Failed;
			if (s->state == Failed) {
				rwndSaid(tr("%1 couldn’t start.").arg(s->place.name), true);
			}
			emit changed();
		}
	}
}

void RwndOutputs::endLive()
{
	if (streams.empty()) {
		return;
	}
	for (auto &s : streams) {
		s->signals_.clear();
		if (obs_output_active(s->output)) {
			obs_output_stop(s->output);
		}
	}
	/* they close in the background; this keeps them until they have */
	auto ending = std::make_shared<std::vector<std::unique_ptr<Stream>>>(std::move(streams));
	streams.clear();
	tallStream = nullptr;
	QTimer::singleShot(4000, this, [this, ending] {
		for (auto &s : *ending) {
			if (obs_output_active(s->output)) {
				obs_output_force_stop(s->output);
			}
		}
		ending->clear();
		closeTall();
	});
	emit changed();
}

/* ---------- files next to the recording ---------- */

bool RwndOutputs::ownFile(obs_source_t *s)
{
	OBSDataAutoRelease p = obs_source_get_private_settings(s);
	return obs_data_get_bool(p, "rwnd_file");
}

void RwndOutputs::setOwnFile(obs_source_t *s, bool yes)
{
	OBSDataAutoRelease p = obs_source_get_private_settings(s);
	obs_data_set_bool(p, "rwnd_file", yes);
}

/* the same encoder and quality as the recording, fed with another picture */
void RwndOutputs::addFile(obs_canvas_t *canvas, obs_scene_t *scene, const QString &label)
{
	obs_output_t *first = main->outputHandler->fileOutput;
	obs_encoder_t *like = obs_output_get_video_encoder(first);
	video_t *picture = canvas ? obs_canvas_get_video(canvas) : nullptr;
	if (!like || !picture) {
		return;
	}
	const QFileInfo f(QString::fromStdString(main->outputHandler->lastRecordingPath));
	auto e = std::make_unique<File>();
	e->self = this;
	e->canvas = canvas;
	e->scene = scene;
	QString ext = f.suffix().toLower();
	const bool mov = ext == "mov";
	if (!mov) {
		ext = "mp4";
	}
	e->path = f.path() + "/" + f.completeBaseName() + " - " + label + "." + ext;
	OBSDataAutoRelease s = obs_encoder_get_settings(like), copy = obs_data_create();
	obs_data_apply(copy, s);
	e->video = obs_video_encoder_create(obs_encoder_get_id(like), QT_TO_UTF8(QString("Rwnd " + label)), copy, nullptr);
	OBSDataAutoRelease o = obs_data_create();
	obs_data_set_string(o, "path", QT_TO_UTF8(e->path));
	e->output = obs_output_create(mov ? "mov_output" : "mp4_output", QT_TO_UTF8(QString("Rwnd " + label)), o, nullptr);
	if (!e->video || !e->output) {
		return;
	}
	obs_encoder_set_video(e->video, picture);
	obs_output_set_video_encoder(e->output, e->video);
	/* The first sound track of the recording comes along, so the file can be used by itself and lined up by
	 * ear. It is encoded again for this file: an encoder shared with the recording stops when the recording
	 * pauses, and this file then can't pause with it, so its picture went on without sound. One track keeps
	 * that extra work small; the other tracks are in the recording, which the Premiere sheet lines up. */
	for (size_t i = 0; i < MAX_OUTPUT_AUDIO_ENCODERS; i++) {
		obs_encoder_t *a = obs_output_get_audio_encoder(first, i);
		if (!a) {
			continue;
		}
		OBSDataAutoRelease as = obs_encoder_get_settings(a), acopy = obs_data_create();
		obs_data_apply(acopy, as);
		OBSEncoderAutoRelease own = obs_audio_encoder_create(obs_encoder_get_id(a),
								     QT_TO_UTF8(QString("Rwnd %1 sound").arg(label)), acopy,
								     obs_encoder_get_mixer_index(a), nullptr);
		if (!own) {
			continue;
		}
		obs_encoder_set_audio(own, obs_get_audio());
		obs_output_set_audio_encoder(e->output, own, 0);
		e->sound.push_back(std::move(own));
		break;
	}
	obs_output_add_packet_callback(
		e->output,
		[](obs_output_t *, encoder_packet *p, encoder_packet_time *, void *data) {
			auto x = static_cast<File *>(data);
			if (x->told || p->type != OBS_ENCODER_VIDEO) {
				return;
			}
			x->told = true;
			QMetaObject::invokeMethod(x->self, [self = x->self, path = x->path, at = p->sys_dts_usec] {
				self->main->rwndSession->addExtra(path, at);
			});
		},
		e.get());
	if (!obs_output_start(e->output)) {
		const char *why = obs_output_get_last_error(e->output);
		blog(LOG_WARNING, "[Rwnd] %s file: %s", QT_TO_UTF8(label), why ? why : "didn't start");
		rwndSaid(tr("The %1 file couldn’t start. The main recording goes on.").arg(label.toLower()), true);
		return;
	}
	files.push_back(std::move(e));
}

void RwndOutputs::startFiles()
{
	if (!files.empty()) {
		return;
	}
	std::vector<OBSSource> own;
	obs_enum_sources(
		[](void *p, obs_source_t *s) {
			if (ownFile(s) && obs_source_get_output_flags(s) & OBS_SOURCE_VIDEO) {
				static_cast<std::vector<OBSSource> *>(p)->emplace_back(s);
			}
			return true;
		},
		&own);
	for (const OBSSource &s : own) {
		const uint32_t w = obs_source_get_width(s), h = obs_source_get_height(s);
		const QString name = QString::fromUtf8(obs_source_get_name(s)).remove(QRegularExpression("[\\\\/:*?\"<>|]"));
		if (w < 32 || h < 32) {
			rwndSaid(tr("%1 has no picture right now, so it gets no file.").arg(name), true);
			continue;
		}
		obs_video_info v;
		obs_get_video_info(&v);
		v.base_width = v.output_width = w & ~3u;
		v.base_height = v.output_height = h & ~1u;
		v.output_format = VIDEO_FORMAT_NV12;
		OBSCanvasAutoRelease c = obs_canvas_create_private("Rwnd own file", &v, ACTIVATE | EPHEMERAL);
		if (c) {
			obs_canvas_set_channel(c, 0, s);
			addFile(c, nullptr, name);
		}
	}
	if (config_get_bool(main->Config(), "RwndTall", "Record") && openTall()) {
		addFile(tall, nullptr, tr("Vertical"));
	}
}

void RwndOutputs::stopFiles()
{
	if (files.empty()) {
		return;
	}
	for (auto &f : files) {
		if (obs_output_active(f->output)) {
			obs_output_stop(f->output);
		}
		main->rwndSession->addFile(f->path);
	}
	auto ending = std::make_shared<std::vector<std::unique_ptr<File>>>(std::move(files));
	files.clear();
	closing = ending;
	auto wait = new QTimer(this);
	connect(wait, &QTimer::timeout, this, [this, ending, wait, n = 0]() mutable {
		const bool busy = std::any_of(ending->begin(), ending->end(), [](auto &f) { return obs_output_active(f->output); });
		/* a busy PC needs a while to write the last second; cutting in sooner would lose it */
		if (busy && ++n < 600) {
			return;
		}
		for (auto &f : *ending) {
			if (f->canvas && f->canvas != tall) {
				obs_canvas_set_channel(f->canvas, 0, nullptr);
			}
		}
		ending->clear();
		closeTall();
		wait->deleteLater();
	});
	wait->start(100);
}

void RwndOutputs::pauseFiles(bool yes)
{
	for (auto &f : files) {
		if (obs_output_active(f->output) && !obs_output_pause(f->output, yes)) {
			blog(LOG_WARNING, "[Rwnd] '%s' didn't %s with the recording", QT_TO_UTF8(f->path), yes ? "pause" : "go on");
		}
	}
}

/* ---------- the vertical picture ---------- */

static OBSSource chosen(const char *uuid)
{
	OBSSourceAutoRelease s = uuid && *uuid ? obs_get_source_by_uuid(uuid) : nullptr;
	return s.Get();
}

/* the game first, or the largest picture there is */
static OBSSource likely(bool camera)
{
	struct Find {
		bool camera;
		OBSSource best;
		uint64_t size = 0;
	} f{camera, {}, 0};
	obs_enum_sources(
		[](void *p, obs_source_t *s) {
			auto x = static_cast<Find *>(p);
			if (!(obs_source_get_output_flags(s) & OBS_SOURCE_VIDEO) || RwndClean::show(s) == RwndShow::Stream) {
				return true;
			}
			const QString id = QT_UTF8(obs_source_get_unversioned_id(s));
			const bool cam = id == "dshow_input" || id == "v4l2_input";
			if (cam != x->camera) {
				return true;
			}
			uint64_t n = uint64_t(obs_source_get_width(s)) * obs_source_get_height(s);
			/* what shows a picture right now comes first, and captures before everything else */
			n += n ? uint64_t(1) << 42 : 1;
			n += id == "game_capture"                                 ? uint64_t(3) << 40
			     : id == "window_capture" || id == "monitor_capture" ? uint64_t(2) << 40
			     : id == "ffmpeg_source"                              ? uint64_t(1) << 40
										  : 0;
			if (n > x->size) {
				x->size = n;
				x->best = s;
			}
			return true;
		},
		&f);
	return f.best;
}

std::pair<OBSSource, OBSSource> RwndOutputs::tallSources() const
{
	config_t *c = main->Config();
	OBSSource game = chosen(config_get_string(c, "RwndTall", "Game")), cam = chosen(config_get_string(c, "RwndTall", "Camera"));
	if (!game) {
		game = likely(false);
	}
	if (!cam) {
		cam = likely(true);
	}
	return {game, cam};
}

QString RwndOutputs::tallShape() const
{
	const auto [game, cam] = tallSources();
	QString s;
	for (obs_source_t *x : {game.Get(), cam.Get()}) {
		if (x) {
			s += QString("%1 %2 %3 ").arg(obs_source_get_uuid(x)).arg(obs_source_get_width(x)).arg(obs_source_get_height(x));
		}
	}
	return s;
}

obs_scene_t *RwndOutputs::makeTall()
{
	config_t *c = main->Config();
	const float w = 1080, h = 1920;
	obs_scene_t *scene = obs_scene_create_private("Rwnd vertical");
	const auto [game, cam] = tallSources();
	const QString style = QT_UTF8(config_get_string(c, "RwndTall", "Style"));
	const float pan = float(std::clamp<int64_t>(config_get_int(c, "RwndTall", "Pan"), -100, 100)) / 100.f;
	const bool stack = style == "stack" && cam;
	const float top = stack ? h * 0.36f : 0;
	auto put = [&](obs_source_t *s, float y, float tall_, float shift, bool whole) {
		if (!s) {
			return;
		}
		obs_sceneitem_t *item = obs_scene_add(scene, s);
		obs_transform_info i = {};
		obs_sceneitem_get_info2(item, &i);
		const float sw = float(std::max(1u, obs_source_get_width(s))), sh = float(std::max(1u, obs_source_get_height(s)));
		i.scale = {1.f, 1.f};
		i.rot = 0;
		if (whole) {
			i.pos = {0, y};
			i.alignment = OBS_ALIGN_LEFT | OBS_ALIGN_TOP;
			i.bounds_type = OBS_BOUNDS_SCALE_INNER;
			i.bounds_alignment = OBS_ALIGN_CENTER;
			i.bounds = {w, tall_};
			i.crop_to_bounds = false;
			obs_sceneitem_set_info2(item, &i);
			return;
		}
		/* fill the area, cut what sticks out, and slide the cut sideways */
		const float k = std::max(w / sw, tall_ / sh);
		const float overX = std::max(0.f, sw - w / k), overY = std::max(0.f, sh - tall_ / k);
		obs_sceneitem_crop cut = {};
		cut.left = int(overX * (0.5f + shift / 2));
		cut.right = int(overX) - cut.left;
		cut.top = int(overY / 2);
		cut.bottom = int(overY) - cut.top;
		i.pos = {0, y};
		i.alignment = OBS_ALIGN_LEFT | OBS_ALIGN_TOP;
		i.bounds_type = OBS_BOUNDS_STRETCH;
		i.bounds = {w, tall_};
		obs_sceneitem_set_info2(item, &i);
		obs_sceneitem_set_crop(item, &cut);
	};
	if (style == "whole") {
		put(game, 0, h, 0, true);
	} else {
		put(game, top, h - top, pan, false);
	}
	if (stack) {
		put(cam, 0, top, 0, false);
	}
	return scene;
}

bool RwndOutputs::openTall()
{
	if (!tall) {
		obs_video_info v;
		if (!obs_get_video_info(&v)) {
			return false;
		}
		v.base_width = v.output_width = 1080;
		v.base_height = v.output_height = 1920;
		v.output_format = VIDEO_FORMAT_NV12;
		OBSCanvasAutoRelease c = obs_canvas_create_private("Rwnd vertical", &v, ACTIVATE | EPHEMERAL);
		std::lock_guard<std::mutex> l(pointer);
		tall = c.Get();
	}
	if (tall && !tallScene) {
		rebuildTall();
	}
	return tall;
}

void RwndOutputs::rebuildTall()
{
	if (!tall) {
		return;
	}
	OBSSceneAutoRelease s = makeTall();
	obs_canvas_set_channel(tall, 0, obs_scene_get_source(s));
	tallScene = s.Get();
	shape = tallShape();
	follow.start();
}

bool RwndOutputs::wantsTall() const
{
	return looking || tallStream || std::any_of(files.begin(), files.end(), [this](const auto &f) { return f->canvas == tall; });
}

void RwndOutputs::closeTall()
{
	if (!tall || wantsTall()) {
		return;
	}
	obs_canvas_set_channel(tall, 0, nullptr);
	tallScene = nullptr;
	follow.stop();
	std::lock_guard<std::mutex> l(pointer);
	tall = nullptr;
}

void RwndOutputs::look(bool yes)
{
	looking = yes;
	if (yes) {
		/* other video settings need another canvas */
		if (tall && !main->Active()) {
			obs_canvas_set_channel(tall, 0, nullptr);
			tallScene = nullptr;
			std::lock_guard<std::mutex> l(pointer);
			tall = nullptr;
		}
		openTall();
	} else {
		closeTall();
	}
}

/* lets go of sources while a scene collection is swapped */
void RwndOutputs::release()
{
	if (tall) {
		obs_canvas_set_channel(tall, 0, nullptr);
		tallScene = nullptr;
	}
	auto drop = [](std::vector<std::unique_ptr<File>> &list) {
		for (auto &f : list) {
			if (f->canvas) {
				obs_canvas_set_channel(f->canvas, 0, nullptr);
			}
		}
	};
	drop(files);
	if (auto ending = closing.lock()) {
		drop(*ending);
	}
}

void RwndOutputs::shutdown()
{
	looking = false;
	follow.stop();
	endLive();
	for (auto &f : files) {
		obs_output_force_stop(f->output);
	}
	files.clear();
	tallStream = nullptr;
	const QObjectList timers = children(); /* a copy: deleting one changes the list */
	for (QObject *t : timers) {
		delete t; /* they hold on to outputs */
	}
	release();
	std::lock_guard<std::mutex> l(pointer);
	tall = nullptr;
}

bool RwndOutputs::draw(int x, int y, int cx, int cy)
{
	if (!looking) {
		return false;
	}
	OBSCanvas c;
	{
		std::lock_guard<std::mutex> l(pointer);
		c = tall;
	}
	if (!c || !obs_canvas_has_video(c)) {
		return false;
	}
	const int w = cy * 1080 / 1920;
	gs_ortho(0, 1080, 0, 1920, -100, 100);
	gs_set_viewport(x + (cx - w) / 2, y, w, cy);
	obs_render_canvas_texture_src_color_only(c);
	return true;
}
