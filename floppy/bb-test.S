| Boot block smoke test: invert the screen, then hang.
	.text
	.globl	_start
_start:
	movea.l	0x824,%a0		| ScrnBase
	move.w	#(21888/4)-1,%d0
1:	not.l	(%a0)+
	dbra	%d0,1b
2:	bra.s	2b
