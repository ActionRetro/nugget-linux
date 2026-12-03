| boot.S: the Lisa boot block. The boot ROM loads it (sector 0 of the
| floppy, tagged $AAAA) at $20000 and jumps here. It reads stage 2 (the next
| 32 sectors) to STAGE2_ADDR through the I/O board's floppy controller,
| notes the boot drive in its header, and jumps to it. On an error it fills
| the screen with a pattern and stops.
|
| The controller (from the boot ROM): drive, side, sector and track go in
| its shared memory, then command $81 (with function 0, read); when it's
| done it raises a VIA line, its error byte says how it went, and $85 with
| $CC clears it. The sector's tags and data are then in its memory, every
| other byte.
#include "layout.h"

	.text
	.globl	_start
_start:
	move.w	#0x2700, %sr
	move.b	BOOT_DRIVE_VAR, %d7		| the boot drive ($00 or $80)
	lea	STAGE2_ADDR, %a2
	moveq	#S2_SECTOR, %d6			| the logical sector
	moveq	#S2_SECTORS - 1, %d5
next:
	moveq	#3, %d4				| tries
1:	bsr.s	read_sector
	beq.s	2f
	subq.w	#1, %d4
	bne.s	1b
	move.l	#0x55555555, %d0		| failed: gray screen
	bra.s	halt
2:	addq.w	#1, %d6
	dbra	%d5, next
	lea	STAGE2_ADDR, %a0
	move.b	%d7, S2_DRIVE(%a0)
	jmp	S2_ENTRY(%a0)

halt:	lea	SCREEN, %a0
	move.w	#(32768 / 4) - 1, %d1
3:	move.l	%d0, (%a0)+
	dbra	%d1, 3b
4:	bra.s	4b

| Read logical sector d6 of drive d7 to a2 (a2 advances 512 if it worked).
| Z set if it did. Uses d0-d3, a0, a1.
read_sector:
	| logical sector -> track, sector: 12 sectors a track on tracks 0-15,
	| 11 on 16-31, 10, 9, then 8 on 64-79 (the Sony 400K zones)
	move.w	%d6, %d0
	moveq	#0, %d1				| first track of the zone
	moveq	#12, %d2			| its sectors a track
5:	move.w	%d2, %d3
	lsl.w	#4, %d3				| 16 tracks a zone
	cmp.w	%d3, %d0
	blo.s	6f
	sub.w	%d3, %d0
	add.w	#16, %d1
	subq.w	#1, %d2
	bra.s	5b
6:	divu	%d2, %d0			| d0 = sector << 16 | track in zone
	add.w	%d0, %d1			| the track
	swap	%d0				| the sector
	lea	FDC_BASE, %a0
	move.b	%d7, 4(%a0)			| drive
	clr.b	6(%a0)				| side
	move.b	%d0, 8(%a0)			| sector
	move.b	%d1, 10(%a0)			| track
	clr.b	12(%a0)
	clr.b	2(%a0)				| function: read
	move.b	#0x81, (%a0)			| go
	move.l	#0x200000, %d1
7:	btst	#4, FDC_VIA_IRQ			| done?
	bne.s	8f
	subq.l	#1, %d1
	bne.s	7b
	moveq	#-1, %d0			| timed out
	rts
8:	move.b	16(%a0), %d2			| its error
	move.b	#0xcc, 2(%a0)
	move.b	#0x85, (%a0)			| clear the interrupt
	move.l	#0x200000, %d1
9:	tst.b	(%a0)
	beq.s	10f
	subq.l	#1, %d1
	bne.s	9b
10:	tst.b	%d2
	bne.s	12f
	lea	1024(%a0), %a1			| the data, every other byte
	move.w	#(512 / 4) - 1, %d1
11:	movep.l	0(%a1), %d0
	move.l	%d0, (%a2)+
	addq.l	#8, %a1
	dbra	%d1, 11b
	moveq	#0, %d0
12:	rts
