/* Minimal headless libretro frontend: refrun core.so rom.bin outdir frame1 [frame2 ...]
 * Runs the core with no input and writes frameN.ppm + ramN.bin (68K work RAM) at each
 * requested frame. Optional env PAD_SCRIPT="frame:mask,frame:mask" holds buttons
 * (RetroPad bit ids) from that frame on. */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "libretro.h"
static unsigned W, H; static size_t P; static const void *FB; static int fmt = RETRO_PIXEL_FORMAT_0RGB1555;
static unsigned frame; static unsigned pad_mask;
static struct { unsigned f, m; } script[64]; static int nscript;
static bool env(unsigned cmd, void *d) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: fmt = *(int *)d; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)d = "/tmp"; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
    default: return false;
    }
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { if (d) { FB = d; W = w; H = h; P = p; } }
static void audio1(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t audiob(const int16_t *d, size_t n) { (void)d; return n; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned dev, unsigned idx, unsigned id) {
    (void)dev; (void)idx;
    if (port != 0) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)pad_mask;
    return (pad_mask >> id) & 1;
}
static void dump(const char *dir, unsigned n, void *ram, size_t ramsz) {
    char path[512]; snprintf(path, sizeof path, "%s/frame%u.ppm", dir, n);
    FILE *f = fopen(path, "wb"); fprintf(f, "P6\n%u %u\n255\n", W, H);
    for (unsigned y = 0; y < H; y++) for (unsigned x = 0; x < W; x++) {
        uint8_t px[3];
        if (fmt == RETRO_PIXEL_FORMAT_XRGB8888) { uint32_t c = ((const uint32_t *)((const char *)FB + y * P))[x];
            px[0] = c >> 16; px[1] = c >> 8; px[2] = c; }
        else { uint16_t c = ((const uint16_t *)((const char *)FB + y * P))[x];
            if (fmt == RETRO_PIXEL_FORMAT_RGB565) { px[0] = (c >> 11) << 3; px[1] = ((c >> 5) & 63) << 2; px[2] = (c & 31) << 3; }
            else { px[0] = ((c >> 10) & 31) << 3; px[1] = ((c >> 5) & 31) << 3; px[2] = (c & 31) << 3; } }
        fwrite(px, 1, 3, f); }
    fclose(f);
    if (ram) { snprintf(path, sizeof path, "%s/ram%u.bin", dir, n); f = fopen(path, "wb"); fwrite(ram, 1, ramsz, f); fclose(f); }
}
#define SYM(n) n##_t n = (n##_t)dlsym(h, #n)
typedef void (*retro_init_t)(void); typedef bool (*retro_load_game_t)(const struct retro_game_info *);
typedef void (*retro_run_t)(void); typedef void *(*retro_get_memory_data_t)(unsigned);
typedef size_t (*retro_get_memory_size_t)(unsigned);
typedef void (*retro_set_environment_t)(retro_environment_t); typedef void (*retro_set_video_refresh_t)(retro_video_refresh_t);
typedef void (*retro_set_audio_sample_t)(retro_audio_sample_t); typedef void (*retro_set_audio_sample_batch_t)(retro_audio_sample_batch_t);
typedef void (*retro_set_input_poll_t)(retro_input_poll_t); typedef void (*retro_set_input_state_t)(retro_input_state_t);
int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: refrun core.so rom outdir frames...\n"); return 1; }
    void *h = dlopen(argv[1], RTLD_NOW); if (!h) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    SYM(retro_set_environment); SYM(retro_set_video_refresh); SYM(retro_set_audio_sample);
    SYM(retro_set_audio_sample_batch); SYM(retro_set_input_poll); SYM(retro_set_input_state);
    SYM(retro_init); SYM(retro_load_game); SYM(retro_run); SYM(retro_get_memory_data); SYM(retro_get_memory_size);
    retro_set_environment(env); retro_set_video_refresh(video); retro_set_audio_sample(audio1);
    retro_set_audio_sample_batch(audiob); retro_set_input_poll(poll); retro_set_input_state(input);
    retro_init();
    FILE *rf = fopen(argv[2], "rb"); fseek(rf, 0, SEEK_END); long sz = ftell(rf); rewind(rf);
    void *rom = malloc(sz); fread(rom, 1, sz, rf); fclose(rf);
    struct retro_game_info gi = { argv[2], rom, (size_t)sz, NULL };
    if (!retro_load_game(&gi)) { fprintf(stderr, "load failed\n"); return 1; }
    const char *ps = getenv("PAD_SCRIPT");
    for (const char *p = ps; p && *p && nscript < 64; ) {
        script[nscript].f = strtoul(p, (char **)&p, 10); if (*p == ':') p++;
        script[nscript].m = strtoul(p, (char **)&p, 0); nscript++; if (*p == ',') p++; }
    unsigned last = 0; for (int i = 4; i < argc; i++) { unsigned v = atoi(argv[i]); if (v > last) last = v; }
    void *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM); size_t ramsz = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    for (frame = 1; frame <= last; frame++) {
        for (int i = 0; i < nscript; i++) if (script[i].f == frame) pad_mask = script[i].m;
        retro_run();
        if (getenv("TRACE_B03A") && ram) {
            const uint8_t *r = ram; static uint32_t last;
            /* RAM is stored as host-endian words */
            uint32_t v = ((uint32_t)r[0xB03B] << 24) | ((uint32_t)r[0xB03A] << 16) | ((uint32_t)r[0xB03D] << 8) | r[0xB03C];
            if (v != last) { fprintf(stderr, "[ref] frame %u handler=%06X\n", frame, v & 0xFFFFFF); last = v; }
        }
        for (int i = 4; i < argc; i++) if ((unsigned)atoi(argv[i]) == frame) dump(argv[3], frame, ram, ramsz);
    }
    fprintf(stderr, "done %u frames, fb %ux%u, ram %zu bytes\n", last, W, H, ramsz);
    return 0;
}
