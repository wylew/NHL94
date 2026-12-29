/*
 * nhl94_hdrink.c — "HD" rink: original modern pixel art at 3x resolution.
 *
 * The art is baked once into a 3x image of the whole rink in the game's own
 * plane coordinates (x 0..383, map rows R -256..423), using geometry measured
 * from the game: boards, corners, lines, circles, dots, creases, nets. It is
 * drawn from scratch (no game graphics are copied): limited-palette ice with
 * ordered dithering and skate scratches, crisp markings with modern details
 * (hash marks, L-marks, banded dots, trapezoids), and dasher boards with a
 * kick plate, ad panels, rail, glass and stanchions.
 *
 * Each presented frame, nhl94_hd_present() builds a 3x frame: wherever the
 * game's own pixel was ice/markings/boards (backdrop or plane B), the baked
 * art under the camera is used; players, puck, HUD, overlay and stands come
 * from the native frame scaled 3x (nearest), so everything stays in place.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "nhl94_hdrink.h"

#define K 3                         /* scale */
#define PX_W 384                    /* plane x range */
#define R_MIN (-256)
#define R_MAX 424
#define BW (PX_W * K)
#define BH ((R_MAX - R_MIN) * K)

static uint32_t *s_bake;            /* BW x BH, 0 = transparent (use native) */

/* ---- geometry (plane px / map rows), measured from the game ---------- */
static const double CX = 191.5, CY = 114.0;          /* ice centre (board box) */
static const double HX = 132.0, HY = 293.0;          /* half extents */
static const double KY = 54.0 / 39.0;                /* vertical squash */
static const double CR = 54.0;                       /* corner radius (x px) */
static const double CENTER_R = 111.5;
static const double BLUE_A = 26.0, BLUE_B = 197.0;   /* line centres */
static const double GOAL_A = -150.5, GOAL_B = 373.5;
static const double CIRC_RX = 46.5, CIRC_RY = 33.5;

static inline uint32_t RGB(int r, int g, int b)
{
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}
static inline uint32_t mix(uint32_t a, uint32_t b, double t)
{
    int ar = a >> 16 & 255, ag = a >> 8 & 255, ab = a & 255;
    int br = b >> 16 & 255, bg = b >> 8 & 255, bb = b & 255;
    return RGB(ar + (int)((br - ar) * t), ag + (int)((bg - ag) * t), ab + (int)((bb - ab) * t));
}
static inline uint32_t h32(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}
static double vnoise(double x, double y)
{
    int ix = (int)floor(x), iy = (int)floor(y); double fx = x - ix, fy = y - iy;
    double a = (h32(ix, iy) & 1023) / 1023.0, b = (h32(ix + 1, iy) & 1023) / 1023.0;
    double c = (h32(ix, iy + 1) & 1023) / 1023.0, d = (h32(ix + 1, iy + 1) & 1023) / 1023.0;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
static const uint8_t BAYER[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };

/* Signed distance (x px) to the inner board edge: <0 on the ice. Also
 * returns a tangent coordinate along the boards for panels/stanchions. */
static double board_sd(double x, double R, double *tangent)
{
    double px = fabs(x - CX), py = fabs(R - CY) * KY;
    double qx = px - (HX - CR), qy = py - (HY * KY - CR);
    double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    double d = sqrt(ox * ox + oy * oy) + fmin(fmax(qx, qy), 0) - CR;
    if (tangent) {
        if (qy <= 0) *tangent = R * KY;                          /* side straights */
        else if (qx <= 0) *tangent = x + 2000;                   /* end straights */
        else *tangent = atan2(qy, qx) * CR + (x < CX ? 4000 : 5000) + (R < CY ? 0 : 500);
    }
    return d;
}

/* Distance (px, approx.) from the outline of an axis-aligned ellipse. */
static double ellipse_dist(double x, double y, double cx, double cy, double rx, double ry)
{
    double dx = x - cx, dy = y - cy;
    double e = sqrt((dx / rx) * (dx / rx) + (dy / ry) * (dy / ry));
    if (e < 1e-6) return -fmin(rx, ry);
    double rl = sqrt(dx * dx + dy * dy) / e;
    return (e - 1.0) * rl;
}

/* Palette (modern, cool, limited). */
#define ICE_HI   RGB(248, 251, 253)
#define ICE_0    RGB(236, 242, 247)
#define ICE_1    RGB(224, 233, 240)
#define ICE_2    RGB(208, 220, 231)
#define ICE_3    RGB(190, 205, 219)
#define RED      RGB(204, 32, 48)
#define RED_DK   RGB(150, 18, 32)
#define BLUE     RGB(34, 78, 168)
#define BLUE_HI  RGB(74, 122, 210)
#define BLUE_DK  RGB(22, 52, 120)
#define CREASE   RGB(126, 186, 236)
#define CREASE_HI RGB(160, 206, 244)

typedef struct { double cx, cy, r, a0, a1; } Arc;
static Arc s_arcs[160];

static uint32_t ice_px(double x, double R, int X, int Y, double sd)
{
    /* Tone 0..4 (0 = highlight .. 4 = shadow), dithered between steps. */
    double t = 1.6 + 0.9 * (vnoise(x / 48.0, R / 36.0) - 0.5) + 0.4 * (vnoise(x / 9.0, R / 7.0) - 0.5);
    double ao = sd > -16 ? (sd + 16) / 16.0 : 0;                 /* shade along boards */
    t += 1.6 * ao * ao;
    for (int i = 0; i < (int)(sizeof s_arcs / sizeof s_arcs[0]); i++) {
        const Arc *a = &s_arcs[i];
        double dx = x - a->cx, dy = (R - a->cy) * KY, rr = sqrt(dx * dx + dy * dy);
        if (fabs(rr - a->r) < 0.34) {
            double ang = atan2(dy, dx);
            if (ang > a->a0 && ang < a->a1) { t += 0.9; break; }
        }
    }
    double th = (BAYER[Y & 3][X & 3] + 0.5) / 16.0;
    int lvl = (int)floor(t + th - 0.5);
    static const uint32_t *tones;
    static uint32_t tone_tab[5];
    if (!tones) { tone_tab[0] = ICE_HI; tone_tab[1] = ICE_0; tone_tab[2] = ICE_1; tone_tab[3] = ICE_2; tone_tab[4] = ICE_3; tones = tone_tab; }
    if (lvl < 0) lvl = 0; if (lvl > 4) lvl = 4;
    return tones[lvl];
}

static int in_band(double v, double c, double half) { return fabs(v - c) <= half; }

static uint32_t marking(double x, double R, uint32_t base, double sd)
{
    uint32_t c = base;
    /* Trapezoids behind each net (end boards side of the goal line). */
    for (int s = -1; s <= 1; s += 2) {
        double gx = CX + s * 44.0;
        double t1 = (R - GOAL_A) / (-179.0 - GOAL_A), t2 = (R - GOAL_B) / (407.0 - GOAL_B);
        if (t1 >= 0 && t1 <= 1 && fabs(x - (gx + s * 14.0 * t1)) < 0.55) c = RED;
        if (t2 >= 0 && t2 <= 1 && fabs(x - (gx + s * 14.0 * t2)) < 0.55) c = RED;
    }
    /* Goal creases: light-blue D toward centre, red rim. */
    {
        double dA = ellipse_dist(x, R, CX, GOAL_A, 41.0, 29.0);
        if (R > GOAL_A && dA < 0) c = (dA > -1.0) ? CREASE_HI : CREASE;
        if (R > GOAL_A && fabs(dA) < 0.5) c = RED;
        double dB = ellipse_dist(x, R, CX, GOAL_B, 41.0, 29.0);
        if (R < GOAL_B && dB < 0) c = (dB > -1.0) ? CREASE_HI : CREASE;
        if (R < GOAL_B && fabs(dB) < 0.5) c = RED;
    }
    /* Goal lines. */
    if (in_band(R, GOAL_A, 0.85) || in_band(R, GOAL_B, 0.85)) c = RED;
    /* Blue lines with a lit top edge. */
    for (int i = 0; i < 2; i++) {
        double bl = i ? BLUE_B : BLUE_A;
        if (in_band(R, bl, 2.5)) c = (R < bl - 2.0) ? BLUE_HI : (R > bl + 2.0) ? BLUE_DK : BLUE;
    }
    /* Centre red line: solid band with a cleaner dashed inlay. */
    if (in_band(R, CENTER_R, 2.0)) {
        c = (fabs(R - CENTER_R) > 1.6) ? RED_DK : RED;
        double u = fmod(x + 600.0, 12.0);
        if (fabs(R - CENTER_R) < 0.6 && u > 4.0 && u < 8.0) c = RGB(236, 120, 128);
    }
    /* Centre circle and dot (blue). */
    {
        double d = ellipse_dist(x, R, CX, CENTER_R, CIRC_RX, CIRC_RY);
        if (fabs(d) < 0.7) c = BLUE;
        if (ellipse_dist(x, R, CX, CENTER_R, 2.6, 1.9) < 0) c = BLUE;
    }
    /* Referee's crease (red half ring at the right boards). */
    if (x < CX + HX && fabs(ellipse_dist(x, R, CX + HX, CENTER_R, 43.0, 22.5)) < 0.55) c = RED;
    /* End-zone circles with hash marks, L-marks and banded dots. */
    static const double ECX[2] = { 119.5, 263.5 }, ECY[2] = { -96.5, 319.5 };
    for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) {
        double cx = ECX[i], cy = ECY[j];
        double d = ellipse_dist(x, R, cx, cy, CIRC_RX, CIRC_RY);
        if (fabs(d) < 0.7) c = RED;
        double dx = fabs(x - cx), dy = fabs(R - cy);
        if (dx > CIRC_RX - 0.3 && dx < CIRC_RX + 4.0 && fabs(dy - 2.6) < 0.45) c = RED;    /* hash marks */
        if (dx > 4.0 && dx < 10.0 && fabs(dy - 2.2) < 0.4) c = RED;                         /* L-marks */
        if (fabs(dx - 4.0) < 0.4 && dy > 2.2 && dy < 5.0) c = RED;
        double dd = ellipse_dist(x, R, cx, cy, 4.2, 3.0);
        if (dd < 0) c = (dy < 0.7 && dx < 2.8) ? RGB(244, 236, 236) : RED;
        if (fabs(dd) < 0.35) c = RED_DK;
    }
    /* Neutral-zone dots. */
    static const double NCY[2] = { 39.5, 183.5 };
    for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) {
        double dd = ellipse_dist(x, R, ECX[i], NCY[j], 4.0, 2.9);
        if (dd < 0) c = RED;
        if (fabs(dd) < 0.35) c = RED_DK;
    }
    /* Nets: behind the goal line, 46 wide, 12 deep; red frame, white mesh. */
    for (int k = 0; k < 2; k++) {
        double gl = k ? GOAL_B : GOAL_A, dir = k ? 1.0 : -1.0;      /* toward end boards */
        double depth = (R - gl) * dir;                               /* 0 at line .. 12 */
        double hw = 23.0 - (depth > 6 ? (depth - 6) * 0.9 : 0);      /* tapered back */
        if (depth >= -0.5 && depth <= 12.0 && fabs(x - CX) <= hw + 0.6) {
            int edge = fabs(fabs(x - CX) - hw) < 0.7 || depth > 11.2;
            if (edge) c = RED;
            else {
                double m1 = fmod(x + R * 1.0 + 1000.0, 2.0), m2 = fmod(x - R * 1.0 + 1000.0, 2.0);
                c = (m1 < 0.34 || m2 < 0.34) ? RGB(250, 250, 252) : RGB(176, 184, 194);
            }
            if (depth < 0.8 && fabs(fabs(x - CX) - 23.0) < 1.3) c = RED_DK;  /* posts */
        }
    }
    (void)sd;
    return c;
}

static uint32_t boards_px(double sd, double tangent, int X, int Y)
{
    if (sd < 1.2) return sd < 0.5 ? RGB(236, 196, 52) : RGB(196, 152, 28);   /* kick plate */
    if (sd < 7.0) {                                                         /* board face + ads */
        double u = fmod(tangent + 10000.0, 40.0);
        if (u < 0.6) return RGB(160, 166, 174);                             /* panel seam */
        int panel = (int)floor((tangent + 10000.0) / 40.0) % 3;
        uint32_t base = panel == 0 ? RGB(242, 243, 240) : panel == 1 ? RGB(206, 220, 240) : RGB(240, 212, 212);
        if (sd > 5.8) base = mix(base, RGB(150, 156, 164), 0.5);            /* top lip */
        if (((X ^ Y) & 1) && sd > 6.4) base = RGB(150, 156, 164);
        return base;
    }
    if (sd < 8.2) return RGB(58, 62, 70);                                   /* rail */
    /* Glass: pale tint, diagonal reflection streaks, stanchions. */
    double s = fmod(tangent + 10000.0, 48.0);
    if (s < 0.7) return RGB(140, 158, 170);
    double refl = fmod(tangent * 0.7 + sd * 2.0 + 10000.0, 22.0);
    uint32_t g = RGB(206, 228, 238);
    if (refl < 2.2) g = RGB(236, 246, 252);
    if (sd > 15.0) g = RGB(170, 192, 204);
    return g;
}

void nhl94_hd_bake(void)
{
    if (!s_bake) s_bake = (uint32_t *)malloc((size_t)BW * BH * sizeof *s_bake);
    if (!s_bake) return;
    /* Deterministic skate scratches (arcs) across the ice. */
    for (int i = 0; i < (int)(sizeof s_arcs / sizeof s_arcs[0]); i++) {
        uint32_t h = h32(i * 7 + 1, i * 13 + 5);
        s_arcs[i].cx = 70 + (h & 255) * 0.95;
        s_arcs[i].cy = -170 + ((h >> 8) & 1023) * 0.56;
        s_arcs[i].r = 18 + ((h >> 18) & 63);
        double a = ((h >> 24) & 255) / 255.0 * 6.283;
        s_arcs[i].a0 = a - 3.1416; s_arcs[i].a1 = s_arcs[i].a0 + 0.35 + ((h >> 4) & 7) * 0.08;
    }
    for (int Y = 0; Y < BH; Y++) {
        double R = R_MIN + (Y + 0.5) / K;
        for (int X = 0; X < BW; X++) {
            double x = (X + 0.5) / K, tan_;
            double sd = board_sd(x, R, &tan_);
            uint32_t c = 0;
            if (sd < 0) c = marking(x, R, ice_px(x, R, X, Y, sd), sd);
            else if (sd < 16.0) c = boards_px(sd, tan_, X, Y);
            s_bake[(size_t)Y * BW + X] = c;
        }
    }
}

int nhl94_hd_ready(void) { return s_bake != NULL; }

/* Build the 3x frame. Rink pixels (backdrop / plane B) come from the baked
 * HD art when hd_rink is on; sprites optionally go through an AdvMAME3x /
 * Scale3x edge filter run on the sprite layer alone (transparent = 0), so
 * outlines smooth against whatever is behind them without colour bleeding.
 * Everything else is the native pixel scaled 3x. */
static inline uint32_t bg_at(const NHL94HdLayers *L, const uint32_t *native, int stride,
                             int x, int y, int X, int Y, int pad, int hb, int vb,
                             int keep_logo, int hd_rink, int under_sprite)
{
    size_t i = (size_t)y * L->stride + x;
    int lay = under_sprite ? L->bglay[i] : L->layer[i];
    uint32_t c = under_sprite ? L->bgcol[i] : native[(size_t)y * stride + x];
    if (hd_rink && s_bake && (lay == 0 || (lay == 1 && !(keep_logo && L->bpal[i] == 2)))) {
        int R = ((vb + y + 256) & 1023) - 256;
        int by = (R - R_MIN) * K + (Y % K), bx = (x - pad - hb) * K + (X % K);
        if (by >= 0 && by < BH && bx >= 0 && bx < BW) {
            uint32_t b = s_bake[(size_t)by * BW + bx];
            if (b) c = b;
        }
    }
    return c;
}

int nhl94_hd_present(const uint32_t *native, int w, int h, int stride, const NHL94HdLayers *L,
                     int pad, int hb, int vb, int keep_logo, int hd_rink, int smooth_sprites,
                     uint32_t *out)
{
    if (hd_rink && !s_bake) return 0;
    int W = w * K;
    for (int y = 0; y < h; y++) {
        const uint32_t *sp = L->sprcol + (size_t)y * L->stride;
        const uint32_t *su = y > 0 ? sp - L->stride : sp, *sd = y + 1 < h ? sp + L->stride : sp;
        const uint8_t *lr = L->layer + (size_t)y * L->stride;
        for (int x = 0; x < w; x++) {
            uint32_t sub[9];
            uint32_t E = sp[x];
            if (smooth_sprites) {
                int xl = x > 0 ? x - 1 : x, xr = x + 1 < w ? x + 1 : x;
                uint32_t A = su[xl], B = su[x], C = su[xr], D = sp[xl], F = sp[xr], G = sd[xl], Hh = sd[x], I = sd[xr];
                if (B != Hh && D != F) {
                    sub[0] = D == B ? D : E;
                    sub[1] = (D == B && E != C) || (B == F && E != A) ? B : E;
                    sub[2] = B == F ? F : E;
                    sub[3] = (D == B && E != G) || (D == Hh && E != A) ? D : E;
                    sub[4] = E;
                    sub[5] = (B == F && E != I) || (Hh == F && E != C) ? F : E;
                    sub[6] = D == Hh ? D : E;
                    sub[7] = (D == Hh && E != I) || (Hh == F && E != G) ? Hh : E;
                    sub[8] = Hh == F ? F : E;
                } else for (int k = 0; k < 9; k++) sub[k] = E;
            } else for (int k = 0; k < 9; k++) sub[k] = E;
            int native_layer = lr[x];
            for (int sy = 0; sy < K; sy++) {
                int Y = y * K + sy;
                uint32_t *orow = out + (size_t)Y * W + (size_t)x * K;
                for (int sx = 0; sx < K; sx++) {
                    int X = x * K + sx;
                    uint32_t c;
                    if (native_layer == 4 || native_layer == 2) c = native[(size_t)y * stride + x];   /* overlay / HUD */
                    else if (sub[sy * 3 + sx]) c = sub[sy * 3 + sx];                                 /* sprite */
                    else c = bg_at(L, native, stride, x, y, X, Y, pad, hb, vb, keep_logo, hd_rink,
                                   native_layer == 3);
                    orow[sx] = c;
                }
            }
        }
    }
    return 1;
}

/* Debug: write the whole baked rink (transparent = magenta). */
#include <stdio.h>
void nhl94_hd_dump_bake(const char *path)
{
    if (!s_bake) nhl94_hd_bake();
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", BW, BH);
    for (size_t i = 0; i < (size_t)BW * BH; i++) {
        uint32_t c = s_bake[i] ? s_bake[i] : 0xFFFF00FFu;
        fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f);
    }
    fclose(f);
}
