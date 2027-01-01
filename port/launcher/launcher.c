/* launcher.c: pick a ROM, build it, change settings, play. One file, SDL2 only.
 * NHL94-Launcher.sh compiles and starts it. The first argument is the folder everything lives in.
 * It's also the first screen of the Android app (PHONE) and the AppImage (NHL94_PLAYER names the program that plays),
 * where nothing is built: both run the ROM directly. */
#include <SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "nhl94_font.h"
#include "cartridge.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_GIF
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "../third_party/stb_image.h"
#pragma GCC diagnostic pop

#ifdef __ANDROID__
#include <jni.h>
#define PHONE 1
#define WINDOW (SDL_WINDOW_RESIZABLE | SDL_WINDOW_FULLSCREEN)
/* Calls a method of LauncherActivity.java. */
static void java(const char *method, const char *text)
{
    JNIEnv *env = SDL_AndroidGetJNIEnv(); jobject activity = SDL_AndroidGetActivity();
    jclass type = (*env)->GetObjectClass(env, activity); jstring arg = (*env)->NewStringUTF(env, text);
    (*env)->CallVoidMethod(env, activity, (*env)->GetMethodID(env, type, method, "(Ljava/lang/String;)V"), arg);
    (*env)->DeleteLocalRef(env, arg); (*env)->DeleteLocalRef(env, type); (*env)->DeleteLocalRef(env, activity);
}
#else
#define WINDOW SDL_WINDOW_RESIZABLE
#ifndef PHONE
#define PHONE 0         /* 1 shows the phone's screens on a computer, for testing */
#endif
static void java(const char *method, const char *text) { fprintf(stderr, "java: %s(%s)\n", method, text); }
#endif

static const char *s_player;                 /* the AppImage's player */
#define READY_MADE (PHONE || s_player)      /* nothing to build */
static int s_getting = -1, s_to_get;         /* how many PWHL players' photos have been looked for, or -1, and of how many */
static void first_pictures(void);

#define W 384       /* 5 times this is 1080p */
#define H 216
#define PATH 4096       /* realpath needs this much */
#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))

/* ---- the ROMs we know (keep in step with roms.py) ---- */
typedef struct { const char *id, *name, *detail, *more; uint32_t crc; long size; } Game;
static const Game GAMES[] = {
    { "nhl94", "NHL Hockey '94", "The original cartridge", "USA and Europe release", 0x9438F5DDu, 1048576 },
    { "nhl26", "NHL 2026 - 94 Edition", "Community ROM hack, v5.1W", "Current NHL teams and rosters", 0xA9A06B92u, 3145728 },
    { "pwhl", "PWHL - 94 Edition", "All 12 teams, 2026-27", "Plays from your NHL '94 ROM", 0, 0 },
};
#define GAMES_N LEN(GAMES)
enum { PWHL = 2 };
#define ROM_OF(g) ((g) == PWHL ? 0 : (g))     /* the PWHL has no ROM of its own: it's the cartridge, given other teams as it starts */
enum { NO_ROM, NOT_BUILT, OUTDATED, READY };
static int s_state[GAMES_N];

/* ---- colours ---- */
typedef SDL_Color C;
static const C BLACK = { 0, 0, 0, 255 }, WHITE = { 255, 255, 255, 255 }, SOFT = { 198, 204, 214, 255 }, DIM = { 116, 116, 124, 255 },
    RED = { 238, 72, 64, 255 }, GREEN = { 96, 224, 112, 255 }, GOLD = { 252, 212, 64, 255 }, CYAN = { 128, 232, 248, 255 }, INK = { 20, 44, 92, 255 },
    PALE = { 212, 212, 212, 255 }, GRAY = { 156, 156, 156, 255 }, DARK = { 92, 92, 92, 255 }, COAL = { 44, 44, 48, 255 };

static SDL_Window *s_window;
static SDL_Renderer *s_draw;
static SDL_Texture *s_font, *s_small, *s_scene[4], *s_screen, *s_large, *s_plate, *s_frame, *s_panel, *s_zamboni, *s_letters; static int s_large_k;
static char s_home[PATH], s_note[200];
static C s_note_colour;

/* ---- drawing ---- */
static void box(int x, int y, int w, int h, C c) { SDL_SetRenderDrawColor(s_draw, c.r, c.g, c.b, c.a); SDL_RenderFillRect(s_draw, &(SDL_Rect){ x, y, w, h }); }
/* A frame from the cartridge: its corners as they are, its sides as long as needed. `in` is how thick it is, `all` how big the picture of it. */
static void framed(SDL_Texture *t, int in, int all, int x, int y, int w, int h)
{
    const int from[4] = { 0, in, all - in, all }, col[4] = { x, x + in, x + w - in, x + w }, row[4] = { y, y + in, y + h - in, y + h };
    for (int v = 0; v < 3; v++) for (int u = 0; u < 3; u++) if (u != 1 || v != 1)
        SDL_RenderCopy(s_draw, t, &(SDL_Rect){ from[u], from[v], from[u + 1] - from[u], from[v + 1] - from[v] }, &(SDL_Rect){ col[u], row[v], col[u + 1] - col[u], row[v + 1] - row[v] });
}
/* The game's gray metal frames: lit from the top left, 4 thick, around the given inside. */
static void metal(int x, int y, int w, int h)
{
    if (s_cart) { box(x - 4, y - 4, w + 8, h + 8, BLACK); framed(s_frame, 3, 18, x - 3, y - 3, w + 6, h + 6); return; }
    box(x - 4, y - 4, w + 8, h + 8, BLACK); box(x - 3, y - 3, w + 6, h + 6, DARK); box(x - 3, y - 3, w + 5, h + 5, PALE);
    box(x - 2, y - 2, w + 4, h + 4, GRAY); box(x - 1, y - 1, w + 2, h + 2, PALE); box(x - 1, y - 1, w + 1, h + 1, DARK); box(x, y, w, h, BLACK);
}
/* The gray frame around the current choice. */
static void cursor(int x, int y, int w, int h)
{
    const C c[3] = { PALE, GRAY, DARK };
    for (int i = 0; i < 3; i++) { box(x + i, y + i, w - i * 2, 1, c[i]); box(x + i, y + i, 1, h - i * 2, c[i]); box(x + i, y + h - 1 - i, w - i * 2, 1, c[2 - i]); box(x + w - 1 - i, y + i, 1, h - i * 2, c[2 - i]); }
}

/* Small letters, as columns with the top pixel in bit 0. The settings menu's font only has capitals. */
static const uint8_t SMALL[26][5] = {
    {0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x28},{0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},
    {0x08,0x7E,0x09,0x01,0x02},{0x18,0xA4,0xA4,0xA4,0x7C},{0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x40,0x80,0x84,0x7D,0x00},
    {0x7F,0x10,0x28,0x44,0x00},{0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0xFC,0x24,0x24,0x24,0x18},{0x18,0x24,0x24,0x24,0xFC},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x24},{0x04,0x3F,0x44,0x40,0x20},
    {0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},{0x44,0x28,0x10,0x28,0x44},{0x1C,0xA0,0xA0,0xA0,0x7C},{0x44,0x64,0x54,0x4C,0x44} };
static int bits(unsigned v) { int n = 0; for (; v; v &= v - 1) n++; return n; }

/* Two sizes from the same letters: thin ones 6 apart, and wide ones 8 apart with thick stems, like the game's menus. */
static void make_font(void)
{
    static const uint8_t FROM[7] = { 0, 0, 1, 2, 3, 4, 4 };
    static const char OURS[] = " !\"#%'(),-./0123456789:;=?ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz+";
    for (int wide = 0; wide < 2; wide++) {
        int step = wide ? 8 : 6; SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 95 * step, 9, 32, SDL_PIXELFORMAT_ARGB8888);
        SDL_FillRect(s, NULL, 0);
        for (int ch = 32; ch < 127; ch++) {
            uint8_t in[5] = { 0 }, out[8] = { 0 };
            for (int x = 0; x < 5; x++) {
                if (ch >= 'a' && ch <= 'z') in[x] = SMALL[ch - 'a'][x];
                else for (int y = 0; y < 7; y++) in[x] |= (uint8_t)((NHL94_FONT[ch - 32][y] >> (7 - x) & 1) << y);
            }
            if (!wide) memcpy(out, in, 5);
            else { for (int x = 0; x < 7; x++) out[x] = in[FROM[x]]; if (bits(in[2]) >= 5 && bits(in[0]) < 5) out[4] |= in[2]; }
            if (wide && s_cart && strchr(OURS, ch)) {       /* the cartridge's menu letters. It has other things in place of a few signs. */
                uint32_t map = ART_FONT + c32(ART_FONT + 4) + 4; memset(out, 0, sizeof out);
                for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) if (c_pixel(s_cart + ART_FONT + 10, c16(map + (uint32_t)ch * 2), x, y) == 1) out[x] |= (uint8_t)(1 << y);
            }
            for (int y = 0; y < 8; y++) for (int x = 0; x < step; x++) if (out[x] >> y & 1) ((uint32_t *)((uint8_t *)s->pixels + y * s->pitch))[(ch - 32) * step + x] = 0xFFFFFFFFu;
        }
        SDL_Texture **t = wide ? &s_font : &s_small;
        if (*t) SDL_DestroyTexture(*t);
        *t = SDL_CreateTextureFromSurface(s_draw, s); SDL_FreeSurface(s); SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_BLEND);
    }
}
static void letters(SDL_Texture *font, int step, int x, int y, const char *s, C c)
{
    SDL_SetTextureColorMod(font, c.r, c.g, c.b);
    for (; *s; s++, x += step) { int ch = (unsigned char)*s; if (ch < 32 || ch > 126) ch = '?'; SDL_RenderCopy(s_draw, font, &(SDL_Rect){ (ch - 32) * step, 0, step, 9 }, &(SDL_Rect){ x, y, step, 9 }); }
}
static int width(const char *s) { return (int)strlen(s) * 6; }
static int wide(const char *s) { return (int)strlen(s) * 8 - 1; }
static void text(int x, int y, const char *s, C c) { letters(s_small, 6, x, y, s, c); }
static void big(int x, int y, const char *s, C c) { letters(s_font, 8, x + 1, y + 1, s, BLACK); letters(s_font, 8, x, y, s, c); }
static void shaded(int x, int y, const char *s, C c) { text(x + 1, y + 1, s, BLACK); text(x, y, s, c); }      /* to read over a picture */
static void centred(int x, int w, int y, const char *s, C c) { text(x + (w - width(s)) / 2, y, s, c); }
static void big_centred(int x, int w, int y, const char *s, C c) { big(x + (w - wide(s)) / 2, y, s, c); }
/* Shortens the front of long text, because the end of a file name matters most. */
static const char *fitted(const char *s, int most)
{
    static char t[64]; int n = (int)strlen(s);
    if (n <= most) return s;
    snprintf(t, sizeof t, "...%s", s + n - most + 3); return t;
}
static int wrapped(int x, int y, int w, const char *s, C c, int middle)
{
    char line[128]; int most = w / 6;
    while (*s) {
        int n = (int)strlen(s), take = n;
        if (n > most) { take = most; while (take > 0 && s[take] != ' ') take--; if (!take) take = most; }
        snprintf(line, sizeof line, "%.*s", take, s); text(middle ? x + (w - width(line)) / 2 : x, y, line, c); y += 10;
        s += take; while (*s == ' ') s++;
    }
    return y;
}

/* ---- the scenery: an arena, a rink from above, and a blue pattern. Drawn here, for as long as there's no cartridge to take it from. ---- */
static uint32_t s_paint[H][W];
static void dot(int x, int y, uint32_t c) { if (x >= 0 && x < W && y >= 0 && y < H) s_paint[y][x] = c; }
static void slab(int x, int y, int w, int h, uint32_t c) { for (int v = y; v < y + h; v++) for (int u = x; u < x + w; u++) dot(u, v, c); }
static uint32_t s_dice;
static int roll(int n) { s_dice = s_dice * 1103515245u + 12345u; return (int)((s_dice >> 16) % (unsigned)n); }
static void fan(int x, int y)
{
    static const uint32_t COAT[] = { 0xD8402C, 0x2C48C8, 0xE8C038, 0xE8E8E8, 0x707078, 0x2C48C8, 0xD8402C, 0x38905C }, HAIR[] = { 0x402010, 0x181818, 0xB07820, 0x803810 }, SKIN[] = { 0xF0B080, 0xC88858, 0x885030 };
    uint32_t coat = COAT[roll(8)], skin = SKIN[roll(3)], hair = HAIR[roll(4)];
    slab(x + 2, y, 4, 2, hair); slab(x + 2, y + 2, 4, 2, skin); dot(x + 1, y + 1, hair);
    slab(x + 1, y + 4, 6, 4, coat); dot(x + 3, y + 4, skin); slab(x, y + 5, 1, 3, coat); slab(x + 7, y + 5, 1, 3, coat); slab(x + 1, y + 7, 6, 1, (coat >> 1) & 0x7F7F7F);
    if (roll(5) == 0) { slab(x, y + 1, 1, 4, coat); dot(x, y, skin); }       /* waving */
}
static void crowd(int x, int y, int w, int rows)
{
    slab(x, y, w, rows * 8, 0x141418);
    for (int r = 0; r < rows; r++) for (int u = x - (r & 1) * 4; u < x + w; u += 8) {
        if (roll(8)) { int left = u < x, right = u + 8 > x + w; if (!left && !right) fan(u, y + r * 8); }
        else if (u >= x && u + 8 <= x + w) slab(u + 1, y + r * 8 + 3, 6, 4, 0x3C3C48);
    }
}
static void ice(int x, int y, int w, int h, uint32_t c, uint32_t scuff)
{
    slab(x, y, w, h, c);
    for (int i = 0; i < w * h / 260; i++) { int u = x + roll(w), v = y + roll(h), n = 3 + roll(6); for (int k = 0; k < n; k++) if (u + k < x + w && v - k / 2 >= y) dot(u + k, v - k / 2, scuff); }
}
/* Where the scoreboard is: three signs in a row, each with a smaller box under it, and a clock in each gap. */
enum { BOARD_X = 24, UNIT = 120, SIGN_W = 88, SIGN_Y = 16, SIGN_H = 16, PANEL_Y = 55, PANEL_H = 37 };
#define SIGN_X(i) (BOARD_X + 4 + (i) * UNIT)

static void paint_arena(void)
{
    s_dice = 94; slab(0, 0, W, H, 0x101014);
    slab(0, 0, W, 26, 0x26262C);                    /* the roof, its beams and lamps */
    for (int x = 0; x < W; x++) { int k = abs(x % 48 - 24); for (int t = 0; t < 3; t++) dot(x, 4 + k * 2 / 3 + t, t ? 0x54545C : 0x84848C); }
    slab(0, 2, W, 3, 0x74747C); slab(0, 5, W, 1, 0x3C3C44); slab(0, 24, W, 2, 0x4C4C54);
    for (int x = 24; x < W; x += 48) { slab(x - 5, 22, 10, 3, 0xA8A8B0); slab(x - 4, 25, 8, 2, 0xFFF8D8); }
    slab(0, 34, W, 8, 0x34343C);
    for (int x = 0; x < W; x++) if ((x * 7 + x / 5) % 11 < 5) slab(x, 36 + x % 3, 1, 2, 0x4C4C58);
    crowd(0, 44, W, 15);
    for (int y = 44; y < 161; y++) for (int x = 0; x < W; x++) { uint32_t c = s_paint[y][x]; s_paint[y][x] = (c >> 1 & 0x7F7F7F) + (c >> 3 & 0x1F1F1F); }       /* house lights down */
    slab(0, 161, W, 2, 0x9098A8);                   /* glass, boards and the yellow kickplate */
    for (int y = 163; y < 172; y++) for (int x = 0; x < W; x++) if ((x + y) & 1) s_paint[y][x] = 0x586878;
    for (int x = 16; x < W; x += 44) slab(x, 160, 2, 24, 0x384050);
    slab(0, 172, W, 12, 0xD8D8DC); slab(0, 172, W, 1, 0xF8F8F8); slab(0, 181, W, 1, 0xA0A0A8); slab(0, 182, W, 3, 0xE8B828); slab(0, 184, W, 1, 0x987010);
    for (int x = 16; x < W; x += 44) slab(x, 173, 1, 9, 0x909098);
    ice(0, 185, W, H - 185, 0xA0ECF8, 0xD8FCFF); slab(0, 185, W, 1, 0x70B8CC);
    for (int y = 185; y < H; y++) { int d = (y - 185) / 5; if (y < 199) { slab(84 - d, y, 3, 1, 0x4878D8); slab(W - 87 + d, y, 3, 1, 0x4878D8); } if (y / 3 % 2 && y < 199) slab(W / 2 - 1, y, 3, 1, 0xE04848); }
}
static void paint_rink(void)
{
    s_dice = 26; ice(0, 0, W, H, 0x90CCF4, 0xC4E8FF);
    for (int x = 0; x < W; x++) if (x / 5 % 2) slab(x, 30, 1, 3, 0xE05860);
    for (int a = 0; a < 720; a++) {                 /* the center circle */
        float t = (float)a * 3.14159f / 360; int dx = (int)(SDL_cosf(t) * 46), dy = (int)(SDL_sinf(t) * 34);
        dot(W / 2 + dx, 31 + dy, 0x5878D8); dot(W / 2 + dx + 1, 31 + dy, 0x5878D8);
    }
    slab(0, 100, W, 4, 0x4878D8);
    for (int side = 0; side < 2; side++) {
        int x = side ? W - 24 : 0; crowd(x, 0, 24, 27);
        int b = side ? W - 32 : 24; slab(b, 0, 8, H, 0xD8D8DC); slab(side ? b + 7 : b, 0, 1, H, 0x70707C); slab(side ? b : b + 6, 0, 2, H, 0xE8B828);
        for (int y = 10; y < H; y += 36) slab(b, y, 8, 1, 0x909098);
    }
}
static void paint_blue(void)
{
    slab(0, 0, W, H, 0x1420A8);
    for (int r = 0; r < 8; r++) for (int c = -1; c < 9; c++) {      /* crossed sticks and pucks */
        int x = c * 48 + (r & 1) * 24, y = r * 30; uint32_t k = 0x2438C8;
        if ((r + c) & 1) { slab(x + 16, y + 11, 14, 5, k); slab(x + 14, y + 12, 18, 3, k); }
        else { for (int i = 0; i < 18; i++) { slab(x + 13 + i, y + 3 + i, 2, 2, k); slab(x + 32 - i, y + 3 + i, 2, 2, k); } slab(x + 30, y + 20, 7, 2, k); slab(x + 10, y + 20, 7, 2, k); }
    }
}
/* The rink again, dark enough to read on, for inside the panels. */
static void paint_shade(void)
{
    paint_rink();
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) s_paint[y][x] = (x + y) & 1 ? 0x24406C : (s_paint[y][x] >> 1 & 0x7F7F7F) - 0x081008;
}

/* ---- the same scenery from the cartridge. Its pictures are 4:3, so each is continued at the sides, the way game/nhl94_screens.c does it while you play. ---- */
enum { ARENA_W = 256, SETUP_W = 320, PIC_H = 224, ZAM_W = 92, ZAM_H = 44, LETTER_CELLS = 77 };
static int wrap(int a, int n) { a %= n; return a < 0 ? a + n : a; }
static int bounce(int a, int n) { a = wrap(a, 2 * n); return a < n ? a : 2 * n - 1 - a; }

/* The intermission's arena. Its scoreboard has two signs with a clock hanging between them. Ours has three: the middle one is
 * the inner halves of the outer two, so every part of it is the real thing. The cleared places are for our own text. */
static int s_board_to[W];           /* which column of the original each of ours shows, where the scoreboard hangs */
static void paint_real_arena(void)
{
    enum { CUT = 6 };               /* rows taken out of the scoreboard's big panel, which leaves room for our longer menu */
    uint8_t *pic = calloc(ARENA_W, PIC_H); uint32_t c[64];
    if (!pic) return;
    c_image(ART_ARENA, pic, ARENA_W, PIC_H);
    for (int i = 0; i < 64; i++) c[i] = c_colour(ART_ARENA, i);
    for (int x = 0; x < W; x++) s_board_to[x] = x < 4 ? bounce(x - 4, 20) : x < 144 ? x - 4 : x < 192 ? x - 4 : x < 264 ? x - 124 : x < 380 ? x - 124 : 255 - bounce(x - 380, 20);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int in = x - (W - ARENA_W) / 2, u, v = y, out = in < 0 ? -in : in >= ARENA_W ? in - ARENA_W + 1 : 0;      /* how far outside the original this is */
        if (y < 64 || (y < 104 - CUT && x >= 28 && x < W - 28)) { u = s_board_to[x]; if (y >= 60) v = y < 64 && (x < 28 || x >= W - 28) ? y : y + CUT; }
        else if (y < 72) u = 2;
        else if (y < 144) { u = wrap(in, ARENA_W); if (y < 104) v = y + 32; }
        else if (!out) u = in;
        else { u = y < 177 ? 7 + wrap(-out - 7, 41) : 36 + wrap(-out, 64); if (in >= ARENA_W) u = 255 - u; }
        s_paint[y][x] = c[pic[v * ARENA_W + u]];
    }
    slab(BOARD_X + 14, PANEL_Y, W - 2 * (BOARD_X + 14), PANEL_H, 0);       /* "Penalty" */
    for (int i = 0; i < 2; i++) slab(SIGN_X(i) + 76, 39, 56, 11, 0);        /* the clocks' colons */
    /* one of the signs by itself, for the other screens: its top, then its bottom edge without the box that hangs there */
    uint32_t sign[29][96];
    for (int y = 0; y < 29; y++) for (int x = 0; x < 96; x++) { int u = 20 + (x < 48 ? x : 95 - x); if (y > 20 && u > 40) u = 40; sign[y][x] = c[pic[(y + 11) * ARENA_W + u]]; if (x >= 4 && x < 92 && y >= 5 && y < 21) sign[y][x] = 0; }
    if (s_plate) SDL_UpdateTexture(s_plate, NULL, sign, sizeof *sign);
    free(pic);
}

/* The rink behind the game's setup menu. At the sides, everything runs parallel to the foot of the boards: 5 across for every 12 down. */
/* A pixel of the big rink, for its crowd and steps. */
static uint32_t stands(int x, int y)
{
    uint32_t map = ART_RINK + c32(ART_RINK + 4);
    return c_colour(ART_RINK, c_pixel(s_cart + ART_RINK + 10, c16(map + 4 + (uint32_t)(y / 8 * c16(map) + x / 8) * 2), x & 7, y & 7) & 31);
}
static uint32_t setup_side(const uint8_t *pic, int d, int y, int right)
{
    enum { ICE_SHADOW = 0xAAA, KICK_PLATE = 0x2AC, NOTHING = 0, BOARDS = 0xCCC, EDGE = 0x444, WALL = 0x888, GLASS = 0xC86, GLINT = 0xEA8, RAIL = 0xCCC };
    enum { GLASS_END = 23, STEPS = 10, BOX_BACK = 56, BOX_END = 76 };
    int in = (122 - y) * 5 / 12 + d, steps = GLASS_END; uint32_t ice_ = c_colour(ART_SETUP, 0);
    if (in < 0) return in >= -6 && (d + y) & 1 ? c_rgb(ICE_SHADOW) : ice_;
    if (in < GLASS_END && y > 60) {
        int post = (y + in / 2) % 36 == 0;
        return c_rgb(in < 2 ? KICK_PLATE : in < 3 ? NOTHING : in < 11 ? post ? WALL : BOARDS : in < 12 ? EDGE : in < 21 ? post ? EDGE : (y + in * 2) % 36 < 7 ? GLINT : GLASS : in == 21 ? RAIL : EDGE);
    }
    if (y < BOX_END + 3) {          /* the penalty boxes, which are deeper than the original picture shows */
        if (in < BOX_BACK) {
            if (y >= BOX_END) return c_rgb(y == BOX_END ? RAIL : EDGE);
            int x = (y < 24 ? 20 : 8) + wrap(-d, 4);
            return c_colour(ART_SETUP, pic[y * SETUP_W + (right ? SETUP_W - 1 - x : x)]);
        }
        if (in < BOX_BACK + 6) return c_rgb(in == BOX_BACK || in == BOX_BACK + 5 ? EDGE : in == BOX_BACK + 1 ? RAIL : WALL);
        steps = BOX_BACK + 6;
    }
    if (in < steps + STEPS) return stands(43 - (in - steps) % 8, 500 + (y & 31));
    return stands(d / 24 % 2 ? d % 24 : 23 - d % 24, wrap(y - d / 24 * 56, 144) + 496);
}
static void paint_real_rink(void)
{
    uint8_t *pic = calloc(SETUP_W, PIC_H); enum { SIDE = (W - SETUP_W) / 2 };
    if (!pic) return;
    c_image(ART_SETUP, pic, SETUP_W, PIC_H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
        s_paint[y][x] = x < SIDE ? setup_side(pic, SIDE - x, y, 0) : x >= W - SIDE ? setup_side(pic, x - W + SIDE + 1, y, 1) : c_colour(ART_SETUP, pic[y * SETUP_W + x - SIDE]);
    free(pic);
}
/* It repeats 10 cells across and 4 down, and every 9 cells down. */
static void paint_real_pattern(void)
{
    static uint8_t pic[PIC_H][SETUP_W];
    c_image(ART_PATTERN, *pic, SETUP_W, PIC_H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int u = x + 48, across = u / 80; s_paint[y][x] = c_colour(ART_PATTERN, pic[wrap(y - across * 32, 72)][u % 80]); }
}
/* Inside the setup menu's panel, the ice shows through a fine mesh. */
static void paint_real_shade(void)
{
    uint32_t mesh = c_colour(ART_PANEL, 7);        /* darker than the game's, for our smaller text */
    paint_real_rink();
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) s_paint[y][x] = (x + y) & 1 ? s_paint[y][x] >> 1 & 0x7F7F7F : mesh;
}

static SDL_Texture *see_through(SDL_Texture **t, int w, int h)
{
    if (*t) SDL_DestroyTexture(*t);
    *t = SDL_CreateTexture(s_draw, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h); SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_BLEND); return *t;
}
static void picture(SDL_Texture **t, const uint8_t *pic, int stride, int x, int y, int w, int h, uint32_t palette)
{
    uint32_t *to = calloc((size_t)(w * h), 4);
    if (!to) return;
    for (int i = 0; i < w * h; i++) { int c = pic[(y + i / w) * stride + x + i % w]; to[i] = c ? 0xFF000000u | c_colour(palette, c) : 0; }
    SDL_UpdateTexture(see_through(t, w, h), NULL, to, w * 4); free(to);
}
/* The frames, the sign letters, and the Zamboni in each of its poses: three for the wheels, and four of its driver. */
static void make_props(void)
{
    static uint8_t pic[ZAM_H * 7][LETTER_CELLS * 8];
    memset(pic, 0, sizeof pic); c_image(ART_FRAME, *pic, sizeof *pic, 24); picture(&s_frame, *pic, sizeof *pic, 3, 3, 18, 18, ART_ARENA);
    memset(pic, 0, sizeof pic); c_image(ART_PANEL, *pic, sizeof *pic, 24); picture(&s_panel, *pic, sizeof *pic, 0, 0, 24, 24, ART_PANEL);
    memset(pic, 0, sizeof pic); c_image(ART_LETTERS, *pic, sizeof *pic, 16);
    for (int y = 0; y < 16; y++) for (int x = 0; x < (int)sizeof *pic; x++) if (pic[y][x] == 24) pic[y][x] = 19;      /* their blue shadow, in gray for any sign */
    picture(&s_letters, *pic, sizeof *pic, 0, 0, sizeof *pic, 16, ART_ARENA);
    memset(pic, 0, sizeof pic);
    for (int i = 0; i < 7; i++) { if (i < 3) c_sprite(ART_ZAMBONI, 1, pic[i * ZAM_H], sizeof *pic, ZAM_H, 54, 24); c_sprite(ART_ZAMBONI, i + 2, pic[i * ZAM_H], sizeof *pic, ZAM_H, 54, 24); }
    picture(&s_zamboni, *pic, sizeof *pic, 0, 0, ZAM_W, ZAM_H * 7, ART_ZAMBONI);
}

enum { ARENA, RINK, PATTERN, SHADE, SCENES };
static void make_scenes(void)
{
    static void (*const PAINT[2][SCENES])(void) = { { paint_arena, paint_rink, paint_blue, paint_shade }, { paint_real_arena, paint_real_rink, paint_real_pattern, paint_real_shade } };
    void (*const *paint)(void) = PAINT[s_cart != NULL];
    if (s_cart) { if (s_plate) SDL_DestroyTexture(s_plate); s_plate = SDL_CreateTexture(s_draw, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STATIC, 96, 29); make_props(); }
    for (int i = 0; i < SCENES; i++) {
        paint[i]();
        if (s_scene[i]) SDL_DestroyTexture(s_scene[i]);
        s_scene[i] = SDL_CreateTexture(s_draw, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STATIC, W, H); SDL_UpdateTexture(s_scene[i], NULL, s_paint, W * 4);
    }
    if (s_large) SDL_DestroyTexture(s_large);
    s_large = NULL; if (s_screen) SDL_DestroyTexture(s_screen);
    s_screen = SDL_CreateTexture(s_draw, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, W, H);
}
static void scene(int which) { SDL_RenderCopy(s_draw, s_scene[which], NULL, NULL); }

/* An ice resurfacer: the cartridge's Zamboni, or ours. x is its front, driving right. The driver waves on the way past the middle, as he does when the home team leads. */
static void resurfacer(int x, int y)
{
    const C blue = { 40, 84, 200, 255 }, deep = { 24, 48, 128, 255 };
    int spin = x / 3 & 1;
    if (s_cart) {
        static const uint8_t DRIVER[13] = { 0, 1, 2, 3, 2, 3, 2, 3, 2, 3, 2, 1, 0 }; int t = (x - 130) / 8, pose[2] = { x / 2 % 3, 3 + DRIVER[t < 0 ? 0 : t > 12 ? 12 : t] };
        for (int i = 0; i < 2; i++) SDL_RenderCopy(s_draw, s_zamboni, &(SDL_Rect){ 0, (x < 0 && !i ? 0 : pose[i]) * ZAM_H, ZAM_W, ZAM_H }, &(SDL_Rect){ x - 89, y - 20, ZAM_W, ZAM_H });
        return;
    }
    box(x - 44, y + 17, 48, 1, (C){ 104, 180, 200, 255 });
    box(x - 30, y + 3, 28, 10, WHITE); box(x - 30, y + 3, 28, 1, SOFT); box(x - 28, y + 6, 24, 3, blue); box(x - 2, y + 5, 2, 8, SOFT);   /* the snow tank */
    box(x - 42, y + 9, 40, 6, blue); box(x - 42, y + 14, 40, 1, deep); box(x - 46, y + 12, 6, 5, DARK); box(x - 46, y + 16, 7, 1, BLACK);
    box(x - 38, y + 1, 5, 8, RED); box(x - 37, y - 4, 4, 4, (C){ 240, 176, 128, 255 }); box(x - 38, y - 5, 5, 2, BLACK); box(x - 33, y + 3, 3, 1, RED); box(x - 31, y + 1, 1, 5, DARK);
    for (int i = 0; i < 2; i++) { int u = x - 34 + i * 22; box(u, y + 12, 7, 5, BLACK); box(u + 1, y + 11, 5, 7, BLACK); box(u + 2, y + 13, 3, 3, GRAY); box(u + 2 + spin * 2, y + 13 + spin, 1, 1, WHITE); }
}

/* ---- things that can be clicked or tapped, on whatever page is showing ---- */
typedef struct { int x, y, w, h, id; } Spot;
static Spot s_spots[64]; static int s_spots_n;
static int s_mouse_x, s_mouse_y;
static void spot(int x, int y, int w, int h, int id) { if (s_spots_n < 64) s_spots[s_spots_n++] = (Spot){ x, y, w, h, id }; }

static void key_cap(int x, int y, const char *s) { int w = width(s) + 7; box(x, y - 3, w, 13, BLACK); box(x + 1, y - 2, w - 2, 11, DARK); box(x + 1, y - 2, w - 2, 9, PALE); text(x + 4, y - 1, s, BLACK); }

/* ---- button prompts: a controller's own symbols, or keys, for whichever was used last ---- */
enum { XBOX, PLAYSTATION, NINTENDO };
enum { B_A = SDL_CONTROLLER_BUTTON_A, B_B = SDL_CONTROLLER_BUTTON_B, B_X = SDL_CONTROLLER_BUTTON_X, B_Y = SDL_CONTROLLER_BUTTON_Y,
    B_SELECT = SDL_CONTROLLER_BUTTON_BACK, B_START = SDL_CONTROLLER_BUTTON_START, B_LB = SDL_CONTROLLER_BUTTON_LEFTSHOULDER, B_RB = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, B_DPAD = 100 };
static int s_pad_on, s_style, s_touch = PHONE; static SDL_GameControllerType s_pad_type;

static void use_pad(SDL_GameController *c)
{
    const char *want = getenv("NHL94_BUTTONS");     /* for controllers that say they're another kind: xbox, playstation or nintendo */
    s_pad_on = 1; s_touch = 0; s_pad_type = SDL_GameControllerGetType(c);
    switch (s_pad_type) {
    case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5: s_style = PLAYSTATION; break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: s_style = NINTENDO; break;
    default: s_style = XBOX;
    }
    if (want) { s_style = *want == 'p' ? PLAYSTATION : *want == 'n' ? NINTENDO : XBOX; s_pad_type = SDL_CONTROLLER_TYPE_UNKNOWN; }
    SDL_ShowCursor(SDL_DISABLE);
}
static void use_keys(void) { s_pad_on = 0; s_touch = 0; SDL_ShowCursor(SDL_ENABLE); }
static void use_mouse(void) { use_keys(); s_touch = PHONE; }        /* on a phone, that's a finger */
static void find_pads(void)
{
    int any = 0;
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) continue;
        SDL_GameController *c = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!c) c = SDL_GameControllerOpen(i);
        if (c && !any++) use_pad(c);
    }
    if (!any && s_pad_on) use_keys();
}
static const char *shoulder(int b) { static const char *const N[3][2] = { { "LB", "RB" }, { "L1", "R1" }, { "L", "R" } }; return N[s_style][b == B_RB]; }
static int symbol_width(int b) { return b == B_LB || b == B_RB ? width(shoulder(b)) + 7 : b == B_START ? width("Start") + 7 : b == B_SELECT ? width("Select") + 7 : 13; }
static int symbol(int x, int y, int b)      /* y is the top of the text beside it */
{
    if (b == B_LB || b == B_RB) key_cap(x, y, shoulder(b));
    else if (b == B_START) key_cap(x, y, "Start");
    else if (b == B_SELECT) key_cap(x, y, "Select");
    else if (b == B_DPAD) {
        box(x + 4, y - 3, 5, 13, DARK); box(x, y + 1, 13, 5, DARK);
        box(x + 6, y - 1, 1, 2, WHITE); box(x + 6, y + 6, 1, 2, WHITE); box(x + 2, y + 3, 2, 1, WHITE); box(x + 9, y + 3, 2, 1, WHITE);
    } else {
        static const uint8_t SHAPE[4][7] = { { 0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41 }, { 0x1C, 0x22, 0x41, 0x41, 0x41, 0x22, 0x1C },
            { 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7F }, { 0x08, 0x14, 0x14, 0x22, 0x22, 0x41, 0x7F } };
        const C xbox[] = { GREEN, { 255, 104, 104, 255 }, { 110, 168, 255, 255 }, GOLD };
        const C shape[] = { { 140, 180, 255, 255 }, { 255, 116, 116, 255 }, { 246, 150, 214, 255 }, { 96, 220, 176, 255 } };
        static const int HALF[] = { 2, 4, 5, 5, 6, 6, 6, 6, 6, 5, 5, 4, 2 };
        for (int k = 0; k < 13; k++) { box(x + 6 - HALF[k], y - 3 + k, HALF[k] * 2 + 1, 1, DIM); if (k && k < 12) box(x + 7 - HALF[k], y - 3 + k, HALF[k] * 2 - 1, 1, COAL); }
        if (s_style == PLAYSTATION) { for (int v = 0; v < 7; v++) for (int u = 0; u < 7; u++) if (SHAPE[b][v] >> (6 - u) & 1) box(x + 3 + u, y + v, 1, 1, shape[b]); }
        else text(x + 4, y, (const char *[]){ "A", "B", "X", "Y" }[b], s_style == XBOX ? xbox[b] : WHITE);
    }
    return symbol_width(b);
}
typedef struct { int button; const char *key, *what; } Prompt;      /* key is NULL when only a controller has a shortcut */
static void prompts(int y, const Prompt *p, int n, C c)
{
    int total = 0, x;
    if (s_touch) return;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) x = (W - total + 18) / 2; else x = 0;
        for (int i = 0; i < n; i++) {
            if (!p[i].what || (!s_pad_on && !p[i].key)) continue;
            int w = s_pad_on ? symbol_width(p[i].button) : width(p[i].key) + 7;
            if (pass) { if (s_pad_on) symbol(x, y, p[i].button); else key_cap(x, y, p[i].key); text(x + w + 5, y, p[i].what, c); }
            x += w + 5 + width(p[i].what) + 18;
        }
        total = x;
    }
}

/* ---- files ---- */
static uint32_t crc_file(const char *path)
{
    static uint32_t table[256]; uint8_t buf[65536]; uint32_t crc = ~0u; size_t n;
    if (!table[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1; table[i] = c; }
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) for (size_t i = 0; i < n; i++) crc = crc >> 8 ^ table[(crc ^ buf[i]) & 255];
    fclose(f);
    return ~crc;
}
static int ends(const char *s, const char *end) { size_t a = strlen(s), b = strlen(end); return a >= b && !strcasecmp(s + a - b, end); }
static int rom_like(const char *s) { return ends(s, ".bin") || ends(s, ".md") || ends(s, ".gen") || ends(s, ".smd") || ends(s, ".zip") || ends(s, ".7z"); }

enum { DIR_UP, DIR_IN, ROM_GOOD, ROM_HOCKEY, ROM_ZIP, ROM_OTHER };
typedef struct { char path[PATH], label[256]; int kind, game; } File;
#define FILES 400
static File s_files[FILES]; static int s_files_n, s_scroll, s_browsing;
static char s_folder[PATH];

static void add_file(const char *path, const char *label, int only_good)
{
    struct stat st; File f = { .kind = ROM_OTHER, .game = -1 };
    if (s_files_n >= FILES || stat(path, &st) || !S_ISREG(st.st_mode)) return;
    for (int g = 0; g < GAMES_N; g++) if (st.st_size == GAMES[g].size && crc_file(path) == GAMES[g].crc) { f.kind = ROM_GOOD; f.game = g; }
    if (f.kind != ROM_GOOD) {
        char head[0x200] = {0}; FILE *in = fopen(path, "rb");
        if (in) { if (fread(head, 1, sizeof head - 1, in)) {} fclose(in); }
        if (ends(path, ".zip") || ends(path, ".7z")) f.kind = ROM_ZIP;
        else if (!memcmp(head + 0x100, "SEGA", 4)) {
            char title[49] = {0};
            for (int i = 0; i < 48; i++) title[i] = (char)toupper((unsigned char)head[0x150 + i]);
            if (strstr(title, "NHL") || strstr(title, "HOCKEY")) f.kind = ROM_HOCKEY;
        }
        if (only_good && f.kind != ROM_HOCKEY) return;
    }
    snprintf(f.path, sizeof f.path, "%s", path); snprintf(f.label, sizeof f.label, "%s", label);
    s_files[s_files_n++] = f;
}
static int by_kind(const void *a, const void *b)
{
    static const int rank[] = { 0, 3, 1, 2, 4, 5 };
    const File *x = a, *y = b;
    return rank[x->kind] != rank[y->kind] ? rank[x->kind] - rank[y->kind] : strcasecmp(x->label, y->label);
}
static int s_looked;
static void look_in(const char *dir, int depth)
{
    DIR *d = opendir(dir); struct dirent *e;
    if (!d) return;
    while ((e = readdir(d)) && s_looked < 20000) {
        char path[PATH]; struct stat st;
        if (e->d_name[0] == '.' || snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path || lstat(path, &st)) continue;
        s_looked++;
        if (S_ISDIR(st.st_mode)) {
            if (depth > 0 && strcmp(path, s_home) && strcmp(e->d_name, "node_modules")) look_in(path, depth - 1);
        } else if (rom_like(e->d_name) && !ends(e->d_name, ".zip") && !ends(e->d_name, ".7z")) add_file(path, e->d_name, 1);
    }
    closedir(d);
}
static void find_roms(void)
{
    static const char *const places[] = { "Downloads", "Documents", "Desktop", "Games", "ROMs", "roms", "Emulation" };
    const char *home = getenv("HOME"); char path[PATH];
    s_files_n = s_scroll = s_browsing = s_looked = 0;
    if (PHONE) return;      /* Android only shows us files that are picked */
    snprintf(path, sizeof path, "%s/..", s_home); look_in(path, 0); look_in(s_home, 0);
    for (int i = 0; home && i < LEN(places); i++) { snprintf(path, sizeof path, "%s/%s", home, places[i]); look_in(path, 4); }
    qsort(s_files, (size_t)s_files_n, sizeof *s_files, by_kind);
    for (int i = 1; i < s_files_n; i++) {       /* the same file can turn up twice, through "Documents" and next to us */
        char a[PATH], b[PATH];
        for (int j = 0; j < i; j++) if (realpath(s_files[i].path, a) && realpath(s_files[j].path, b) && !strcmp(a, b)) {
            memmove(&s_files[i], &s_files[i + 1], (size_t)(s_files_n - i - 1) * sizeof *s_files); s_files_n--; i--; break;
        }
    }
}
static void open_folder(const char *dir)
{
    char path[PATH]; struct dirent *e; struct stat st; DIR *d;
    if (!realpath(dir, path) || !(d = opendir(path))) return;
    snprintf(s_folder, sizeof s_folder, "%s", path);
    s_files_n = s_scroll = 0; s_browsing = 1;
    if (strcmp(s_folder, "/")) { File *f = &s_files[s_files_n++]; memset(f, 0, sizeof *f); f->kind = DIR_UP; snprintf(f->path, sizeof f->path, "%.4000s/..", s_folder); strcpy(f->label, "Up one folder"); }
    while ((e = readdir(d)) && s_files_n < FILES) {
        if (e->d_name[0] == '.' || snprintf(path, sizeof path, "%s/%s", s_folder, e->d_name) >= (int)sizeof path || stat(path, &st)) continue;
        if (S_ISDIR(st.st_mode)) { File *f = &s_files[s_files_n++]; memset(f, 0, sizeof *f); f->kind = DIR_IN; f->game = -1; snprintf(f->path, sizeof f->path, "%s", path); snprintf(f->label, sizeof f->label, "%s/", e->d_name); }
        else if (rom_like(e->d_name)) add_file(path, e->d_name, 0);
    }
    closedir(d);
    qsort(s_files, (size_t)s_files_n, sizeof *s_files, by_kind);
}

static void check_games(void)
{
    for (int g = 0; g < GAMES_N; g++) {
        char path[PATH + 64], cmd[PATH * 2];
        snprintf(path, sizeof path, "%s/data/%s/rom.bin", s_home, GAMES[ROM_OF(g)].id);
        if (g == PWHL && !READY_MADE) { s_state[g] = NO_ROM; continue; }       /* converted code can't be given other teams */
        if (access(path, R_OK)) { s_state[g] = NO_ROM; continue; }
        if (READY_MADE) { s_state[g] = READY; continue; }
        snprintf(path, sizeof path, "%s/data/%s/NHL94", s_home, GAMES[g].id);
        if (access(path, X_OK)) { s_state[g] = NOT_BUILT; continue; }
        snprintf(cmd, sizeof cmd, "./build_linux.sh --check %s", GAMES[g].id);
        s_state[g] = system(cmd) == 0 ? READY : OUTDATED;
    }
    if (s_cart) return;
    for (int g = 0; g < PWHL && !s_cart; g++) { char path[PATH + 64]; snprintf(path, sizeof path, "%s/data/%s/rom.bin", s_home, GAMES[g].id); cart_open(path); }
    if (s_cart) { make_font(); make_scenes(); }       /* from now on, everything looks like the real thing */
}

/* ---- settings, shared by both games ---- */
typedef struct { const char *file, *section, *key, *label; int value, count; const char *const *names; const char *help; } Setting;
static const char *const ONOFF[] = { "Off", "On" };
static const char *const WIDE[] = { "Off (4:3)", "16:9", "Full rink", "21:9" };
static const char *const ANIM[] = { "Original", "Dither", "Drawn" };
static const char *const SMOOTH[] = { "Off", "120 Hz", "144 Hz", "Match display" };
static const char *const FLOORS[] = { "Original", "Gray" };
static const char *const RINKS[] = { "Original", "HD" };
static const char *const PLAYERS[] = { "Original", "Smooth 3x" };
static const char *const SCALES[] = { "1x", "2x", "3x", "4x", "5x", "6x" };
static const char *const VOLUMES[] = { "0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%" };
#define GAME_INI "nhl94_dev.ini"
#define ENGINE_INI "settings.ini"
static Setting s_set[] = {
    { ENGINE_INI, "video", "fullscreen", "Fullscreen", 0, 2, ONOFF, "Starts in fullscreen. F11 switches it any time." },
    { ENGINE_INI, "video", "window_scale", "Window size", 2, 6, SCALES, "How big the window starts, when it isn't fullscreen." },
    { ENGINE_INI, "audio", "volume", "Volume", 10, 11, VOLUMES, "Music, crowd and organ." },
    { GAME_INI, "", "Widescreen", "Widescreen", 1, 4, WIDE, "Shows more of the rink and stands. The game itself plays exactly the same." },
    { GAME_INI, "", "Anim in-between", "Animation", 2, 3, ANIM, "Drawn adds new drawings between the originals, for smoother skating, turns and shots." },
    { GAME_INI, "", "Smooth motion", "High refresh rate", 0, 4, SMOOTH, "For monitors faster than 60 Hz. Doesn't work together with the HD rink or smooth players." },
    { GAME_INI, "", "HUD at edges", "Score at the edges", 1, 2, ONOFF, "Moves the clock and score out to the corners in widescreen." },
    { GAME_INI, "", "Unlimited sprites", "No flicker", 1, 2, ONOFF, "The console could only show so many players in a row. This lifts the limit." },
    { GAME_INI, "", "Rink style", "Rink", 0, 2, RINKS, "HD is a redrawn rink in higher resolution, made for the original game." },
    { GAME_INI, "", "Player sprites", "Players", 0, 2, PLAYERS, "Smooth 3x rounds off the players' pixels." },
    { GAME_INI, "", "Box floors", "Bench floors", 1, 2, FLOORS, "Floors of the benches and penalty boxes. The cartridge shows the ice color there." },
};
#define SETTINGS_N LEN(s_set)

/* Finds a key's line in an ini file's text. Sections are optional. */
static char *ini_find(char *all, const char *section, const char *key)
{
    char now[64] = ""; char *p = all; size_t k = strlen(key);
    while (*p) {
        char *line = p, *end = strchr(p, '\n'); p = end ? end + 1 : p + strlen(p);
        while (*line == ' ') line++;
        if (*line == '[') { sscanf(line, "[%63[^]]", now); continue; }
        if (!strcmp(now, section) && !strncmp(line, key, k)) { char *eq = line + k; while (*eq == ' ') eq++; if (*eq == '=') return eq + 1; }
    }
    return NULL;
}
static char *slurp(const char *path)
{
    char *s = calloc(1, 65536); FILE *f = fopen(path, "r");
    if (f) { if (fread(s, 1, 60000, f)) {} fclose(f); }
    return s;
}
static void load_settings(void)
{
    for (int g = GAMES_N - 1; g >= 0; g--) for (int i = 0; i < SETTINGS_N; i++) {
        char path[PATH + 64]; Setting *s = &s_set[i];
        snprintf(path, sizeof path, "%s/data/%s/%s", s_home, GAMES[g].id, s->file);
        char *all = slurp(path), *at = ini_find(all, s->section, s->key);
        if (at) {
            int v = atoi(at);
            if (!strcmp(s->key, "volume")) v = (v + 5) / 10; else if (!strcmp(s->key, "window_scale")) v--; else if (!strcmp(s->key, "fullscreen")) v = v > 0;
            if (v >= 0 && v < s->count) s->value = v;
        } else if (!strcmp(s->key, "window_scale") && g == GAMES_N - 1) s->value = 1;
        free(all);
    }
}
static void save_setting(const Setting *s)
{
    int v = !strcmp(s->key, "volume") ? s->value * 10 : !strcmp(s->key, "window_scale") ? s->value + 1 : s->value;
    for (int g = 0; g < GAMES_N; g++) {
        char path[PATH + 64], dir[PATH + 32];
        snprintf(dir, sizeof dir, "%s/data/%s", s_home, GAMES[g].id); mkdir(dir, 0755);
        snprintf(path, sizeof path, "%s/%s", dir, s->file);
        char *all = slurp(path), *at = ini_find(all, s->section, s->key); FILE *f = fopen(path, "w");
        if (f) {
            if (at) { char *rest = at + strcspn(at, "\n"); fprintf(f, "%.*s%d%s", (int)(at - all), all, v, rest); }
            else if (*s->section) {
                char head[80]; snprintf(head, sizeof head, "[%s]\n", s->section); char *in = strstr(all, head);
                if (in) { in += strlen(head); fprintf(f, "%.*s%s = %d\n%s", (int)(in - all), all, s->key, v, in); }
                else fprintf(f, "%s%s%s = %d\n", all, head, s->key, v);
            } else fprintf(f, "%s%s=%d\n", all, s->key, v);
            fclose(f);
        }
        free(all);
    }
}

/* ---- building and playing ---- */
static pid_t s_job; static int s_job_out = -1, s_job_game, s_then_play, s_failed; static FILE *s_job_log;
static float s_progress; static char s_step[120], s_tail[6][100], s_line[2048]; static int s_line_n; static Uint32 s_job_start;

static void note(const char *s, C c) { snprintf(s_note, sizeof s_note, "%s", s); s_note_colour = c; }

/* When there's nothing to build. Keeps a copy of the ROM. */
static void add_rom(int g, const char *rom)
{
    char dir[PATH + 32], to[PATH + 64], buf[65536], t[160]; size_t n; int fine = 0;
    snprintf(dir, sizeof dir, "%s/data/%s", s_home, GAMES[g].id); mkdir(dir, 0755);
    snprintf(to, sizeof to, "%s/new.bin", dir);
    FILE *in = rom ? fopen(rom, "rb") : NULL, *out = in ? fopen(to, "wb") : NULL;
    if (out) { fine = 1; while ((n = fread(buf, 1, sizeof buf, in)) > 0) fine &= fwrite(buf, 1, n, out) == n; fine &= !fclose(out); }
    if (in) fclose(in);
    if (fine && crc_file(to) == GAMES[g].crc) { snprintf(buf, sizeof buf, "%s/rom.bin", dir); fine = !rename(to, buf); } else { fine = 0; unlink(to); }
    snprintf(t, sizeof t, fine ? "%s is ready to play." : "%s couldn't be copied. Is the storage full?", GAMES[g].name);
    note(t, fine ? GREEN : RED); check_games(); if (fine) first_pictures();
}

static void start_build(int g, const char *rom, int then_play)
{
    int fd[2]; char own[PATH + 64], log[PATH + 32];
    if (READY_MADE) { add_rom(g, rom); return; }
    if (s_job || pipe(fd)) return;
    if (!rom) { snprintf(own, sizeof own, "%s/data/%s/rom.bin", s_home, GAMES[g].id); rom = own; }
    s_job = fork();
    if (!s_job) {
        setpgid(0, 0); dup2(fd[1], 1); dup2(fd[1], 2); close(fd[0]); close(fd[1]);
        execl("/bin/bash", "bash", "./build_linux.sh", rom, (char *)NULL); _exit(127);
    }
    close(fd[1]); fcntl(fd[0], F_SETFL, O_NONBLOCK);
    s_job_out = fd[0]; s_job_game = g; s_then_play = then_play; s_failed = 0; s_progress = 0.01f; s_line_n = 0; s_job_start = SDL_GetTicks();
    memset(s_tail, 0, sizeof s_tail); strcpy(s_step, "Starting"); s_note[0] = 0;
    snprintf(log, sizeof log, "%s/data/build.log", s_home); s_job_log = fopen(log, "w");
}
static void read_progress(const char *line)
{
    int n, m, pct; const char *p;
    if (!*line) return;
    memmove(s_tail[0], s_tail[1], sizeof s_tail - sizeof s_tail[0]); snprintf(s_tail[5], sizeof s_tail[5], "%s", line);
    if (!strncmp(line, "[2/4] Prep", 10)) { strcpy(s_step, "Getting the engine (downloads it the first time)"); s_progress = 0.03f; }
    else if (!strncmp(line, "[3/4] Conv", 10)) { strcpy(s_step, "Getting ready to convert"); s_progress = 0.20f; }
    else if (!strncmp(line, "[4/4] Comp", 10)) { strcpy(s_step, "Converting the game's code"); s_progress = 0.22f; }
    else if (sscanf(line, "[%d/%d]", &n, &m) == 2 && m > 4) {
        s_progress = 0.22f + 0.78f * (float)n / (float)m;
        if (strstr(line, "part") || strstr(line, "Linking")) strcpy(s_step, "Building the game");
    } else if ((p = strstr(line, "Receiving objects:")) && sscanf(p, "Receiving objects: %d", &pct) == 1) s_progress = 0.03f + 0.15f * (float)pct / 100;
}
static void play(int g);
static void tend_build(void)
{
    char buf[4096]; ssize_t n;
    if (!s_job) return;
    while ((n = read(s_job_out, buf, sizeof buf)) > 0) {
        if (s_job_log) fwrite(buf, 1, (size_t)n, s_job_log);
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n' || buf[i] == '\r') { s_line[s_line_n] = 0; read_progress(s_line); s_line_n = 0; }
            else if (s_line_n < (int)sizeof s_line - 1) s_line[s_line_n++] = buf[i];
        }
    }
    int status;
    if (waitpid(s_job, &status, WNOHANG) != s_job) return;
    if (s_line_n) { s_line[s_line_n] = 0; read_progress(s_line); }
    s_job = 0; close(s_job_out); if (s_job_log) fclose(s_job_log);
    s_job_log = NULL; check_games(); load_settings();
    if (WIFEXITED(status) && !WEXITSTATUS(status)) {
        char t[160]; snprintf(t, sizeof t, "%s is ready to play.", GAMES[s_job_game].name); note(t, GREEN);
        if (s_then_play) play(s_job_game);
    } else s_failed = 1;
}
static void stop_build(void) { if (s_job) { kill(-s_job, SIGTERM); waitpid(s_job, NULL, 0); s_job = 0; close(s_job_out); if (s_job_log) fclose(s_job_log); s_job_log = NULL; note("Stopped. It picks up where it left off next time.", GOLD); check_games(); } }

static int s_dir_x, s_dir_y;
/* ---- the PWHL's logos and photos, which come by themselves the first time ---- */
static pid_t s_pictures; static int s_pictures_out = -1;
static void stop_pictures(void) { if (PHONE) java("stopPictures", ""); else if (s_pictures) kill(-s_pictures, SIGTERM); }
static void get_pictures(int asked)
{
    if (s_getting >= 0) return;
    if (PHONE) { s_getting = s_to_get = 0; java("getPictures", asked ? "asked" : ""); return; }
    char self[PATH], dir[PATH + 32]; ssize_t n = readlink("/proc/self/exe", self, sizeof self - 16); int fd[2]; if (n <= 0 || pipe(fd)) return;
    self[n] = 0; strcpy(strrchr(self, '/'), "/pictures");
    snprintf(dir, sizeof dir, "%s/data/pwhl", s_home); mkdir(dir, 0755); strcat(dir, "/roster");
    s_pictures = fork();
    if (!s_pictures) {
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);       /* it ends with the launcher, whatever way that ends */
#endif
        setpgid(0, 0); dup2(fd[1], 1); close(fd[0]); close(fd[1]); execl(self, self, dir, (char *)NULL); _exit(127); }
    close(fd[1]); if (s_pictures < 0) { s_pictures = 0; close(fd[0]); return; }
    fcntl(fd[0], F_SETFL, O_NONBLOCK); fcntl(fd[0], F_SETFD, FD_CLOEXEC); s_pictures_out = fd[0]; s_getting = s_to_get = 0;
}
static void first_pictures(void)
{
    char done[PATH + 48]; snprintf(done, sizeof done, "%s/data/pwhl/roster/pictures.done", s_home);
    if (s_state[PWHL] == READY && access(done, F_OK)) get_pictures(0);
}
/* The logos on the scoreboard: the twelve teams' and then the league's, each made small from the copy the game uses. */
enum { LOGOS = 13, LEAGUE = 12, LOGO = 24, BADGE = 16 };
static struct { SDL_Texture *t; int w, h; } s_logo[LOGOS];
static int s_logos_seen;            /* how many have been looked for. One a frame, so that nothing stalls. */

/* A plain background is taken away, from the edges in. */
static void clear_background(uint8_t *px, int w, int h)
{
    const uint8_t back[4] = { px[0], px[1], px[2], px[3] }; int *todo = malloc((size_t)(w * h) * sizeof *todo), n = 0;
    #define VISIT(i) do { uint8_t *q = px + (size_t)(i) * 4; if (q[3] && abs(q[0] - back[0]) + abs(q[1] - back[1]) + abs(q[2] - back[2]) < 40) { q[3] = 0; todo[n++] = (i); } } while (0)
    if (todo && back[3] > 200) {
        for (int x = 0; x < w; x++) { VISIT(x); VISIT((h - 1) * w + x); }
        for (int y = 0; y < h; y++) { VISIT(y * w); VISIT(y * w + w - 1); }
        while (n) { int i = todo[--n], x = i % w; if (x) VISIT(i - 1); if (x < w - 1) VISIT(i + 1); if (i >= w) VISIT(i - w); if (i < (h - 1) * w) VISIT(i + w); }
    }
    #undef VISIT
    free(todo);
}
static void next_logo(void)
{
    static const char *const NAME[LOGOS] = { "BOS", "DET", "HAM", "MIN", "MTL", "NY", "OTT", "SJ", "SEA", "TOR", "VAN", "VGS", "PWHL" };
    if (s_logos_seen >= LOGOS) return;
    int k = s_logos_seen++, w, h, c, size = k == LEAGUE ? BADGE : LOGO, in = k == LEAGUE ? 0 : 1; char path[PATH + 64]; uint8_t *px = NULL;
    if (s_logo[k].t) return;
    for (int i = 0; i < 2 && !px; i++) { snprintf(path, sizeof path, "%s/data/pwhl/roster/logos/%s.%s", s_home, NAME[k], i ? "jpg" : "png"); if (stbi_info(path, &w, &h, &c) && w <= 4096 && h <= 4096) px = stbi_load(path, &w, &h, &c, 4); }
    if (!px) return;
    clear_background(px, w, h);
    int x0 = w, x1 = 0, y0 = h, y1 = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (px[((size_t)y * w + x) * 4 + 3] > 60) { if (x < x0) x0 = x; if (x >= x1) x1 = x + 1; if (y < y0) y0 = y; if (y >= y1) y1 = y + 1; }
    if (x1 > x0 && y1 > y0) {
        int iw = x1 - x0, ih = y1 - y0, most = iw > ih ? iw : ih, room = size - 2 * in, ow = SDL_max(1, (iw * room + most / 2) / most), oh = SDL_max(1, (ih * room + most / 2) / most);
        uint32_t out[LOGO][LOGO] = { { 0 } };
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {        /* the average of what each pixel covers */
            int ax = x0 + x * iw / ow, bx = SDL_max(ax + 1, x0 + (x + 1) * iw / ow), ay = y0 + y * ih / oh, by = SDL_max(ay + 1, y0 + (y + 1) * ih / oh); uint64_t sum[4] = { 0 };
            for (int v = ay; v < by; v++) for (int u = ax; u < bx; u++) { const uint8_t *q = px + ((size_t)v * w + u) * 4; for (int i = 0; i < 3; i++) sum[i] += q[i] * q[3]; sum[3] += q[3]; }
            uint64_t alpha = sum[3] / (uint64_t)((bx - ax) * (by - ay));
            if (alpha > (k == LEAGUE ? 20 : 110)) out[y + in][x + in] = (uint32_t)((k == LEAGUE ? alpha : 255) << 24 | (sum[0] / sum[3]) << 16 | (sum[1] / sum[3]) << 8 | sum[2] / sum[3]);
        }
        /* a light edge around the teams', because half of them are navy or black and the scoreboard is too */
        if (in) for (int y = 0; y < oh + 2; y++) for (int x = 0; x < ow + 2; x++) if (!out[y][x]) {
            #define SOLID(a, b) ((a) >= 0 && (a) < LOGO && (b) >= 0 && (b) < LOGO && out[b][a] && out[b][a] != 0xFFD9D9DAu)
            if (SOLID(x - 1, y) || SOLID(x + 1, y) || SOLID(x, y - 1) || SOLID(x, y + 1)) out[y][x] = 0xFFD9D9DAu;
            #undef SOLID
        }
        s_logo[k].w = ow + 2 * in; s_logo[k].h = oh + 2 * in; SDL_UpdateTexture(see_through(&s_logo[k].t, LOGO, LOGO), NULL, out, sizeof *out);
    }
    stbi_image_free(px);
}
static void logo_at(int k, int x, int y, int size) { SDL_RenderCopy(s_draw, s_logo[k].t, &(SDL_Rect){ 0, 0, s_logo[k].w, s_logo[k].h }, &(SDL_Rect){ x + (size - s_logo[k].w) / 2, y + (size - s_logo[k].h) / 2, s_logo[k].w, s_logo[k].h }); }
/* All the logos there are in a row on the scoreboard's panel, over a line of text. */
static int team_logos(const char *s, C c)
{
    int n = 0; for (int i = 0; i < LEAGUE; i++) n += s_logo[i].t != NULL;
    if (!n) return 0;
    for (int i = 0, x = (W - n * (LOGO + 1)) / 2; i < LEAGUE; i++) if (s_logo[i].t) { logo_at(i, x, PANEL_Y + 2, LOGO); x += LOGO + 1; }
    big_centred(0, W, PANEL_Y + 2 + LOGO + 3, s, c); return 1;
}
static void pictures_news(const char *name)         /* from Pictures.java or pictures.cpp */
{
    int a = 0, b = 0; char t[120];
    if (sscanf(name, "/pictures-%d-of-%d.getting", &a, &b) == 2) { if (a > s_getting || !a) s_getting = a; s_to_get = b; return; }
    s_getting = -1; s_logos_seen = 0;       /* there may be new ones */
    if (strstr(name, "stopped")) note("Stopped. What came is kept.", GOLD);
    else if (strstr(name, "waiting")) note("The PWHL logos and photos will come on Wi-Fi. To get them now, open ROM Files.", GOLD);
    else if (strstr(name, "no-curl")) note("To get the PWHL logos and photos, install curl.", GOLD);
    else if (sscanf(name, "/pictures-%d-missing-%d.got", &a, &b) != 2 || !a) note("The PWHL logos and photos didn't come. Are you online? They'll be tried again next time.", GOLD);
    else { if (b) snprintf(t, sizeof t, "The PWHL logos and photos are in. %d players don't have a photo.", b); else snprintf(t, sizeof t, "The PWHL logos and photos are in."); note(t, GREEN); }
}
static void tend_pictures(void)
{
    static char line[200]; static int n; char c; ssize_t got;
    if (!s_pictures) return;
    while ((got = read(s_pictures_out, &c, 1)) == 1) { if (c != '\n') { if (n < (int)sizeof line - 1) line[n++] = c; continue; } line[n] = 0; n = 0; pictures_news(line); }
    if (got < 0) return;            /* nothing new yet */
    close(s_pictures_out); waitpid(s_pictures, NULL, 0); s_pictures = 0; n = 0;
    if (s_getting >= 0) pictures_news("/pictures-stopped.got");
}

static void play(int g)
{
    if (s_state[g] != READY) { start_build(g, NULL, 1); return; }
    char own[PATH + 32]; snprintf(own, sizeof own, "%s/data/%s", s_home, GAMES[g].id); mkdir(own, 0755);
    if (PHONE) { java("play", GAMES[g].id); return; }
    pid_t p = fork();
    if (!p) {
        char dir[PATH + 32]; snprintf(dir, sizeof dir, "%s/data/%s", s_home, GAMES[g].id);
        if (chdir(dir)) _exit(1);
        int log = open("game.log", O_WRONLY | O_CREAT | O_TRUNC, 0644); dup2(log, 1); dup2(log, 2);
        setenv("NHL94_LAUNCHER", "1", 1);      /* its menu says "Quit to launcher" */
        if (s_player) {
            char rom[PATH + 48]; snprintf(rom, sizeof rom, "%s/data/%s/rom.bin", s_home, GAMES[ROM_OF(g)].id);
            if (g == PWHL) setenv("NHL94_LEAGUE", "pwhl", 1); else unsetenv("NHL94_LEAGUE");
            setenv("GENESIS_USER_DIR", dir, 1); execl(s_player, s_player, rom, "--no-launcher", (char *)NULL); _exit(127);
        }
        execl("./NHL94", "./NHL94", "rom.bin", "--no-launcher", (char *)NULL); _exit(127);
    }
    if (p < 0) return;
    int status = 0; Uint32 began = SDL_GetTicks();
    SDL_HideWindow(s_window);
    while (waitpid(p, &status, WNOHANG) != p) { SDL_PumpEvents(); SDL_Delay(50); }
    SDL_ShowWindow(s_window); SDL_RaiseWindow(s_window); SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    s_dir_x = s_dir_y = 0; find_pads();      /* controllers may have come or gone meanwhile */
    load_settings();        /* they may have been changed in the game's own menu */
    if (!WIFEXITED(status) || WEXITSTATUS(status) || SDL_GetTicks() - began < 1500) {
        char t[200]; snprintf(t, sizeof t, "The game closed unexpectedly. Details are in data/%s/game.log", GAMES[g].id); note(t, RED);
    } else note("", WHITE);
}

/* ---- pages: a main menu on the scoreboard, and three screens behind it, all laid out like the game's own ---- */
enum { HOME, ROMS, SETTINGS, HELP };
enum { ID_BACK = 1, ID_PREV, ID_NEXT, ID_ROW = 1000 };
enum { TO_ROMS = GAMES_N, TO_SETTINGS, TO_HELP, TO_QUIT };          /* the main menu, after a row for each game */
#define FIRST_SET (PHONE ? 2 : 0)       /* fullscreen and window size mean nothing on a phone */
#define SET_ROWS (SETTINGS_N - FIRST_SET + !PHONE)                  /* with the applications menu at the end */
#define HELP_PAGES 3
static const char *const SHORT[GAMES_N] = { "NHL '94", "NHL 2026", "PWHL" };
static int s_page, s_sel, s_help;

static int lead(void) { return s_browsing ? 1 : 2; }                /* commands above the files */
static int rows(void) { return s_page == HOME ? TO_QUIT + !PHONE : s_page == SETTINGS ? SET_ROWS : s_page == ROMS ? (PHONE ? 2 : lead() + s_files_n) : 1; }
static int shown(void) { return s_page == SETTINGS && PHONE ? 9 : 8; }
static void choose(int row)
{
    int n = rows(), most = shown(); s_sel = row < 0 ? 0 : row >= n ? n - 1 : row;
    if (s_sel < s_scroll) s_scroll = s_sel; if (s_sel >= s_scroll + most) s_scroll = s_sel - most + 1;
}
static void go(int page)
{
    static int home_sel; if (s_page == HOME) home_sel = s_sel;
    s_page = page; s_scroll = s_help = 0; choose(page == HOME ? home_sel : page == ROMS && !PHONE && s_files_n ? lead() : 0);
}

/* The tall letters of the scoreboard's signs: capitals and digits, all 16 wide but I and 1. Without the cartridge, the menu's letters. */
static void tall(int x, int w, int y, const char *s, int lit)
{
    for (int pass = 0, at = 0; pass < 2; pass++) {
        if (pass) at = x + (w - at) / 2;
        for (const char *p = s; *p; p++) {
            int i = *p >= 'A' && *p <= 'Z' ? (*p - 'A') * 2 - (*p > 'I') : *p >= '0' && *p <= '9' ? 51 + (*p - '0') * 2 - (*p > '1') : -1, n = *p == ' ' || *p == 'I' || *p == '1' ? 8 : 16;
            if (pass && i >= 0) { SDL_SetTextureColorMod(s_letters, lit ? 255 : 130, lit ? 255 : 130, lit ? 255 : 130); SDL_RenderCopy(s_draw, s_letters, &(SDL_Rect){ i * 8, 0, n, 16 }, &(SDL_Rect){ at, y, n, 16 }); }
            at += n;
        }
    }
}
/* One of the scoreboard's signs on its own, hanging from the top of another screen. */
static void plate(int x, const char *s, C top, C bottom)
{
    if (s_cart) SDL_RenderCopy(s_draw, s_plate, NULL, &(SDL_Rect){ x - 4, 0, 96, 29 }); else metal(x, 5, SIGN_W, SIGN_H);
    box(x, 5, SIGN_W, 8, top); box(x, 13, SIGN_W, 8, bottom); if (wide(s) < 84) big_centred(x, SIGN_W, 9, s, WHITE); else { centred(x + 1, SIGN_W, 10, s, BLACK); centred(x, SIGN_W, 9, s, WHITE); }
}
static void arrow(int x, int y, int up) { for (int k = 0; k < 4; k++) box(x + (up ? 3 - k : k), y + k, (up ? k : 3 - k) * 2 + 1, 1, WHITE); }

/* The scoreboard hangs from the roof, with a sign for each game. lit is the game being talked about, or -1 for all of them. */
static const C TEAM[GAMES_N][2] = { { { 219, 36, 36, 255 }, { 146, 0, 0, 255 } }, { { 36, 73, 219, 255 }, { 0, 36, 146, 255 } }, { { 128, 64, 200, 255 }, { 84, 30, 146, 255 } } };
static void scoreboard(int lit, const char *clock)
{
    static const char *const STATE[] = { "NO ROM", "BUILD", "UPDATE", "READY" }, *const TALL[GAMES_N] = { "NHL 94", "NHL 26", "PWHL" }; const C light[] = { DIM, GOLD, GOLD, GREEN };
    char t[4][16]; time_t now = time(NULL); const struct tm *at = localtime(&now);
    strftime(t[0], sizeof t[0], "%p", at); snprintf(t[1], sizeof t[1], "%s", clock); strftime(t[2], sizeof t[2], "%b", at); strftime(t[3], sizeof t[3], "%a", at); snprintf(t[3] + strlen(t[3]), 4, " %d", at->tm_mday);
    for (int i = 2; i < 4; i++) for (char *k = t[i]; *k; k++) if (*k >= 'a' && *k <= 'z') *k -= 32;
    if (!s_cart) {
        for (int i = 0; i < 2; i++) { box(70 + i * 241, 0, 1, 9, GRAY); box(74 + i * 241, 0, 1, 9, DARK); }
        metal(BOARD_X + 4, 12, W - 2 * (BOARD_X + 4), 82); box(BOARD_X + 4, 12, W - 2 * (BOARD_X + 4), 82, GRAY);
    }
    for (int g = 0; g < GAMES_N; g++) {
        int x = SIGN_X(g), on = lit < 0 || lit == g, state = s_state[g];
        if (!s_cart) { metal(x, SIGN_Y, SIGN_W, SIGN_H); metal(x + 22, 35, 44, 13); }
        box(x, SIGN_Y, SIGN_W, 8, on ? TEAM[g][0] : (C){ 73, 73, 73, 255 }); box(x, SIGN_Y + 8, SIGN_W, 8, on ? TEAM[g][1] : COAL);
        if (g == PWHL && s_logo[LEAGUE].t) { SDL_SetTextureAlphaMod(s_logo[LEAGUE].t, on ? 255 : 90); logo_at(LEAGUE, x + 2, SIGN_Y, BADGE); if (s_cart) tall(x + 20, 66, SIGN_Y + 1, TALL[g], on); else big_centred(x + 18, SIGN_W - 18, SIGN_Y + 5, SHORT[g], on ? WHITE : GRAY); }
        else if (s_cart) tall(x, SIGN_W, SIGN_Y + 1, TALL[g], on); else big_centred(x, SIGN_W, SIGN_Y + 5, SHORT[g], on ? WHITE : GRAY);
        centred(x + 22, 44, 38, STATE[state], light[state]);
    }
    if (!s_cart) metal(BOARD_X + 14, PANEL_Y + 3, W - 2 * (BOARD_X + 14), PANEL_H - 2);
    for (int i = 0; i < 2; i++) {
        int x = SIGN_X(i) + 76;
        if (!s_cart) metal(x, 39, 56, 11);
        else centred(x + 19, 18, 17, t[i * 2], SOFT);
        big_centred(x, 56, 41, t[i * 2 + 1], GOLD);
    }
}

/* Lines on the scoreboard's panel, in the big letters if it fits in three lines of those. */
static void panel(const char *const *say, const C *c, int n)
{
    char line[6][64]; C ink[6]; int lines = 0;
    for (int small = 0; small < 2; small++) {
        int most = small ? 50 : 37; lines = 0;
        for (int i = 0; i < n; i++) for (const char *s = say[i]; *s && lines < 6; lines++) {
            int take = (int)strlen(s);
            if (take > most) { take = most; while (take > 0 && s[take] != ' ') take--; if (!take) take = most; }
            snprintf(line[lines], sizeof *line, "%.*s", take, s); ink[lines] = c[i]; s += take; while (*s == ' ') s++;
        }
        if (lines > 3 && !small) continue;
        if (lines > 3) lines = 3;
        for (int i = 0, y = PANEL_Y + (PANEL_H + 3 - lines * 11) / 2 + 1; i < lines; i++, y += 11) { if (small) centred(0, W, y, line[i], ink[i]); else big_centred(0, W, y, line[i], ink[i]); }
        return;
    }
}
static void announce(const char *s, C c) { panel(&s, &c, 1); }

enum { MENU_Y = 100 };
static void draw_home(void)
{
    static const char *const DO[] = { "Add", "Build", "Update", "Play" };
    char t[96], clock[8]; time_t now = time(NULL); strftime(clock, sizeof clock, "%I:%M", localtime(&now)); int n = rows(), high = 66 / n, g = s_sel < GAMES_N && !s_touch ? s_sel : -1;
    const char *hour = clock[0] == '0' ? clock + 1 : clock;
    scene(ARENA);
    { int along = (int)(SDL_GetTicks() / 30 % 1500); if (along < W + 92) resurfacer(along, 177); }
    scoreboard(g, hour);
    /* by touch nothing is ever selected, so the PWHL's logos take turns with the text */
    if (s_touch && s_state[PWHL] == READY && s_getting < 0 && (!s_note[0] || strstr(s_note, "photos are in")) && SDL_GetTicks() / 6000 & 1 && team_logos(GAMES[PWHL].detail, WHITE)) {}
    else if (s_note[0]) announce(s_note, s_note_colour);
    else if (s_getting >= 0 && (g < 0 || g == PWHL)) { snprintf(t, sizeof t, "Getting the PWHL logos and photos: %d of %d. You can play meanwhile.", s_getting, s_to_get); announce(t, CYAN); }
    else if (g >= 0) {
        static const char *const NEED[] = { "Add your own ROM file to play it.", "Building it takes about 2 minutes.", "An update is ready to build.", NULL };
        const char *say[3] = { GAMES[g].detail, GAMES[g].more, t }; const C ink[3] = { WHITE, SOFT, s_state[g] == READY ? CYAN : GOLD };
        if (g == PWHL && !s_state[g]) say[2] = READY_MADE ? "Add your NHL '94 ROM to play it." : "Only in the AppImage and Android app.";
        else if (NEED[s_state[g]]) say[2] = NEED[s_state[g]];
        else if (PHONE) say[2] = "Select opens settings as you play";
        else snprintf(t, sizeof t, "%s opens settings as you play", s_pad_on ? s_style == NINTENDO ? "The - button" : "Select" : "The ` key");
        if (g != PWHL || s_state[g] != READY || !team_logos(GAMES[g].detail, WHITE)) panel(say, ink, 3);
    } else {
        static const char *const ABOUT[] = { "Add a game from your own ROM file.", "Widescreen, animation, sound and more. Changes nothing about how the game plays.", "Buttons, saving, and good things to know.", "See you next period." };
        announce(s_touch ? "Tap a game to play. While you play, MENU in the corner opens settings, and quits." : ABOUT[s_sel - GAMES_N], WHITE);
    }
    metal(104, MENU_Y, 176, n * high); box(104, MENU_Y, 176, n * high, COAL);
    for (int i = 0; i < n; i++) {
        int y = MENU_Y + i * high, on = i == s_sel && !s_touch;
        if (i < GAMES_N) snprintf(t, sizeof t, "%s %s", DO[s_state[i]], SHORT[i]); else snprintf(t, sizeof t, "%s", (const char *[]){ "ROM Files", "Settings", "How to Play", "Quit" }[i - GAMES_N]);
        if (on) box(108, y, 168, high, BLACK);
        letters(s_font, 8, 104 + (176 - wide(t)) / 2, y + (high - 7) / 2, t, on || s_touch ? WHITE : GRAY); spot(104, y, 176, high, ID_ROW + i);
    }
}

/* Over every screen but the first: the way back, and where you are. */
static void signs(const char *title, const C *c)
{
    if (s_pad_on) plate(88, "NHL '94", TEAM[0][0], TEAM[0][1]); else { plate(88, "Back", (C){ 73, 73, 73, 255 }, COAL); spot(80, 0, 104, 29, ID_BACK); }
    plate(208, title, c[0], c[1]);
}
/* The setup screen's frame: a title, a panel over the ice with rows in it, and a line of help underneath. */
static void setup(const char *title)
{
    scene(RINK); signs(title, TEAM[1]);
    if (s_cart) framed(s_panel, 6, 24, 34, 27, 316, 134); else metal(40, 33, 304, 122);
    SDL_RenderCopy(s_draw, s_scene[SHADE], &(SDL_Rect){ 40, 33, 304, 122 }, &(SDL_Rect){ 40, 33, 304, 122 });
}
static void help_line(const char *s, C c)
{
    metal(40, 165, 304, 22);
    if (s_note[0]) { s = s_note; c = s_note_colour; }
    wrapped(46, width(s) <= 292 ? 172 : 167, 292, s, c, 1);
}
static void more_arrows(int high) { if (s_scroll > 0) arrow(42, 35, 1); if (s_scroll + shown() < rows()) arrow(42, 33 + shown() * high - 7, 0); }

static void draw_settings(void)
{
    int high = PHONE ? 13 : 15; setup("Settings");
    for (int r = 0; r < shown() && r + s_scroll < rows(); r++) {
        int row = r + s_scroll, y = 34 + r * high, i = row + FIRST_SET, on = row == s_sel;
        big(54, y + (high - 7) / 2, i < SETTINGS_N ? s_set[i].label : "Applications menu", WHITE);
        if (on) cursor(204, y, 136, high);
        big(220, y + (high - 7) / 2, i < SETTINGS_N ? s_set[i].names[s_set[i].value] : "Add to it", on ? GOLD : WHITE);
        if (i < SETTINGS_N && (on || s_touch)) { shaded(210, y + (high - 7) / 2, "<", WHITE); shaded(330, y + (high - 7) / 2, ">", WHITE); }
        spot(40, y, 304, high, ID_ROW + row);
    }
    more_arrows(high);
    help_line(s_sel + FIRST_SET < SETTINGS_N ? s_set[s_sel + FIRST_SET].help : "Puts NHL '94 with your other apps, so you don't have to look for this file.", WHITE);
}

static void draw_roms(void)
{
    setup("ROM Files");
    if (PHONE) {
        int y = wrapped(56, 42, 272, "Choose the .bin or .md file, or a .zip with one in it. The app keeps its own copy.", WHITE, 0) + 5;
        for (int g = 0; g < PWHL; g++) { big(56, y, GAMES[g].name, WHITE); shaded(326 - width(s_state[g] ? "Added" : "Not added"), y, s_state[g] ? "Added" : "Not added", s_state[g] ? GREEN : SOFT); y += 13; }
        for (int i = 0; i < 2; i++) {
            char t[60] = "Choose a File"; int at = 104 + i * 27;
            if (i) { if (s_getting < 0) strcpy(t, "Get PWHL Photos"); else snprintf(t, sizeof t, "Stop: %d of %d", s_getting, s_to_get); }
            metal(100, at, 184, 20); box(100, at, 184, 20, COAL);
            if (i && s_getting >= 0 && s_to_get) box(100, at, 184 * s_getting / s_to_get, 20, (C){ 78, 36, 140, 255 });
            big_centred(100, 184, at + 6, t, WHITE); if (!s_touch && s_sel == i) cursor(100, at, 184, 20);
            spot(92, at - 3, 200, 26, ID_ROW + i);
        }
        help_line(s_getting >= 0 ? "Getting photos and logos from the league's website. You can play meanwhile." : s_sel && !s_touch ? "Gets the players' photos and team logos from the league's website." : "The app comes without any games or photos in it.", WHITE); return;
    }
    for (int r = 0; r < shown() && r + s_scroll < rows(); r++) {
        static const char *const TAG[] = { "", "", "Works", "Not yet", "Zip", "No" }; const C tag[] = { WHITE, WHITE, GREEN, GOLD, GOLD, SOFT };
        int row = r + s_scroll, y = 34 + r * 15, i = row - lead(), on = row == s_sel;
        if (i < 0) big(54, y + 4, s_browsing ? "Stop browsing" : row ? "Browse folders" : "Search this computer", s_cart ? WHITE : CYAN);
        else {
            const File *f = &s_files[i];
            big(54, y + 4, fitted(f->label, f->kind <= DIR_IN ? 34 : (268 - width(TAG[f->kind])) / 8), f->kind == ROM_GOOD || f->kind <= DIR_IN ? WHITE : SOFT);
            shaded(334 - width(TAG[f->kind]), y + 4, TAG[f->kind], tag[f->kind]);
        }
        if (on) cursor(48, y, 292, 15);
        spot(40, y, 304, 15, ID_ROW + row);
    }
    more_arrows(15);
    int i = s_sel - lead(); char t[160]; C c = WHITE;
    if (i < 0) snprintf(t, sizeof t, "%s", s_browsing ? "Goes back to the ROMs that were found." : s_sel ? "Look for the file yourself. You can also drop it on this window." : !s_files_n ? "No hockey ROMs in Downloads, Documents, Desktop or Games. Try browsing for yours." : "Looks in Downloads, Documents, Desktop and Games.");
    else if (s_files[i].kind == ROM_GOOD) { snprintf(t, sizeof t, "This is %s. It works.", GAMES[s_files[i].game].name); c = GREEN; }
    else if (s_files[i].kind == ROM_HOCKEY) snprintf(t, sizeof t, "A hockey ROM, but not a version that's supported yet.");
    else if (s_files[i].kind == ROM_ZIP) snprintf(t, sizeof t, "Unzip it first, then pick the .bin or .md file inside.");
    else if (s_files[i].kind == ROM_OTHER) snprintf(t, sizeof t, "This isn't one of the supported ROMs.");
    else snprintf(t, sizeof t, "In %s", fitted(s_folder, 44));
    help_line(t, c);
}

static void draw_help(void)
{
    static const char *const TITLE[HELP_PAGES] = { "Controls", "While You Play", "Good to Know" }; char t[128];
    scene(PATTERN);
    metal(36, 33, 312, 154); big_centred(36, 312, 39, TITLE[s_help], GOLD);
    text(46, 40, "<", s_help ? WHITE : DARK); text(332, 40, ">", s_help < HELP_PAGES - 1 ? WHITE : DARK);
    spot(36, 28, 156, 164, ID_PREV); spot(192, 28, 156, 164, ID_NEXT); signs("How to Play", TEAM[0]);
    if (s_help == 0) {
        static const struct { const char *what; int button; const char *key, *touch; } PAD[] = { { "Skate", B_DPAD, "Arrow keys", "Left side" }, { "A button", B_B, "Z", "A" },
            { "B: pass, switch player", B_A, "X", "B" }, { "C: shoot, burst, check", B_X, "C", "C" }, { "Pause and choose", B_START, "Enter", "Start" } };
        text(226, 55, "Controller", CYAN); text(292, 55, PHONE ? "Touch" : "Keys", CYAN);
        for (int i = 0; i < LEN(PAD); i++) { int y = 72 + i * 22; big(46, y, PAD[i].what, WHITE); symbol(240 - symbol_width(PAD[i].button) / 2 + 12, y, PAD[i].button); text(284, y, PHONE ? PAD[i].touch : PAD[i].key, WHITE); }
    } else if (s_help == 1) {
        static const char *const KEYS[][2] = { { "`", "Settings. Freezes the game" }, { "F11", "Fullscreen on or off" }, { "Tab", "Hold to speed the game up" }, { "Esc", "Back to this menu" } };
        int y = 60; symbol(46, y, B_SELECT); big(104, y, PHONE ? "Settings, and quitting" : "Settings, and quitting", WHITE); y += 17;
        symbol(46, y, B_LB); symbol(70, y, B_RB); big(104, y, "Save, and go back to it", WHITE); y += 17;
        symbol(46, y, B_SELECT); symbol(92, y, B_RB); big(120, y, "All your saved places", WHITE); y += 20;
        if (PHONE) { key_cap(46, y, "Menu"); big(104, y, "Same as Select, by touch", WHITE); wrapped(46, y + 20, 292, "The buttons on the screen hide when you use a controller, and come back when you touch the screen.", SOFT, 0); }
        else for (int i = 0; i < LEN(KEYS); i++, y += 17) { key_cap(46, y, KEYS[i][0]); big(104, y, KEYS[i][1], WHITE); }
    } else {
        int y = wrapped(46, 58, 292, "Settings never change how the game plays. Rules, physics and AI are the original code.", WHITE, 0) + 6;
        y = wrapped(46, y, 292, PHONE ? "Uninstalling the app deletes its copies of your ROMs, and your saved games." : s_player ? "ROMs, saves and settings are in the NHL94-files folder next to this app. Keep the two together." :
            "ROMs, saves and settings are in this folder, under data. The finished games are made from your ROMs, so keep them to yourself.", WHITE, 0) + 6;
        y = wrapped(46, y, 292, "This is a fan project. It has nothing to do with the NHL, EA or Sega.", WHITE, 0) + 6;
        snprintf(t, sizeof t, "Runs on segagenesisrecomp by Matthew Stanley, free for noncommercial use only. Source and licenses: github.com/wylew/NHL94"); wrapped(46, y, 292, t, SOFT, 0);
    }
}

static void draw_build(void)
{
    char t[160], pct[8]; int stop = s_failed ? 142 : 104, secs = (int)(SDL_GetTicks() - s_job_start) / 1000;
    scene(ARENA);
    if (s_failed) {
        metal(24, 24, 336, 104); big_centred(24, 336, 30, "That didn't work", RED); centred(24, 336, 44, "The end of the log, saved in data/build.log:", SOFT);
        for (int i = 0, y = 60; i < 6; i++) if (s_tail[i][0]) {
            snprintf(t, sizeof t, "%s", fitted(s_tail[i], 53)); for (char *k = t; *k; k++) *k = *k == '[' ? '(' : *k == ']' ? ')' : *k;     /* the font has no square ones */
            text(32, y, t, GRAY); y += 11;
        }
    } else {
        resurfacer(54 + (int)((W - 70) * s_progress), 177);
        snprintf(pct, sizeof pct, "%d%%", (int)(s_progress * 100)); scoreboard(s_job_game, pct);
        char name[32], took[16]; snprintf(name, sizeof name, "Building %s", SHORT[s_job_game]); snprintf(took, sizeof took, "%d:%02d", secs / 60, secs % 60);
        panel((const char *[]){ name, s_step, took }, (const C[]){ WHITE, CYAN, SOFT }, 3);
        metal(104, 122, 176, 26); box(104, 122, 176, 26, COAL); wrapped(108, 125, 168, s_then_play ? "The game starts by itself when it's done." : "You can play when it's done.", WHITE, 1);
    }
    metal(144, stop, 96, 13); box(144, stop, 96, 13, BLACK); big_centred(144, 96, stop + 3, s_failed ? "OK" : "Stop", WHITE); spot(140, stop - 4, 104, 21, ID_BACK);
    prompts(204, &(Prompt){ s_failed ? B_A : B_B, s_failed ? "Enter" : "Esc", s_failed ? "OK" : "Stop" }, 1, INK);
}

/* What the buttons do right now. */
static void draw_prompts(void)
{
    const char *a = NULL, *b = s_page == HOME ? PHONE ? "Leave" : "Quit" : s_page == ROMS && s_browsing ? "Up a folder" : "Back"; int i = s_sel - lead();
    if (s_page == HOME) a = s_sel < GAMES_N ? ((const char *[]){ "Choose the ROM", "Build and play", "Update and play", "Play" })[s_state[s_sel]] : s_sel == TO_QUIT ? "Quit" : "Open";
    else if (s_page == SETTINGS) a = s_sel + FIRST_SET < SETTINGS_N ? "Next" : "Add";
    else if (s_page == ROMS) a = PHONE ? s_sel ? s_getting < 0 ? "Get photos" : "Stop" : "Choose a file" : i < 0 ? "Open" : s_files[i].kind <= DIR_IN ? "Open folder" : "Use this ROM";
    else a = "Next page";
    const Prompt p[] = { { B_DPAD, "Arrows", s_page == SETTINGS ? "Move, change" : s_page == HELP ? "Turn pages" : "Move" }, { B_A, "Enter", a }, { B_B, "Esc", b } };
    prompts(204, p, LEN(p), s_page == HELP ? WHITE : INK);
}

/* Draws at the original's size, then enlarges: first by a whole number, so pixels stay sharp, then smoothly to fit. */
static void draw(void)
{
    int ow = W, oh = H, k;
    s_spots_n = 0; SDL_SetRenderTarget(s_draw, s_screen);
    if (s_job || s_failed) draw_build();
    else { if (s_page == HOME) draw_home(); else if (s_page == ROMS) draw_roms(); else if (s_page == SETTINGS) draw_settings(); else draw_help(); draw_prompts(); }
    SDL_SetRenderTarget(s_draw, NULL); SDL_GetRendererOutputSize(s_draw, &ow, &oh);
    k = ow * H < oh * W ? (ow + W - 1) / W : (oh + H - 1) / H; if (k < 1) k = 1; if (k > 8) k = 8;
    if (!s_large || k != s_large_k) { if (s_large) SDL_DestroyTexture(s_large); s_large = SDL_CreateTexture(s_draw, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, W * k, H * k); s_large_k = k; if (s_large) SDL_SetTextureScaleMode(s_large, SDL_ScaleModeLinear); }
    SDL_SetTextureScaleMode(s_screen, SDL_ScaleModeNearest);
    if (s_large) { SDL_SetRenderTarget(s_draw, s_large); SDL_RenderCopy(s_draw, s_screen, NULL, NULL); SDL_SetRenderTarget(s_draw, NULL); }
    SDL_SetRenderDrawColor(s_draw, 0, 0, 0, 255); SDL_RenderClear(s_draw); SDL_RenderCopy(s_draw, s_large ? s_large : s_screen, NULL, NULL); SDL_RenderPresent(s_draw);
}

/* ---- doing things ---- */
static void use_rom(const char *path)
{
    int added = 0; const char *name = strrchr(path, '/'); char t[120];
    if (PHONE && name && strstr(name, ".added") && sscanf(name, "/pictures-%d.added", &added) == 1) {       /* LauncherActivity.java has put them in place */
        snprintf(t, sizeof t, added == 1 ? "Added a PWHL picture." : "Added %d PWHL pictures.", added); note(t, GREEN); s_logos_seen = 0; go(HOME); choose(PWHL); return;
    }
    if (PHONE && name && (strstr(name, ".getting") || strstr(name, ".got"))) {      /* Pictures.java says how it's going */
        pictures_news(name);
        return;
    }
    File keep[1]; int n = s_files_n; memcpy(keep, &s_files[FILES - 1], sizeof keep);
    s_files_n = FILES - 1; add_file(path, path, 0);
    File f = s_files_n == FILES ? s_files[FILES - 1] : (File){ .kind = ROM_OTHER }; s_files_n = n; memcpy(&s_files[FILES - 1], keep, sizeof keep);
    if (f.kind == ROM_GOOD) { start_build(f.game, path, 0); go(HOME); choose(f.game); }
    else if (f.kind == ROM_ZIP) note(PHONE ? "There's no ROM in that zip file." : "That's a zip file. Unzip it first, then pick the .bin or .md file inside.", GOLD);
    else if (f.kind == ROM_HOCKEY) note("That's a hockey ROM, but not a version that's supported yet.", GOLD);
    else note("That isn't one of the supported ROMs.", GOLD);
}
static void add_to_menu(void)
{
    char run[PATH + 32], icon[PATH + 32] = "applications-games"; const char *image = getenv("APPIMAGE"), *files = getenv("APPDIR");
    snprintf(run, sizeof run, "%s/NHL94-Launcher.sh", s_home);
    if (image && files) {       /* the icon has to outlive the AppImage's own files, which are only there while it runs */
        char from[PATH + 32], buf[8192]; size_t n = 0;
        snprintf(run, sizeof run, "%s", image); snprintf(from, sizeof from, "%s/nhl94.svg", files);
        FILE *in = fopen(from, "r"); if (in) { n = fread(buf, 1, sizeof buf, in); fclose(in); }
        snprintf(icon, sizeof icon, "%s/icon.svg", s_home); FILE *out = n ? fopen(icon, "w") : NULL;
        if (out) { fwrite(buf, 1, n, out); fclose(out); } else strcpy(icon, "applications-games");
    }
    char dir[PATH], path[PATH + 32]; const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (data && *data) snprintf(dir, sizeof dir, "%s/applications", data); else snprintf(dir, sizeof dir, "%s/.local/share/applications", home ? home : "");
    for (char *p = dir + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(dir, 0755); *p = '/'; }
    mkdir(dir, 0755); snprintf(path, sizeof path, "%s/nhl94-launcher.desktop", dir);
    FILE *f = fopen(path, "w");
    if (!f) { note("The applications menu couldn't be changed.", RED); return; }
    fprintf(f, "[Desktop Entry]\nType=Application\nName=NHL '94\nComment=Play NHL Hockey '94 and the 2026 edition\nExec=\"%s\"\nPath=%s\nIcon=%s\nCategories=Game;SportsGame;\nTerminal=false\n", run, s_home, icon);
    fclose(f); note("Added. Look for NHL '94 in your applications menu.", GREEN);
}
static void change(int i, int by)
{
    Setting *s = &s_set[i]; s->value = (s->value + by + s->count) % s->count; save_setting(s);
}
static Uint32 s_quit_asked;
static int s_quit;
static void click_row(int x)        /* x is where it was clicked, or -1 for a button press */
{
    s_note[0] = 0;
    if (s_page == HOME) {
        if (s_sel < GAMES_N) { int g = s_sel; if (s_state[g] != NO_ROM) { play(g); return; } if (g == PWHL && !READY_MADE) return; go(ROMS); if (!PHONE) for (int i = s_files_n - 1; i >= 0; i--) if (s_files[i].kind == ROM_GOOD && s_files[i].game == ROM_OF(g)) choose(lead() + i); }
        else if (s_sel == TO_QUIT) s_quit = 1; else go(ROMS + s_sel - TO_ROMS);
    } else if (s_page == SETTINGS) {
        int i = s_sel + FIRST_SET;
        if (i < SETTINGS_N) change(i, x >= 200 && x < (PHONE ? 272 : 220) ? -1 : 1); else add_to_menu();
    } else if (s_page == HELP) s_help = (s_help + 1) % HELP_PAGES;
    else if (PHONE) { if (!s_sel) java("pickRom", ""); else if (s_getting < 0) get_pictures(1); else stop_pictures(); }
    else if (s_sel < lead()) {
        if (s_browsing || !s_sel) { find_roms(); choose(s_files_n ? lead() : 1); }
        else { const char *home = getenv("HOME"); open_folder(s_folder[0] ? s_folder : home ? home : "/"); choose(lead()); }
    } else { File f = s_files[s_sel - lead()]; if (f.kind <= DIR_IN) { open_folder(f.path); choose(lead()); } else use_rom(f.path); }
}
static void step(int dx, int dy)
{
    if (s_job || s_failed) return;
    if (dy && s_page != HELP) {
        int n = rows(), to = s_sel + dy;
        if (s_note[0] && !s_quit_asked) s_note[0] = 0;
        if (s_page != ROMS && s_page != SETTINGS) to = (to + n) % n;
        choose(to);
    } else if (dx && s_page == SETTINGS && s_sel + FIRST_SET < SETTINGS_N) change(s_sel + FIRST_SET, dx);
    else if (dx && s_page == ROMS) choose(s_sel + dx * shown());
    else if (dx && s_page == HELP && s_help + dx >= 0 && s_help + dx < HELP_PAGES) s_help += dx;
}
static void back(void)
{
    if (s_job) { stop_build(); return; }
    if (s_failed) { s_failed = 0; return; }
    if (s_page == ROMS && s_browsing) {         /* up a folder, landing on the one we came out of */
        char from[PATH], up[PATH + 4];
        if (!strcmp(s_folder, "/")) { find_roms(); choose(s_files_n ? lead() : 1); return; }
        snprintf(from, sizeof from, "%s", s_folder); snprintf(up, sizeof up, "%s/..", s_folder);
        open_folder(up); choose(lead());
        for (int i = 0; i < s_files_n; i++) if (s_files[i].kind == DIR_IN && !strcmp(s_files[i].path[0] == '/' && s_files[i].path[1] == '/' ? s_files[i].path + 1 : s_files[i].path, from)) choose(lead() + i);
        return;
    }
    if (s_page != HOME) { s_note[0] = 0; go(HOME); return; }
    if (s_quit_asked && SDL_GetTicks() - s_quit_asked < 3000) { s_quit = 1; return; }
    s_quit_asked = SDL_GetTicks(); note(PHONE ? "Press it again to leave." : "Press it again to quit.", GOLD);
}
static void click(int id, int x)
{
    if (s_job || s_failed || id == ID_BACK) back();
    else if (id == ID_PREV) step(-1, 0); else if (id == ID_NEXT) step(1, 0);
    else if (id >= ID_ROW) { choose(id - ID_ROW); click_row(x); }
}

/* ---- directions on a controller: one step, then more while it's held ---- */
static int s_dir_x, s_dir_y, s_stick; static Uint32 s_dir_next;
static void lean(int dx, int dy, int stick) { s_dir_x = dx; s_dir_y = dy; s_stick = stick; s_dir_next = SDL_GetTicks() + 380; if (dx || dy) step(dx, dy); }
static void tend_lean(void)
{
    if ((!s_dir_x && !s_dir_y) || (Sint32)(SDL_GetTicks() - s_dir_next) < 0) return;
    s_dir_next = SDL_GetTicks() + (s_dir_x && s_page == SETTINGS ? 200 : 70); step(s_dir_x, s_dir_y);
}
static void on_stick(SDL_GameController *c)
{
    if (!c) return;
    int x = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY), big = abs(x) > abs(y) ? abs(x) : abs(y);
    if (s_stick ? big < 12000 : big < 20000) { if (s_stick) lean(0, 0, 0); return; }
    int dx = abs(x) > abs(y) ? (x > 0) - (x < 0) : 0, dy = dx ? 0 : (y > 0) - (y < 0);
    use_pad(c);
    if (!s_stick || dx != s_dir_x || dy != s_dir_y) lean(dx, dy, 1);
}

static int under_mouse(void) { for (int i = s_spots_n - 1; i >= 0; i--) { const Spot *t = &s_spots[i]; if (s_mouse_x >= t->x && s_mouse_x < t->x + t->w && s_mouse_y >= t->y && s_mouse_y < t->y + t->h) return t->id; } return 0; }

static void on_event(const SDL_Event *e)
{
    int busy = s_job || s_failed;
    switch (e->type) {
    case SDL_QUIT: s_quit = 1; break;
    case SDL_MOUSEMOTION: {
        if (s_pad_on && abs(e->motion.xrel) + abs(e->motion.yrel) < 3) break;
        use_mouse(); s_mouse_x = e->motion.x; s_mouse_y = e->motion.y; int id = under_mouse(); if (id >= ID_ROW && !busy && !PHONE) choose(id - ID_ROW); break; }
    case SDL_MOUSEBUTTONDOWN:
        use_mouse(); s_mouse_x = e->button.x; s_mouse_y = e->button.y;
        if (e->button.button == SDL_BUTTON_LEFT) { int id = under_mouse(); if (id) click(id, s_mouse_x); }
        break;
    case SDL_MOUSEWHEEL: use_mouse(); for (int k = abs(e->wheel.y); k > 0 && !busy && (s_page == ROMS || s_page == SETTINGS); k--) step(0, e->wheel.y > 0 ? -1 : 1); break;
    case SDL_DROPFILE: if (!s_job) use_rom(e->drop.file); SDL_free(e->drop.file); break;
    case SDL_KEYDOWN:
        use_keys();
        switch (e->key.keysym.sym) {
        case SDLK_UP: step(0, -1); break; case SDLK_DOWN: step(0, 1); break;
        case SDLK_LEFT: step(-1, 0); break; case SDLK_RIGHT: step(1, 0); break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (e->key.repeat || s_job) break; if (s_failed) back(); else click_row(-1); break;
        case SDLK_PAGEUP: step(s_page == ROMS ? -1 : 0, 0); break; case SDLK_PAGEDOWN: step(s_page == ROMS, 0); break;
        case SDLK_ESCAPE: if (!e->key.repeat) back(); break;
        case SDLK_AC_BACK: use_mouse(); back(); break;
        case SDLK_F11: SDL_SetWindowFullscreen(s_window, SDL_GetWindowFlags(s_window) & SDL_WINDOW_FULLSCREEN_DESKTOP ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP); break;
        default: break;
        }
        break;
    case SDL_RENDER_TARGETS_RESET: case SDL_RENDER_DEVICE_RESET: make_font(); make_scenes(); for (int i = 0; i < LOGOS; i++) { if (s_logo[i].t) SDL_DestroyTexture(s_logo[i].t); s_logo[i].t = NULL; } s_logos_seen = 0; break;
    case SDL_APP_DIDENTERFOREGROUND: check_games(); load_settings(); lean(0, 0, 0); break;      /* back from a game */
    case SDL_CONTROLLERDEVICEADDED: find_pads(); break;
    case SDL_CONTROLLERDEVICEREMOVED: SDL_GameControllerClose(SDL_GameControllerFromInstanceID(e->cdevice.which)); lean(0, 0, 0); find_pads(); break;
    case SDL_CONTROLLERAXISMOTION: if (e->caxis.axis <= SDL_CONTROLLER_AXIS_LEFTY) on_stick(SDL_GameControllerFromInstanceID(e->caxis.which)); break;
    case SDL_CONTROLLERBUTTONUP:
        if (e->cbutton.button >= SDL_CONTROLLER_BUTTON_DPAD_UP && e->cbutton.button <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT) lean(0, 0, 0);
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        use_pad(SDL_GameControllerFromInstanceID(e->cbutton.which));
        switch (e->cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: lean(0, -1, 0); break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: lean(0, 1, 0); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: lean(-1, 0, 0); break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: lean(1, 0, 0); break;
        /* A starts a build, so a second press of it mustn't stop one. B does that. */
        case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: if (s_job) break; if (s_failed) back(); else click_row(-1); break;
        case SDL_CONTROLLER_BUTTON_B: back(); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: step(s_page == ROMS || s_page == HELP ? -1 : 0, 0); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: step(s_page == ROMS || s_page == HELP, 0); break;
        default: break;
        }
        break;
    default: break;
    }
}

int main(int argc, char **argv)
{
#ifdef __ANDROID__
    const char *files = SDL_AndroidGetExternalStoragePath(); char *args[] = { argv[0], (char *)files, NULL };
    if (!files) return 1;
    argc = 2; argv = args;
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#else
    s_player = getenv("NHL94_PLAYER"); if (s_player && !*s_player) s_player = NULL;
#endif
    /* Android can restart this screen inside the same process, for example when the phone's colors change. The last run's wish to quit isn't ours. */
    s_quit = 0; s_quit_asked = 0; s_getting = -1; s_page = HOME; s_dir_x = s_dir_y = 0;
    if (argc < 2 || !realpath(argv[1], s_home) || chdir(s_home)) { fprintf(stderr, "Start this with NHL94-Launcher.sh\n"); return 1; }
    mkdir("data", 0755);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    s_window = SDL_CreateWindow("NHL '94", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W * 3, H * 3, WINDOW);
    s_draw = s_window ? SDL_CreateRenderer(s_window, -1, SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!s_draw) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(s_window, W, H); SDL_RenderSetLogicalSize(s_draw, W, H);
    /* Android may run this again in the same process, and the last time's textures went with its window */
    s_font = s_small = s_screen = s_large = s_plate = s_frame = s_panel = s_zamboni = s_letters = NULL; memset(s_scene, 0, sizeof s_scene); memset(s_logo, 0, sizeof s_logo); s_logos_seen = 0;
    make_font(); make_scenes(); check_games(); load_settings(); find_roms();
    int any = 0; for (int g = 0; g < GAMES_N; g++) any |= s_state[g];
    if (!any) note("Welcome. Start by adding a game from your own ROM file.", WHITE);
    first_pictures();
    while (!s_quit) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, s_dir_x || s_dir_y ? 10 : s_job || s_page == HOME ? 30 : 100)) do on_event(&e); while (SDL_PollEvent(&e));
        tend_lean(); tend_build(); tend_pictures(); next_logo();
        if (s_quit_asked && SDL_GetTicks() - s_quit_asked >= 3000) { s_quit_asked = 0; if (strstr(s_note, "Press it again")) s_note[0] = 0; }
        draw();
    }
    stop_build(); if (!PHONE) stop_pictures();
    SDL_Quit();
    return 0;
}
