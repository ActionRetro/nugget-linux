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
| RAM and the screen: from the ROM's globals (its "mg": its address the
| ROM keeps at VBR + 4, where NetBSD/next68k's boot finds it): a size code for
| each of the 4 SIMM banks at mg+0 (the low 2 bits: 0 empty, 1 large, 2
| medium, 3 small), the machine at mg+936 (1 NeXTstation, 3 the Color, 4
| and 5 the Turbos, 0 and 2 Cubes). Banks are a large one's size apart;
| the ROM keeps RAM's last 8 KB.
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
b_flags: .long	1			| BI_NEXT_FLAGS: NEXT_F_COLOR (the ROM's says)
b_nmem:	.long	1			| RAM: how many runs of it,
b_mem:	.long	0x04000000, 0x02000000	| ...each's address and size (as
	.long	0, 0			| the ROM says: this if it says
	.long	0, 0			| nothing)
	.long	0, 0

	.set	RAM, 0x04000000

go:	move.w	#0x2700,%sr		| no interrupts
	.chip	68040
	movec	%vbr,%a3		| the ROM's globals: at VBR + 4
	.chip	68000
	move.l	4(%a3),%a3
	lea	hello,%a0
	bsr	puts
	bsr	rominfo
	lea	s_mg,%a0		| (what the ROM said: its SIMMs, the machine)
	bsr	puts
	move.l	(%a3),%d0
	bsr	puthex
	lea	s_mach,%a0
	bsr	puts
	move.l	936(%a3),%d0
	bsr	puthex
	lea	s_mem,%a0
	bsr	puts
	move.l	b_mem+4,%d0
	bsr	puthex
	lea	s_nl,%a0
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
	| BI_COMMAND_LINE: the consoles (and, the gray screen's, its text
	| black: Linux's 4 grays the other way round from the NeXT's)
	move.l	%a1,%a4			| (its tag and size: once it's written)
	addq.l	#4,%a1
	lea	cmdline,%a0
12:	move.b	(%a0)+,(%a1)+
	bne	12b
	btst	#0,b_flags+3
	bne	13f
	subq.l	#1,%a1
	lea	cmd_gray,%a0
14:	move.b	(%a0)+,(%a1)+
	bne	14b
13:	move.l	%a1,%d0			| (rounded up to a long)
	addq.l	#3,%d0
	and.l	#-4,%d0
	move.l	%d0,%a1
	sub.l	%a4,%d0
	or.l	#0x00070000,%d0
	move.l	%d0,(%a4)
	clr.l	(%a1)+			| BI_LAST

	lea	jumping,%a0
	bsr	puts
	move.l	k_text,%a0		| (_stext: its first instruction)
	add.l	#RAM,%a0
	jmp	(%a0)

| RAM's runs and the screen, from the ROM's globals (a3)
rominfo:
	moveq	#0,%d0
	move.b	936(%a3),%d0		| the machine
	moveq	#0,%d1			| BI_NEXT_FLAGS
	cmp.b	#3,%d0
	beq	1f
	cmp.b	#5,%d0
	bne	2f
1:	or.l	#1,%d1			| NEXT_F_COLOR
2:	cmp.b	#4,%d0
	blt	3f
	or.l	#2,%d1			| NEXT_F_TURBO (4, 5, 8)
3:	move.l	%d1,b_flags
	| a bank's sizes: large, medium, small
	lea	sz_std,%a1
	cmp.b	#3,%d0
	bne	4f
	lea	sz_color,%a1
4:	btst	#1,%d1
	beq	5f
	lea	sz_turbo,%a1
5:	lea	b_mem,%a2		| the runs, as found
	moveq	#0,%d2			| how many
	moveq	#0,%d3			| the bank
6:	moveq	#3,%d4
	and.b	(%a3,%d3.w),%d4		| its size's code
	beq	9f
	subq.l	#1,%d4
	lsl.l	#2,%d4
	move.l	(%a1,%d4.w),%d5		| its size
	move.l	#0x04000000,%d6		| its start: RAM + the bank * a large one's
	move.w	%d3,%d7
	bra	11f
10:	add.l	(%a1),%d6
11:	dbra	%d7,10b
	tst.l	%d2			| (right after the last run: part of it)
	beq	7f
	move.l	-8(%a2),%d7
	add.l	-4(%a2),%d7
	cmp.l	%d6,%d7
	bne	7f
	add.l	%d5,-4(%a2)
	bra	9f
7:	move.l	%d6,(%a2)+
	move.l	%d5,(%a2)+
	addq.l	#1,%d2
9:	addq.l	#1,%d3
	cmp.l	#4,%d3
	blt	6b
	tst.l	%d2
	beq	8f			| (none: as it was)
	sub.l	#0x2000,-4(%a2)		| (the ROM's last 8 KB)
	move.l	%d2,b_nmem
8:	rts

sz_std:	.long	0x01000000, 0x00400000, 0x00100000
sz_color: .long	0x00800000, 0x00200000, 0x00080000
sz_turbo: .long	0x02000000, 0x00800000, 0x00200000

| a string to serial port A (the SCC's channel A: control at +1, data +3)
puts:	move.b	(%a0)+,%d0
	beq	9f
6:	btst	#2,0x02018001
	beq	6b
	move.b	%d0,0x02018003
	bra	puts
9:	rts

| d0 in hex, to serial port A
puthex:	moveq	#7,%d2
1:	rol.l	#4,%d0
	moveq	#15,%d1
	and.l	%d0,%d1
	move.b	hexd(%pc,%d1.w),%d1
2:	btst	#2,0x02018001
	beq	2b
	move.b	%d1,0x02018003
	dbra	%d2,1b
	rts
hexd:	.ascii	"0123456789abcdef"

s_mg:	.ascii	"ROM: SIMMs \0"
s_mach:	.ascii	", machine \0"
s_mem:	.ascii	", RAM \0"
s_nl:	.ascii	"\r\n\0"
cmdline: .ascii	"console=ttyS0,9600 console=tty0 earlyprintk print-fatal-signals=1\0"
cmd_gray: .ascii " vt.color=0x0f\0"
hello:	.ascii	"\r\nNugget Linux booter: loading the kernel...\r\n\0"
jumping: .ascii	"Starting Linux.\r\n\0"
	.even
