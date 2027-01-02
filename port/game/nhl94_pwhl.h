/* nhl94_pwhl.h: the PWHL, as the game and the launcher both get it. Needs nhl94_league_data.h, which player/CMakeLists.txt makes. */
#pragma once
#include <stdint.h>
/* Puts the PWHL into the 4 MB the game sees, which hold the cartridge. dir is where its saves are. Returns the number of teams, or 0 if it
 * couldn't, and then stderr says why. logos and photos become how many of the teams and players have their own. */
int nhl94_pwhl_apply(uint8_t *rom, const char *dir, int *logos, int *photos);
/* Makes a ROM file of it for other Genesis emulators, from the cartridge's file. */
enum { PWHL_SAVED, PWHL_NOT_CARTRIDGE, PWHL_NOT_WRITTEN };
int nhl94_pwhl_save(const char *cartridge, const char *dir, const char *to, int *logos, int *photos);
