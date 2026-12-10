/*-----------------------------------------------------------------------------
 *
 *  Copyright (C) 2026 the Nugget Linux port
 *
 *  This program is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License
 *  as published by the Free Software Foundation; either version 2
 *  of the License, or (at your option) any later version.
 *
 * DESCRIPTION:
 *      DOOM on the bare Mac Plus: no Linux under it, this in its place.
 *      Stage 2 unpacks the image at 0x1000 and jumps to bare0.S's _start;
 *      here the machine's set up (the vectors, the VIA's timer at 35 Hz,
 *      the keyboard, the modem port) and DOOM's main called. What DOOM asked
 *      Linux and its C library for, it's answered here, as they did:
 *        open, mmap: its files, in the image (barefiles.S), mapped in place;
 *          /dev/fb0, the screen; /dev/input/event0, the keyboard's events
 *          (the kernel's driver's, as evdev gave them); the rest, nothing
 *        printf, fprintf: out the modem port (9600 baud, polled)
 *        mmap (anonymous): the memory after the image
 *        reboot, exit: a restart, through the ROM
 *      and the few C library functions it uses.
 *
 *-----------------------------------------------------------------------------*/

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <linux/fb.h>
#include <linux/input.h>


/* ---- the hardware ---- */

#define REG8(a)		(*(volatile uint8_t *)(a))
#define VIA_REG(n)	REG8(0xEFE1FE + ((n) << 9))
#define VIA_ORB		VIA_REG(0)
#define VIA_DDRB	VIA_REG(2)
#define VIA_T1CL	VIA_REG(4)
#define VIA_T1CH	VIA_REG(5)
#define VIA_T1LL	VIA_REG(6)
#define VIA_T1LH	VIA_REG(7)
#define VIA_T2CL	VIA_REG(8)
#define VIA_T2CH	VIA_REG(9)
#define VIA_SR		VIA_REG(10)
#define VIA_ACR		VIA_REG(11)
#define VIA_IFR		VIA_REG(13)
#define VIA_IER		VIA_REG(14)

#define VIA_INT_SR	0x04
#define VIA_INT_T2	0x20
#define VIA_INT_T1	0x40
#define VIA_IER_SET	0x80

#define SCC_RD(off)	REG8(0x9FFFF8 + (off))
#define SCC_WR(off)	REG8(0xBFFFF9 + (off))
#define SCC_B_CTL	0
#define SCC_A_CTL	2
#define SCC_A_DATA	6

#define SCREEN_OFFSET	0x5900		/* (the screen: this under the top of RAM) */
#define SCREEN_BYTES	(64 * 342)
#define HEAP_END	0x3E0000	/* (the stack above it, to 0x3F0000: bare0.S) */

/* 35 Hz, DOOM's tic, from the VIA's E clock (783360 Hz): timer 1 free
 * running, its period the latch + 1.5 */
#define T1_LATCH	22380

extern char _end[];
extern void bare_irq1(void), bare_rte(void), bare_exc_other(void);
extern void bare_exc2(void), bare_exc3(void), bare_exc4(void), bare_exc5(void),
	bare_exc6(void), bare_exc7(void), bare_exc8(void), bare_exc9(void),
	bare_exc10(void), bare_exc11(void);

volatile uint32_t bare_ticks;		/* (35ths of a second since the start) */

static uint8_t *screen;


static inline void irq_off(void) { __asm__ __volatile__("move.w #0x2700,%%sr" ::: "memory"); }
static inline void irq_on(void)  { __asm__ __volatile__("move.w #0x2000,%%sr" ::: "memory"); }


/* ---- the modem port, polled (the kernel's early.c) ---- */

static inline void scc_delay(void) { __asm__ __volatile__("nop"); }

static void scc_a_write(uint8_t reg, uint8_t val)
{
	if (reg) {
		SCC_WR(SCC_A_CTL) = reg;
		scc_delay();
	}
	SCC_WR(SCC_A_CTL) = val;
	scc_delay();
}

static uint8_t scc_a_rr0(void)
{
	uint8_t v = SCC_RD(SCC_A_CTL);

	scc_delay();
	return v;
}

static int scc_tbe_wait(void)
{
	int n = 20000;

	while (!(scc_a_rr0() & 0x04))
		if (!--n)
			return 0;
	return 1;
}

/* 9600 baud: the time constant 10 on a Plus, 11 in MAME (whose SCC clock
 * is 7% faster): a carriage return's time, on VIA timer 2, tells them apart */
static void scc_init(void)
{
	unsigned int hi, lo, t, tc = 10;

	(void)scc_a_rr0();
	scc_a_write(9, 0xC0);		/* (a hardware reset: its interrupts off) */
	scc_delay(); scc_delay(); scc_delay(); scc_delay();
	SCC_WR(SCC_B_CTL) = 1; scc_delay(); SCC_WR(SCC_B_CTL) = 0; scc_delay();
	SCC_WR(SCC_B_CTL) = 15; scc_delay(); SCC_WR(SCC_B_CTL) = 0; scc_delay();
	scc_a_write(4, 0x44);
	scc_a_write(3, 0xC0);
	scc_a_write(5, 0xE2);
	scc_a_write(10, 0x00);
	scc_a_write(11, 0x50);
	scc_a_write(14, 0x00);
	scc_a_write(12, tc);
	scc_a_write(13, 0);
	scc_a_write(14, 0x01);
	scc_a_write(3, 0xC1);
	scc_a_write(5, 0xEA);
	scc_a_write(1, 0x00);
	scc_a_write(15, 0x00);
	scc_a_write(0, 0x10);
	scc_a_write(0, 0x10);

	if (!scc_tbe_wait())
		return;
	SCC_WR(SCC_A_DATA) = '\r';
	scc_delay();
	if (!scc_tbe_wait())
		return;
	VIA_ACR &= ~0x20;		/* (T2 one-shot, counting E clocks) */
	VIA_T2CL = 0xff;
	VIA_T2CH = 0xff;
	SCC_WR(SCC_A_DATA) = '\r';
	scc_delay();
	if (!scc_tbe_wait())
		return;
	do {
		hi = VIA_T2CH;
		lo = VIA_T2CL;
	} while (hi != VIA_T2CH);
	t = 0xffff - (hi << 8 | lo);
	if (t > 698 && t < 738) {
		scc_a_write(14, 0x00);
		scc_a_write(12, 11);
		scc_a_write(14, 0x01);
	}
}

static void scc_putc(char c)
{
	if (c == '\n')
		scc_putc('\r');
	scc_tbe_wait();
	SCC_WR(SCC_A_DATA) = c;
	scc_delay();
}

static void scc_write(const char *s, size_t n)
{
	while (n--)
		scc_putc(*s++);
}


/* ---- the keyboard (the kernel's keyboard.c, its events queued as evdev's) ---- */

#define KBD_INQUIRY	0x10
#define KBD_INSTANT	0x14
#define KBD_MODEL	0x16
#define KBD_NULL	0x7B
#define KBD_KEYPAD	0x79

#define ACR_SR_MASK	0x1C
#define ACR_SR_OUT_EXT	0x1C
#define ACR_SR_IN_EXT	0x0C
#define ACR_SR_OUT_PHI2	0x18

#define KBD_TURN_TICKS	196		/* (~250 us: the ROM's, command to reply) */
#define KBD_PAUSE_TICKS	31250		/* (40 ms after "nothing", then ask again) */

/* Mac keycodes to Linux's: only the keys DOOM (i_plus.c) knows */
static uint8_t mac_to_linux(unsigned int mac)
{
	switch (mac) {
	case 0x00: return KEY_A;	case 0x01: return KEY_S;
	case 0x02: return KEY_D;	case 0x03: return KEY_F;
	case 0x0c: return KEY_Q;	case 0x0d: return KEY_W;
	case 0x0e: return KEY_E;	case 0x10: return KEY_Y;
	case 0x18: return KEY_EQUAL;	case 0x1b: return KEY_MINUS;
	case 0x24: return KEY_ENTER;	case 0x2b: return KEY_COMMA;
	case 0x2d: return KEY_N;	case 0x2f: return KEY_DOT;
	case 0x30: return KEY_TAB;	case 0x31: return KEY_SPACE;
	case 0x32: return KEY_GRAVE;	case 0x34: return KEY_KPENTER;
	case 0x35: return KEY_ESC;	case 0x36: return KEY_LEFTCTRL;
	case 0x37: return KEY_LEFTCTRL;	/* (Command) */
	case 0x3b: return KEY_LEFT;	case 0x3c: return KEY_RIGHT;
	case 0x3d: return KEY_DOWN;	case 0x3e: return KEY_UP;
	case 0x4c: return KEY_KPENTER;
	/* (the keypad's arrows: the M0110A's, and the Plus's) */
	case 0x4D: return KEY_UP;	case 0x48: return KEY_DOWN;
	case 0x46: return KEY_LEFT;	case 0x42: return KEY_RIGHT;
	}
	return 0;
}

enum kbd_state { KBD_IDLE, KBD_SENDING, KBD_TURNAROUND, KBD_RECEIVING, KBD_PAUSE };

static volatile enum kbd_state kstate = KBD_IDLE;
static uint8_t keypad_next, cmd_down, esc_from_grave, last_cmd;
static volatile uint32_t last_activity;

#define EVQ 32
static struct input_event evq[EVQ];
static volatile uint8_t evq_in, evq_out;

static void kbd_event(unsigned int key, int down)
{
	uint8_t n = (evq_in + 1) % EVQ;

	if (n == evq_out)
		return;			/* (full: lost) */
	evq[evq_in].type = EV_KEY;
	evq[evq_in].code = key;
	evq[evq_in].value = down;
	evq_in = n;
}

static void kbd_send(uint8_t cmd)
{
	uint8_t acr = VIA_ACR & ~ACR_SR_MASK;

	VIA_ACR = acr;
	VIA_SR = 0;
	VIA_ACR = acr | ACR_SR_OUT_PHI2;
	VIA_SR = 0;
	__asm__ __volatile__("nop");
	VIA_ACR = acr;
	VIA_ACR = acr | ACR_SR_OUT_EXT;
	VIA_SR = cmd;
	last_cmd = cmd;
	kstate = KBD_SENDING;
	last_activity = bare_ticks;
}

static void kbd_report(uint8_t b)
{
	unsigned int mac = (b >> 1) & 0x3F;
	int up = b & 0x80;
	unsigned int key;

	if (keypad_next) {
		keypad_next = 0;
		mac |= 0x40;
	}
	key = mac_to_linux(mac);
	if (!key)
		return;
	if (mac == 0x37)
		cmd_down = !up;
	/* Command-` is Escape: Command (Ctrl, fire) let go meanwhile */
	if (key == KEY_GRAVE) {
		if (!up && cmd_down && !esc_from_grave) {
			esc_from_grave = 1;
			kbd_event(KEY_LEFTCTRL, 0);
			kbd_event(KEY_ESC, 1);
		} else if (up && esc_from_grave) {
			esc_from_grave = 0;
			kbd_event(KEY_ESC, 0);
			if (cmd_down)
				kbd_event(KEY_LEFTCTRL, 1);
		}
		return;
	}
	kbd_event(key, !up);
}

static void kbd_sr(void)
{
	uint8_t b;


	switch (kstate) {
	case KBD_SENDING:
		VIA_IFR = VIA_INT_SR;
		VIA_T2CL = KBD_TURN_TICKS & 0xff;
		VIA_T2CH = KBD_TURN_TICKS >> 8;
		VIA_IER = VIA_IER_SET | VIA_INT_T2;
		kstate = KBD_TURNAROUND;
		last_activity = bare_ticks;
		break;
	case KBD_RECEIVING:
		b = VIA_SR;
		VIA_ACR &= ~ACR_SR_MASK;
		kstate = KBD_IDLE;
		if (last_cmd == KBD_MODEL) {
			kbd_send(KBD_INQUIRY);
			break;
		}
		if (b == KBD_KEYPAD) {
			keypad_next = 1;
			kbd_send(KBD_INSTANT);
			break;
		}
		if (b == KBD_NULL) {
			VIA_T2CL = KBD_PAUSE_TICKS & 0xff;
			VIA_T2CH = KBD_PAUSE_TICKS >> 8;
			VIA_IER = VIA_IER_SET | VIA_INT_T2;
			kstate = KBD_PAUSE;
			last_activity = bare_ticks;
			break;
		}
		kbd_report(b);
		kbd_send(KBD_INQUIRY);
		break;
	default:
		(void)VIA_SR;
		VIA_ACR &= ~ACR_SR_MASK;
		break;
	}
}

static void kbd_t2(void)
{
	VIA_IER = VIA_INT_T2;
	(void)VIA_T2CL;
	if (kstate == KBD_PAUSE) {
		kstate = KBD_IDLE;
		kbd_send(KBD_INQUIRY);
		return;
	}
	if (kstate != KBD_TURNAROUND)
		return;
	VIA_ACR = (VIA_ACR & ~ACR_SR_MASK) | ACR_SR_IN_EXT;
	(void)VIA_SR;
	kstate = KBD_RECEIVING;
	last_activity = bare_ticks;
}

/* the VIA's interrupt (bare0.S's level 1) */
void bare_via(void)
{
	uint8_t ifr = VIA_IFR & VIA_IER & 0x7f;

	if (ifr & VIA_INT_T1) {
		(void)VIA_T1CL;		/* (its flag cleared) */
		bare_ticks++;
		/* (the keyboard silent a second -- unplugged, a byte lost:
		 * start it again, as the kernel's watchdog does) */
		if (bare_ticks - last_activity > 35) {
			keypad_next = 0;
			kbd_send(kstate == KBD_IDLE ? KBD_MODEL : KBD_INQUIRY);
		}
	}
	if (ifr & VIA_INT_SR)
		kbd_sr();
	if (ifr & VIA_INT_T2)
		kbd_t2();
	if (ifr & ~(VIA_INT_T1 | VIA_INT_SR | VIA_INT_T2))
		VIA_IFR = ifr & ~(VIA_INT_T1 | VIA_INT_SR | VIA_INT_T2);
}


/* ---- the restart, and faults ---- */

void __attribute__((noreturn)) bare_restart(void)
{
	irq_off();
	/* (RESET puts the ROM back at 0, so RAM at our PC goes: the jmp's
	 * prefetched already -- the kernel's macplus_reset) */
	__asm__ __volatile__(
		"	move.l	0x400004,%%a0\n"
		"	reset\n"
		"	jmp	(%%a0)\n" : : : "a0", "memory");
	for (;;)
		;
}

/* an exception: its number and where, on the screen (I_Error's), then the
 * restart */
void __attribute__((noreturn)) bare_fault(uint32_t *sp)
{
	extern void I_Error(const char *error, ...);
	uint32_t vec = sp[0];
	uint16_t *f = (uint16_t *)(sp + 1);
	uint32_t pc, addr = 0;

	if (vec == 2 || vec == 3) {
		addr = (uint32_t)f[1] << 16 | f[2];
		pc = (uint32_t)f[5] << 16 | f[6];
	} else
		pc = (uint32_t)f[1] << 16 | f[2];
	irq_on();
	I_Error("Exception %lu at %06lx (address %06lx)", (unsigned long)vec,
		(unsigned long)pc, (unsigned long)addr);
	bare_restart();
}


/* ---- the start ---- */

#ifndef BARE_ARGS
#define BARE_ARGS ""
#endif
#ifndef BARE_ENV
#define BARE_ENV ""
#endif

static char args[] = "doom " BARE_ARGS;
static char env[] = BARE_ENV;
static char *argv[16];

extern int main(int argc, const char * const *argv);
static void ctype_init(void);

void __attribute__((noreturn)) bare_main(void)
{
	void (**vec)(void) = (void (**)(void))0;
	uint32_t memtop = *(volatile uint32_t *)0x108;	/* (Mac OS's MemTop) */
	char *p;
	int argc = 0, i;

	ctype_init();
	if (memtop < 0x100000 || memtop > 0x400000 || (memtop & 0xffff))
		memtop = 0x400000;
	screen = (uint8_t *)(memtop - SCREEN_OFFSET);

	/* the vectors: our exceptions, the VIA's level 1, the rest nothing */
	VIA_IER = 0x7f;
	VIA_IFR = 0x7f;
	for (i = 2; i < 64; i++)
		vec[i] = bare_exc_other;
	vec[2] = bare_exc2;  vec[3] = bare_exc3;  vec[4] = bare_exc4;
	vec[5] = bare_exc5;  vec[6] = bare_exc6;  vec[7] = bare_exc7;
	vec[8] = bare_exc8;  vec[9] = bare_exc9;  vec[10] = bare_exc10;
	vec[11] = bare_exc11;
	for (i = 24; i < 32; i++)	/* (spurious, levels 1-7) */
		vec[i] = bare_rte;
	vec[25] = bare_irq1;

	VIA_DDRB |= 0x80;
	VIA_ORB |= 0x80;		/* (the sound off) */
	scc_init();

	/* timer 1, free running: the tics */
	VIA_ACR = (VIA_ACR & 0x1f) | 0x40;	/* (T1 continuous, T2 one-shot) */
	VIA_T1LL = T1_LATCH & 0xff;
	VIA_T1LH = T1_LATCH >> 8;
	VIA_T1CL = T1_LATCH & 0xff;
	VIA_T1CH = T1_LATCH >> 8;	/* (starts it) */
	VIA_IFR = 0x7f;
	VIA_IER = VIA_IER_SET | VIA_INT_T1 | VIA_INT_SR;
	kbd_send(KBD_MODEL);		/* (resets it; its answer starts the asking) */
	irq_on();

	for (p = args; *p && argc < 15; ) {
		while (*p == ' ')
			*p++ = 0;
		if (!*p)
			break;
		argv[argc++] = p;
		while (*p && *p != ' ')
			p++;
	}
	argv[argc] = NULL;
	main(argc, (const char * const *)argv);
	bare_restart();
}


/* ---- what DOOM asked Linux for ---- */

struct barefile { const char *name; const uint8_t *start, *end; };
extern const struct barefile bare_files[];

enum { FD_NULL = 3, FD_FB, FD_KBD, FD_FILE0 };

int open(const char *path, int flags, ...)
{
	const char *base = strrchr(path, '/');
	int i;

	(void)flags;
	if (!strcmp(path, "/dev/fb0"))
		return FD_FB;
	if (!strcmp(path, "/dev/input/event0"))
		return FD_KBD;
	if (!strncmp(path, "/dev/", 5))
		return FD_NULL;		/* (tty0, ttyS0, null: stderr's the port already) */
	base = base ? base + 1 : path;
	for (i = 0; bare_files[i].name; i++)
		if (!strcmp(base, bare_files[i].name))
			return FD_FILE0 + i;
	return -1;
}

int close(int fd)
{
	(void)fd;
	return 0;
}

static int nfiles(void)
{
	int i = 0;

	while (bare_files[i].name)
		i++;
	return i;
}

off_t lseek(int fd, off_t off, int whence)
{
	if (fd >= FD_FILE0 && fd < FD_FILE0 + nfiles() && whence == SEEK_END)
		return bare_files[fd - FD_FILE0].end - bare_files[fd - FD_FILE0].start + off;
	return 0;
}

static uint8_t *heap = (uint8_t *)-1;

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
	(void)addr; (void)prot;
	if (flags & MAP_ANONYMOUS) {
		uint8_t *p;

		if (heap == (uint8_t *)-1)
			heap = (uint8_t *)(((uint32_t)_end + 15) & ~15);
		if (heap + len > (uint8_t *)HEAP_END)
			return MAP_FAILED;
		p = heap;
		heap += (len + 15) & ~15;
		memset(p, 0, len);
		return p;
	}
	if (fd == FD_FB)
		return screen;
	if (fd >= FD_FILE0 && fd < FD_FILE0 + nfiles())
		return (void *)(bare_files[fd - FD_FILE0].start + off);
	return MAP_FAILED;
}

int ioctl(int fd, unsigned long req, ...)
{
	if (fd == FD_FB && req == FBIOGET_FSCREENINFO) {
		va_list ap;
		struct fb_fix_screeninfo *fix;

		va_start(ap, req);
		fix = va_arg(ap, struct fb_fix_screeninfo *);
		va_end(ap);
		memset(fix, 0, sizeof(*fix));
		fix->smem_start = (unsigned long)screen;
		fix->smem_len = SCREEN_BYTES;
		fix->line_length = 64;
		return 0;
	}
	return 0;
}

ssize_t read(int fd, void *buf, size_t n)
{
	struct input_event *ev = buf;
	ssize_t got = 0;

	if (fd != FD_KBD)
		return 0;
	while (n >= sizeof(*ev) && evq_out != evq_in) {
		*ev++ = evq[evq_out];
		evq_out = (evq_out + 1) % EVQ;
		n -= sizeof(*ev);
		got += sizeof(*ev);
	}
	return got ? got : -1;
}

ssize_t write(int fd, const void *buf, size_t n)
{
	(void)fd; (void)buf;
	return n;
}

int clock_gettime(clockid_t clk, struct timespec *t)
{
	uint32_t k = bare_ticks;

	(void)clk;
	t->tv_sec = k / 35;
	t->tv_nsec = (k % 35) * (1000000000 / 35);
	return 0;
}

unsigned int sleep(unsigned int s)
{
	uint32_t until = bare_ticks + s * 35;

	while ((int32_t)(bare_ticks - until) < 0)
		;
	return 0;
}

pid_t getpid(void)
{
	return 1;		/* (DOOM's the system: as it was init) */
}

int reboot(int how)
{
	(void)how;
	bare_restart();
}

void exit(int status)
{
	(void)status;
	bare_restart();
}

char *getenv(const char *name)
{
	size_t n = strlen(name);
	char *p = env;

	while (*p) {
		if (!strncmp(p, name, n) && p[n] == '=')
			return p + n + 1;
		while (*p && *p != ' ')
			p++;
		while (*p == ' ')
			p++;
	}
	return NULL;
}


/* ---- the C library's few ---- */

void *memcpy(void *d, const void *s, size_t n)
{
	uint8_t *dp = d;
	const uint8_t *sp = s;

	if (n >= 8 && !(((uintptr_t)dp ^ (uintptr_t)sp) & 1)) {
		uint32_t *dl;
		const uint32_t *sl;
		size_t k;

		if ((uintptr_t)dp & 1) {
			*dp++ = *sp++;
			n--;
		}
		dl = (uint32_t *)dp;
		sl = (const uint32_t *)sp;
		for (k = n >> 4; k; k--) {
			dl[0] = sl[0]; dl[1] = sl[1]; dl[2] = sl[2]; dl[3] = sl[3];
			dl += 4; sl += 4;
		}
		for (k = (n >> 2) & 3; k; k--)
			*dl++ = *sl++;
		dp = (uint8_t *)dl;
		sp = (const uint8_t *)sl;
		n &= 3;
	}
	while (n--)
		*dp++ = *sp++;
	return d;
}

void *memmove(void *d, const void *s, size_t n)
{
	uint8_t *dp = d;
	const uint8_t *sp = s;

	if (dp <= sp || dp >= sp + n)
		return memcpy(d, s, n);
	while (n--)
		dp[n] = sp[n];
	return d;
}

void *memset(void *d, int c, size_t n)
{
	uint8_t *dp = d;

	if (n >= 8) {
		uint32_t v = (uint8_t)c * 0x01010101u, *dl;
		size_t k;

		if ((uintptr_t)dp & 1) {
			*dp++ = c;
			n--;
		}
		dl = (uint32_t *)dp;
		for (k = n >> 4; k; k--) {
			dl[0] = v; dl[1] = v; dl[2] = v; dl[3] = v;
			dl += 4;
		}
		for (k = (n >> 2) & 3; k; k--)
			*dl++ = v;
		dp = (uint8_t *)dl;
		n &= 3;
	}
	while (n--)
		*dp++ = c;
	return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const uint8_t *p = a, *q = b;

	for (; n; n--, p++, q++)
		if (*p != *q)
			return *p - *q;
	return 0;
}

void *memchr(const void *s, int c, size_t n)
{
	const uint8_t *p = s;

	for (; n; n--, p++)
		if (*p == (uint8_t)c)
			return (void *)p;
	return NULL;
}

size_t strlen(const char *s)
{
	const char *p = s;

	while (*p)
		p++;
	return p - s;
}

char *strcpy(char *d, const char *s)
{
	char *r = d;

	while ((*d++ = *s++))
		;
	return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
	char *r = d;

	for (; n && *s; n--)
		*d++ = *s++;
	for (; n; n--)
		*d++ = 0;
	return r;
}

char *strcat(char *d, const char *s)
{
	strcpy(d + strlen(d), s);
	return d;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (uint8_t)*a - (uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++)
		if (*a != *b || !*a)
			return (uint8_t)*a - (uint8_t)*b;
	return 0;
}

char *strrchr(const char *s, int c)
{
	const char *r = NULL;

	do
		if (*s == (char)c)
			r = s;
	while (*s++);
	return (char *)r;
}

static int lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

int strcasecmp(const char *a, const char *b)
{
	while (*a && lower((uint8_t)*a) == lower((uint8_t)*b))
		a++, b++;
	return lower((uint8_t)*a) - lower((uint8_t)*b);
}

int atoi(const char *s)
{
	int v = 0, neg = 0;

	while (*s == ' ')
		s++;
	if (*s == '-' || *s == '+')
		neg = *s++ == '-';
	while (*s >= '0' && *s <= '9')
		v = v * 10 + *s++ - '0';
	return neg ? -v : v;
}

/* toupper's table, as uClibc's: -128 to 255 */
static int16_t touppertab[384];
const int16_t *__ctype_toupper = touppertab + 128;

static void ctype_init(void)
{
	int i;

	for (i = -128; i < 256; i++)
		touppertab[i + 128] = i >= 'a' && i <= 'z' ? i - 32 : i;
}


/* vsnprintf: %d %i %u %x %X %c %s %p %%, with -, 0, a width, a precision,
 * l, h, z */
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	size_t n = 0;

#define OUT(c) do { if (n + 1 < size) buf[n] = (c); n++; } while (0)
	for (; *fmt; fmt++) {
		char tmp[16], *s;
		int left = 0, zero = 0, width = 0, prec = -1, len, neg = 0;
		unsigned long v;
		unsigned base = 10, upper = 0;

		if (*fmt != '%') {
			OUT(*fmt);
			continue;
		}
		fmt++;
		for (;; fmt++)
			if (*fmt == '-')
				left = 1;
			else if (*fmt == '0')
				zero = 1;
			else
				break;
		if (*fmt == '*') {
			width = va_arg(ap, int);
			fmt++;
		} else
			while (*fmt >= '0' && *fmt <= '9')
				width = width * 10 + *fmt++ - '0';
		if (*fmt == '.') {
			fmt++;
			prec = 0;
			if (*fmt == '*') {
				prec = va_arg(ap, int);
				fmt++;
			} else
				while (*fmt >= '0' && *fmt <= '9')
					prec = prec * 10 + *fmt++ - '0';
		}
		while (*fmt == 'l' || *fmt == 'h' || *fmt == 'z')
			fmt++;		/* (int, long, size_t: all 32 bits here) */
		switch (*fmt) {
		case 'c':
			tmp[0] = va_arg(ap, int);
			s = tmp;
			len = 1;
			break;
		case 's':
			s = va_arg(ap, char *);
			if (!s)
				s = "(null)";
			len = strlen(s);
			if (prec >= 0 && len > prec)
				len = prec;
			break;
		case 'd':
		case 'i':
			{
				long sv = va_arg(ap, long);

				if (sv < 0) {
					neg = 1;
					v = -(unsigned long)sv;
				} else
					v = sv;
			}
			goto num;
		case 'p':
			base = 16;
			v = (unsigned long)va_arg(ap, void *);
			goto num;
		case 'X':
			upper = 1;
			/* fall through */
		case 'x':
			base = 16;
			/* fall through */
		case 'u':
			v = va_arg(ap, unsigned long);
		num:
			s = tmp + sizeof(tmp);
			len = 0;
			do {
				unsigned d = v % base;

				*--s = d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10;
				v /= base;
				len++;
			} while (v);
			while (len < prec) {
				*--s = '0';
				len++;
			}
			if (zero && !left && prec < 0)
				while (len + neg < width) {
					*--s = '0';
					len++;
				}
			if (neg) {
				*--s = '-';
				len++;
			}
			break;
		case '%':
			s = "%";
			len = 1;
			break;
		default:
			if (!*fmt)
				fmt--;
			continue;
		}
		if (!left)
			for (; width > len; width--)
				OUT(' ');
		for (int i = 0; i < len; i++)
			OUT(s[i]);
		for (; width > len; width--)
			OUT(' ');
	}
	if (size)
		buf[n < size ? n : size - 1] = 0;
#undef OUT
	return n;
}

int sprintf(char *buf, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, 0x7fffffff, fmt, ap);
	va_end(ap);
	return n;
}

static int vout(const char *fmt, va_list ap)
{
	char buf[256];
	int n = vsnprintf(buf, sizeof(buf), fmt, ap);

	scc_write(buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
	return n;
}

int printf(const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vout(fmt, ap);
	va_end(ap);
	return n;
}

FILE *stderr;

int fprintf(FILE *f, const char *fmt, ...)
{
	va_list ap;
	int n;

	(void)f;
	va_start(ap, fmt);
	n = vout(fmt, ap);
	va_end(ap);
	return n;
}

int puts(const char *s)
{
	scc_write(s, strlen(s));
	scc_putc('\n');
	return 1;
}

#undef putchar
int putchar(int c)
{
	scc_putc(c);
	return c;
}

/* libgcc's (its table through a5, -msep-data's: not here) */
int __clzsi2(uint32_t x)
{
	int n = 0;

	if (!(x & 0xffff0000)) { n += 16; x <<= 16; }
	if (!(x & 0xff000000)) { n += 8; x <<= 8; }
	if (!(x & 0xf0000000)) { n += 4; x <<= 4; }
	if (!(x & 0xc0000000)) { n += 2; x <<= 2; }
	if (!(x & 0x80000000)) { n += 1; x <<= 1; }
	return x ? n : 32;
}
