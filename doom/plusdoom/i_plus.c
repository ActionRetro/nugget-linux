/*-----------------------------------------------------------------------------
 *
 *  Copyright (C) 2023-2026 Frenkel Smeijers (i_neogeo.c, which this follows)
 *  Copyright (C) 2026 the Nugget Linux port
 *
 *  This program is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License
 *  as published by the Free Software Foundation; either version 2
 *  of the License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 * DESCRIPTION:
 *      The Mac Plus (Nugget Linux): its keyboard (evdev), its clock, the
 *      zone's memory, and the way out.
 *
 *-----------------------------------------------------------------------------*/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <linux/input.h>
#include <linux/kd.h>

#include "doomdef.h"
#include "doomtype.h"
#include "compiler.h"
#include "d_main.h"
#include "i_system.h"

#include "globdata.h"


void I_InitGraphicsHardwareSpecificCode(void);
void I_ShutdownGraphics(void);
void I_ShowError(const char *msg);


static boolean isGraphicsModeSet = false;
static int tty = -1;


//**************************************************************************************
//
// Screen code
//

void I_InitGraphics(void)
{
	/* (the console stays off the screen: it's ours) */
	tty = open("/dev/tty0", O_RDWR);
	if (tty >= 0)
		ioctl(tty, KDSETMODE, KD_GRAPHICS);
	I_InitGraphicsHardwareSpecificCode();
	isGraphicsModeSet = true;
}


//**************************************************************************************
//
// Keyboard code: the Plus's keys, as Doom64KB's (a game pad's) --
//   arrows, W A S D: move, turn     Space, Command: fire
//   Return, F: use, select          , . or Q E: strafe
//   Esc (Command-`): menu           Tab: map         - =: weapon down, up
//   Y, N: a question's answers (Return: yes too, Esc: no)
//

static int kfd = -1;
static int keydebug;		/* (KEYDEBUG set: each key's event to stderr) */


void I_InitKeyboard(void)
{
	kfd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 1);	/* (not to the shell as well) */
	keydebug = getenv("KEYDEBUG") != NULL;
	if (keydebug)
		fprintf(stderr, "keyboard: fd %d\n", kfd);
}


static void I_PostEvent(boolean keyup, int16_t data1)
{
	event_t ev;

	ev.type  = keyup ? ev_keyup : ev_keydown;
	ev.data1 = data1;
	D_PostEvent(&ev);
}


static int16_t I_KeyOf(int code)
{
	switch (code)
	{
		case KEY_UP:
		case KEY_W:         return KEYD_UP;
		case KEY_DOWN:
		case KEY_S:         return KEYD_DOWN;
		case KEY_LEFT:
		case KEY_A:         return KEYD_LEFT;
		case KEY_RIGHT:
		case KEY_D:         return KEYD_RIGHT;
		case KEY_SPACE:
		case KEY_LEFTCTRL:
		case KEY_RIGHTCTRL: return KEYD_B;
		case KEY_ENTER:
		case KEY_KPENTER:
		case KEY_F:         return KEYD_A;
		case KEY_COMMA:
		case KEY_Q:         return KEYD_L;
		case KEY_DOT:
		case KEY_E:         return KEYD_R;
		case KEY_ESC:       return KEYD_START;
		case KEY_TAB:       return KEYD_SELECT;
		case KEY_MINUS:     return KEYD_MINUS;
		case KEY_EQUAL:     return KEYD_PLUS;
		case KEY_Y:         return KEYD_YES;
		case KEY_N:         return KEYD_NO;
		default:            return -1;
	}
}


/* (a key down and up between two frames -- most taps, at ~1.5 frames a
 * second -- would be down and up before Doom looked: its up waits
 * TAPTICS tics, so a tap moves you a step) */
#define TAPTICS 4

static uint8_t held[NUMKEYS];	/* (tics a key's down for, to TAPTICS) */
static uint16_t uplater;

void I_StartTic(void)
{
	struct input_event ev[16];
	int n, i;

	if (kfd < 0)
		return;
	for (i = 0; i < NUMKEYS; i++)
		if (held[i] && held[i] < TAPTICS && ++held[i] == TAPTICS && (uplater & (1 << i))) {
			uplater &= ~(1 << i);
			held[i] = 0;
			I_PostEvent(true, i);
		}
	while ((n = read(kfd, ev, sizeof(ev))) > 0)
		for (i = 0; i < n / (int)sizeof(ev[0]); i++)
		{
			int16_t k;

			if (keydebug)
				fprintf(stderr, "ev %d %d %d\n", ev[i].type, ev[i].code, ev[i].value);
			if (ev[i].type != EV_KEY || ev[i].value == 2)	/* (repeats: not again) */
				continue;
			if ((k = I_KeyOf(ev[i].code)) < 0)
				continue;
			if (ev[i].value) {
				held[k] = 1;
				uplater &= ~(1 << k);
				I_PostEvent(false, k);
			} else if (held[k] && held[k] < TAPTICS)
				uplater |= 1 << k;
			else {
				held[k] = 0;
				I_PostEvent(true, k);
			}
		}
}


//**************************************************************************************
//
// Audio: none (yet)
//

void DMX_Play(sfxenum_t id)
{
	UNUSED(id);
}


void DMX_Init(void)
{
}


void DMX_Init2(void)
{
}


void DMX_Shutdown(void)
{
}


//**************************************************************************************
//
// Returns time in 1/35th second tics.
//

static boolean isTimerSet;


int32_t I_GetTime(void)
{
#ifdef BAREMETAL
	extern volatile uint32_t bare_ticks;	/* (bare.c's: the VIA's, at 35 Hz) */

	return bare_ticks;
#else
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int32_t)((int64_t)t.tv_sec * TICRATE + (int64_t)t.tv_nsec * TICRATE / 1000000000);
#endif
}


void I_InitTimer(void)
{
	isTimerSet = true;
}


static void I_ShutdownTimer(void)
{
	// Do nothing
}


//**************************************************************************************
//
// Memory: the zone, a piece of its own
//

#define HEAP_SIZE (192 * 1024L)

uint8_t __far* I_ZoneBase(uint32_t *heapSize)
{
	uint8_t *heap = mmap(NULL, HEAP_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (heap == MAP_FAILED)
		I_Error("No memory for the zone (%ld KB)", HEAP_SIZE / 1024);
	*heapSize = HEAP_SIZE;
	return heap;
}


//**************************************************************************************
//
// Exit code
//

static void I_Shutdown(void)
{
	if (isGraphicsModeSet)
		I_ShutdownGraphics();

	I_ShutdownSound();

	if (isTimerSet)
		I_ShutdownTimer();

	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 0);
	if (tty >= 0)
		ioctl(tty, KDSETMODE, KD_TEXT);
}


/* (DOOM's own system: DOOM is init, so its end is the machine's -- a
 * restart, into the desktop again; run from a shell, it just ends) */
static _Noreturn void I_End(int status)
{
	if (getpid() == 1)
		reboot(RB_AUTOBOOT);
	exit(status);
}


void I_Quit(void)
{
	I_Shutdown();
	I_End(0);
}


void I_Error(const char *error, ...)
{
	va_list argptr;
	char msg[256];

	I_Shutdown();

	strcpy(msg, "DOOM stopped:\n\n");
	va_start(argptr, error);
	vsnprintf(msg + strlen(msg), sizeof(msg) - strlen(msg), error, argptr);
	va_end(argptr);
	fprintf(stderr, "%s\n", msg);
	if (getpid() == 1) {		/* (no console: on the screen, a while; and the modem port) */
		int fd = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_NONBLOCK);

		if (fd >= 0) {
			write(fd, msg, strlen(msg));
			write(fd, "\r\n", 2);
			close(fd);
		}
		I_ShowError(msg);
		sleep(10);
	}
	I_End(1);
}


int main(int argc, const char * const * argv)
{
	/* (init, with no console: 0, 1 and 2 /dev/null's, so the files DOOM
	 * opens aren't its standard output) */
	if (getpid() == 1) {
		int fd;

		while ((fd = open("/dev/null", O_RDWR)) >= 0 && fd < 2)
			;
	}
	printf("Doom64KB: Mac Plus Edition\n");
	/* (tests': DOOMDETAIL=0 or 1, the Detail to start at; DOOMLAZY,
	 * the lazy monsters in demos too -- they lose their sync) */
	{
		extern boolean _g_lazydemo;
		const char *e = getenv("DOOMDETAIL");

		if (e)
			_g_detail = atoi(e);
		_g_lazydemo = getenv("DOOMLAZY") != NULL;
	}

	D_DoomMain(argc, argv);
	return 0;
}
