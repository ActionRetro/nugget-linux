/*
 * DOOM on the bare Mac Plus: its files, in the image (bare.c's open and
 * mmap find them here by name). The assembler's -I: the WAD directory.
 */
	.section .rodata.barefiles,"a"
	.balign	4
	.globl	bare_files
bare_files:
	.long	n0, f0, f0e
	.long	n1, f1, f1e
	.long	n2, f2, f2e
	.long	0
n0:	.asciz	"DOOM64NG.WAD"
n1:	.asciz	"DOOM64NM.WAD"
n2:	.asciz	"SCREENS.BIN"
	.balign	16
f0:	.incbin	"DOOM64NG-PLUS.WAD"
f0e:
	.balign	16
f1:	.incbin	"DOOM64NM-E1M1.WAD"
f1e:
	.balign	16
f2:	.incbin	"SCREENS.BIN"
f2e:
	.balign	4
