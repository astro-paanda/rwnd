/* Rwnd: brings scenes and settings over from OBS Studio, and makes the first scene. GPL-2.0-or-later. */
#pragma once

#include <util/config-file.h>
#include <obs.h>

/* asks once, the first time Rwnd runs on a PC that has OBS Studio settings; true when they were copied */
bool RwndOfferImport();
/* picks the same profile and scene collection that OBS Studio had open */
void RwndFinishImport(config_t *user);
void RwndFirstScene(obs_scene_t *scene);
