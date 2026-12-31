/* nhl94_actors.c: see nhl94_actors.h. Addresses and formats are explained in docs/widescreen.md.
 *
 * The game builds hardware sprites only for objects within $90 pixels of the camera. We work out which sprites each
 * object should have made. If they are all there, that object can be redrawn in the same place with a smoother picture.
 * If the game left the object out for being too far to the side, we draw it ourselves. Anything that doesn't match
 * exactly is left as the game drew it. */
#include "nhl94_actors.h"
#include "nhl94_tween.h"
#include "nhl94_hair.h"
#include "genesis_runtime.h"
#include "video/genesis_vdp.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { COPY_FROM = 0xB000, COPY_BYTES = 0x1400,
       OBJECTS = 0xB04A, ORDER = 0xB88A, MARKERS = 0xBDB4, MARKER_SIZE = 0x1C, ARROWS = 0xBE88, ARROW_SIZE = 0x14,
       CAMERA_X = 0xBD1C, CAMERA_Y = 0xBD18, COLORS = 0xBD28, VIEW_FLAGS = 0xC2EC,
       RINK = 0x5605A, FRAMES = 0x5DE7A,
       CENTER_Y = 368, FLIP_X = 0x800, FLIP_Y = 0x1000 };

/* ---- the ROM's art ---- */
static inline uint16_t r16(uint32_t a) { return (uint16_t)(g_rom[a] << 8 | g_rom[a + 1]); }
static inline int rs16(uint32_t a) { return (int16_t)r16(a); }
static inline uint32_t r32(uint32_t a) { return (uint32_t)r16(a) << 16 | r16(a + 2); }
/* ROM hacks move these, so they are read out of the game's own instructions. */
static inline int animations(void) { return (int)r32(0xAEFC); }     /* movea.l #table,a0 */
static inline int cull(void) { return r16(0x16940); }               /* cmp.w #limit,d0: how far from the camera sprites are made */
static int s_half = 128;                                            /* half the console's own picture width */

typedef struct { int dx, dy, tile, spec; } Piece;
static int read_pieces(int frame, Piece *p)
{
    frame &= 0x7FF;
    if (!frame) return 0;
    uint32_t table = FRAMES + r32(FRAMES + 4);
    int n = 0;
    for (uint32_t a = table + r16(table + (uint32_t)frame * 2), end = table + r16(table + (uint32_t)frame * 2 + 2); a < end && n < 32; a += 8)
        p[n++] = (Piece){ rs16(a), rs16(a + 2), r16(a + 4), r16(a + 6) };
    return n;
}
static inline int piece_w(const Piece *p) { return (((p->spec >> 2) & 3) + 1) * 8; }
static inline int piece_h(const Piece *p) { return ((p->spec & 3) + 1) * 8; }
static int piece_look(const Piece *p, int frame, int attr)
{
    int look = (p->spec ^ attr ^ (frame & 0xF800)) & 0xF800;
    return (attr & 1) && (look & 0x4000) ? look | 0x2000 : look;    /* the second team's jersey colours */
}

/* Draws an object's pieces. Tiles come from the ROM, or from video memory when `slot` gives their numbers.
 * `shift` centres the number under a star, which is the first two pieces. */
/* attr also says what color her hair is, in two bits the console doesn't use. The colors are the rink's: a golden tan, a brown and a
 * dark gray. They can't be the stick's, or the in-between drawings would take hair for part of it. */
#define HAIR(attr) ((attr) >> 1 & 3)
static const uint8_t HAIR_COLOR[HAIR_COLORS] = { 0, 0x15, 0x1F, 0x14 };
static void compose(int frame, int attr, const uint8_t *vram, const int *slot, int shift, uint8_t *cell)
{
    Piece p[32]; int n = read_pieces(frame, p), bits = attr ^ (frame & 0xF800);
    memset(cell, 0, NHL94_CELL_BYTES);
    for (int q = n - 1; q >= 0; q--) {
        int w = piece_w(&p[q]), h = piece_h(&p[q]), look = piece_look(&p[q], frame, attr), pal = (look >> 13 & 3) << 4;
        int x0 = NHL94_ORIGIN + (bits & FLIP_X ? -p[q].dx - w : p[q].dx), y0 = NHL94_ORIGIN + (bits & FLIP_Y ? -p[q].dy - h : p[q].dy);
        if (q < 2) x0 += shift;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int tx = look & FLIP_X ? w - 1 - x : x, ty = look & FLIP_Y ? h - 1 - y : y, t = (tx >> 3) * (h >> 3) + (ty >> 3);
            int in = (ty & 7) * 4 + ((tx & 7) >> 1), X = x0 + x, Y = y0 + y;
            uint8_t b = slot ? vram[(((slot[q] + t) & 0x7FF) << 5) + in] : g_rom[(FRAMES + 10 + (p[q].tile + t) * 32 + in) & 0x3FFFFF];
            b = tx & 1 ? b & 15 : b >> 4;
            uint32_t dot = (uint32_t)((p[q].tile + t) * 64 + (ty & 7) * 8 + (tx & 7));
            if (nhl94_has_hair && !slot && HAIR(attr) && b == 14 && nhl94_is_hair(dot)) { if (X >= 0 && X < NHL94_CELL && Y >= 0 && Y < NHL94_CELL) cell[Y * NHL94_CELL + X] = HAIR_COLOR[HAIR(attr)]; }
            else if (b && X >= 0 && X < NHL94_CELL && Y >= 0 && Y < NHL94_CELL) cell[Y * NHL94_CELL + X] = (uint8_t)(pal | b);
        }
    }
}

static NHL94Image *crop(const uint8_t *cell)
{
    int x0 = NHL94_CELL, y0 = NHL94_CELL, x1 = 0, y1 = 0;
    for (int y = 0; y < NHL94_CELL; y++) for (int x = 0; x < NHL94_CELL; x++) if (cell[y * NHL94_CELL + x]) {
        if (x < x0) x0 = x;
        if (y < y0) y0 = y;
        if (x >= x1) x1 = x + 1;
        if (y >= y1) y1 = y + 1;
    }
    if (x1 <= x0) x0 = y0 = x1 = y1 = 0;
    int w = x1 - x0, h = y1 - y0;
    NHL94Image *im = malloc(sizeof *im + (size_t)(w * h));
    if (!im) return NULL;
    *im = (NHL94Image){ (int16_t)(x0 - NHL94_ORIGIN), (int16_t)(y0 - NHL94_ORIGIN), (int16_t)w, (int16_t)h };
    for (int y = 0; y < h; y++) memcpy(im->px + y * w, cell + (y + y0) * NHL94_CELL + x0, (size_t)w);
    return im;
}

/* ---- pictures, made once and kept ---- */
/* Originals are made on the spot. In-betweens take a few hundredths of a second, so background threads make them, and
 * the original shows until they're ready. Strides repeat constantly, so that is only noticeable the first time. */
#define MOST 5
typedef struct { uint16_t frame, attr, to, to_attr; uint8_t steps, ready; NHL94Image *image[MOST]; } Entry;   /* steps 0: an original, in image[0] */
#define ENTRIES 16384
#define FULL (ENTRIES * 3 / 4)
static Entry s_table[ENTRIES];
static uint16_t s_queue[ENTRIES];       /* newest first: that's what is on screen now */
static int s_used, s_queued, s_busy, s_threads;
static SDL_mutex *s_lock; static SDL_cond *s_work, *s_idle;
static uint8_t s_rgb[64][3];

static int worker(void *unused)
{
    (void)unused;
    uint8_t *a = malloc(NHL94_CELL_BYTES), *b = malloc(NHL94_CELL_BYTES), *made = malloc(NHL94_CELL_BYTES), rgb[64][3];
    if (!a || !b || !made) return 1;
    SDL_LockMutex(s_lock);
    for (;;) {
        while (!s_queued) SDL_CondWait(s_work, s_lock);
        Entry *slot = &s_table[s_queue[--s_queued]], e = *slot;
        memcpy(rgb, s_rgb, sizeof rgb); s_busy++;
        SDL_UnlockMutex(s_lock);
        compose(e.frame, e.attr, NULL, NULL, 0, a); compose(e.to, e.to_attr, NULL, NULL, 0, b);
        NHL94Pair *pair = nhl94_pair_open(a, b, (const uint8_t (*)[3])rgb);
        for (int k = 1; pair && k < e.steps; k++)       /* a step that isn't good enough repeats the one before it */
            if (nhl94_pair_draw(pair, (double)k / e.steps, made)) e.image[k] = crop(made);
        nhl94_pair_close(pair);
        SDL_LockMutex(s_lock);
        memcpy(slot->image, e.image, sizeof e.image); slot->ready = 1;
        if (!--s_busy) SDL_CondBroadcast(s_idle);
    }
}

static void start_threads(void)
{
    if (s_threads) return;
    s_lock = SDL_CreateMutex(); s_work = SDL_CreateCond(); s_idle = SDL_CreateCond();
    int n = SDL_GetCPUCount() - 1;
    n = n < 1 ? 1 : n > 4 ? 4 : n;
    for (int i = 0; i < n; i++) { SDL_Thread *t = SDL_CreateThread(worker, "nhl94-tween", NULL); if (t) { SDL_DetachThread(t); s_threads++; } }
    if (!s_threads) s_threads = -1;
}

static void forget_pictures(void)
{
    SDL_LockMutex(s_lock);
    s_queued = 0;
    while (s_busy) SDL_CondWait(s_idle, s_lock);
    for (int i = 0; i < ENTRIES; i++) for (int k = 0; k < MOST; k++) free(s_table[i].image[k]);
    memset(s_table, 0, sizeof s_table); s_used = 0;
    SDL_UnlockMutex(s_lock);
}

/* The entry for an original (steps 0) or for going between two, made or asked for if it's new. */
static const Entry *entry(int frame, int attr, int to, int to_attr, int steps)
{
    Entry key = { .frame = (uint16_t)frame, .attr = (uint16_t)(attr & 0xF807), .to = (uint16_t)to, .to_attr = (uint16_t)(to_attr & 0xF807), .steps = (uint8_t)steps };
    uint32_t h = 2166136261u;
    const uint16_t part[5] = { key.frame, key.attr, key.to, key.to_attr, (uint16_t)steps };
    for (int i = 0; i < 5; i++) h = (h ^ part[i]) * 16777619u;
    h ^= h >> 15;
    const Entry *found = NULL;
    SDL_LockMutex(s_lock);
    for (;; h++) {
        Entry *e = &s_table[h % ENTRIES];
        if (!e->frame) {
            if (s_used >= FULL || (steps && s_threads < 0)) break;
            *e = key; s_used++;
            if (steps) { s_queue[s_queued++] = (uint16_t)(h % ENTRIES); SDL_CondSignal(s_work); break; }
            static uint8_t cell[NHL94_CELL_BYTES];
            compose(frame, attr, NULL, NULL, 0, cell); e->image[0] = crop(cell); e->ready = 1;
        } else if (e->frame != key.frame || e->attr != key.attr || e->to != key.to || e->to_attr != key.to_attr || e->steps != key.steps) continue;
        if (e->ready) found = e;
        break;
    }
    SDL_UnlockMutex(s_lock);
    return found;
}
static const NHL94Image *original(int frame, int attr) { const Entry *e = entry(frame, attr, 0, 0, 0); return e ? e->image[0] : NULL; }
/* NULL if it isn't ready, or the original should be used. */
static const NHL94Image *between(int frame, int attr, int to, int to_attr, int step, int steps)
{
    const Entry *e = entry(frame, attr, to, to_attr, steps);
    while (e && step > 0 && !e->image[step]) step--;
    return e && step > 0 ? e->image[step] : NULL;
}

/* ---- the game's memory ---- */
static uint8_t s_ram[3][COPY_BYTES];    /* copied each time the game builds its sprite list, newest at s_now */
static int s_now;
void nhl94_actors_built(void) { s_now = (s_now + 1) % 3; memcpy(s_ram[s_now], g_ram + COPY_FROM, COPY_BYTES); }
static const uint8_t *s_seen;           /* the copy that matches the sprites on screen */
static inline int b8(int a) { return s_seen[a - COPY_FROM]; }
static inline int s16(int a) { return (int16_t)(b8(a) << 8 | b8(a + 1)); }

/* ---- which drawing to show ---- */
#define STEPS 5                 /* four in-between drawings for each original one */
#define LONGEST 12              /* spread a change over at most this many ticks, so held poses stay held */
#define TURN_TICKS 4            /* turns can't be seen coming, so their extra drawings follow them */
typedef struct { int facing, kind, frame, attr, expected; unsigned tick; int turning, from, from_attr; unsigned turned; } Memory;
static Memory s_last[16];
static unsigned s_tick;
static int is_stride(int kind) { return kind == 0x5D0 || kind == 0xA92; }     /* restarted for as long as the player skates */
static int is_shot(int kind) { return kind == 0x718 || kind == 0x78A || kind == 0x7FC || kind == 0x92E; }

/* The drawing after this one, or -1 if the game hasn't settled on one. `along` is how far through this one we are. */
static int next_drawing(int a, int frame, int attr, double *along)
{
    int kind = s16(a + 0x58), facing = b8(a + 0x55) & 7;
    if (!kind) return -1;
    int entry = animations() + kind;
    if (entry < 0 || entry > 0x3FF000) return -1;
    if (attr & FLIP_X) facing = -facing & 7;
    int first = entry + rs16((uint32_t)(entry + facing * 2)), here = first + s16(a + 0x5A);
    if (first < 0 || here < 0 || here > 0x3FFFF8) return -1;
    int now = rs16((uint32_t)here), ticks = rs16((uint32_t)here + 2), next;
    if ((now & 0x7FF) != (frame & 0x7FF)) return -1;
    if (ticks < 0) {
        if (here == first || !((r16((uint32_t)entry + 16) & 1) || is_stride(kind))) return -1;
        next = r16((uint32_t)first);
    } else next = r16((uint32_t)here + 4);
    ticks = abs(ticks);
    int left = s16(a + 0x5C); if (left < 0) left = 0;
    int over = ticks + 1 < LONGEST ? ticks + 1 : LONGEST;
    *along = 1 - (double)(left + 1) / over; if (*along < 0) *along = 0;
    return next;
}

static const NHL94Image *smooth_picture(int k, int a, int frame, int attr)
{
    Memory *m = &s_last[k], old = *m;
    double along = 0;
    int next = next_drawing(a, frame, attr, &along), facing = b8(a + 0x55) & 7, kind = s16(a + 0x58);
    int recent = old.tick && s_tick - old.tick <= 2;
    int by = (facing - old.facing) & 7;
    int turned = kind == old.kind && (by == 1 || by == 7);
    int jumped = facing == old.facing && (is_shot(kind) || is_shot(old.kind)) && (frame & 0x7FF) != (old.expected & 0x7FF);
    if (recent && (turned || jumped) && frame != old.frame) { m->turning = 1; m->from = old.frame; m->from_attr = old.attr; m->turned = s_tick; }
    else if (!recent || s_tick - m->turned >= TURN_TICKS || old.frame != frame) m->turning = 0;
    m->facing = facing; m->kind = kind; m->frame = frame; m->attr = attr; m->tick = s_tick; m->expected = next > 0 ? next : 0;
    if (m->turning) {
        const NHL94Image *im = between(m->from, m->from_attr, frame, attr, 1 + (int)(s_tick - m->turned) * 2 / TURN_TICKS, 3);
        if (im) return im;
    }
    if (next > 0) {
        const NHL94Image *im = between(frame, attr, next, attr, (int)(along * STEPS), STEPS);
        if (im) return im;
    }
    return original(frame, attr);
}

/* ---- matching objects to hardware sprites ---- */
typedef struct { int x, y, size, look, slot; } Hard;
static Hard s_hard[80]; static int s_hards;
static void read_hardware(const GVDP *v)
{
    unsigned st = (v->reg[5] & 0x7Eu) << 9, link = 0;
    s_hards = 0;
    for (int guard = 0; guard < 80; guard++) {
        const uint8_t *e = &v->vram[(st + link * 8) & 0xFFFF];
        int look = e[4] << 8 | e[5];
        s_hard[s_hards++] = (Hard){ (e[6] << 8 | e[7]) & 0x1FF, (e[0] << 8 | e[1]) & 0x3FF, e[2] & 15, look & 0xF800, (int)link };
        link = e[3] & 0x7F;
        if (!link || link >= 80) break;
    }
}

typedef struct { int x, y, frame, attr, dx, dy; } Place;    /* x, y: hardware coordinates */
static int place(int a, Place *p)
{
    int z = s16(a + 0x18);
    p->attr = s16(a + 4) & 0xFFFF; p->frame = s16(a + 6);
    if (z < 0 || p->frame <= 0) return 0;
    p->dx = (int16_t)(s16(a) - s16(CAMERA_X)); p->dy = (int16_t)(s16(a + 0x14) - s16(CAMERA_Y)) + z + (z >> 1);
    p->x = p->dx + s_half + 128; p->y = 0xF0 - p->dy;
    return 1;
}

/* Finds every hardware sprite this object should have made. Returns the frontmost, or -1. */
static int match(const Place *p, const uint8_t *taken, uint8_t *mine)
{
    Piece q[32]; int n = read_pieces(p->frame, q), bits = p->attr ^ (p->frame & 0xF800), front = -1;
    memset(mine, 0, 80);
    for (int i = 0; i < n; i++) {
        int x = (p->x + (bits & FLIP_X ? -q[i].dx - piece_w(&q[i]) : q[i].dx)) & 0x1FF;
        int y = (p->y + (bits & FLIP_Y ? -q[i].dy - piece_h(&q[i]) : q[i].dy)) & 0x3FF, k;
        int look = piece_look(&q[i], p->frame, p->attr);
        for (k = 0; k < s_hards; k++) {
            const Hard *h = &s_hard[k];
            if (!taken[h->slot] && !mine[h->slot] && h->x == x && h->y == y && h->size == (q[i].spec & 15) && h->look == look) break;
        }
        if (k == s_hards) return -1;
        mine[s_hard[k].slot] = 1;
        if (front < 0 || k < front) front = k;
    }
    return front < 0 ? -1 : s_hard[front].slot;
}

static int top_priority(const Place *p) { Piece q[32]; return read_pieces(p->frame, q) ? piece_look(&q[0], p->frame, p->attr) >> 15 & 1 : 0; }

static int count_matches(const uint8_t *ram, int *possible)
{
    static const uint8_t none[80]; uint8_t mine[80]; int n = 0, CULL = cull();
    s_seen = ram; *possible = 0;
    for (int k = 0; k < 16; k++) {
        Place p;
        if (!place(OBJECTS + k * 0x80, &p) || abs(p.dx) > CULL || abs(p.dy) > CULL) continue;
        ++*possible; n += match(&p, none, mine) >= 0;
    }
    return n;
}

/* Watches for a new pair of teams, and starts the pictures over in their colours. */
static void watch_colors(void)
{
    static uint8_t shown[128], seen[128]; static int steady;
    uint8_t now[128];
    for (int i = 0; i < 128; i++) now[i] = (uint8_t)b8(COLORS + i);
    steady = memcmp(now, seen, 128) ? 0 : steady + 1;
    memcpy(seen, now, 128);
    if ((shown[2] || shown[3]) && (steady != 90 || !memcmp(now, shown, 128))) return;
    memcpy(shown, now, 128); forget_pictures();
    static const uint8_t level[8] = { 0, 32, 68, 96, 136, 168, 200, 232 };
    for (int i = 0; i < 64; i++) {
        int c = now[i * 2] << 8 | now[i * 2 + 1];
        s_rgb[i][0] = level[c >> 1 & 7]; s_rgb[i][1] = level[c >> 5 & 7]; s_rgb[i][2] = level[c >> 9 & 7];
    }
}

static void add(NHL94Actors *out, int a, const Place *p, int slot, const NHL94Image *im)
{
    if (im && out->count < NHL94_ACTORS)
        out->a[out->count++] = (NHL94Actor){ a, p->x - 128, p->y - 128, top_priority(p), slot, im };
}

/* From who she is on the roster, so it's hers whenever she's on the ice. */
static int hair_of(int a, int attr)
{
    enum { TEAMS = 0xC6CE, TEAM_SIZE = 0x364, WHICH = 0x28 };
    int t = TEAMS + (attr & 1) * TEAM_SIZE + WHICH, team = g_ram[t] << 8 | g_ram[t + 1], who = b8(a + 0x66);
    return nhl94_has_hair && team < 28 && who < 26 ? nhl94_hair_of[team][who] : HAIR_NONE;
}

void nhl94_actors_frame(const GVDP *v, int pad, int smooth, NHL94Actors *out)
{
    static NHL94Image *markers[7];
    memset(out, 0, sizeof *out); out->rink_top = -9999;
    start_threads();
    s_half = v->reg[12] & 1 ? 160 : 128;
    int CULL = cull();
    read_hardware(v);
    /* The list on screen is the last one or the one before, depending on when it was sent to video memory. */
    int best = -1, could = 0, pick = 0;
    for (int i = 0; i < 3; i++) {
        int possible, n = count_matches(s_ram[(s_now + 3 - i) % 3], &possible);
        if (n > best) { best = n; could = possible; pick = i; }
    }
    s_seen = s_ram[(s_now + 3 - pick) % 3]; s_tick++;
    if (getenv("NHL94_ACTOR_LOG")) fprintf(stderr, "[actors] t%u matched %d of %d from %d back, %d pictures\n", s_tick, best, could, pick, s_used);
    if (b8(VIEW_FLAGS) & 0x80) return;                  /* the sideways view: leave it to the game */
    if (best * 2 < could) return;  /* memory and screen don't agree, as in a scene change */
    out->rink_top = CENTER_Y - s16(CAMERA_Y) - 112;
    watch_colors();

    int reach = pad + s_half + 40;
    for (int k = 0; k < 16; k++) {
        int a = OBJECTS + b8(ORDER + k) * 64, id = (a - OBJECTS) / 0x80; Place p; uint8_t mine[80];
        if (id < 0 || id > 15 || !place(a, &p) || abs(p.dy) > CULL) continue;
        p.attr = (p.attr & ~6) | hair_of(a, p.attr) << 1;
        if (abs(p.dx) > CULL) {
            if (abs(p.dx) <= reach) add(out, a, &p, -1, smooth ? smooth_picture(id, a, p.frame, p.attr) : original(p.frame, p.attr));
            continue;
        }
        if (!smooth && !HAIR(p.attr) && !getenv("NHL94_RENDER_TEST")) continue;
        int slot = match(&p, out->hide, mine);
        const NHL94Image *im = slot < 0 ? NULL : smooth ? smooth_picture(id, a, p.frame, p.attr) : original(p.frame, p.attr);
        if (!im) continue;
        for (int i = 0; i < 80; i++) out->hide[i] |= mine[i];
        add(out, a, &p, slot, im);
    }
    if (pad <= 0) return;
    /* Stars and numbers under players the game thinks are off screen. Their tiles are still in video memory. */
    for (int k = 0; k < 7; k++) {
        int a = MARKERS + k * MARKER_SIZE, slot[32]; Place p; Piece q[32]; static uint8_t cell[NHL94_CELL_BYTES];
        if (!place(a, &p) || abs(p.dx) <= CULL || abs(p.dx) > reach || abs(p.dy) > CULL) continue;
        int pieces = read_pieces(p.frame, q);
        for (int i = 0; i < pieces; i++) slot[i] = s16(a + 0x12) + b8(a + 0xA + pieces - 1 - i);
        compose(p.frame, p.attr, v->vram, slot, s16(a + 2), cell);
        free(markers[k]); markers[k] = crop(cell);
        add(out, a, &p, -1, markers[k]);
    }
    /* The arrows that point to them aren't needed once they can be seen. */
    static const int target[4] = { 0xBDD0, 0xBDEC, 0xBE24, 0xBE40 };
    for (int k = 0; k < 4; k++) {
        Place p; uint8_t mine[80]; int a = ARROWS + k * ARROW_SIZE;
        if (!place(target[k], &p) || abs(p.dx) < 0x74 || abs(p.dx) > pad + s_half - 8 || abs(p.dy) >= 0x64) continue;
        Place arrow = { s16(a), s16(a + 2), s16(a + 6), s16(a + 4) & 0xFFFF, 0, 0 };
        if (match(&arrow, out->hide, mine) >= 0) for (int i = 0; i < 80; i++) out->hide[i] |= mine[i];
    }
}

/* ---- the stands ---- */
/* A pixel of the whole rink picture, as a palette index. Tiles come from `vram` during play, or straight from the ROM. */
static int rink_pixel(const uint8_t *vram, int x, int y)
{
    uint32_t map = RINK + r32(RINK + 4);
    int word = r16(map + 4 + 2 * (uint32_t)((y >> 3) * r16(map) + (x >> 3)));
    int tx = word & FLIP_X ? 7 - (x & 7) : x & 7, ty = word & FLIP_Y ? 7 - (y & 7) : y & 7, at = ((word & 0x7FF) << 5) + ty * 4 + (tx >> 1);
    uint8_t b = vram ? vram[at] : g_rom[RINK + 10 + at];
    b = tx & 1 ? b & 15 : b >> 4;
    return b ? (word >> 13 & 3) << 4 | b : 0;
}

static int crowd(const uint8_t *vram, int depth, int row)
{
    enum { TOP = 496, ROWS = 144, COLS = 24 };          /* a patch of plain crowd in the original picture */
    int strip = depth / COLS, x = depth % COLS;
    if (strip % 2 == 0) x = COLS - 1 - x;               /* mirrored and staggered, so the repeat doesn't show */
    return rink_pixel(vram, x, ((row - strip * 56) % ROWS + ROWS) % ROWS + TOP);
}
int nhl94_crowd_pixel(const GVDP *v, int depth, int row) { return crowd(v->vram, depth, row); }

/* The rink's own colours, for showing its art on screens with a different palette. */
static int rink_colour(int index) { return r16(RINK + r32(RINK) + (uint32_t)(index & 31) * 2); }
int nhl94_crowd_colour(int depth, int row) { return rink_colour(crowd(NULL, depth, row)); }
int nhl94_steps_colour(int depth, int row) { return rink_colour(rink_pixel(NULL, 43 - depth % 8, 500 + (row & 31))); }
