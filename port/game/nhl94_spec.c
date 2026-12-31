/* nhl94_spec.c — GameSpec for NHL Hockey '94 (EA, 1993), USA, 1 MB.
 * Entry $000200. V-int $0076B2 pushes the RAM vector at $FFB03A and RTSes
 * into whichever handler the current mode installed; H-int/ext share $015E6C
 * (bare RTE). Battery SRAM is declared in the header ("RA"), so the runtime
 * maps it automatically. No disassembly: Tier-3 interpreter floor always on. */
#include "game_spec.h"
#include "genesis_runtime.h"
#include "nhl94_video.h"
#include "nhl94_actors.h"
#include "nhl94_league.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t m68k_read32(uint32_t addr);
extern uint8_t  m68k_read8(uint32_t addr);
int runner_write_screenshot_file(const char *path);

/* NHL94_SNAP="600,1200" NHL94_SNAP_DIR=/tmp/nat: write frameN.png + ramN.bin (68K work
 * RAM) at those frames, for comparison against a reference emulator run. */
static uint64_t s_frame;
static void nhl94_frame_post(uint64_t frame)
{
    s_frame = frame;
    if (getenv("NHL94_SPLOG")) {
        static uint32_t last;
        if (g_cpu.A[7] != last && frame > 2800) {
            fprintf(stderr, "[nhl94] f%llu mainA7=%08X\n", (unsigned long long)frame, g_cpu.A[7]);
            last = g_cpu.A[7];
        }
    }
    const char *list = getenv("NHL94_SNAP"), *dir = getenv("NHL94_SNAP_DIR");
    if (!list || !dir) return;
    for (const char *p = list; *p; ) {
        unsigned long f = strtoul(p, (char **)&p, 10);
        if (f == frame) {
            char path[512];
            snprintf(path, sizeof path, "%s/frame%lu.png", dir, f);
            runner_write_screenshot_file(path);
            snprintf(path, sizeof path, "%s/ram%lu.bin", dir, f);
            FILE *o = fopen(path, "wb");
            if (o) { for (uint32_t a = 0xFF0000u; a <= 0xFFFFFFu; a++) fputc(m68k_read8(a), o); fclose(o); }
            snprintf(path, sizeof path, "%s/vdp%lu.bin", dir, f);
            nhl94_video_dump_vdp(path);
        }
        if (*p == ',') p++; else break;
    }
}

static int nhl94_trace(void)
{
    static int t = -1;
    if (t < 0) { const char *e = getenv("NHL94_TRACE"); t = e && *e == '1'; }
    return t;
}

static int nhl94_instruction_hook(uint32_t pc)
{
    if (pc == 0x016600u) nhl94_actors_built();
    return 0;
}

static void nhl94_call_entry_point(void) { recomp_call_addr(0x000200u); }
/* $0076B2 is `move.l $FFB03A,-(sp); rts`: a push/RTS jump into the handler the
 * current mode installed. Generated code treats that RTS as a plain return, so
 * perform the jump here: read the RAM vector and enter the handler directly. */
static void nhl94_call_vblank(void)
{
    uint32_t handler = m68k_read32(0xFFFFB03Au) & 0x00FFFFFFu;
    if (nhl94_trace() && getenv("NHL94_SPLOG")) { static unsigned k; if (++k % 30 == 0)
        fprintf(stderr, "[nhl94] sp vint#%u A7=%08X\n", k, g_cpu.A[7]); }
    if (nhl94_trace()) { static uint32_t last; static unsigned n; n++;
      if (handler != last) { fprintf(stderr, "[nhl94] vint#%u handler=%06X\n", n, handler); last = handler; } }
    recomp_call_addr(handler ? handler : 0x015E4Cu);
}
static void nhl94_call_hblank(void)      { recomp_call_addr(0x015E6Cu); }

#ifdef NHL94_INTERPRET
/* Another league: NHL94_LEAGUE=pwhl. Its files are built into the program (player/CMakeLists.txt), and any that's also in a
 * roster folder next to the saves is read from there instead. Only here: a converted program has the cartridge's own
 * addresses compiled into it. */
#include "nhl94_league_data.h"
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
static int s_pictures;
static int find_picture(const char *name, Picture *p)
{
    static const char *const TYPE[] = { "png", "jpg" }; const char *dir = getenv("GENESIS_USER_DIR"); int channels;
    for (int i = 0; i < 2; i++) {
        char path[4200]; snprintf(path, sizeof path, "%s/roster/%s.%s", dir ? dir : ".", name, TYPE[i]);
        FILE *f = fopen(path, "rb"); if (!f) continue;
        p->rgba = stbi_load_from_file(f, &p->w, &p->h, &channels, 4); fclose(f);
        if (!p->rgba) fprintf(stderr, "[league] can't read %s\n", path); else s_pictures++;
        if (p->rgba) return 1;
    }
    if (!strcmp(name, "title")) { p->rgba = stbi_load_from_memory(PWHL_title, sizeof PWHL_title, &p->w, &p->h, &channels, 4); return p->rgba != NULL; }
    return 0;
}
void game_rom_loaded(uint8_t *rom)          /* the engine calls this when the ROM is in place and nothing has run yet */
{
    const char *league = getenv("NHL94_LEAGUE"), *dir = getenv("GENESIS_USER_DIR"), *text[LEAGUE_FILES]; char *own[LEAGUE_FILES] = { 0 }, why[300]; int any = 0, teams;
    if (!league || strcmp(league, "pwhl")) return;
    for (int i = 0; i < LEAGUE_FILES; i++) {
        char path[4200]; snprintf(path, sizeof path, "%s/roster/%s", dir ? dir : ".", nhl94_league_files[i]);
        own[i] = read_text(path); text[i] = own[i] ? own[i] : (const char *)NHL94_PWHL[i];
        if (own[i]) { any = 1; fprintf(stderr, "[league] using %s\n", path); }
    }
    teams = nhl94_league_apply(rom, text, find_picture, why, sizeof why);
    if (!teams && any) {
        fprintf(stderr, "[league] your roster folder has a problem, so the built-in rosters are used. %s\n", why);
        for (int i = 0; i < LEAGUE_FILES; i++) text[i] = (const char *)NHL94_PWHL[i];
        teams = nhl94_league_apply(rom, text, find_picture, why, sizeof why);
    }
    for (int i = 0; i < LEAGUE_FILES; i++) free(own[i]);
    if (!teams) { fprintf(stderr, "[league] %s\n", why); exit(1); }
    fprintf(stderr, "[league] %d teams, %d pictures\n", teams, s_pictures);
}
#endif

#undef NHL94_NAME
#ifdef NHL94_INTERPRET
#define NHL94_NAME "NHL '94"        /* runs either ROM */
#else
#define NHL94_NAME (NHL94_ROM_CRC32 == 0xA9A06B92u ? "NHL 2026 - 94 Edition" : "NHL Hockey '94")
#endif
static void nhl94_frame_pre(uint64_t frame) { (void)frame; nhl94_dev_frame(); }

const GameSpec g_game_spec = {
    .video                 = &nhl94_video,
    .on_frame_pre          = nhl94_frame_pre,
    .display_name          = NHL94_NAME,
    .short_name            = "NHL94",
    .expected_rom_crc32    = NHL94_ROM_CRC32,
    .expected_rom_size     = NHL94_ROM_SIZE,
    .tier3_floor_default   = 1,
    .instruction_hook      = nhl94_instruction_hook,
    .on_frame_post         = nhl94_frame_post,
    .call_entry_point      = nhl94_call_entry_point,
    .call_vblank           = nhl94_call_vblank,
    .call_hblank           = nhl94_call_hblank,
};
