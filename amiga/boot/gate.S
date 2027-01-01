/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The gate between Linux and exec, which is kept, frozen, for its disk
 * drivers: those in the controllers' ROMs (an A590's scsi.device, a Buddha's,
 * an ACA500's...), whatever the hardware.
 *
 * To exec this is a part of the task that loaded Linux. It freezes the
 * machine (g_loop: exec's Disable, its state kept: the stack, INTENA, the
 * CIAs' masks, the vectors), and Linux runs. When Linux wants the disk it
 * calls g_enter with interrupts off: exec's state is put back, the request
 * done by the driver (DoIO: tasks, signals, interrupts all work), and the
 * machine frozen again, Linux's state as it was. Linux stands still
 * meanwhile, and counts the time it missed (romdisk.c).
 *
 * Copied, by stage2.c, into memory exec gave: no absolute addresses. a5 is
 * the struct a500_gate throughout (asm/a500.h).
 */
#include <asm/a500.h>
	.globl	gate_code, gate_task, gate_enter, gate_end
#define ICR_A	0xbfed01
#define CRA_A	0xbfee01
#define CRB_A	0xbfef01
#define ICR_B	0xbfdd00
#define CRA_B	0xbfde00
#define CRB_B	0xbfdf00
#define INTENA	0xdff09a
#define INTENAR	0xdff01c
	.text
	.balign	4
gate_code:
gate_self: .long 0			| the struct (stage2.c)

/* from stage2.c, as exec's task; a5 the struct. It doesn't return. */
gate_task:
g_loop:	move.l	G_CIAA(%a5),%a6		| what exec has on: AbleICR(0)
	moveq	#0,%d0
	jsr	-18(%a6)
	move.b	%d0,G_MASKA(%a5)
	move.l	G_CIAB(%a5),%a6
	moveq	#0,%d0
	jsr	-18(%a6)
	move.b	%d0,G_MASKB(%a5)
	move.l	4.w,%a6
	jsr	-120(%a6)		| Disable
	jsr	-150(%a6)		| SuperState
	move.w	#0x2700,%sr
	move.l	%d0,G_EXECSSP(%a5)
	move.l	%sp,G_EXECSP(%a5)
	move.w	INTENAR,G_EXECINTS(%a5)
	move.w	#0x7fff,INTENA
	move.b	CRB_A,G_CRBA(%a5)
	move.b	CRA_B,G_CRAB(%a5)
	move.b	CRB_B,G_CRBB(%a5)
	move.b	#0x7f,ICR_A
	move.b	#0x7f,ICR_B
	lea	4.w,%a0
	lea	G_VECEXEC(%a5),%a1
	moveq	#(G_NVEC - 1),%d1
1:	move.l	(%a0)+,(%a1)+
	dbf	%d1,1b
	tst.l	G_LINUXSP(%a5)
	bne.s	2f
	move.l	G_START(%a5),%a0	| (the first time: Linux starts)
	jmp	(%a0)
2:	lea	G_VECLINUX(%a5),%a0
	lea	4.w,%a1
	moveq	#(G_NVEC - 1),%d1
3:	move.l	(%a0)+,(%a1)+
	dbf	%d1,3b
	move.l	G_LINUXSP(%a5),%sp
	move.w	G_LINUXINTS(%a5),%d0
	or.w	#0x8000,%d0
	move.w	%d0,INTENA
	rts				| (to romdisk.c, which has saved the registers)

/* from romdisk.c, all interrupts off */
gate_enter:
	move.l	gate_self(%pc),%a5
	move.l	%sp,G_LINUXSP(%a5)
	move.w	INTENAR,G_LINUXINTS(%a5)
	move.w	#0x7fff,INTENA
	lea	4.w,%a0
	lea	G_VECLINUX(%a5),%a1
	moveq	#(G_NVEC - 1),%d1
1:	move.l	(%a0)+,(%a1)+
	dbf	%d1,1b
	lea	G_VECEXEC(%a5),%a0
	lea	4.w,%a1
	moveq	#(G_NVEC - 1),%d1
2:	move.l	(%a0)+,(%a1)+
	dbf	%d1,2b

	/* the CIAs: exec's interrupts, but Linux's own two of CIA-A (timer A,
	 * the keyboard). A one-shot timer that ran out while nobody looked:
	 * again, or whoever waits for it waits for ever */
	move.b	#0x7f,ICR_A
	move.b	#0x7f,ICR_B
	tst.b	ICR_A
	tst.b	ICR_B
	move.b	G_MASKA(%a5),%d0
	and.b	#0x16,%d0
	or.b	#0x80,%d0
	move.b	%d0,ICR_A
	move.b	G_MASKB(%a5),%d0
	and.b	#0x1f,%d0
	or.b	#0x80,%d0
	move.b	%d0,ICR_B
	move.b	G_CRBA(%a5),%d0
	lea	CRB_A,%a0
	bsr.s	again
	move.b	G_CRAB(%a5),%d0
	lea	CRA_B,%a0
	bsr.s	again
	move.b	G_CRBB(%a5),%d0
	lea	CRB_B,%a0
	bsr.s	again

	/* (not the disk's, the sound's and the serial port's: they're Linux's,
	 * and wait for it) */
	move.w	G_EXECINTS(%a5),%d0
	and.w	#0x203c,%d0
	or.w	#0x8000,%d0
	move.w	%d0,INTENA
	move.l	G_EXECSP(%a5),%sp
	move.l	G_EXECSSP(%a5),%d0
	move.l	4.w,%a6
	jsr	-156(%a6)		| UserState
	jsr	-126(%a6)		| Enable

	move.l	G_IO(%a5),%a1
	move.w	G_CMD+2(%a5),28(%a1)
	clr.b	30(%a1)
	clr.l	32(%a1)
	move.l	G_LEN(%a5),36(%a1)
	move.l	G_BUF(%a5),40(%a1)
	move.l	G_OFF(%a5),44(%a1)
	jsr	-456(%a6)		| DoIO
	ext.w	%d0
	ext.l	%d0
	move.l	%d0,G_ERROR(%a5)
	move.l	G_IO(%a5),%a1
	move.l	32(%a1),G_ACTUAL(%a5)
	bra	g_loop

again:	btst	#0,%d0			| it was running,
	beq.s	1f
	btst	#0,(%a0)		| and isn't
	bne.s	1f
	or.b	#0x10,%d0		| (from its start)
	move.b	%d0,(%a0)
1:	rts
	.balign	4
gate_end:
