/* nhl94_picture.h: turns an ordinary picture into one the console can show. */
#pragma once
#include <stdint.h>
typedef struct { int w, h; uint8_t *rgba; } Picture;
/* Fits it into out, w x h: 0 where it's clear, else first, first + 1 ... Fills color[] from color[given] up to color[colors - 1] with
 * the best choices for it; the ones before are kept as they are and used too. given == colors only uses what's there. */
void nhl94_picture_fit(const Picture *p, uint8_t *out, int w, int h, uint16_t *color, int given, int colors, int first);
