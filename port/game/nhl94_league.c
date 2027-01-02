/* nhl94_league.c: plays another league with the original cartridge.
 *
 * The cartridge keeps its teams in tables, and its code holds each table's address. We write tables of our own after the
 * cartridge's 1 MB, in the memory the game sees, and change those addresses. The ROM file is never changed. Rules, physics and
 * AI stay the cartridge's code; the few changes to code are in fix_code() and each says why it's needed.
 *
 * The tables' places and layouts are from the NHL '94 community's research, above all abdulahmad's NHL94Genesis disassembly.
 * The code here is our own. The league itself is spreadsheets: see leagues/README.md. */
#include "nhl94_league.h"
#include "nhl94_hair.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CART 0x100000u
#define SPACE 0x80000u          /* ours, and well short of the battery save's addresses at 2 MB */
#define COPIED 0x20000u         /* what the console's video chip copies has to be in the first 128 KB: it can't cross into the next */
enum { MAX_TEAMS = 28, MAX_PLAYERS = 26, COLUMNS = 24 };
enum { TEAM_LIST = 0x30E, SEATS = 0x5576, BLOCKS = 0xABA14, BITMAPS = 0xAFE12, LOGOS = 0xF86F2, MATCHUP = 0xF8BF4, PICTURES = 0xF92F4,
       RATINGS = 0xFE18E, SONGS = 0xFE5B0, ICE = 0xFEA74, LOGO_COLORS = 0xFF462 };

const char *const nhl94_league_files[LEAGUE_FILES] = { "teams.csv", "colors.csv", "goalies.csv", "players.csv", "lines.csv" };

typedef struct { char name[32]; int number, start, hair; char pos; uint8_t rating[14]; uint32_t photo; } Player;
typedef struct {
    char abbr[4], city[20], nick[16], arena[28], banner[2][24], conference[16];
    int rating, offense, defense, players, count[3];            /* goalies, forwards, defense */
    Player player[MAX_PLAYERS];
    uint8_t line[8][8], has_line[8], has_kit[2];
    uint16_t kit[2][16], logo_color[11];
    int has_logo; uint8_t logo[48 * 48], ice[48 * 32];
} Team;
typedef struct { Team team[MAX_TEAMS]; int teams, playoffs; char *why; size_t why_size; const char *file; int row; } League;

static int fail(League *l, const char *format, ...)
{
    va_list a; int n = l->row ? snprintf(l->why, l->why_size, "%s, line %d: ", l->file, l->row) : 0;
    va_start(a, format); vsnprintf(l->why + n, l->why_size - (size_t)n, format, a); va_end(a);
    return 0;
}

/* ---- reading the files ---- */
typedef struct { const char *at; char text[1024], *cell[COLUMNS], names[1024], *name[COLUMNS]; int cells, columns; } Csv;

static int split(char *s, char **cell)
{
    int n = 0;
    while (n < COLUMNS) {
        char *out = s; int quoted = *s == '"';
        cell[n++] = out;
        if (quoted) s++;
        while (*s && (quoted || *s != ',')) {
            if (quoted && *s == '"') { if (s[1] != '"') { quoted = 0; s++; continue; } s++; }
            *out++ = *s++;
        }
        int more = *s == ',';
        while (out > cell[n - 1] && isspace((unsigned char)out[-1])) out--;
        *out = 0;
        while (isspace((unsigned char)*cell[n - 1])) cell[n - 1]++;
        if (!more) break;
        s++;
    }
    return n;
}
static int next_line(League *l, Csv *c)
{
    while (*c->at) {
        size_t n = strcspn(c->at, "\r\n"), k = n < sizeof c->text - 1 ? n : sizeof c->text - 1;
        memcpy(c->text, c->at, k); c->text[k] = 0;
        c->at += n; if (*c->at == '\r') c->at++; if (*c->at == '\n') c->at++;
        l->row++;
        if (c->text[strspn(c->text, " \t,")] && c->text[0] != '#') return 1;
    }
    return 0;
}
static void open_csv(League *l, Csv *c, int file, const char *text)
{
    memset(c, 0, sizeof *c); l->file = nhl94_league_files[file]; l->row = 0;
    c->at = !strncmp(text, "\xEF\xBB\xBF", 3) ? text + 3 : text;       /* spreadsheets like to put this first */
    if (next_line(l, c)) { strcpy(c->names, c->text); c->columns = split(c->names, c->name); }
}
static int next_row(League *l, Csv *c) { if (!next_line(l, c)) { l->row = 0; return 0; } c->cells = split(c->text, c->cell); return 1; }
static const char *get(const Csv *c, const char *name)
{
    for (int i = 0; i < c->columns; i++) if (!strcmp(c->name[i], name)) return i < c->cells ? c->cell[i] : "";
    return "";
}
static int number(League *l, const Csv *c, const char *name, int low, int high, int *out)
{
    const char *s = get(c, name); char *end; long v = strtol(s, &end, 10);
    if (!*s || *end || v < low || v > high) return fail(l, "%s should be a number from %d to %d, not \"%s\"", name, low, high, s);
    *out = (int)v; return 1;
}

/* The console's letters have no accents: é becomes e. */
static void plain(char *out, size_t size, const char *s)
{
    static const char ACCENTED[3 * 64 + 1] =       /* U+00C0 to U+017F */
        "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"
        "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlL"
        "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    size_t n = 0;
    for (; *s && n + 1 < size; s++) {
        unsigned char c = (unsigned char)*s, d = (unsigned char)s[1];
        if (c >= 0xC3 && c <= 0xC5 && d >= 0x80 && d <= 0xBF) { out[n++] = ACCENTED[(c - 0xC3) * 64 + d - 0x80]; s++; }
        else if (c == 0xE2 && d == 0x80 && s[2]) { out[n++] = '\''; s += 2; }                /* a curly apostrophe */
        else if (c >= 32 && c < 127) out[n++] = (char)c;
    }
    out[n] = 0;
}
static int words(League *l, const Csv *c, const char *name, char *out, size_t size)
{
    char all[128]; plain(all, sizeof all, get(c, name));
    if (!all[0]) return fail(l, "%s is empty", name);
    if (strlen(all) >= size) return fail(l, "%s \"%s\" is too long: %d letters at most", name, all, (int)size - 1);
    strcpy(out, all); return 1;
}
/* The game has room for 19 letters: Mellissa Channell-Watkins becomes M. Channell-Watkins. */
static int player_name(League *l, const Csv *c, char *out, size_t size)
{
    char all[128]; plain(all, sizeof all, get(c, "name"));
    char *last = strchr(all, ' ');
    if (strlen(all) > 19 && last) { all[1] = '.'; memmove(all + 2, last, strlen(last) + 1); }
    if (strlen(all) > 19) all[19] = 0;
    if (!all[0]) return fail(l, "name is empty");
    memcpy(out, all, strlen(all) + 1 < size ? strlen(all) + 1 : size); return 1;
}
static Team *find_team(League *l, const Csv *c)
{
    for (int t = 0; t < l->teams; t++) if (!strcmp(l->team[t].abbr, get(c, "team"))) return &l->team[t];
    fail(l, "there's no team \"%s\" in teams.csv", get(c, "team")); return NULL;
}
static int color(League *l, const Csv *c, const char *name, int rgb[3])
{
    const char *s = get(c, name); char *end; long v = strtol(s, &end, 16);
    if (strlen(s) != 6 || *end) return fail(l, "%s should be a color such as CC0000, not \"%s\"", name, s);
    rgb[0] = (int)(v >> 16 & 255); rgb[1] = (int)(v >> 8 & 255); rgb[2] = (int)(v & 255); return 1;
}
/* The console's nearest color, moved by some of its 8 steps towards white or black. */
static uint16_t shade(const int rgb[3], int steps)
{
    uint16_t out = 0;
    for (int i = 0; i < 3; i++) {
        int v = (rgb[i] * 7 + 127) / 255 + steps; v = v < 0 ? 0 : v > 7 ? 7 : v;
        out |= (uint16_t)(v << (i * 4 + 1));
    }
    return out;
}

static int read_teams(League *l, Csv *c)
{
    while (next_row(l, c)) {
        if (l->teams == MAX_TEAMS) return fail(l, "%d teams at most", MAX_TEAMS);
        Team *t = &l->team[l->teams];
        for (int i = 0; i < l->teams; i++) if (!strcmp(l->team[i].abbr, get(c, "team"))) return fail(l, "%s is here twice", get(c, "team"));
        if (!words(l, c, "team", t->abbr, sizeof t->abbr) || !words(l, c, "city", t->city, 18) || !words(l, c, "nickname", t->nick, 15) ||
            !words(l, c, "arena", t->arena, 27) || !number(l, c, "rating", 0, 99, &t->rating) || !number(l, c, "offense", 0, 7, &t->offense) ||
            !number(l, c, "defense", 0, 7, &t->defense) || !words(l, c, "banner_top", t->banner[0], 24) || !words(l, c, "banner_bottom", t->banner[1], 24)) return 0;
        plain(t->conference, sizeof t->conference, get(c, "conference"));
        l->teams++;
    }
    return l->teams >= 2 ? 1 : fail(l, "teams.csv needs at least two teams");
}
static int read_colors(League *l, Csv *c)
{
    while (next_row(l, c)) {
        Team *t = find_team(l, c); int jersey[3], stripe[3], trim[3], pants[3], away = !strcmp(get(c, "kit"), "away");
        if (!t) return 0;
        if (!away && strcmp(get(c, "kit"), "home")) return fail(l, "kit should be home or away");
        if (!color(l, c, "jersey", jersey) || !color(l, c, "stripe", stripe) || !color(l, c, "trim", trim) || !color(l, c, "pants", pants)) return 0;
        const uint16_t k[16] = { 0xEE8, 0x888, 0x000, shade(pants, -1), shade(pants, 0), shade(pants, 1), 0x88C, 0x66A, shade(stripe, -1), shade(stripe, 0),
                                 shade(trim, 0), shade(jersey, jersey[0] + jersey[1] + jersey[2] > 600 ? -1 : 1), shade(jersey, 0),
                                 shade(jersey, jersey[0] + jersey[1] + jersey[2] > 600 ? -2 : -1), 0x48C, 0xA84 };
        memcpy(t->kit[away], k, sizeof k); t->has_kit[away] = 1;
    }
    for (int i = 0; i < l->teams; i++) if (!l->team[i].has_kit[0] || !l->team[i].has_kit[1]) return fail(l, "colors.csv needs home and away rows for %s", l->team[i].abbr);
    return 1;
}

/* Where each column goes among the 14 ratings. Weight and hand are done apart. */
static const struct { const char *name; int at; } SKATER[] = { { "agility", 1 }, { "speed", 2 }, { "off_awareness", 3 }, { "def_awareness", 4 }, { "shot_power", 5 }, { "checking", 6 },
    { "stick_handling", 8 }, { "shot_accuracy", 9 }, { "endurance", 10 }, { "shoot_or_pass", 11 }, { "pass_accuracy", 12 }, { "aggressiveness", 13 }, { NULL, 0 } },
    GOALIE[] = { { "agility", 1 }, { "speed", 2 }, { "def_awareness", 4 }, { "puck_control", 5 }, { "stick_right", 10 }, { "stick_left", 11 }, { "glove_right", 12 }, { "glove_left", 13 }, { NULL, 0 } };
#define LIGHTEST 100        /* pounds for a weight of 0. The cartridge has 140, too heavy for this league. Each step is 8 more. */

static int read_people(League *l, Csv *c, int goalies)
{
    while (next_row(l, c)) {
        Team *t = find_team(l, c); Player p = { .pos = 'G' }; int v;
        if (!t) return 0;
        const char *pos = get(c, "pos"), *hand = get(c, "hand");
        if (!goalies) { if (strcmp(pos, "F") && strcmp(pos, "D")) return fail(l, "pos should be F or D"); p.pos = pos[0]; }
        if (strcmp(hand, "L") && strcmp(hand, "R")) return fail(l, "hand should be L or R");
        if (!player_name(l, c, p.name, sizeof p.name) || !number(l, c, "number", 0, 99, &p.number) || !number(l, c, "weight", LIGHTEST, LIGHTEST + 8 * 15, &v)) return 0;
        p.rating[0] = (uint8_t)((v - LIGHTEST + 4) / 8 > 15 ? 15 : (v - LIGHTEST + 4) / 8);
        p.rating[7] = hand[0] == 'R';
        const char *hair = get(c, "hair"); static const char *const HAIR[HAIR_COLORS] = { "", "blonde", "brown", "black" };
        while (p.hair < HAIR_COLORS && strcmp(HAIR[p.hair], hair)) p.hair++;
        if (p.hair == HAIR_COLORS) return fail(l, "hair should be blonde, brown or black, or empty for any");
        if (!p.hair) { uint32_t h = 2166136261u; for (const char *s = p.name; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; h = (h ^ h >> 15) % 10; p.hair = h < 3 ? HAIR_BLONDE : h < 7 ? HAIR_BROWN : HAIR_BLACK; }
        if (goalies && !number(l, c, "start", 1, 15, &p.start)) return 0;
        for (int i = 0; (goalies ? GOALIE : SKATER)[i].name; i++) { if (!number(l, c, (goalies ? GOALIE : SKATER)[i].name, 0, 6, &v)) return 0; p.rating[(goalies ? GOALIE : SKATER)[i].at] = (uint8_t)v; }
        for (int i = 0; i < t->players; i++) if (t->player[i].number == p.number) return fail(l, "%s and %s both wear %d", t->player[i].name, p.name, p.number);
        if (t->players == MAX_PLAYERS) return fail(l, "%s has more than %d players", t->abbr, MAX_PLAYERS);
        int kind = p.pos == 'G' ? 0 : p.pos == 'F' ? 1 : 2, at = t->players;      /* goalies first, then forwards, then defense */
        for (int i = 0, end = 0; i <= kind; i++) { end += t->count[i]; at = end; }
        memmove(&t->player[at + 1], &t->player[at], (size_t)(t->players - at) * sizeof p);
        t->player[at] = p; t->players++; t->count[kind]++;
    }
    return 1;
}
static int read_lines(League *l, Csv *c)
{
    static const char *const LINE[8] = { "OFF", "SC1", "SC2", "CHK", "PP1", "PP2", "PK1", "PK2" }, *const SPOT[7] = { "G", "LD", "RD", "LW", "C", "RW", "X" };
    while (next_row(l, c)) {
        Team *t = find_team(l, c); int k = 0, v;
        if (!t) return 0;
        while (k < 8 && strcmp(LINE[k], get(c, "line"))) k++;
        if (k == 8) return fail(l, "line should be OFF, SC1, SC2, CHK, PP1, PP2, PK1 or PK2");
        for (int s = 0; s < 7; s++) {
            int i = 0;
            if (!number(l, c, SPOT[s], 0, 99, &v)) return 0;
            while (i < t->players && t->player[i].number != v) i++;
            if (i == t->players) return fail(l, "nobody on %s wears %d", t->abbr, v);
            if ((s == 0) != (t->player[i].pos == 'G')) return fail(l, "%s can't play %s", t->player[i].name, SPOT[s]);
            for (int j = 0; j < s; j++) if (t->line[k][j] == i + 1) return fail(l, "%s is on this line twice", t->player[i].name);
            t->line[k][s] = (uint8_t)(i + 1);
        }
        t->has_line[k] = 1;
    }
    return 1;
}
static int check(League *l)
{
    static const int LEAST[3] = { 1, 9, 6 }, MOST[3] = { 4, 15, 15 }; static const char *const KIND[3] = { "goalies", "forwards", "defense" };
    for (int i = 0; i < l->teams; i++) {
        Team *t = &l->team[i];
        for (int k = 0; k < 3; k++) if (t->count[k] < LEAST[k] || t->count[k] > MOST[k]) return fail(l, "%s has %d %s, and needs %d to %d", t->abbr, t->count[k], KIND[k], LEAST[k], MOST[k]);
        for (int k = 0; k < 8; k++) if (!t->has_line[k]) return fail(l, "lines.csv needs all eight lines for %s", t->abbr);
    }
    return 1;
}

/* ---- building the tables ---- */
typedef struct { uint8_t *rom; uint32_t at; } Out;
static uint32_t u16(const uint8_t *p) { return (uint32_t)(p[0] << 8 | p[1]); }
static uint32_t u32(const uint8_t *p) { return u16(p) << 16 | u16(p + 2); }
static void set16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void set32(uint8_t *p, uint32_t v) { set16(p, v >> 16); set16(p + 2, v); }
static void put8(Out *o, uint32_t v) { if (o->at < CART + SPACE) o->rom[o->at] = (uint8_t)v; o->at++; }        /* apply() checks the end */
static void put16(Out *o, uint32_t v) { put8(o, v >> 8); put8(o, v); }
static void put32(Out *o, uint32_t v) { put16(o, v >> 16); put16(o, v); }
static void put_words(Out *o, const char *s) { size_t n = strlen(s), all = n + (n & 1); put16(o, (uint32_t)all + 2); for (size_t i = 0; i < all; i++) put8(o, i < n ? (uint8_t)s[i] : 0); }

/* An 8 x 8 tile out of a picture that's `wide` pixels across. */
static void put_tile(Out *o, const uint8_t *px, int wide, int tx, int ty) { for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x += 2) { const uint8_t *p = px + (ty * 8 + y) * wide + tx * 8 + x; put8(o, (uint32_t)(p[0] << 4 | p[1])); } }

/* The lettering on the cartridge's banners, cut into letters, so new names match the old ones. */
typedef struct { int wide; uint16_t row[8]; } Glyph;       /* bit 15 is the left */
static void cut_letters(const uint8_t *rom, Glyph glyph[128])
{
    static const char *const NAME[28] = { "ANAHEIM", "BOSTON", "BUFFALO", "CALGARY", "CHICAGO", "DALLAS", "DETROIT", "EDMONTON", "FLORIDA", "HARTFORD", "LOS ANGELES", "MONTREAL",
        "NEW JERSEY", "NEW YORK", "NEW YORK", "OTTAWA", "PHILADELPHIA", "PITTSBURGH", "QUEBEC", "SAN JOSE", "ST. LOUIS", "TAMPA BAY", "TORONTO", "VANCOUVER", "WASHINGTON", "WINNIPEG", "ALL STARS E.", "ALL STARS W." };
    const uint8_t *art = rom + BLOCKS, *map = art + u32(art + 4) + 4;
    memset(glyph, 0, 128 * sizeof *glyph);
    for (int t = 0; t < 28; t++) {
        uint8_t column[90] = { 0 }; int from[24], to[24], n = 0, letters = 0; const char *s = NAME[t];
        for (int x = 3; x < 85; x++) for (int y = 0; y < 8; y++) {          /* the letters are 8 high, 3 down */
            uint32_t cell = u16(map + 2 * ((t * 2 + (y + 3) / 8) * 11 + x / 8)); const uint8_t *tile = art + 10 + (cell & 0x7FF) * 32;
            int tx = cell & 0x800 ? 7 - x % 8 : x % 8, ty = cell & 0x1000 ? 7 - (y + 3) % 8 : (y + 3) % 8, v = tile[ty * 4 + tx / 2] >> (tx & 1 ? 0 : 4) & 15;
            if (v == 1) column[x] |= (uint8_t)(0x80 >> y);
        }
        for (int x = 3; x < 86 && n < 24; x++) { if (column[x] && !column[x - 1]) from[n] = x; if (!column[x] && column[x - 1]) to[n++] = x; }
        for (const char *q = s; *q; q++) letters += *q != ' ';
        if (n != letters) continue;             /* two of its letters touch; other names have them apart */
        for (int k = 0; *s; s++) {
            if (*s == ' ') continue;
            Glyph *g = &glyph[(int)*s]; int w = to[k] - from[k];
            if (!g->wide && w <= 16) { g->wide = w; for (int x = 0; x < w; x++) for (int y = 0; y < 8; y++) if (column[from[k] + x] & 0x80 >> y) g->row[y] |= (uint16_t)(0x8000 >> x); }
            k++;
        }
    }
}
static int glyph_for(const Glyph glyph[128], char c, Glyph *g)
{
    c = (char)toupper((unsigned char)c);
    if (c == ' ') { g->wide = 4; memset(g->row, 0, sizeof g->row); return 1; }
    *g = glyph[(int)c & 127]; return g->wide > 0;
}
static int name_wide(const Glyph glyph[128], const char *s) { int w = 0; Glyph g; for (; *s; s++) if (glyph_for(glyph, *s, &g)) w += g.wide + 1; return w ? w - 1 : 0; }

/* Lettering with its shadow, a pixel right and down, `big` times the size. */
static void write_name(uint8_t *px, int wide, int high, const Glyph glyph[128], const char *s, int left, int top, int big, int ink, int shadow)
{
    for (int pass = 0; pass < 2; pass++) {
        int at = left, off = pass ? 0 : 1; Glyph g;
        for (const char *q = s; *q; q++) {
            if (!glyph_for(glyph, *q, &g)) continue;
            for (int y = 0; y < 8 * big; y++) for (int x = 0; x < g.wide * big; x++) {
                int X = at + x + off, Y = top + y + off;
                if (g.row[y / big] & 0x8000 >> x / big && X >= 0 && X < wide && Y >= 0 && Y < high) px[Y * wide + X] = (uint8_t)(pass ? ink : shadow);
            }
            at += (g.wide + 1) * big;
        }
    }
}

/* The colors of a banner's half: the arena has its own, so there's a fixed choice. */
static int banner_color(League *l, const char *s, int out[2])
{
    static const struct { const char *name; int at; } HAS[] = { { "gold", 5 }, { "orange", 6 }, { "black", 7 }, { "blue", 8 }, { "navy", 9 }, { "green", 10 }, { "darkgreen", 11 }, { "rust", 12 }, { "maroon", 13 } };
    char one[24]; const char *plus = strchr(s, '+');
    for (int k = 0; k < 2; k++) {
        if (k && plus) snprintf(one, sizeof one, "%s", plus + 1); else snprintf(one, sizeof one, "%.*s", (int)(plus ? plus - s : (long)strlen(s)), s);
        out[k] = -1;
        for (size_t i = 0; i < sizeof HAS / sizeof *HAS; i++) if (!strcmp(HAS[i].name, one)) out[k] = HAS[i].at;
        if (out[k] < 0) return fail(l, "\"%s\" isn't one of the banner colors", one);
    }
    return 1;
}

/* Name banners: 88 x 16 for every team, in one picture. arena: the ones in the arena's colors, else the setup screen's. */
static uint32_t put_banners(Out *o, League *l, const Glyph glyph[128], int arena)
{
    static uint8_t px[MAX_TEAMS * 16 * 88]; const uint8_t *old = o->rom + (arena ? BLOCKS : BITMAPS); uint32_t start = o->at; int tiles = l->teams * 22;
    for (int t = 0; t < l->teams; t++) {
        const Team *m = &l->team[t]; uint8_t *p = px + t * 16 * 88; int half[2][2];
        if (!banner_color(l, m->banner[0], half[0]) || !banner_color(l, m->banner[1], half[1])) return 0;
        for (int y = 0; y < 16; y++) for (int x = 0; x < 88; x++) {
            int edge = arena ? !y || !x ? 1 : y == 15 || x == 87 ? 4 : y == 1 || x == 1 ? 2 : y == 14 || x == 86 ? 3 : 0 : !y || !x || y == 15 || x == 87 ? 5 : y == 1 || x == 1 || y == 14 || x == 86 ? 6 : 0;
            p[y * 88 + x] = (uint8_t)(edge ? edge : arena ? half[y > 7][(x + y) & 1] : y > 7 ? 2 : 1);
        }
        const char *name = name_wide(glyph, m->nick) <= 82 ? m->nick : m->city;
        write_name(p, 88, 14, glyph, name, (88 - name_wide(glyph, name)) / 2, 3, 1, arena ? 1 : 5, arena ? 4 : 6);
    }
    put32(o, 10 + (uint32_t)tiles * 32); put32(o, 10 + (uint32_t)tiles * 32 + 0x80); put16(o, (uint32_t)tiles);
    for (int y = 0; y < l->teams * 2; y++) for (int x = 0; x < 11; x++) put_tile(o, px, 88, x, y);
    for (int i = 0; i < 0x80; i++) put8(o, old[u32(old) + (uint32_t)i]);        /* its colors, as they were */
    put16(o, 11); put16(o, (uint32_t)l->teams * 2);
    for (int i = 0; i < tiles; i++) put16(o, 0x2000u | (uint32_t)i);
    return start;
}

/* Without a logo of its own: a puck in the home colors with the team's letters across it. */
enum { L_INK = 5, L_DARK, L_MAIN, L_RING, L_EDGE };       /* the first two are also the setup banner's lettering */
static uint32_t put_picture(Out *o, const uint8_t *px)
{
    uint32_t start = o->at;
    put32(o, 10 + 36 * 32); put32(o, 10 + 36 * 32); put16(o, 36);
    for (int i = 0; i < 36; i++) put_tile(o, px, 48, i % 6, i / 6);
    put16(o, 6); put16(o, 6);
    for (uint32_t i = 0; i < 36; i++) put16(o, 0x2000u | i);
    return start;
}
static uint32_t put_logo(Out *o, const Team *t, const Glyph glyph[128])
{
    uint8_t px[48 * 48];
    if (t->has_logo) return put_picture(o, t->logo);
    for (int y = 0; y < 48; y++) for (int x = 0; x < 48; x++) {
        int d = (2 * x - 47) * (2 * x - 47) + (2 * y - 47) * (2 * y - 47);
        px[y * 48 + x] = (uint8_t)(d > 47 * 47 ? 0 : d > 44 * 44 ? L_EDGE : d > 37 * 37 ? L_RING : d > 34 * 34 ? L_EDGE : L_MAIN);
    }
    int wide = name_wide(glyph, t->abbr), big = wide * 2 <= 47 ? 2 : 1;
    for (int x = 0; x < 48; x++) if (big == 2) for (int y = 14; y < 34; y++) if (px[y * 48 + x]) px[y * 48 + x] = y == 14 || y == 33 ? L_EDGE : L_MAIN;
    write_name(px, 48, 48, glyph, t->abbr, (48 - wide * big) / 2, 24 - 4 * big, big, L_INK, L_DARK);
    return put_picture(o, px);
}
/* The logo or letters at centre ice, 48 x 32, in the home jersey's colors. */
static uint32_t put_ice(Out *o, const Team *t, const Glyph glyph[128])
{
    uint8_t px[48 * 32] = { 0 }; uint32_t start = o->at; int wide = name_wide(glyph, t->abbr), big = wide * 2 <= 47 ? 2 : 1;
    if (t->has_logo) memcpy(px, t->ice, sizeof px);
    else write_name(px, 48, 32, glyph, t->abbr, (48 - wide * big) / 2, 16 - 4 * big, big, 12, 9);
    put32(o, 0); put32(o, 0); put16(o, 24);
    for (int i = 0; i < 24; i++) put_tile(o, px, 48, i % 6, i / 6);
    return start;
}

static uint32_t put_team(Out *o, const Team *t)
{
    uint32_t start = o->at, starts = 0; uint8_t *head = o->rom + start;
    for (int i = 0; i < 6; i++) put16(o, 0);
    set16(head + 2, o->at - start); for (int k = 0; k < 2; k++) for (int i = 0; i < 16; i++) put16(o, t->kit[k][i]);
    /* how it does in games the computer only simulates, then what its ratings gain or lose: on power plays, at home, and away */
    set16(head + 8, o->at - start); put8(o, (uint32_t)(t->offense << 4 | t->defense)); put8(o, 0x11); put8(o, 0x11); put8(o, (uint32_t)t->count[1] << 4);
    set16(head + 10, o->at - start); for (int i = 0; i < 4; i++) starts = starts << 4 | (uint32_t)(i < t->count[0] ? t->player[i].start : 0); put16(o, starts);
    set16(head + 6, o->at - start); for (int k = 0; k < 8; k++) for (int i = 0; i < 8; i++) put8(o, t->line[k][i]);
    set16(head, o->at - start);
    for (int i = 0; i < t->players; i++) {
        const Player *p = &t->player[i];
        put_words(o, p->name); put8(o, (uint32_t)(p->number / 10 << 4 | p->number % 10));
        for (int k = 0; k < 14; k += 2) put8(o, (uint32_t)(p->rating[k] << 4 | p->rating[k + 1]));
    }
    put16(o, 2);
    set16(head + 4, o->at - start); put_words(o, t->city); put_words(o, t->abbr); put_words(o, t->nick); put_words(o, t->arena);
    return start;
}

/* Points the code that reads a table at ours. Every place it's used is an instruction that holds the whole address. */
static int move_table(uint8_t *rom, uint32_t from, uint32_t to)
{
    int found = 0;
    for (uint32_t p = 0x202; p + 4 <= CART; p += 2) {
        if (u32(rom + p) == from && (u16(rom + p - 2) & 0xF1FF) == 0x207C) { set32(rom + p, to); found++; }
        /* the banners' tiles, 8 bytes in */
        else if ((from == BLOCKS || from == BITMAPS) && u32(rom + p) == from + 8 && (u16(rom + p - 2) & 0xF1FF) == 0x207C) { set32(rom + p, to + 8); found++; }
    }
    return found;
}

static void fix_code(Out *o, const League *l)
{
    uint8_t *r = o->rom; uint32_t n = (uint32_t)l->teams;
    /* How many teams there are, in the setup screen's choices and the record book. */
    set16(r + 0xF7922, n); set16(r + 0xF7924, n); set16(r + 0xF7934, n); set16(r + 0xF7936, n);
    set16(r + 0xFEC64, n - 1); set16(r + 0xFBAC4, n - 1);
    r[0xF79E5] = (uint8_t)n; r[0x18033] = (uint8_t)n; set16(r + 0x17D36, n - 1); r[0x17D3D] = (uint8_t)(n - 1);
    /* The setup screen starts on Montreal and Los Angeles, and after a demo on two random teams, which could be the same one twice.
     * Start on our first two instead. */
    set32(r + 0x17C92, 0x00000001);
    set16(r + 0xF73E6, 0x7000); set16(r + 0xF73F2, 0x7001);
    for (int i = 0; i < 3; i++) { set16(r + 0xF73E8 + 2 * i, 0x4E71); set16(r + 0xF73F4 + 2 * i, 0x4E71); }
    /* It also draws 16 other teams at random, for the scores from around the league, and never takes one twice. With fewer than 18 it
     * would look for ever. So once every team has been drawn, start over with all of them. */
    if (n < 18) {
        uint32_t draw = o->at, all = (uint32_t)((1ull << n) - 1);
        put16(o, 0x0C83); put32(o, all); put16(o, 0x6602); put16(o, 0x7600);               /* all of them? forget who's been drawn */
        put16(o, 0x7000 | n); put16(o, 0x4EB9); put32(o, 0x11086); put16(o, 0x01C3);        /* a random one, marked as drawn */
        put16(o, 0x66F4); put16(o, 0x4E75);                                                 /* taken already: another */
        set16(r + 0x18032, 0x4EF9); set32(r + 0x18034, draw);
    }
    /* Without playoffs, the play modes go straight from a regular game to a shootout: when the mode is changed, step by
     * -1 from the first (round to the last) and by +1 from the last (round to the first). */
    if (!l->playoffs) {
    uint32_t change = 0xF7942, stub = o->at, past = change + 4 + u16(r + change + 4);
    static const uint16_t STEP[] = { 0x4A47, 0x661A,       /* not the mode's row? */
        0x4A42, 0x6710,                                     /* not a change? */
        0x4A78, 0xD048, 0x6604, 0x74FF, 0x6006, 0x7401, 0x6002, 0x4E71 };
    for (size_t i = 0; i < sizeof STEP / sizeof *STEP; i++) put16(o, STEP[i]);
    put16(o, 0x4EF9); put32(o, change + 6); put16(o, 0x4EF9); put32(o, past);
    set16(r + change, 0x4EF9); set32(r + change + 2, stub);
    }
    /* The lightest player the roster screen can show. */
    set16(r + 0x8E92, LIGHTEST);
}

/* The code we change, as it is in the cartridge. Anything else there, and we leave the ROM alone. */
static int is_cartridge(const uint8_t *r)
{
    static const struct { uint32_t at, is; } SURE[] = { { 0xF7920, 0x0008001C }, { 0xF7924, 0x001C0003 }, { 0xF7932, 0x000C001C }, { 0xFEC62, 0x323C001B }, { 0xFBAC2, 0x3E3C001B },
        { 0xF73E6, 0x701C4EB9 }, { 0xF73F2, 0x701C4EB9 }, { 0xF79E4, 0x781ABE7C }, { 0x18032, 0x701A6100 }, { 0x1803A, 0x66F64E75 }, { 0x17C92, 0x000B000A }, { 0x17D34, 0xB47C0019 }, { 0x17D3A, 0x00047419 },
        { 0xF7942, 0x4A476600 }, { 0x8E90, 0x0640008C }, { 0xFFAC0, 0x700091C8 }, { 0xFFADC, 0x8AB9F121 },
        { 0x17D52, 0x4278CEEC }, { 0x17D56, 0x31FC0007 }, { 0x17D70, 0x42680004 }, { 0x184AA, 0x42680004 }, { 0x17E04, 0x0C780002 }, { 0x17436, 0x327CCEF4 }, { 0x1743A, 0x207C0001 }, { 0x17604, 0x302A0004 },
        { 0x17612, 0x302A0006 }, { 0x174CC, 0x43FA0210 }, { 0x174E4, 0x4A78CEEC }, { 0x1757E, 0x3238CEEC }, { TEAM_LIST, 0x5330 } };
    for (size_t i = 0; i < sizeof SURE / sizeof *SURE; i++) if (u32(r + SURE[i].at) != SURE[i].is) { fprintf(stderr, "[league] $%06X is %08X\n", SURE[i].at, u32(r + SURE[i].at)); return 0; }
    return 1;
}

/* A logo has 11 colors: white and black, which the setup screen's lettering shares, and 9 of its own. */
static void get_logo(Team *t, int (*picture)(const char *, Picture *))
{
    Picture p, ice; static const uint8_t USE[] = { 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13 }; uint16_t home[sizeof USE];
    char name[24]; snprintf(name, sizeof name, "logos/%s", t->abbr);
    if (!picture || !picture(name, &p)) return;
    t->logo_color[0] = 0xEEE; t->logo_color[1] = 0x000;
    nhl94_picture_fit(&p, t->logo, 48, 48, t->logo_color, 2, 11, 5);
    strcat(name, "-ice"); int own = picture(name, &ice);
    for (size_t i = 0; i < sizeof USE; i++) home[i] = t->kit[0][USE[i]];
    nhl94_picture_fit(own ? &ice : &p, t->ice, 48, 32, home, (int)sizeof USE, (int)sizeof USE, 1);
    for (int i = 0; i < 48 * 32; i++) if (t->ice[i]) t->ice[i] = USE[t->ice[i] - 1];
    t->has_logo = 1; free(p.rgba); if (own) free(ice.rgba);
}

/* 3 bits a dot, in the order of its tiles. The game reads these itself, so they can be anywhere. */
static void put_photos(Out *o, Team *t, int (*picture)(const char *, Picture *))
{
    static uint8_t px[48 * 48];
    for (int i = 0; picture && i < t->players; i++) {
        char name[24]; Picture p; snprintf(name, sizeof name, "photos/%s-%d", t->abbr, t->player[i].number);
        if (!picture(name, &p)) continue;
        nhl94_picture_photo(&p, px); free(p.rgba);
        o->at += o->at & 1; t->player[i].photo = o->at;
        put32(o, 0); put32(o, 0); put16(o, 36);             /* no colors or map of its own: it uses the cartridge's */
        for (int k = 0; k < 36 * 8; k++) {
            const uint8_t *q = px + (k / 48 * 8 + k % 8) * 48 + k / 8 % 6 * 8; uint32_t bits = 0;
            for (int x = 0; x < 8; x++) bits = bits << 3 | q[x];
            put8(o, bits >> 16); put8(o, bits >> 8); put8(o, bits);
        }
    }
}

/* ---- the title screen ---- */
uint8_t *nhl94_title_art; int nhl94_title_w;      /* nhl94_league.h */
enum { PAINTING = 0x4E45C, SHIELD = 0x52DAA, PLAYERS_BADGE = 0x5338C, LETTERING = 0x5394E, LETTERS_W = 224, LETTERS_H = 48 };

/* A picture the way the cartridge keeps them: tiles, colors, then which tile goes where. px has a color line in its upper half, 0 for
 * clear, and each tile keeps to one line. Tiles that repeat, mirrored or not, are kept once. */
static uint32_t put_image(Out *o, const uint8_t *px, int stride, int w, int h, const uint16_t color[64])
{
    o->at += o->at & 1;
    uint32_t start = o->at; uint8_t *head = o->rom + start; uint16_t map[32 * 28]; int n = 0;
    put32(o, 0); put32(o, 0); put16(o, 0);
    for (int c = 0; c < w * h; c++) {
        const uint8_t *p = px + (c / w * stride + c % w) * 8; uint8_t tile[4][32]; int line = 0, k = 0, flip = 0;
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) if (p[y * stride + x]) line = p[y * stride + x] >> 4;
        for (int f = 0; f < 4; f++) for (int y = 0; y < 8; y++) for (int x = 0; x < 4; x++) {
            const uint8_t *q = p + (f & 2 ? 7 - y : y) * stride; int a = x * 2, b = a + 1;
            tile[f][y * 4 + x] = (uint8_t)((q[f & 1 ? 7 - a : a] & 15) << 4 | (q[f & 1 ? 7 - b : b] & 15));
        }
        for (; k < n; k++) { for (flip = 0; flip < 4 && memcmp(o->rom + start + 10 + k * 32, tile[flip], 32); flip++); if (flip < 4) break; }
        if (k == n) { flip = 0; n++; for (int i = 0; i < 32; i++) put8(o, tile[0][i]); }
        map[c] = (uint16_t)(line << 13 | (flip & 2 ? 0x1000 : 0) | (flip & 1 ? 0x800 : 0) | k);
    }
    set16(head + 8, (uint32_t)n); set32(head, o->at - start); for (int i = 0; i < 64; i++) put16(o, color[i]);
    set32(head + 4, o->at - start); put16(o, (uint32_t)w); put16(o, (uint32_t)h); for (int i = 0; i < w * h; i++) put16(o, map[i]);
    return start;
}

/* The lettering's inside, from our two letters' shapes: rows 3 to 42, as in the cartridge's. */
static int in_letter(char c, int x, int y)
{
    if (y < 3 || y > 42) return 0;
    if (c == 'P') {
        if (x < 0 || x > 16) return 0;
        if ((y < 5 || y > 40) && x < 7) return 1;
        if (x >= 1 && x < 6) return 1;
        return y <= 25 && x >= 1 && x <= 16 - (y < 5 ? 5 - y : 0) - (y > 22 ? y - 22 : 0) && !(y >= 10 && y <= 18 && x >= 6 && x < 11);
    }
    if (x < 0 || x > 28) return 0;
    if (x > 14) x = 28 - x;                         /* the W's halves mirror each other */
    int out = (32 * (y - 3) + 195) / 390, mid = (120 * 33 - 44 * (y - 9) + 165) / 330, far = 28 - mid - 4;
    return (y < 5 && x < 6) || (x >= out && x < out + 5) || (y >= 9 && ((x >= mid && x < mid + 5) || (x >= far && x < far + 5)));
}
/* How near a dot is to the letter: 1 in it, 2 its gray rim, 3 its white one, 4 the black around that. */
static int rim(char c, int x, int y)
{
    if (in_letter(c, x, y)) return 1;
    int best = 9;
    for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) {
        int a = abs(dx), b = abs(dy), d = a > b ? a : b;           /* one step any way, then steps straight along */
        if (!d || !in_letter(c, x + dx, y + dy)) continue;
        int steps = (a ? a - 1 : 0) + (b ? b - 1 : 0) + 1; if (steps < best) best = steps;
    }
    return best > 3 ? 0 : best + 1;
}
static void draw_letter(uint8_t *px, char c, int left, const uint8_t *fill)
{
    for (int y = 0; y < LETTERS_H; y++) for (int x = -4; x < 34; x++) {
        int at = left + x, r = rim(c, x, y); uint8_t *p = &px[y * LETTERS_W + at];
        if (at < 0 || at >= LETTERS_W) continue;
        if (r && r < 4) *p = r == 1 ? fill[y] : r == 2 ? 12 : 8;
        else if (!*p && (r == 4 || (rim(c, x + 1, y - 1) | 1) == 3 || (rim(c, x + 2, y - 2) | 1) == 3)) *p = 15;
    }
}
/* PWHL HOCKEY: H, L and HOCKEY are the cartridge's, which spells NHL HOCKEY 94. P and W are ours in the same style. The 94 has its own
 * place, because it all doesn't fit in one row. */
static void letter_title(const uint8_t *rom, uint8_t *px, uint8_t *year)
{
    static uint8_t old[LETTERS_H][240]; const uint8_t *art = rom + LETTERING, *map = art + u32(art + 4) + 4; uint8_t fill[LETTERS_H];
    for (int y = 0; y < LETTERS_H; y++) for (int x = 0; x < 240; x++) {
        uint32_t cell = u16(map + (y / 8 * 30 + x / 8) * 2); int tx = cell & 0x800 ? 7 - x % 8 : x % 8, ty = cell & 0x1000 ? 7 - y % 8 : y % 8;
        old[y][x] = art[10 + (cell & 0x7FF) * 32 + ty * 4 + tx / 2] >> (tx & 1 ? 0 : 4) & 15;
    }
    static const struct { int from, to, at; } PART[] = { { 24, 46, 54 - 3 }, { 46, 65, 76 - 3 }, { 68, 191, 96 - 3 } };
    memset(px, 0, LETTERS_W * LETTERS_H);
    for (int y = 0; y < LETTERS_H; y++) fill[y] = old[y][50];
    draw_letter(px, 'P', 3, fill); draw_letter(px, 'W', 24, fill);
    for (int i = 0; i < 3; i++) for (int y = 0; y < LETTERS_H; y++) for (int x = PART[i].from; x < PART[i].to; x++) {
        int v = old[y][x], at = PART[i].at + x - PART[i].from;
        if ((i == 1 && y >= 40 && y < 44 && x >= 64) || (i == 2 && ((y >= 40 && x < 71) || x == 190))) v = v == 15 && x > 69 ? 15 : 0;      /* the (R) between the words */
        if (v && at < LETTERS_W) px[y * LETTERS_W + at] = (uint8_t)v;
    }
    for (int i = 0; i < LETTERS_W * LETTERS_H; i++) if (px[i]) px[i] |= 0x30;
    for (int y = 0; y < LETTERS_H; y++) for (int x = 0; x < 48; x++) { int v = old[y][192 + x]; year[y * 48 + x] = (uint8_t)(v ? v | 0x30 : 0); }
}

static int nearest(const uint16_t *color, int n, const uint8_t *rgb, int *error)
{
    int best = 1; *error = 1 << 30;
    for (int i = 1; i < n; i++) {
        int e = 0; for (int k = 0; k < 3; k++) { int d = (color[i] >> (4 * k + 1) & 7) * 255 / 7 - rgb[k]; e += d * d * (k == 1 ? 2 : 1); }
        if (e < *error) { *error = e; best = i; }
    }
    return best;
}
/* title.png: 224 high and 256 or more wide, with the middle 256 on the game's own screen and the rest for widescreen. One more row
 * below holds its colors: three lines of 16, the first of each unused. Each 8 x 8 tile gets the line that suits it. */
static uint8_t *read_painting(const Picture *p, uint16_t color[64])
{
    if (p->w < 256 || p->w > 1024 || p->w % 16 || p->h != 225) return NULL;
    uint8_t *art = malloc((size_t)p->w * 224); if (!art) return NULL;
    for (int i = 0; i < 48; i++) { const uint8_t *q = p->rgba + (224 * p->w + i) * 4; color[i] = 0; for (int k = 0; k < 3; k++) color[i] |= (uint16_t)((q[k] * 7 + 127) / 255 << (4 * k + 1)); }
    for (int ty = 0; ty < 28; ty++) for (int tx = 0; tx < p->w / 8; tx++) {
        long least = -1;
        for (int line = 0; line < 3; line++) {
            uint8_t pick[64]; long sum = 0;
            for (int i = 0; i < 64; i++) { int e; pick[i] = (uint8_t)(line << 4 | nearest(color + line * 16, 16, p->rgba + ((ty * 8 + i / 8) * p->w + tx * 8 + i % 8) * 4, &e)); sum += e; }
            if (least >= 0 && sum >= least) continue;
            least = sum; for (int i = 0; i < 64; i++) art[(ty * 8 + i / 8) * p->w + tx * 8 + i % 8] = pick[i];
        }
    }
    return art;
}

static int swap_words(uint8_t *rom, uint32_t at, const char *old, const char *new)
{
    size_t n = strlen(old); if (strlen(new) != n || memcmp(rom + at, old, n)) return 0;
    memcpy(rom + at, new, n); return 1;
}
/* The title without the NHL: its lettering, the two badges, and the painting if the player has one of their own. */
static int put_title(Out *o, const Glyph glyph[128], int (*picture)(const char *, Picture *))
{
    static uint8_t letters[LETTERS_W * LETTERS_H], year[48 * 48], badge[48 * 56]; uint8_t *rom = o->rom, *art = NULL; Picture p; uint16_t color[64];
    static const uint16_t PURPLE[7] = { 0xE4A, 0xC28, 0xA06, 0x804, 0x602, 0x402, 0x200 }; int wide = 0, all = 1;
    for (int i = 0; i < 64; i++) color[i] = (uint16_t)u16(rom + PAINTING + u32(rom + PAINTING) + (uint32_t)i * 2);
    for (int i = 0; i < 16; i++) color[48 + i] = (uint16_t)u16(rom + LETTERING + u32(rom + LETTERING) + 96 + (uint32_t)i * 2);
    memcpy(color + 49, PURPLE, sizeof PURPLE);
    if (picture && picture("title", &p)) {
        art = read_painting(&p, color); wide = p.w; free(p.rgba);
        if (!art) fprintf(stderr, "[league] title.png should be 225 high and 256 to 1024 wide, in steps of 16. See leagues/README.md\n");
    }
    free(nhl94_title_art); nhl94_title_art = art; nhl94_title_w = wide;

    letter_title(rom, letters, year);
    static const uint8_t WHITE[3] = { 255, 255, 255 }, RING[3] = { 146, 73, 255 }, INSIDE[3] = { 73, 0, 146 }, DARK[3] = { 0, 0, 0 }; int e;
    int white = nearest(color + 16, 16, WHITE, &e), ring = nearest(color + 16, 16, RING, &e), inside = nearest(color + 16, 16, INSIDE, &e), dark = nearest(color + 16, 16, DARK, &e);
    if (!art) { ring = white; inside = dark; }              /* the cartridge's painting has no purple */
    for (int y = 0; y < 56; y++) for (int x = 0; x < 48; x++) {
        int d = (2 * x - 47) * (2 * x - 47) + (2 * y - 47) * (2 * y - 47);
        badge[y * 48 + x] = (uint8_t)(d > 47 * 47 ? 0 : d > 44 * 44 ? dark : d > 40 * 40 ? ring : d > 38 * 38 ? dark : inside);
    }
    Picture logo; static uint8_t mark[42 * 38];
    if (picture && picture("logos/PWHL", &logo)) {          /* the league's own, on a square with round corners */
        nhl94_picture_fit(&logo, mark, 42, 38, color + 17, 15, 15, 1); free(logo.rgba);
        for (int y = 0; y < 56; y++) for (int x = 0; x < 48; x++) {
            int edge = x < 47 - x ? x : 47 - x, end = y < 47 - y ? y : 47 - y, corner = edge < 6 && end < 6 ? (11 - 2 * edge) * (11 - 2 * edge) + (11 - 2 * end) * (11 - 2 * end) : 0, in = edge < end ? edge : end;
            int from = corner > 144 ? -1 : corner > 100 ? 0 : corner > 64 && in < 3 ? 1 : in;
            badge[y * 48 + x] = (uint8_t)(end < 0 || from < 0 ? 0 : !from ? dark : from == 1 ? ring : inside);
            if (x >= 3 && x < 45 && y >= 5 && y < 43 && mark[(y - 5) * 42 + x - 3]) badge[y * 48 + x] = mark[(y - 5) * 42 + x - 3];
        }
    } else
    write_name(badge, 48, 48, glyph, "PWHL", (48 - name_wide(glyph, "PWHL")) / 2, 20, 1, white, dark);
    for (int i = 0; i < 48 * 56; i++) if (badge[i]) badge[i] |= 0x10;

    if (art) all &= move_table(rom, PAINTING, put_image(o, art + (wide - 256) / 2, wide, 32, 28, color)) == 2;
    all &= move_table(rom, SHIELD, put_image(o, badge, 48, 6, 7, color)) == 1;
    all &= move_table(rom, PLAYERS_BADGE, put_image(o, year, 48, 6, 6, color)) == 1;
    all &= move_table(rom, LETTERING, put_image(o, letters, LETTERS_W, LETTERS_W / 8, 6, color)) == 1;
    all &= u16(rom + 0xFF1D0) == 0xBE01; rom[0xFF1D1] = 2;                  /* the lettering is narrower: a cell to the right */
    /* What's said. The new words are as long as the old ones, because the game counts its way through the announcer's lines. */
    all &= swap_words(rom, 0x4B5FE, "National Hockey League game", "PWHL women's hockey matchup");
    all &= swap_words(rom, 0x1349C, "Stanley Cup Qualifier", "Walter Cup Qualifier ") & swap_words(rom, 0x134C2, "Stanley Cup Semifinal", "Walter Cup Semifinal ");
    return all;
}

/* ---- the playoffs ----
 * The cartridge's have 16 teams in four rounds, each one game or best of seven. These have 8, in two conferences of 4, and three rounds: best
 * of three, then best of five twice. So they start in the cartridge's second round, with 8 teams that are already through. The rest is its own.
 *
 * A series is over at 4 wins, which many places in the code check. So we leave that, and give both teams 2 wins to begin with in a best of
 * three and 1 in a best of five, and don't count those on the screen. The cup comes out at the right moment by itself.
 *
 * The game's memory: which draw, which game of the series (7 for single games), the round, and who won so far in bits. */
enum { DRAWS = 32, DRAW = 0xCEE8, GAME = 0xCEEA, ROUND = 0xCEEC, WON = 0xCEF2, TREE = 0xCEF4 };

/* The seats of 32 draws, and for each its 8 teams from best to worst, for home ice. Better teams finish higher more often, and everyone is in
 * some of them: the game looks for a draw with the player's team in it. */
static void draw_seats(const League *l, uint8_t seat[DRAWS][16], uint8_t best[DRAWS][8])
{
    int side[2][MAX_TEAMS], n[2] = { 0, 0 }; uint32_t dice = 94;
    for (int t = 0; t < l->teams; t++) { int s = strcmp(l->team[t].conference, l->team[0].conference) != 0; side[s][n[s]++] = t; }
    for (int d = 0; d < DRAWS; d++) {
        int points[MAX_TEAMS], in[8], k = 0;
        for (int t = 0; t < l->teams; t++) { dice = dice * 1103515245u + 12345u; points[t] = (l->team[t].rating + (int)(dice >> 16) % 31) * MAX_TEAMS + t; }       /* never equal */
        for (int s = 0; s < 2; s++) {
            int top[4], sure = side[s][d % n[s]];
            for (int i = 0; i < 4; i++) {
                top[i] = -1;
                for (int j = 0; j < n[s]; j++) {
                    int t = side[s][j], taken = 0; for (int q = 0; q < i; q++) taken |= top[q] == t;
                    if (!taken && (top[i] < 0 || points[t] > points[top[i]])) top[i] = t;
                }
            }
            if (sure != top[0] && sure != top[1] && sure != top[2]) top[3] = sure;
            /* First place picks who to play, third or fourth, and takes the weaker. */
            int pick = l->team[top[2]].rating < l->team[top[3]].rating ? 2 : 3; const int seats[4] = { top[0], top[pick], top[1], top[5 - pick] };
            for (int i = 0; i < 4; i++) { in[k++] = top[i]; seat[d][s * 8 + i * 2] = seat[d][s * 8 + i * 2 + 1] = (uint8_t)seats[i]; }
        }
        for (int i = 0; i < 8; i++) for (int j = i; j > 0 && points[in[j]] > points[in[j - 1]]; j--) { int x = in[j]; in[j] = in[j - 1]; in[j - 1] = x; }
        /* whoever was let in last can have fewer points than a team that stayed out, but never more than the three above it */
        for (int i = 0; i < 8; i++) best[d][i] = (uint8_t)in[i];
    }
}
static uint32_t put_code(Out *o, const uint16_t *code, size_t n) { o->at += o->at & 1; uint32_t at = o->at; for (size_t i = 0; i < n; i++) put16(o, code[i]); return at; }
#define CODE(...) put_code(o, (const uint16_t[]){ __VA_ARGS__ }, sizeof (const uint16_t[]){ __VA_ARGS__ } / 2)
#define WHOLE(a) (uint16_t)((a) >> 16), (uint16_t)(a)
/* A call in place of some instructions, `bytes` long. */
static void call(uint8_t *r, uint32_t at, uint32_t to, int bytes) { set16(r + at, 0x4EB9); set32(r + at + 2, to); for (int i = 6; i < bytes; i += 2) set16(r + at + (uint32_t)i, 0x4E71); }

static int put_playoffs(Out *o, const League *l)
{
    static uint8_t seat[DRAWS][16], best[DRAWS][8]; uint8_t *r = o->rom; uint32_t at, seats;
    draw_seats(l, seat, best);
    o->at += o->at & 1; seats = o->at; for (int i = 0; i < DRAWS * 16; i++) put8(o, seat[i / 16][i % 16]);
    at = o->at; for (int i = 0; i < DRAWS * 8; i++) put8(o, best[i / 8][i % 8]);
    int all = move_table(r, SEATS, seats) == 2;

    /* A new one begins in the second round, with nobody's wins left from the last one. */
    call(r, 0x17D52, CODE(0x31FC, 1, ROUND, 0x4278, WON, 0x31FC, 7, GAME, 0x4E75), 10);
    /* Wins to begin with, for the first round and the ones after it. */
    set16(r + 0x17D70, 0x217C); set32(r + 0x17D72, 0x00020002); set16(r + 0x17D76, 4);
    set16(r + 0x184AA, 0x217C); set32(r + 0x184AC, 0x00010001); set16(r + 0x184B0, 4);

    /* Who's at home. The cartridge goes by the place in the bracket; this is by who finished higher: games 1 and 3 of a best of three, and 1, 2
     * and 5 of a best of five. a0 is at the two teams, a1 at the game. */
    at = CODE(0x7600, 0x7800, 0x1618, 0x1818,               /* d3 and d4: the teams */
        0x3038, DRAW, 0xE748, 0x247C, WHOLE(at), 0xD4C0,    /* a2: this draw's teams, best first */
        0x7400, 0x101A, 0xB003, 0x6706, 0xB004, 0x66F6, 0x7401,        /* d2: which of the two comes first there */
        0x3F01, 0x3238, GAME, 0x303C, 0x0093,               /* the games the better one has at home, as bits. 7 is a single game */
        0x0C78, 1, ROUND, 0x6604, 0x303C, 0x0085,
        0x0300, 0x6604, 0x0842, 0, 0x321F,                  /* not this one: the other team */
        0x4A42, 0x6610,
        0x08A9, 0, 14, 0x1343, 1, 0x1344, 3, 0x4E75,        /* the first team at home */
        0x08E9, 0, 14, 0x1344, 1, 0x1343, 3, 0x4E75);       /* the second, which the game calls flipped */
    set16(r + 0x17E04, 0x4EF9); set32(r + 0x17E06, at);

    /* The bracket. Each round's screen: its teams from the first round's on, as column and row, then the lines between them, then the scores. */
    static const uint8_t ONE[] = { 7, 46,4, 46,10, 46,15, 46,21, 71,4, 71,10, 71,15, 71,21, 1, 57,2, 69,8, 3, 50,8, 50,18, 75,8, 75,18 },
        TWO[] = { 11, 32,4, 32,10, 32,15, 32,21, 85,4, 85,10, 85,15, 85,21, 46,7, 46,18, 71,7, 71,18, 3, 43,2, 57,4, 69,6, 83,8, 1, 50,13, 75,13 },
        THREE[] = { 13, 18,4, 18,10, 18,15, 18,21, 99,4, 99,10, 99,15, 99,21, 32,7, 32,18, 85,7, 85,18, 46,12, 71,12, 3, 29,2, 43,4, 83,6, 97,8, 0, 63,23 },
        OVER[] = { 14, 18,4, 18,10, 18,15, 18,21, 99,4, 99,10, 99,15, 99,21, 32,7, 32,18, 85,7, 85,18, 46,12, 71,12, 58,23, 3, 29,2, 43,4, 83,6, 97,8, 255 };
    static const struct { const uint8_t *is; size_t size; } SCREEN[5] = { { ONE, sizeof ONE }, { ONE, sizeof ONE }, { TWO, sizeof TWO }, { THREE, sizeof THREE }, { OVER, sizeof OVER } };
    o->at += o->at & 1; at = o->at; o->at += 10;
    for (int i = 0; i < 5; i++) { set16(r + at + (uint32_t)i * 2, o->at - at); for (size_t k = 0; k < SCREEN[i].size; k++) put8(o, SCREEN[i].is[k]); }
    set32(r + 0x1743C, at); set16(r + 0x17438, TREE + 16);
    /* The scores, without the wins that weren't. */
    uint32_t less = CODE(0x0640, 0x002F, 0x0C78, 1, ROUND, 0x6602, 0x5340, 0x4E75);
    call(r, 0x17604, CODE(0x302A, 4, 0x4EF9, WHOLE(less)), 8); call(r, 0x17612, CODE(0x302A, 6, 0x4EF9, WHOLE(less)), 8);
    /* One page fewer to each side. */
    static const uint16_t PAGES[] = { 0x3238, ROUND, 0x5341, 0xB27C, 2, 0x6302, 0x7202 }, HINT[] = { 0x0C78, 1, ROUND, 0x671E };
    for (size_t i = 0; i < 7; i++) set16(r + 0x1757E + i * 2, PAGES[i]);
    for (size_t i = 0; i < 4; i++) set16(r + 0x174E4 + i * 2, HINT[i]);
    /* What the rounds are called, over the bracket and on the scoreboard. */
    o->at += o->at & 1; at = o->at; put_words(o, "Playoffs"); put_words(o, "First Round"); put_words(o, "Conference Finals"); put_words(o, "Walter Cup Finals"); put_words(o, "Champions");
    call(r, 0x174CC, CODE(0x43F9, WHOLE(at), 0x3038, ROUND, 0x4E75), 8);
    all &= swap_words(r, 0x134B4, "Quarterfinal", "First Round ") & swap_words(r, 0x134C2, "Walter Cup Semifinal ", "Conference Final     ") & swap_words(r, 0xF7D5A, "New Playoffs/7 game ", "New Playoffs/Series ");
    return all;
}

/* The cartridge adds itself up when it starts, and stops at a red screen if the sum is wrong. Give it the new sum. */
static void add_up(uint8_t *rom)
{
    uint32_t sum = 0; for (uint32_t a = 0; a < 0xFFAC0; a += 4) if (a != 0x18C) sum += u32(rom + a);
    set32(rom + 0xFFADC, sum);
}

static int build(uint8_t *rom, League *l, int (*picture)(const char *, Picture *))
{
    static Glyph glyph[128]; Out o = { rom, CART }; uint32_t team[MAX_TEAMS], logo[MAX_TEAMS], ice[MAX_TEAMS], pics[MAX_TEAMS], at; int n = l->teams, all = 1;
    l->row = 0;
    /* Playoffs need two conferences of at least 4 teams each. */
    int first = 0, second = -1, other = 0;
    for (int t = 0; t < n; t++) { const char *c = l->team[t].conference; if (!strcmp(c, l->team[0].conference)) first++; else if (second < 0 || !strcmp(c, l->team[second].conference)) { other++; if (second < 0) second = t; } }
    l->playoffs = first >= 4 && other >= 4 && first + other == n;
    if (!is_cartridge(rom)) return fail(l, "this needs the original NHL '94 cartridge, USA and Europe");
    cut_letters(rom, glyph);
    for (int t = 0; t < n; t++) for (const char *s = l->team[t].nick; *s; s++) { Glyph g; if (!glyph_for(glyph, *s, &g)) return fail(l, "the banners have no letter %c, in %s", *s, l->team[t].nick); }
#define EVEN() (o.at += o.at & 1)
#define TABLE(which, ...) do { EVEN(); at = o.at; for (int t = 0; t < n; t++) { __VA_ARGS__; } all &= move_table(rom, which, at) > 0; } while (0)
    for (int t = 0; t < n; t++) {
        const Team *m = &l->team[t];
        EVEN(); team[t] = put_team(&o, m); logo[t] = put_logo(&o, m, glyph); ice[t] = put_ice(&o, m, glyph);
        pics[t] = o.at; o.at += 6 * MAX_PLAYERS + 4;              /* filled in once the photos are in place */
    }
    /* This one is rewritten where it is: some of the code can only reach the first 32 KB. Spare places repeat the teams. */
    for (int t = 0; t < MAX_TEAMS; t++) set32(rom + TEAM_LIST + 4 * t, team[t % n]);
    TABLE(LOGOS, put32(&o, logo[t])); TABLE(ICE, put32(&o, ice[t])); TABLE(PICTURES, put32(&o, pics[t]));
    TABLE(RATINGS, put8(&o, (uint32_t)l->team[t].rating));
    TABLE(SONGS, for (int i = 0; i < 6; i++) put8(&o, 0));                 /* any of the songs every arena plays */
    for (int which = 0; which < 2; which++) TABLE(which ? LOGO_COLORS : MATCHUP, {
        /* 1 to 4: the setup banner's two halves, home then away. 5 on: the logo. The second set is for the other side of the screen. */
        const uint16_t *k = l->team[t].kit[0]; uint16_t a = k[12], b = (k[10] & 15) + (k[10] >> 4 & 15) + (k[10] >> 8) > 20 ? k[13] : k[10];
        for (int side = 0; side < (which ? 1 : 2); side++) {
            const uint16_t c[16] = { 0xEE8, side ? 0xEE8 : a, side ? 0xEE8 : b, side ? a : 0xEE8, side ? b : 0xEE8, 0xEEE, 0x000, a, k[10], k[9], 0xEE8, 0xEE8, 0xEE8, 0xEE8, 0xEE8, 0xEE8 };
            for (int i = 0; i < 16; i++) put16(&o, i >= 5 && l->team[t].has_logo ? l->team[t].logo_color[i - 5] : c[i]);
        }
    });
    EVEN(); at = put_banners(&o, l, glyph, 1); if (!at) return 0; all &= move_table(rom, BLOCKS, at) > 0;
    EVEN(); at = put_banners(&o, l, glyph, 0); if (!at) return 0; all &= move_table(rom, BITMAPS, at) > 0;
    /* Without playoffs their brackets can't be reached, but the game may look, so every seat holds a real team. */
    if (!l->playoffs) { EVEN(); at = o.at; for (int i = 0; i < 32 * 16; i++) put8(&o, (uint32_t)(i % n)); all &= move_table(rom, SEATS, at) > 0; }
    all &= put_title(&o, glyph, picture);
    nhl94_hair_paint(rom); memset(nhl94_hair_of, 0, sizeof nhl94_hair_of);
    for (int t = 0; t < MAX_TEAMS; t++) for (int i = 0; i < l->team[t % n].players; i++) nhl94_hair_of[t][i] = (uint8_t)l->team[t % n].player[i].hair;
    EVEN(); fix_code(&o, l); if (l->playoffs) all &= put_playoffs(&o, l);
    if (o.at > CART + COPIED) return fail(l, "this league is too big");
    for (int t = 0; t < n; t++) {
        /* The first six are on the setup screen: the goalie and the first line, with one of the cartridge's blank photos if need be.
         * After them, everyone else with a photo. Anyone not here gets a blank one from the game. */
        Team *m = &l->team[t]; Out list = { rom, pics[t] }; put_photos(&o, m, picture);
        for (int i = 0, k; i < 6 + m->players; i++) {
            if (i < 6) k = m->line[1][i] - 1; else { k = i - 6; for (int j = 0; j < 6; j++) if (m->line[1][j] == k + 1) k = -1; if (k < 0 || !m->player[k].photo) continue; }
            int right = m->player[k].rating[7]; uint32_t blank = m->player[k].pos == 'G' ? right ? 0xC6F02 : 0xC726C : right ? 0xC6B98 : 0xC682E;
            put32(&list, m->player[k].photo ? m->player[k].photo : blank); put16(&list, (uint32_t)k);
        }
        put32(&list, 0);
    }
    if (!all) return fail(l, "one of the cartridge's tables wasn't where it should be");
    if (o.at > CART + SPACE) return fail(l, "this league is too big");
    add_up(rom);
    return 1;
}

/* 2 MB is a size real cartridges have, and ends right where the battery save's addresses begin. */
void nhl94_league_finish(uint8_t *rom)
{
    static const char NAME[] = "PWHL Hockey '94";
    memset(rom + CART + SPACE, 0xFF, LEAGUE_ROM_SIZE - CART - SPACE);
    for (int at = 0x120; at <= 0x150; at += 0x30) { memset(rom + at, ' ', 48); memcpy(rom + at, NAME, sizeof NAME - 1); }       /* at home, and abroad */
    set32(rom + 0x1A4, LEAGUE_ROM_SIZE - 1);
    add_up(rom);                                /* this sum covers the header, except the header's own. So that one goes last. */
    uint32_t sum = 0; for (uint32_t a = 0x200; a < LEAGUE_ROM_SIZE; a += 2) sum += u16(rom + a);
    set16(rom + 0x18E, sum);
}

int nhl94_league_apply(uint8_t *rom, const char *const text[LEAGUE_FILES], int (*picture)(const char *, Picture *), char *why, size_t why_size)
{
    League *l = calloc(1, sizeof *l); Csv *c = malloc(sizeof *c); uint8_t *copy = malloc(CART + SPACE); int teams = 0;
    if (l && c && copy) {
        l->why = why; l->why_size = why_size; if (why_size) why[0] = 0;
        open_csv(l, c, LEAGUE_TEAMS, text[LEAGUE_TEAMS]); int ok = read_teams(l, c);
        if (ok) { open_csv(l, c, LEAGUE_COLORS, text[LEAGUE_COLORS]); ok = read_colors(l, c); }
        if (ok) { open_csv(l, c, LEAGUE_GOALIES, text[LEAGUE_GOALIES]); ok = read_people(l, c, 1); }
        if (ok) { open_csv(l, c, LEAGUE_PLAYERS, text[LEAGUE_PLAYERS]); ok = read_people(l, c, 0); }
        if (ok) { open_csv(l, c, LEAGUE_LINES, text[LEAGUE_LINES]); ok = read_lines(l, c) && check(l); }
        for (int t = 0; ok && t < l->teams; t++) get_logo(&l->team[t], picture);
        /* on a copy, so a problem halfway leaves the real one as it was */
        if (ok) { memcpy(copy, rom, CART); memset(copy + CART, 0xFF, SPACE); if (build(copy, l, picture)) { memcpy(rom, copy, CART + SPACE); teams = l->teams; } }
    }
    free(l); free(c); free(copy); return teams;
}
