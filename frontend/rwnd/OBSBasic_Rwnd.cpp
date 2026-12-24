/* Rwnd: puts Rwnd's header, control bar, docks and chat into the OBS main window.
 * GPL-2.0-or-later. */
#include "RwndChat.hpp"
#include "RwndClean.hpp"
#include "RwndCleanDialog.hpp"
#include "RwndMoments.hpp"
#include "RwndOutputs.hpp"
#include "RwndRewindWindow.hpp"
#include "RwndSession.hpp"
#include "RwndSetup.hpp"
#include "RwndUi.hpp"
#include "RwndUpdate.hpp"
#include "RwndWrapUp.hpp"

#include <docks/OBSDock.hpp>
#include <widgets/AudioMixer.hpp>
#include <widgets/OBSBasic.hpp>
#ifdef BROWSER_AVAILABLE
#include <docks/BrowserDock.hpp>
#endif

#include <qt-wrappers.hpp>
#include <util/platform.h>

#include <QActionGroup>
#include <QButtonGroup>
#include <QDateTime>
#include <QHBoxLayout>
#include <QDesktopServices>
#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QProcess>

#ifdef BROWSER_AVAILABLE
extern bool cef_js_avail;
struct QCef;
extern QCef *cef;
#endif

static QString clock(qint64 s)
{
	return QString("%1:%2:%3").arg(s / 3600, 2, 10, QChar('0')).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

static QIcon dot(bool stop)
{
	QPixmap px(36, 36);
	px.fill(Qt::transparent);
	QPainter p(&px);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(Qt::white);
	if (stop) {
		p.drawRoundedRect(QRectF(9, 9, 18, 18), 4, 4);
	} else {
		p.drawEllipse(QRectF(9, 9, 18, 18));
	}
	return QIcon(px);
}

void OBSBasic::InitRwnd()
{
	setProperty("class", "rwnd");
	RwndRewind::registerOutput();
	rwndClean = new RwndClean(this);
	rwndSession = new RwndSession(this);
	rwndOutputs = new RwndOutputs(this);

	/* ---------- header, with every OBS menu under one button ---------- */
	layout()->setMenuBar(nullptr);
	rwndHeader = new RwndHeader(this, ui->actionMainUndo, ui->actionMainRedo);
	ui->menubar->setParent(rwndHeader);
	ui->menubar->hide();
	setMenuWidget(rwndHeader);

	auto all = new QMenu(this);
	for (QAction *a : ui->menubar->actions()) {
		all->addAction(a);
	}
	all->addSeparator();
	QAction *camera = all->addAction(tr("Virtual camera"), this, &OBSBasic::VirtualCamActionTriggered);
	camera->setCheckable(true);
	camera->setVisible(false);
	connect(this, &OBSBasic::VirtualCamEnabled, camera, [camera] { camera->setVisible(true); });
	connect(this, &OBSBasic::VirtualCamStarted, camera, [camera] { camera->setChecked(true); });
	connect(this, &OBSBasic::VirtualCamStopped, camera, [camera] { camera->setChecked(false); });
	connect(camera, &QAction::triggered, camera, [camera] { camera->setChecked(!camera->isChecked()); });
	rwndHeader->more->setMenu(all);

	connect(rwndHeader->add, &QPushButton::clicked, ui->actionAddSource, &QAction::trigger);
	connect(rwndHeader->setup, &QPushButton::clicked, this, [this] { RwndSetup(this).exec(); });
	connect(rwndHeader->studio, &QToolButton::clicked, this, &OBSBasic::TogglePreviewProgramMode);
	connect(this, &OBSBasic::PreviewProgramModeChanged, rwndHeader->studio, &QToolButton::setChecked);
	connect(rwndHeader->preview, &QToolButton::clicked, this, &OBSBasic::TogglePreview);
	connect(rwndHeader->full, &QToolButton::clicked, ui->actionFullscreenInterface, &QAction::trigger);
	connect(rwndHeader->settings, &QToolButton::clicked, this, &OBSBasic::on_action_Settings_triggered);

	/* ---------- the controls under the preview ---------- */
	ui->verticalLayout->setContentsMargins(0, 0, 4, 4);
	setContentsMargins(10, 0, 8, 10);
	ui->verticalLayout->setSpacing(8);
	/* one card for the picture: the selected source's row on top, the preview under it */
	auto stage = new QFrame(ui->centralwidget);
	stage->setObjectName("rwndStage");
	auto stack = new QVBoxLayout(stage);
	stack->setContentsMargins(0, 0, 0, 0);
	stack->setSpacing(0);
	ui->verticalLayout->removeWidget(ui->contextContainer);
	ui->verticalLayout->removeWidget(ui->canvasEditor);
	stack->addWidget(ui->contextContainer);
	stack->addWidget(ui->canvasEditor, 1);
	ui->verticalLayout->insertWidget(0, stage, 1);
	rwndNotice = new RwndNotice(ui->centralwidget);
	ui->verticalLayout->insertWidget(0, rwndNotice);
	ui->canvasEditor->setAttribute(Qt::WA_StyledBackground);
	ui->previewLayout->setContentsMargins(8, 8, 8, 4);
	rwndBar = new RwndBar(ui->centralwidget);
	ui->verticalLayout->insertWidget(ui->verticalLayout->indexOf(stage) + 1, rwndBar);
	RwndBar *b = rwndBar;
	b->rec->setIcon(dot(false));

	connect(b->rec, &QPushButton::clicked, this, &OBSBasic::RecordActionTriggered);
	connect(b->pause, &QPushButton::clicked, this, &OBSBasic::RecordPauseToggled);
	connect(b->split, &QPushButton::clicked, this, [] { obs_frontend_recording_split_file(); });
	connect(b->shot, &QPushButton::clicked, this, &OBSBasic::ScreenshotScene);
	connect(b->replay, &QPushButton::clicked, this, &OBSBasic::ReplayBufferActionTriggered);
	connect(b->save, &QPushButton::clicked, this, &OBSBasic::ReplayBufferSave);
	connect(b->look_, &QPushButton::clicked, this, &OBSBasic::RwndOpenRewind);
	connect(b->mark, &QPushButton::clicked, rwndSession, &RwndSession::mark);
	auto lengths = new QMenu(b);
	for (const auto &[seconds, text] : {std::pair{30, tr("Save the last 30 seconds")}, std::pair{60, tr("Save the last minute")},
					    std::pair{120, tr("Save the last 2 minutes")}, std::pair{300, tr("Save the last 5 minutes")},
					    std::pair{600, tr("Save the last 10 minutes")}}) {
		lengths->addAction(text, this, [this, seconds = seconds] { RwndSaveLast(seconds); });
	}
	b->save->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(b->save, &QWidget::customContextMenuRequested, lengths,
		[b, lengths] { lengths->popup(b->save->mapToGlobal(QPoint(0, -lengths->sizeHint().height()))); });
	connect(b->lengths, &QPushButton::clicked, lengths,
		[b, lengths] { lengths->popup(b->save->mapToGlobal(QPoint(0, -lengths->sizeHint().height()))); });
	connect(rwndSession, &RwndSession::wrapUp, this, [this](const QStringList &files) {
		rwndNotice->show(files.size() == 1 ? tr("You recorded one file.") : tr("You recorded %1 files.").arg(files.size()),
				 tr("Go through them"), [this, files] { (new RwndWrapUp(this, files))->show(); });
	});
	connect(b->live, &QPushButton::clicked, this, &OBSBasic::StreamActionTriggered);

	connect(b->clean, &QPushButton::clicked, this, [this] { RwndCleanDialog(this).exec(); });
	connect(rwndClean, &RwndClean::changed, this, &OBSBasic::RwndCleanChanged);
	connect(this, &OBSBasic::RecordingStopped, this, &OBSBasic::RwndRecordingEnded, Qt::QueuedConnection);
	connect(this, &OBSBasic::ReplayBufStopped, this, &OBSBasic::RwndRecordingEnded, Qt::QueuedConnection);

	/* which picture the preview shows */
	auto see = new QFrame(ui->previewXContainer);
	see->setObjectName("rwndSee");
	auto sides = new QHBoxLayout(see);
	sides->setContentsMargins(0, 0, 0, 0);
	sides->setSpacing(2);
	auto group = new QButtonGroup(see);
	for (const int which : {0, 1, 2}) {
		const bool recording = which == 1;
		auto side = new QToolButton(see);
		side->setText(which == 2 ? tr("Vertical") : recording ? tr("Recording") : tr("Stream"));
		side->setToolTip(which == 2  ? tr("See the vertical version")
				 : recording ? tr("See what the recording gets")
					     : tr("See what viewers get"));
		side->setCheckable(true);
		side->setChecked(!which);
		group->addButton(side);
		sides->addWidget(side);
		connect(side, &QToolButton::clicked, this, [this, which] {
			rwndClean->watch(which == 1);
			rwndOutputs->look(which == 2);
			ui->preview->setAttribute(Qt::WA_TransparentForMouseEvents, which == 2);
		});
		if (which == 1) {
			rwndRecSide = side;
		} else if (which == 2) {
			rwndTall = side;
		} else {
			rwndStreamSide = side;
		}
	}
	ui->previewXContainer->layout()->addWidget(see);
	see->hide();
	rwndSee = see;

	auto delayed = new QMenu(b);
	QAction *again = delayed->addAction(tr("Go live"), this, &OBSBasic::StartStreaming);
	QAction *end = delayed->addAction(tr("End stream"), this, &OBSBasic::StopStreaming);
	delayed->addAction(tr("End now, without the delay"), this, &OBSBasic::ForceStopStreaming);

	connect(this, &OBSBasic::StreamingPreparing, b, [b] {
		b->live->setEnabled(false);
		b->live->setText(tr("Getting ready"));
	});
	connect(this, &OBSBasic::StreamingStarting, b, [b] { b->live->setText(tr("Connecting")); });
	connect(this, &OBSBasic::StreamingStarted, b, [=](bool withDelay) {
		b->live->setEnabled(true);
		b->live->setText(tr("End stream"));
		RwndBar::look(b->live, "on");
		if (withDelay) {
			b->live->setMenu(delayed);
			again->setVisible(false);
			end->setVisible(true);
		}
	});
	connect(this, &OBSBasic::StreamingStopping, b, [b] { b->live->setText(tr("Ending")); });
	connect(this, &OBSBasic::StreamingStopped, b, [=](bool withDelay) {
		b->live->setEnabled(true);
		b->live->setText(tr("Go live"));
		RwndBar::look(b->live, "");
		b->live->setMenu(withDelay ? delayed : nullptr);
		again->setVisible(true);
		end->setVisible(false);
	});

	connect(this, &OBSBasic::RecordingStarted, b, [=](bool pausable) {
		b->rec->setIcon(dot(true));
		b->rec->setText(tr("Stop"));
		RwndBar::look(b->rec, "on");
		b->pause->setVisible(pausable);
		OBSDataAutoRelease s = outputHandler && outputHandler->fileOutput ? obs_output_get_settings(outputHandler->fileOutput) : nullptr;
		b->split->setVisible(s && obs_data_get_bool(s, "split_file"));
		UpdateRwndStatus();
	});
	auto paused = [b](bool on) {
		b->pause->setText(on ? tr("Resume") : tr("Pause"));
		b->pause->setIcon(rwnd::icon(on ? "play" : "pause", QColor(0xec, 0xec, 0xf0)));
		b->split->setEnabled(!on);
	};
	connect(this, &OBSBasic::RecordingPaused, b, [paused] { paused(true); });
	connect(this, &OBSBasic::RecordingUnpaused, b, [paused] { paused(false); });
	connect(this, &OBSBasic::RecordingStopping, b, [b] { b->rec->setText(tr("Saving")); });
	connect(this, &OBSBasic::RecordingStopped, b, [=] {
		b->rec->setIcon(dot(false));
		b->rec->setText(tr("Record"));
		RwndBar::look(b->rec, "");
		b->pause->hide();
		b->split->hide();
		paused(false);
		UpdateRwndStatus();
	});

	auto saving = [this, b](bool on) {
		b->save->setEnabled(on);
		RwndBar::look(b->replay, on ? "on" : "");
		const bool adv = !strcmp(config_get_string(activeConfiguration, "Output", "Mode"), "Advanced");
		const int n = int(config_get_int(activeConfiguration, adv ? "AdvOut" : "SimpleOutput", "RecRBTime"));
		b->save->setText(n % 60 ? tr("Save last %1 s").arg(n) : tr("Save last %1 min").arg(n / 60));
		b->lengths->setEnabled(on);
		b->look_->setEnabled(on);
		const int keeps = int(config_get_int(activeConfiguration, "RwndSession", "Minutes"));
		b->replay->setToolTip(on ? tr("Rwnd is keeping the last %1 minutes. Press to stop.").arg(keeps)
					 : tr("Keep the last %1 minutes on disk, ready to save").arg(keeps));
		b->save->setToolTip(on ? tr("Save what just happened") : tr("Turn Rewind on first"));
	};
	connect(this, &OBSBasic::ReplayBufStarted, b, [saving] { saving(true); });
	connect(this, &OBSBasic::ReplayBufStopped, b, [saving] { saving(false); });
	connect(this, &OBSBasic::ReplayBufEnabled, b, [saving, b, this](bool on) {
		b->replay->setVisible(on);
		b->save->setVisible(on);
		b->lengths->setVisible(on);
		b->look_->setVisible(on);
		saving(ReplayBufferActive());
	});
	b->replay->hide();
	b->save->hide();
	b->lengths->hide();
	b->look_->hide();

	/* ---------- docks ---------- */
	setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
	ui->scenesDock->setWindowTitle(tr("Scenes"));
	ui->sourcesDock->setWindowTitle(tr("Sources"));
	ui->mixerDock->setWindowTitle(tr("Audio"));

	auto scenes = new RwndDockTitle(ui->scenesDock, true);
	connect(scenes->button("plus", tr("Add a scene")), &QToolButton::clicked, ui->actionAddScene, &QAction::trigger);
	connect(scenes->button("more", tr("Scene options")), &QToolButton::clicked, this, [this] {
		QListWidgetItem *item = ui->scenes->currentItem();
		on_scenes_customContextMenuRequested(item ? ui->scenes->visualItemRect(item).center() : QPoint(-1, -1));
	});
	ui->scenesDock->setTitleBarWidget(scenes);

	auto sources = new RwndDockTitle(ui->sourcesDock, true);
	connect(sources->button("plus", tr("Add a source")), &QToolButton::clicked, ui->actionAddSource, &QAction::trigger);
	connect(sources->button("more", tr("Source options")), &QToolButton::clicked, this,
		[this] { CreateSourcePopupMenu(GetTopSelectedSourceItem(), false); });
	ui->sourcesDock->setTitleBarWidget(sources);

	auto audio = new RwndDockTitle(ui->mixerDock, true);
	connect(audio->button("gear", tr("Tracks, sync and volume for every source")), &QToolButton::clicked,
		ui->actionAdvAudioProperties, &QAction::trigger);
	connect(audio->button("more", tr("Audio options")), &QToolButton::clicked, this, [this] {
		if (auto mixer = qobject_cast<AudioMixer *>(ui->mixerDock->widget())) {
			mixer->showMixerContextMenu();
		}
	});
	ui->mixerDock->setTitleBarWidget(audio);

	auto side = [this](const char *id, const QString &title) {
		auto dock = new OBSDock(title, this);
		dock->setObjectName(id);
		dock->setAllowedAreas(Qt::AllDockWidgetAreas);
		dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
				  QDockWidget::DockWidgetFloatable);
		addDockWidget(Qt::RightDockWidgetArea, dock);
		return dock;
	};
	rwndChatDock = side("rwndChatDock", tr("Chat"));
	rwndMomentsDock = side("rwndMomentsDock", tr("Moments"));

	rwndChat = new RwndChat(rwndChatDock);
	rwndChatDock->setWidget(rwndChat);
	auto chat = new RwndDockTitle(rwndChatDock, false);
	auto chatMenu = new QMenu(chat);
	QToolButton *chatMore = chat->button("more", tr("Chat options"));
	chatMore->setPopupMode(QToolButton::InstantPopup);
	chatMore->setMenu(chatMenu);
	connect(chatMenu, &QMenu::aboutToShow, this, [this, chatMenu] {
		chatMenu->clear();
		rwndChat->fillMenu(chatMenu);
	});
	rwndChatDock->setTitleBarWidget(chat);
	connect(rwndChat, &RwndChat::popOut, this, [this](const QString &title, const QString &url) {
#ifdef BROWSER_AVAILABLE
		if (cef) {
			for (qsizetype i = 0; i < extraBrowserDocks.size(); i++) {
				if (extraBrowserDockTargets[i] == url) {
					extraBrowserDocks[i]->setVisible(true);
					extraBrowserDocks[i]->raise();
					return;
				}
			}
			AddExtraBrowserDock(title, url, {}, true);
			SaveExtraBrowserDocks();
			return;
		}
#endif
		UNUSED_PARAMETER(title);
		QDesktopServices::openUrl(QUrl(url));
	});

	rwndMoments = new RwndMoments(rwndMomentsDock);
	rwndMomentsDock->setWidget(rwndMoments);
	auto moments = new RwndDockTitle(rwndMomentsDock, false);
	connect(moments->button("scenes", tr("Open the recordings folder")), &QToolButton::clicked, rwndMoments,
		&RwndMoments::openFolder);
	QToolButton *momentsMore = moments->button("more", tr("Recording options"));
	auto momentsMenu = new QMenu(moments);
	momentsMenu->addAction(tr("Refresh"), rwndMoments, &RwndMoments::refresh);
	momentsMenu->addAction(ui->actionRemux);
	momentsMenu->addAction(tr("Recording settings"), this, &OBSBasic::on_action_Settings_triggered);
	momentsMore->setPopupMode(QToolButton::InstantPopup);
	momentsMore->setMenu(momentsMenu);
	rwndMomentsDock->setTitleBarWidget(moments);

	/* ---------- the status line ---------- */
	rwndTimer = new QTimer(this);
	connect(rwndTimer, &QTimer::timeout, this, &OBSBasic::UpdateRwndStatus);
	rwndTimer->start(1000);
}

/* once settings, scenes and outputs exist */
void OBSBasic::StartRwnd()
{
	rwndChat->start();
	rwndSession->start();
	RwndCleanChanged();
	ui->preview->setFocus();
	UpdateRwndStatus();
	RwndCheck(false);
}

void OBSBasic::RwndSaved(const QString &file)
{
	rwndSession->addFile(file);
	rwndSession->play(0);
	RwndMessage(tr("Saved %1.").arg(QFileInfo(file).completeBaseName()));
}

void OBSBasic::RwndSaveLast(int seconds)
{
	if (RwndRewind *r = RwndRewind::current()) {
		r->saveLast(seconds);
	} else {
		rwndSession->play(1);
		RwndMessage(tr("Turn on Rewind first."));
	}
}

void OBSBasic::RwndOpenRewind()
{
	if (!rwndRewindWindow) {
		rwndRewindWindow = new RwndRewindWindow(this);
	}
	rwndRewindWindow->show();
	rwndRewindWindow->raise();
	rwndRewindWindow->activateWindow();
}

/* the buffer reads its length when it saves, so a change counts at once */
void OBSBasic::RwndSaveLength()
{
	const bool adv = !strcmp(config_get_string(activeConfiguration, "Output", "Mode"), "Advanced");
	const int n = int(config_get_int(activeConfiguration, adv ? "AdvOut" : "SimpleOutput", "RecRBTime"));
	if (outputHandler && outputHandler->replayBuffer) {
		OBSDataAutoRelease s = obs_output_get_settings(outputHandler->replayBuffer);
		obs_data_set_int(s, "max_time_sec", n);
	}
	emit ReplayBufEnabled(outputHandler && outputHandler->replayBuffer);
}

void OBSBasic::RwndRecordingEnded()
{
	if (!outputHandler || (!outputHandler->RecordingActive() && !outputHandler->ReplayBufferActive())) {
		rwndClean->end();
	}
}

void OBSBasic::RwndCleanChanged()
{
	const bool on = rwndClean->on();
	RwndBar::look(rwndBar->clean, !on ? "" : rwndClean->blocked().isEmpty() ? "on" : "bad");
	const auto &places = rwndOutputs->all();
	const bool tall = config_get_bool(activeConfiguration, "RwndTall", "Record") ||
			  std::any_of(places.begin(), places.end(), [](const RwndPlace &p) { return p.on && p.vertical; });
	rwndSee->setVisible(on || tall);
	rwndRecSide->setVisible(on);
	rwndTall->setVisible(tall);
	if ((!tall && rwndOutputs->lookedAt()) || (!on && rwndRecSide->isChecked())) {
		rwndStreamSide->click();
	}
	if (!on && rwndClean->watched()) {
		rwndClean->watch(false);
	}
	UpdateRwndStatus();
}

QMenu *OBSBasic::RwndShowMenu(QWidget *parent, obs_source_t *source)
{
	auto menu = new QMenu(parent);
	auto group = new QActionGroup(menu);
	const RwndShow now = RwndClean::show(source);
	const QList<QPair<QString, RwndShow>> choices{{tr("Stream and recording"), RwndShow::Both},
						      {tr("Stream only"), RwndShow::Stream},
						      {tr("Recording only"), RwndShow::Recording}};
	const std::string uuid = obs_source_get_uuid(source);
	for (const auto &[text, show] : choices) {
		QAction *a = menu->addAction(text);
		a->setCheckable(true);
		a->setChecked(show == now);
		group->addAction(a);
		connect(a, &QAction::triggered, this, [this, uuid, now, show = show] {
			auto set = [this](const std::string &id, RwndShow to) {
				OBSSourceAutoRelease s = obs_get_source_by_uuid(id.c_str());
				if (s) {
					rwndClean->setShow(s, to);
				}
			};
			if (now == show) {
				return;
			}
			set(uuid, show);
			undo_s.add_action(tr("where a source shows"), [set, now](const std::string &id) { set(id, now); },
					  [set, show](const std::string &id) { set(id, show); }, uuid, uuid);
			if (!rwndClean->on()) {
				RwndMessage(tr("Turn on Clean to give the recording its own picture."));
			}
		});
	}
	return menu;
}

void OBSBasic::RwndLayout()
{
	addDockWidget(Qt::BottomDockWidgetArea, ui->scenesDock);
	splitDockWidget(ui->scenesDock, ui->sourcesDock, Qt::Horizontal);
	splitDockWidget(ui->sourcesDock, ui->mixerDock, Qt::Horizontal);
	addDockWidget(Qt::RightDockWidgetArea, rwndChatDock);
	tabifyDockWidget(rwndChatDock, rwndMomentsDock);
	for (QDockWidget *d : QList<QDockWidget *>{ui->scenesDock, ui->sourcesDock, ui->mixerDock, rwndChatDock, rwndMomentsDock}) {
		d->setFloating(false);
		d->setVisible(true);
	}
	ui->transitionsDock->setVisible(false);
	controlsDock->setVisible(false);
	statsDock->setVisible(false);
	statsDock->setFloating(true);
	rwndChatDock->raise();
	const int side = std::clamp(width() * 24 / 100, 300, 420);
	const int each = (width() - side) / 3, tall = std::clamp(height() * 27 / 100, 200, 340);
	resizeDocks({rwndChatDock}, {side}, Qt::Horizontal);
	resizeDocks({ui->scenesDock, ui->sourcesDock, ui->mixerDock}, {each, each, each}, Qt::Horizontal);
	resizeDocks({ui->scenesDock, ui->sourcesDock, ui->mixerDock}, {tall, tall, tall}, Qt::Vertical);
}

void OBSBasic::RwndMessage(const QString &text)
{
	rwndNote = text;
	rwndNoteUntil = QDateTime::currentMSecsSinceEpoch() + 5000;
	UpdateRwndStatus();
}

void OBSBasic::UpdateRwndStatus()
{
	if (!rwndHeader || !outputHandler) {
		return;
	}
	if (const char *folder = GetCurrentOutputPath()) {
		rwndMoments->setFolder(QT_UTF8(folder));
	}
	if (QDateTime::currentMSecsSinceEpoch() < rwndNoteUntil) {
		rwndHeader->setStatus(rwndNote);
		return;
	}
	obs_video_info v = {};
	obs_get_video_info(&v);
	const double fps = v.fps_den ? double(v.fps_num) / v.fps_den : 60;
	QStringList parts;

	obs_output_t *file = outputHandler->fileOutput, *stream = outputHandler->streamOutput;
	const bool recording = file && obs_output_active(file), live = stream && obs_output_active(stream);
	if (recording) {
		parts << (obs_output_paused(file) ? tr("Paused ") : tr("Recording ")) +
				 clock(qint64(obs_output_get_total_frames(file) / fps));
		parts << QLocale().formattedDataSize(obs_output_get_total_bytes(file), 1, QLocale::DataSizeTraditionalFormat);
		const uint64_t left = os_get_free_disk_space(GetCurrentOutputPath());
		parts << tr("%1 free").arg(QLocale().formattedDataSize(left, 0, QLocale::DataSizeTraditionalFormat));
		OBSDataAutoRelease s = obs_output_get_settings(file);
		const char *path = obs_data_get_string(s, "path");
		rwndMoments->setBusy(QT_UTF8(path && *path ? path : obs_data_get_string(s, "url")));
	} else {
		rwndMoments->setBusy({});
	}
	if (live) {
		const uint64_t bytes = obs_output_get_total_bytes(stream);
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		if (!rwndLiveSince) {
			rwndLiveSince = now;
		}
		if (rwndLiveAt && now - rwndLiveAt >= 900) {
			rwndKbps = bytes > rwndLiveBytes ? int((bytes - rwndLiveBytes) * 8 / (now - rwndLiveAt)) : 0;
			rwndLiveAt = now;
			rwndLiveBytes = bytes;
		} else if (!rwndLiveAt) {
			rwndLiveAt = now;
			rwndLiveBytes = bytes;
		}
		parts << tr("Live ") + clock((now - rwndLiveSince) / 1000);
		parts << QLocale().toString(rwndKbps) + " kbps";
		if (const auto &also = rwndOutputs->live(); !also.empty()) {
			const auto n = std::count_if(also.begin(), also.end(),
						     [](const auto &x) { return x->state == RwndOutputs::On; });
			parts << tr("%1 of %2 places").arg(n + 1).arg(also.size() + 1);
		}
		if (const int lost = obs_output_get_frames_dropped(stream)) {
			parts << tr("%1 frames dropped").arg(lost);
		}
	} else {
		rwndLiveSince = rwndLiveAt = 0;
	}
	if (parts.isEmpty()) {
		parts << tr("Ready");
	}
	const bool clean = rwndClean->on() && rwndClean->blocked().isEmpty();
	if (!recording && !live && clean) {
		const QSize s = rwndClean->size();
		parts << tr("Recording %1 × %2").arg(s.width()).arg(s.height());
		parts << tr("Stream %1 × %2").arg(v.output_width).arg(v.output_height);
		parts << tr("%1 fps").arg(QLocale().toString(fps, 'g', 4));
	} else if (!(recording && live)) {
		const QSize s = recording && clean ? rwndClean->size() : QSize(v.output_width, v.output_height);
		parts << QString("%1 × %2").arg(s.width()).arg(s.height());
		parts << tr("%1 fps").arg(QLocale().toString(fps, 'g', 4));
	}
	obs_encoder_t *encoder = recording ? obs_output_get_video_encoder(file) : live ? obs_output_get_video_encoder(stream) : nullptr;
	if (encoder && !(recording && live)) {
		parts << QT_UTF8(obs_encoder_get_display_name(obs_encoder_get_id(encoder)));
	}
	/* trouble the recording would show */
	const uint32_t missed = obs_get_lagged_frames(), total = obs_get_total_frames();
	if (total > rwndFrames && missed - rwndMissed > (total - rwndFrames) / 20) {
		parts << tr("Graphics card is overloaded");
	}
	rwndFrames = total;
	rwndMissed = missed;
	rwndHeader->setStatus(parts.join("  ·  "));
}

void OBSBasic::RwndCheck(bool asked)
{
	if (rwndUpdate && rwndUpdate->isRunning()) {
		return;
	}
	if (!asked && !config_get_bool(App()->GetAppConfig(), "General", "EnableAutoUpdates")) {
		return;
	}
	delete rwndUpdate;
	rwndUpdate = new RwndUpdate(this);
	connect(rwndUpdate, &RwndUpdate::none, this, [this, asked](const QString &error) {
		if (asked) {
			RwndMessage(error.isEmpty() ? tr("Rwnd is up to date.") : error);
		}
	});
	connect(rwndUpdate, &RwndUpdate::found, this, [this](const QString &version, const QString &url, const QString &digest) {
		QPushButton *b = rwndHeader->update;
		b->setText(tr("Update to %1").arg(version));
		b->setEnabled(true);
		b->show();
		b->disconnect(this);
		connect(b, &QPushButton::clicked, this, [this, b, version, url, digest] {
#ifndef _WIN32
			UNUSED_PARAMETER(digest);
			UNUSED_PARAMETER(version);
			QDesktopServices::openUrl(QUrl("https://github.com/" RWND_REPO "/releases/latest"));
#else
			if (Active()) {
				RwndMessage(tr("Stop recording and streaming first, then update."));
				return;
			}
			b->setEnabled(false);
			delete rwndUpdate;
			rwndUpdate = new RwndUpdate(this, url, digest);
			connect(rwndUpdate, &RwndUpdate::progress, b, [b](int p) { b->setText(tr("Downloading %1%").arg(p)); });
			connect(rwndUpdate, &RwndUpdate::none, this, [this, b, version](const QString &error) {
				b->setText(tr("Update to %1").arg(version));
				b->setEnabled(true);
				RwndMessage(error);
			});
			connect(rwndUpdate, &RwndUpdate::ready, this, [this, b, version](const QString &path) {
				/* a recording may have started while it downloaded */
				if (Active()) {
					b->setText(tr("Update to %1").arg(version));
					b->setEnabled(true);
					RwndMessage(tr("Stop recording and streaming first, then update."));
				} else if (QProcess::startDetached(path, {"/S", "/UPDATE"})) {
					close();
				} else {
					b->setEnabled(true);
					RwndMessage(tr("Couldn’t start the installer."));
				}
			});
			rwndUpdate->start();
#endif
		});
	});
	rwndUpdate->start();
}
