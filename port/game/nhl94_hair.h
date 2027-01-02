/* Ponytails and face cages, painted into the cartridge's drawings of the skaters. */
#pragma once
#include <stdint.h>
enum { HAIR_NONE, HAIR_BLONDE, HAIR_BROWN, HAIR_BLACK, HAIR_COLORS };
/* Paints them into the art in the ROM's copy in memory. The hair is in the stick's color there, which is what a console would show. */
void nhl94_hair_paint(uint8_t *rom);
/* Whether a dot of the sprites' art is hair: at is its place after the first tile, counting two dots a byte. */
extern uint8_t nhl94_hair_dots[]; extern int nhl94_has_hair;
static inline int nhl94_is_hair(uint32_t at) { return nhl94_hair_dots[at >> 3] >> (at & 7) & 1; }
/* Each player's, by team and place on the roster. */
extern uint8_t nhl94_hair_of[28][26];
