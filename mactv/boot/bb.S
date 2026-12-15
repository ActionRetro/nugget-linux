| The Macintosh TV's boot blocks (mactv/mkdisk.py): stage 2 read with the
| ROM's _Read, through the boot disk's driver (our scsidrvr: the ROM's own
| SCSI Manager), to STAGE2_ADDR, and run. Assembled at offset 0x8A, after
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
1:	moveq	#0,%d0			| block 0: the boot blocks run
	bsr.w	mark
	cmpi.l	#MIN_MEMTOP,0x108	| MemTop: enough, else stop, the screen's
	bhs.s	2f			| top inverted (no font here)
	bra.w	fail
2:	moveq	#MARK_W,%d0		| block 1: the memory's enough
	bsr.w	mark
	moveq	#0,%d5			| (read so far)
chunk:	moveq	#3,%d6			| 16 KB at a time, as the Plus's (64 KB
retry:	lea	pb(%pc),%a0		| at once failed on the Mac TV), four tries
	move.w	0x210,22(%a0)		| ioVRefNum = BootDrive
	move.w	0xB34,24(%a0)		| ioRefNum = BtDskRfn
	move.l	#STAGE2_ADDR,%d0
	add.l	%d5,%d0
	move.l	%d0,32(%a0)		| ioBuffer
	move.l	#0x4000,36(%a0)		| ioReqCount
	move.w	#1,44(%a0)		| ioPosMode = fsFromStart
	move.l	payload_off(%pc),%d0
	add.l	%d5,%d0
	move.l	%d0,46(%a0)		| ioPosOffset
	.short	0xA002			| _Read
	tst.w	%d0
	beq.s	1f
	dbra	%d6,retry
	bra.w	failerr
1:	add.l	#0x4000,%d5
	cmpi.l	#STAGE2_SIZE,%d5
	blo.s	chunk
ok:	moveq	#2*MARK_W,%d0		| block 2: stage 2 read
	bsr.w	mark
	movea.l	#STAGE2_ADDR,%a1
	cmpi.l	#0x4E756767,(%a1)	| "Nugg": stage 2's
	bne.w	fail
	moveq	#3*MARK_W,%d0		| block 3: it's stage 2
	bsr.w	mark
	movea.l	#STAGE2_ADDR,%a1
	move.l	payload_off(%pc),S2_OFF(%a1)
	move.l	payload_len(%pc),S2_LEN(%a1)
	move.w	0x210,S2_DRIVE(%a1)
	move.w	0xB34,S2_REFNUM(%a1)
	jmp	S2_ENTRY(%a1)

| a black block, 12 bytes by 8 rows, D0 bytes along the screen's top
| (ScrnBase, ScreenRow: whatever its depth)
mark:	movea.l	0x824,%a0
	adda.w	%d0,%a0
	moveq	#7,%d1
1:	move.l	#-1,(%a0)
	move.l	#-1,4(%a0)
	move.l	#-1,8(%a0)
	adda.w	0x106,%a0
	dbra	%d1,1b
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
5:	movea.l	0x824,%a0
	move.w	0x106,%d1
	mulu.w	#24,%d1
	adda.l	%d1,%a0			| (24 rows down)
	moveq	#15,%d0
	sub.w	%d6,%d0
	mulu.w	#MARK_W,%d0
	adda.w	%d0,%a0
	moveq	#1,%d1			| (a 0: 2 rows)
	btst	%d6,%d7
	beq.s	6f
	moveq	#7,%d1			| (a 1: 8)
6:	move.l	#-1,(%a0)
	move.l	#-1,4(%a0)
	move.l	#-1,8(%a0)
	adda.w	0x106,%a0
	dbra	%d1,6b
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
