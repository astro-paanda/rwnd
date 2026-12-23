#include "RwndClean.hpp"

#include <widgets/OBSBasic.hpp>
#include <util/platform.h>

#include <cmath>
#include <functional>
#include <vector>

#include "moc_RwndClean.cpp"

/* ---------- what belongs where ---------- */

RwndShow RwndClean::show(obs_source_t *source)
{
	OBSDataAutoRelease p = obs_source_get_private_settings(source);
	switch (obs_data_get_int(p, "rwnd_show")) {
	case 1:
		return RwndShow::Stream;
	case 2:
		return RwndShow::Recording;
	default:
		return RwndShow::Both;
	}
}

static bool itemFlag(obs_sceneitem_t *item, const char *name)
{
	OBSDataAutoRelease p = obs_sceneitem_get_private_settings(item);
	return obs_data_get_bool(p, name);
}

static void setItemFlag(obs_sceneitem_t *item, const char *name, bool value)
{
	OBSDataAutoRelease p = obs_sceneitem_get_private_settings(item);
	if (value) {
		obs_data_set_bool(p, name, true);
	} else {
		obs_data_erase(p, name);
	}
}

bool RwndClean::itemOn(obs_sceneitem_t *item)
{
	return show(obs_sceneitem_get_source(item)) == RwndShow::Recording ? !itemFlag(item, "rwnd_rec_hidden")
									   : obs_sceneitem_visible(item);
}

bool RwndClean::setItemOn(obs_sceneitem_t *item, bool on)
{
	if (show(obs_sceneitem_get_source(item)) != RwndShow::Recording) {
		return false;
	}
	setItemFlag(item, "rwnd_rec_hidden", !on);
	return true;
}

static obs_scene_t *sceneOf(obs_source_t *source)
{
	obs_scene_t *s = obs_scene_from_source(source);
	return s ? s : obs_group_from_source(source);
}

static std::vector<OBSSceneItem> itemsOf(obs_scene_t *scene)
{
	std::vector<OBSSceneItem> list;
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *p) {
			static_cast<std::vector<OBSSceneItem> *>(p)->emplace_back(item);
			return true;
		},
		&list);
	return list;
}

/* A source that is only recorded must never reach the stream, so its item stays hidden in the real scene. */
static void keepOffStream(obs_scene_t *scene, int depth = 0)
{
	if (!scene || depth > 8) {
		return;
	}
	for (const OBSSceneItem &item : itemsOf(scene)) {
		obs_source_t *source = obs_sceneitem_get_source(item);
		if (RwndClean::show(source) == RwndShow::Recording) {
			if (obs_sceneitem_visible(item)) {
				obs_sceneitem_set_transition(item, false, nullptr);
				obs_sceneitem_set_visible(item, false);
			}
		} else if (obs_scene_t *inside = sceneOf(source)) {
			keepOffStream(inside, depth + 1);
		}
	}
}

static void eachScene(const std::function<void(obs_scene_t *)> &f)
{
	auto call = [](void *p, obs_source_t *source) {
		obs_scene_t *scene = obs_scene_from_source(source);
		if (scene) {
			(*static_cast<const std::function<void(obs_scene_t *)> *>(p))(scene);
			for (const OBSSceneItem &item : itemsOf(scene)) {
				if (obs_sceneitem_is_group(item)) {
					(*static_cast<const std::function<void(obs_scene_t *)> *>(p))(
						obs_sceneitem_group_get_scene(item));
				}
			}
		}
		return true;
	};
	obs_enum_scenes(call, const_cast<std::function<void(obs_scene_t *)> *>(&f));
}

/* the sound follows the picture */
static void route(obs_source_t *source, RwndShow show, uint32_t stream, int depth = 0)
{
	if (obs_scene_t *inside = sceneOf(source)) {
		if (depth < 8) {
			for (const OBSSceneItem &item : itemsOf(inside)) {
				obs_source_t *s = obs_sceneitem_get_source(item);
				route(s, show == RwndShow::Both ? RwndClean::show(s) : show, stream, depth + 1);
			}
		}
		return;
	}
	if (!(obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO)) {
		return;
	}
	OBSDataAutoRelease p = obs_source_get_private_settings(source);
	const bool saved = obs_data_has_user_value(p, "rwnd_mixers");
	const uint32_t before = saved ? uint32_t(obs_data_get_int(p, "rwnd_mixers")) : obs_source_get_audio_mixers(source);
	if (show == RwndShow::Both) {
		if (saved) {
			obs_source_set_audio_mixers(source, before);
			obs_data_erase(p, "rwnd_mixers");
		}
		return;
	}
	if (!saved) {
		obs_data_set_int(p, "rwnd_mixers", before);
	}
	const uint32_t all = (1 << MAX_AUDIO_MIXES) - 1;
	uint32_t to = show == RwndShow::Stream ? stream : before & all & ~stream;
	if (!to) {
		const uint32_t rest = all & ~stream;
		to = rest & (~rest + 1); /* the first track that isn't the stream's */
	}
	obs_source_set_audio_mixers(source, to);
}

void RwndClean::setShow(obs_source_t *source, RwndShow to)
{
	const RwndShow was = show(source);
	if (was == to) {
		return;
	}
	/* the eye keeps meaning what it meant: a hidden source stays hidden, a shown one stays shown */
	std::vector<OBSSceneItem> items;
	eachScene([&](obs_scene_t *scene) {
		for (const OBSSceneItem &item : itemsOf(scene)) {
			if (obs_sceneitem_get_source(item) == source) {
				items.push_back(item);
			}
		}
	});
	std::vector<bool> shown;
	for (const OBSSceneItem &item : items) {
		shown.push_back(itemOn(item));
	}
	auto mark = [&] {
		OBSDataAutoRelease p = obs_source_get_private_settings(source);
		obs_data_set_int(p, "rwnd_show", int(to));
	};
	if (to == RwndShow::Recording) {
		/* off the stream first, then into the recording */
		for (size_t i = 0; i < items.size(); i++) {
			obs_sceneitem_set_visible(items[i], false);
			setItemFlag(items[i], "rwnd_rec_hidden", !shown[i]);
		}
		mark();
	} else {
		mark();
		for (size_t i = 0; was == RwndShow::Recording && i < items.size(); i++) {
			setItemFlag(items[i], "rwnd_rec_hidden", false);
			obs_sceneitem_set_visible(items[i], shown[i]);
		}
	}
	route(source, to, stream);
	emit changed();
}

/* ---------- the mirror ---------- */

static bool marked(obs_scene_t *scene, int depth = 0)
{
	if (!scene || depth > 8) {
		return false;
	}
	for (const OBSSceneItem &item : itemsOf(scene)) {
		obs_source_t *s = obs_sceneitem_get_source(item);
		if (RwndClean::show(s) != RwndShow::Both || marked(sceneOf(s), depth + 1)) {
			return true;
		}
	}
	return false;
}

struct RwndMirror {
	struct Pair {
		OBSSceneItem from, to;
		OBSSceneItem extra;                  /* stands in for `to` when a nested scene needs a mirror */
		std::unique_ptr<RwndMirror> inside;  /* a group, or such a nested scene */
		bool nested = false;
	};
	OBSSource from;
	OBSScene to;
	std::vector<Pair> pairs;
	size_t filters = 0;
	int depth = 0;

	bool build(obs_source_t *source, obs_scene_t *ready, int depth_)
	{
		from = source;
		depth = depth_;
		filters = obs_source_filter_count(source);
		obs_scene_t *scene = sceneOf(source);
		if (!scene) {
			return false;
		}
		if (ready) {
			to = ready;
		} else {
			OBSSceneAutoRelease copy = obs_scene_duplicate(scene, "Rwnd clean picture", OBS_SCENE_DUP_PRIVATE_REFS);
			to = copy.Get();
		}
		if (!to) {
			return false;
		}
		const auto a = itemsOf(scene), b = itemsOf(to);
		if (a.size() != b.size()) {
			return false; /* it changed while it was copied: the next frame tries again */
		}
		for (size_t i = 0; i < a.size(); i++) {
			Pair p;
			p.from = a[i];
			p.to = b[i];
			obs_source_t *s = obs_sceneitem_get_source(p.from);
			if (depth < 8 && obs_sceneitem_is_group(p.from) && obs_sceneitem_is_group(p.to)) {
				p.inside = std::make_unique<RwndMirror>();
				if (!p.inside->build(s, obs_sceneitem_group_get_scene(p.to), depth + 1)) {
					return false;
				}
			} else if (s != obs_sceneitem_get_source(p.to)) {
				return false;
			} else if (depth < 8 && marked(obs_scene_from_source(s))) {
				p.nested = true;
				p.inside = std::make_unique<RwndMirror>();
				if (!p.inside->build(s, nullptr, depth + 1)) {
					return false;
				}
			}
			pairs.push_back(std::move(p));
		}
		for (Pair &p : pairs) {
			if (p.nested) {
				p.extra = obs_scene_add(to, obs_scene_get_source(p.inside->to));
				obs_sceneitem_set_order_position(p.extra, obs_sceneitem_get_order_position(p.to));
			}
			/* only what is on the stream too appears and disappears with an effect */
			if (p.nested || RwndClean::show(obs_sceneitem_get_source(p.from)) != RwndShow::Both) {
				obs_sceneitem_set_transition(p.to, true, nullptr);
				obs_sceneitem_set_transition(p.to, false, nullptr);
			}
		}
		copy();
		return true;
	}

	/* false when the scene has other items now and the mirror has to be made again */
	bool fits() const
	{
		if (obs_source_removed(from) || filters != obs_source_filter_count(from)) {
			return false;
		}
		const auto now = itemsOf(sceneOf(from));
		if (now.size() != pairs.size()) {
			return false;
		}
		for (size_t i = 0; i < now.size(); i++) {
			const Pair &p = pairs[i];
			if (now[i] != p.from) {
				return false;
			}
			if (p.inside && !p.inside->fits()) {
				return false;
			}
			if (!obs_sceneitem_is_group(p.from) && depth < 8 &&
			    p.nested != marked(obs_scene_from_source(obs_sceneitem_get_source(p.from)))) {
				return false;
			}
		}
		return true;
	}

	static bool same(const vec2 &a, const vec2 &b) { return fabsf(a.x - b.x) < 0.001f && fabsf(a.y - b.y) < 0.001f; }

	static void place(obs_sceneitem_t *a, obs_sceneitem_t *b)
	{
		obs_transform_info x, y;
		obs_sceneitem_get_info2(a, &x);
		obs_sceneitem_get_info2(b, &y);
		if (!same(x.pos, y.pos) || !same(x.scale, y.scale) || !same(x.bounds, y.bounds) || fabsf(x.rot - y.rot) > 0.0001f ||
		    x.alignment != y.alignment || x.bounds_type != y.bounds_type || x.bounds_alignment != y.bounds_alignment ||
		    x.crop_to_bounds != y.crop_to_bounds) {
			obs_sceneitem_set_info2(b, &x);
		}
		obs_sceneitem_crop c, d;
		obs_sceneitem_get_crop(a, &c);
		obs_sceneitem_get_crop(b, &d);
		if (c.left != d.left || c.top != d.top || c.right != d.right || c.bottom != d.bottom) {
			obs_sceneitem_set_crop(b, &c);
		}
		if (obs_sceneitem_get_scale_filter(a) != obs_sceneitem_get_scale_filter(b)) {
			obs_sceneitem_set_scale_filter(b, obs_sceneitem_get_scale_filter(a));
		}
		if (obs_sceneitem_get_blending_mode(a) != obs_sceneitem_get_blending_mode(b)) {
			obs_sceneitem_set_blending_mode(b, obs_sceneitem_get_blending_mode(a));
		}
		if (obs_sceneitem_get_blending_method(a) != obs_sceneitem_get_blending_method(b)) {
			obs_sceneitem_set_blending_method(b, obs_sceneitem_get_blending_method(a));
		}
	}

	static void visible(obs_sceneitem_t *item, bool yes)
	{
		if (obs_sceneitem_visible(item) != yes) {
			obs_sceneitem_set_visible(item, yes);
		}
	}

	void copy()
	{
		for (Pair &p : pairs) {
			const bool yes = RwndClean::show(obs_sceneitem_get_source(p.from)) != RwndShow::Stream &&
					 RwndClean::itemOn(p.from);
			if (p.inside) {
				if (!p.nested) {
					obs_sceneitem_defer_group_resize_begin(p.to);
				}
				p.inside->copy();
				if (!p.nested) {
					obs_sceneitem_defer_group_resize_end(p.to);
				}
			}
			obs_sceneitem_t *use = p.nested ? p.extra : p.to;
			place(p.from, use);
			visible(use, yes);
			if (p.nested) {
				visible(p.to, false);
			}
		}
	}
};

/* ---------- the canvas ---------- */

RwndClean::RwndClean(OBSBasic *main_) : QObject(main_), main(main_)
{
	obs_add_tick_callback(tick, this);
}

RwndClean::~RwndClean()
{
	shutdown();
}

void RwndClean::shutdown()
{
	if (!main) {
		return;
	}
	obs_remove_tick_callback(tick, this);
	main = nullptr;
	enabled = running = watching = false;
	std::lock_guard<std::recursive_mutex> l(lock);
	if (canvas) {
		obs_canvas_set_channel(canvas, 0, nullptr);
	}
	mirror.reset();
	std::lock_guard<std::mutex> q(pointer);
	canvas = nullptr;
}

bool RwndClean::video(obs_video_info &v) const
{
	config_t *c = main->Config();
	if (!c || !obs_get_video_info(&v)) {
		return false;
	}
	const uint32_t w = uint32_t(config_get_uint(c, "RwndClean", "Width")), h = uint32_t(config_get_uint(c, "RwndClean", "Height"));
	v.output_width = (w >= 32 && h >= 32 ? w : v.base_width) & ~3u;
	v.output_height = (w >= 32 && h >= 32 ? h : v.base_height) & ~1u;
	const char *format = config_get_string(c, "RwndClean", "Format");
	if (format && !strcmp(format, "P010")) {
		v.output_format = VIDEO_FORMAT_P010;
	} else if (format && !strcmp(format, "I444")) {
		v.output_format = VIDEO_FORMAT_I444;
	} else {
		v.output_format = VIDEO_FORMAT_NV12;
	}
	v.gpu_conversion = true;
	return true;
}

QSize RwndClean::size() const
{
	obs_video_info v = {};
	return main && video(v) ? QSize(v.output_width, v.output_height) : QSize();
}

QString RwndClean::blocked() const
{
	config_t *c = main->Config();
	const bool adv = !strcmp(config_get_string(c, "Output", "Mode"), "Advanced");
	const bool shared = adv ? !astrcmpi(config_get_string(c, "AdvOut", "RecEncoder"), "none") &&
					  astrcmpi(config_get_string(c, "AdvOut", "RecType"), "FFmpeg") != 0
				: !strcmp(config_get_string(c, "SimpleOutput", "RecQuality"), "Stream");
	return shared ? tr("The recording is set to share the stream’s encoder, so both get the same picture.") : QString();
}

void RwndClean::load()
{
	if (!main || !main->Config()) {
		return;
	}
	config_t *c = main->Config();
	const bool adv = !strcmp(config_get_string(c, "Output", "Mode"), "Advanced");
	uint32_t tracks = 1;
	if (adv) {
		tracks = 1u << (std::clamp<int>(int(config_get_int(c, "AdvOut", "TrackIndex")), 1, MAX_AUDIO_MIXES) - 1);
		if (config_get_bool(c, "AdvOut", "VodTrackEnabled")) {
			tracks |= 1u << (std::clamp<int>(int(config_get_int(c, "AdvOut", "VodTrackIndex")), 1, MAX_AUDIO_MIXES) - 1);
		}
	} else if (config_get_bool(c, "SimpleOutput", "VodTrackEnabled")) {
		tracks |= 2;
	}
	stream = tracks;
	{
		std::lock_guard<std::recursive_mutex> l(lock);
		const char *scene = config_get_string(c, "RwndClean", "Scene");
		only = scene ? scene : "";
		mirror.reset();
		if (canvas) {
			obs_canvas_set_channel(canvas, 0, nullptr);
		}
	}
	enabled = config_get_bool(c, "RwndClean", "Enabled");
	if (enabled) {
		feed();
	}
	emit changed();
}

void RwndClean::hold(const std::string &scene)
{
	std::lock_guard<std::recursive_mutex> l(lock);
	held = scene;
}

void RwndClean::sleep(bool yes)
{
	std::lock_guard<std::recursive_mutex> l(lock);
	asleep = yes;
	if (yes) {
		held.clear();
		if (canvas) {
			obs_canvas_set_channel(canvas, 0, nullptr);
		}
		mirror.reset();
	}
}

video_t *RwndClean::feed()
{
	obs_video_info want;
	if (!enabled || !blocked().isEmpty() || !video(want)) {
		return obs_get_video();
	}
	std::lock_guard<std::recursive_mutex> l(lock);
	if (!canvas) {
		OBSCanvasAutoRelease made =
			obs_canvas_create_private("Rwnd clean picture", &want, ACTIVATE | MIX_AUDIO | EPHEMERAL);
		std::lock_guard<std::mutex> q(pointer);
		canvas = made.Get();
	} else if (!obs_canvas_video_active(canvas)) {
		obs_video_info have = {};
		obs_canvas_get_video_info(canvas, &have);
		if (!obs_canvas_has_video(canvas) || have.base_width != want.base_width || have.base_height != want.base_height ||
		    have.output_width != want.output_width || have.output_height != want.output_height ||
		    have.output_format != want.output_format || have.fps_num != want.fps_num || have.fps_den != want.fps_den ||
		    have.colorspace != want.colorspace || have.range != want.range || have.scale_type != want.scale_type) {
			obs_canvas_reset_video(canvas, &want);
		}
	}
	video_t *v = canvas ? obs_canvas_get_video(canvas) : nullptr;
	if (!v) {
		blog(LOG_ERROR, "[Rwnd] Couldn't make the clean picture, so the recording uses the stream's");
		return obs_get_video();
	}
	return v;
}

void RwndClean::begin()
{
	if (!enabled || !blocked().isEmpty() || !canvas) {
		return;
	}
	const bool idle = !running.exchange(true) && !watching;
	if (idle) {
		{
			std::lock_guard<std::recursive_mutex> l(lock);
			sync();
		}
		/* the first frames after this are still the empty picture */
		obs_video_info v;
		const uint32_t frame = obs_get_video_info(&v) && v.fps_num ? 1000 * v.fps_den / v.fps_num + 1 : 17;
		os_sleep_ms(std::min(frame * 5, 200u));
		blog(LOG_INFO, "[Rwnd] Recording the clean picture at %dx%d", size().width(), size().height());
	}
}

void RwndClean::end()
{
	running = false;
}

void RwndClean::watch(bool yes)
{
	watching = yes;
	if (yes) {
		feed();
	}
	emit changed();
}

void RwndClean::tick(void *param, float)
{
	auto self = static_cast<RwndClean *>(param);
	std::lock_guard<std::recursive_mutex> l(self->lock);
	self->sync();
}

void RwndClean::sync()
{
	if (asleep) {
		return;
	}
	OBSSourceAutoRelease out = obs_get_output_source(0);
	OBSSourceAutoRelease live;
	if (out && obs_source_get_type(out) == OBS_SOURCE_TYPE_TRANSITION) {
		OBSSourceAutoRelease before = obs_transition_get_source(out, OBS_TRANSITION_SOURCE_A);
		OBSSourceAutoRelease after = obs_transition_get_active_source(out);
		keepOffStream(sceneOf(before));
		/* the recording cuts to the next scene as soon as the change starts */
		live = obs_source_get_ref(after ? after : before);
	} else {
		live = obs_source_get_ref(out);
	}
	keepOffStream(sceneOf(live));

	if (!canvas) {
		return;
	}
	/* a scene that isn't live has to be ready before recording starts */
	const bool draws = enabled && (running || watching || !only.empty());
	OBSSourceAutoRelease target;
	if (draws) {
		if (!held.empty() || !only.empty()) {
			target = obs_get_source_by_uuid((held.empty() ? only : held).c_str());
		}
		if (!target || obs_source_removed(target)) {
			target = obs_source_get_ref(live);
		}
	}
	if (!target || !sceneOf(target)) {
		if (mirror) {
			obs_canvas_set_channel(canvas, 0, nullptr);
			mirror.reset();
		}
		return;
	}
	if (mirror && mirror->from == target.Get() && mirror->fits()) {
		mirror->copy();
		return;
	}
	auto made = std::make_unique<RwndMirror>();
	if (!made->build(target, nullptr, 0)) {
		return;
	}
	obs_source_t *picture = obs_scene_get_source(made->to);
	/* sounds that aren't live too reach the recording's tracks, never the stream's */
	obs_source_set_audio_mixers(picture, ((1 << MAX_AUDIO_MIXES) - 1) & ~stream.load());
	obs_canvas_set_channel(canvas, 0, picture);
	mirror = std::move(made);
}

/* called while the preview is drawn, so it must not wait for `lock` */
bool RwndClean::draw()
{
	if (!watched()) {
		return false;
	}
	OBSCanvas c;
	{
		std::lock_guard<std::mutex> q(pointer);
		c = canvas;
	}
	if (!c || !obs_canvas_has_video(c)) {
		return false;
	}
	obs_render_canvas_texture_src_color_only(c);
	return true;
}
