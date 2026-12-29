/* nhl94_spec.c — GameSpec for NHL Hockey '94 (EA, 1993), USA, 1 MB.
 * Entry $000200. V-int $0076B2 pushes the RAM vector at $FFB03A and RTSes
 * into whichever handler the current mode installed; H-int/ext share $015E6C
 * (bare RTE). Battery SRAM is declared in the header ("RA"), so the runtime
 * maps it automatically. No disassembly: Tier-3 interpreter floor always on. */
#include "game_spec.h"
#include "genesis_runtime.h"
#include "nhl94_video.h"
#include "nhl94_actors.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern uint32_t m68k_read32(uint32_t addr);
extern uint8_t  m68k_read8(uint32_t addr);
int runner_write_screenshot_file(const char *path);

/* NHL94_SNAP="600,1200" NHL94_SNAP_DIR=/tmp/nat: write frameN.png + ramN.bin (68K work
 * RAM) at those frames, for comparison against a reference emulator run. */
static uint64_t s_frame;
static void nhl94_frame_post(uint64_t frame)
{
    s_frame = frame;
    if (getenv("NHL94_SPLOG")) {
        static uint32_t last;
        if (g_cpu.A[7] != last && frame > 2800) {
            fprintf(stderr, "[nhl94] f%llu mainA7=%08X\n", (unsigned long long)frame, g_cpu.A[7]);
            last = g_cpu.A[7];
        }
    }
    const char *list = getenv("NHL94_SNAP"), *dir = getenv("NHL94_SNAP_DIR");
    if (!list || !dir) return;
    for (const char *p = list; *p; ) {
        unsigned long f = strtoul(p, (char **)&p, 10);
        if (f == frame) {
            char path[512];
            snprintf(path, sizeof path, "%s/frame%lu.png", dir, f);
            runner_write_screenshot_file(path);
            snprintf(path, sizeof path, "%s/ram%lu.bin", dir, f);
            FILE *o = fopen(path, "wb");
            if (o) { for (uint32_t a = 0xFF0000u; a <= 0xFFFFFFu; a++) fputc(m68k_read8(a), o); fclose(o); }
            snprintf(path, sizeof path, "%s/vdp%lu.bin", dir, f);
            nhl94_video_dump_vdp(path);
        }
        if (*p == ',') p++; else break;
    }
}

static int nhl94_trace(void)
{
    static int t = -1;
    if (t < 0) { const char *e = getenv("NHL94_TRACE"); t = e && *e == '1'; }
    return t;
}

static int nhl94_instruction_hook(uint32_t pc)
{
    if (pc == 0x016600u) { nhl94_actors_built(); return 0; }
    if (!nhl94_trace()) return 0;
    if (pc == 0x0FF338u || pc == 0x0FF344u) {
        static unsigned n338;
        if (pc == 0x0FF344u || ++n338 <= 3 || (g_cpu.D[1] & 0x80))
            fprintf(stderr, "[nhl94] frame %llu pc=%06X D1=%08X SR=%04X A7=%08X\n",
                    (unsigned long long)s_frame, pc, g_cpu.D[1], g_cpu.SR, g_cpu.A[7]);
    }
    if (pc >= 0x0FF218u && pc <= 0x0FF26Au && pc != 0x0FF338u) {
        static unsigned seen[0x60];
        if (seen[(pc - 0x0FF218u) / 2 & 0x3F]++ < 2)
            fprintf(stderr, "[nhl94] frame %llu bisect %06X A7=%08X\n", (unsigned long long)s_frame, pc, g_cpu.A[7]);
    }
    if (pc == 0x0FF056u || pc == 0x0F8168u || pc == 0x0FB024u || pc == 0x01A050u || pc == 0x0172F4u || pc == 0x0172FAu)
        fprintf(stderr, "[nhl94] frame %llu reached %06X A7=%08X\n", (unsigned long long)s_frame, pc, g_cpu.A[7]);
    static int n;
    if (pc == 0x01169Au && n < 40) {
        n++;
        fprintf(stderr, "[nhl94] blit#%d D0=%08X D1=%08X D2=%08X D3=%08X D5=%08X A0=%08X A1=%08X SP=%08X ret=%06X\n",
                n, g_cpu.D[0], g_cpu.D[1], g_cpu.D[2], g_cpu.D[3], g_cpu.D[5],
                g_cpu.A[0], g_cpu.A[1], g_cpu.A[7], m68k_read32(g_cpu.A[7]) & 0xFFFFFF);
    }
    if (pc == 0x0FF348u || pc == 0x0FF39Au) {
        static unsigned c348, c39a;
        unsigned *c = pc == 0x0FF348u ? &c348 : &c39a;
        if ((++*c & (*c - 1)) == 0)
            fprintf(stderr, "[nhl94] pc=%06X hits=%u b03e=%04X bf78=%04X\n", pc, *c,
                    m68k_read32(0xFFFFB03Cu) & 0xFFFF, m68k_read32(0xFFFFBF76u) & 0xFFFF);
    }
    return 0;
}

static void nhl94_call_entry_point(void) { recomp_call_addr(0x000200u); }
/* $0076B2 is `move.l $FFB03A,-(sp); rts`: a push/RTS jump into the handler the
 * current mode installed. Generated code treats that RTS as a plain return, so
 * perform the jump here: read the RAM vector and enter the handler directly. */
static void nhl94_call_vblank(void)
{
    uint32_t handler = m68k_read32(0xFFFFB03Au) & 0x00FFFFFFu;
    if (nhl94_trace() && getenv("NHL94_SPLOG")) { static unsigned k; if (++k % 30 == 0)
        fprintf(stderr, "[nhl94] sp vint#%u A7=%08X\n", k, g_cpu.A[7]); }
    if (nhl94_trace()) { static uint32_t last; static unsigned n; n++;
      if (handler != last) { fprintf(stderr, "[nhl94] vint#%u handler=%06X\n", n, handler); last = handler; } }
    recomp_call_addr(handler ? handler : 0x015E4Cu);
}
static void nhl94_call_hblank(void)      { recomp_call_addr(0x015E6Cu); }

static void nhl94_frame_pre(uint64_t frame) { (void)frame; nhl94_dev_frame(); }

const GameSpec g_game_spec = {
    .video                 = &nhl94_video,
    .on_frame_pre          = nhl94_frame_pre,
    .display_name          = "NHL Hockey '94",
    .short_name            = "NHL94",
    .expected_rom_crc32    = 0x9438F5DDu,
    .expected_rom_size     = 0x100000u,
    .tier3_floor_default   = 1,
    .instruction_hook      = nhl94_instruction_hook,
    .on_frame_post         = nhl94_frame_post,
    .call_entry_point      = nhl94_call_entry_point,
    .call_vblank           = nhl94_call_vblank,
    .call_hblank           = nhl94_call_hblank,
};
