/* The launcher's look, out of the player's own cartridge. The app comes without any of this art: it is read from the ROM
 * they added, each time the launcher starts, and is only ever in memory. Until then, launcher.c draws its own stand-ins.
 *
 * An image in the ROM: a long offset to its palette, one to its map, how many tiles, then the tiles (32 bytes each, two
 * pixels to a byte). A map is its width, its height, and a word for each cell. Some tiles are packed. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ART_SETUP = 0x4B7A0, ART_PATTERN = 0x54E24, ART_FRAME = 0x55B7E, ART_RINK = 0x5605A, ART_ZAMBONI = 0xA8922, ART_LETTERS = 0xA9A10, ART_FONT = 0xAAC52,
    ART_ARENA = 0xBC05C, ART_PANEL = 0xBF542 };
/* Where the pieces above are, and a CRC32 of them all. A ROM hack that moved or changed any of them doesn't get its art used. */
static const uint32_t ART_AT[][2] = { { 0x4B7A0, 0x4DEEE }, { 0x54E24, 0x5C408 }, { 0xA8922, 0xAB920 }, { 0xBC05C, 0xBE26A }, { 0xBF542, 0xBF702 } };
#define ART_CRC 0x96F47BBAu
#define ART_BYTES 0x100000

static uint8_t *s_cart;             /* the ROM, or NULL while there isn't one */

static int cart_open(const char *path)
{
    FILE *f = s_cart ? NULL : fopen(path, "rb"); uint32_t crc = ~0u;
    if (!f) return 0;
    uint8_t *rom = malloc(ART_BYTES); size_t n = rom ? fread(rom, 1, ART_BYTES, f) : 0; fclose(f);
    if (n == ART_BYTES) for (size_t r = 0; r < sizeof ART_AT / sizeof *ART_AT; r++) for (uint32_t a = ART_AT[r][0]; a < ART_AT[r][1]; a++) {
        crc ^= rom[a]; for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    if (n != ART_BYTES || ~crc != ART_CRC) { free(rom); return 0; }
    s_cart = rom; return 1;
}
static int c16(uint32_t a) { return s_cart[a] << 8 | s_cart[a + 1]; }
static uint32_t c32(uint32_t a) { return (uint32_t)c16(a) << 16 | (uint32_t)c16(a + 2); }
static uint32_t c_rgb(int c) { uint32_t v = 0; for (int s = 0; s < 12; s += 4) v = v << 8 | (uint32_t)((c >> s & 15) / 2 * 255 / 7); return v; }
/* Colour i of an image's palette. */
static uint32_t c_colour(uint32_t image, int i) { return c_rgb(c16(image + c32(image) + (uint32_t)i * 2)); }

static int c_pixel(const uint8_t *tiles, int cell, int x, int y)      /* x and y inside the cell. 0 is see-through. */
{
    if (cell & 0x800) x = 7 - x;
    if (cell & 0x1000) y = 7 - y;
    int b = tiles[(cell & 0x7FF) * 32 + y * 4 + (x >> 1)]; b = x & 1 ? b & 15 : b >> 4;
    return b ? (cell >> 13 & 3) << 4 | b : 0;
}
/* Packed tiles: runs of new bytes, of one byte, and of bytes from further back, forwards or backwards. */
static uint8_t *c_unpack(uint32_t at, size_t size)
{
    uint8_t *out = calloc(1, size); const uint8_t *s = s_cart + at, *end = s_cart + ART_BYTES - 64;
    for (size_t n = 0; out && n < size && s < end; ) {
        int op = *s++, kind = op >> 4, count, from = 0, by = 1;
        if (kind < 3) { count = (op & (kind < 2 ? 31 : 15)) + 1; while (count-- && n < size) out[n++] = kind < 2 ? *s++ : 0; continue; }
        if (kind == 3) { count = (op & 15) + 3; while (count-- && n < size) out[n++] = *s; s++; continue; }
        if (kind < 8) { count = op & 7; from = (op >> 3 & 7) + 1; }
        else if (kind == 8 || kind == 14) { count = (op & 15) + 1; from = *s++; if (kind == 14 && !from) break; }
        else if (kind == 9 || kind == 15) { count = ((op << 1 | *s >> 7) & 31) + 1; from = (*s++ & 127) + 1; }
        else if (kind == 10) { count = ((op << 8 | *s) >> 6 & 63) + 1; from = (*s++ & 63) + 1; }
        else if (kind == 11) { count = ((op << 8 | *s) >> 5 & 127) + 1; from = (*s++ & 31) + 1; }
        else { count = op & 3; from = (op >> 2 & 7) + 1; }
        if (kind >= 12) by = -1;
        if (!from) from = 256;
        if ((size_t)from > n) break;
        for (size_t p = n - (size_t)from, k = (size_t)count + 2; k-- && n < size; p += (size_t)by) out[n++] = out[p];
    }
    return out;
}
/* Draws a whole image as palette indexes into out, which is `wide` across. */
static void c_image(uint32_t image, uint8_t *out, int wide, int high)
{
    uint32_t map = image + c32(image + 4); int w = c16(map), h = c16(map + 2), n = c16(image + 8);
    uint8_t *own = n & 0x8000 ? c_unpack(image + 10, (size_t)(n & 0x7FFF) * 32) : NULL; const uint8_t *tiles = own ? own : s_cart + image + 10;
    for (int y = 0; y < h * 8 && y < high; y++) for (int x = 0; x < w * 8 && x < wide; x++) {
        int cell = c16(map + 4 + (uint32_t)(y / 8 * w + x / 8) * 2);
        out[y * wide + x] = (cell & 0x7FF) < (n & 0x7FFF) ? (uint8_t)c_pixel(tiles, cell, x & 7, y & 7) : 0;
    }
    free(own);
}
/* Draws one frame of a set of sprites over out, with the sprite's own middle at x, y. */
static void c_sprite(uint32_t set, int frame, uint8_t *out, int wide, int high, int x, int y)
{
    uint32_t list = set + c32(set + 4), at = list + (uint32_t)c16(list + (uint32_t)frame * 2), end = list + (uint32_t)c16(list + (uint32_t)frame * 2 + 2);
    for (uint32_t p = end; p > at; ) {          /* the first piece is in front */
        p -= 8; int dx = x + (int16_t)c16(p), dy = y + (int16_t)c16(p + 2), tile = c16(p + 4), how = c16(p + 6), w = ((how >> 2 & 3) + 1) * 8, h = ((how & 3) + 1) * 8;
        for (int v = 0; v < h; v++) for (int u = 0; u < w; u++) {
            int tx = how & 0x800 ? w - 1 - u : u, ty = how & 0x1000 ? h - 1 - v : v, i = c_pixel(s_cart + set + 10, (how & 0x6000) | (tile + tx / 8 * (h / 8) + ty / 8), tx & 7, ty & 7);
            if (i && dx + u >= 0 && dx + u < wide && dy + v >= 0 && dy + v < high) out[(dy + v) * wide + dx + u] = (uint8_t)i;
        }
    }
}
