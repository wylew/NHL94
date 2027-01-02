/* nhl94_screens.c: see nhl94_screens.h.
 *
 * The game has no art beyond the edges of these screens, so each is continued from its own: the blue pattern carries on
 * repeating, the setup rink's boards run on down with the arena crowd behind them, the scoreboard gets more roof, crowd, glass and ice,
 * and the title painting's boards follow their perspective. Everything is read from video memory and the live palette,
 * so fades and team colours work by themselves. A screen is recognised by comparing it with its background map in the
 * ROM; one we don't recognise keeps black sides. */
#include "nhl94_screens.h"
#include "nhl94_actors.h"
#include "nhl94_league.h"
#include "genesis_runtime.h"
#include "video/genesis_vdp.h"
#include "video/genesis_dac.h"
#include <stdlib.h>
#include <string.h>

enum { NONE, FLAT, PATTERN, SETUP, BOARD, TITLE, PHOTO, BRACKET };
enum { CARDS_MAP = 0xE91C0, BOARD_MAP = 0xBDB6A, ROWS = 28 };
/* ROM hacks replace these pictures, so they are found through the game's own instructions. A picture starts with offsets to
 * its palette and its map, and the map with its width and height. */
static unsigned picture_map(unsigned instruction)
{
    unsigned at = (unsigned)g_rom[instruction + 1] << 16 | (unsigned)g_rom[instruction + 2] << 8 | g_rom[instruction + 3];
    unsigned map = at + ((unsigned)g_rom[at + 5] << 16 | (unsigned)g_rom[at + 6] << 8 | g_rom[at + 7]);
    return map + 4 < 0x3FF000 ? map + 4 : 0;
}
#define PATTERN_MAP picture_map(0x173D8)
#define SETUP_MAP picture_map(0xF823C)
static int original_art(void) { return SETUP_MAP == 0x4D62E; }      /* our continuations of the '94 pictures only fit those */
static int s_photo_w;               /* cells across the layer a photo is on */
static unsigned s_photo;            /* and where it is */
static int s_kind, s_base;          /* s_base: where the background's tiles start in video memory */

static uint16_t s_cram[2][64];      /* the title's palette, last frame and this one */

static inline int word(const GVDP *v, unsigned a) { a &= 0xFFFF; return v->vram[a] << 8 | v->vram[(a + 1) & 0xFFFF]; }
static inline int rom(unsigned a) { return g_rom[a] << 8 | g_rom[a + 1]; }
static inline uint32_t colour(const GVDP *v, int i) { return genesis_dac_cram_to_argb(v->cram[i & 63], GENESIS_DAC_NORMAL); }
static inline int mod(int a, int n) { a %= n; return a < 0 ? a + n : a; }
static inline int bounce(int a, int n) { a = mod(a, 2 * n); return a < n ? a : 2 * n - 1 - a; }      /* back and forth, so no seams */

static int tile_px(const GVDP *v, int entry, int x, int y)
{
    x &= 7; y &= 7;
    if (entry & 0x800) x = 7 - x;
    if (entry & 0x1000) y = 7 - y;
    int b = v->vram[(((entry & 0x7FF) << 5) + y * 4 + (x >> 1)) & 0xFFFF];
    b = x & 1 ? b & 15 : b >> 4;
    return b ? (entry >> 13 & 3) << 4 | b : 0;
}
/* A pixel of the background layer. */
static uint32_t back(const GVDP *v, int x, int y)
{
    int i = tile_px(v, word(v, ((v->reg[4] & 7u) << 13) + ((y >> 3 & 31) * 64 + (x >> 3 & 63)) * 2), x, y);
    return colour(v, i ? i : v->reg[7]);
}

/* How much of a layer is this map from the ROM, in percent, or 0 if too little to be sure. Boxes drawn over it are fine. Only counts places where the map changes
 * from one cell to the next, so an empty layer never looks like a plain part of the map. */
static int is_map_on(const GVDP *v, unsigned layer, int layer_w, unsigned map, int w)
{
    int same = 0, all = 0, bases[32], votes[32], n = 0;
    for (int y = 0; y < ROWS; y++) for (int x = 1; x < w; x++) {
        unsigned r = map + (unsigned)(y * w + x) * 2, p = layer + (unsigned)(y * layer_w + x) * 2;
        if (rom(r) == rom(r - 2)) continue;
        all++;
        if (word(v, p) - word(v, p - 2) != rom(r) - rom(r - 2)) continue;
        same++;
        int base = word(v, p) - rom(r), k = 0;
        while (k < n && bases[k] != base) k++;
        if (k == n && n < 32) { bases[n] = base; votes[n++] = 0; }
        if (k < n) votes[k]++;
    }
    for (int k = 0, best = 0; k < n; k++) if (votes[k] > best) { best = votes[k]; s_base = bases[k]; }   /* where its tiles start */
    return same * 4 > all ? same * 100 / all : 0;
}
static int is_map(const GVDP *v, unsigned layer, unsigned map, int w) { return is_map_on(v, layer, 64, map, w); }

/* The blue pattern repeats 10 cells across and 4 down, and every 9 cells down. s_pattern is one repeat of it.
 * s_kept is a copy from a screen that has been up for half a second, so its tiles have certainly finished loading. */
static uint8_t s_pattern[72][80], s_kept[72][80];
static int s_pattern_kept, s_steady, s_own_colours;    /* the last: draw the kept copy in the colours it had */
static uint16_t s_kept_cram[64];
static uint32_t faded(const GVDP *v, int c);
static void keep_pattern(const GVDP *v)
{
    for (int y = 0; y < 72; y++) for (int x = 0; x < 80; x++)
        s_pattern[y][x] = (uint8_t)tile_px(v, rom(PATTERN_MAP + (unsigned)((y >> 3) * 40 + (x >> 3)) * 2) + s_base, x, y);
    if (++s_steady == 30) { memcpy(s_kept, s_pattern, sizeof s_kept); memcpy(s_kept_cram, v->cram, sizeof s_kept_cram); s_pattern_kept = 1; }
}

int nhl94_screen_begin(const GVDP *v, int native_w)
{
    int plane = v->reg[4] & 7, size = v->reg[16] & 0x33;
    unsigned b = (unsigned)plane << 13, a = (v->reg[2] & 0x38u) << 10, window = (v->reg[3] & (native_w == 320 ? 0x3Cu : 0x3Eu)) << 10;
    s_kind = NONE; s_own_colours = 0;
    if (!(v->reg[1] & 0x40)) { s_steady = 0; return 0; }
    if (plane == 5 && size == 3) {      /* the title, and the logos before it */
        if (original_art()) s_kind = native_w == 256 ? TITLE : FLAT;
        else { s_kind = PHOTO; s_photo = b; s_photo_w = 128; }
    }
    else if (plane == 6 && size == 1 && native_w == 320) {
        /* whichever matches best: some of these maps look alike */
        int setup_ = is_map(v, b, SETUP_MAP, 40), cards = is_map(v, window, CARDS_MAP, 40), best = 0;
        unsigned on = 0, places[3] = { window, a, b };
        for (int i = 0; i < 3; i++) { int m = is_map(v, places[i], PATTERN_MAP, 40); if (m > best) { best = m; on = places[i]; } }
        if (setup_ > best && setup_ >= cards) {
            s_kind = original_art() ? SETUP : PHOTO; s_photo = b; s_photo_w = 64;
        } else if (cards > best) {      /* the player cards have this pattern's border, but only some of its tiles */
            s_kind = s_pattern_kept ? PATTERN : FLAT; s_own_colours = 1; memcpy(s_pattern, s_kept, sizeof s_pattern);
        } else if (best) {
            is_map(v, on, PATTERN_MAP, 40); s_kind = PATTERN; keep_pattern(v);      /* once more, to find where its tiles are */
        }
    } else if (plane == 6 && size == 1 && is_map(v, b, BOARD_MAP, 32)) s_kind = BOARD;
    else if (plane == 6 && size == 3 && native_w == 320 && is_map_on(v, b, 128, PATTERN_MAP, 40)) { s_kind = BRACKET; keep_pattern(v); }
    if (s_kind != PATTERN && s_kind != BRACKET) s_steady = 0;
    if (s_kind == TITLE) { memcpy(s_cram[0], s_cram[1], sizeof s_cram[0]); memcpy(s_cram[1], v->cram, sizeof s_cram[1]); }
    return s_kind != NONE;
}

/* `x` is outside 0..319. */
static uint32_t pattern(const GVDP *v, int x, int y)
{
    int across = x >= 0 ? x / 80 : -((79 - x) / 80), i = s_pattern[mod(y - across * 32, 72)][x - across * 80];
    if (s_own_colours) return faded(v, s_kept_cram[i]);
    return colour(v, i ? i : v->reg[7]);
}

/* A colour that isn't in this screen's palette, dimmed to match if the screen is fading. */
static uint32_t faded(const GVDP *v, int c)
{
    static uint16_t cram[64]; static int now, full = 1, lit = 1, black;
    if (black != !(g_ram[0xBD2A] | g_ram[0xBD2B]) || memcmp(cram, v->cram, sizeof cram)) {
        black = !(g_ram[0xBD2A] | g_ram[0xBD2B]); memcpy(cram, v->cram, sizeof cram); now = full = 0;
        for (int i = 0; i < 64; i++) {
            int goal = g_ram[0xBD28 + i * 2] << 8 | g_ram[0xBD29 + i * 2];     /* the palette it is fading to */
            for (int k = 1; k < 12; k += 4) { now += cram[i] >> k & 7; full += goal >> k & 7; }
        }
        if (full) lit = full; else full = lit;      /* fading out: the goal is black, so compare with how it was */
        if (now > full) now = full;
    }
    int out = 0;
    for (int k = 1; k < 12; k += 4) out |= ((c >> k & 7) * now + full / 2) / full << k;
    return genesis_dac_cram_to_argb((uint16_t)out, GENESIS_DAC_NORMAL);
}

/* The rink behind the setup menu. `d` is how far outside the picture, from 1. Both sides are the same.
 *
 * Everything runs parallel to the foot of the boards, which goes 5 across for every 12 down. In the lower part the boards
 * and glass carry on, with steps and crowd behind. Further up are the penalty boxes, which are deeper than the original
 * picture shows: their rows carry on to a back wall, and the crowd starts behind that. */
static uint32_t setup(const GVDP *v, int d, int y, int right)
{
    enum { ICE_SHADOW = 0xAAA, KICK_PLATE = 0x2AC, BLACK = 0, BOARDS = 0xCCC, EDGE = 0x444, WALL = 0x888, GLASS = 0xC86, GLINT = 0xEA8, RAIL = 0xCCC };
    enum { GLASS_END = 23, STEPS = 10, BOX_BACK = 56, BOX_END = 76 };
    int foot = (122 - y) * 5 / 12, in = foot + d;       /* how far behind the foot of the boards this is */
    if (in < -6) return colour(v, v->reg[7]);
    if (in < 0) return (d + y) & 1 ? faded(v, ICE_SHADOW) : colour(v, v->reg[7]);
    int steps = GLASS_END;
    if (in < GLASS_END && y > 60) {
        int post = (y + in / 2) % 36 == 0;
        if (in < 2) return faded(v, KICK_PLATE);
        if (in < 3) return faded(v, BLACK);
        if (in < 11) return faded(v, post ? WALL : BOARDS);
        if (in < 12) return faded(v, EDGE);
        if (in < 21) return faded(v, post ? EDGE : (y + in * 2) % 36 < 7 ? GLINT : GLASS);
        return faded(v, in == 21 ? RAIL : EDGE);
    }
    if (y < BOX_END + 3) {
        if (in < BOX_BACK) {
            if (y >= BOX_END) return faded(v, y == BOX_END ? RAIL : EDGE);      /* the near side of the last box */
            int x = (y < 24 ? 20 : 8) + mod(-d, 4);
            return back(v, right ? 319 - x : x, y);
        }
        if (in < BOX_BACK + 6) return faded(v, in == BOX_BACK || in == BOX_BACK + 5 ? EDGE : in == BOX_BACK + 1 ? RAIL : WALL);
        steps = BOX_BACK + 6;
    }
    if (in < steps + STEPS) return faded(v, nhl94_steps_colour(in - steps, y));
    return faded(v, nhl94_crowd_colour(d, y));
}

/* The playoffs' bracket is wider than the screen, and the game scrolls it. So there's more of the real thing to show, in front of the pattern. */
static uint32_t bracket(const GVDP *v, int x, int y)
{
    int scroll = word(v, ((v->reg[13] & 0x3Fu) << 10) + (v->reg[11] & 2 ? (unsigned)y * 4 : 0)) & 0x3FF, on = (x - scroll) & 1023;
    int i = tile_px(v, word(v, ((v->reg[2] & 0x38u) << 10) + (unsigned)((y >> 3) * 128 + (on >> 3)) * 2), on, y);
    return i ? colour(v, i) : pattern(v, x, y);
}

/* A photo from a ROM hack: mirrored at the edge and falling off into the dark, without the menus and lettering over it. */
static uint32_t photo(const GVDP *v, int d, int y, int right, int native_w, int pad)
{
    int x = right ? native_w - d : d - 1, wide = s_photo_w; unsigned layer = s_photo;
    if (y < (v->reg[18] & 31) * 8) { layer = (v->reg[3] & 0x3Eu) << 10; wide = native_w == 320 ? 64 : 32; }     /* the title's top is on the window layer */
    int i = tile_px(v, word(v, layer + (unsigned)((y >> 3) * wide + (x >> 3)) * 2), x, y);
    uint32_t c = colour(v, i ? i : v->reg[7]); int keep = 230 - 150 * d / (pad > 60 ? pad : 60);
    return 0xFF000000u | (c >> 16 & 255) * (unsigned)keep >> 8 << 16 | (c >> 8 & 255) * (unsigned)keep >> 8 << 8 | (c & 255) * (unsigned)keep >> 8;
}

/* The scoreboard. Same idea: `d` counts outwards, and the right side is a mirror image. */
static uint32_t board(const GVDP *v, int d, int y, int right)
{
#define AT(X, Y) back(v, right ? 255 - (X) : (X), Y)
    if (y < 64) return AT(bounce(-d, 20), y);           /* roof beams */
    if (y < 72) return AT(2, y);
    if (y < 144) {                                      /* crowd: below the screen it is clear right across */
        int x = mod(255 - (d - 1), 256);
        return AT(x, y < 104 ? y + 32 : y);
    }
    if (y < 177) return AT(7 + mod(-d - 7, 41), y);     /* glass and boards, one post to the next */
    return AT(36 + mod(-d, 64), y);                     /* ice */
#undef AT
}

/* The title painting: sampled from the finished picture, because it is built from several layers. The boards slope up to
 * the right, more steeply lower down, so each column further out is shifted to keep their lines straight. */
static uint32_t s_title[224][256];
static uint32_t title(const GVDP *v, int d, int y, int right)
{
    int shift = right ? -d * (y < 76 ? 4 : y > 140 ? 9 : 4 + (y - 76) * 5 / 64) / 64 : d / 8, from = y - shift;
    if (from < (right ? 73 : 91)) {     /* crowd: the patch under the left logo, back and forth */
        int row = from > 60 && from < 85 && !right ? from : 60 + bounce(from - 60, 25), x = bounce(d - 1 + (right ? 20 : 0), 56);
        return s_title[row][x];
    }
    if (from > 223) from = 223;
    uint32_t c = s_title[from][right ? 252 + (d - 1) % 4 : 3 - (d - 1) % 4];
    if (from > y && memcmp(s_cram[0], s_cram[1], sizeof s_cram[0]))        /* a row from last frame, mid-fade: catch it up */
        for (int i = 0; i < 64; i++) if (genesis_dac_cram_to_argb(s_cram[0][i], GENESIS_DAC_NORMAL) == c) return colour(v, i);
    return c;
}

/* Another league's title painting is wide enough by itself. In front of it, the lettering and badges sweep in from the sides. */
static uint32_t own_title(const GVDP *v, int x, int y)
{
    int scroll = word(v, ((v->reg[13] & 0x3Fu) << 10) + (unsigned)y * 4 + 2) & 0x3FF, on = (x - scroll) & 1023;
    int entry = word(v, ((v->reg[4] & 7u) << 13) + (unsigned)((y >> 3) * 128 + (on >> 3)) * 2), i = entry & 0x8000 ? tile_px(v, entry, on, y) : 0;
    return colour(v, i ? i : nhl94_title_art[y * nhl94_title_w + bounce(x + (nhl94_title_w - 256) / 2, nhl94_title_w)]);
}

/* Sprites that hang over the edge, such as the ice machine driving in. */
static void sprites(const GVDP *v, int line, int native_w, uint32_t *out, int width)
{
    int pad = (width - native_w) / 2; unsigned table = (v->reg[5] & (native_w == 320 ? 0x7Eu : 0x7Fu)) << 9, link = 0;
    static uint8_t taken[1024];
    for (int x = 0; x < width && x < 1024; x++) taken[x] = 0;
    for (int guard = 0; guard < 80; guard++) {
        unsigned e = table + link * 8;
        int y = (word(v, e) & 0x3FF) - 128, size = v->vram[(e + 2) & 0xFFFF], entry = word(v, e + 4), x = (word(v, e + 6) & 0x1FF) - 128;
        int w = ((size >> 2 & 3) + 1) * 8, h = ((size & 3) + 1) * 8;
        if (line >= y && line < y + h && x > -128) for (int i = 0; i < w; i++) {
            int at = x + i + pad;
            if (at < 0 || at >= width || at >= 1024 || (at >= pad && at < pad + native_w) || taken[at]) continue;
            int tx = entry & 0x800 ? w - 1 - i : i, ty = entry & 0x1000 ? y + h - 1 - line : line - y;
            int c = tile_px(v, (entry & 0xE000) | ((entry + (tx >> 3) * (h >> 3) + (ty >> 3)) & 0x7FF), tx, ty);
            if (c) { out[at] = colour(v, c); taken[at] = 1; }
        }
        link = v->vram[(e + 3) & 0xFFFF] & 0x7F;
        if (!link) break;
    }
}

void nhl94_screen_sides(const GVDP *v, int line, const uint32_t *native, int native_w, uint32_t *out, int width)
{
    int pad = (width - native_w) / 2;
    if (s_kind == TITLE) memcpy(s_title[line], native, sizeof s_title[line]);      /* lines still to come are last frame's */
    for (int d = 1; d <= pad; d++) for (int right = 0; right < 2; right++) {
        uint32_t c = 0;
        switch (s_kind) {
        case FLAT:    c = native[right ? native_w - 1 : 0]; break;
        case PATTERN: c = pattern(v, right ? native_w - 1 + d : -d, line); break;
        case BRACKET: c = bracket(v, right ? native_w - 1 + d : -d, line); break;
        case SETUP:   c = setup(v, d, line, right); break;
        case BOARD:   c = board(v, d, line, right); break;
        case PHOTO:   c = photo(v, d, line, right, native_w, pad); break;
        case TITLE:   c = nhl94_title_art ? own_title(v, right ? 255 + d : -d, line) : title(v, d, line, right); break;
        }
        out[right ? pad + native_w - 1 + d : pad - d] = c;
    }
    if (s_kind == BOARD || s_kind == BRACKET) sprites(v, line, native_w, out, width);
}
