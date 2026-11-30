/*
 * The ProFile (or a Widget, or an ESProFile) on the Lisa's built-in
 * parallel port, for the loaders: reading a block, the way the boot ROM
 * does it (rev H, $FE1F70).
 *
 * The port is VIA 2 ($FCD901, registers 8 apart). Port A is the data bus;
 * port B: PB0 the cable (1: no drive), PB1 BSY (0: the drive is busy, or
 * presenting a handshake byte), PB2 the bus enable, PB3 the direction (0:
 * we drive the bus), PB4 CMD (0: asserted). CA2 is set to pulse on every
 * access to port A through ORA, which strobes the drive on to the next
 * byte; ORA_NH (no handshake) reads and writes without the strobe.
 *
 * A block (read): wait until the drive isn't busy, then
 *   - assert CMD; the drive drops BSY and puts $01 on the bus; read it,
 *     answer $55, release CMD; the drive raises BSY when it's ready;
 *   - the command, 6 bytes: 0 (read), the block number (3 bytes), the
 *     retry count and the spare threshold;
 *   - the same handshake, with $02; the drive reads the block meanwhile;
 *   - 4 status bytes, the block's 20 tag bytes, then its 512 data bytes.
 * A write is the command 1, then a $03 handshake, the 20 + 512 bytes, a
 * $06 handshake (the drive writes), and the 4 status bytes.
 */
#ifndef LISA_PF_H
#define LISA_PF_H

/* (the VIA's address in a register: d16(An) is 2 bytes shorter an access
 * than an absolute address, which matters in a 512-byte boot block) */
static inline volatile u8 *pf_via(void)
{
	volatile u8 *v;

	__asm__("" : "=a"(v) : "0"(0xFCD901));
	return v;
}
#define PF_VIA(n)	(pv[(n) * 8])
#define PF_ORB		0
#define PF_ORA		1
#define PF_DDRB		2
#define PF_DDRA		3
#define PF_PCR		12
#define PF_ORA_NH	15
#define PF_KVIA(n)	(((volatile u8 *)0xFCDD81)[(n) * 2])

#define PF_OCD		0x01
#define PF_BSY		0x02
#define PF_DEN		0x04
#define PF_RRW		0x08
#define PF_CMD		0x10

static void pf_init(void)
{
	volatile u8 *pv = pf_via();

	PF_KVIA(0) |= 0xa0;		/* (as the ROM sets the keyboard VIA's PB5, PB7) */
	PF_KVIA(2) |= 0xa0;
	PF_VIA(PF_PCR) = (PF_VIA(PF_PCR) & 0x7b) | 0x6b;	/* CA2: pulse */
	PF_VIA(PF_DDRA) = 0;
	PF_VIA(PF_ORB) = (PF_VIA(PF_ORB) | PF_RRW | PF_CMD) & ~PF_DEN;
	PF_VIA(PF_DDRB) = (PF_VIA(PF_DDRB) & 0xfc) | PF_DEN | PF_RRW | PF_CMD;
}

/* BSY to read 'want' (0 or PF_BSY); -1 if it doesn't within n tries */
static int pf_bsy(u8 want, u32 n)
{
	volatile u8 *pv = pf_via();

	while ((PF_VIA(PF_ORB) & PF_BSY) != want)
		if (!--n)
			return -1;
	return 0;
}

/* the handshake that starts each phase, the drive saying 'want' */
static int pf_handshake(u8 want)
{
	volatile u8 *pv = pf_via();
	int err = -1;
	u8 got;

	PF_VIA(PF_ORB) &= ~PF_CMD;
	PF_VIA(PF_DDRA) = 0;
	if (!pf_bsy(0, 0x10000)) {
		got = PF_VIA(PF_ORA_NH);
		PF_VIA(PF_ORB) &= ~(PF_RRW | PF_CMD);
		PF_VIA(PF_DDRA) = 0xff;
		PF_VIA(PF_ORA_NH) = got == want ? 0x55 : 0;
		PF_VIA(PF_ORB) |= PF_CMD;
		err = got != want ? -2 : pf_bsy(PF_BSY, 0x200000) ? -3 : 0;
	}
	PF_VIA(PF_DDRA) = 0;
	PF_VIA(PF_ORB) |= PF_RRW | PF_CMD;
	return err;
}

/* block 'block' to data (512 bytes) and, unless 0, tags (20); 0 if it worked */
static int pf_read(u32 block, u8 *tags, u8 *data)
{
	volatile u8 *pv = pf_via();
	u8 st[4], t;
	int i;

	if (pf_bsy(PF_BSY, 0x200000))
		return -4;
	if (pf_handshake(1))
		return -5;
	PF_VIA(PF_ORB) &= ~PF_RRW;
	PF_VIA(PF_DDRA) = 0xff;
	PF_VIA(PF_ORA) = 0;			/* read */
	PF_VIA(PF_ORA) = block >> 16;
	PF_VIA(PF_ORA) = block >> 8;
	PF_VIA(PF_ORA) = block;
	PF_VIA(PF_ORA) = 10;			/* retries */
	PF_VIA(PF_ORA) = 3;			/* spare threshold */
	PF_VIA(PF_DDRA) = 0;
	PF_VIA(PF_ORB) |= PF_RRW;
	if (pf_handshake(2))
		return -6;
	for (i = 0; i < 4; i++)
		st[i] = PF_VIA(PF_ORA);
	for (i = 0; i < 20; i++) {
		t = PF_VIA(PF_ORA);
		if (tags)
			tags[i] = t;
	}
	for (i = 0; i < 512; i++)
		data[i] = PF_VIA(PF_ORA);
	/* (the ROM's test: errors the retries didn't fix) */
	if ((st[0] & 0xc1) || (st[1] & 0x40) || (st[2] & 0xc0))
		return -7;
	return 0;
}

#endif
