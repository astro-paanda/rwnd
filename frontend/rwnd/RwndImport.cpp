#include "RwndImport.hpp"

#include <util/platform.h>
#include <util/util.hpp>
#include <obs.hpp>

#include <QDir>
#include <QDirIterator>
#include <QIcon>
#include <QMessageBox>
#include <QPushButton>

static QString folder(const char *name)
{
	BPtr<char> path = os_get_config_path_ptr(name);
	return QString::fromUtf8(path.Get());
}

bool RwndOfferImport()
{
	const QString from = folder("obs-studio"), to = folder("Rwnd");
	const QDir old(from + "/basic/scenes");
	if (QFileInfo::exists(to) || old.entryList({"*.json"}, QDir::Files).isEmpty()) {
		return false;
	}
	/* a kept copy so that a dismissed question isn't asked again */
	QMessageBox ask;
	ask.setWindowTitle("Rwnd");
	ask.setWindowIcon(QIcon(":/rwnd/rwnd.png"));
	ask.setIconPixmap(QIcon(":/rwnd/rwnd.png").pixmap(48, 48));
	ask.setText(QObject::tr("Bring your scenes and settings over from OBS Studio?"));
	ask.setInformativeText(QObject::tr("Rwnd makes its own copy. OBS Studio stays as it is."));
	QPushButton *yes = ask.addButton(QObject::tr("Copy them"), QMessageBox::AcceptRole);
	ask.addButton(QObject::tr("Start fresh"), QMessageBox::RejectRole);
	ask.setDefaultButton(yes);
	ask.exec();
	if (ask.clickedButton() != yes) {
		return false;
	}
	bool all = true;
	QDirIterator files(from + "/basic", QDir::Files, QDirIterator::Subdirectories);
	while (files.hasNext()) {
		const QString file = files.next();
		const QString copy = to + file.mid(from.size());
		QDir().mkpath(QFileInfo(copy).path());
		all &= QFile::copy(file, copy);
	}
	blog(all ? LOG_INFO : LOG_WARNING, "[Rwnd] Copied scenes and settings from OBS Studio%s",
	     all ? "" : ", but not every file");
	return true;
}

void RwndFinishImport(config_t *user)
{
	ConfigFile old;
	/* older versions kept these in global.ini */
	for (const char *name : {"obs-studio/user.ini", "obs-studio/global.ini"}) {
		if (old.Open(folder(name).toUtf8().constData(), CONFIG_OPEN_EXISTING) != CONFIG_SUCCESS) {
			continue;
		}
		if (!config_has_user_value(old, "Basic", "SceneCollectionFile")) {
			continue;
		}
		for (const char *key : {"Profile", "ProfileDir", "SceneCollection", "SceneCollectionFile"}) {
			if (config_has_user_value(old, "Basic", key)) {
				config_set_string(user, "Basic", key, config_get_string(old, "Basic", key));
			}
		}
		config_save_safe(user, "tmp", nullptr);
		return;
	}
}

/* fills the canvas whatever size the source turns out to be */
static obs_sceneitem_t *place(obs_scene_t *scene, const char *id, const char *name, obs_data_t *settings)
{
	OBSSourceAutoRelease source = obs_source_create(id, name, settings, nullptr);
	obs_sceneitem_t *item = source ? obs_scene_add(scene, source) : nullptr;
	obs_video_info v;
	if (item && obs_get_video_info(&v)) {
		vec2 size, zero;
		vec2_set(&size, float(v.base_width), float(v.base_height));
		vec2_zero(&zero);
		obs_sceneitem_set_pos(item, &zero);
		obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
		obs_sceneitem_set_bounds_alignment(item, OBS_ALIGN_CENTER);
		obs_sceneitem_set_bounds(item, &size);
	}
	return item;
}

void RwndFirstScene(obs_scene_t *scene)
{
#ifdef _WIN32
	/* the main monitor is the one Windows puts at 0,0 */
	OBSDataAutoRelease monitor = obs_data_create();
	OBSProperties props = obs_get_source_properties("monitor_capture");
	if (obs_property_t *list = props ? obs_properties_get(props, "monitor_id") : nullptr) {
		for (size_t i = 0; i < obs_property_list_item_count(list); i++) {
			const char *id = obs_property_list_item_string(list, i);
			const QString label = QString::fromUtf8(obs_property_list_item_name(list, i));
			if (!id || !strcmp(id, "DUMMY")) {
				continue;
			}
			if (!obs_data_has_user_value(monitor, "monitor_id") || label.contains("@ 0,0")) {
				obs_data_set_string(monitor, "monitor_id", id);
			}
		}
	}
	place(scene, "monitor_capture", "Main screen", monitor);
	/* full-screen games are captured directly, above the screen */
	OBSDataAutoRelease game = obs_data_create();
	obs_data_set_string(game, "capture_mode", "any_fullscreen");
	place(scene, "game_capture", "Game", game);
#elif defined(__linux__)
	OBSDataAutoRelease screen = obs_data_create();
	obs_data_set_int(screen, "screen", 0);
	place(scene, "xshm_input_v2", "Main screen", screen);
#else
	UNUSED_PARAMETER(scene);
#endif
}
