/* nhl94_interpreted.c: takes the place of the code converted from a ROM, so the program holds none of the game.
 * The engine's 68000 interpreter runs everything straight from the player's own ROM file (GENESIS_FORCE_INTERP).
 * These are the symbols the engine expects the converted code to provide; with nothing converted, they're empty. */
#include "game_layout.h"
#include "genesis_runtime.h"
#include "native_call_frame.h"
#include <stdio.h>
#include <stdlib.h>

/* The same as [ram_layout] in versions/<rom>/game.toml. */
const GameRamLayout g_game_layout = {
    .vint_runcount_addr = 0x00FFB03Eu, .vint_routine_addr = 0x00FFB03Au,
    .initial_ssp = 0x00FFFFF6u, .vbla_stack = 0x00FFFFF6u, .intr_stack = 0x00FFFFF6u,
};
GenesisNativeCallFrame *g_recomp_native_frame;
int g_split_sp_popped;

int game_dispatch_table_size(void) { return 0; }
uint32_t game_dispatch_table_addr(int i) { (void)i; return 0; }
int game_instruction_hook_site(uint32_t pc) { return pc == 0x016600u; }     /* nhl94_spec.c: the sprite list is about to be built */

void *recomp_tail_frame_get(void) { return NULL; }
void recomp_tail_frame_set(void *frame) { (void)frame; }
void recomp_tail_frame_walk(void (*visit)(int, uint32_t, void *), void *user) { (void)visit; (void)user; }

static void impossible(uint32_t addr) { fprintf(stderr, "nothing is converted, but $%06X was called\n", addr & 0xFFFFFFu); abort(); }
void recomp_tail_call(uint32_t addr) { impossible(addr); }
void recomp_call_addr(uint32_t addr) { impossible(addr); }
void call_by_address(uint32_t addr) { impossible(addr); }
void recomp_native_drain(GenesisNativeCallFrame *frame) { (void)frame; }
void recomp_call_func(RecompFuncPtr fn) { if (fn) fn(); }
