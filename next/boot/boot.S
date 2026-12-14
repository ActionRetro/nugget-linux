| boot.S: Nugget Linux's booter for the NeXT -- the boot program the ROM
| loads from the disk (next/mkdisk.py), at 0x05800000 (RAM's last 8 MB:
| out of the kernel's way), the kernel after it in the same a.out.
|
| It turns off what the ROM had on (interrupts, the caches, the MMU's
| transparent translation), copies the kernel to RAM's start (0x04000000
| + its link address: the kernel's virtual 0 is RAM's first byte), clears
| its bss, writes the bootinfo after it (head.S looks for it at _end:
| the machine, the 68040, RAM, the screen) and jumps to it.
|
| next/mkboot.py fills in the header below: where the kernel is in this
| file, how much of it there is, and its _stext and _end.
	.text
	.globl	_start
_start:
	bra.w	go
	.ascii	"NUGB"			| (mkboot.py finds the header by this)
k_off:	.long	0			| the kernel: its offset in this file
k_size:	.long	0			| ...its size (objcopy's binary)
k_text:	.long	0			| its _stext (where it's linked: virtual)
k_end:	.long	0			| its _end (the bootinfo goes there)
b_flags: .long	1			| BI_NEXT_FLAGS: NEXT_F_COLOR
b_nmem:	.long	1			| RAM: how many runs of it,
b_mem:	.long	0x04000000, 0x02000000	| ...each's address and size (the
	.long	0, 0			| Color's: four banks of 8 MB, one
	.long	0, 0			| after another)
	.long	0, 0

	.set	RAM, 0x04000000

go:	move.w	#0x2700,%sr		| no interrupts
	lea	hello,%a0
	bsr	puts
	.chip	68040
	nop
	cpusha	%bc			| (the caches written back, then off)
	nop
	moveq	#0,%d0
	movec	%d0,%cacr
	movec	%d0,%tc			| the MMU off
	movec	%d0,%itt0		| (and the ROM's transparent maps)
	movec	%d0,%itt1
	movec	%d0,%dtt0
	movec	%d0,%dtt1
	cinva	%bc
	.chip	68000

	| the kernel to RAM + _stext
	lea	_start,%a0
	add.l	k_off,%a0
	move.l	k_text,%a1
	add.l	#RAM,%a1
	move.l	k_size,%d0
	addq.l	#3,%d0
	lsr.l	#2,%d0
	bra	2f
1:	move.l	(%a0)+,(%a1)+
2:	subq.l	#1,%d0
	bcc	1b

	| its bss cleared: to RAM + _end
	move.l	k_end,%a2
	add.l	#RAM,%a2
3:	cmp.l	%a2,%a1
	bcc	4f
	clr.l	(%a1)+
	bra	3b

	| the bootinfo at RAM + _end: records of a tag, a size (all of it)
4:	move.l	%a2,%a1
	move.l	#0x00010008,(%a1)+	| BI_MACHTYPE: MACH_NEXT
	move.l	#15,(%a1)+
	move.l	#0x00020008,(%a1)+	| BI_CPUTYPE: CPU_68040
	move.l	#4,(%a1)+
	move.l	#0x00030008,(%a1)+	| BI_FPUTYPE: FPU_68040
	move.l	#4,(%a1)+
	move.l	#0x00040008,(%a1)+	| BI_MMUTYPE: MMU_68040
	move.l	#4,(%a1)+
	lea	b_mem,%a0
	move.l	b_nmem,%d1
	subq.l	#1,%d1
5:	move.l	#0x0005000c,(%a1)+	| BI_MEMCHUNK: address, size
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	dbra	%d1,5b
	move.l	#0x80000008,(%a1)+	| BI_NEXT_FLAGS
	move.l	b_flags,(%a1)+
	clr.l	(%a1)+			| BI_LAST

	lea	jumping,%a0
	bsr	puts
	move.l	k_text,%a0		| (_stext: its first instruction)
	add.l	#RAM,%a0
	jmp	(%a0)

| a string to serial port A (the SCC's channel A: control at +1, data +3)
puts:	move.b	(%a0)+,%d0
	beq	9f
6:	btst	#2,0x02018001
	beq	6b
	move.b	%d0,0x02018003
	bra	puts
9:	rts

hello:	.ascii	"\r\nNugget Linux booter: loading the kernel...\r\n\0"
jumping: .ascii	"Starting Linux.\r\n\0"
	.even
