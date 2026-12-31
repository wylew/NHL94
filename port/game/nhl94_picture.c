/* nhl94_picture.c: shrinks a logo to the console's size and colors (8 steps each of red, green and blue). */
#include "nhl94_picture.h"
#include <stdlib.h>
#include <string.h>

typedef struct { float c[3]; int solid; } Dot;
static float apart(const float *a, const float *b) { float r = a[0] - b[0], g = a[1] - b[1], u = a[2] - b[2]; return 3 * r * r + 5 * g * g + 2 * u * u; }
static void from_console(uint16_t v, float *c) { for (int i = 0; i < 3; i++) c[i] = (float)(v >> (4 * i + 1) & 7) * 255 / 7; }
/* Up or down for each of the three, whichever keeps the hue: rounding them one by one turns cream pink. */
static uint16_t to_console(const float *c)
{
    float least = 1e9f; uint16_t best = 0;
    for (int up = 0; up < 8; up++) {
        float off[3]; uint16_t v = 0; int fits = 1;
        for (int i = 0; i < 3; i++) { float x = c[i] * 7 / 255; int n = (int)x + (up >> i & 1); fits &= n <= 7; v |= (uint16_t)(n << (4 * i + 1)); off[i] = (float)n - x; }
        float a = off[0] - off[1], b = off[1] - off[2], light = (off[0] + 2 * off[1] + off[2]) / 4, bad = a * a + b * b + 1.2f * light * light;
        if (fits && bad < least) { least = bad; best = v; }
    }
    return best;
}

/* A picture with no clear parts, all one color at its corners, is on a background: take that away, from the edges in. */
static void drop_background(uint8_t *px, int w, int h)
{
    const uint8_t *a = px; int corner[4] = { 0, w - 1, (h - 1) * w, h * w - 1 };
    for (int i = 0; i < 4; i++) { const uint8_t *b = px + corner[i] * 4; if (b[3] < 255 || abs(a[0] - b[0]) + abs(a[1] - b[1]) + abs(a[2] - b[2]) > 24) return; }
    int key[3] = { a[0], a[1], a[2] }, n = 0, *todo = malloc((size_t)w * (size_t)h * sizeof *todo);
    if (!todo) return;
#define LOOK(i) do { uint8_t *q = px + (i) * 4; if (q[3] && abs(q[0] - key[0]) + abs(q[1] - key[1]) + abs(q[2] - key[2]) < 48) { q[3] = 0; todo[n++] = (i); } } while (0)
    for (int x = 0; x < w; x++) { LOOK(x); LOOK((h - 1) * w + x); }
    for (int y = 0; y < h; y++) { LOOK(y * w); LOOK(y * w + w - 1); }
    while (n) { int i = todo[--n], x = i % w, y = i / w; if (x) LOOK(i - 1); if (x < w - 1) LOOK(i + 1); if (y) LOOK(i - w); if (y < h - 1) LOOK(i + w); }
    free(todo);
}

static void shrink(const Picture *p, const uint8_t *px, Dot *dot, int w, int h)
{
    int l = p->w, t = p->h, r = 0, b = 0;
    for (int y = 0; y < p->h; y++) for (int x = 0; x < p->w; x++) if (px[(y * p->w + x) * 4 + 3] > 24) { if (x < l) l = x; if (x >= r) r = x + 1; if (y < t) t = y; if (y >= b) b = y + 1; }
    if (l >= r) return;
    if (p->w == w && p->h == h) { l = t = 0; r = w; b = h; }                 /* already the right size: somebody drew it for this */
    float step = (float)(r - l) / (float)w > (float)(b - t) / (float)h ? (float)(r - l) / (float)w : (float)(b - t) / (float)h;
    float left = (float)(l + r) / 2 - step * (float)w / 2, top = (float)(t + b) / 2 - step * (float)h / 2; enum { S = 12 };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float sum[3] = { 0 }, clear = 0, all = 0; Dot *d = &dot[y * w + x];
        for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) {
            float fx = left + step * ((float)x + ((float)i + 0.5f) / S), fy = top + step * ((float)y + ((float)j + 0.5f) / S); int X = (int)fx, Y = (int)fy;
            if (fx < 0 || fy < 0 || X >= p->w || Y >= p->h) { clear++; continue; }
            const uint8_t *q = px + (Y * p->w + X) * 4; float a = (float)q[3] / 255;
            for (int k = 0; k < 3; k++) sum[k] += a * (float)q[k];
            all += a; clear += 1 - a;
        }
        d->solid = all > clear;
        if (d->solid) for (int k = 0; k < 3; k++) d->c[k] = sum[k] / all;
    }
    if (p->w == w && p->h == h) return;
    /* Shrinking blurs outlines and dulls colors. Push each dot away from its neighbors, and from gray. */
    Dot *was = malloc((size_t)(w * h) * sizeof *was); if (!was) return;
    memcpy(was, dot, (size_t)(w * h) * sizeof *was);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (was[y * w + x].solid) {
        float near[3] = { 0 }, count = 0, c[3]; Dot *d = &dot[y * w + x];
        for (int j = y - 1; j <= y + 1; j++) for (int i = x - 1; i <= x + 1; i++) if (j >= 0 && j < h && i >= 0 && i < w && was[j * w + i].solid) { for (int k = 0; k < 3; k++) near[k] += was[j * w + i].c[k]; count++; }
        for (int k = 0; k < 3; k++) c[k] = d->c[k] + 0.7f * (d->c[k] - near[k] / count);
        float gray = 0.3f * c[0] + 0.6f * c[1] + 0.1f * c[2];
        for (int k = 0; k < 3; k++) { float v = gray + 1.3f * (c[k] - gray); d->c[k] = v < 0 ? 0 : v > 255 ? 255 : v; }
    }
    free(was);
}

void nhl94_picture_fit(const Picture *p, uint8_t *out, int w, int h, uint16_t *color, int given, int colors, int first)
{
    size_t bytes = (size_t)p->w * (size_t)p->h * 4; int n = w * h, have = given; float best[16][3];
    uint8_t *px = malloc(bytes); Dot *dot = calloc((size_t)n, sizeof *dot);
    memset(out, 0, (size_t)n);
    if (px && dot && colors <= 16) {
        memcpy(px, p->rgba, bytes); drop_background(px, p->w, p->h); shrink(p, px, dot, w, h);
        for (int k = 0; k < given; k++) from_console(color[k], best[k]);
        /* Start each new color where the picture is worst served, counting how much of it there is, then let them settle. */
        while (have < colors) {
            float worst = 0; int at = -1;
            for (int i = 0; i < n; i += 1) if (dot[i].solid) {
                float d = 1e9f, like = 0;
                for (int k = 0; k < have; k++) { float e = apart(dot[i].c, best[k]); if (e < d) d = e; }
                for (int j = i % 3; j < n; j += 3) if (dot[j].solid && apart(dot[i].c, dot[j].c) < 3000) like++;
                if (d > 200 && d * like > worst) { worst = d * like; at = i; }
            }
            if (at < 0) break;
            memcpy(best[have++], dot[at].c, sizeof best[0]);
        }
        for (int pass = 0; pass < 12; pass++) {
            float sum[16][4] = { { 0 } };
            for (int i = 0; i < n; i++) if (dot[i].solid) { int m = 0; for (int k = 1; k < have; k++) if (apart(dot[i].c, best[k]) < apart(dot[i].c, best[m])) m = k; for (int k = 0; k < 3; k++) sum[m][k] += dot[i].c[k]; sum[m][3]++; }
            for (int k = given; k < have; k++) if (sum[k][3] > 0) for (int i = 0; i < 3; i++) best[k][i] = sum[k][i] / sum[k][3];
        }
        for (int k = given; k < colors; k++) { if (k < have) color[k] = to_console(best[k]); else color[k] = 0; }
        for (int k = given; k < have; k++) from_console(color[k], best[k]);
        for (int i = 0; i < n; i++) if (dot[i].solid) { int m = 0; for (int k = 1; k < have; k++) if (apart(dot[i].c, best[k]) < apart(dot[i].c, best[m])) m = k; out[i] = (uint8_t)(first + m); }
    }
    free(px); free(dot);
}
