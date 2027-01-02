/* nhl94_pwhl.c: see nhl94_pwhl.h. The league's files are built into the program (player/CMakeLists.txt), and any that's also in a roster
 * folder next to the saves is read from there instead. */
#include "nhl94_pwhl.h"
#include "nhl94_league.h"
#include "nhl94_league_data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_text(const char *path)
{
    FILE *f = fopen(path, "rb"); char *s = f ? malloc(0x40001) : NULL;
    if (s) s[fread(s, 1, 0x40000, f)] = 0;
    if (f) fclose(f);
    return s;
}
/* roster/logos/SEA.png is Seattle's logo, SEA-ice.png one drawn for centre ice, and roster/photos/SEA-25.jpg the photo of her number 25.
 * They're the player's own files, and none are in the app. roster/title.png takes the place of the title painting that is. */
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS 8192
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../third_party/stb_image.h"
#pragma GCC diagnostic pop
static const char *s_dir; static int s_logos, s_photos;
static int find_picture(const char *name, Picture *p)
{
    static const char *const TYPE[] = { "png", "jpg" }; int channels;
    for (int i = 0; i < 2; i++) {
        char path[4200]; snprintf(path, sizeof path, "%s/roster/%s.%s", s_dir, name, TYPE[i]);
        FILE *f = fopen(path, "rb"); if (!f) continue;
        p->rgba = stbi_load_from_file(f, &p->w, &p->h, &channels, 4); fclose(f);
        if (!p->rgba) { fprintf(stderr, "[league] can't read %s\n", path); continue; }
        if (!strncmp(name, "photos/", 7)) s_photos++; else if (!strncmp(name, "logos/", 6) && !strstr(name, "-ice") && strcmp(name, "logos/PWHL")) s_logos++;
        return 1;
    }
    if (!strcmp(name, "title")) { p->rgba = stbi_load_from_memory(PWHL_title, sizeof PWHL_title, &p->w, &p->h, &channels, 4); return p->rgba != NULL; }
    return 0;
}

int nhl94_pwhl_apply(uint8_t *rom, const char *dir, int *logos, int *photos)
{
    const char *text[LEAGUE_FILES]; char *own[LEAGUE_FILES] = { 0 }, why[300]; int any = 0, teams;
    s_dir = dir; s_logos = s_photos = 0;
    for (int i = 0; i < LEAGUE_FILES; i++) {
        char path[4200]; snprintf(path, sizeof path, "%s/roster/%s", dir, nhl94_league_files[i]);
        own[i] = read_text(path); text[i] = own[i] ? own[i] : (const char *)NHL94_PWHL[i];
        if (own[i]) { any = 1; fprintf(stderr, "[league] using %s\n", path); }
    }
    teams = nhl94_league_apply(rom, text, find_picture, why, sizeof why);
    if (!teams && any) {
        fprintf(stderr, "[league] your roster folder has a problem, so the built-in rosters are used. %s\n", why);
        for (int i = 0; i < LEAGUE_FILES; i++) text[i] = (const char *)NHL94_PWHL[i];
        s_logos = s_photos = 0; teams = nhl94_league_apply(rom, text, find_picture, why, sizeof why);
    }
    for (int i = 0; i < LEAGUE_FILES; i++) free(own[i]);
    if (!teams) fprintf(stderr, "[league] %s\n", why);
    *logos = s_logos; *photos = s_photos; return teams;
}

int nhl94_pwhl_save(const char *cartridge, const char *dir, const char *to, int *logos, int *photos)
{
    uint8_t *rom = calloc(1, 0x400000); FILE *f = fopen(cartridge, "rb"); int result = PWHL_NOT_CARTRIDGE;
    if (rom && f && fread(rom, 1, 0x100000, f) == 0x100000 && nhl94_pwhl_apply(rom, dir, logos, photos)) {
        /* next to it first, so a full disk can't spoil one that's there already */
        char part[4200]; snprintf(part, sizeof part, "%s.part", to); result = PWHL_NOT_WRITTEN;
        nhl94_league_finish(rom);
        FILE *out = fopen(part, "wb");
        if (out) { size_t n = fwrite(rom, 1, LEAGUE_ROM_SIZE, out); if (!fclose(out) && n == LEAGUE_ROM_SIZE && !rename(part, to)) result = PWHL_SAVED; else remove(part); }
    }
    if (f) fclose(f);
    free(rom); return result;
}
