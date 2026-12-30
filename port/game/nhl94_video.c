/*
 * nhl94_video.c — game-owned presentation for NHL Hockey '94.
 *
 * Rink scenes (gameplay V-int handler $015D9A installed, H32, plane B at
 * $C000 64x32) are composed here from VDP state instead of using the native
 * row: backdrop, plane B/A, sprites with hardware priority order. That lets
 * one renderer do three things the native image cannot:
 *   - widescreen: draw wider than 256 px; the rink plane already holds 384 px
 *     (ice + stands), and columns past that are filled from the stand strip;
 *   - HUD at edges: the clock/score boxes (plane A) slide to the screen edges;
 *   - themes: a procedural "frozen lake" replaces the backdrop ice and crowd.
 * Everything else (menus, cut-scenes, pause screen) keeps the native image,
 * centred in the wider frame.
 *
 * A developer overlay (toggle with the backtick key) changes these settings
 * live; they persist in nhl94_dev.ini next to the executable's working dir.
 * Presentation only: nothing here writes guest state.
 */
#include "game_video.h"
#include "genesis_runtime.h"
#include "video/genesis_vdp.h"
#include "video/genesis_dac.h"
#include "nhl94_font.h"
#include "nhl94_video.h"
#include "nhl94_hdrink.h"
#include "nhl94_actors.h"
#include "nhl94_screens.h"
#include "app_config.h"
#include "input_map.h"

#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Settings                                                            */
/* ------------------------------------------------------------------ */
enum { WS_OFF, WS_16_9, WS_FULL_RINK, WS_21_9, WS_COUNT };
static const char *const WS_NAMES[WS_COUNT] = { "Off", "16:9", "Full rink", "21:9" };
static const int WS_WIDTHS[WS_COUNT] = { 0, 398, 384, 522 };
enum { STANDS_SEATS, STANDS_MIRROR, STANDS_REPEAT, STANDS_CROWD, STANDS_COUNT };
static const char *const STANDS_NAMES[STANDS_COUNT] = { "Seats", "Mirror", "Repeat", "Game crowd" };
enum { THEME_ARENA, THEME_LAKE, THEME_COUNT };
static const char *const THEME_NAMES[THEME_COUNT] = { "Arena", "Frozen lake" };
static const char *const ONOFF[2] = { "Off", "On" };
enum { SM_OFF, SM_120, SM_144, SM_DISPLAY, SM_COUNT };
static const char *const SMOOTH_NAMES[SM_COUNT] = { "Off", "120 Hz", "144 Hz", "Display Hz" };
enum { PS_ORIGINAL, PS_SMOOTH, PS_COUNT };
static const char *const PS_NAMES[PS_COUNT] = { "Original", "Smooth 3x" };
enum { RS_ORIGINAL, RS_HD, RS_COUNT };
static const char *const RS_NAMES[RS_COUNT] = { "Original", "HD (3x)" };
enum { FLOOR_ORIGINAL, FLOOR_GRAY, FLOOR_COUNT };
static const char *const FLOOR_NAMES[FLOOR_COUNT] = { "Original", "Gray" };
enum { LOGO_ORIGINAL, LOGO_BLANK, LOGO_COUNT };
static const char *const LOGO_NAMES[LOGO_COUNT] = { "Original", "Blank ice" };
enum { AB_OFF, AB_DITHER, AB_DRAWN, AB_COUNT };
static const char *const ABLEND_NAMES[AB_COUNT] = { "Off", "Dither", "Drawn" };

static struct {
    int ws, stands, hud_edges, theme, unlimited_sprites, smooth, anim_blend, info, center_logo, rink_style, players, floor;
} S = { WS_16_9, STANDS_CROWD, 1, THEME_ARENA, 1, SM_OFF, AB_DRAWN, 0, LOGO_ORIGINAL, RS_ORIGINAL, PS_ORIGINAL, FLOOR_GRAY };

typedef struct { const char *label; int *value; int count; const char *const *names; } Item;
/* value == NULL marks a navigation row ("Assets >" / "< Back"), or with a count of 1, quitting. */
static Item MAIN_ITEMS[] = {
    { "Widescreen",        &S.ws,                WS_COUNT,     WS_NAMES },
    { "HUD at edges",      &S.hud_edges,         2,            ONOFF },
    { "Unlimited sprites", &S.unlimited_sprites, 2,            ONOFF },
    { "Smooth motion",     &S.smooth,            SM_COUNT,     SMOOTH_NAMES },
    { "Anim in-between",   &S.anim_blend,        AB_COUNT,     ABLEND_NAMES },
    { "Debug info",        &S.info,              2,            ONOFF },
    { "Assets >",          NULL,                 0,            NULL },
    { "Quit game",         NULL,                 1,            NULL },
};
/* Rink elements, toggled one at a time. More elements and 3x art slot in here. */
static Item ASSET_ITEMS[] = {
    { "< Back",            NULL,                 0,            NULL },
    { "Rink style",        &S.rink_style,        RS_COUNT,     RS_NAMES },
    { "Player sprites",    &S.players,           PS_COUNT,     PS_NAMES },
    { "Rink theme",        &S.theme,             THEME_COUNT,  THEME_NAMES },
    { "Extra stands",      &S.stands,            STANDS_COUNT, STANDS_NAMES },
    { "Box floors",        &S.floor,             FLOOR_COUNT,  FLOOR_NAMES },
    { "Center logo",       &S.center_logo,       LOGO_COUNT,   LOGO_NAMES },
};
#define NMAIN ((int)(sizeof MAIN_ITEMS / sizeof MAIN_ITEMS[0]))
#define NASSET ((int)(sizeof ASSET_ITEMS / sizeof ASSET_ITEMS[0]))
static int s_menu;                      /* 0 main, 1 assets */
static Item *menu_items(void) { return s_menu ? ASSET_ITEMS : MAIN_ITEMS; }
static int menu_count(void) { return s_menu ? NASSET : NMAIN; }
#define NITEMS_MAX (NMAIN > NASSET ? NMAIN : NASSET)

static const char *INI = "nhl94_dev.ini";
/* A phone held upright (NHL94_UPRIGHT) keeps a widescreen choice of its own, off at first, because there a wide picture is a small one.
 * This is the choice for the other way up, only kept so that it isn't lost. */
static int s_other_ws = WS_OFF;
static Item s_other = { "Wide upright", &s_other_ws, WS_COUNT, WS_NAMES };
static void hold_upright(void) { s_other.label = MAIN_ITEMS[0].label; s_other_ws = S.ws; MAIN_ITEMS[0].label = "Wide upright"; S.ws = WS_OFF; }

static void settings_save(void)
{
    FILE *f = fopen(INI, "w");
    if (!f) return;
    for (int m = 0; m < 2; m++) {
        Item *it = m ? ASSET_ITEMS : MAIN_ITEMS; int n = m ? NASSET : NMAIN;
        for (int i = 0; i < n; i++) if (it[i].value) fprintf(f, "%s=%d\n", it[i].label, *it[i].value);
    }
    fprintf(f, "%s=%d\n", s_other.label, s_other_ws);
    fclose(f);
}

static void settings_load(void)
{
    FILE *f = fopen(INI, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        for (int m = 0; m < 3; m++) {
            Item *it = m == 2 ? &s_other : m ? ASSET_ITEMS : MAIN_ITEMS; int n = m == 2 ? 1 : m ? NASSET : NMAIN;
            for (int i = 0; i < n; i++)
                if (it[i].value && !strcmp(line, it[i].label)) {
                    int v = atoi(eq + 1);
                    if (v >= 0 && v < it[i].count) *it[i].value = v;
                }
        }
    }
    fclose(f);
}

static void presentation_set(int on);
static void apply_side_effects(void)
{
    if (getenv("NHL94_RENDER_TEST")) S.floor = FLOOR_ORIGINAL;     /* compares with the console's own picture */
    gvdp_set_unlimited_sprites(S.unlimited_sprites);
    /* High-refresh presentation: the runner presents between guest ticks and
     * asks interpolate() for in-between images; game/audio speed unchanged. */
    g_app_config.presentation_rate = app_config_presentation_rate(S.smooth);
    presentation_set(S.smooth != SM_OFF);
}

/* ------------------------------------------------------------------ */
/* Developer overlay input (host keyboard, polled once per frame)      */
/* ------------------------------------------------------------------ */
static int s_open, s_sel, s_quit_armed;

/* Shapes the window like the picture, at the chosen size. Leaves fullscreen and maximised windows alone. */
static void fit_window(void)
{
#ifdef __ANDROID__
    return;         /* always fills the screen */
#endif
    static int shaped; int w = WS_WIDTHS[S.ws] ? WS_WIDTHS[S.ws] : 320, scale = g_app_config.window_scale;
    if (shaped == w || scale < 1) return;
    for (Uint32 id = 1; id < 16; id++) {
        SDL_Window *window = SDL_GetWindowFromID(id); SDL_Rect room;
        if (!window) continue;
        if (SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_MAXIMIZED)) return;
        shaped = w;
        if (!SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(window), &room)) while (scale > 1 && (w * scale > room.w || 224 * scale > room.h)) scale--;
        SDL_SetWindowSize(window, w * scale, 224 * scale);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        return;
    }
}

/* Remembers every key press until the menu has seen it, even one that came and went between two frames. */
static volatile uint8_t s_tapped[SDL_NUM_SCANCODES];
static int SDLCALL remember_key(void *unused, SDL_Event *e)
{
    (void)unused;
    if (e->type == SDL_KEYDOWN && !e->key.repeat && e->key.keysym.scancode < SDL_NUM_SCANCODES) s_tapped[e->key.keysym.scancode] = 1;
    return 0;
}

void nhl94_dev_frame(void)
{
    static int inited;
    if (!inited) { inited = 1; SDL_AddEventWatch(remember_key, NULL);
                   { const char *dir = getenv("GENESIS_USER_DIR"); if (dir && *dir && chdir(dir)) fprintf(stderr, "[nhl94] can't open %s\n", dir); }
                   if (getenv("NHL94_LAUNCHER")) MAIN_ITEMS[NMAIN - 1].label = "Quit to launcher";
                   if (getenv("NHL94_UPRIGHT")) hold_upright();
                   settings_load(); apply_side_effects();
                   if (getenv("NHL94_DEV_OPEN")) s_open = 1;
                   if (getenv("NHL94_DEV_ASSETS")) s_menu = 1; }
    fit_window();
    { static int frames, at = -1; if (at < 0) { const char *t = getenv("NHL94_FREEZE_TEST"); at = t ? atoi(t) : 0; }
      if (at && !s_open && ++frames == at) s_open = 1; }
    static uint8_t prev[SDL_NUM_SCANCODES];
    int n = 0;
    const uint8_t *k = SDL_GetKeyboardState(&n);
    if (!k) return;
    uint8_t tapped[SDL_NUM_SCANCODES];
    for (int i = 0; i < SDL_NUM_SCANCODES; i++) if ((tapped[i] = s_tapped[i])) s_tapped[i] = 0;
#define PRESSED(sc) (tapped[sc] || (k[sc] && !prev[sc]))
    /* Controllers: tap Select (SDL calls it Back) to open or close; D-pad or left stick, A and B while open. */
    enum { P_TOGGLE, P_UP, P_DOWN, P_LEFT, P_RIGHT, P_A, P_B, P_N };
    int pad[P_N] = {0};
    static int prev_pad[P_N];
    for (int j = 0; j < SDL_NumJoysticks(); j++) {
        if (!SDL_IsGameController(j)) continue;
        SDL_GameController *c = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(j));
        if (!c) continue;
        /* A tap counts when it's let go, and only if nothing else was pressed with it: Select+RB and Select+R3 are
         * the engine's save list and rewind. */
        static uint8_t down[16], alone[16]; int slot = j & 15;
        if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_BACK)) {
            if (!down[slot]) down[slot] = alone[slot] = 1;
            for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++)
                if (b != SDL_CONTROLLER_BUTTON_BACK && SDL_GameControllerGetButton(c, (SDL_GameControllerButton)b)) alone[slot] = 0;
        } else { if (down[slot] && alone[slot]) pad[P_TOGGLE] = 1; down[slot] = 0; }
        int sx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), sy = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
        if (abs(sx) > 18000 || abs(sy) > 18000) pad[abs(sx) > abs(sy) ? (sx < 0 ? P_LEFT : P_RIGHT) : (sy < 0 ? P_UP : P_DOWN)] = 1;
        pad[P_B]      |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_B);
        pad[P_UP]     |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_UP);
        pad[P_DOWN]   |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        pad[P_LEFT]   |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
        pad[P_RIGHT]  |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        pad[P_A]      |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_A);
    }
#define PADP(i) (pad[i] && !prev_pad[i])
    if (PRESSED(SDL_SCANCODE_GRAVE) || PADP(P_TOGGLE)) { s_open = !s_open; s_menu = 0; s_sel = 0; s_quit_armed = 0; }
    else if (s_open && (PRESSED(SDL_SCANCODE_ESCAPE) || PADP(P_B))) {          /* back, then close */
        if (s_menu) { s_menu = 0; s_sel = 0; } else s_open = 0;
    }
    if (s_open) {
        int changed = 0;
        int n = menu_count();
        if (PRESSED(SDL_SCANCODE_UP) || PADP(P_UP))     s_sel = (s_sel + n - 1) % n;
        if (PRESSED(SDL_SCANCODE_DOWN) || PADP(P_DOWN)) s_sel = (s_sel + 1) % n;
        Item *it = &menu_items()[s_sel];
        if (it->value || !it->count) s_quit_armed = 0;
        int left = PRESSED(SDL_SCANCODE_LEFT) || PADP(P_LEFT);
        int right = PRESSED(SDL_SCANCODE_RIGHT) || PRESSED(SDL_SCANCODE_RETURN) || PADP(P_RIGHT) || PADP(P_A);
        if (!it->value && it->count) {             /* quitting loses the match, so it takes two presses */
            if ((PRESSED(SDL_SCANCODE_RETURN) || PADP(P_A)) && s_quit_armed++) { SDL_Event quit = { .type = SDL_QUIT }; SDL_PushEvent(&quit); }
        } else if (!it->value) {                   /* navigation row */
            if (left || right) { s_menu = !s_menu; s_sel = 0; }
        } else {
            if (left)  { *it->value = (*it->value + it->count - 1) % it->count; changed = 1; }
            if (right) { *it->value = (*it->value + 1) % it->count; changed = 1; }
        }
        if (changed) { apply_side_effects(); settings_save(); }
    }
#undef PADP
#undef PRESSED
    /* Gameplay never sees menu input: blocked while open, and after closing
     * until every key/button that drives the menu has been released. */
    {
        static int release_wait;
        int held = k[SDL_SCANCODE_GRAVE] || k[SDL_SCANCODE_ESCAPE] || k[SDL_SCANCODE_RETURN] ||
                   k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_RIGHT];
        for (int i = 0; i < P_N; i++) held |= pad[i];
        for (int j = 0; j < SDL_NumJoysticks() && !held; j++) {
            if (!SDL_IsGameController(j)) continue;
            SDL_GameController *c = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(j));
            if (c) held |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_BACK);
        }
        static int was_open;
        if (was_open && !s_open) release_wait = 1;
        if (!held) release_wait = 0;
        was_open = s_open;
        /* Only touch the shared block on our own transitions, so the runner's
         * overlays (which use the same switch) are never overridden. */
        static int blocked_by_us;
        int want = s_open || release_wait;
        if (want != blocked_by_us) {
            input_set_gameplay_blocked(want);
            blocked_by_us = want;
            if (getenv("NHL94_TRACE")) fprintf(stderr, "[nhl94-dev] gameplay input %s\n", want ? "blocked" : "restored");
        }
    }
    memcpy(prev_pad, pad, sizeof prev_pad);
    memcpy(prev, k, n < SDL_NUM_SCANCODES ? (size_t)n : sizeof prev);
}

/* ------------------------------------------------------------------ */
/* VDP helpers                                                         */
/* ------------------------------------------------------------------ */
static inline uint16_t vr16(const GVDP *v, unsigned a) { a &= 0xFFFF; return (uint16_t)(v->vram[a] << 8 | v->vram[(a + 1) & 0xFFFF]); }

/* Colour index (0..63; low 4 bits 0 = transparent) of a plane pixel. */
static inline int plane_px(const GVDP *v, unsigned base, int pw, int ph, int x, int y, int *pri)
{
    x &= pw * 8 - 1; y &= ph * 8 - 1;
    uint16_t e = vr16(v, base + ((y >> 3) * pw + (x >> 3)) * 2);
    int tx = x & 7, ty = y & 7;
    if (e & 0x800) tx = 7 - tx;
    if (e & 0x1000) ty = 7 - ty;
    uint8_t b = v->vram[(((e & 0x7FF) << 5) + ty * 4 + (tx >> 1)) & 0xFFFF];
    int n = (tx & 1) ? (b & 15) : (b >> 4);
    *pri = (e >> 15) & 1;
    return n ? (((e >> 13) & 3) << 4) | n : 0;
}

static int s_rink;            /* this frame is a rink scene we own */
static const GVDP *s_last_vdp;
/* Debug: write VRAM(64K) + CRAM(64 words) + VSRAM(40 words) + regs(24). */
void nhl94_video_dump_vdp(const char *path)
{
    if (!s_last_vdp) return;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(s_last_vdp->vram, 1, 65536, f);
    for (int i = 0; i < 64; i++) { fputc(s_last_vdp->cram[i] >> 8, f); fputc(s_last_vdp->cram[i] & 255, f); }
    for (int i = 0; i < 40; i++) { fputc(s_last_vdp->vsram[i] >> 8, f); fputc(s_last_vdp->vsram[i] & 255, f); }
    fwrite(s_last_vdp->reg, 1, 24, f);
    fclose(f);
}
static uint32_t s_vint_handler;
static int s_cam_x, s_cam_y;  /* hscroll-derived camera for info line */
static int s_nspr;

static int rink_layout(const GVDP *v)
{
    if (!(v->reg[1] & 0x40)) return 0;                    /* display off */
    if ((v->reg[4] & 7) << 13 != 0xC000) return 0;        /* plane B */
    if ((v->reg[16] & 0x33) != 0x01) return 0;            /* 64x32 planes */
    if (v->reg[11] & 4) return 0;                         /* column vscroll */
    if (v->reg[17] || v->reg[18] > 28) return 0;          /* window layer: off, or from the top down as in a replay */
    return 1;
}

static int is_rink_scene(const GVDP *v)
{
    static int sticky;
    if (!rink_layout(v) || (v->reg[18] && nhl94_screen_begin(v, v->reg[12] & 1 ? 320 : 256))) { sticky = 0; return 0; }
    /* Gameplay installs $015D9A. Whistles, fades and DMA waits swap in
     * $015E4C for a few dozen frames with the rink still on screen, so once
     * a rink scene is up it stays up while the layout above is unchanged. */
    uint32_t h = m68k_read32(0xFFFFB03Au) & 0xFFFFFF;
    if (h == 0x015D9Au) sticky = 1;
    else if (h != 0x015E4Cu) sticky = 0;
    return sticky;
}

/* ------------------------------------------------------------------ */
/* Frozen-lake procedural art (original, deterministic in world space) */
/* ------------------------------------------------------------------ */
static inline uint32_t hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static inline uint32_t rgb(int r, int g, int b)
{
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

static uint32_t lake_ice(int wx, int wy)
{
    /* Natural pond ice: blue-white with long soft streaks and a few cracks. */
    int n = (int)(hash2(wx >> 3, wy >> 1) & 15) - 8;
    int streak = (int)(hash2(wx >> 5, (wy + (wx >> 2)) >> 4) & 7);
    int r = 206 + n / 2 - streak, g = 226 + n / 2 - streak / 2, b = 240 + n / 3;
    /* Cracks: thin diagonal segments on a coarse grid. */
    int cx = wx >> 5, cy = wy >> 5;
    uint32_t hc = hash2(cx * 7 + 3, cy * 13 + 1);
    if ((hc & 7) == 0) {
        int lx = wx & 31, ly = wy & 31, d = (hc >> 3) & 1 ? lx - ly : lx + ly - 31;
        if (d >= -1 && d <= 0 && lx > 4 && lx < 28) { r -= 40; g -= 30; b -= 18; }
    }
    return rgb(r, g, b);
}

static uint32_t lake_scenery(int wx, int wy)
{
    /* Snowbanks and pines around an outdoor rink, top-down. */
    int best = 1 << 30, tdx = 0, tdy = 0, trad = 0;
    int gx = (wx < 0 ? wx - 27 : wx) / 28, gy = (wy < 0 ? wy - 27 : wy) / 28;
    for (int j = gy - 1; j <= gy + 1; j++)
        for (int i = gx - 1; i <= gx + 1; i++) {
            uint32_t h = hash2(i * 31 + 5, j * 17 + 11);
            if ((h & 3) == 0) continue;                       /* clearing */
            int cx = i * 28 + 6 + (int)(h >> 4) % 16, cy = j * 28 + 6 + (int)(h >> 9) % 16;
            int rad = 8 + (int)(h >> 14) % 5;
            int dx = wx - cx, dy = wy - cy, d = dx * dx + dy * dy;
            if (d < best) { best = d; tdx = dx; tdy = dy; trad = rad; }
        }
    if (trad && best <= trad * trad) {
        /* Pine crown: dark core, lighter needles toward the light (top-left). */
        int shade = (-tdx - tdy) * 3 + (int)(hash2(wx, wy) & 15);
        int edge = best > (trad - 2) * (trad - 2);
        int ring = ((tdx * tdx + tdy * tdy) / 9) & 1;
        int r = 24 + shade / 3, g = 70 + shade + ring * 10, b = 40 + shade / 3;
        if (edge) { r -= 10; g -= 22; b -= 10; }
        if (best < 3) { r = 60; g = 44; b = 30; }             /* trunk tip */
        return rgb(r, g, b);
    }
    /* Shadow cast toward the bottom-right of the nearest tree. */
    if (trad) {
        int sx = tdx - 4, sy = tdy - 5, sd = sx * sx + sy * sy;
        if (sd <= trad * trad) { int n = (int)(hash2(wx, wy) & 7); return rgb(170 + n, 182 + n, 206 + n); }
    }
    int n = (int)(hash2(wx >> 1, wy >> 1) & 15);
    int drift = (int)(hash2(wx >> 4, wy >> 3) & 7);
    return rgb(228 + n / 2 - drift, 236 + n / 2 - drift, 248 + n / 3);
}

#define RINK_W 384            /* valid rink plane width (48 cells) */

/* Tiles drawn mostly in crowd colours (dark entries of palette lines 0/1)
 * count as stands; classified lazily once per frame per tile+palette. */
static uint8_t s_tile_class[8192];     /* 0 unknown, 1 crowd, 2 other */
static int is_crowd_colour(int ci)
{
    return ci == 4 || ci == 14 || ci == 20 || ci == 23 || ci == 25 || ci == 31;
}
static int crowd_tile(const GVDP *v, uint16_t e)
{
    unsigned key = (e & 0x7FF) | ((e >> 13) & 3) << 11;
    if (!s_tile_class[key]) {
        int cnt = 0, pal = (e >> 13) & 3;
        for (int i = 0; i < 32; i++) {
            uint8_t b = v->vram[(((e & 0x7FF) << 5) + i) & 0xFFFF];
            if ((b >> 4) && is_crowd_colour(pal * 16 + (b >> 4))) cnt++;
            if ((b & 15) && is_crowd_colour(pal * 16 + (b & 15))) cnt++;
        }
        s_tile_class[key] = cnt >= 20 ? 1 : 2;
    }
    return s_tile_class[key] == 1;
}

/* ------------------------------------------------------------------ */
/* Extended stands: original seating art in live arena palette indices */
/* ------------------------------------------------------------------ */
/* Grandstand in the arena's raked side-view style: dark treads with seated
 * spectators facing the ice and slanted tunnel blocks. All art is original;
 * sprites are drawn facing right (left-side stands) and mirrored on the right.
 *   'o' outline  'H' hair  'K' skin  'J' jacket  'j' jacket fold
 *   'P' pants    'F' shoe  '.' transparent (tread shows through) */
#define FAN_W 10
#define FAN_H 12
static const char *const FAN_SIT[FAN_H] = {
    "...ooo....", "..oHHHo...", "..oHHKKo..", "..oHKKKKo.",
    "...oKKKo..", "..oJJJJo..", ".oJJJJJJKo", ".oJJJJJjo.",
    ".oJJJPPPPo", "..ojPPPPPo", "......oPPo", ".....oFFFo" };
static const char *const FAN_CHEER[FAN_H] = {
    "......K.K.", "...oooK.K.", "..oHHHoJJ.", "..oHHKKoJ.",
    "..oHKKKKo.", "...oKKKo..", "..oJJJJo..", ".oJJJJJjo.",
    ".oJJJPPPPo", "..ojPPPPPo", "......oPPo", ".....oFFFo" };
/* Live CRAM indices (gameplay palette lines 0/1). */
enum { C_OUTLINE = 4, C_TREAD = 14, C_RISER = 23, C_TREAD_HI = 7,
       C_BOX_TOP = 5, C_BOX_SIDE = 6, C_BOX_DARK = 7, C_TRIM = 12 };
static const uint8_t JACKETS[] = { 25, 24, 21, 12, 29, 1, 18, 26, 28, 10, 11 };
static const uint8_t PANTS[]   = { 24, 25, 7, 31, 14 };
static const uint8_t SKINS[]   = { 31, 12, 30, 22 };
static const uint8_t HAIRS[]   = { 14, 22, 4, 12, 31, 7 };
#define CELL_W 11            /* fan cell across the stands (depth) */
#define CELL_H 13            /* fan cell along the boards */
#define BOX_PERIOD 104       /* tunnel block spacing along the boards */

/* px: unextended plane x (<0 left of the rink plane, >=384 right of it). */
static int seats_ci(int px, int wy)
{
    int left = px < 0;
    int d = left ? -px - 1 : px - RINK_W;             /* depth from the seam */
    /* Tunnel blocks: slanted parallelogram with gold trim, every BOX_PERIOD. */
    int by = ((wy + d / 2) % BOX_PERIOD + BOX_PERIOD) % BOX_PERIOD;
    int bx = d - 10;
    if (bx >= 0 && bx < 30 && by < 34) {
        if (by == 0 || bx == 0 || bx == 29) return C_OUTLINE;
        if (by == 1 || bx == 1) return C_TRIM;
        if (by < 22) return C_BOX_TOP;                  /* walkway surface */
        if (by == 22) return C_OUTLINE;
        if (bx > 7 && bx < 22 && by > 25) return C_OUTLINE; /* tunnel mouth */
        return C_BOX_SIDE;
    }
    /* Spectators on a jittered grid (outer columns sit a little higher). */
    int sy = wy + d / 3;
    int cx = d / CELL_W, cy = (sy < 0 ? sy - CELL_H + 1 : sy) / CELL_H;
    uint32_t h = hash2(cx * 131 + (left ? 7 : 3), cy * 17 + 5);
    if ((h & 7) < 5) {                                  /* ~60% occupied */
        int jx = (int)(h >> 3) % 2, jy = (int)(h >> 5) % 2;
        int u = d - cx * CELL_W - jx, v = sy - cy * CELL_H - jy;
        if (u >= 0 && u < FAN_W && v >= 0 && v < FAN_H) {
            const char *const *art = (h & 63) == 17 ? FAN_CHEER : FAN_SIT;
            char c = art[v][FAN_W - 1 - u];           /* ice side = column 9 */
            switch (c) {
            case 'o': return C_OUTLINE;
            case 'H': return HAIRS[(h >> 8) % sizeof HAIRS];
            case 'K': return SKINS[(h >> 11) % sizeof SKINS];
            case 'J': return JACKETS[(h >> 14) % sizeof JACKETS];
            case 'j': return C_OUTLINE;
            case 'P': return PANTS[(h >> 18) % sizeof PANTS];
            case 'F': return C_OUTLINE;
            default: break;
            }
        }
    }
    /* Treads: thin raked rows. */
    int t = ((wy % 3) + 3) % 3;
    return t == 0 ? C_RISER : (t == 1 && (d & 15) == 0) ? C_TREAD_HI : C_TREAD;
}

/* ------------------------------------------------------------------ */
/* Rink compositor                                                     */
/* ------------------------------------------------------------------ */
enum { FLOOR_TOP = 240, FLOOR_END = 485, FLOOR_COLOUR = 6 };      /* rows with boxes; the gray of the timekeeper's box */
#define STAND_STRIP 40        /* outermost crowd columns used to extend stands */

static int extend_plane_x(int px)
{
    if (px >= 0 && px < RINK_W) return px;
    if (S.stands != STANDS_REPEAT) {
        if (px < 0) return (-px - 1) % STAND_STRIP;
        return RINK_W - 1 - (px - RINK_W) % STAND_STRIP;
    }
    if (px < 0) return ((px % STAND_STRIP) + STAND_STRIP) % STAND_STRIP;
    return RINK_W - STAND_STRIP + (px - RINK_W) % STAND_STRIP;
}

typedef struct { int16_t x, y; uint8_t w, h; uint16_t attr; int16_t alt; const NHL94Actor *actor; } Spr;

/* Players and markers we draw ourselves, for the frame being composed. */
static NHL94Actors s_live;
static const NHL94Actors *s_actors = &s_live;

/* Per native pixel of the last composed frame: winning layer (0 backdrop,
 * 1 plane B, 2 plane A, 3 sprite, 4 overlay) and plane-B palette line. The
 * HD pass uses these to replace only rink pixels. */
#define LAYER_W 640
static uint8_t s_layer[224][LAYER_W], s_bpal[224][LAYER_W], s_bglay[224][LAYER_W];
static uint32_t s_sprcol[224][LAYER_W], s_bgcol[224][LAYER_W];
static int s_frame_hb, s_frame_vb, s_frame_pad, s_frame_w;

/* Animation in-betweening (interpolated frames only): for sprite table entry
 * i of the frame being drawn, s_alt_attr[i] is the matching sprite's attr in
 * the previous frame (pose A). Pixels take pose A where the ordered-dither
 * threshold is above the phase, so the new pose dissolves in over the tick. */
static const GVDP *s_blend_A;
static double s_blend_phase;
static uint16_t s_alt_attr[80];
static uint8_t s_alt_ok[80];
static const uint8_t BAYER4[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };

static int add_actor(Spr *spr, int ns, const NHL94Actor *a, int line)
{
    int top = a->y + a->image->y;
    if (line >= top && line < top + a->image->h) spr[ns++] = (Spr){ .attr = (uint16_t)(a->priority << 15), .alt = -1, .actor = a };
    return ns;
}

static void compose_rink_line(const GVDP *v, int line, uint32_t *out, int width)
{
    uint32_t pal[64];
    for (int i = 0; i < 64; i++) pal[i] = genesis_dac_cram_to_argb(v->cram[i], GENESIS_DAC_NORMAL);
    unsigned pa = (v->reg[2] & 0x38u) << 10, pb = (v->reg[4] & 7u) << 13;
    unsigned st = (v->reg[5] & 0x7Eu) << 9, hs = (v->reg[13] & 0x3Fu) << 10;
    int pw = 64, ph = 32, hm = v->reg[11] & 3;
    int hl = hm == 0 ? 0 : hm == 2 ? (line & ~7) : line;
    int ha = (int16_t)vr16(v, hs + hl * 4), hb = (int16_t)vr16(v, hs + hl * 4 + 2);
    int va = v->vsram[0] & 0x3FF, vb = v->vsram[1] & 0x3FF;
    int pad = (width - (v->reg[12] & 1 ? 320 : 256)) / 2;
    int lake = S.theme == THEME_LAKE, apw = pw;
    if (line < v->reg[18] * 8) { pa = (v->reg[3] & 0x3Eu) << 10; apw = v->reg[12] & 1 ? 64 : 32; ha = va = 0; }     /* a replay's controls */
    if (line == 0) { s_cam_x = -hb; s_cam_y = vb; s_frame_hb = hb; s_frame_vb = vb; s_frame_pad = pad; s_frame_w = width; }

    /* Sprites on this line (list order = priority order), H32 limits. */
    int own = v->reg[12] & 1 ? 320 : 256;                /* the console's own picture width */
    Spr spr[80 + NHL94_ACTORS]; int ns = 0, budget = S.unlimited_sprites ? 80 : own / 16, masked = 0, any = 0;
    unsigned link = 0;
    for (int guard = 0; guard < 80; guard++) {
        unsigned e = st + link * 8;
        int sy = (vr16(v, e) & 0x3FF) - 128;
        uint8_t sz = v->vram[(e + 2) & 0xFFFF];
        int h = (sz & 3) + 1, w = ((sz >> 2) & 3) + 1;
        uint16_t attr = vr16(v, e + 4);
        int rawx = vr16(v, e + 6) & 0x1FF;
        if (line >= sy && line < sy + h * 8) {
            if (rawx == 0 && any) masked = 1;
            any = 1;
            if (link < 80 && s_actors->hide[link]) { if (!masked) budget--; }
            else if (!masked && ns < budget && ns < 80)
                spr[ns++] = (Spr){ (int16_t)(rawx - 128), (int16_t)sy, (uint8_t)w, (uint8_t)h, attr,
                                   (int16_t)(s_blend_A && link < 80 && s_alt_ok[link] ? (int)link : -1), NULL };
        }
        for (int i = 0; i < s_actors->count; i++) if (s_actors->a[i].slot == (int)link) ns = add_actor(spr, ns, &s_actors->a[i], line);
        link = v->vram[(e + 3) & 0xFFFF] & 0x7F;
        if (!link) break;
    }
    for (int i = 0; i < s_actors->count; i++) if (s_actors->a[i].slot < 0) ns = add_actor(spr, ns, &s_actors->a[i], line);
    if (line == 0) s_nspr = ns;

    /* World y for generated art. VSRAM is 10 bits and wraps near center
     * ice; unwrap it once per frame so the art never jumps. */
    static int s_vb_last = -1, s_vb_acc;
    if (line == 0) {
        if (s_vb_last < 0) s_vb_acc = vb;
        else s_vb_acc += ((vb - s_vb_last + 512) & 1023) - 512;
        s_vb_last = vb;
    }
    int wy_b = s_vb_acc + line;
    if (getenv("NHL94_WRAP_LOG") && line == 0) {
        static int pv = -1; if (pv >= 0 && abs(vb - pv) > 512)
            fprintf(stderr, "[nhl94-video] vscroll wrapped %d -> %d, art y continues at %d\n", pv, vb, s_vb_acc);
        pv = vb; }
    /* Which row of the whole rink picture this is: the scroll gives it to the pixel, memory says which screenful. */
    int crowd_row = -1;
    if (s_actors->rink_top > -256) { int t = s_actors->rink_top; crowd_row = t + ((vb - t + 128) & 255) - 128 + line; if (crowd_row < 0) crowd_row += 144 * 8; }
    for (int x = 0; x < width; x++) {
        int sx = x - pad;                       /* native screen x (may be <0 or >=256) */
        /* Plane B (rink), extended past the 384-px rink with stand columns. */
        int bpri = 0, bci, rawpx = sx - hb;
        if (S.stands == STANDS_SEATS && (rawpx < 0 || rawpx >= RINK_W))
            bci = seats_ci(rawpx, wy_b);
        else if (S.stands == STANDS_CROWD && crowd_row >= 0 && (rawpx < 0 || rawpx >= RINK_W))
            bci = nhl94_crowd_pixel(v, rawpx < 0 ? -rawpx - 1 : rawpx - RINK_W, crowd_row);
        else
            bci = plane_px(v, pb, pw, ph, extend_plane_x(rawpx), line + vb, &bpri);
        /* Benches and penalty boxes: the game leaves their floor see-through, so it shows the ice colour. */
        if (!bci && S.floor == FLOOR_GRAY && crowd_row >= FLOOR_TOP && crowd_row < FLOOR_END &&
            ((rawpx >= 0 && rawpx < 48) || (rawpx >= RINK_W - 48 && rawpx < RINK_W))) bci = FLOOR_COLOUR;
        /* Center logo: the only palette-line-2 tiles on the ice. */
        if (S.center_logo == LOGO_BLANK && (bci >> 4) == 2 && rawpx >= 64 && rawpx < 320) bci = 0;
        /* Plane A (HUD): native window only, optionally slid to the edges. */
        int api = 0, aci = 0, ax = sx;
        int hud_row = S.hud_edges && pad > 0 && line >= 180;   /* clock/score boxes */
        if (hud_row) ax = x < width / 2 ? x : x - (width - own);
        if (ax >= 0 && ax < own && (!hud_row || (x < width / 2) == (ax < own / 2)))
            aci = plane_px(v, pa, apw, ph, ax - ha, line + va, &api);
        /* Sprites: first opaque pixel in list order. */
        int sci = 0, spri = 0;
        for (int i = 0; i < ns; i++) {
            const Spr *s = &spr[i];
            if (s->actor) {
                const NHL94Image *im = s->actor->image; int u = sx - s->actor->x - im->x;
                if (u < 0 || u >= im->w) continue;
                int c = im->px[(line - s->actor->y - im->y) * im->w + u];
                if (c) { sci = c; spri = s->actor->priority; break; }
                continue;
            }
            int dx = sx - s->x;
            if (dx < 0 || dx >= s->w * 8) continue;
            int dy = line - s->y;
            const GVDP *src = v; uint16_t at = s->attr;
            if (s->alt >= 0 && (BAYER4[line & 3][x & 3] + 0.5) / 16.0 >= s_blend_phase) {
                src = s_blend_A; at = s_alt_attr[s->alt];       /* previous pose */
            }
            if (at & 0x800) dx = s->w * 8 - 1 - dx;
            if (at & 0x1000) dy = s->h * 8 - 1 - dy;
            unsigned t = (at & 0x7FF) + (dx >> 3) * s->h + (dy >> 3);
            uint8_t b = src->vram[((t << 5) + (dy & 7) * 4 + ((dx & 7) >> 1)) & 0xFFFF];
            int n = (dx & 1) ? (b & 15) : (b >> 4);
            if (n) { sci = (((at >> 13) & 3) << 4) | n; spri = s->attr >> 15; break; }
        }
        /* Hardware layer order: BG, B lo, A lo, S lo, B hi, A hi, S hi. */
        int ci = v->reg[7] & 63, from_b = 0, lay = 0;
        if (bci && !bpri) { ci = bci; from_b = 1; lay = 1; }
        if (aci && !api) { ci = aci; from_b = 0; lay = 2; }
        if (sci && !spri) { ci = sci; from_b = 0; lay = 3; }
        if (bci && bpri) { ci = bci; from_b = 1; lay = 1; }
        if (aci && api) { ci = aci; from_b = 0; lay = 2; }
        if (sci && spri) { ci = sci; from_b = 0; lay = 3; }
        if (x < LAYER_W && line < 224) {
            s_layer[line][x] = (uint8_t)lay; s_bpal[line][x] = (uint8_t)(bci >> 4);
            /* What shows with sprites removed, for the 3x sprite filter. */
            int bgci = v->reg[7] & 63, bgl = 0;
            if (bci && !bpri) { bgci = bci; bgl = 1; }
            if (aci && !api) { bgci = aci; bgl = 2; }
            if (bci && bpri) { bgci = bci; bgl = 1; }
            if (aci && api) { bgci = aci; bgl = 2; }
            s_bglay[line][x] = (uint8_t)bgl;
            s_bgcol[line][x] = pal[bgci];
            s_sprcol[line][x] = lay == 3 ? (pal[ci] | 0xFF000000u) : 0;
        }
        uint32_t c = pal[ci];
        if (lake) {
            int wx = sx - hb;
            int backdrop = !bci && !aci && !sci;
            int side = wx < 42 || wx >= RINK_W - 42;
            if (from_b || backdrop) {
                if (side) {
                    if (from_b || backdrop) c = lake_scenery(wx, wy_b);
                } else if (backdrop) {
                    c = lake_ice(wx, wy_b);
                } else if (from_b) {
                    int p; int ex = extend_plane_x(wx) & (pw * 8 - 1), ey = (line + vb) & (ph * 8 - 1);
                    (void)p;
                    uint16_t e = vr16(v, pb + ((ey >> 3) * pw + (ex >> 3)) * 2);
                    if (crowd_tile(v, e)) c = lake_scenery(wx, wy_b);
                }
            }
        }
        out[x] = c;
    }
}

/* ------------------------------------------------------------------ */
/* Overlay text                                                        */
/* ------------------------------------------------------------------ */
static void draw_text_line(uint32_t *out, int width, int line, int x0, int y0, const char *s, uint32_t fg)
{
    int ry = line - y0;
    if (ry < 0 || ry >= NHL94_FONT_H) return;
    for (int i = 0; s[i]; i++) {
        int c = (unsigned char)s[i];
        if (c < 32 || c > 126) c = '?';
        uint8_t bits = NHL94_FONT[c - 32][ry];
        for (int b = 0; b < 5; b++) {
            int x = x0 + i * NHL94_FONT_W + b;
            if (x >= 0 && x < width && (bits >> (7 - b)) & 1) out[x] = fg;
        }
    }
}

static inline uint32_t dim(uint32_t c) { return 0xFF000000u | ((c >> 2) & 0x3F3F3Fu); }

/* Menu text lines, rebuilt each frame from current settings. */
static int menu_lines(char lines[][64])
{
    Item *items = menu_items();
    int cnt = menu_count(), n = 0, lw = 0;
    for (int i = 0; i < cnt; i++) { int l = (int)strlen(items[i].label); if (l > lw) lw = l; }
    snprintf(lines[n++], 64, s_menu ? "SETTINGS > ASSETS" : "SETTINGS");
    for (int i = 0; i < cnt; i++) {
        if (items[i].value)
            snprintf(lines[n++], 64, "%c%-*s %s", i == s_sel ? '>' : ' ', lw + 1, items[i].label,
                     items[i].names[*items[i].value]);
        else
            snprintf(lines[n++], 64, "%c%s", i == s_sel ? '>' : ' ', items[i].count && s_quit_armed ? "Press again to quit" : items[i].label);
    }
#ifdef __ANDROID__
    snprintf(lines[n++], 64, "START/A CHOOSE  MENU/SELECT CLOSE");
#else
    snprintf(lines[n++], 64, "ESC/B BACK  `/SELECT CLOSE");
#endif
    return n;
}

static void overlay_scanline(const GVDP *v, int line, uint32_t *out, int width)
{
    (void)v;
    const int lh = 10;
    if (S.info) {
        char buf[96];
        uint32_t h = s_vint_handler;
        snprintf(buf, sizeof buf, "%s %dPX VINT %06X CAM %d,%d SPR %d",
                 s_rink ? "RINK" : "NATIVE", width, (unsigned)h, s_cam_x, s_cam_y, s_nspr);
        int w = (int)strlen(buf) * NHL94_FONT_W + 4;
        if (line < lh - 1) for (int x = 0; x < width && x < w; x++) {
            out[x] = dim(out[x]); if (x < LAYER_W && line < 224) s_layer[line][x] = 4; }
        draw_text_line(out, width, line, 2, 1, buf, 0xFFFFFF60u);
    }
    if (!s_open) return;
    char lines[NITEMS_MAX + 2][64];
    int n = menu_lines(lines), maxc = 0;
    for (int i = 0; i < n; i++) { int l = (int)strlen(lines[i]); if (l > maxc) maxc = l; }
    int bw = maxc * NHL94_FONT_W + 8, bh = n * lh + 6;
    int x0 = (width - bw) / 2 + 4;                 /* centred: fits any width */
    if (x0 < 4) x0 = 4;
    int y0 = 16;
    if (line < y0 - 4 || line >= y0 - 4 + bh) return;
    for (int x = x0 - 4; x < x0 - 4 + bw && x < width; x++) if (x >= 0) {
        out[x] = dim(out[x]); if (x < LAYER_W && line < 224) s_layer[line][x] = 4; }
    for (int i = 0; i < n; i++) {
        uint32_t fg = i == 0 ? 0xFFFFD040u : i == n - 1 ? 0xFF8090A0u
                    : (i - 1 == s_sel ? 0xFFFFFFFFu : 0xFFB0C4D8u);
        draw_text_line(out, width, line, x0, y0 + i * lh, lines[i], fg);
    }
}

/* ------------------------------------------------------------------ */
/* High-refresh interpolation (host only)                              */
/* ------------------------------------------------------------------ */
/* Snapshot the VDP each completed frame; in-between images re-render the
 * latest snapshot with the camera and each sprite placed between their
 * previous and current positions. Sprites are matched by tile slot (each
 * player streams its animation into a fixed VRAM slot); pieces with no
 * match or a large jump snap to the latest position. */
static GVDP s_snap[2], s_scratch;
static NHL94Actors s_snap_actors[2], s_scratch_actors;
static int s_snap_ok[2], s_snap_rink[2], s_snap_w[2], s_cur;
static int s_present_on;

static void presentation_reset_impl(void) { s_snap_ok[0] = s_snap_ok[1] = 0; }
static void presentation_set(int on) { s_present_on = on; presentation_reset_impl(); }
static void v_presentation_configure(int enabled) { presentation_set(enabled && S.smooth != SM_OFF); }

static void v_presentation_capture(const GVDP *vdp, int line, const uint32_t *image, int width,
                                   int native_w, const struct GVDPRasterRow *raster)
{
    (void)image; (void)native_w; (void)raster;
    if (!s_present_on || line != 0) return;
    s_cur ^= 1;
    memcpy(&s_snap[s_cur], vdp, sizeof *vdp);
    s_snap_actors[s_cur] = s_live;
    s_snap_ok[s_cur] = 1; s_snap_rink[s_cur] = s_rink; s_snap_w[s_cur] = width;
    if (getenv("NHL94_INTERP_DEBUG") && s_rink) {
        static int k; if (++k % 120 == 0) {
            int nz = 0; for (int i = 0; i < 64; i++) nz += vdp->cram[i] != 0;
            fprintf(stderr, "[nhl94-video] capture: cram nonzero=%d reg1=%02X reg7=%02X vsram1=%d argb(cram1)=%08X img0=%08X\n",
                    nz, vdp->reg[1], vdp->reg[7], vdp->vsram[1],
                    genesis_dac_cram_to_argb(vdp->cram[1], GENESIS_DAC_NORMAL), image ? image[width / 2] : 0);
        } }
}

typedef struct { unsigned entry; int x, y; uint16_t attr; } SprRec;
static int read_sprites(const GVDP *v, SprRec *out)
{
    unsigned st = (v->reg[5] & 0x7Eu) << 9, link = 0; int n = 0;
    for (int guard = 0; guard < 80; guard++) {
        unsigned e = st + link * 8;
        out[n].entry = e;
        out[n].y = vr16(v, e) & 0x3FF;
        out[n].attr = vr16(v, e + 4);
        out[n].x = vr16(v, e + 6) & 0x1FF;
        n++;
        link = v->vram[(e + 3) & 0xFFFF] & 0x7F;
        if (!link || link >= 80) break;
    }
    return n;
}
static inline void vw16(GVDP *v, unsigned a, uint16_t val)
{
    v->vram[a & 0xFFFF] = (uint8_t)(val >> 8); v->vram[(a + 1) & 0xFFFF] = (uint8_t)val;
}
static inline int lerp_i(int a, int b, double t) { return a + (int)((b - a) * t + (b >= a ? 0.5 : -0.5)); }

static int v_interpolate(double phase, uint32_t *image, int stride, int height)
{
    int c = s_cur, p = c ^ 1;
    if (!s_present_on || !s_snap_ok[c] || !s_snap_ok[p] || !s_snap_rink[c] || !s_snap_rink[p]) return 0;
    if (s_snap_w[c] != s_snap_w[p] || s_snap_w[c] > stride) return 0;
    const GVDP *A = &s_snap[p], *B = &s_snap[c];
    if ((A->reg[11] & 3) || (B->reg[11] & 3)) return 0;      /* full-screen hscroll only */
    memcpy(&s_scratch, B, sizeof s_scratch);
    if (phase < 0) phase = 0; else if (phase > 1) phase = 1;
    /* Camera: plane B hscroll (table entry 0) and vscroll (10-bit wrap). */
    unsigned hsA = (A->reg[13] & 0x3Fu) << 10, hsB = (B->reg[13] & 0x3Fu) << 10;
    int ha = (int16_t)vr16(A, hsA + 2), hb = (int16_t)vr16(B, hsB + 2);
    if (abs(hb - ha) < 64) vw16(&s_scratch, hsB + 2, (uint16_t)lerp_i(ha, hb, phase));
    int va = A->vsram[1] & 0x3FF, vb = B->vsram[1] & 0x3FF, dv = ((vb - va + 512) & 1023) - 512;
    if (abs(dv) < 64) s_scratch.vsram[1] = (uint16_t)((va + lerp_i(0, dv, phase)) & 0x3FF);
    /* Sprites. */
    static SprRec sa[80], sb[80]; static uint8_t used[80];
    int na = read_sprites(A, sa), nb = read_sprites(B, sb), matched = 0, moved = 0;
    memset(used, 0, sizeof used);
    memset(s_alt_ok, 0, sizeof s_alt_ok);
    for (int i = 0; i < nb; i++) {
        int best = -1, bd = 1 << 30;
        for (int j = 0; j < na; j++) {
            if (used[j] || (sa[j].attr & 0x67FF) != (sb[i].attr & 0x67FF)) continue;
            int d = abs(sa[j].x - sb[i].x) + abs(sa[j].y - sb[i].y);
            if (d < bd) { bd = d; best = j; }
        }
        if (best < 0 || bd > 40) continue;
        used[best] = 1; matched++; moved += bd > 0;
        { unsigned li = (sb[i].entry - ((B->reg[5] & 0x7Eu) << 9)) / 8;
          if (S.anim_blend == AB_DITHER && li < 80) {
              /* same slot: the pose changed if the tile graphics differ */
              unsigned t0 = (sb[i].attr & 0x7FF) << 5, sz = (unsigned)(((B->vram[(sb[i].entry + 2) & 0xFFFF] >> 2 & 3) + 1) *
                             ((B->vram[(sb[i].entry + 2) & 0xFFFF] & 3) + 1)) * 32u;
              if (t0 + sz <= 0x10000 && memcmp(&A->vram[t0], &B->vram[t0], sz)) {
                  s_alt_attr[li] = sa[best].attr; s_alt_ok[li] = 1; } } }
        int x = lerp_i(sa[best].x, sb[i].x, phase), y = lerp_i(sa[best].y, sb[i].y, phase);
        vw16(&s_scratch, sb[i].entry + 6, (uint16_t)((vr16(B, sb[i].entry + 6) & ~0x1FF) | (x & 0x1FF)));
        vw16(&s_scratch, sb[i].entry, (uint16_t)((vr16(B, sb[i].entry) & ~0x3FF) | (y & 0x3FF)));
    }
    /* Pose changes that moved to a different tile slot: pair leftover
     * sprites by palette and size, if close; they blend instead of popping. */
    if (S.anim_blend == AB_DITHER) {
        unsigned stB = (B->reg[5] & 0x7Eu) << 9;
        for (int i = 0; i < nb; i++) {
            unsigned li = (sb[i].entry - stB) / 8;
            if (li >= 80 || s_alt_ok[li]) continue;
            uint8_t szb = B->vram[(sb[i].entry + 2) & 0xFFFF];
            int best = -1, bd = 13;
            for (int j = 0; j < na; j++) {
                if (used[j] || ((sa[j].attr ^ sb[i].attr) & 0x6000)) continue;
                if ((A->vram[(sa[j].entry + 2) & 0xFFFF] & 0x0F) != (szb & 0x0F)) continue;
                int d = abs(sa[j].x - sb[i].x) + abs(sa[j].y - sb[i].y);
                if (d < bd) { bd = d; best = j; }
            }
            if (best >= 0) { used[best] = 1; s_alt_attr[li] = sa[best].attr; s_alt_ok[li] = 1; }
        }
    }
    s_scratch_actors = s_snap_actors[c];
    for (int i = 0; i < s_scratch_actors.count; i++) for (int j = 0; j < s_snap_actors[p].count; j++) {
        NHL94Actor *to = &s_scratch_actors.a[i]; const NHL94Actor *from = &s_snap_actors[p].a[j];
        if (from->address != to->address || abs(from->x - to->x) + abs(from->y - to->y) > 40) continue;
        to->x = lerp_i(from->x, to->x, phase); to->y = lerp_i(from->y, to->y, phase);
    }
    s_actors = &s_scratch_actors;
    s_blend_A = S.anim_blend == AB_DITHER ? A : NULL;
    s_blend_phase = phase;
    int w = s_snap_w[c];
    memset(s_tile_class, 0, sizeof s_tile_class);
    for (int line = 0; line < height && line < 224; line++) {
        uint32_t *row = image + (size_t)line * (size_t)stride;
        compose_rink_line(&s_scratch, line, row, w);
        overlay_scanline(&s_scratch, line, row, w);
    }
    s_blend_A = NULL;
    s_actors = &s_live;
    if (getenv("NHL94_INTERP_DEBUG")) { static int k; if (++k % 240 == 0)
        fprintf(stderr, "[nhl94-video] interp: phase=%.2f sprites %d, matched %d, moving %d, pose-blends %d\n",
                phase, nb, matched, moved, (int)(memchr(s_alt_ok, 1, sizeof s_alt_ok) ? ({int c2=0; for (int q=0;q<80;q++) c2+=s_alt_ok[q]; c2;}) : 0)); }
    static int dumped, seen;
    const char *skip = getenv("NHL94_INTERP_SKIP");
    int blends = 0, bx = -1, by = -1;
    for (int q = 0; q < nb; q++) {
        unsigned li = (sb[q].entry - ((B->reg[5] & 0x7Eu) << 9)) / 8;
        if (li < 80 && s_alt_ok[li]) { blends++; if (bx < 0) { bx = sb[q].x - 128 + (w - 256) / 2; by = sb[q].y - 128; } }
    }
    if (!dumped && getenv("NHL94_INTERP_DUMP") && phase > 0.4 && phase < 0.6 &&
        (!getenv("NHL94_INTERP_NEED_BLEND") || blends > 0) &&
        ++seen > (skip ? atoi(skip) : 0)) {
        fprintf(stderr, "[nhl94-video] blend sprite at %d,%d (%d blends)\n", bx, by, blends);
        dumped = 1;
        FILE *f = fopen(getenv("NHL94_INTERP_DUMP"), "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", w, height);
            for (int y = 0; y < height; y++) for (int x = 0; x < w; x++) {
                uint32_t px = image[(size_t)y * stride + x];
                fputc((px >> 16) & 255, f); fputc((px >> 8) & 255, f); fputc(px & 255, f);
            }
            fclose(f);
            fprintf(stderr, "[nhl94-video] dumped interpolated frame at phase %.2f\n", phase);
        }
    }
    return 1;
}


/* ------------------------------------------------------------------ */
/* Hi-res presentation hook (runner: game_video_hires_frame)           */
/* ------------------------------------------------------------------ */
int game_video_hires_frame(const uint32_t *native, int w, int h, int stride,
                           const uint32_t **out, int *out_w, int *out_h)
{
    static uint32_t *buf; static size_t cap;
    if (getenv("NHL94_HD_DEBUG")) { static int k; if (++k % 600 == 1)
        fprintf(stderr, "[nhl94-video] hires hook: style=%d theme=%d rink=%d w=%d h=%d frame_w=%d\n",
                S.rink_style, S.theme, s_rink, w, h, s_frame_w); }
    int hd_rink = S.rink_style == RS_HD && S.theme == THEME_ARENA;
    int smooth_spr = S.players == PS_SMOOTH;
    if ((!hd_rink && !smooth_spr) || !s_rink || h != 224 || w != s_frame_w || w > LAYER_W)
        return 0;
    if (hd_rink && !nhl94_hd_ready()) nhl94_hd_bake();
    size_t need = (size_t)w * 3 * h * 3;
    if (need > cap) { free(buf); buf = (uint32_t *)malloc(need * sizeof *buf); cap = buf ? need : 0; }
    if (!buf) return 0;
    NHL94HdLayers L = { &s_layer[0][0], &s_bpal[0][0], &s_bglay[0][0], &s_sprcol[0][0], &s_bgcol[0][0], LAYER_W };
    if (!nhl94_hd_present(native, w, h, stride, &L, s_frame_pad, s_frame_hb, s_frame_vb,
                          S.center_logo == LOGO_ORIGINAL, hd_rink, smooth_spr, buf))
        return 0;
    *out = buf; *out_w = w * 3; *out_h = h * 3;
    if (getenv("NHL94_HD_DUMP")) {
        static int n; const char *at = getenv("NHL94_HD_DUMP_AT");
        if (++n == (at ? atoi(at) : 300)) {
            FILE *f = fopen(getenv("NHL94_HD_DUMP"), "wb");
            if (f) { fprintf(f, "P6\n%d %d\n255\n", w * 3, h * 3);
                for (size_t i = 0; i < (size_t)w * 3 * h * 3; i++) { fputc(buf[i] >> 16 & 255, f); fputc(buf[i] >> 8 & 255, f); fputc(buf[i] & 255, f); }
                fclose(f); fprintf(stderr, "[nhl94-video] dumped HD frame\n"); }
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* GameVideo                                                           */
/* ------------------------------------------------------------------ */
/* The engine has a widescreen switch of its own, off by default. Ours is in the menu and the launcher, so that one is ignored. */
static int v_configure(const char *mode) { (void)mode; return 1; }
static int v_enabled(void) { return S.ws != WS_OFF; }
static int v_width(int dw, int dh, int nw, int nh)
{
    (void)dw; (void)dh; (void)nh;
    int w = WS_WIDTHS[S.ws];
    return w > nw ? w : 0;
}
/* Always ours, so the menu can show a frozen picture whatever is turned on. */
static int v_renderer_enabled(void) { return 1; }
static int anything_on(void)
{
    return S.ws != WS_OFF || S.theme != THEME_ARENA || S.rink_style == RS_HD || S.players == PS_SMOOTH || S.anim_blend == AB_DRAWN ||
           S.unlimited_sprites || S.floor == FLOOR_GRAY || getenv("NHL94_RENDER_TEST") != NULL;
}

/* The last frame as the game left it, for redrawing while it is frozen. */
static GVDP s_held;
static uint32_t s_held_rows[224][320];
static int s_held_w, s_known;

/* A line of a screen that isn't live play: the game's own picture in the middle, continued to both sides. */
static void screen_line(const GVDP *v, int line, const uint32_t *native, int native_w, uint32_t *out, int width)
{
    int pad = (width - native_w) / 2;
    if (pad < 0) pad = 0;
    for (int x = 0; x < width; x++) out[x] = 0xFF000000u;
    memcpy(out + pad, native, (size_t)(native_w < width ? native_w : width) * sizeof *out);
    if (s_known && pad > 0) nhl94_screen_sides(v, line, native, native_w, out, width);
}

static long s_test_lines, s_test_bad;
static void v_scanline_lazy(const GVDP *v, int line, int native_w, uint32_t *out, int width,
                            GameVideoNativeRow native_row, void *ctx)
{
    if (line == 0) {
        s_last_vdp = v;
        s_rink = is_rink_scene(v);
        s_vint_handler = m68k_read32(0xFFFFB03Au) & 0xFFFFFF;
        if (getenv("NHL94_RINK_LOG")) {
            static int last = -1; static unsigned long fno;
            fno++;
            if (s_rink != last) { fprintf(stderr, "[nhl94-video] f%lu rink=%d handler=%06X\n", fno, s_rink, (unsigned)s_vint_handler); last = s_rink; }
        }
        memcpy(&s_held, v, sizeof s_held); s_held_w = native_w;
        s_known = !s_rink && nhl94_screen_begin(v, native_w);
        if (s_rink) nhl94_actors_frame(v, (width - native_w) / 2, S.anim_blend == AB_DRAWN, &s_live);
        s_actors = &s_live;
        memset(s_tile_class, 0, sizeof s_tile_class);
        if (s_test_lines && (s_test_lines % (224 * 300)) == 0)
            fprintf(stderr, "[nhl94-video] render test: %ld of %ld rink lines differ from native\n",
                    s_test_bad, s_test_lines);
    }
    if (!s_rink || !anything_on()) {
        const uint32_t *n = native_row(ctx);
        if (line < 224 && native_w <= 320) memcpy(s_held_rows[line], n, (size_t)native_w * sizeof *n);
        if (!s_rink) screen_line(v, line, n, native_w, out, width); else memcpy(out, n, (size_t)width * sizeof *out);
        return;
    }
    compose_rink_line(v, line, out, width);
    if (getenv("NHL94_RENDER_TEST") && width == native_w && S.theme == THEME_ARENA) {
        const uint32_t *n = native_row(ctx);
        s_test_lines++;
        int diff = 0;
        for (int x = 0; x < width; x++) if ((out[x] | 0xFF000000u) != (n[x] | 0xFF000000u)) diff++;
        if (diff) s_test_bad++;
        static int shown;
        if (diff && shown < 5) { shown++; fprintf(stderr, "[nhl94-video] line %d: %d px differ\n", line, diff); }
    }
}

/* ------------------------------------------------------------------ */
/* The frozen picture behind the menu (runner: game_video_frozen_frame) */
/* ------------------------------------------------------------------ */
int game_video_menu_open(void) { return s_open; }
#ifdef __ANDROID__
/* ThumbView.java asks whether a slide should skate or move through a menu. Pausing counts as a menu. */
#include <jni.h>
JNIEXPORT jboolean JNICALL Java_io_github_wylew_nhl94_GameActivity_playing(JNIEnv *env, jclass type) { (void)env; (void)type; return s_rink && !s_open; }
#endif

/* While the menu is open the game doesn't run. Redraws its last frame with the current settings, so changes show at once. */
int game_video_frozen_frame(const uint32_t **out, int *w, int *h, int *stride, int *view_w)
{
    static uint32_t image[224][LAYER_W];
    if (!s_open || !s_held_w) return 0;
    nhl94_dev_frame();
    if (!s_open) return 0;
    int width = WS_WIDTHS[S.ws] > s_held_w ? WS_WIDTHS[S.ws] : s_held_w;
    s_known = !s_rink && nhl94_screen_begin(&s_held, s_held_w);
    if (s_rink) nhl94_actors_frame(&s_held, (width - s_held_w) / 2, S.anim_blend == AB_DRAWN, &s_live);
    s_actors = &s_live;
    memset(s_tile_class, 0, sizeof s_tile_class);
    for (int line = 0; line < 224; line++) {
        if (s_rink) compose_rink_line(&s_held, line, image[line], width);
        else screen_line(&s_held, line, s_held_rows[line], s_held_w, image[line], width);
        overlay_scanline(&s_held, line, image[line], width);
    }
    /* NHL94_FREEZE_TEST=frame: opens the menu at that frame for 40 passes, saving the picture as freeze.ppm. */
    static int passes;
    if (getenv("NHL94_FREEZE_TEST") && ++passes == 40) {
        FILE *f = fopen("freeze.ppm", "wb"); s_open = 0;
        if (f) { fprintf(f, "P6\n%d 224\n255\n", width);
            for (int y = 0; y < 224; y++) for (int x = 0; x < width; x++) { uint32_t c = image[y][x]; fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f); }
            fclose(f); }
    }
    *out = &image[0][0]; *w = *view_w = width; *h = 224; *stride = LAYER_W;
    const uint32_t *big; int bw, bh;
    if (game_video_hires_frame(*out, width, 224, LAYER_W, &big, &bw, &bh)) { *out = big; *w = *stride = bw; *h = bh; }
    return 1;
}

const GameVideo nhl94_video = {
    .configure = v_configure,
    .enabled = v_enabled,
    .width = v_width,
    .overlay_scanline = overlay_scanline,
    .scanline_lazy = v_scanline_lazy,
    .renderer_enabled = v_renderer_enabled,
    .presentation_configure = v_presentation_configure,
    .presentation_capture = v_presentation_capture,
    .interpolate = v_interpolate,
    .presentation_reset = presentation_reset_impl,
};
