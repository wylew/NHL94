/* nhl94_league.h: puts another league's teams into the original cartridge's data, in memory, before the game starts. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "nhl94_picture.h"
/* rom: the 4 MB the game sees, holding the 1 MB cartridge. text[]: the league's five files. Returns the number of teams, or 0
 * with the reason in why, and then the ROM is untouched. picture finds one of the player's own pictures, or returns 0; it can be NULL. The
 * names are title, logos/SEA, logos/SEA-ice for one made for centre ice, and photos/SEA-25 by jersey number. We free its pixels. */
enum { LEAGUE_TEAMS, LEAGUE_COLORS, LEAGUE_GOALIES, LEAGUE_PLAYERS, LEAGUE_LINES, LEAGUE_FILES };
extern const char *const nhl94_league_files[LEAGUE_FILES];
int nhl94_league_apply(uint8_t *rom, const char *const text[LEAGUE_FILES], int (*picture)(const char *name, Picture *out), char *why, size_t why_size);
/* Makes what nhl94_league_apply left in rom into a file of its own, for other emulators: its header and sums, and how long it is. */
enum { LEAGUE_ROM_SIZE = 0x200000 };
void nhl94_league_finish(uint8_t *rom);
/* The title painting, 224 rows of nhl94_title_w dots by their place in the palette, or NULL when it's the cartridge's. */
extern uint8_t *nhl94_title_art; extern int nhl94_title_w;
