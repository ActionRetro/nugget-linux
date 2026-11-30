| pfboot.S: the Lisa boot block for the ProFile. The boot ROM (or the
| Cameo/Aphid Selector, which reads block 0 itself) loads it at $20000 and
| jumps here. It reads stage 2 (blocks 1-32) to STAGE2_ADDR, tells it it
| came from the ProFile, and jumps to it. The protocol is pf.h's (the boot
| ROM's, rev H $FE1F70), in assembly to leave room for showing what
| happens, since a fault here would otherwise go to the ROM's handlers,
| which start the machine over:
|   - a mark (16 pixels) at the top left of the screen for each block read
|   - any exception: vertical stripes, and stop
|   - a block that won't read: grey, a bar for the error number (1-7: as
|     pf.h's -1..-7), and stop
#include "layout.h"

VIA	= 0xFCD901			| the parallel port's VIA, registers 8 apart
ORB	= 0
ORA	= 8				| (strobed)
DDRB	= 16
DDRA	= 24
PCR	= 96
ORA_NH	= 120			| (no strobe)
BSY	= 1				| port B bits
DEN	= 2
RRW	= 3
CMD	= 4
M_DEN	= 0x04				| ...and masks
M_RRW	= 0x08
M_CMD	= 0x10

	.text
	.globl	_start
_start:
	move.w	#0x2700, %sr
	lea	STACK_TOP, %sp
	move.b	#SCREEN >> 15, 0xFCE800		| the screen where we draw
	lea	caught(%pc), %a0		| every exception: ours
	lea	8, %a1
	moveq	#61, %d0
1:	move.l	%a0, (%a1)+
	dbra	%d0, 1b

	lea	VIA, %a0
	lea	0xFCDD81, %a1			| (as the ROM: keyboard VIA PB5, PB7)
	ori.b	#0xa0, (%a1)
	ori.b	#0xa0, 4(%a1)
	andi.b	#0x7b, PCR(%a0)			| CA2: pulse
	ori.b	#0x6b, PCR(%a0)
	move.b	#0, DDRA(%a0)
	ori.b	#M_RRW + M_CMD, ORB(%a0)
	andi.b	#0xff - M_DEN, ORB(%a0)
	andi.b	#0xfc, DDRB(%a0)
	ori.b	#M_DEN + M_RRW + M_CMD, DDRB(%a0)

	lea	STAGE2_ADDR, %a2
	lea	SCREEN, %a3			| the marks
	moveq	#S2_SECTOR, %d6			| the block
	moveq	#S2_SECTORS - 1, %d5
next:	moveq	#4, %d4				| tries
2:	jbsr	pf_read
	jbeq	3f
	subq.w	#1, %d4
	jbne	2b
	jbra	failed
3:	move.w	#-1, (%a3)+
	addq.l	#1, %d6
	dbra	%d5, next
	move.b	#S2_DEV_PROFILE, STAGE2_ADDR + S2_DRIVE
	jmp	STAGE2_ADDR + S2_ENTRY

| d0: -1..-7. Grey below the marks, then -d0 black bars
failed:	neg.l	%d0
	move.l	#0x55555555, %d1
	jbsr	fill
	lea	SCREEN + 90 * 12, %a1
	subq.w	#1, %d0
4:	move.l	%a1, %a3			| a bar 32 x 40
	moveq	#39, %d2
1:	move.l	#-1, (%a3)
	lea	90(%a3), %a3
	dbra	%d2, 1b
	addq.l	#6, %a1
	dbra	%d0, 4b
	jbra	.

caught:	move.w	#0x2700, %sr
	move.l	#0xff00ff00, %d1
	jbsr	fill
	jbra	.

| the screen from row 8 down to d1 (uses a1, d2)
fill:	lea	SCREEN + 90 * 8, %a1
	move.w	#(90 * 356) / 4 - 1, %d2
5:	move.l	%d1, (%a1)+
	dbra	%d2, 5b
	rts

| ---- the ProFile ----
| BSY high (wait_hi) or low (wait_lo), within d2 tries: d2 0 if not
wait_hi: btst	#BSY, ORB(%a0)
	jbne	6f
	subq.l	#1, %d2
	jbne	wait_hi
6:	rts
wait_lo: btst	#BSY, ORB(%a0)
	jbeq	6b
	subq.l	#1, %d2
	jbne	wait_lo
	rts

| the handshake, the drive to say d3: d0 0 (and Z) if it went through
hs:	andi.b	#0xff - M_CMD, ORB(%a0)
	move.b	#0, DDRA(%a0)
	moveq	#-1, %d0
	move.l	#0x10000, %d2
	jbsr	wait_lo
	tst.l	%d2
	jbeq	8f
	move.b	ORA_NH(%a0), %d1
	andi.b	#0xff - M_RRW - M_CMD, ORB(%a0)
	move.b	#0xff, DDRA(%a0)
	moveq	#-2, %d0
	cmp.b	%d3, %d1
	jbne	7f
	move.b	#0x55, ORA_NH(%a0)
	ori.b	#M_CMD, ORB(%a0)
	moveq	#-3, %d0
	move.l	#0x200000, %d2
	jbsr	wait_hi
	tst.l	%d2
	jbeq	8f
	moveq	#0, %d0
	jbra	8f
7:	move.b	%d0, ORA_NH(%a0)		| (not $55: no)
	ori.b	#M_CMD, ORB(%a0)
8:	move.b	#0, DDRA(%a0)
	ori.b	#M_RRW + M_CMD, ORB(%a0)
	tst.l	%d0
	rts

| block d6 to a2 (a2 on 512 if it worked): d0 0 (and Z) if it did
pf_read:
	moveq	#-4, %d0
	move.l	#0x200000, %d2
	jbsr	wait_hi
	tst.l	%d2
	jbeq	9f
	moveq	#1, %d3
	jbsr	hs
	jbne	9f
	andi.b	#0xff - M_RRW, ORB(%a0)
	move.b	#0xff, DDRA(%a0)
	moveq	#0, %d0
	move.b	%d0, ORA(%a0)			| read
	move.l	%d6, %d0
	swap	%d0
	move.b	%d0, ORA(%a0)			| the block
	move.w	%d6, %d0
	lsr.w	#8, %d0
	move.b	%d0, ORA(%a0)
	move.b	%d6, ORA(%a0)
	move.b	#10, ORA(%a0)			| retries
	move.b	#3, ORA(%a0)			| spare threshold
	move.b	#0, DDRA(%a0)
	ori.b	#M_RRW, ORB(%a0)
	moveq	#2, %d3
	jbsr	hs
	jbne	9f
	moveq	#3, %d0				| the status
1:	lsl.l	#8, %d1
	move.b	ORA(%a0), %d1
	dbra	%d0, 1b
	moveq	#19, %d0			| the tags: skipped
2:	move.b	ORA(%a0), %d3
	dbra	%d0, 2b
	move.w	#511, %d0
3:	move.b	ORA(%a0), (%a2)+
	dbra	%d0, 3b
	moveq	#0, %d0
	and.l	#0xc140c000, %d1		| (the ROM's test)
	jbeq	9f
	moveq	#-7, %d0
	lea	-512(%a2), %a2
9:	tst.l	%d0
	rts
