| pftest.S: ProFile boot blocks for finding out what a real Lisa does
| with ours (built twice by build.sh):
|   HANG:   loop at once, touching nothing. The machine freezing (rather
|           than restarting) shows block 0 runs.
|   SCREEN: stripes over the screen at SCREEN (0x1F8000, as the loaders
|           draw), then loop: shows whether that's the screen on view.
#include "layout.h"
	.text
	.globl	_start
_start:
#ifdef SCREEN_TEST
	lea	SCREEN, %a0
	move.w	#32768 / 4 - 1, %d0
	move.l	#0xff00ff00, %d1
1:	move.l	%d1, (%a0)+
	dbra	%d0, 1b
#endif
	bra.s	.
