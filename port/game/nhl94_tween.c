/* nhl94_tween.c: in-between drawings. See docs/animation.md for the reasoning.
 *
 * For every pixel of a player we find where it goes in the next drawing. Neighbours are pushed to move together, so a
 * leg moves as a leg. The player is then moved part of the way. Pixels are moved, never blended, and each has to land
 * somewhere, so nobody loses a limb. Sticks are stiff, so they swing about the hands instead of being bent. */
#include "nhl94_tween.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define W NHL94_CELL
#define REACH 12                /* furthest a part may move between two drawings */
#define N (2 * REACH + 1)
#define MOVES (N * N)
#define PATCH 2
#define SMOOTH 0.35f            /* how strongly neighbours must agree */
#define STAY 0.012f             /* slight preference for small movements */
#define EMPTY 1.5f              /* cost of a player pixel landing on nothing */
#define MEND 3                  /* widest gap to bridge when a piece drifts off */
#define LOOSE 3                 /* pixels allowed to float free beyond what the originals have */
#define POINTS 14               /* samples along a stick, hands to blade */
#define PI 3.14159265358979323846
#define TOO_FAR (130 * PI / 180)
enum { STICK = 14, SHADOW = 15 };

typedef struct { int16_t y, x; } P;
static inline int is_stick(uint8_t v) { return (v & 15) == STICK; }
static inline int is_shadow(uint8_t v) { return (v & 15) == SHADOW; }
static inline int solid(uint8_t v) { return v && !is_shadow(v); }
static inline int iabs(int v) { return v < 0 ? -v : v; }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

/* Most common of the given colours; ties go to the lowest. */
static uint8_t commonest(const uint8_t *v, int n)
{
    int best = 0, count = 0;
    for (int i = 0; i < n; i++) {
        int c = 0;
        for (int j = 0; j < n; j++) c += v[j] == v[i];
        if (c > count || (c == count && v[i] < best)) { count = c; best = v[i]; }
    }
    return (uint8_t)best;
}

/* ---- separate pieces ---- */
typedef struct { P *p; int *start; int pieces, total; } Parts;   /* piece k is p[start[k]] .. p[start[k+1]] */

static int find_parts(const uint8_t *im, Parts *f)               /* largest first */
{
    uint8_t *todo = malloc(W * W); P *raw = malloc(sizeof(P) * W * W); int *at = malloc(sizeof(int) * (W * W + 1));
    f->p = malloc(sizeof(P) * W * W); f->start = malloc(sizeof(int) * (W * W + 1));
    if (!todo || !raw || !at || !f->p || !f->start) { free(todo); free(raw); free(at); free(f->p); free(f->start); return 0; }
    for (int i = 0; i < W * W; i++) todo[i] = (uint8_t)solid(im[i]);
    int n = 0, k = 0;
    for (int i = 0; i < W * W; i++) if (todo[i]) {
        at[k++] = n; todo[i] = 0;
        int head = n; raw[n++] = (P){ (int16_t)(i / W), (int16_t)(i % W) };
        while (head < n) {
            P q = raw[head++];
            for (int y = q.y - 1; y <= q.y + 1; y++) for (int x = q.x - 1; x <= q.x + 1; x++)
                if (y >= 0 && y < W && x >= 0 && x < W && todo[y * W + x]) { todo[y * W + x] = 0; raw[n++] = (P){ (int16_t)y, (int16_t)x }; }
        }
    }
    at[k] = n; f->pieces = k; f->total = n;
    int out = 0; uint8_t *done = todo; memset(done, 0, (size_t)k);
    for (int r = 0; r < k; r++) {
        int best = -1;
        for (int j = 0; j < k; j++) if (!done[j] && (best < 0 || at[j + 1] - at[j] > at[best + 1] - at[best])) best = j;
        done[best] = 1; f->start[r] = out;
        memcpy(f->p + out, raw + at[best], sizeof(P) * (size_t)(at[best + 1] - at[best])); out += at[best + 1] - at[best];
    }
    f->start[k] = out;
    free(todo); free(raw); free(at);
    return 1;
}
static void drop_parts(Parts *f) { free(f->p); free(f->start); }

static void count_loose(const uint8_t *im, int *loose, int *size)
{
    Parts f; *loose = *size = 0;
    if (!find_parts(im, &f)) return;
    *size = f.total; if (f.pieces) *loose = f.total - f.start[1];
    drop_parts(&f);
}

int nhl94_holds_together(const uint8_t *im, const uint8_t *a, const uint8_t *b)
{
    int l, s, la, sa, lb, sb;
    count_loose(im, &l, &s); count_loose(a, &la, &sa); count_loose(b, &lb, &sb);
    return l <= imax(la, lb) + LOOSE && s >= 0.85 * imin(sa, sb);
}

/* Joins a piece that has drifted a pixel or two off, in its own colour. */
static void mend(uint8_t *im)
{
    Parts f;
    if (!find_parts(im, &f)) return;
    int joined = f.pieces ? f.start[1] : 0;
    P *j = malloc(sizeof(P) * (size_t)(f.total + 1));
    if (j) {
        memcpy(j, f.p, sizeof(P) * (size_t)joined);
        for (int k = 1; k < f.pieces; k++) {
            int best = 1 << 20; P from = {0, 0}, to = {0, 0};
            for (int i = f.start[k]; i < f.start[k + 1]; i++) for (int q = 0; q < joined; q++) {
                int d = imax(iabs(f.p[i].y - j[q].y), iabs(f.p[i].x - j[q].x));
                if (d < best) { best = d; from = f.p[i]; to = j[q]; }
            }
            if (best > MEND) continue;
            uint8_t c = im[from.y * W + from.x];
            for (int i = 1; i < best; i++) {
                int y = (int)rint(from.y + (double)(to.y - from.y) * i / best), x = (int)rint(from.x + (double)(to.x - from.x) * i / best);
                im[y * W + x] = c;
            }
            memcpy(j + joined, f.p + f.start[k], sizeof(P) * (size_t)(f.start[k + 1] - f.start[k]));
            joined += f.start[k + 1] - f.start[k];
        }
        free(j);
    }
    drop_parts(&f);
}

/* Drops lone specks and fills one-pixel holes, which read as flicker once the drawing moves. */
static void tidy(uint8_t *im)
{
    static const uint8_t none[W];
    uint8_t *old = malloc(W * W);
    if (!old) return;
    memcpy(old, im, W * W);
    for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) {
        uint8_t v[8]; int n = 0;
        for (int i = -1; i <= 1; i++) {
            const uint8_t *r = y + i < 0 || y + i >= W ? none : old + (y + i) * W;
            for (int j = -1; j <= 1; j++) if ((i || j) && x + j >= 0 && x + j < W && r[x + j]) v[n++] = r[x + j];
        }
        if (old[y * W + x]) { if (n <= 1) im[y * W + x] = 0; }
        else if (n >= 6) im[y * W + x] = commonest(v, n);
    }
    free(old);
}

/* ---- sticks ---- */
typedef struct {
    int ok, in_front; uint8_t color;
    double hy, hx, angle, bend[POINTS - 1], reach[POINTS - 1];
    int thick[POINTS - 1];
} Stick;
static double wrap(double a) { a = fmod(a + PI, 2 * PI); if (a < 0) a += 2 * PI; return a - PI; }

/* The player without his stick, with the gap it leaves across the body filled in. */
static void take_off(const uint8_t *im, uint8_t *out)
{
    uint8_t *gap = malloc(W * W), *next = malloc(W * W);
    for (int i = 0; i < W * W; i++) { int s = is_stick(im[i]); out[i] = s ? 0 : im[i]; if (gap) gap[i] = (uint8_t)s; }
    for (int pass = 0; gap && next && pass < 3; pass++) {
        int filled = 0; memcpy(next, out, W * W);
        for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) if (gap[y * W + x]) {
            uint8_t v[9] = {0}; int n = 0;
            for (int i = imax(0, y - 1); i <= imin(W - 1, y + 1); i++) for (int j = imax(0, x - 1); j <= imin(W - 1, x + 1); j++)
                if (solid(out[i * W + j])) v[n++] = out[i * W + j];
            if (n >= 5) { next[y * W + x] = commonest(v, n); filled = 1; }
        }
        for (int i = 0; i < W * W; i++) if (next[i] != out[i]) gap[i] = 0;
        memcpy(out, next, W * W);
        if (!filled) break;
    }
    free(gap); free(next);
}

static void read_stick(const uint8_t *im, const uint8_t *body, Stick *s)
{
    P p[1024]; int n = 0, front = 0, m = 0; double my = 0, mx = 0;
    memset(s, 0, sizeof *s);
    for (int i = 0; i < W * W; i++) {
        if (is_stick(im[i]) && n < 1024) { p[n++] = (P){ (int16_t)(i / W), (int16_t)(i % W) }; front += body[i] > 0; }
        if (solid(body[i])) { my += i / W; mx += i % W; m++; }
    }
    if (n < 6 || n == 1024 || !m) return;
    my /= m; mx /= m;
    s->color = im[p[0].y * W + p[0].x]; s->in_front = front >= 3;
    int bi = 0, bj = 0, far = -1;
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
        int dy = p[i].y - p[j].y, dx = p[i].x - p[j].x, d = dy * dy + dx * dx;
        if (d > far) { far = d; bi = i; bj = j; }
    }
    double blade[2];                /* the blade is the thick end, and the end away from the body */
    for (int e = 0; e < 2; e++) {
        P q = p[e ? bj : bi]; int near = 0;
        for (int i = 0; i < n; i++) near += hypot(p[i].y - q.y, p[i].x - q.x) < 5;
        blade[e] = near * 1.2 + hypot(q.y - my, q.x - mx) * 0.6;
    }
    P hands = p[blade[0] > blade[1] ? bj : bi];
    s->hy = hands.y; s->hx = hands.x;
    double length = 0;
    for (int i = 0; i < n; i++) length = fmax(length, hypot(p[i].y - s->hy, p[i].x - s->hx));
    int steps[POINTS - 1] = {0};
    for (int i = 0; i < n; i++)
        steps[imin(POINTS - 2, (int)(hypot(p[i].y - s->hy, p[i].x - s->hx) / (length + 0.01) * (POINTS - 1)))]++;
    double py[POINTS - 1], px[POINTS - 1];
    for (int k = 0; k < POINTS - 1; k++) {
        double at = (double)(k + 1) / (POINTS - 1), sy = 0, sx = 0, sum = 0;
        for (int i = 0; i < n; i++) {
            double ay = p[i].y - s->hy, ax = p[i].x - s->hx, z = (hypot(ay, ax) / length - at) * POINTS / 1.2, w = exp(-z * z) + 1e-9;
            sy += ay * w; sx += ax * w; sum += w;
        }
        py[k] = sy / sum; px[k] = sx / sum;
    }
    s->angle = atan2(py[POINTS - 2], px[POINTS - 2]);
    for (int k = 0; k < POINTS - 1; k++) {
        s->bend[k] = wrap(atan2(py[k], px[k]) - s->angle);
        if (k < 3) s->bend[k] = fmin(0.6, fmax(-0.6, s->bend[k]));
        s->reach[k] = hypot(py[k], px[k]);
        s->thick[k] = steps[k] / fmax(1, length / (POINTS - 1)) > 1.45;
    }
    s->ok = 1;
}

static void put_stick(uint8_t *out, int y, int x, const Stick *near)
{
    if (y < 0 || y >= W || x < 0 || x >= W) return;
    uint8_t *d = &out[y * W + x];
    if (near->in_front || !solid(*d)) *d = near->color;
}

static void draw_swing(uint8_t *out, const Stick *a, const Stick *b, double t)
{
    const Stick *near = t < 0.5 ? a : b;
    double turn = wrap(b->angle - a->angle), py = a->hy + (b->hy - a->hy) * t, px = a->hx + (b->hx - a->hx) * t, hy = py, hx = px;
    for (int k = 0; k < POINTS - 1; k++) {
        double angle = a->angle + turn * t + a->bend[k] + wrap(b->bend[k] - a->bend[k]) * t;
        double reach = a->reach[k] + (b->reach[k] - a->reach[k]) * t;
        double qy = hy + sin(angle) * reach, qx = hx + cos(angle) * reach;
        int n = imax(1, (int)ceil(fmax(fabs(qy - py), fabs(qx - px)))), flat = fabs(qx - px) >= fabs(qy - py);
        for (int i = 0; i <= n; i++) {
            int y = (int)rint(py + (qy - py) * i / n), x = (int)rint(px + (qx - px) * i / n);
            put_stick(out, y, x, near);
            if (near->thick[k]) { if (flat) put_stick(out, y + 1, x, near); else put_stick(out, y, x + 1, near); }
        }
        py = qy; px = qx;
    }
}

/* ---- where each pixel goes ---- */
/* Cheapest way to reach every movement from a neighbour's, paying SMOOTH per pixel of difference. */
static inline void spread_down(float *restrict m)
{
    for (int i = 1; i < N; i++) for (int j = 0; j < N; j++) { float v = m[(i - 1) * N + j] + SMOOTH; m[i * N + j] = v < m[i * N + j] ? v : m[i * N + j]; }
    for (int i = N - 2; i >= 0; i--) for (int j = 0; j < N; j++) { float v = m[(i + 1) * N + j] + SMOOTH; m[i * N + j] = v < m[i * N + j] ? v : m[i * N + j]; }
}
static inline void turn(const float *restrict from, float *restrict to)
{
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) to[j * N + i] = from[i * N + j];
}
static void spread(float *m)
{
    float side[MOVES];          /* the sideways pass is much faster on a turned copy */
    spread_down(m); turn(m, side); spread_down(side); turn(side, m);
}

/* Shares costs along one line of pixels in one direction. */
static void agree(const float *cost, float *total, int first, int stride, int count)
{
    float last[MOVES], from[MOVES];
    for (int k = 0; k < count; k++) {
        const float *c = cost + (size_t)(first + k * stride) * MOVES; float *sum = total + (size_t)(first + k * stride) * MOVES;
        if (!k) memcpy(last, c, sizeof last);
        else {
            float floor_ = FLT_MAX;
            for (int m = 0; m < MOVES; m++) floor_ = last[m] < floor_ ? last[m] : floor_;
            memcpy(from, last, sizeof from); spread(from);
            float cap = floor_ + SMOOTH * 6;
            for (int m = 0; m < MOVES; m++) last[m] = c[m] + (from[m] < cap ? from[m] : cap) - floor_;
        }
        for (int m = 0; m < MOVES; m++) sum[m] += last[m];
    }
}

/* How far each pixel of a moves to reach b, inside a w x h box. */
static int field(const uint8_t *a, const uint8_t *b, int w, int h, const uint8_t rgb[64][3], int8_t *dy, int8_t *dx)
{
    static const float weight[3] = { 0.9f, 1.1f, 0.8f };
    float look[64][3], apart[64][64];
    size_t cells = (size_t)w * (size_t)h;
    float *cost = malloc(cells * MOVES * sizeof *cost), *total = calloc(cells * MOVES, sizeof *total);
    float *one = malloc(cells * sizeof *one), *row = malloc(cells * sizeof *row);
    if (!cost || !total || !one || !row) { free(cost); free(total); free(one); free(row); return 0; }
    for (int i = 0; i < 64; i++) for (int c = 0; c < 3; c++) look[i][c] = rgb[i][c] / 255.0f * weight[c];
    for (int i = 0; i < 64; i++) for (int j = 0; j < 64; j++)
        apart[i][j] = fabsf(look[i][0] - look[j][0]) + fabsf(look[i][1] - look[j][1]) + fabsf(look[i][2] - look[j][2]);
    for (int m = 0; m < MOVES; m++) {
        int my = m / N - REACH, mx = m % N - REACH;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int v = y + my, u = x + mx; uint8_t pa = a[y * w + x], pb = v >= 0 && v < h && u >= 0 && u < w ? b[v * w + u] : 0;
            one[y * w + x] = pa ? (pb ? apart[pa & 63][pb & 63] : EMPTY) : (pb ? EMPTY * 0.35f : 0);
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            float s = 0; for (int i = imax(0, x - PATCH); i <= imin(w - 1, x + PATCH); i++) s += one[y * w + i];
            row[y * w + x] = s;
        }
        float stay = STAY * (float)(iabs(my) + iabs(mx));
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            float s = 0;
            if (a[y * w + x]) {
                for (int i = imax(0, y - PATCH); i <= imin(h - 1, y + PATCH); i++) s += row[i * w + x];
                s = s / ((2 * PATCH + 1) * (2 * PATCH + 1)) + one[y * w + x] * 0.5f + stay;
            }
            cost[(size_t)(y * w + x) * MOVES + (size_t)m] = s;
        }
    }
    for (int x = 0; x < w; x++) { agree(cost, total, x, w, h); agree(cost, total, (h - 1) * w + x, -w, h); }
    for (int y = 0; y < h; y++) { agree(cost, total, y * w, 1, w); agree(cost, total, y * w + w - 1, -1, w); }
    for (size_t i = 0; i < cells; i++) {
        int best = 0; const float *t = total + i * MOVES;
        for (int m = 1; m < MOVES; m++) if (t[m] < t[best]) best = m;
        dy[i] = (int8_t)(best / N - REACH); dx[i] = (int8_t)(best % N - REACH);
    }
    free(cost); free(total); free(one); free(row);
    return 1;
}

struct NHL94Pair {
    uint8_t a[W * W], b[W * W], bare_a[W * W], bare_b[W * W], rgb[64][3];
    int same, empty, swings, box[4];
    Stick sa, sb;
    struct { int8_t *dy, *dx; } way[2][2];      /* [sticks taken off][starting from b]: worked out when first needed */
};

NHL94Pair *nhl94_pair_open(const uint8_t *a, const uint8_t *b, const uint8_t rgb[64][3])
{
    NHL94Pair *p = calloc(1, sizeof *p); int any_a = 0, any_b = 0, *box;
    if (!p) return NULL;
    memcpy(p->a, a, W * W); memcpy(p->b, b, W * W); memcpy(p->rgb, rgb, sizeof p->rgb);
    box = p->box; box[0] = box[1] = W;
    for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) if (a[y * W + x] | b[y * W + x]) {
        any_a |= a[y * W + x]; any_b |= b[y * W + x];
        box[0] = imin(box[0], y); box[1] = imin(box[1], x); box[2] = imax(box[2], y + 1); box[3] = imax(box[3], x + 1);
    }
    p->same = !memcmp(a, b, W * W); p->empty = !any_a || !any_b;
    if (p->same || p->empty) return p;
    box[0] = imax(0, box[0] - 4); box[1] = imax(0, box[1] - 4); box[2] = imin(W, box[2] + 4); box[3] = imin(W, box[3] + 4);
    take_off(a, p->bare_a); take_off(b, p->bare_b); read_stick(a, p->bare_a, &p->sa); read_stick(b, p->bare_b, &p->sb);
    p->swings = p->sa.ok && p->sb.ok && fabs(wrap(p->sb.angle - p->sa.angle)) <= TOO_FAR;
    return p;
}

void nhl94_pair_close(NHL94Pair *p)
{
    if (!p) return;
    for (int i = 0; i < 4; i++) { free(p->way[i / 2][i % 2].dy); free(p->way[i / 2][i % 2].dx); }
    free(p);
}

static void move(NHL94Pair *p, int bare, int from_b, double t, uint8_t *out)
{
    const uint8_t *a = bare ? p->bare_a : p->a, *b = bare ? p->bare_b : p->b;
    if (from_b) { const uint8_t *swap = a; a = b; b = swap; }
    int y0 = p->box[0], x0 = p->box[1], h = p->box[2] - y0, w = p->box[3] - x0;
    size_t cells = (size_t)w * (size_t)h;
    int8_t **dy = &p->way[bare][from_b].dy, **dx = &p->way[bare][from_b].dx;
    uint8_t *body = calloc(cells, 2), *made = calloc(W, W); double *order = malloc(cells * sizeof *order);
    memcpy(out, a, W * W);
    if (body && made && order) {
        uint8_t *target = body + cells;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            uint8_t from = a[(y + y0) * W + x + x0], to = b[(y + y0) * W + x + x0];
            body[y * w + x] = solid(from) ? from : 0; target[y * w + x] = solid(to) ? to : 0; order[y * w + x] = 1e9;
        }
        int ready = *dy != NULL;
        if (!ready) {
            *dy = malloc(cells); *dx = malloc(cells);
            ready = *dy && *dx && field(body, target, w, h, (const uint8_t (*)[3])p->rgb, *dy, *dx);
        }
        if (ready) {
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (body[y * w + x]) {
                double fy = t * (*dy)[y * w + x], fx = t * (*dx)[y * w + x], far = fabs(fy) + fabs(fx);
                int v = (int)floor(y + fy + 0.5), u = (int)floor(x + fx + 0.5);
                /* where two parts meet, keep the one that moved less */
                if (v >= 0 && v < h && u >= 0 && u < w && far < order[v * w + u]) {
                    order[v * w + u] = far; made[(v + y0) * W + u + x0] = body[y * w + x];
                }
            }
            tidy(made); tidy(made); mend(made);
            for (int i = 0; i < W * W; i++) out[i] = made[i] ? made[i] : is_shadow(a[i]) ? a[i] : 0;
        }
    }
    free(body); free(made); free(order);
}

int nhl94_pair_draw(NHL94Pair *p, double t, uint8_t *out)
{
    if (t <= 0 || p->same) { memcpy(out, p->a, W * W); return 1; }
    if (t >= 1) { memcpy(out, p->b, W * W); return 1; }
    if (p->empty) { memcpy(out, t < 0.5 ? p->a : p->b, W * W); return 1; }
    /* start from whichever drawing is closer, so there is always one complete player to move */
    int from_b = t >= 0.5; double part = from_b ? 1 - t : t;
    if (p->swings) {
        move(p, 1, from_b, part, out); draw_swing(out, &p->sa, &p->sb, t);
        if (nhl94_holds_together(out, p->a, p->b)) return 1;
    }
    move(p, 0, from_b, part, out);
    return nhl94_holds_together(out, p->a, p->b);
}
