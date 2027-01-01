// SPDX-License-Identifier: GPL-2.0
/*
 * Keeping exec for its disk drivers (stage2.c's part, included by it).
 *
 * If a disk that a ROM's driver runs has a partition of ours, that driver
 * is opened, exec's free memory taken with its own AllocMem (so it knows
 * what isn't its any more: Linux gets that, and exec goes on with what it
 * has), and Linux started through the gate (gate.S), which freezes exec and
 * can wake it. With no such partition, or a500.norom, Linux takes everything.
 */
#define OUR_TYPE	0x4E554700	/* "NUG\0" */
#define ROMBUF		0x4000
#define LEAVE		0x3000		/* memory left free for the drivers */

_Static_assert(offsetof(struct a500_gate, off) == G_OFF && offsetof(struct a500_gate, actual) == G_ACTUAL &&
	       offsetof(struct a500_gate, exec_ints) == G_EXECINTS && offsetof(struct a500_gate, crb_b) == G_CRBB &&
	       offsetof(struct a500_gate, linux_start) == G_START &&
	       offsetof(struct a500_gate, vec_linux) == G_VECLINUX, "asm/a500.h's G_...");

extern char gate_code[], gate_task[], gate_enter[], gate_end[];

/* a ROM's function: base, where in its table, and its registers */
static u32 rom(u8 *base, int lvo, u32 d0, u32 d1, void *a0, void *a1)
{
	register u32 r0 __asm__("d0") = d0;
	register u32 r1 __asm__("d1") = d1;
	register void *ra0 __asm__("a0") = a0;
	register void *ra1 __asm__("a1") = a1;
	register u8 *b __asm__("a2") = base;
	register u8 *fn __asm__("a3") = base + lvo;

	__asm__ volatile ("move.l %%a6,-(%%sp)\n\tmove.l %%a2,%%a6\n\tjsr (%%a3)\n\tmove.l (%%sp)+,%%a6"
			  : "+d" (r0), "+d" (r1), "+a" (ra0), "+a" (ra1) : "a" (b), "a" (fn) : "memory", "cc");
	return r0;
}
#define AllocMem(n, t)	((u8 *)rom(EXEC, -198, n, t, NULL, NULL))
#define FreeMem(p, n)	rom(EXEC, -210, n, 0, NULL, p)
#define MEMF_PUBLIC	1
#define MEMF_CLEAR	0x10000
#define MEMF_LARGEST	0x20000

static int same(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return !*a && !*b;
}

static u8 *named(int list, const char *name)	/* (in one of exec's lists) */
{
	u8 *n;

	for (n = *(u8 **)(EXEC + list); *(u8 **)n; n = *(u8 **)n)
		if (*(char **)(n + 10) && same(*(char **)(n + 10), name))
			return n;
	return NULL;
}

static struct a500_gate *gate;

static int rom_read(struct ioreq *io, u32 block)
{
	io->cmd = 2;
	io->flags = 0;
	io->length = 512;
	io->data = (void *)gate->buf;
	io->offset = block << 9;
	return DoIO(io) || io->actual != 512;
}

/* our partition on the disk io's open to: in gate->start and blocks */
static int our_part(struct ioreq *io)
{
	u32 *b = (u32 *)gate->buf, k, next;
	int i;

	for (i = 0; i < 16; i++)
		if (!rom_read(io, i) && b[0] == 0x5244534B)	/* "RDSK" */
			break;
	if (i == 16)
		return 0;
	next = b[7];
	for (i = 0; i < 32 && next != 0xffffffff; i++) {
		if (rom_read(io, next) || b[0] != 0x50415254)	/* "PART" */
			return 0;
		next = b[4];
		if (b[32 + 16] == OUR_TYPE) {	/* (its environment vector, from long 32) */
			u32 cyl = b[32 + 3] * b[32 + 5], lo = b[32 + 9], hi = b[32 + 10];

			if (b[32 + 1] != 128 || hi < lo || !cyl)
				continue;	/* (blocks of 512 only) */
			/* (a 32-bit byte offset is all CMD_READ has: 4 GB) */
			if (cyl > 0x7fffff / (hi + 1))
				continue;
			gate->start = lo * cyl;
			gate->blocks = (hi + 1 - lo) * cyl;
			for (k = 0; k < 9 && k < (b[9] >> 24); k++)
				gate->name[24 + k] = ((u8 *)b)[37 + k];
			return 1;
		}
	}
	return 0;
}

/* dn: a DeviceNode (AmigaDOS's for a partition, or a ROM's): is our
 * partition on its disk? */
static int try_disk(u8 *dn)
{
	static u32 seen[8];
	static int nseen;
	u32 st = *(u32 *)(dn + 28), unit, type = MEMF_PUBLIC;
	u8 *f = (u8 *)(st << 2), *name, *env;
	struct ioreq *io = (struct ioreq *)gate->io;
	char *p = gate->name;
	int i, n;

	if (st < 64 || st > 0x3fffffff || !rom(EXEC, -534, 0, 0, NULL, f))	/* TypeOfMem */
		return 0;
	unit = *(u32 *)f;
	name = (u8 *)(*(u32 *)(f + 4) << 2);
	env = (u8 *)(*(u32 *)(f + 8) << 2);
	if (!name || !env)
		return 0;
	for (n = 0; n < name[0] && name[1 + n]; n++)
		if (n > 21 || name[1 + n] < ' ' || name[1 + n] > '~')
			return 0;
	if (!n)
		return 0;
	for (i = 0; i < n; i++)
		p[i] = name[1 + i];
	p[n] = 0;
	if (same(p, "trackdisk.device"))
		return 0;
	for (i = 0; i < nseen; i++)	/* (another partition of a disk looked at) */
		if (seen[i] == ((u32)name ^ unit << 24) || nseen == 8)
			return 0;
	seen[nseen++] = (u32)name ^ unit << 24;
	if (*(u32 *)env >= 12 && *(u32 *)env < 64)
		type = *(u32 *)(env + 48) & 7;		/* de_BufMemType */
	if (!gate->buf)
		gate->buf = (u32)AllocMem(ROMBUF, type);
	if (!gate->buf)
		gate->buf = (u32)AllocMem(ROMBUF, MEMF_PUBLIC);
	if (!gate->buf || (signed char)rom(EXEC, -444, unit, 0, p, io))	/* OpenDevice */
		return 0;
	if (our_part(io)) {
		p[n++] = ' ';			/* "scsi.device 0, DH1" */
		if (unit >= 10)
			p[n++] = '0' + unit / 10 % 10;
		p[n++] = '0' + unit % 10;
		p[n++] = ',';
		p[n++] = ' ';
		for (i = 0; i < 9; i++)
			p[n + i] = gate->name[24 + i];
		p[n + 9] = 0;
		return 1;
	}
	rom(EXEC, -450, 0, 0, NULL, io);	/* CloseDevice */
	return 0;
}

static int find_disk(void)
{
	u8 *l = named(378, "expansion.library"), *n;
	u32 b;

	if (l)			/* (what the ROMs offer to start from: from a floppy) */
		for (n = *(u8 **)(l + 74); *(u8 **)n; n = *(u8 **)n)
			if (*(u8 **)(n + 16) && try_disk(*(u8 **)(n + 16)))
				return 1;
	l = named(378, "dos.library");
	if (!l)
		return 0;
	l = *(u8 **)(l + 34);			/* (RootNode, DosInfo, DevInfo) */
	l = l ? (u8 *)(*(u32 *)(l + 24) << 2) : NULL;
	for (b = l ? *(u32 *)(l + 4) : 0; b; b = *(u32 *)(b << 2))
		if (*(u32 *)((b << 2) + 4) == 0 && try_disk((u8 *)(b << 2)))
			return 1;
	return 0;
}

/* a task of exec's that has nothing to do with disks of ours: never run
 * again (trackdisk's would step Linux's floppy drives; input's draw) */
static void retire(const char *name)
{
	u8 *t;

	rom(EXEC, -120, 0, 0, NULL, NULL);	/* Disable */
	while ((t = named(420, name)) || (t = named(406, name))) {
		*(u8 **)(*(u8 **)(t + 4)) = *(u8 **)t;
		*(u8 **)(*(u8 **)t + 4) = *(u8 **)(t + 4);
		t[15] = 6;			/* (TS_REMOVED: a signal leaves it be) */
	}
	rom(EXEC, -126, 0, 0, NULL, NULL);
}

/* ...and the vertical blank's servers that have none either: graphics.library's
 * (nameless in 1.3, but its data is the library) sets CIA-B's line count to the
 * beam, by which Linux's clock measures how long exec had the machine, and
 * gameport.device's watches the mouse */
static void drop_servers(void)
{
	u8 *gfx = named(378, "graphics.library"), *n, *next;

	rom(EXEC, -120, 0, 0, NULL, NULL);	/* Disable */
	for (n = **(u8 ***)(EXEC + 84 + 12 * 5); n && (next = *(u8 **)n); n = next)
		if ((gfx && *(u8 **)(n + 14) == gfx) ||
		    (*(char **)(n + 10) && (same(*(char **)(n + 10), "graphics.library") ||
					    same(*(char **)(n + 10), "gameport.device")))) {
			*(u8 **)(*(u8 **)(n + 4)) = next;
			*(u8 **)(next + 4) = *(u8 **)(n + 4);
		}
	rom(EXEC, -126, 0, 0, NULL, NULL);
}

static int nbank;

static void bank(u32 from, u32 to)
{
	from = (from + 4095) & ~4095u;
	to &= ~4095u;
	if (from < to && nbank < A500_NBANKS) {
		boot.bank[nbank].start = from;
		boot.bank[nbank++].end = to;
	}
}

/* our partition found: the gate ready, the memory taken; else 0, and
 * nothing's changed */
static int keep_exec(void)
{
	u32 code = gate_end - gate_code, size = sizeof(*gate) + 64 + 36 + code, n;
	u8 *port, *spare, *p, *c;
	signed char sig;
	int i;

	gate = (struct a500_gate *)AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);
	if (!gate)
		return 0;
	sig = rom(EXEC, -330, 0xffffffff, 0, NULL, NULL);	/* AllocSignal */
	gate->ciaa = (u32)named(336, "ciaa.resource");
	gate->ciab = (u32)named(336, "ciab.resource");
	if (sig < 0 || !gate->ciaa || !gate->ciab)
		return 0;
	gate->io = (u32)(gate + 1);
	port = (u8 *)gate->io + 64;
	c = port + 36;
	port[8] = 4;				/* NT_MSGPORT */
	port[15] = sig;
	*(u32 *)(port + 16) = rom(EXEC, -294, 0, 0, NULL, NULL);	/* FindTask(0) */
	*(u8 **)(port + 20) = port + 24;	/* (an empty list) */
	*(u8 **)(port + 28) = port + 20;
	*(u8 **)(gate->io + 14) = port;
	*(u16 *)(gate->io + 18) = 56;
	if (!find_disk()) {
		if (gate->buf)
			FreeMem((void *)gate->buf, ROMBUF);
		FreeMem(gate, size);
		return 0;
	}
	gate->bufsize = ROMBUF;
	memcpy(c, gate_code, code);
	*(u32 *)c = (u32)gate;
	gate->enter = (u32)c + (gate_enter - gate_code);
	retire("trackdisk.device");
	retire("input.device");
	drop_servers();

	bank(A500_CHIP_BASE, A500_CHIP_BASE + A500_CHIP_KEEP);
	bank(STAGE2_ADDR, S2_MEM_END);
	bank(KERNEL_ADDR, boot.fast_end);
	spare = AllocMem(LEAVE, MEMF_PUBLIC);
	for (i = 0; i < 64; i++) {
		n = rom(EXEC, -216, 0, MEMF_LARGEST, NULL, NULL);	/* AvailMem */
		if (n < 0x3000)
			break;
		p = AllocMem(n, 0);
		if (!p)
			break;
		bank((u32)p, (u32)p + n);
	}
	if (spare)
		FreeMem(spare, LEAVE);
	boot.gate = gate;
	return 1;
}

/* exec frozen, Linux started: gate.S, as this task */
static void __attribute__((noreturn)) through_gate(void (*start)(void))
{
	u32 to = gate->enter - (gate_enter - gate_task);

	gate->linux_start = (u32)start;
	__asm__ volatile ("move.l %0,%%a5\n\tjmp (%1)" : : "d" (gate), "a" (to) : "memory");
	__builtin_unreachable();
}
