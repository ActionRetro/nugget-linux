| The 68030 Macs' boot blocks (mac030/mkdisk.py): stage 2 read with the
| ROM's _Read, through the boot disk's driver (our scsidrvr: the ROM's own
| SCSI Manager), to STAGE2_BELOW under the ROM's stack, and run. Assembled at offset 0x8A, after
| a System floppy's header (floppy/bootblock-header.bin), as the Plus's
| boot.S; mkdisk.py patches PAYL and the length after it.

#include "layout.h"

	.text
	.globl	_start
_start:
	bra.s	1f
payload_off:
	.ascii	"PAYL"			| patched: the payload's byte offset
payload_len:
	.long	0			| patched: its length
1:	cmpi.l	#MIN_MEMTOP,0x108	| MemTop: enough, else stop, the screen's
	bhs.s	2f			| top inverted (no font here)
	bra.w	fail
2:	move.l	%sp,%d4			| (where: under the ROM's stack -- D4)
	andi.w	#0,%d4
	subi.l	#STAGE2_BELOW,%d4
	moveq	#0,%d5			| (read so far)
chunk:	moveq	#3,%d6			| 16 KB at a time, as the Plus's (64 KB
retry:	lea	pb(%pc),%a0		| at once failed on the Mac TV), four tries
	move.w	0x210,22(%a0)		| ioVRefNum = BootDrive
	move.w	0xB34,24(%a0)		| ioRefNum = BtDskRfn
	move.l	%d4,%d0
	add.l	%d5,%d0
	move.l	%d0,32(%a0)		| ioBuffer
	move.l	#0x4000,36(%a0)		| ioReqCount
	move.w	#1,44(%a0)		| ioPosMode = fsFromStart
	move.l	payload_off(%pc),%d0
	add.l	%d5,%d0
	move.l	%d0,46(%a0)		| ioPosOffset
	movem.l	%d4-%d6,-(%sp)		| (kept: the LC 575's ROM's _Read, through its
	.short	0xA002			| SCSI Manager, came back with D4 not ours)
	movem.l	(%sp)+,%d4-%d6		| (movem: the flags left as _Read set them)
	tst.w	%d0
	beq.s	1f
	dbra	%d6,retry
	bra.w	failerr
1:	add.l	#0x4000,%d5
	cmpi.l	#STAGE2_SIZE,%d5
	blo.s	chunk
ok:	movea.l	%d4,%a1
	cmpi.l	#0x4E756767,(%a1)	| "Nugg": stage 2's
	bne.w	fail
	movea.l	%d4,%a1
	move.l	payload_off(%pc),S2_OFF(%a1)
	move.l	payload_len(%pc),S2_LEN(%a1)
	move.w	0x210,S2_DRIVE(%a1)
	move.w	0xB34,S2_REFNUM(%a1)
	cmpi.b	#4,0x12F		| CPUFlag: a 68040's data cache copies back --
	blo.s	3f			| stage 2, just read, may be in it, not in RAM
	.short	0xF4F8			| (cpusha %bc: pushed, the instruction cache
3:	jmp	S2_ENTRY(%a1)		| emptied: what's run is what was read)

| block D0 of the progress row, D3 + 1 rows tall from screen row D2:
| ScrnBase and ScreenRow, whatever the depth -- 3 bytes wide, 4 apart on a
| narrow screen (the SE/30's 1-bit rows of 64: 16 fit), 12 wide and 16
| apart on a wide one (the Mac TV's in color). Uses D0-D3, A0-A1.
markr:	movea.l	0x824,%a0
	move.w	0x106,%d1
	mulu.w	%d2,%d1
	adda.l	%d1,%a0
	moveq	#11,%d1
	cmpi.w	#128,0x106
	bhi.s	1f
	moveq	#2,%d1
	lsl.w	#2,%d0
	bra.s	2f
1:	lsl.w	#4,%d0
2:	adda.w	%d0,%a0
3:	movea.l	%a0,%a1
	move.w	%d1,%d0
4:	st	(%a1)+
	dbra	%d0,4b
	adda.w	0x106,%a0
	dbra	%d3,3b
	rts

fail:	bsr.s	invert
4:	bra.s	4b

| a read failed: inverted, and its error (negated) under the blocks, in
| binary, its top bit at the left -- a 1 a tall block, a 0 a short one
failerr:
	move.w	%d0,%d7
	neg.w	%d7
	bsr.s	invert
	moveq	#15,%d6
5:	moveq	#15,%d0
	sub.w	%d6,%d0
	moveq	#24,%d2			| (24 rows down)
	moveq	#1,%d3			| (a 0: 2 rows)
	btst	%d6,%d7
	beq.s	6f
	moveq	#7,%d3			| (a 1: 8)
6:	bsr.w	markr
	dbra	%d6,5b
7:	bra.s	7b

| the screen's first 32 KB inverted
invert:	movea.l	0x824,%a0
	move.w	#(0x8000/4)-1,%d1
3:	not.l	(%a0)+
	dbra	%d1,3b
	rts

	.even
pb:	.space	50
