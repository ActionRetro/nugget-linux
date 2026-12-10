/*
 * DOOM on the bare Mac Plus: the start (stage 2 jumps here, 0x1000, with
 * the interrupts off) and the exception vectors' stubs.
 *
 * Copyright (C) 2026 the Nugget Linux port. GPL-2.0-or-later.
 */

	.section .text.start,"ax"
	.globl	_start
_start:
	move.w	#0x2700,%sr
	move.l	#0x3F0000,%sp		/* (under the second screen, unused) */
	lea	__bss_start,%a0		/* (the BSS zeroed: stage 2's data was there) */
	lea	_end,%a1
1:	cmp.l	%a1,%a0
	bcc.s	2f
	clr.l	(%a0)+
	bra.s	1b
2:	jsr	bare_main
	jmp	bare_restart

	.text
/* level 1: the VIA (the timer, the keyboard) */
	.globl	bare_irq1
bare_irq1:
	movem.l	%d0-%d1/%a0-%a1,-(%sp)
	jsr	bare_via
	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	rte

/* anything else that interrupts (the SCC's reset: nothing should) */
	.globl	bare_rte
bare_rte:
	rte

/* the exceptions: their number, then bare_fault (the stack as it was) */
	.irp	n,2,3,4,5,6,7,8,9,10,11
	.globl	bare_exc\n
bare_exc\n:
	move.l	#\n,-(%sp)
	bra.s	bare_exc
	.endr
	.globl	bare_exc_other
bare_exc_other:
	move.l	#0,-(%sp)
bare_exc:
	move.l	%sp,-(%sp)
	jsr	bare_fault		/* (never returns) */
