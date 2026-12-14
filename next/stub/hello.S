| hello.S: the first thing of ours the NeXT ROM runs (next/mkdisk.py puts
| it on a disk as the boot program, an a.out the ROM loads at its entry).
| It says hello on serial port A, then paints the top of the screen purple
| (the Color's: 16 bits a pixel, 4 each of red, green, blue, alpha; rows
| 1152 pixels apart -- 1120 shown), then waits.
	.text
	.globl	_start
_start:
	move.w	#0x2700,%sr		| (no interrupts)
	lea	msg,%a0
1:	move.b	(%a0)+,%d0
	beq	2f
3:	move.b	0x02018001,%d1		| channel A's RR0
	btst	#2,%d1			| (the transmitter's empty)
	beq	3b
	move.b	%d0,0x02018003		| channel A's data
	bra	1b
2:	move.l	#0x2C000000,%a0		| the color screen
	move.l	#0x80FF80FF,%d0		| purple, two pixels (red 8, green 0, blue F, alpha F)
	move.l	#(1152*64/2)-1,%d1	| the top 64 rows
4:	move.l	%d0,(%a0)+
	subq.l	#1,%d1
	bne	4b
5:	bra	5b
msg:	.ascii	"Hello from Nugget Linux on the NeXT!\r\n\0"
	.even
