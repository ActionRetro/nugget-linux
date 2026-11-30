| waitboot.S: a boot block for testing kernels in MAME without the floppy
| loader. It moves itself to high memory, then waits for MAME's Lua
| (mame/boot-linux.lua) to load an image at KERNEL_ADDR and write "GO!!"
| at 0x800, and jumps to it.
#include "layout.h"
#define HIGH	0x1F0000

	.text
	.globl	_start
_start:
	move.w	#0x2700, %sr
	lea	_start(%pc), %a0
	lea	HIGH, %a1
	move.w	#(512 / 4) - 1, %d0
1:	move.l	(%a0)+, (%a1)+
	dbra	%d0, 1b
	jmp	HIGH + (wait - _start)
wait:	clr.l	0x800
2:	cmp.l	#0x474f2121, 0x800		| "GO!!"
	bne.s	2b
	jmp	KERNEL_ADDR
