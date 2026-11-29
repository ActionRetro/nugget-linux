| hello.S: the first code of ours on the Lisa. The boot ROM loads this
| (512 bytes, from a floppy's track 0 sector 0 tagged $AAAA) at $20000 and
| jumps to it. It fills the top of the 2 MB (where the screen is assumed to
| be: the last 32 KB) with vertical stripes, then stops.
	.text
	.globl	_start
_start:
	move.w	#0x2700, %sr		| no interrupts
	lea	0x1f8000, %a0		| 2 MB - 32 KB
	move.w	#(32768 / 4) - 1, %d0
1:	move.l	#0xf0f0f0f0, (%a0)+
	dbra	%d0, 1b
2:	bra.s	2b
