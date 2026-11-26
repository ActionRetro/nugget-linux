| memcpy for the 68000, linked into the desktop programs ahead of uClibc's.
| uClibc's generic one moves longwords only between 4-byte aligned
| addresses and otherwise merges with shifts, which cost the 68000 2 cycles
| a bit. The 68000 moves a longword between any two even addresses, so:
| when source and destination have the same parity (after one byte if both
| are odd), 32 bytes per pass of the loop; else bytes, 8 a pass.
|   void *memcpy(void *dst, const void *src, size_t n)

	.text
	.globl	memcpy
	.type	memcpy, @function
memcpy:
	move.l	4(%sp),%a1		| dst
	move.l	8(%sp),%a0		| src
	move.l	12(%sp),%d1		| n
	moveq	#16,%d0
	cmp.l	%d0,%d1
	bcs.s	.Lbytes			| short: bytes
	move.l	%a0,%d0
	sub.l	%a1,%d0
	btst	#0,%d0
	bne.s	.Lbytes			| different parity: bytes
	move.l	%a1,%d0
	btst	#0,%d0
	beq.s	1f
	move.b	(%a0)+,(%a1)+		| both odd: one byte, then both even
	subq.l	#1,%d1
1:	move.l	%d1,%d0
	lsr.l	#5,%d0			| 32-byte blocks
	beq.s	3f
2:	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d0
	bne.s	2b
3:	moveq	#31,%d0
	and.w	%d1,%d0			| what's left: up to 7 longs, a word, a byte
	lsr.w	#2,%d0
	bra.s	5f
4:	move.l	(%a0)+,(%a1)+
5:	dbra	%d0,4b
	btst	#1,%d1
	beq.s	6f
	move.w	(%a0)+,(%a1)+
6:	btst	#0,%d1
	beq.s	.Ldone
	move.b	(%a0)+,(%a1)+
.Ldone:
	move.l	4(%sp),%d0
	rts

.Lbytes:				| 8 bytes a pass, then the rest
	move.l	%d1,%d0
	lsr.l	#3,%d0
	beq.s	3f
2:	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	move.b	(%a0)+,(%a1)+
	subq.l	#1,%d0
	bne.s	2b
3:	and.w	#7,%d1
	bra.s	5f
4:	move.b	(%a0)+,(%a1)+
5:	dbra	%d1,4b
	move.l	4(%sp),%d0
	rts
	.size	memcpy, .-memcpy
