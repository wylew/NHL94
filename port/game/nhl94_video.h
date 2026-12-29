#pragma once
#include "game_video.h"
extern const GameVideo nhl94_video;
/* Poll the developer-overlay hotkeys; call once per host frame. */
void nhl94_dev_frame(void);
void nhl94_video_dump_vdp(const char *path);
