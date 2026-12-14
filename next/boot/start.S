| start.S: the booter's entry (next/boot): the ROM calls it, loaded at
| 0x05800000 from the disk. Interrupts off, the ROM's globals' address
| (at VBR + 4) to boot(), its stack the ROM's. boot() doesn't return: it
| jumps to the kernel. Then the header next/mkdisk.py fills in.
	.text
	.globl	_start
_start:
	bra.w	go
	.ascii	"NUGB"			| (mkdisk.py finds the header by this)
	.globl	k_sector, k_size, k_text, k_end
k_sector: .long	0			| the kernel: its first sector on the disk
k_size:	.long	0			| ...its size (objcopy's binary)
k_text:	.long	0			| its _stext (where it's linked: virtual)
k_end:	.long	0			| its _end (the bootinfo goes there)

go:	move.w	#0x2700,%sr
	lea	__bss_start,%a0		| (the bss: the ROM loads what's before it)
	lea	_end,%a1
1:	cmp.l	%a1,%a0
	bcc	2f
	clr.b	(%a0)+
	bra	1b
2:
	movec	%vbr,%a0
	move.l	4(%a0),-(%sp)		| the ROM's globals
	jsr	boot
3:	bra	3b

| into the kernel (a0: its first instruction), the caches written back
| and off, the MMU and the ROM's transparent maps off
	.globl	enter_kernel
enter_kernel:
	move.l	4(%sp),%a0
	nop
	cpusha	%bc
	nop
	moveq	#0,%d0
	movec	%d0,%cacr
	movec	%d0,%tc
	movec	%d0,%itt0
	movec	%d0,%itt1
	movec	%d0,%dtt0
	movec	%d0,%dtt1
	cinva	%bc
	jmp	(%a0)

| the caches written back and emptied (before DMA into memory: no line of
| the ROM's to be written back over what the DMA puts there)
	.globl	cache_flush
cache_flush:
	nop
	cpusha	%bc
	nop
	rts

| the caches emptied, nothing written back (after DMA into memory)
	.globl	cache_inval
cache_inval:
	nop
	cinva	%bc
	nop
	rts
