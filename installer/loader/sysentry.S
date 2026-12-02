| The start of NuggetLoader's code: copy stage 2 into place and run it.
|
| After mounting the boot volume and opening the System file named in the
| boot blocks (_InitResources), the Mac ROM (Plus, SE, Classic, LC...) reads
| that file's data fork, less its first 512 bytes, into a _NewPtr block and
| calls it (jsr). That's us, at no particular address, so position
| independent. Stage 2 (padded to STAGE2_SIZE) follows; it runs at
| STAGE2_ADDR, in memory nothing uses yet on a 4 MB Mac.

#include "layout.h"
#include "boot_msg.inc"		/* floppy/: the 4 MB message */

	.text
	.globl	_start
_start:
	| Everything is laid out for 4 MB (stage 2 alone sits at 3.75 MB).
	| With less, say so on screen and stop.
	cmpi.l	#0x400000,0x108		| MemTop
	bhs.s	2f
	movea.l	0x824,%a1		| ScrnBase
	adda.w	#(240*64 + (64 - MSG_BYTES) / 2),%a1
	lea	msg_bitmap(%pc),%a0
	move.w	#MSG_ROWS-1,%d1
6:	move.w	#MSG_BYTES-1,%d2
7:	move.b	(%a0)+,(%a1)+
	dbra	%d2,7b
	adda.w	#(64 - MSG_BYTES),%a1
	dbra	%d1,6b
3:	bra.s	3b
2:
	lea	stage2(%pc),%a0
	movea.l	#STAGE2_ADDR,%a1
	move.w	#(STAGE2_SIZE / 4) - 1,%d0
1:	move.l	(%a0)+,(%a1)+
	dbra	%d0,1b
	movea.l	#STAGE2_ADDR,%a1
	move.w	0x210,S2_INFO_DRIVE(%a1)	| BootDrive: the volume we're on
	jmp	S2_ENTRY(%a1)

#define MSG_DATA
#include "boot_msg.inc"

	.balign	4
stage2:					| mkfloppy.py appends stage 2 here
