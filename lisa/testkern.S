| testkern.S: a stand-in kernel for testing the loader. Linked at
| KERNEL_ADDR; carries testdata.bin (made by mklisa.py: random bytes) and
| its sum. Vertical stripes if the sum matches (the loader read and
| unpacked every byte right), gray if not.
#include "layout.h"
	.text
	.globl	_start
_start:
	move.w	#0x2700, %sr
	lea	data(%pc), %a0
	move.l	#(data_end - data) / 4 - 1, %d1
	moveq	#0, %d0
1:	add.l	(%a0)+, %d0
	rol.l	#1, %d0
	subq.l	#1, %d1
	bpl.s	1b
	move.l	#0xf0f0f0f0, %d2		| stripes: right
	cmp.l	sum(%pc), %d0
	beq.s	2f
	move.l	#0x55555555, %d2		| gray: wrong
2:	lea	SCREEN, %a0
	move.w	#(32768 / 4) - 1, %d1
3:	move.l	%d2, (%a0)+
	dbra	%d1, 3b
4:	bra.s	4b
	.balign	4
sum:	.incbin	"build/testsum.bin"
data:	.incbin	"build/testdata.bin"
data_end:
