/* nhl94_hair.c: see nhl94_hair.h.
 *
 * The skaters are some 500 small drawings made of 8 x 8 tiles, with heads about 7 dots wide. Skin only shows on the face and neck, so
 * that's how a head is found. How much of it shows, and which way the body leans from it, says which way she's looking. */
#include "nhl94_hair.h"
#include <stdlib.h>
#include <string.h>

enum { FRAMES = 0x5DE7A, C = 96, O = 48, DOTS = 8261 * 64, LINE = 2 };       /* C: a drawing's canvas, O: the player's own place in it */
enum { WIRE = 1, BLACK = 2, SKIN = 6, SKIN2 = 7, JERSEY = 11, JERSEY2 = 13, STICK = 14, SHADOW = 15 };
uint8_t nhl94_hair_dots[DOTS / 8 + 1], nhl94_hair_of[28][26]; int nhl94_has_hair;

typedef struct { uint8_t line[C][C], v[C][C]; int32_t dot[C][C]; } Drawing;       /* dot: where in the art it comes from, or -1 */
static uint32_t u16(const uint8_t *p) { return (uint32_t)(p[0] << 8 | p[1]); }
static uint32_t u32(const uint8_t *p) { return u16(p) << 16 | u16(p + 2); }

static void read_drawing(const uint8_t *rom, int frame, Drawing *d)
{
    const uint8_t *table = rom + FRAMES + u32(rom + FRAMES + 4), *first = table + u16(table + frame * 2), *end = table + u16(table + frame * 2 + 2);
    memset(d, 0, sizeof *d); memset(d->dot, 0xFF, sizeof d->dot);
    for (const uint8_t *p = end - 8; p >= first; p -= 8) {              /* back to front */
        int dx = (int16_t)u16(p), dy = (int16_t)u16(p + 2), tile = (int)u16(p + 4), spec = (int)u16(p + 6), w = ((spec >> 2 & 3) + 1) * 8, h = ((spec & 3) + 1) * 8;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int tx = spec & 0x800 ? w - 1 - x : x, ty = spec & 0x1000 ? h - 1 - y : y, X = O + dx + x, Y = O + dy + y;
            int32_t at = (tile + (tx >> 3) * (h >> 3) + (ty >> 3)) * 64 + (ty & 7) * 8 + (tx & 7);
            if (X < 0 || X >= C || Y < 0 || Y >= C || at >= DOTS) continue;
            int b = rom[FRAMES + 10 + at / 2]; b = at & 1 ? b & 15 : b >> 4;
            if (b) { d->line[Y][X] = (uint8_t)(spec >> 13 & 3); d->v[Y][X] = (uint8_t)b; }
            if (b || d->dot[Y][X] < 0) d->dot[Y][X] = at;
        }
    }
}
static int color(const Drawing *d, int y, int x) { return y >= 0 && y < C && x >= 0 && x < C && d->line[y][x] == LINE ? d->v[y][x] : 0; }
static int is_skin(const Drawing *d, int y, int x) { int v = color(d, y, x); return v == SKIN || v == SKIN2; }
static int is_helmet(const Drawing *d, int y, int x) { int v = color(d, y, x); return v >= JERSEY && v <= JERSEY2; }

typedef struct { int y, x; } Dot;
typedef struct { Dot skin[C]; int skins, y0, y1, x0, x1, left, right; float middle; } Head;      /* left, right: the helmet's edges, low down */
/* The patch of skin with the most helmet right above it. */
static int find_head(const Drawing *d, Head *best)
{
    static uint8_t seen[C][C]; int most = 0; memset(seen, 0, sizeof seen);
    for (int Y = 0; Y < C; Y++) for (int X = 0; X < C; X++) {
        if (seen[Y][X] || !is_skin(d, Y, X)) continue;
        Head h = { .y0 = C, .x0 = C }; Dot todo[C * 2]; int n = 1; float sum = 0; todo[0] = (Dot){ Y, X }; seen[Y][X] = 1;
        while (n) {
            Dot p = todo[--n]; if (h.skins < C) h.skin[h.skins++] = p;
            sum += (float)p.x; if (p.y < h.y0) h.y0 = p.y; if (p.y > h.y1) h.y1 = p.y; if (p.x < h.x0) h.x0 = p.x; if (p.x > h.x1) h.x1 = p.x;
            for (int y = p.y - 2; y <= p.y + 2; y++) for (int x = p.x - 2; x <= p.x + 2; x++)
                if (is_skin(d, y, x) && !seen[y][x] && n < C * 2) { seen[y][x] = 1; todo[n++] = (Dot){ y, x }; }
        }
        if (h.skins < 2) continue;
        h.middle = sum / (float)h.skins; h.left = C; h.right = -1;
        uint8_t got[C][C] = { { 0 } }; int helmet = 0;
        for (int x = h.x0 - 1; x <= h.x1 + 1; x++) if (is_helmet(d, h.y0 - 1, x) && n < C * 2) { got[h.y0 - 1][x] = 1; todo[n++] = (Dot){ h.y0 - 1, x }; }
        while (n) {
            Dot p = todo[--n]; helmet++;
            if (p.y >= h.y0 - 3) { if (p.x < h.left) h.left = p.x; if (p.x > h.right) h.right = p.x; }
            for (int k = 0; k < 4; k++) {
                int y = p.y + (k == 0) - (k == 1), x = p.x + (k == 2) - (k == 3); float off = (float)x - h.middle;
                if (y >= h.y0 - 6 && y <= h.y0 && off <= 5 && off >= -5 && is_helmet(d, y, x) && !got[y][x] && n < C * 2) { got[y][x] = 1; todo[n++] = (Dot){ y, x }; }
            }
        }
        if (helmet >= 6 && h.right >= 0 && helmet * C + h.skins > most) { most = helmet * C + h.skins; *best = h; }
    }
    return most > 0;
}

/* What each dot of the art becomes. Drawings share some tiles, so hair wins over the cage, and either over no change. */
static uint8_t *s_new;
static void put(const Drawing *d, int y, int x, int v)
{
    if (y < 0 || y >= C || x < 0 || x >= C || d->dot[y][x] < 0) return;     /* there's no tile there to paint on */
    uint8_t *n = &s_new[d->dot[y][x]];
    if (!*n || *n == BLACK || v == STICK) *n = (uint8_t)v;
}

static void paint(const Drawing *d, const Head *h, int frame, int goalie)
{
    static const int8_t SWAY[5] = { 0, 1, 1, 0, -1 }; int sway = SWAY[(frame - 1) % 5];       /* a stride is five drawings */
    if (h->y1 == h->y0 && h->skins <= 5) {              /* from behind: down her back */
        int x0 = (h->x0 + h->x1) / 2;
        for (int k = 0; k < 7; k++) { int x = x0 + (sway * k + (sway * k >= 0 ? 2 : -2)) / 4; put(d, h->y0 + k, x, STICK); if (k < 6) put(d, h->y0 + k, x + 1, STICK); }
        return;
    }
    float center = (float)(h->left + h->right) / 2, turn = h->middle - center, body = 0; int n = 0;
    for (int y = h->y1 + 2; y <= h->y1 + 12; y++) for (int x = 0; x < C; x++) { int v = color(d, y, x); if (v && v != STICK && v != SHADOW) { body += (float)x; n++; } }
    float lean = n ? center - body / (float)n : 0; int leans = lean >= 2 || lean <= -2, turned = turn >= .8f || turn <= -.8f, way = (leans ? lean : turn) > 0 ? 1 : -1;
    if (leans || turned) {                              /* from the side: out behind her, over the shoulder */
        const int8_t DOWN[6] = { 0, 0, 1, 2, 3, (int8_t)(4 + sway) }; int x = way > 0 ? h->left : h->right;
        for (int k = 0; k < 6; k++) { put(d, h->y0 + DOWN[k], x - way * k, STICK); if (k < 5) put(d, h->y0 + DOWN[k] + 1, x - way * k, STICK); }
    } else for (int k = 0; k < 4; k++) { put(d, h->y0 + 1 + k, h->right + 1, STICK); if (k) put(d, h->y0 + 1 + k, h->right + 2, STICK); }       /* facing us: over one shoulder */
    if (goalie) return;                                 /* she has a mask */
    for (int i = 0; i < h->skins; i++) if ((h->skin[i].x + h->skin[i].y + h->x0 + h->y0) & 1) put(d, h->skin[i].y, h->skin[i].x, WIRE);
    if (turned && (leans || turned) && (turn > 0) == (way > 0)) {                      /* the cage stands out in front of a face seen from the side */
        int x = way > 0 ? h->x1 + 1 : h->x0 - 1;
        for (int y = h->y0 + 1; y <= h->y1; y++) if (!d->v[y][x]) put(d, y, x, WIRE);
    }
}

void nhl94_hair_paint(uint8_t *rom)
{
    static const struct { int from, to, goalie; } WHO[] = { { 1, 352, 0 }, { 377, 383, 0 }, { 407, 562, 1 }, { 577, 652, 0 }, { 658, 713, 1 }, { 714, 837, 0 } };
    Drawing *d = malloc(sizeof *d); Head h; s_new = calloc(DOTS, 1); memset(nhl94_hair_dots, 0, sizeof nhl94_hair_dots); nhl94_has_hair = 0;
    if (d && s_new) {
        /* The cage needs a color. The dark gray in the skates and gloves is only a few dots each, and can hardly be told from black. */
        for (int pass = 0; pass < 2; pass++) for (int w = 0; w < 6; w++) for (int f = WHO[w].from; f <= WHO[w].to; f++) {
            read_drawing(rom, f, d);
            if (pass) { if (find_head(d, &h)) paint(d, &h, f, WHO[w].goalie); }
            else for (int y = 0; y < C; y++) for (int x = 0; x < C; x++) if (color(d, y, x) == WIRE) s_new[d->dot[y][x]] = BLACK;
        }
        for (int i = 0; i < DOTS; i++) if (s_new[i]) {
            uint8_t *b = &rom[FRAMES + 10 + i / 2]; *b = (uint8_t)(i & 1 ? (*b & 0xF0) | s_new[i] : (*b & 15) | s_new[i] << 4);
            if (s_new[i] == STICK) nhl94_hair_dots[i >> 3] |= (uint8_t)(1 << (i & 7));
        }
        nhl94_has_hair = 1;
    }
    free(d); free(s_new); s_new = NULL;
}
