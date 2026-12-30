; sccio.s: Nugget Linux's firmware for the Mac IIfx's SCC IOP (the 343S1021
; PIC: a 65C02 at 1.96 MHz, 32 KB of RAM, a timer, two DMA channels), for
; the kernel's nugsccio driver (drivers/tty/serial/nugsccio.c). Out of
; bypass the SCC is the IOP's alone: this runs both its ports.
;
;   - Received bytes go by the IOP's own DMA, the SCC's W/REQ asking, into a
;     2 KB ring a port, in two 1 KB halves (the DMA's count is 11 bits): no
;     byte touched by the 6502 or the host's 68030 one at a time.
;   - What's sent comes from a 256-byte ring a port the host fills, the
;     6502 handing the SCC each byte as its transmit buffer empties.
;   - The host is interrupted (INTHST0) when there's news: received bytes
;     at the end of a burst (a quiet millisecond) or each 128 of a long
;     one, a change of DCD, CTS or break, the send ring down to half or
;     empty -- not a character at a time, as in bypass.
;   - The host writes SCC registers through a list in the port's block
;     (reg, value pairs: its baud, bits, DTR, RTS...), the 6502 writing
;     them: in IOP mode only it can reach the SCC.
;
; No 6502 interrupts: the PIC's interrupt flags polled with I set (int_reg
; reads them through the mask), so no edge is ever missed.
;
; ca65 sccio.s && ld65 -C sccio.cfg -o sccio.bin sccio.o: 2 KB at $7800
; (mirrored at $F800, the vectors at its end); the kernel loads it whole.

	.setcpu	"65C02"

; the PIC's registers
TIMLO	= $F010		; write: the latch's low byte; read: the count's (the interrupt acknowledged)
TIMHI	= $F011		; write: the latch's high byte, and the timer started
DMA1	= $F020		; +0 control, +1/+2 the RAM address, +3/+4 the count (11 bits); DMA2 at +8
SCCCTL	= $F030		; bit 0: bypass
TDPLL	= $F032		; bit 0: the timer reloads itself
INTMASK	= $F033
INTREG	= $F034		; read: the flags (through the mask); write 1s: cleared
HOSTREG	= $F035		; write bit 2: the host's interrupt 0
SCCB_C	= $F040		; the SCC: B's control, A's, B's data, A's
SCCA_C	= $F041
SCCB_D	= $F042
SCCA_D	= $F043

I_DMA1	= $02
I_DMA2	= $04
I_HOST	= $10
I_TIM	= $20

TICK	= 1958		; the timer's latch: 1 ms (each count 8 of the PIC's 15.67 MHz)

; shared with the host (it reads and writes them through the IOP's RAM port)
SH	= $0200		; "NS", the version, a count each tick (alive)
BLKA	= $0240		; the ports' blocks: A (the modem port), B (the printer port)
BLKB	= $0280
; a block's fields
RXHEAD	= 0		; 2: where the DMA writes next, in the ring (lo, hi) -- the IOP's
TXHEAD	= 4		; 1: the send ring's end, the host's
TXTAIL	= 5		; 1: what's sent next, the IOP's
RR0V	= 8		; RR0's break, CTS, DCD as last seen -- the IOP's
ERRS	= 9		; receive errors (overrun, framing, parity) -- the IOP's
OPEN	= 13		; the host's: 1, the port in use
NCMD	= 14		; the host's: register pairs at CMD; the IOP zeroes it, done
ISOPEN	= 15		; the IOP's: OPEN as it's set up
NOTE	= 16		; 2: RXHEAD as last told the host -- the IOP's
CMD	= 32		; 16 pairs: register, value

RXRA	= $1000		; the receive rings, 2 KB
RXRB	= $1800
TXRA	= $2000		; the send rings, 256 bytes
TXRB	= $2100

; zero page
ch	= $00		; the port: 0 A, 1 B
blk	= $02		; its block
ctl	= $04		; its SCC control register
dat	= $06		; its SCC data register
ptr	= $08
tmp	= $0A
lastlo	= $0C		; 2: each port's RXHEAD at the last tick
lasthi	= $0E		; 2
flags	= $10		; the PIC's flags, this time round

	.segment "CODE"

reset:	sei
	cld
	ldx	#$FF
	txs
	stz	SCCCTL		; (out of bypass: the SCC the IOP's)
	lda	#9		; (the SCC reset, both ports)
	sta	SCCA_C
	lda	#$C0
	sta	SCCA_C
	ldx	#0
@clr:	stz	SH,x
	stz	SH+$100,x
	inx
	bne	@clr
	lda	#'N'
	sta	SH
	lda	#'S'
	sta	SH+1
	lda	#1
	sta	SH+2
	lda	#$01		; (the timer: every millisecond, by itself)
	sta	TDPLL
	lda	#<TICK
	sta	TIMLO
	lda	#>TICK
	sta	TIMHI
	lda	#I_DMA1 | I_DMA2 | I_HOST | I_TIM
	sta	INTMASK

main:	lda	INTREG
	beq	@send
	sta	flags
	bit	#I_HOST
	beq	@n1
	lda	#I_HOST
	sta	INTREG
	ldy	#0
	jsr	host
	ldy	#1
	jsr	host
@n1:	lda	flags
	bit	#I_DMA1
	beq	@n2
	lda	#I_DMA1
	sta	INTREG
	ldy	#0
	jsr	rx_done
@n2:	lda	flags
	bit	#I_DMA2
	beq	@n3
	lda	#I_DMA2
	sta	INTREG
	ldy	#1
	jsr	rx_done
@n3:	lda	flags
	bit	#I_TIM
	beq	@send
	lda	TIMLO		; (acknowledged)
	inc	SH+3
	ldy	#0
	jsr	tick
	ldy	#1
	jsr	tick
@send:	ldy	#0
	jsr	send
	ldy	#1
	jsr	send
	bra	main

; port y's block and registers in blk, ctl, dat
setch:	sty	ch
	lda	blklo,y
	sta	blk
	lda	#>BLKA
	sta	blk+1
	lda	ctllo,y
	sta	ctl
	lda	datlo,y
	sta	dat
	lda	#$F0
	sta	ctl+1
	sta	dat+1
	rts

; the host's news for port y: registers to write, the port opened or closed
host:	jsr	setch
	ldy	#NCMD
	lda	(blk),y
	beq	@open
	asl	a
	adc	#CMD
	sta	tmp
	ldy	#CMD
@cmd:	lda	(blk),y		; (the register: WR0's pointer)
	sta	(ctl)
	iny
	lda	(blk),y
	sta	(ctl)
	iny
	cpy	tmp
	bne	@cmd
	ldy	#ISOPEN		; (receiving: WR1's DMA request again, a channel
	lda	(blk),y		; reset in the list or not)
	beq	@cdone
	jsr	wr1_dma
@cdone:	lda	#0
	ldy	#NCMD
	sta	(blk),y
@open:	ldy	#OPEN
	lda	(blk),y
	ldy	#ISOPEN
	cmp	(blk),y
	beq	@r
	sta	(blk),y
	cmp	#0
	beq	@close
	lda	#0		; (opened: the ring from its start)
	ldy	#RXHEAD
	sta	(blk),y
	iny
	sta	(blk),y
	ldy	#NOTE
	sta	(blk),y
	iny
	sta	(blk),y
	ldx	ch
	stz	lastlo,x
	stz	lasthi,x
	ldy	ch
	lda	#0
	jsr	rx_half
	jsr	wr1_dma
@r:	rts
@close:	lda	#1		; (closed: no DMA requests, the channel off)
	sta	(ctl)
	lda	#0
	sta	(ctl)
	ldy	ch
	ldx	dmaoff,y
	stz	DMA1,x
	rts

; WR1: W/REQ as a DMA request, on receive (the function first, then on)
wr1_dma:
	lda	#1
	sta	(ctl)
	lda	#$60
	sta	(ctl)
	lda	#1
	sta	(ctl)
	lda	#$E0
	sta	(ctl)
	rts

; port y's DMA into half a of its ring (1 KB)
rx_half:
	ldx	dmaoff,y
	stz	DMA1,x		; (off while it's set)
	asl	a
	asl	a
	clc
	adc	rxhi,y
	sta	DMA1+2,x
	stz	DMA1+1,x
	stz	DMA1+3,x
	lda	#$04		; (1024)
	sta	DMA1+4,x
	lda	dmactl,y
	sta	DMA1,x
	rts

; port y's DMA done with a half: the other, if the port's still open
rx_done:
	jsr	setch
	ldy	#ISOPEN
	lda	(blk),y
	beq	@r
	ldy	ch
	ldx	dmaoff,y
	lda	DMA1+2,x	; (where it stopped: the half after)
	sec
	sbc	rxhi,y
	and	#$04		; (4: half 0's end, so half 1; 8: the ring's, half 0)
	lsr	a
	lsr	a
	jsr	rx_half
@r:	rts

; each millisecond, port y: the receive ring's head published, the host
; told if there's news; the SCC's status and errors looked at
tick:	jsr	setch
	ldy	#ISOPEN
	lda	(blk),y
	bne	@rx
	jmp	@status
@rx:	ldy	ch
	ldx	dmaoff,y
@again:	lda	DMA1+2,x	; (the DMA's address, its two bytes read alike)
	sta	tmp+1
	lda	DMA1+1,x
	sta	tmp
	lda	DMA1+2,x
	cmp	tmp+1
	bne	@again
	sec
	sbc	rxhi,y
	and	#$07		; (the ring's end its start)
	sta	tmp+1
	ldy	#RXHEAD		; (lo, then hi: the host reads hi, lo, hi)
	lda	tmp
	sta	(blk),y
	iny
	lda	tmp+1
	sta	(blk),y
	ldy	#NOTE		; (what the host hasn't been told: head - NOTE)
	lda	tmp
	sec
	sbc	(blk),y
	sta	ptr
	iny
	lda	tmp+1
	sbc	(blk),y
	and	#$07
	sta	ptr+1
	ora	ptr
	beq	@status
	ldx	ch
	lda	tmp
	cmp	lastlo,x
	bne	@grew
	lda	tmp+1
	cmp	lasthi,x
	beq	@tell		; (a quiet millisecond: the burst's over)
@grew:	lda	tmp
	sta	lastlo,x
	lda	tmp+1
	sta	lasthi,x
	lda	ptr+1		; (still coming: told each 128)
	bne	@tell
	lda	ptr
	bpl	@status
@tell:	ldy	#NOTE
	lda	tmp
	sta	(blk),y
	iny
	lda	tmp+1
	sta	(blk),y
	jsr	tell
@status:
	lda	(ctl)		; (RR0: break, CTS, DCD)
	and	#$A8
	ldy	#RR0V
	cmp	(blk),y
	beq	@err
	sta	(blk),y
	jsr	tell
@err:	lda	#1		; (RR1: overrun, framing, parity -- counted, reset)
	sta	(ctl)
	lda	(ctl)
	and	#$70
	beq	@r
	ldy	#ERRS
	lda	(blk),y
	inc	a
	sta	(blk),y
	lda	#$30
	sta	(ctl)
@r:	rts

; the host interrupted
tell:	lda	#$04
	sta	HOSTREG
	rts

; port y: the next byte of its send ring to the SCC, if it has one and the
; SCC's ready; the host told when the ring's down to half, or empty
send:	jsr	setch		; (open or not: the console's)
	ldy	#TXTAIL
	lda	(blk),y
	sta	ptr
	ldy	#TXHEAD
	cmp	(blk),y
	beq	@r
	lda	(ctl)		; (RR0's Tx buffer empty)
	and	#$04
	beq	@r
	ldy	ch
	lda	txhi,y
	sta	ptr+1
	lda	(ptr)
	sta	(dat)
	inc	ptr
	lda	ptr
	ldy	#TXTAIL
	sta	(blk),y
	ldy	#TXHEAD		; (what's left: 0 or 128, the host told)
	lda	(blk),y
	sec
	sbc	ptr
	beq	@tell
	cmp	#128
	bne	@r
@tell:	jsr	tell
@r:	rts

nmi:
irq:	rti

blklo:	.byte	<BLKA, <BLKB
ctllo:	.byte	<SCCA_C, <SCCB_C
datlo:	.byte	<SCCA_D, <SCCB_D
dmaoff:	.byte	0, 8
rxhi:	.byte	>RXRA, >RXRB
txhi:	.byte	>TXRA, >TXRB
dmactl:	.byte	$35, $25	; (enabled, I/O to RAM, from A's data register (3), B's (2))

	.segment "VECTORS"
	.word	nmi, reset, irq
