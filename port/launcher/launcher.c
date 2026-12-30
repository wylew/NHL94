/* launcher.c: pick a ROM, build it, change settings, play. One file, SDL2 only.
 * NHL94-Launcher.sh compiles and starts it. The first argument is the folder everything lives in.
 * It's also the first screen of the Android app (PHONE) and the AppImage (NHL94_PLAYER names the program that plays),
 * where nothing is built: both run the ROM directly. */
#include <SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "nhl94_font.h"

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

#define W 640
#define H 360
#define PATH 4096       /* realpath needs this much */
#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))

/* ---- the ROMs we know (keep in step with roms.py) ---- */
typedef struct { const char *id, *name, *detail, *more; uint32_t crc; long size; } Game;
static const Game GAMES[] = {
    { "nhl94", "NHL Hockey '94", "The original cartridge", "USA and Europe release", 0x9438F5DDu, 1048576 },
    { "nhl26", "NHL 2026 - 94 Edition", "Community ROM hack, v5.1W", "Current NHL teams and rosters", 0xA9A06B92u, 3145728 },
};
#define GAMES_N LEN(GAMES)
enum { NO_ROM, NOT_BUILT, OUTDATED, READY };
static int s_state[GAMES_N];

/* ---- colours ---- */
typedef SDL_Color C;
static const C NIGHT = { 13, 18, 34, 255 }, PANEL = { 24, 33, 58, 255 }, LINE = { 52, 68, 108, 255 }, HOT = { 38, 56, 100, 255 },
    WHITE = { 240, 246, 255, 255 }, SOFT = { 160, 178, 210, 255 }, DIM = { 104, 120, 154, 255 }, ICE = { 168, 224, 246, 255 },
    RED = { 226, 62, 66, 255 }, BLUE = { 66, 126, 232, 255 }, GREEN = { 86, 208, 124, 255 }, GOLD = { 248, 196, 72, 255 }, INK = { 30, 48, 84, 255 };

static SDL_Window *s_window;
static SDL_Renderer *s_draw;
static SDL_Texture *s_font;
static char s_home[PATH], s_note[200];
static C s_note_colour;

/* ---- drawing ---- */
static void box(int x, int y, int w, int h, C c) { SDL_SetRenderDrawColor(s_draw, c.r, c.g, c.b, c.a); SDL_RenderFillRect(s_draw, &(SDL_Rect){ x, y, w, h }); }
static void frame(int x, int y, int w, int h, C c) { box(x, y, w, 1, c); box(x, y + h - 1, w, 1, c); box(x, y, 1, h, c); box(x + w - 1, y, 1, h, c); }

/* Small letters, as columns with the top pixel in bit 0. The game's own font only has capitals. */
static const uint8_t SMALL[26][5] = {
    {0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x28},{0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},
    {0x08,0x7E,0x09,0x01,0x02},{0x18,0xA4,0xA4,0xA4,0x7C},{0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x40,0x80,0x84,0x7D,0x00},
    {0x7F,0x10,0x28,0x44,0x00},{0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0xFC,0x24,0x24,0x24,0x18},{0x18,0x24,0x24,0x24,0xFC},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x24},{0x04,0x3F,0x44,0x40,0x20},
    {0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},{0x44,0x28,0x10,0x28,0x44},{0x1C,0xA0,0xA0,0xA0,0x7C},{0x44,0x64,0x54,0x4C,0x44} };

static void make_font(void)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 95 * 6, 9, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_FillRect(s, NULL, 0);
    for (int ch = 32; ch < 127; ch++) for (int y = 0; y < 8; y++) for (int x = 0; x < 5; x++) {
        int on = ch >= 'a' && ch <= 'z' ? SMALL[ch - 'a'][x] >> y & 1 : y < 7 && (NHL94_FONT[ch - 32][y] >> (7 - x) & 1);
        if (on) ((uint32_t *)((uint8_t *)s->pixels + y * s->pitch))[(ch - 32) * 6 + x] = 0xFFFFFFFFu;
    }
    s_font = SDL_CreateTextureFromSurface(s_draw, s); SDL_FreeSurface(s);
    SDL_SetTextureBlendMode(s_font, SDL_BLENDMODE_BLEND);
}
static int width(const char *s, int size) { return (int)strlen(s) * 6 * size; }
static void text(int x, int y, const char *s, C c, int size)
{
    SDL_SetTextureColorMod(s_font, c.r, c.g, c.b);
    for (; *s; s++, x += 6 * size) {
        int ch = (unsigned char)*s; if (ch < 32 || ch > 126) ch = '?';
        SDL_RenderCopy(s_draw, s_font, &(SDL_Rect){ (ch - 32) * 6, 0, 6, 9 }, &(SDL_Rect){ x, y, 6 * size, 9 * size });
    }
}
static void centred(int x, int w, int y, const char *s, C c, int size) { text(x + (w - width(s, size)) / 2, y, s, c, size); }
/* Shortens the front of long text, because the end of a file name matters most. */
static void fitted(int x, int y, const char *s, C c, int room)
{
    char t[PATH]; int n = (int)strlen(s), most = room / 6;
    if (n <= most) text(x, y, s, c, 1);
    else { snprintf(t, sizeof t, "...%s", s + n - most + 3); text(x, y, t, c, 1); }
}
static int wrapped(int x, int y, int w, const char *s, C c)
{
    char line[128]; int most = w / 6;
    while (*s) {
        int n = (int)strlen(s), take = n;
        if (n > most) { take = most; while (take > 0 && s[take] != ' ') take--; if (!take) take = most; }
        const char *nl = memchr(s, '\n', (size_t)take); if (nl) take = (int)(nl - s);
        snprintf(line, sizeof line, "%.*s", take, s); text(x, y, line, c, 1); y += 12;
        s += take; while (*s == ' ' || *s == '\n') { s++; if (s[-1] == '\n') break; }
    }
    return y;
}

/* ---- things that can be picked, on whatever page is showing ---- */
typedef struct { int x, y, w, h, id; } Spot;
static Spot s_spots[64]; static int s_spots_n, s_focus;
static int s_mouse_x, s_mouse_y;
static int spot(int x, int y, int w, int h, int id) { if (s_spots_n < 64) s_spots[s_spots_n++] = (Spot){ x, y, w, h, id }; return s_focus == id; }
static void button(int x, int y, int w, const char *label, C c, int id)
{
    int on = spot(x, y, w, 22, id);
    box(x, y, w, 22, on ? c : PANEL); frame(x, y, w, 22, c);
    centred(x, w, y + 7, label, on ? NIGHT : c, 1);
}

static void key_cap(int x, int y, const char *s) { int w = width(s, 1) + 9; box(x, y - 3, w, 14, LINE); box(x, y - 3, w, 12, HOT); frame(x, y - 3, w, 14, DIM); text(x + 5, y, s, WHITE, 1); }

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
/* What's printed on the button people call Select. */
static const char *select_name(void)
{
    if (s_style == NINTENDO) return "the - button";
    if (s_pad_type == SDL_CONTROLLER_TYPE_PS5) return "Create, on yours";
    if (s_style == PLAYSTATION) return "Share, on yours";
    return s_pad_type == SDL_CONTROLLER_TYPE_XBOX360 ? "Back, on yours" : "View, on newer Xbox pads";
}
static const char *shoulder(int b) { static const char *const N[3][2] = { { "LB", "RB" }, { "L1", "R1" }, { "L", "R" } }; return N[s_style][b == B_RB]; }
static int symbol_width(int b) { return b == B_LB || b == B_RB ? width(shoulder(b), 1) + 9 : b == B_START ? width("Start", 1) + 9 : b == B_SELECT ? width("Select", 1) + 9 : 13; }
static int symbol(int x, int y, int b)      /* y is the top of the text beside it */
{
    if (b == B_LB || b == B_RB) key_cap(x, y, shoulder(b));
    else if (b == B_START) key_cap(x, y, "Start");
    else if (b == B_SELECT) key_cap(x, y, "Select");
    else if (b == B_DPAD) {
        box(x + 4, y - 3, 5, 13, LINE); box(x, y + 1, 13, 5, LINE);
        box(x + 6, y - 1, 1, 2, WHITE); box(x + 6, y + 6, 1, 2, WHITE); box(x + 2, y + 3, 2, 1, WHITE); box(x + 9, y + 3, 2, 1, WHITE);
    } else {
        static const uint8_t SHAPE[4][7] = { { 0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41 }, { 0x1C, 0x22, 0x41, 0x41, 0x41, 0x22, 0x1C },
            { 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7F }, { 0x08, 0x14, 0x14, 0x22, 0x22, 0x41, 0x7F } };
        const C xbox[] = { GREEN, { 255, 104, 104, 255 }, { 110, 168, 255, 255 }, GOLD };
        const C shape[] = { { 140, 180, 255, 255 }, { 255, 116, 116, 255 }, { 246, 150, 214, 255 }, { 96, 220, 176, 255 } };
        static const int HALF[] = { 2, 4, 5, 5, 6, 6, 6, 6, 6, 5, 5, 4, 2 };
        for (int k = 0; k < 13; k++) { box(x + 6 - HALF[k], y - 3 + k, HALF[k] * 2 + 1, 1, DIM); if (k && k < 12) box(x + 7 - HALF[k], y - 3 + k, HALF[k] * 2 - 1, 1, NIGHT); }
        if (s_style == PLAYSTATION) { for (int v = 0; v < 7; v++) for (int u = 0; u < 7; u++) if (SHAPE[b][v] >> (6 - u) & 1) box(x + 3 + u, y + v, 1, 1, shape[b]); }
        else text(x + 4, y, (const char *[]){ "A", "B", "X", "Y" }[b], s_style == XBOX ? xbox[b] : WHITE, 1);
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
            int w = s_pad_on ? symbol_width(p[i].button) : width(p[i].key, 1) + 9;
            if (pass) { if (s_pad_on) symbol(x, y, p[i].button); else key_cap(x, y, p[i].key); text(x + w + 5, y, p[i].what, c, 1); }
            x += w + 5 + width(p[i].what, 1) + 18;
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
        snprintf(path, sizeof path, "%s/data/%s/rom.bin", s_home, GAMES[g].id);
        if (access(path, R_OK)) { s_state[g] = NO_ROM; continue; }
        if (READY_MADE) { s_state[g] = READY; continue; }
        snprintf(path, sizeof path, "%s/data/%s/NHL94", s_home, GAMES[g].id);
        if (access(path, X_OK)) { s_state[g] = NOT_BUILT; continue; }
        snprintf(cmd, sizeof cmd, "./build_linux.sh --check %s", GAMES[g].id);
        s_state[g] = system(cmd) == 0 ? READY : OUTDATED;
    }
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
    { ENGINE_INI, "video", "fullscreen", "Fullscreen", 0, 2, ONOFF, "Start in fullscreen. F11 switches while you play." },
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
    note(t, fine ? GREEN : RED); check_games();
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
static void play(int g)
{
    if (s_state[g] != READY) { start_build(g, NULL, 1); return; }
    if (PHONE) { java("play", GAMES[g].id); return; }
    pid_t p = fork();
    if (!p) {
        char dir[PATH + 32]; snprintf(dir, sizeof dir, "%s/data/%s", s_home, GAMES[g].id);
        if (chdir(dir)) _exit(1);
        int log = open("game.log", O_WRONLY | O_CREAT | O_TRUNC, 0644); dup2(log, 1); dup2(log, 2);
        setenv("NHL94_LAUNCHER", "1", 1);      /* its menu says "Quit to launcher" */
        if (s_player) {
            char rom[PATH + 48]; snprintf(rom, sizeof rom, "%s/rom.bin", dir);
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

/* ---- pages ---- */
enum { PLAY, ROMS, SETTINGS, HELP, PAGES };
static const char *const PAGE_NAMES[PAGES] = { "Play", "ROM files", "Settings", "How to play" };
enum { ID_TAB = 100, ID_PLAY = 200, ID_FILE = 300, ID_FOUND = 290, ID_BROWSE, ID_SET = 800, ID_STOP = 900, ID_OK, ID_MENU_ADD };
static int s_page;
#define ROWS_SHOWN 12

#define FIRST_SET (PHONE ? 2 : 0)       /* fullscreen and window size mean nothing on a phone */
static void go(int page) { s_page = page; s_focus = page == PLAY ? ID_PLAY : page == ROMS ? (s_files_n ? ID_FILE : ID_BROWSE) : page == SETTINGS ? ID_SET + FIRST_SET : PHONE ? ID_TAB + HELP : ID_MENU_ADD; s_scroll = 0; }

static const char *const DO[] = { "Choose the ROM file", "Build and play (about 2 min)", "Update and play", "PLAY" };

static void draw_play(void)
{
    for (int g = 0; g < GAMES_N; g++) {
        int x = 16 + g * 308, y = 56, w = 300, h = 158, on = s_touch || s_focus == ID_PLAY + g;
        static const char *const STATE[] = { "No ROM yet", "ROM found, not built yet", "An update needs building", "Ready to play" };
        const C light[] = { DIM, GOLD, GOLD, GREEN }; C c = light[s_state[g]];
        box(x, y, w, h, PANEL); frame(x, y, w, h, on && !s_touch ? WHITE : LINE); box(x, y, w, 4, g ? RED : BLUE);
        text(x + 12, y + 18, GAMES[g].name, WHITE, 2);
        text(x + 12, y + 44, GAMES[g].detail, SOFT, 1); text(x + 12, y + 57, GAMES[g].more, SOFT, 1);
        box(x + 12, y + 80, 7, 7, c); text(x + 25, y + 80, STATE[s_state[g]], c, 1);
        spot(x, y, w, h, ID_PLAY + g);
        box(x + 12, y + 106, w - 24, 38, on ? (s_state[g] == READY ? GREEN : s_state[g] ? GOLD : ICE) : HOT);
        centred(x + 12, w - 24, y + (s_state[g] == READY ? 118 : 121), DO[s_state[g]], on ? NIGHT : SOFT, s_state[g] == READY ? 2 : 1);
    }
    int y = 226;
    box(16, y, 608, 78, PANEL); frame(16, y, 608, 78, GOLD);
    text(30, y + 12, "While you play, open the settings menu:", GOLD, 1);
    if (PHONE) {
        key_cap(30, y + 32, "Menu"); text(70, y + 32, "in the top left corner, or", WHITE, 1);
        key_cap(246, y + 32, "Select"); { char t[80]; snprintf(t, sizeof t, "on a controller (%s)", select_name()); text(300, y + 32, t, WHITE, 1); }
        text(30, y + 52, "The game freezes while it's open. You can change widescreen, animation and more there, and", SOFT, 1);
        text(30, y + 65, "quit back to this screen. The buttons on the screen hide when you use a controller.", SOFT, 1);
        return;
    }
    key_cap(30, y + 32, "`"); text(56, y + 32, "the key above Tab", WHITE, 1);
    text(176, y + 32, "or", DIM, 1);
    key_cap(200, y + 32, "Select"); { char t[80]; snprintf(t, sizeof t, "on a controller (%s)", select_name()); text(254, y + 32, t, WHITE, 1); }
    text(30, y + 52, "The game freezes while it's open, and changes show right away: widescreen, smoother", SOFT, 1);
    text(30, y + 65, "animation, high refresh rates, HD rink and more. They're also on the Settings page here.", SOFT, 1);
}

static void draw_roms(void)
{
    text(16, 52, PHONE ? "Add the game from your own ROM file." : "Pick your ROM file. Green ones will work.", WHITE, 1);
    text(16, 65, PHONE ? "The app comes without any games in it." : s_pad_on ? "Hold a direction to move through the list quickly." : "You can also drop a file onto this window.", DIM, 1);
    int x = 16, y = 84;
    box(x, y, 196, 160, PANEL); frame(x, y, 196, 160, LINE); text(x + 10, y + 10, "Supported ROMs", ICE, 1);
    for (int g = 0; g < GAMES_N; g++) {
        int yy = y + 30 + g * 64; C c = s_state[g] ? GREEN : DIM;
        box(x + 10, yy + 1, 7, 7, c); text(x + 24, yy, GAMES[g].name, WHITE, 1);
        text(x + 24, yy + 13, GAMES[g].detail, SOFT, 1);
        text(x + 24, yy + 26, g ? "3 MB .bin file" : "1 MB .bin or .md file", DIM, 1);
        text(x + 24, yy + 39, s_state[g] ? "You've added this one" : "Not added yet", c, 1);
    }
    if (PHONE) {
        x = 224; box(x, y, 400, 160, PANEL); frame(x, y, 400, 160, LINE); text(x + 14, y + 10, "Add a ROM", ICE, 1);
        int yy = wrapped(x + 14, y + 30, 372, "Choose the .bin or .md file on this device. A .zip with the ROM inside works too.", WHITE);
        yy = wrapped(x + 14, yy + 6, 372, "The app checks that it's one of the supported versions and keeps its own copy, so you can move or delete the file afterwards.", SOFT);
        int on = s_touch || s_focus == ID_BROWSE; spot(x + 14, y + 112, 372, 36, ID_BROWSE);
        box(x + 14, y + 112, 372, 36, on ? ICE : HOT); centred(x + 14, 372, y + 123, "Choose a file", on ? NIGHT : WHITE, 2);
        return;
    }
    button(x, 254, 196, s_pad_on ? "  Look in the usual places" : "Look in the usual places", ICE, ID_FOUND);
    button(x, 282, 196, "Browse folders", ICE, ID_BROWSE);
    if (s_pad_on) { symbol(x + 6, 261, B_X); symbol(x + 6, 289, B_Y); }

    x = 224; box(x, 84, 400, 220, PANEL); frame(x, 84, 400, 220, LINE);
    if (s_browsing) fitted(x + 10, 92, s_folder, ICE, 380); else text(x + 10, 92, "Found on this computer", ICE, 1);
    if (!s_files_n) wrapped(x + 10, 116, 370, "No hockey ROMs in Downloads, Documents, Desktop or Games. Use Browse folders to find yours, or drop the file onto this window.", SOFT);
    if (s_focus >= ID_FILE && s_focus < ID_FILE + FILES) { int i = s_focus - ID_FILE; if (i < s_scroll) s_scroll = i; if (i >= s_scroll + ROWS_SHOWN) s_scroll = i - ROWS_SHOWN + 1; }
    for (int r = 0; r < ROWS_SHOWN && r + s_scroll < s_files_n; r++) {
        const File *f = &s_files[r + s_scroll]; int yy = 108 + r * 16, on = spot(x + 4, yy, 392, 16, ID_FILE + r + s_scroll);
        static const char *const TAG[] = { "", "", "SUPPORTED", "NOT SUPPORTED YET", "UNZIP IT FIRST", "NOT A HOCKEY ROM" };
        const C tag[] = { SOFT, SOFT, GREEN, GOLD, GOLD, DIM }; int tw = width(TAG[f->kind], 1);
        if (on) box(x + 4, yy, 392, 16, HOT);
        if (f->kind == ROM_GOOD) box(x + 4, yy, 3, 16, GREEN);
        fitted(x + 12, yy + 4, f->label, f->kind == ROM_GOOD ? WHITE : f->kind <= DIR_IN ? ICE : f->kind == ROM_OTHER ? DIM : SOFT, 376 - tw);
        text(x + 390 - tw, yy + 4, TAG[f->kind], tag[f->kind], 1);
    }
    if (s_files_n > ROWS_SHOWN) { int hh = 192 * ROWS_SHOWN / s_files_n; if (hh < 8) hh = 8; box(x + 397, 108 + (192 - hh) * s_scroll / (s_files_n - ROWS_SHOWN), 2, hh, DIM); }
}

static void draw_settings(void)
{
    const int high = PHONE ? 22 : 18;
    text(16, 52, s_touch ? "These apply to both games. Tap the arrows to change them." : s_pad_on ? "These apply to both games. Left and right change them." : "These apply to both games. Left and right change them, or click.", WHITE, 1);
    for (int i = FIRST_SET; i < SETTINGS_N; i++) {
        int y = 70 + (i - FIRST_SET) * high, on = spot(16, y, 608, high - 1, ID_SET + i); const Setting *s = &s_set[i];
        box(16, y, 608, high - 1, on ? HOT : PANEL); y += (high - 18) / 2; text(28, y + 5, s->label, on ? WHITE : SOFT, 1);
        text(390, y + 5, "<", on ? GOLD : DIM, 1); centred(396, 200, y + 5, s->names[s->value], on ? GOLD : WHITE, 1); text(600, y + 5, ">", on ? GOLD : DIM, 1);
    }
    int i = s_focus - ID_SET;
    if (i >= 0 && i < SETTINGS_N) wrapped(28, 276, 584, s_set[i].help, ICE);
    text(28, 296, PHONE ? "In the game: tap Menu, or press Select on a controller." : "In the game: press ` (above Tab), or Select on a controller.", GOLD, 1);
}

static void draw_phone_help(void)
{
    static const struct { const char *what; int button; const char *touch; } PAD[] = {
        { "Skate", B_DPAD, "Left side" }, { "A", B_B, "A" }, { "B: pass, change player", B_A, "B" }, { "C: shoot, burst, check", B_X, "C" }, { "Pause, choose", B_START, "Start" } };
    char t[128];
    box(16, 52, 330, 126, PANEL); frame(16, 52, 330, 126, LINE);
    text(28, 62, "Playing", ICE, 1); text(196, 62, "Controller", DIM, 1); text(276, 62, "Touch", DIM, 1);
    for (int i = 0; i < LEN(PAD); i++) { int y = 82 + i * 18; text(28, y, PAD[i].what, WHITE, 1); symbol(196, y, PAD[i].button); text(276, y, PAD[i].touch, SOFT, 1); }
    box(354, 52, 270, 126, PANEL); frame(354, 52, 270, 126, LINE); text(366, 62, "While you play", ICE, 1);
    key_cap(366, 82, "Menu"); key_cap(366, 102, "Select"); text(424, 82, "Settings, and quitting.", GOLD, 1); text(424, 102, "The same, on a controller", GOLD, 1);
    snprintf(t, sizeof t, "%s saves your place, %s goes back", shoulder(B_LB), shoulder(B_RB)); text(366, 126, t, SOFT, 1);
    snprintf(t, sizeof t, "to it. Select and %s together", shoulder(B_RB)); text(366, 139, t, SOFT, 1); text(366, 152, "show all your saved places.", SOFT, 1);
    box(16, 186, 608, 112, PANEL); frame(16, 186, 608, 112, LINE); text(28, 196, "Good to know", ICE, 1);
    text(28, 213, "Changing settings never changes how the game plays. Rules, physics and AI are the original code.", SOFT, 1);
    text(28, 227, "Uninstalling the app deletes its copies of your ROMs, and your saved games.", SOFT, 1);
    text(28, 241, "This is a fan project. It has nothing to do with the NHL, EA or Sega.", SOFT, 1);
    text(28, 262, "Runs on segagenesisrecomp by Matthew Stanley, free for noncommercial use only.", DIM, 1);
    text(28, 276, "Source and licenses: github.com/wylew/NHL94", DIM, 1);
}

static void draw_help(void)
{
    if (PHONE) { draw_phone_help(); return; }
    static const struct { const char *what; int button; const char *key; } PAD[] = {
        { "Skate", B_DPAD, "Arrow keys" }, { "A", B_B, "Z" }, { "B: pass, change player", B_A, "X" }, { "C: shoot, burst, check", B_X, "C" }, { "Pause, choose", B_START, "Enter" } };
    static const char *const KEYS[][2] = {
        { "`", "Settings menu, freezes the game" }, { "F11", "Fullscreen on or off" }, { "Tab", "Hold to speed the game up" },
        { "F8", "Rewind" }, { "F7", "Save states" }, { "Esc", "Back to this window" } };
    box(16, 52, 330, 126, PANEL); frame(16, 52, 330, 126, LINE);
    text(28, 62, "Playing", ICE, 1); text(196, 62, "Controller", DIM, 1); text(270, 62, "Keyboard", DIM, 1);
    for (int i = 0; i < LEN(PAD); i++) { int y = 82 + i * 18; text(28, y, PAD[i].what, WHITE, 1); symbol(196, y, PAD[i].button); text(270, y, PAD[i].key, SOFT, 1); }
    box(354, 52, 270, 126, PANEL); frame(354, 52, 270, 126, LINE); text(366, 62, "While you play", ICE, 1);
    for (int i = 0; i < LEN(KEYS); i++) { int y = 80 + i * 16; key_cap(366, y, KEYS[i][0]); text(404, y, KEYS[i][1], i ? SOFT : GOLD, 1); }
    box(16, 186, 608, 90, PANEL); frame(16, 186, 608, 90, LINE); text(28, 196, "Good to know", ICE, 1);
    { char t[128]; snprintf(t, sizeof t, "Select or ` opens the menu, where you can also quit. %s saves your place, %s goes back to it.", shoulder(B_LB), shoulder(B_RB)); text(28, 213, t, SOFT, 1); }
    text(28, 227, "Changing settings never changes how the game plays. Rules, physics and AI are the original code.", SOFT, 1);
    if (s_player) {
        text(28, 241, "ROMs, saves and settings are in the NHL94-files folder next to this app. Keep the two together.", SOFT, 1);
        text(28, 255, "Runs on segagenesisrecomp by Matthew Stanley, free for noncommercial use only.", DIM, 1);
    } else {
        text(28, 241, "ROMs, saves and settings stay in this folder, under data. Copy that folder to back them up.", SOFT, 1);
        text(28, 255, "The finished games are made from your ROMs, so keep them to yourself.", SOFT, 1);
    }
    button(16, 284, 330, "Add the launcher to the applications menu", ICE, ID_MENU_ADD);
}

static void draw_build(void)
{
    char t[160]; int secs = (int)(SDL_GetTicks() - s_job_start) / 1000;
    box(0, 0, W, H, (C){ 34, 46, 78, 255 });
    box(70, 70, 500, 220, PANEL); frame(70, 70, 500, 220, s_failed ? RED : LINE);
    if (s_failed) {
        text(90, 88, "That didn't work", RED, 2);
        text(90, 116, "The end of the log, which is saved in data/build.log:", SOFT, 1);
        for (int i = 0; i < 6; i++) fitted(90, 136 + i * 13, s_tail[i], DIM, 460);
        button(90, 254, 120, "OK", ICE, ID_OK); prompts(334, &(Prompt){ B_A, "Enter", "OK" }, 1, SOFT); return;
    }
    snprintf(t, sizeof t, "Building %s", GAMES[s_job_game].name); text(90, 88, t, WHITE, 2);
    text(90, 118, s_step, ICE, 1);
    box(90, 136, 460, 14, NIGHT); box(90, 136, (int)(460 * s_progress), 14, GREEN); frame(90, 136, 460, 14, LINE);
    snprintf(t, sizeof t, "%d%%   %d:%02d", (int)(s_progress * 100), secs / 60, secs % 60); text(90, 156, t, SOFT, 1);
    wrapped(90, 182, 460, "This turns your ROM into a program made for this computer. It takes a couple of minutes the first time, and only a few seconds after small updates.", SOFT);
    text(90, 230, s_then_play ? "The game starts as soon as it's done." : "You can play as soon as it's done.", GOLD, 1);
    button(90, 254, 120, "Stop", RED, ID_STOP);
    prompts(334, &(Prompt){ B_B, "Esc", "Stop" }, 1, SOFT);
}

/* What the buttons do right now. */
static void draw_prompts(int y)
{
    const char *a = NULL, *b = s_page == PLAY ? "Quit" : "Back"; int f = s_focus;
    if (f >= ID_TAB && f < ID_TAB + PAGES) a = "Open";
    else if (f >= ID_PLAY && f < ID_PLAY + GAMES_N) a = ((const char *[]){ "Choose ROM", "Build and play", "Update and play", "Play" })[s_state[f - ID_PLAY]];
    else if (f >= ID_FILE && f < ID_FILE + FILES && f - ID_FILE < s_files_n) a = s_files[f - ID_FILE].kind <= DIR_IN ? "Open folder" : "Use this ROM";
    else if (f >= ID_SET && f < ID_SET + SETTINGS_N) a = "Next option";
    else if (f == ID_FOUND || f == ID_BROWSE) a = PHONE ? "Choose a file" : "Open";
    else if (f == ID_MENU_ADD) a = "Add";
    if (s_page == ROMS && s_browsing) b = "Up a folder";
    const Prompt p[] = { { B_DPAD, "Arrows", s_page == SETTINGS ? "Move and change" : "Move" }, { B_A, "Enter", a },
        { B_X, NULL, s_page == ROMS && !PHONE ? "Usual places" : NULL }, { B_Y, NULL, s_page == ROMS && !PHONE ? "Browse" : NULL }, { B_B, "Esc", b } };
    prompts(y, p, LEN(p), INK);
}

static void draw(void)
{
    s_spots_n = 0;
    box(0, 0, W, H, NIGHT);
    /* a strip of ice along the bottom, with the red line and a faceoff dot */
    box(0, 318, W, 42, (C){ 200, 232, 246, 255 }); box(0, 316, W, 2, GOLD); box(0, 310, W, 6, (C){ 220, 224, 232, 255 });
    for (int x = 0; x < W; x += 97) for (int k = 0; k < 9; k++) box(x + 20 + k, 352 - k * 2, 1, 1, WHITE);
    if (s_job || s_failed) { draw_build(); SDL_RenderPresent(s_draw); return; }
    box(0, 0, W, 40, PANEL); box(0, 40, W, 1, RED); box(0, 42, W, 1, BLUE);
    text(16, 12, "NHL '94", WHITE, 2);
    for (int i = 0, x = 230; i < PAGES; i++) {
        int w = width(PAGE_NAMES[i], 1) + 24, on = spot(x, 8, w, 24, ID_TAB + i);
        if (i == s_page) box(x, 8, w, 24, HOT);
        if (on) frame(x, 8, w, 24, WHITE);
        if (i == s_page) box(x, 30, w, 2, GOLD);
        centred(x, w, 16, PAGE_NAMES[i], i == s_page ? WHITE : SOFT, 1); x += w + 6;
        if (i == PAGES - 1) { if (s_pad_on) symbol(x + 2, 17, B_RB); else if (!s_touch) key_cap(x + 2, 17, "E"); }
    }
    if (s_pad_on) symbol(222 - symbol_width(B_LB), 17, B_LB); else if (!s_touch) key_cap(207, 17, "Q");
    if (s_page == PLAY) draw_play(); else if (s_page == ROMS) draw_roms(); else if (s_page == SETTINGS) draw_settings(); else draw_help();
    if (s_note[0]) { int w = width(s_note, 1) + 20; box((W - w) / 2, 321, w, 17, NIGHT); centred(0, W, 326, s_note, s_note_colour, 1); }
    draw_prompts(s_note[0] ? 345 : 336);
    SDL_RenderPresent(s_draw);
}

/* ---- doing things ---- */
static void use_rom(const char *path)
{
    File keep[1]; int n = s_files_n; memcpy(keep, &s_files[FILES - 1], sizeof keep);
    s_files_n = FILES - 1; add_file(path, path, 0);
    File f = s_files_n == FILES ? s_files[FILES - 1] : (File){ .kind = ROM_OTHER }; s_files_n = n; memcpy(&s_files[FILES - 1], keep, sizeof keep);
    if (f.kind == ROM_GOOD) { start_build(f.game, path, 0); s_page = PLAY; s_focus = ID_PLAY + f.game; }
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
static int s_quit;
static void activate(int id, int x)
{
    s_note[0] = 0;
    if (id >= ID_TAB && id < ID_TAB + PAGES) go(id - ID_TAB);
    else if (id >= ID_PLAY && id < ID_PLAY + GAMES_N) { int g = id - ID_PLAY; if (s_state[g] == NO_ROM) go(ROMS); else play(g); }
    else if (id >= ID_FILE && id < ID_FILE + FILES && id - ID_FILE < s_files_n) {
        File f = s_files[id - ID_FILE];
        if (f.kind <= DIR_IN) { open_folder(f.path); s_focus = ID_FILE; } else use_rom(f.path);
    } else if (id == ID_FOUND) { find_roms(); if (s_files_n) s_focus = ID_FILE; }
    else if (id == ID_BROWSE && PHONE) java("pickRom", "");
    else if (id == ID_BROWSE) { const char *home = getenv("HOME"); open_folder(s_folder[0] ? s_folder : home ? home : "/"); s_focus = ID_FILE; }
    else if (id >= ID_SET && id < ID_SET + SETTINGS_N) change(id - ID_SET, x > 380 && x < (PHONE ? 480 : 396) ? -1 : 1);
    else if (id == ID_STOP) stop_build();
    else if (id == ID_OK) s_failed = 0;
    else if (id == ID_MENU_ADD) add_to_menu();
}
/* Moves to the nearest thing in a direction. */
static void step(int dx, int dy)
{
    if (dx && s_focus >= ID_SET && s_focus < ID_SET + SETTINGS_N) { change(s_focus - ID_SET, dx); return; }
    if (dy && s_focus >= ID_FILE && s_focus < ID_FILE + FILES) {
        int i = s_focus - ID_FILE + dy;
        if (i >= 0 && i < s_files_n) { s_focus = ID_FILE + i; if (i < s_scroll) s_scroll = i; if (i >= s_scroll + ROWS_SHOWN) s_scroll = i - ROWS_SHOWN + 1; return; }
        if (dy > 0) return;
    }
    const Spot *from = NULL, *best = NULL; int score = 1 << 30;
    for (int i = 0; i < s_spots_n; i++) if (s_spots[i].id == s_focus) from = &s_spots[i];
    if (!from) { if (s_spots_n) s_focus = s_spots[s_spots_n - 1].id; return; }
    for (int i = 0; i < s_spots_n; i++) {
        const Spot *t = &s_spots[i]; int ax = t->x + t->w / 2 - from->x - from->w / 2, ay = t->y + t->h / 2 - from->y - from->h / 2;
        int along = dx ? ax * dx : ay * dy, across = abs(dx ? ay : ax);
        if (t == from || along <= 0 || (dx && across > along * 2)) continue;
        if (along + across * 2 < score) { score = along + across * 2; best = t; }
    }
    if (best) s_focus = best->id;
}
static void turn_page(int by) { if (!s_job && !s_failed) { s_note[0] = 0; go((s_page + by + PAGES) % PAGES); } }
static Uint32 s_quit_asked;
static void back(void)
{
    if (s_job) { stop_build(); return; }
    if (s_failed) { s_failed = 0; return; }
    if (s_page == ROMS && s_browsing) {         /* up a folder, landing on the one we came out of */
        char from[PATH], up[PATH + 4];
        if (!strcmp(s_folder, "/")) { find_roms(); s_focus = s_files_n ? ID_FILE : ID_BROWSE; return; }
        snprintf(from, sizeof from, "%s", s_folder); snprintf(up, sizeof up, "%s/..", s_folder);
        open_folder(up); s_focus = ID_FILE;
        for (int i = 0; i < s_files_n; i++) if (s_files[i].kind == DIR_IN && !strcmp(s_files[i].path[0] == '/' && s_files[i].path[1] == '/' ? s_files[i].path + 1 : s_files[i].path, from)) s_focus = ID_FILE + i;
        return;
    }
    if (s_page != PLAY) { s_note[0] = 0; go(PLAY); return; }
    if (s_quit_asked && SDL_GetTicks() - s_quit_asked < 3000) { s_quit = 1; return; }
    s_quit_asked = SDL_GetTicks(); note("Press it again to close the launcher.", GOLD);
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
    switch (e->type) {
    case SDL_QUIT: s_quit = 1; break;
    case SDL_MOUSEMOTION: { if (s_pad_on && abs(e->motion.xrel) + abs(e->motion.yrel) < 3) break; use_mouse(); s_mouse_x = e->motion.x; s_mouse_y = e->motion.y; int id = under_mouse(); if (id) s_focus = id; break; }
    case SDL_MOUSEBUTTONDOWN:
        use_mouse();
        s_mouse_x = e->button.x; s_mouse_y = e->button.y;
        if (e->button.button == SDL_BUTTON_LEFT) { int id = under_mouse(); if (id) { s_focus = id; activate(id, s_mouse_x); } }
        break;
    case SDL_MOUSEWHEEL:
        if (s_page == ROMS && s_files_n > ROWS_SHOWN) {
            s_scroll -= e->wheel.y * 3; if (s_scroll > s_files_n - ROWS_SHOWN) s_scroll = s_files_n - ROWS_SHOWN; if (s_scroll < 0) s_scroll = 0;
            if (s_focus >= ID_FILE && s_focus < ID_FILE + FILES) { int i = s_focus - ID_FILE; if (i < s_scroll) s_focus = ID_FILE + s_scroll; if (i >= s_scroll + ROWS_SHOWN) s_focus = ID_FILE + s_scroll + ROWS_SHOWN - 1; }
        }
        break;
    case SDL_DROPFILE: if (!s_job) use_rom(e->drop.file); SDL_free(e->drop.file); break;
    case SDL_KEYDOWN:
        use_keys();
        switch (e->key.keysym.sym) {
        case SDLK_UP: step(0, -1); break; case SDLK_DOWN: step(0, 1); break;
        case SDLK_LEFT: step(-1, 0); break; case SDLK_RIGHT: step(1, 0); break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (!e->key.repeat) activate(s_focus, -1); break;
        case SDLK_q: case SDLK_PAGEUP: turn_page(-1); break; case SDLK_e: case SDLK_TAB: case SDLK_PAGEDOWN: turn_page(1); break;
        case SDLK_ESCAPE: if (!e->key.repeat) back(); break;
        case SDLK_AC_BACK: use_mouse(); back(); break;
        case SDLK_F11: SDL_SetWindowFullscreen(s_window, SDL_GetWindowFlags(s_window) & SDL_WINDOW_FULLSCREEN_DESKTOP ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP); break;
        default: break;
        }
        break;
    case SDL_RENDER_TARGETS_RESET: case SDL_RENDER_DEVICE_RESET: if (s_font) SDL_DestroyTexture(s_font); make_font(); break;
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
        case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: if (!s_job) activate(s_focus, -1); break;
        case SDL_CONTROLLER_BUTTON_B: back(); break;
        case SDL_CONTROLLER_BUTTON_X: if (s_page == ROMS && !PHONE && !s_job && !s_failed) activate(ID_FOUND, -1); break;
        case SDL_CONTROLLER_BUTTON_Y: if (s_page == ROMS && !PHONE && !s_job && !s_failed) activate(ID_BROWSE, -1); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: turn_page(-1); break; case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: turn_page(1); break;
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
    if (argc < 2 || !realpath(argv[1], s_home) || chdir(s_home)) { fprintf(stderr, "Start this with NHL94-Launcher.sh\n"); return 1; }
    mkdir("data", 0755);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    s_window = SDL_CreateWindow("NHL '94", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W * 2, H * 2, WINDOW);
    s_draw = s_window ? SDL_CreateRenderer(s_window, -1, SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!s_draw) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(s_window, W, H); SDL_RenderSetLogicalSize(s_draw, W, H);
    make_font(); check_games(); load_settings(); find_roms(); go(PLAY);
    int any = 0; for (int g = 0; g < GAMES_N; g++) any |= s_state[g];
    if (!any) { go(ROMS); note("Welcome. Start by picking your ROM file.", WHITE); }
    while (!s_quit) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, s_dir_x || s_dir_y ? 10 : s_job ? 30 : 100)) do on_event(&e); while (SDL_PollEvent(&e));
        tend_lean(); tend_build();
        if (s_quit_asked && SDL_GetTicks() - s_quit_asked >= 3000) { s_quit_asked = 0; if (strstr(s_note, "close the launcher")) s_note[0] = 0; }
        if ((s_job || s_failed) && s_focus != ID_STOP && s_focus != ID_OK) s_focus = s_failed ? ID_OK : ID_STOP;
        if (!s_job && !s_failed && (s_focus == ID_STOP || s_focus == ID_OK)) { go(PLAY); s_focus = ID_PLAY + s_job_game; }
        SDL_SetRenderDrawColor(s_draw, 0, 0, 0, 255); SDL_RenderClear(s_draw);
        draw();
    }
    stop_build();
    SDL_Quit();
    return 0;
}
