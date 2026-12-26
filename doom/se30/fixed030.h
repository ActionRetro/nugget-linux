/*
 * DOOM on the 68030 Macs: its fixed-point multiply and divide inline, as
 * the 68030 does them (build-doom-030.sh puts this in m_fixed.h, in place of
 * m_fixed.c's functions) --
 *
 *  - FixedMul: one muls.l to 64 bits, its middle 32 kept. m_fixed.c's is the
 *    same code, but a call from everywhere the renderer and the game move
 *    and scale things.
 *  - FixedDiv: one divs.l of 64 bits by 32. m_fixed.c's 64-bit C division is
 *    gcc's __divdi3, a long software division, for every wall and sprite
 *    scaled. The same answers: the overflow test is m_fixed.c's, and past it
 *    the quotient fits in 32 bits, truncated toward zero as C's is.
 */
#ifndef FIXED030_H
#define FIXED030_H

#include <limits.h>
#include <stdlib.h>

static inline fixed_t FixedMul(fixed_t a, fixed_t b)
{
	return ((long long)a * b) >> FRACBITS;
}

static inline fixed_t FixedDiv(fixed_t a, fixed_t b)
{
	if ((abs(a) >> 14) >= abs(b))
		return (a ^ b) < 0 ? INT_MIN : INT_MAX;
#ifdef __mc68000__
	{
		int hi = a >> 16, lo = (unsigned)a << 16;	/* (a << 16, as 64 bits: hi:lo) */

		__asm__("divs.l %2,%0:%1" : "+d"(hi), "+d"(lo) : "dm"(b) : "cc");
		return lo;
	}
#else	/* (the PowerPC card's: C's, the same quotient) */
	return (fixed_t)(((long long)a << 16) / b);
#endif
}

#endif
