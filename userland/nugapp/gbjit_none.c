/*
 * GB Emu without its recompiler (gbjit.c translates Game Boy code to the
 * 68000's): the PowerPC card's build. gb_jit_init fails, so nuggb.c runs
 * gbcore.c's interpreter; the rest are its counters and test hooks, empty.
 */
#include <stdint.h>
#include "gbcore.h"

int gb_jit_opt_nosp, gb_jit_hot;
long gb_jit_deopts, gb_jit_cold, gb_jit_exits[4];
volatile unsigned long *gb_jit_clock;
unsigned long gb_jit_tvbls;
void *(*gb_jit_more)(void);

int gb_jit_init(gb_t *g) { (void)g; return -1; }
void gb_jit_check_room(void) { }
void gb_jit_check(gb_t *g, void (*report)(const char *)) { (void)g, (void)report; }
void gb_jit_run(gb_t *g) { (void)g; }
void gb_jit_stats(gb_t *g, long *made, long *flushes, long *used)
{
	(void)g;
	*made = *flushes = *used = 0;
}
int gb_jit_owns(gb_t *g, unsigned long pc) { (void)g, (void)pc; return 0; }
void gb_jit_map(gb_t *g, void (*out)(const char *)) { (void)g, (void)out; }
