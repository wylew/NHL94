/* nhl94_league.h: puts another league's teams into the original cartridge's data, in memory, before the game starts. */
#pragma once
#include <stddef.h>
#include <stdint.h>
/* rom: the 4 MB the game sees, holding the 1 MB cartridge. text[]: the league's five files. Returns the number of teams, or 0
 * with the reason in why, and then the ROM is untouched. */
enum { LEAGUE_TEAMS, LEAGUE_COLORS, LEAGUE_GOALIES, LEAGUE_PLAYERS, LEAGUE_LINES, LEAGUE_FILES };
extern const char *const nhl94_league_files[LEAGUE_FILES];
int nhl94_league_apply(uint8_t *rom, const char *const text[LEAGUE_FILES], char *why, size_t why_size);
