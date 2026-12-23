/* Rwnd: one source for each app that makes sound. GPL-2.0-or-later. */
#pragma once

#include <obs.hpp>

#include <QString>
#include <vector>

struct RwndSoundApp {
	QString exe, name;
	OBSSource source; /* when Rwnd already takes its sound */
};

namespace RwndSound {
bool possible();
/* apps with sound right now, and those that were added before */
std::vector<RwndSoundApp> apps();
OBSSource add(const QString &exe, const QString &name);
void remove(obs_source_t *source);
/* stands for whichever game is open, so its volume and track outlive the game */
inline const QString gameExe = "*game*";
void follow(const QString &exe);
bool isApp(obs_source_t *source);
QString exeOf(obs_source_t *source);
/* called for every source while a scene collection loads */
void keep(obs_source_t *source);
} // namespace RwndSound
