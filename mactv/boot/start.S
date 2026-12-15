| stage 2's start (mactv/boot): its header (layout.h's S2_*), then at
| S2_ENTRY the code -- the bss cleared, main() called with the ROM's stack.
#include "layout.h"
	.text
	.globl	_start, s2_hdr
_start:
s2_hdr:
	.ascii	"NuggetMacTVBoot!"
	.space	S2_ENTRY - 16
entry:
	movea.l	0x824,%a0		| block 4: stage 2 running
	adda.w	#4*MARK_W,%a0
	moveq	#7,%d1
0:	move.l	#-1,(%a0)
	move.l	#-1,4(%a0)
	move.l	#-1,8(%a0)
	adda.w	0x106,%a0
	dbra	%d1,0b
	lea	__bss_start,%a0
	lea	_end,%a1
1:	cmpa.l	%a1,%a0
	bcc.s	2f
	clr.b	(%a0)+
	bra.s	1b
2:	jsr	main
3:	bra.s	3b

| into the kernel: interrupts off, the caches emptied and off, the MMU and
| its transparent translations off, the kernel's two parts copied down to
| KERNEL_ADDR (each lower than where it's read: copied upward, safely), its
| bss cleared, the bootinfo put at its _end -- then its _stext.
|   go_linux(const u32 *g): g[] = src1 len1 src2 len2 end bi bilen stext
	.globl	go_linux
go_linux:
	move.w	#0x2700,%sr
	movea.l	4(%sp),%a2
	moveq	#0,%d0
	move.l	%d0,-(%sp)
	pmove	(%sp),%tc
	pmove	(%sp),%tt0
	pmove	(%sp),%tt1
	addq.l	#4,%sp
	move.l	#0x0808,%d0		| the caches emptied, then off
	movec	%d0,%cacr
	moveq	#0,%d0
	movec	%d0,%cacr
	movea.l	#KERNEL_ADDR,%a1
	movea.l	(%a2),%a0		| the first part
	move.l	4(%a2),%d1
	bsr.s	copy
	movea.l	8(%a2),%a0		| the second
	move.l	12(%a2),%d1
	bsr.s	copy
	movea.l	16(%a2),%a0		| its bss
2:	cmpa.l	%a0,%a1
	bcc.s	3f
	clr.b	(%a1)+
	bra.s	2b
3:	movea.l	20(%a2),%a0		| the bootinfo at _end
	movea.l	16(%a2),%a1
	move.l	24(%a2),%d1
	lsr.l	#2,%d1
4:	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d1
	bne.s	4b
	movea.l	28(%a2),%a0
	jmp	(%a0)

| d1 bytes (a multiple of 4) from a0 to a1, a1 left past them
copy:	lsr.l	#2,%d1
	beq.s	2f
1:	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d1
	bne.s	1b
2:	rts
