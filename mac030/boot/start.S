| stage 2's start (mac030/boot): its header (layout.h's S2_*), then at
| S2_ENTRY the code -- the bss cleared, main() called with the ROM's stack.
#include "layout.h"
	.text
	.globl	_start, s2_hdr
_start:
s2_hdr:
	.ascii	"NuggetMac030Boot"
	.space	S2_ENTRY - 16
entry:
	moveq	#4,%d0			| block 4: stage 2 running
	moveq	#0,%d2
	moveq	#7,%d3
	bsr.s	markr
	lea	__bss_start(%pc),%a0	| (position independent: wherever bb.S put it)
	lea	_end(%pc),%a1
1:	cmpa.l	%a1,%a0
	bcc.s	2f
	clr.b	(%a0)+
	bra.s	1b
2:	bsr.l	main
3:	bra.s	3b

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

| into the kernel: interrupts off; the MMU and its transparent translations
| off first (stage 2 checked that what's used here is where it is with it
| off -- and the ROM's tables, in RAM on a 32-bit ROM, may be where the
| kernel goes: copied over with the MMU on, a bus error); the caches
| emptied and off; the kernel's two parts copied down to KERNEL_ADDR (each
| lower than where it's read: copied upward, safely), its bss cleared, the
| bootinfo put at its _end; then its _stext. No stack used once the MMU's
| off: it may be somewhere else then.
|   go_linux(const u32 *g): g[] = src1 len1 src2 len2 end bi bilen stext
	.globl	go_linux
go_linux:
	move.w	#0x2700,%sr
	movea.l	4(%sp),%a2
	lea	zero_l(%pc),%a0
	pmove	(%a0),%tc
	pmove	(%a0),%tt0
	pmove	(%a0),%tt1
	move.l	#0x0808,%d0		| the caches emptied, then off
	movec	%d0,%cacr
	moveq	#0,%d0
	movec	%d0,%cacr
gl_copy:
	movea.l	#KERNEL_ADDR,%a1
	movea.l	(%a2),%a0		| the first part
	move.l	4(%a2),%d1
	lsr.l	#2,%d1
	beq.s	2f
1:	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d1
	bne.s	1b
2:	movea.l	8(%a2),%a0		| the second
	move.l	12(%a2),%d1
	lsr.l	#2,%d1
	beq.s	4f
3:	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d1
	bne.s	3b
4:	movea.l	16(%a2),%a0		| its bss
5:	cmpa.l	%a0,%a1
	bcc.s	6f
	clr.b	(%a1)+
	bra.s	5b
6:	movea.l	20(%a2),%a0		| the bootinfo at _end
	movea.l	16(%a2),%a1
	move.l	24(%a2),%d1
	lsr.l	#2,%d1
7:	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d1
	bne.s	7b
	movea.l	28(%a2),%a3
	jmp	(%a3)

| the same on a 68040: its dirty lines pushed out (its data cache copies
| back), the caches off and emptied, then the MMU (TC) and its four
| transparent windows off, the ATC flushed -- then the copy as above.
	.globl	go_linux40
go_linux40:
	move.w	#0x2700,%sr
	movea.l	4(%sp),%a2
	.chip	68040
	cpusha	%bc
	moveq	#0,%d0
	movec	%d0,%cacr
	cinva	%bc
	movec	%d0,%tc
	movec	%d0,%itt0
	movec	%d0,%itt1
	movec	%d0,%dtt0
	movec	%d0,%dtt1
	pflusha
	.chip	68030
	bra	gl_copy

	.even
zero_l:	.long	0

| stage2.c's memory probe: a bus error (an address with nothing there)
| counted, not a crash -- the access not run again (the 030: the SSW's data
| fault bit cleared; the 040: a read's instruction stepped over), a read's
| value whatever's left, and on.
|   probe_vec(1): our handler in the bus error vector (VBR + 8); (0): back
	.globl	probe_vec, probe_err
probe_vec:
	movec	%vbr,%a0
	lea	probe_save(%pc),%a1
	tst.l	4(%sp)
	beq.s	1f
	move.l	8(%a0),(%a1)
	lea	probe_berr(%pc),%a1
	move.l	%a1,8(%a0)
	rts
1:	move.l	(%a1),8(%a0)
	rts

probe_berr:
	movem.l	%d0/%a0,-(%sp)
	lea	probe_err(%pc),%a0
	addq.l	#1,(%a0)
	move.b	8+6(%sp),%d0		| (the 68040's access error: format 7; the
	andi.b	#0xF0,%d0		| 030's are A and B)
	cmpi.b	#0x70,%d0
	movem.l	(%sp)+,%d0/%a0		| (the flags kept)
	beq.s	1f
	bclr	#0,10(%sp)		| (the SSW's DF: bit 8, its high byte's bit 0)
	rte
1:	btst	#0,12(%sp)		| (its SSW's RW: a read's PC is the move's, run
	beq.s	2f			| again on rte -- stepped past: phys_read's
	addq.l	#2,2(%sp)		| move.l (An),Dn, 2 bytes; a write's done)
2:	rte

	.even
probe_save: .long 0
probe_err: .long 0

| the PowerPC card (stage2.c's ppc_card, ppc/cardtest): into native code
| by the nanokernel's back door, as EMILE's switch_to_PPC.S (from BootX):
| a register image on a 1 KB-aligned stack -- the PC at +0xFC, each GPR's
| low word at +0x104 + 8n, the FPRs from +0x200 (all zero) -- then 'Gary',
| 0x05051956, the MSR bits to clear (EE, PR) and RESET: native, supervisor,
| interrupts off, at that PC. Back here only if the door stayed shut.
|   enter_ppc(u32 pc, u32 r3)
	.globl	enter_ppc
enter_ppc:
	link	%fp,#0
	movem.l	%d2-%d7/%a2-%a5,-(%sp)
	move.l	%sp,%d0
	andi.w	#0xFC00,%d0
	movea.l	%d0,%sp
	move.w	#0xBF,%d0
1:	clr.l	-(%sp)
	dbra	%d0,1b
	move.l	8(%fp),0xFC(%sp)
	move.l	12(%fp),0x100+8*3+4(%sp)
	movea.l	#0x47617279,%a0		| 'Gary'
	movea.l	#0x05051956,%a1
	move.l	#0xC000,%d0
	moveq	#0,%d2
	moveq	#0,%d3			| (or'd into the MSR: CB.r7 = d3)
	reset				| the key: PR and EE cleared, back here
	move.l	%sp,%a2
	move.l	#200000,%d7		| (refused that often: back to stage 2)
2:	move.l	%a2,-(%sp)		| the register image
	.short	0xFE03			| the emulator runs it native (EMILE's)
	addq.l	#4,%sp
	bne.s	3f
	subq.l	#1,%d7
	bne.s	2b
3:	lea	-40(%fp),%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a5
	unlk	%fp
	rts

| the card test's native code (ppc/cardtest, built by make-mac030.sh)
	.even
	.globl	ppc_blob, ppc_blob_end
ppc_blob:
	.incbin	"/mac030/out/cardtest.bin"
ppc_blob_end:
	.even
| the PowerPC boot's native half (ppc/boot601, built by make-mac030.sh)
	.globl	pb_blob, pb_blob_end
pb_blob:
	.incbin	"/mac030/out/boot601.bin"
pb_blob_end:
	.even
