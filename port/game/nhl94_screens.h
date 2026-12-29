/* Widescreen for everything that isn't live play: title, setup, matchups, stats, scoreboard. Only reads. */
#pragma once
#include <stdint.h>
struct GVDP;
/* Call at line 0. Returns whether the screen showing is one we know how to widen. */
int nhl94_screen_begin(const struct GVDP *v, int native_w);
/* Fills the space on both sides of a line. `native` is the game's own picture of it, already in the middle of `out`. */
void nhl94_screen_sides(const struct GVDP *v, int line, const uint32_t *native, int native_w, uint32_t *out, int width);
