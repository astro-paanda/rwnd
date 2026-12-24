#include "RwndCleanDialog.hpp"

#include <widgets/OBSBasic.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "moc_RwndCleanDialog.cpp"

bool EncoderAvailable(const char *encoder);
extern const char *get_simple_output_encoder(const char *encoder);

static const uint32_t allTracks = (1 << MAX_AUDIO_MIXES) - 1;

static QString sizeText(int w, int h)
{
	return QString("%1 × %2").arg(w).arg(h);
}

static void selectSize(QComboBox *box, int w, int h)
{
	const QSize s(w, h);
	int i = box->findData(s);
	if (i < 0) {
		box->addItem(sizeText(w, h), s);
		i = box->count() - 1;
	}
	box->setCurrentIndex(i);
}

RwndCleanDialog::RwndCleanDialog(OBSBasic *main_) : QDialog(main_), main(main_), stream(main_->rwndClean->streamTracks())
{
	setWindowTitle(tr("Clean recording"));
	setObjectName("rwndCleanDialog");
	setMinimumWidth(620);
	config_t *c = main->Config();
	auto column = new QVBoxLayout(this);
	column->setSpacing(10);

	on = new QCheckBox(tr("Record a clean picture, separate from the stream"), this);
	on->setChecked(config_get_bool(c, "RwndClean", "Enabled"));
	column->addWidget(on);
	auto words = new QLabel(tr("Recordings and replays leave out anything marked “Stream only”. "
				   "Viewers see everything except “Recording only”."),
				this);
	words->setObjectName("rwndSoft");
	words->setWordWrap(true);
	column->addWidget(words);

	rest = new QWidget(this);
	auto inner = new QVBoxLayout(rest);
	inner->setContentsMargins(0, 0, 0, 0);
	inner->setSpacing(10);
	auto form = new QFormLayout();
	form->setVerticalSpacing(6);
	const int bw = int(config_get_uint(c, "Video", "BaseCX")), bh = int(config_get_uint(c, "Video", "BaseCY"));

	size = new QComboBox(rest);
	size->addItem(tr("%1 (full size)").arg(sizeText(bw, bh)), QSize(0, 0));
	streamSize = new QComboBox(rest);
	streamSize->addItem(tr("%1 (full size)").arg(sizeText(bw, bh)), QSize(bw, bh));
	for (const int h : {2160, 1440, 1080, 900, 720}) {
		const int w = (h * bw / bh + 2) / 4 * 4;
		if (h != bh) {
			size->addItem(sizeText(w, h), QSize(w, h));
		}
		if (h < bh) {
			streamSize->addItem(sizeText(w, h), QSize(w, h));
		}
	}
	selectSize(size, int(config_get_uint(c, "RwndClean", "Width")), int(config_get_uint(c, "RwndClean", "Height")));
	selectSize(streamSize, int(config_get_uint(c, "Video", "OutputCX")), int(config_get_uint(c, "Video", "OutputCY")));
	if (!on->isChecked() && bh > 1080) {
		selectSize(streamSize, (1080 * bw / bh + 2) / 4 * 4, 1080);
	}

	quality = new QComboBox(rest);
	quality->addItem(tr("Near-lossless"), "near");
	quality->addItem(tr("High, smaller files"), "high");
	quality->addItem(tr("Lossless, very large files"), "lossless");
	quality->addItem(tr("As set in Settings, Output"), "own");
	const char *q = config_get_string(c, "RwndClean", "Quality");
	quality->setCurrentIndex(std::max(0, quality->findData(QT_UTF8(q ? q : ""))));

	color = new QComboBox(rest);
	color->addItem(tr("Standard (8-bit 4:2:0)"), "NV12");
	color->addItem(tr("10-bit 4:2:0, smoother skies and shadows"), "P010");
	color->addItem(tr("Full color (4:4:4), uses the processor"), "I444");
	color->setCurrentIndex(std::max(0, color->findData(QT_UTF8(config_get_string(c, "RwndClean", "Format")))));

	scene = new QComboBox(rest);
	scene->addItem(tr("Whatever scene is live"), "");
	obs_enum_scenes(
		[](void *p, obs_source_t *s) {
			static_cast<QComboBox *>(p)->addItem(tr("Always “%1”").arg(QT_UTF8(obs_source_get_name(s))),
							     QT_UTF8(obs_source_get_uuid(s)));
			return true;
		},
		scene);
	scene->setCurrentIndex(std::max(0, scene->findData(QT_UTF8(config_get_string(c, "RwndClean", "Scene")))));

	disk = new QLabel(rest);
	disk->setObjectName("rwndSoft");
	disk->setWordWrap(true);
	form->addRow(tr("Stream size"), streamSize);
	form->addRow(tr("Recording size"), size);
	form->addRow(tr("Recording quality"), quality);
	form->addRow(tr("Recording color"), color);
	form->addRow(tr("Record"), scene);
	form->addRow(QString(), disk);
	inner->addLayout(form);

	auto line = new QHBoxLayout();
	auto title = new QLabel(tr("What goes where"), rest);
	title->setProperty("class", "text-title");
	line->addWidget(title, 1);
	auto each = new QPushButton(tr("Give each sound its own track"), rest);
	connect(each, &QPushButton::clicked, this, &RwndCleanDialog::separate);
	line->addWidget(each);
	inner->addLayout(line);

	table = new QTableWidget(rest);
	table->setColumnCount(4);
	table->setHorizontalHeaderLabels({tr("Source"), tr("Picture"), tr("Stream hears it"), tr("Recording track")});
	table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	for (const int i : {1, 2, 3}) {
		table->horizontalHeader()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
	}
	table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	table->verticalHeader()->hide();
	table->verticalHeader()->setDefaultSectionSize(40);
	table->setSelectionMode(QAbstractItemView::NoSelection);
	table->setFocusPolicy(Qt::NoFocus);
	table->setShowGrid(false);
	table->setMinimumHeight(210);
	inner->addWidget(table, 1);

	auto warn = new QHBoxLayout();
	note = new QLabel(rest);
	note->setWordWrap(true);
	fix = new QPushButton(tr("Record the game’s own sound instead"), rest);
	connect(fix, &QPushButton::clicked, this, &RwndCleanDialog::useGameSound);
	warn->addWidget(note, 1);
	warn->addWidget(fix);
	inner->addLayout(warn);
	column->addWidget(rest, 1);

	busy = new QLabel(tr("Stop recording, streaming and Replay to change this."), this);
	column->addWidget(busy);
	auto ends = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save, this);
	save = ends->button(QDialogButtonBox::Save);
	connect(ends, &QDialogButtonBox::accepted, this, &RwndCleanDialog::apply);
	connect(ends, &QDialogButtonBox::rejected, this, &QDialog::reject);
	column->addWidget(ends);

	collect();
	fill();
	const bool active = main->Active();
	busy->setVisible(active);
	save->setEnabled(!active);
	on->setEnabled(!active);
	auto enable = [this, active] { rest->setEnabled(on->isChecked() && !active); };
	connect(on, &QCheckBox::toggled, this, enable);
	enable();
	for (QComboBox *b : {size, quality, color}) {
		connect(b, &QComboBox::currentIndexChanged, this, &RwndCleanDialog::check);
	}
	check();
	resize(700, 640);
}

/* every source in the scenes, then the sounds that aren't in any scene */
void RwndCleanDialog::add(obs_source_t *source, bool sound)
{
	for (const Row &r : rows) {
		if (r.source == source) {
			return;
		}
	}
	const uint32_t flags = obs_source_get_output_flags(source);
	Row r;
	r.source = source;
	r.picture = !sound && (flags & OBS_SOURCE_VIDEO);
	r.sound = (flags & OBS_SOURCE_AUDIO) && (sound || obs_source_audio_active(source));
	r.show = RwndClean::show(source);
	OBSDataAutoRelease p = obs_source_get_private_settings(source);
	r.tracks = obs_data_has_user_value(p, "rwnd_mixers") ? uint32_t(obs_data_get_int(p, "rwnd_mixers"))
							     : obs_source_get_audio_mixers(source);
	r.tracks &= allTracks;
	if (r.picture || r.sound) {
		rows.push_back(r);
	}
}

void RwndCleanDialog::collect()
{
	auto item = [](obs_scene_t *, obs_sceneitem_t *i, void *p) {
		auto self = static_cast<RwndCleanDialog *>(p);
		self->add(obs_sceneitem_get_source(i), false);
		if (obs_sceneitem_is_group(i)) {
			obs_sceneitem_group_enum_items(
				i,
				[](obs_scene_t *, obs_sceneitem_t *j, void *q) {
					static_cast<RwndCleanDialog *>(q)->add(obs_sceneitem_get_source(j), false);
					return true;
				},
				p);
		}
		return true;
	};
	/* the scene on screen first */
	if (OBSScene now = main->GetCurrentScene()) {
		obs_scene_enum_items(now, item, this);
	}
	struct Both {
		RwndCleanDialog *self;
		bool (*item)(obs_scene_t *, obs_sceneitem_t *, void *);
	} both{this, item};
	obs_enum_scenes(
		[](void *p, obs_source_t *s) {
			auto b = static_cast<Both *>(p);
			obs_scene_enum_items(obs_scene_from_source(s), b->item, b->self);
			return true;
		},
		&both);
	for (int i = 1; i < MAX_CHANNELS; i++) {
		OBSSourceAutoRelease s = obs_get_output_source(i);
		if (s) {
			add(s, true);
		}
	}
}

void RwndCleanDialog::fill()
{
	table->setRowCount(int(rows.size()));
	for (size_t i = 0; i < rows.size(); i++) {
		Row &r = rows[i];
		const int y = int(i);
		auto name = new QTableWidgetItem(QT_UTF8(obs_source_get_name(r.source)));
		name->setFlags(Qt::ItemIsEnabled);
		table->setItem(y, 0, name);
		const QString who = name->text();

		/* only what applies gets a control */
		for (const int column : {1, 2, 3}) {
			table->removeCellWidget(y, column);
		}
		r.where = nullptr;
		r.heard = nullptr;
		r.track = nullptr;
		if (r.picture) {
			r.where = new QComboBox;
			r.where->addItem(tr("Both"));
			r.where->addItem(tr("Stream only"));
			r.where->addItem(tr("Recording only"));
			r.where->setAccessibleName(tr("Where %1 shows").arg(who));
			table->setCellWidget(y, 1, r.where);
		}
		if (r.sound) {
			auto cell = new QWidget;
			auto middle = new QHBoxLayout(cell);
			middle->setContentsMargins(0, 0, 0, 0);
			r.heard = new QCheckBox;
			r.heard->setAccessibleName(tr("Viewers hear %1").arg(who));
			middle->addWidget(r.heard, 0, Qt::AlignCenter);
			table->setCellWidget(y, 2, cell);

			r.track = new QComboBox;
			r.track->addItem(tr("None"), 0u);
			for (int t = 0; t < MAX_AUDIO_MIXES; t++) {
				if (!(stream & (1u << t))) {
					r.track->addItem(tr("Track %1").arg(t + 1), 1u << t);
				}
			}
			r.track->setAccessibleName(tr("Recording track for %1").arg(who));
			table->setCellWidget(y, 3, r.track);
		}

		if (r.where) {
			r.where->setCurrentIndex(int(r.show));
			connect(r.where, &QComboBox::currentIndexChanged, this, [this, i](int v) {
				rows[i].show = RwndShow(v);
				check();
			});
		}
		if (r.heard) {
			r.heard->setChecked(r.tracks & stream);
			connect(r.heard, &QCheckBox::toggled, this, [this, i](bool v) {
				rows[i].tracks = v ? rows[i].tracks | stream : rows[i].tracks & ~stream;
				check();
			});
			connect(r.track, &QComboBox::currentIndexChanged, this, [this, i] {
				Row &row = rows[i];
				const QVariant v = row.track->currentData();
				if (v.isValid()) {
					row.tracks = (row.tracks & stream) | v.toUInt();
				}
				check();
			});
		}
	}
	/* sources come on every track, which would put the same sound in the file five times */
	bool untouched = !config_get_bool(main->Config(), "RwndClean", "Enabled");
	for (const Row &r : rows) {
		untouched &= !r.sound || r.tracks == allTracks;
	}
	if (untouched) {
		separate();
	}
	check();
}

void RwndCleanDialog::separate()
{
	uint32_t next = 1, last = 0;
	for (Row &r : rows) {
		if (!r.sound) {
			continue;
		}
		uint32_t to = 0;
		if (r.show != RwndShow::Stream) {
			while (next <= allTracks && (next & stream)) {
				next <<= 1;
			}
			/* more sounds than tracks: the rest share the last one */
			to = next <= allTracks ? next : last;
			last = to;
			next <<= 1;
		}
		r.tracks = (r.tracks & stream) | to;
	}
	check();
}

static const char *encoder(const QString &q, const QString &color);

static bool isDesktop(obs_source_t *s)
{
	const char *id = obs_source_get_unversioned_id(s);
	return !strcmp(id, "wasapi_output_capture") || !strcmp(id, "pulse_output_capture");
}

static bool isGame(obs_source_t *s)
{
	const char *id = obs_source_get_unversioned_id(s);
	return !strcmp(id, "game_capture") || !strcmp(id, "window_capture");
}

/* Desktop audio stays on the stream. The recording takes the sound of the game and nothing else. */
void RwndCleanDialog::useGameSound()
{
	uint32_t free = 0;
	for (Row &r : rows) {
		if (r.sound && isDesktop(r.source)) {
			free |= r.tracks & ~stream;
			r.tracks |= stream;
			r.tracks &= stream;
		}
	}
	for (Row &r : rows) {
		if (isGame(r.source) && r.show != RwndShow::Stream) {
			r.gameSound = true;
			r.sound = true;
			r.tracks = free;
		}
	}
	/* rows that had no sound have controls now */
	fill();
}

void RwndCleanDialog::check()
{
	bool overlays = false, desktop = false, game = false;
	for (Row &r : rows) {
		const bool streamOnly = r.show == RwndShow::Stream, recordOnly = r.show == RwndShow::Recording;
		overlays |= streamOnly;
		if (r.sound && isDesktop(r.source) && (r.tracks & ~stream) && !obs_source_muted(r.source)) {
			desktop = true;
		}
		game |= isGame(r.source) && !streamOnly;
		if (!r.track) {
			continue;
		}
		QSignalBlocker a(r.track), b(r.heard);
		r.heard->setEnabled(r.show == RwndShow::Both);
		r.heard->setChecked(streamOnly || (!recordOnly && (r.tracks & stream)));
		r.track->setEnabled(!streamOnly);
		const uint32_t rec = streamOnly ? 0 : r.tracks & ~stream;
		int i = r.track->findData(rec);
		const int several = r.track->findText(tr("Several"));
		if (i < 0) {
			if (several < 0) {
				r.track->addItem(tr("Several"));
			}
			i = r.track->findText(tr("Several"));
		} else if (several >= 0) {
			r.track->removeItem(several);
		}
		r.track->setCurrentIndex(i);
	}
	note->setVisible(overlays && desktop);
	fix->setVisible(overlays && desktop && game);
	note->setText(game ? tr("Desktop audio is everything you hear, so alert sounds would end up in the recording too.")
			   : tr("Desktop audio is everything you hear, so alert sounds would end up in the recording too. "
				"Add the game as a Game Capture to record its own sound instead."));

	QSize s = size->currentData().toSize();
	if (s.isEmpty()) {
		s = QSize(int(config_get_uint(main->Config(), "Video", "BaseCX")),
			  int(config_get_uint(main->Config(), "Video", "BaseCY")));
	}
	/* measured in bits per pixel: busy games need the most */
	const QString q = quality->currentData().toString();
	const double full = color->currentData() == "I444" ? 1.5 : 1;
	const double low = (q == "near" ? 0.25 : q == "high" ? 0.12 : 1.6) * full, high = (q == "near" ? 0.7 : q == "high" ? 0.35 : 5) * full;
	obs_video_info v = {};
	obs_get_video_info(&v);
	const double perHour = double(s.width()) * s.height() * (v.fps_den ? double(v.fps_num) / v.fps_den : 60) / 8 * 3600 / 1e9;
	auto round = [](double gb) { return gb < 20 ? std::max(1, qRound(gb)) : qRound(gb / 10) * 10; };
	QString rough = tr("Very roughly %1 to %2 GB an hour").arg(round(perHour * low)).arg(round(perHour * high));
	/* the processor's encoder is 8-bit; better to say so than to record less than was asked for */
	if (q != "own" && color->currentData() == "P010" && !strcmp(encoder(q, "P010"), "obs_x264")) {
		rough += tr(". No graphics card encoder for 10-bit was found here, so this would record 8-bit");
	}
	disk->setText(rough);
	disk->setVisible(q != "own");
}

/* the best encoder this PC has for the job */
static const char *encoder(const QString &q, const QString &color)
{
	const bool full = color == "I444";
	if (EncoderAvailable("obs_nvenc_hevc_tex")) {
		return "obs_nvenc_hevc_tex";
	}
	if (q != "lossless" && !full) {
		if (EncoderAvailable("h265_texture_amf")) {
			return "h265_texture_amf";
		}
		if (EncoderAvailable("obs_qsv11_hevc")) {
			return "obs_qsv11_hevc";
		}
	}
	return "obs_x264";
}

static OBSDataAutoRelease encoderSettings(const char *id, const QString &q, const QString &color)
{
	OBSDataAutoRelease s = obs_data_create();
	const bool lossless = q == "lossless";
	const int level = q == "high" ? 20 : 14;
	if (!strcmp(id, "obs_x264")) {
		obs_data_set_string(s, "rate_control", "CRF");
		obs_data_set_int(s, "crf", lossless ? 0 : level);
		obs_data_set_string(s, "preset", lossless ? "ultrafast" : "veryfast");
		obs_data_set_string(s, "profile", "");
	} else {
		obs_data_set_string(s, "rate_control", lossless ? "lossless" : "CQP");
		obs_data_set_int(s, "cqp", level);
		obs_data_set_int(s, "qpi", level);
		obs_data_set_int(s, "qpp", level);
		obs_data_set_int(s, "qpb", level);
		if (!strcmp(id, "obs_nvenc_hevc_tex")) {
			obs_data_set_string(s, "preset", "p5");
			obs_data_set_string(s, "tune", "hq");
			obs_data_set_string(s, "multipass", "disabled");
			obs_data_set_string(s, "profile", color == "P010" ? "main10" : "main");
			/* keeps the encoder from guessing at what may be thrown away */
			obs_data_set_bool(s, "lookahead", false);
		}
	}
	obs_data_set_int(s, "keyint_sec", 1); /* quick to scrub in an editor */
	return s;
}

/* separate tracks and encoders need OBS's advanced output; this carries the simple settings over */
bool rwndAdvanced(OBSBasic *main)
{
	config_t *c = main->Config();
	const std::filesystem::path folder = main->GetCurrentProfile().path;
	if (!strcmp(config_get_string(c, "Output", "Mode"), "Advanced")) {
		return false;
	}
	const char *se = get_simple_output_encoder(config_get_string(c, "SimpleOutput", "StreamEncoder"));
	OBSDataAutoRelease e = obs_data_create();
	obs_data_set_string(e, "rate_control", "CBR");
	obs_data_set_int(e, "bitrate", int(config_get_uint(c, "SimpleOutput", "VBitrate")));
	obs_data_set_int(e, "keyint_sec", 2);
	obs_data_save_json_safe(e, (folder / "streamEncoder.json").u8string().c_str(), "tmp", "bak");
	config_set_string(c, "AdvOut", "Encoder", se);
	config_set_uint(c, "AdvOut", "Track1Bitrate", config_get_uint(c, "SimpleOutput", "ABitrate"));
	config_set_string(c, "AdvOut", "RecFilePath", config_get_string(c, "SimpleOutput", "FilePath"));
	config_set_string(c, "AdvOut", "RecFormat2", config_get_string(c, "SimpleOutput", "RecFormat2"));
	config_set_bool(c, "AdvOut", "RecRB", config_get_bool(c, "SimpleOutput", "RecRB"));
	config_set_int(c, "AdvOut", "RecRBTime", config_get_int(c, "SimpleOutput", "RecRBTime"));
	config_set_int(c, "AdvOut", "TrackIndex", 1);
	config_set_string(c, "Output", "Mode", "Advanced");
	return true;
}

void RwndCleanDialog::apply()
{
	if (main->Active()) {
		return;
	}
	config_t *c = main->Config();
	const bool want = on->isChecked();
	config_set_bool(c, "RwndClean", "Enabled", want);
	if (want) {
		const QString q = quality->currentData().toString(), col = color->currentData().toString();
		const QSize s = size->currentData().toSize(), out = streamSize->currentData().toSize();
		config_set_uint(c, "RwndClean", "Width", uint64_t(s.width()));
		config_set_uint(c, "RwndClean", "Height", uint64_t(s.height()));
		config_set_string(c, "RwndClean", "Quality", QT_TO_UTF8(q));
		config_set_string(c, "RwndClean", "Format", QT_TO_UTF8(col));
		config_set_string(c, "RwndClean", "Scene", QT_TO_UTF8(scene->currentData().toString()));
		config_set_uint(c, "Video", "OutputCX", uint64_t(out.width()));
		config_set_uint(c, "Video", "OutputCY", uint64_t(out.height()));

		const std::filesystem::path folder = main->GetCurrentProfile().path;
		if (rwndAdvanced(main)) {
			/* the simple mode's recording settings don't exist here */
			if (q == "own") {
				config_set_string(c, "RwndClean", "Quality", "near");
			}
		}
		const QString use = QT_UTF8(config_get_string(c, "RwndClean", "Quality"));
		if (use != "own") {
			const char *id = encoder(use, col);
			OBSDataAutoRelease e = encoderSettings(id, use, col);
			obs_data_save_json_safe(e, (folder / "recordEncoder.json").u8string().c_str(), "tmp", "bak");
			config_set_string(c, "AdvOut", "RecType", "Standard");
			config_set_string(c, "AdvOut", "RecEncoder", id);
			config_set_int(c, "AdvOut", "RecRescaleFilter", OBS_SCALE_DISABLE);
		}

		/* where everything goes, and what each track is called in an editor */
		uint32_t used = 0;
		QStringList names[MAX_AUDIO_MIXES];
		for (const Row &r : rows) {
			if (r.gameSound) {
				OBSDataAutoRelease g = obs_data_create();
				obs_data_set_bool(g, "capture_audio", true);
				obs_source_update(r.source, g);
			}
			main->rwndClean->setShow(r.source, RwndShow::Both);
			if (r.sound) {
				obs_source_set_audio_mixers(r.source, r.tracks);
			}
			main->rwndClean->setShow(r.source, r.show);
			const uint32_t rec = r.sound && r.show != RwndShow::Stream ? obs_source_get_audio_mixers(r.source) & ~stream : 0;
			used |= rec;
			for (int t = 0; t < MAX_AUDIO_MIXES; t++) {
				if (rec & (1u << t)) {
					names[t] << QT_UTF8(obs_source_get_name(r.source));
				}
			}
		}
		if (used) {
			config_set_int(c, "AdvOut", "RecTracks", used);
			for (int t = 0; t < MAX_AUDIO_MIXES; t++) {
				if (used & (1u << t)) {
					const std::string n = "Track" + std::to_string(t + 1);
					config_set_string(c, "AdvOut", (n + "Name").c_str(), QT_TO_UTF8(names[t].join(", ").left(60)));
					config_set_uint(c, "AdvOut", (n + "Bitrate").c_str(), 320);
				}
			}
		}
	}
	config_save_safe(c, "tmp", nullptr);
	main->ResetVideo();
	main->ResetOutputs();
	main->SaveProject();
	main->UpdateRwndStatus();
	accept();
}
