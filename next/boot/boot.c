/*
 * boot.c: Nugget Linux's booter for the NeXT (next/boot) -- the boot
 * program the ROM loads from the disk (next/mkdisk.py) at 0x05800000. It
 * reads the kernel from the disk itself (its place and size in the header,
 * start.S), into RAM at its link address (the kernel's virtual 0 is RAM's
 * first byte), clears its bss, writes the bootinfo after it (head.S finds
 * it at _end) and jumps in.
 *
 * Why it reads the kernel, not the ROM: the ROM reads 8 KB a command,
 * waiting a 10 ms tick after each of its four steps -- about 170 KB/s,
 * half a minute for a 4 MB kernel. Here: 32 KB a command, the SCSI chip
 * (an NCR 53C90, "ESP") watched as it goes, its data through the NeXT's
 * DMA straight into place -- the ROM's own way (watched in Previous:
 * NUGGET_IOLOG) without the waits.
 *
 * RAM and the screen: from the ROM's globals ("mg", at VBR + 4, as
 * NetBSD/next68k's boot finds them): a size code for each of the 4 SIMM
 * banks at mg+0 (the low 2 bits: 0 empty, 1 large, 2 medium, 3 small), the
 * machine at mg+936 (1 the NeXTstation, 3 the Color, 4 and 5 the Turbos, 0
 * and 2 Cubes, 8 the Cube Turbo). Banks are a large one's size apart; the
 * ROM keeps RAM's last 8 KB.
 *
 * Messages on serial port A (the SCC's channel A).
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

extern u32 k_sector, k_size, k_text, k_end;
void enter_kernel(void *entry);
void cache_flush(void);
void cache_inval(void);

#define RAM		0x04000000UL
#define SCSI_TARGET	0		/* (the BlueSCSI's ID: as the ROM booted) */
#define CHUNK		16		/* sectors a command: 8 KB, as the ROM reads */

/* ---- serial port A ---- */

#define SCC_ACTL	(*(volatile u8 *)0x02018001)
#define SCC_ADATA	(*(volatile u8 *)0x02018003)

/* (a while for the last to go, then not: a port nothing's set going --
 * no cable, the ROM's console the screen -- is never ready again, and
 * waiting for it, the first real NeXT waited for ever) */
static int scc_dead;

static void putc_(int c)
{
	int n = 20000;

	if (scc_dead)
		return;
	while (!(SCC_ACTL & 4))
		if (!--n) {
			scc_dead = 1;
			return;
		}
	SCC_ADATA = c;
}

static void puts_(const char *s)
{
	while (*s) {
		if (*s == '\n')
			putc_('\r');
		putc_(*s++);
	}
}

static void puthex(u32 v)
{
	int i;

	for (i = 28; i >= 0; i -= 4)
		putc_("0123456789abcdef"[(v >> i) & 15]);
}

/* ---- the screen: where it's got to, for a machine with no serial cable ----
 * Bands across the top: purple, the booter's running; green, growing, the
 * kernel read; red, an error -- its width the error's number (1 to 4) in
 * quarters of the screen. */

static int color = 1;

static void band(int y0, int y1, int w, u16 c)
{
	int x, y;

	if (color) {
		for (y = y0; y < y1; y++)
			for (x = 0; x < w; x++)
				((volatile u16 *)0x2C000000)[y * 1152 + x] = c;
	} else {			/* (the gray screen: 4 pixels a byte, 3 black) */
		for (y = y0; y < y1; y++)
			for (x = 0; x < w / 4; x++)
				((volatile u8 *)0x0B000000)[y * 288 + x] = 0xFF;
	}
}

#define B_PURPLE	0x72DF
#define B_GREEN		0x0F0F
#define B_RED		0xF00F

/* ---- the disk: the ESP and its DMA channel ---- */

#define ESP		((volatile u8 *)0x02114000)
#define   E_TCL		0		/* the transfer count, low */
#define   E_TCH		1
#define   E_FIFO	2
#define   E_CMD		3
#define   E_STAT	4		/* (written: the target's ID) */
#define   E_INTR	5		/* (read: clears the interrupt) */
#define ESP_DMACTL	(*(volatile u8 *)0x02114020)	/* the NeXT's: 0xb8 a DMA read,
							 * 0xbc flushing, 0xa0 done */
#define DMA_CSR		(*(volatile u32 *)0x02000010)
#define DMA_INIT	(*(volatile u32 *)0x02004210)	/* next, and the buffers reset */
#define DMA_LIMIT	(*(volatile u32 *)0x02004014)
#define DMA_START	(*(volatile u32 *)0x02004018)	/* (the chained buffer: what's */
#define DMA_STOP	(*(volatile u32 *)0x0200401c)	/*  past the limit) */

static u8 spill[64] __attribute__((aligned(16)));

/* (what the hardware said when a read failed: shown on the screen) */
static u32 diag[8];
static int have_diag;

#define DMA_NEXT	(*(volatile u32 *)0x02004010)
#define DMA_LIMIT_R	(*(volatile u32 *)0x02004014)

/*
 * The rows shown when a read fails (the first read's, as it went):
 *   0: the step it failed at, and (<< 8) how many interrupts the data
 *      took; 1, 2: the selection's interrupt and status; 3-7: the data's
 *      first interrupt -- its cause, the status then, the count left,
 *      the DMA's next address and its CSR
 */
static int first_read = 1;
static u32 reads_ok;

static void note(int step)
{
	if (have_diag)
		return;
	have_diag = 1;
	diag[0] = (diag[0] & 0xff00) | step | reads_ok << 16;	/* (the reads that went well) */
}

static u8 esp_st;			/* (the status as the last interrupt came) */

/* the ESP's interrupt, watched without touching it -- through the NeXT's
 * interrupt status register (its SCSI bit): read while its DMA's going,
 * the chip upset it (on the first real NeXT, a transfer stopped 4 KB in,
 * wherever the data went; the ROM doesn't look at the chip for 10 ms) */
#define INTSTAT		(*(volatile u32 *)0x02007000)
#define I_SCSI		0x00001000

static int esp_wait(void);

static int esp_wait_dma(void)
{
	u32 n = 4000000;

	while (!(INTSTAT & I_SCSI))
		if (!--n)
			return -1;
	return esp_wait();	/* (the chip's own, now the DMA's done: on the
				 * real NeXT the DMA finished first) */
}

/* the ESP's next interrupt: its cause, -1 if none comes */
static int esp_wait(void)
{
	u32 n = 4000000;

	while (!((esp_st = ESP[E_STAT]) & 0x80))
		if (!--n)
			return -1;
	return ESP[E_INTR];
}

/* the ESP as the ROM sets it at power-on (seen in Previous: NUGGET_IOLOG)
 * -- reset through the NeXT's control register, then: its own ID 7, no
 * parity (config 0x17), the clock's factor 4, a selection's timeout 0x99,
 * no synchronous transfers. (Not as the ROM left it: on the first real
 * NeXT, a selection after the ROM's own was never answered.) */
static void esp_init(void)
{
	volatile int d;

	ESP_DMACTL = 0xa2;			/* the chip reset */
	for (d = 0; d < 1000; d++)
		;
	ESP_DMACTL = 0xa0;
	for (d = 0; d < 1000; d++)
		;
	/* config: ID 7, parity not checked (the ROM's 0x17 checks it: on the
	 * first real NeXT, with a BlueSCSI, a parity error 4 KB into the data,
	 * the chip then asking for the message out, the transfer stopped) */
	ESP[8] = 0x07;
	ESP[9] = 4;				/* the clock's factor */
	ESP[E_INTR] = 0x99;			/* (written: the selection's timeout) */
	ESP[7] = 0;				/* (written: the synchronous offset) */
	ESP[6] = 5;				/* (written: the synchronous period) */
	ESP[E_CMD] = 0x01;
	if (ESP[E_STAT] & 0x80)
		(void)ESP[E_INTR];
}

/*
 * nsec sectors (16 at most) from lba into dst: 0, or < 0. Exactly as the
 * ROM reads: READ(6), into the ROM's own buffer (0x05ffa140, its spill
 * after it at 0x05ffc190), then copied -- on the first real NeXT, into
 * the kernel's place straight, the DMA stopped 4 KB in (just past an 8 KB
 * boundary), the disk waited, then let go of the bus.
 */
#define BOUNCE		0x05ffa140UL
#define BSPILL		0x05ffc190UL
void cache_inval(void);

static int scsi_read(u32 lba, unsigned int nsec, void *dst)
{
	const u8 cdb[6] = { 0x08, (lba >> 16) & 0x1f, lba >> 8, lba, nsec, 0 };
	u32 n = nsec * 512;
	int i, st, st2;

	if (ESP[E_STAT] & 0x80)			/* (one the ROM left: taken) */
		(void)ESP[E_INTR];
	ESP[E_CMD] = 0x01;			/* the FIFO emptied */
	ESP[E_STAT] = SCSI_TARGET;
	ESP[E_FIFO] = 0x80;			/* IDENTIFY, then the command */
	for (i = 0; i < 6; i++)
		ESP[E_FIFO] = cdb[i];
	ESP[E_CMD] = 0x42;			/* select it, with ATN */
	st = esp_wait();
	if (first_read) {
		diag[1] = st;
		diag[2] = esp_st;
	}
	if (st < 0 || !(st & 0x10)) {		/* (bus service: it's ours) */
		if (!have_diag) {		/* (this one's selection, not the first's) */
			diag[1] = st;
			diag[2] = esp_st;
		}
		note(1);
		return -1;
	}
	ESP[E_CMD] = 0x01;
	DMA_CSR = 0x00140000;			/* reset; device to memory */
	DMA_INIT = BOUNCE;
	DMA_LIMIT = BOUNCE + n;
	DMA_START = BSPILL;
	DMA_STOP = BSPILL + 32;
	DMA_CSR = 0x00070000;			/* on (one buffer), device to memory */
	ESP[E_TCL] = n;
	ESP[E_TCH] = n >> 8;
	ESP[E_CMD] = 0x00;
	ESP[E_CMD] = 0x90;			/* the data, through DMA */
	ESP_DMACTL = 0xb8;
	/*
	 * The data, the ROM's way: in DMA mode (0xb8) the chip's registers
	 * can't be read (the first real NeXT read 0s, and its DMA stopped when
	 * we tried) -- so the DMA's own "complete" waited for, untouched; its
	 * buffer flushed; PIO mode (0xa0); then the chip's interrupt.
	 */
	{
		u32 w = 8000000;

		while (!(DMA_CSR & 0x08000000) && !(INTSTAT & I_SCSI))
			if (!--w)
				break;
	}
	if (first_read) {
		diag[6] = DMA_NEXT;
		diag[7] = DMA_CSR;
	}
	for (i = 0; i < 4; i++) {		/* (what's in the DMA's buffer: out) */
		ESP_DMACTL = 0xbc;
		ESP_DMACTL = 0xb8;
	}
	ESP_DMACTL = 0xa0;
	st = esp_wait();
	if (first_read) {
		diag[3] = st;
		diag[4] = esp_st;
		diag[5] = ESP[E_TCL] | ESP[E_TCH] << 8;
	}
	DMA_CSR = 0x00100000;
	if (st < 0) {
		note(2);
		return -2;
	}
	ESP[E_CMD] = 0x01;
	ESP[E_CMD] = 0x11;			/* its status and message */
	if ((i = esp_wait()) < 0) {
		note(3);
		return -3;
	}
	st = ESP[E_FIFO];
	(void)ESP[E_FIFO];
	ESP[E_CMD] = 0x12;			/* the message taken */
	for (i = 0; i < 4; i++)			/* till it lets go of the bus */
		if ((st2 = esp_wait()) < 0 || (st2 & 0x20))
			break;
	cache_inval();
	{
		const u32 *f = (const u32 *)BOUNCE;
		u32 *t = dst;

		for (i = 0; i < (int)(n / 4); i++)
			t[i] = f[i];
	}
	if (st & 0x1e) {
		note(4);
		return -4;
	}
	return 0;
}

/* (the diagnostics: the first attempt's alone -- a retry's would write
 * over them, the bus muddled by then) */
static int scsi_read1(u32 lba, unsigned int nsec, void *dst)
{
	int r = scsi_read(lba, nsec, dst);

	first_read = 0;
	if (r < 0)
		have_diag = 1;
	return r;
}

/* ---- RAM, the machine ---- */

static u32 mem[4][2];
static int nmem;
static u32 flags;			/* BI_NEXT_FLAGS */

static void rominfo(const u8 *mg)
{
	static const u32 sz_std[3] = { 0x01000000, 0x00400000, 0x00100000 };
	static const u32 sz_color[3] = { 0x00800000, 0x00200000, 0x00080000 };
	static const u32 sz_turbo[3] = { 0x02000000, 0x00800000, 0x00200000 };
	int mach = mg[936], b;
	const u32 *sz = sz_std;

	if (mach == 3 || mach == 5)
		flags |= 1;			/* NEXT_F_COLOR */
	if (mach == 4 || mach == 5 || mach == 8)
		flags |= 2;			/* NEXT_F_TURBO */
	if (mach == 3)
		sz = sz_color;
	if (flags & 2)
		sz = sz_turbo;
	for (b = 0; b < 4; b++) {
		int code = mg[b] & 3;
		u32 start = RAM + b * sz[0], size;

		if (!code)
			continue;
		size = sz[code - 1];
		if (nmem && mem[nmem - 1][0] + mem[nmem - 1][1] == start)
			mem[nmem - 1][1] += size;
		else {
			mem[nmem][0] = start;
			mem[nmem++][1] = size;
		}
	}
	if (!nmem) {				/* (it said nothing: the Color's) */
		mem[0][0] = RAM;
		mem[0][1] = 0x02000000;
		nmem = 1;
		flags = 1;
	}
	mem[nmem - 1][1] -= 0x2000;		/* (the ROM's last 8 KB) */
	puts_("ROM: SIMMs ");
	puthex(*(const u32 *)mg);
	puts_(", machine ");
	puthex(mach);
	puts_(", RAM ");
	puthex(mem[0][1]);
	puts_("\n");
}

/* ---- the bootinfo ---- */

static u32 *bi_rec(u32 *p, u16 tag, const void *data, unsigned int len)
{
	unsigned int size = (4 + len + 3) & ~3;
	u8 *d = (u8 *)(p + 1);
	unsigned int i;

	*p = (u32)tag << 16 | size;
	for (i = 0; i < size - 4; i++)
		d[i] = i < len ? ((const u8 *)data)[i] : 0;
	return (u32 *)((u8 *)p + size);
}

static unsigned int slen(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

void boot(const u8 *mg)
{
	/* the kernel's command line: serial port A a console too if it works
	 * (else each character waits there till it gives up: the first real
	 * NeXT's boot crawled), the gray screen's text black (Linux's 4 grays
	 * the other way round from the NeXT's) */
	static char cl[160];
	const char *parts[4];
	int np = 0, k;
	u8 *dst = (u8 *)(RAM + k_text);
	u32 nsec = (k_size + 511) / 512, done, v;
	u32 *bi;
	int i, r;

	color = mg[936] == 3 || mg[936] == 5;	/* (the screen first: on it, we're running) */
	band(0, 16, 1120, B_PURPLE);
	puts_("\nNugget Linux booter\n");
	rominfo(mg);
	puts_("Reading the kernel");
	esp_init();
	cache_flush();
	for (done = 0; done < nsec; done += CHUNK) {
		unsigned int n = nsec - done < CHUNK ? nsec - done : CHUNK;

		r = scsi_read1(k_sector + done, n, dst + done * 512);
		for (i = 0; i < 2 && r < 0; i++)
			r = scsi_read(k_sector + done, n, dst + done * 512);
		if (r >= 0)
			reads_ok++;
		if (r < 0) {
			int k, b;

			band(48, 80, 280 * -r, B_RED);
			/* what the hardware said: a row a number, 32 bits, the
			 * highest at the left -- a white box a 1, a black one a 0 */
			for (k = 0; k < 8; k++)
				for (b = 0; b < 32; b++)
					if (color) {
						int x, y;

						for (y = 96 + k * 24; y < 96 + k * 24 + 16; y++)
							for (x = b * 32 + 4; x < b * 32 + 28; x++)
								((volatile u16 *)0x2C000000)[y * 1152 + x] =
									diag[k] >> (31 - b) & 1 ? 0xFFFF : 0x000F;
					}
			puts_("\nThe disk couldn't be read: ");
			puthex(r);
			puts_("\n");
			for (;;)
				;
		}
		if (!(done & (CHUNK * 16 - 1)))
			putc_('.');
		band(16, 48, 1120 * (done + n) / nsec, B_GREEN);
	}
	cache_inval();
	for (v = RAM + k_text + k_size; v < RAM + k_end; v += 4)	/* the bss */
		*(u32 *)v = 0;

	bi = (u32 *)(RAM + k_end);
	v = 15;					/* MACH_NEXT */
	bi = bi_rec(bi, 1, &v, 4);
	v = 4;					/* the 68040's CPU, FPU, MMU */
	bi = bi_rec(bi, 2, &v, 4);
	bi = bi_rec(bi, 3, &v, 4);
	bi = bi_rec(bi, 4, &v, 4);
	for (i = 0; i < nmem; i++)
		bi = bi_rec(bi, 5, mem[i], 8);	/* BI_MEMCHUNK */
	bi = bi_rec(bi, 0x8000, &flags, 4);	/* BI_NEXT_FLAGS */
	if (!scc_dead)
		parts[np++] = "console=ttyS0,9600 earlyprintk ";
	parts[np++] = "console=tty0 print-fatal-signals=1";
	if (!(flags & 1))
		parts[np++] = " vt.color=0x0f";
	for (i = 0, k = 0; i < np; i++) {
		const char *p = parts[i];

		while (*p && k < (int)sizeof(cl) - 1)
			cl[k++] = *p++;
	}
	cl[k] = 0;
	bi = bi_rec(bi, 7, cl, k + 1);
	*bi = 0;				/* BI_LAST */
	puts_("\nStarting Linux.\n");
	band(80, 96, 1120, 0xFFFF);		/* (white: into the kernel) */
	enter_kernel((void *)(RAM + k_text));
}
