#pragma once
#include <stdint.h>
/* Original 3x "HD" rink art and the 3x present pass (see nhl94_hdrink.c). */
typedef struct {
    const uint8_t  *layer;   /* winning layer: 0 bg, 1 plane B, 2 plane A, 3 sprite, 4 overlay */
    const uint8_t  *bpal;    /* plane B palette line */
    const uint8_t  *bglay;   /* layer that shows with sprites removed */
    const uint32_t *sprcol;  /* sprite colour where a sprite won, else 0 */
    const uint32_t *bgcol;   /* colour that shows with sprites removed */
    int stride;
} NHL94HdLayers;
void nhl94_hd_bake(void);
int  nhl94_hd_ready(void);
int  nhl94_hd_present(const uint32_t *native, int w, int h, int stride, const NHL94HdLayers *L,
                      int pad, int hb, int vb, int keep_logo, int hd_rink, int smooth_sprites,
                      uint32_t *out);
