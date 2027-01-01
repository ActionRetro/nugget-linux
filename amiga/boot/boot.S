/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The boot block: Kickstart reads these two sectors and calls them with
 * the trackdisk request in a1 and ExecBase in a6. Stage 2 is read to its
 * place in chip RAM and called with the request (a1), a2 0 and ExecBase (a6).
 * mkadf.py makes the checksum.
 */
#include "layout.h"
	.text
	.ascii	"DOS\0"
	.long	0			| the checksum
	.long	880
	move.l	%a1,%a4			| (a1 doesn't outlive a call)
	move.l	#(S2_MEM_END - STAGE2_ADDR),%d0
	lea	STAGE2_ADDR,%a1
	jsr	-204(%a6)		| AllocAbs
	tst.l	%d0
	beq.s	9f
	move.l	%a4,%a1
	move.w	#2,28(%a1)		| CMD_READ
	move.l	#STAGE2_MAX,36(%a1)
	move.l	#STAGE2_ADDR,40(%a1)
	move.l	#(STAGE2_SECTOR * 512),44(%a1)
	jsr	-456(%a6)		| DoIO
	tst.b	%d0
	bne.s	8f
	move.l	%a4,%a1
	suba.l	%a2,%a2			| (no reader: the disk, by the request)
	jmp	STAGE2_ADDR
8:	move.w	#0x0f80,%d1		| orange: it can't be read
	bra.s	1f
9:	move.w	#0x0f00,%d1		| red: no room for it
1:	move.w	%d1,0xdff180
	bra.s	1b
	.org	1024
