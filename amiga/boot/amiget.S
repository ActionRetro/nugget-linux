/* SPDX-License-Identifier: GPL-2.0 */
/*
 * "Amiget", the AmigaDOS command that starts Linux: from a hard disk (its
 * partition's s/startup-sequence, mkhdf.sh) or by hand, from a CLI. Kickstart
 * 1.3 starts a hard disk by its controller's ROM and that partition's
 * AmigaDOS; a boot block of our own there is no use to it.
 *
 *   Amiget [WORDS...]	the words added to the kernel's command line (a500.lace)
 *
 * It reads Amiget.sys, here or on SYS:, which is stage 2 and the two streams
 * as on the floppy: stage 2 to its place, which then asks (read, below) for
 * the rest, in order, so nothing seeks. It only comes back if it can't start.
 *
 * Any address (mkadf.py makes the program of it: one hunk, no relocations).
 */
#include "layout.h"
	.text
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	%a0,%a4			| the words, and how many bytes
	move.l	%d0,%d4
	move.l	4.w,%a6
	lea	dosname(%pc),%a1
	jsr	-408(%a6)		| OldOpenLibrary
	lea	dosbase(%pc),%a0
	move.l	%d0,(%a0)
	beq	fail
	move.l	%d0,%a5
	exg	%a5,%a6			| (a6 dos, a5 exec)
	lea	here(%pc),%a0
	bsr	open
	bne.s	1f
	lea	sys(%pc),%a0
	bsr	open
	bne.s	1f
	lea	nofile(%pc),%a0
	bra	say
1:	exg	%a5,%a6
	move.l	#(S2_MEM_END - STAGE2_ADDR),%d0
	lea	STAGE2_ADDR,%a1
	jsr	-204(%a6)		| AllocAbs
	exg	%a5,%a6
	tst.l	%d0
	bne.s	2f
	bsr	close
	lea	nomem(%pc),%a0
	bra	say
2:	move.l	#STAGE2_MAX,-(%sp)
	clr.l	-(%sp)
	pea	STAGE2_ADDR
	bsr	read
	lea	12(%sp),%sp
	tst.l	%d0
	bne.s	badfile

	/* the words, after what its command line has */
	lea	STAGE2_ADDR,%a0
	move.w	#(STAGE2_MAX / 2 - 84),%d1
3:	cmp.l	#0x4e756749,(%a0)	| "NugI"
	bne.s	4f
	cmp.l	#0x6e666f00,4(%a0)	| "nfo\0"
	beq.s	5f
4:	addq.l	#2,%a0
	dbf	%d1,3b
badfile:
	bsr	close
	move.l	#(S2_MEM_END - STAGE2_ADDR),%d0
	lea	STAGE2_ADDR,%a1
	exg	%a5,%a6
	jsr	-210(%a6)		| FreeMem
	exg	%a5,%a6
	lea	notours(%pc),%a0
	bra	say
5:	lea	32(%a0),%a0
	moveq	#126,%d1		| (127 characters at most)
6:	tst.b	(%a0)
	beq.s	7f
	addq.l	#1,%a0
	dbf	%d1,6b
	bra.s	9f
7:	move.b	#' ',%d0
8:	tst.w	%d1
	beq.s	9f
	move.b	%d0,(%a0)+
	subq.w	#1,%d1
	subq.l	#1,%d4
	bmi.s	9f
	move.b	(%a4)+,%d0
	cmp.b	#' ',%d0
	bcc.s	8b			| (to the line's end)
9:	clr.b	(%a0)
	suba.l	%a1,%a1			| (no trackdisk request)
	lea	read(%pc),%a2
	move.l	%a5,%a6
	jmp	STAGE2_ADDR

/* int read(u8 *to, u32 off, u32 len): 0 if all came (a C function, stage 2's) */
read:	movem.l	%d2-%d3/%a6,-(%sp)
	move.l	dosbase(%pc),%a6
	move.l	file(%pc),%d1
	move.l	16(%sp),%d2
	move.l	24(%sp),%d3
	jsr	-42(%a6)		| Read
	sub.l	%d3,%d0
	movem.l	(%sp)+,%d2-%d3/%a6
	rts

open:	move.l	%a0,%d1
	move.l	#1005,%d2		| MODE_OLDFILE
	jsr	-30(%a6)
	lea	file(%pc),%a0
	move.l	%d0,(%a0)
	rts
close:	move.l	file(%pc),%d1
	jmp	-36(%a6)

/* the message at a0, to the CLI; and back, with an error */
say:	move.l	%a0,%d2
	move.l	%a0,%a1
	moveq	#-1,%d3
1:	addq.l	#1,%d3
	tst.b	(%a1)+
	bne.s	1b
	jsr	-60(%a6)		| Output
	move.l	%d0,%d1
	beq.s	fail
	jsr	-48(%a6)		| Write
fail:	moveq	#20,%d0
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

	.balign	4
dosbase: .long	0
file:	.long	0
dosname: .asciz	"dos.library"
here:	.asciz	"Amiget.sys"
sys:	.asciz	"SYS:Amiget.sys"
nofile:	.asciz	"Amiget.sys isn't here, or on SYS:.\n"
nomem:	.asciz	"The chip memory Amiget loads into is in use: start it with less open.\n"
notours: .asciz	"Amiget.sys isn't whole.\n"
	.balign	4
