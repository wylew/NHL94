/* In-between drawings for player animation, using only the original pixels and colours. */
#pragma once
#include <stdint.h>
#define NHL94_CELL 160          /* canvas for one composed player, in pixels */
#define NHL94_ORIGIN 80         /* the object's own position inside it */
#define NHL94_CELL_BYTES (NHL94_CELL * NHL94_CELL)

/* Two drawings to go between. Pixels are palette indexes, 0 is transparent; `rgb` is the palette, only used to judge
 * which pixels look alike. Drawing several steps from one pair is much cheaper than opening it again. */
typedef struct NHL94Pair NHL94Pair;
NHL94Pair *nhl94_pair_open(const uint8_t *a, const uint8_t *b, const uint8_t rgb[64][3]);
void nhl94_pair_close(NHL94Pair *p);
/* The drawing a fraction t of the way from a to b. Returns 0 if it didn't hold together and shouldn't be used. */
int nhl94_pair_draw(NHL94Pair *p, double t, uint8_t *out);
