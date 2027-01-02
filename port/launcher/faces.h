// faces.h: a player's photo, with her face the same size and in the same place as everyone's.
#pragma once
#include <cstdint>
enum { FACE_SIZE = 240, FACE_NONE = 0, FACE_POOR = 1, FACE_GOOD = 2 };
// Pixels are 0xAARRGGBB. Writes FACE_SIZE x FACE_SIZE of them, unless there's no face. POOR: it's small, or she's looking away.
int face_fit(const uint32_t *pixels, int w, int h, uint32_t *out);
