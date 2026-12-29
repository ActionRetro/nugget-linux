/*
 * ClassiCube on Nugget Linux's desktop (the 68030 and 68040 Macs: the
 * SE/30, the Color Classic): its window, keys and mouse through the SDK
 * (userland/nugapp), its software renderer's frames drawn into the window
 * -- a byte a pixel in the palette (nugpal8.h) on an 8-bit screen, dithered
 * black and white on a 1-bit one.
 *
 * The game's world is drawn at half the window's size, each pixel 2 x 2
 * (nugraster.inc: the processor's speed), its menus and text at the whole
 * (SCALE3D: all of it at half, the menus too big for the window). The keys held come from the keyboard's own events (/dev/input,
 * read while our window's in front: the desktop's NUG_KEY has no key let
 * go), what's typed from the desktop's. The mouse: the desktop's clicks
 * and moves in the menus; in play the mouse's own moves (nug_mouse), the
 * pointer hidden. The Mac's one button: a click breaks a block, Option-
 * click places one, Command-click picks it.
 *
 * Built as one of ClassiCube's window backends (classicube/make-classicube.sh
 * copies it into its source): CC_WIN_BACKEND_NUG.
 */
#include "Core.h"
#if CC_WIN_BACKEND == CC_WIN_BACKEND_NUG
#include "_WindowBase.h"
#include "String_.h"
#include "Funcs.h"
#include "Bitmap.h"
#include "Options.h"
#include "Errors.h"
#include "Utils.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <linux/input.h>
#include "nugapp.h"
#include "nugpal8.h"
#include "nugprof.h"

static long frames_direct, frames_desk;	/* (Draw8's, for timing.txt) */

#define SCALE3D		2
#define CC_SHARE	"/usr/share/classicube"

static int win = -1;			/* (ours, the desktop's number) */
static int win_w, win_h;		/* (its content, in our pixels) */
static int scale = 1;			/* (the game's pixel, ours: 1 or SCALE3D) */
/* (the 68030 Macs: the game in half the window, each pixel doubled to the
 * screen, its interface laid out at half size -- the menus, the HUD and the
 * frame's putting together a quarter of the work; nugraster.inc's world
 * then at the game's own size) */
#if !defined(CC_BUILD_040) && !defined(__powerpc__)
int nug_half = 1;
#else
int nug_half = 0;
#endif
static int color8;			/* (the screen a byte a pixel) */
static int kfd = -1;			/* (the keyboard's events) */
static int closing;
static int raw_on;			/* (in play: the mouse's own moves) */
static int held_cmd, held_opt;		/* (Command, Option, as the keyboard says) */
static int mouse_btn;			/* (which of ours the click is: CCMOUSE_*) */

static unsigned char *row8;		/* (a frame, a byte a pixel: win_w x win_h) */
static unsigned char *prev8;		/* (the last sent, laid out as row8 whole) */
static unsigned short *row1;		/* (a frame's rows, a bit a pixel) */
static int row1_words;
unsigned char nug_lut15[32768];	/* (15-bit color to the palette's nearest: the 8-bit world's too) */
#define lut nug_lut15
int nug_color8;				/* (color8, for Graphics_SoftGPU's nugraster.inc) */
int Nug_Row8(int y, int x0, int w, unsigned char* out);
static unsigned char lum[32768];	/* (15-bit color to its brightness, 0-255) */

/* (the 4 x 4 Bayer matrix, its thresholds 0-255) */
static const unsigned char bayer[4][4] = {
	{   8, 136,  40, 168 },
	{ 200,  72, 232, 104 },
	{  56, 184,  24, 152 },
	{ 248, 120, 216,  88 },
};


/*########################################################################################################################*
*-------------------------------------------------------Keyboard----------------------------------------------------------*
*#########################################################################################################################*/
static int MapKey(int c)
{
	static const unsigned char letters[] = {
		[KEY_A] = CCKEY_A, [KEY_B] = CCKEY_B, [KEY_C] = CCKEY_C, [KEY_D] = CCKEY_D,
		[KEY_E] = CCKEY_E, [KEY_F] = CCKEY_F, [KEY_G] = CCKEY_G, [KEY_H] = CCKEY_H,
		[KEY_I] = CCKEY_I, [KEY_J] = CCKEY_J, [KEY_K] = CCKEY_K, [KEY_L] = CCKEY_L,
		[KEY_M] = CCKEY_M, [KEY_N] = CCKEY_N, [KEY_O] = CCKEY_O, [KEY_P] = CCKEY_P,
		[KEY_Q] = CCKEY_Q, [KEY_R] = CCKEY_R, [KEY_S] = CCKEY_S, [KEY_T] = CCKEY_T,
		[KEY_U] = CCKEY_U, [KEY_V] = CCKEY_V, [KEY_W] = CCKEY_W, [KEY_X] = CCKEY_X,
		[KEY_Y] = CCKEY_Y, [KEY_Z] = CCKEY_Z,
		[KEY_1] = CCKEY_1, [KEY_2] = CCKEY_2, [KEY_3] = CCKEY_3, [KEY_4] = CCKEY_4,
		[KEY_5] = CCKEY_5, [KEY_6] = CCKEY_6, [KEY_7] = CCKEY_7, [KEY_8] = CCKEY_8,
		[KEY_9] = CCKEY_9, [KEY_0] = CCKEY_0,
		[KEY_MINUS] = CCKEY_MINUS, [KEY_EQUAL] = CCKEY_EQUALS,
		[KEY_LEFTBRACE] = CCKEY_LBRACKET, [KEY_RIGHTBRACE] = CCKEY_RBRACKET,
		[KEY_SEMICOLON] = CCKEY_SEMICOLON, [KEY_APOSTROPHE] = CCKEY_QUOTE,
		[KEY_GRAVE] = CCKEY_TILDE, [KEY_BACKSLASH] = CCKEY_BACKSLASH,
		[KEY_COMMA] = CCKEY_COMMA, [KEY_DOT] = CCKEY_PERIOD, [KEY_SLASH] = CCKEY_SLASH,
		[KEY_ESC] = CCKEY_ESCAPE, [KEY_BACKSPACE] = CCKEY_BACKSPACE, [KEY_TAB] = CCKEY_TAB,
		[KEY_ENTER] = CCKEY_ENTER, [KEY_SPACE] = CCKEY_SPACE, [KEY_CAPSLOCK] = CCKEY_CAPSLOCK,
		[KEY_LEFTSHIFT] = CCKEY_LSHIFT, [KEY_RIGHTSHIFT] = CCKEY_RSHIFT,
		[KEY_LEFTCTRL] = CCKEY_LCTRL, [KEY_RIGHTCTRL] = CCKEY_RCTRL,
		[KEY_F1] = CCKEY_F1, [KEY_F2] = CCKEY_F2, [KEY_F3] = CCKEY_F3, [KEY_F4] = CCKEY_F4,
		[KEY_F5] = CCKEY_F5, [KEY_F6] = CCKEY_F6, [KEY_F7] = CCKEY_F7, [KEY_F8] = CCKEY_F8,
		[KEY_F9] = CCKEY_F9, [KEY_F10] = CCKEY_F10, [KEY_F11] = CCKEY_F11, [KEY_F12] = CCKEY_F12,
		[KEY_UP] = CCKEY_UP, [KEY_DOWN] = CCKEY_DOWN, [KEY_LEFT] = CCKEY_LEFT, [KEY_RIGHT] = CCKEY_RIGHT,
		[KEY_HOME] = CCKEY_HOME, [KEY_END] = CCKEY_END, [KEY_PAGEUP] = CCKEY_PAGEUP,
		[KEY_PAGEDOWN] = CCKEY_PAGEDOWN, [KEY_DELETE] = CCKEY_DELETE, [KEY_INSERT] = CCKEY_INSERT,
		[KEY_KP0] = CCKEY_KP0, [KEY_KP1] = CCKEY_KP1, [KEY_KP2] = CCKEY_KP2, [KEY_KP3] = CCKEY_KP3,
		[KEY_KP4] = CCKEY_KP4, [KEY_KP5] = CCKEY_KP5, [KEY_KP6] = CCKEY_KP6, [KEY_KP7] = CCKEY_KP7,
		[KEY_KP8] = CCKEY_KP8, [KEY_KP9] = CCKEY_KP9, [KEY_KPENTER] = CCKEY_KP_ENTER,
		[KEY_KPPLUS] = CCKEY_KP_PLUS, [KEY_KPMINUS] = CCKEY_KP_MINUS,
		[KEY_KPASTERISK] = CCKEY_KP_MULTIPLY, [KEY_KPSLASH] = CCKEY_KP_DIVIDE,
		[KEY_KPDOT] = CCKEY_KP_DECIMAL,
	};
	return c >= 0 && c < (int)sizeof(letters) ? letters[c] : 0;
}

/* Command: Left Alt on the 68030 Macs' ADB keyboard (NUG_CMD_ALT), or a
 * Control; Option: Right Alt */
static int IsCmd(int c) { return c == KEY_LEFTALT || c == KEY_LEFTMETA || c == KEY_RIGHTMETA; }
static int IsOpt(int c) { return c == KEY_RIGHTALT; }

static void ReadKeys(void)
{
	struct input_event ev[16];
	int n, i;

	if (kfd < 0)
		return;
	while ((n = read(kfd, ev, sizeof(ev))) > 0)
		for (i = 0; i < n / (int)sizeof(ev[0]); i++) {
			int c = ev[i].code, down = ev[i].value != 0, k;

			if (ev[i].type != EV_KEY || ev[i].value == 2)	/* (not repeats: ours) */
				continue;
			if (IsCmd(c)) {
				held_cmd = down;
				continue;
			}
			if (IsOpt(c)) {
				held_opt = down;
				continue;
			}
			if (!Window_Main.Focused)
				continue;
			if (held_cmd && down) {	/* (a Command-key: the menus', not the game's --
						 * Command-Q at once, here: the desktop's word of
						 * it waits for a frame's end, and a frame's long) */
				if (c == KEY_Q)
					closing = 1;
				continue;
			}
			if ((k = MapKey(c)))
				Input_Set(k, down);
		}
}


/*########################################################################################################################*
*--------------------------------------------------------Window-----------------------------------------------------------*
*#########################################################################################################################*/
/* (its files -- options.txt, maps, texture packs -- in ~/ClassiCube, its
 * own textures put there the first time: the image's) */
/* (options.txt without mark: its lines starting drop taken out, add put
 * after -- once, the mark among them) */
static void Defaults(const char* mark, const char* add, const char* drop)
{
	static char t[16384];
	FILE* f = fopen("options.txt", "r");
	size_t n = f ? fread(t, 1, sizeof(t) - 1, f) : 0;
	char* l = t;

	if (f)
		fclose(f);
	t[n] = 0;
	if (strstr(t, mark) || n >= sizeof(t) - 1 || !(f = fopen("options.txt", "w")))
		return;
	while (*l) {
		char* e = strchr(l, '\n');
		size_t k = e ? (size_t)(e - l + 1) : strlen(l);

		if (strncmp(l, drop, strlen(drop)))
			fwrite(l, 1, k, f);
		l += k;
	}
	fputs(add, f);
	fclose(f);
}

static void Home(void)
{
	const char* h = getenv("HOME");
	char d[256];

	snprintf(d, sizeof(d), "%s/ClassiCube", h && *h ? h : "/root");
	mkdir(d, 0755);
	if (chdir(d))
		return;
	/* (the first time: a short view, 16 blocks, not 512 -- the frames'
	 * time mostly the world's drawing; Options' Render distance changes it.
	 * One set before 16 was ours: 16 once, its own after) */
	Defaults("nug-view=16", "viewdist=16\nnug-view=16\n", "viewdist=");
#if !defined(CC_BUILD_040) && !defined(__powerpc__)
	/* (the 68030 Macs: Columns drawing -- the world by its columns at a
	 * quarter of the window's size -- once; Options > Graphics > Drawing) */
	Defaults("nug-draw=", "nug-draw=Columns\n", "nug-draw=");
#endif
	mkdir("texpacks", 0755);
	/* (default.zip too: looked for first, twice -- an "error 2" said each
	 * time it isn't there, before classicube.zip's found) */
	if (access("texpacks/classicube.zip", F_OK))
		symlink(CC_SHARE "/classicube.zip", "texpacks/classicube.zip");
	if (access("texpacks/default.zip", F_OK))
		symlink(CC_SHARE "/classicube.zip", "texpacks/default.zip");
}

/* (the 68030's build, on a 68040: the 68040's run in its place -- the
 * 68030's FPU code trapped there, done by the kernel) */
static void To040(void)
{
#if !defined(CC_BUILD_040)
	char t[4096], *a[32];
	int fd = open("/proc/cpuinfo", O_RDONLY), n, i, k = 0;

	if (fd < 0)
		return;
	n = read(fd, t, sizeof(t) - 1);
	close(fd);
	if (n <= 0)
		return;
	t[n] = 0;
	if (!strstr(t, "68040") || access(CC_SHARE "/ClassiCube-040", X_OK))
		return;
	/* (its arguments as we had them) */
	if ((fd = open("/proc/self/cmdline", O_RDONLY)) < 0)
		return;
	n = read(fd, t, sizeof(t) - 1);
	close(fd);
	if (n <= 0)
		return;
	t[n] = 0;
	for (i = 0; i < n && k < 31; i += strlen(t + i) + 1)
		a[k++] = t + i;
	a[k] = NULL;
	a[0] = CC_SHARE "/ClassiCube-040";
	execv(a[0], a);
#endif
}

void Window_PreInit(void)
{
	To040();
	DisplayInfo.CursorVisible = true;
	Home();
}

void Window_Init(void)
{
	if (nug_init() < 0)
		Process_Abort("ClassiCube runs on the Nugget desktop");
	Input.Sources = INPUT_SOURCE_NORMAL;
	color8 = nug_colors() == 256;
	nug_color8 = color8;
	DisplayInfo.x = 0;
	DisplayInfo.y = 0;
	DisplayInfo.Width = nug_screen_w;
	DisplayInfo.Height = nug_screen_h;
	DisplayInfo.Depth = 4;
	DisplayInfo.ScaleX = 1.0f;
	DisplayInfo.ScaleY = 1.0f;
	Platform_Flags |= PLAT_FLAG_SINGLE_PROCESS;
	{	/* (NUGCC_HALF=0 or 1: half size or not, whatever the processor) */
		const char* e = getenv("NUGCC_HALF");

		if (e && *e)
			nug_half = atoi(e);
	}

	{
		int i;

		for (i = 0; i < 32768; i++) {
			int r = (i >> 10 & 31) * 255 / 31, g = (i >> 5 & 31) * 255 / 31,
			    b = (i & 31) * 255 / 31;

			lum[i] = (unsigned char)((r * 77 + g * 151 + b * 28) >> 8);
			if (color8)
				lut[i] = (unsigned char)pal8_near(r, g, b);
		}
	}
	kfd = nug_keyboard();
	nug_about("ClassiCube\n"
		  "ClassiCube by UnknownShadow200 and its contributors\n"
		  "(github.com/ClassiCube/ClassiCube, BSD 3-clause), on Nugget Linux.\n"
		  "\n"
		  "A click breaks a block, Option-click places one,\n"
		  "Command-click picks the block pointed at.\n"
		  "W A S D walk, Space jumps, B the blocks, T to chat,\n"
		  "Escape the menu.");
}

void Window_Free(void)
{
	if (kfd >= 0)
		close(kfd);
	kfd = -1;
}

static void SetSize(int w, int h)
{
	win_w = w, win_h = h;
	Window_Main.Width = w / scale;
	Window_Main.Height = h / scale;
}

/* (Options > Graphics > Window: the game's window, its size -- each frame's
 * work, and the NuBus card's writes, by its pixels: the 68030's Small) */
const char* const nug_size_names[] = { "Small", "Medium", "Large" };
static const short nug_size_wh[][2] = { { 400, 200 }, { 480, 320 }, { 0, 0 } };
static int nug_size = -1;
static cc_bool in3d;

int Nug_GetSize(void)
{
	if (nug_size < 0) {
#if !defined(CC_BUILD_040) && !defined(__powerpc__)
		nug_size = Options_GetEnum("nug-size", 0, nug_size_names, Array_Elems(nug_size_names));
#else
		nug_size = Options_GetEnum("nug-size", 2, nug_size_names, Array_Elems(nug_size_names));
#endif
	}
	return nug_size;
}

static void DoCreateWindow(int width, int height, int s);

void Nug_SetSize(int v)
{
	cc_string str = String_FromReadonly(nug_size_names[v]);

	Options_Set("nug-size", &str);
	nug_size = v;
	if (win >= 0 && in3d) {	/* (opened again that size: the game told) */
		DoCreateWindow(0, 0, scale);
		Event_RaiseVoid(&WindowEvents.Resized);
	}
}

static void DoCreateWindow(int width, int height, int s)
{
	int w, h;

	scale = s;
	DisplayInfo.ScaleX = DisplayInfo.ScaleY = s == 2 ? 0.5f : 1.0f;
	/* (the screen's most, under the menu bar and a title, else what's asked) */
	w = nug_screen_w - 16;
	h = nug_screen_h - 48;
	if (in3d && nug_size_wh[Nug_GetSize()][0]) {	/* (the game's: Small, Medium) */
		if (w > nug_size_wh[nug_size][0])
			w = nug_size_wh[nug_size][0];
		if (h > nug_size_wh[nug_size][1])
			h = nug_size_wh[nug_size][1];
	}
	if (s == 1) {
		if (w > width)
			w = width;
		if (h > height)
			h = height;
	}
	w &= ~15;			/* (whole words: the 1-bit rows) */
	h &= ~1;
	if (win >= 0 && w == win_w && h == win_h) {
		SetSize(w, h);
		return;
	}
	if (win >= 0)
		nug_close(win);
	win = nug_window(w, h, NUG_REDRAWS | NUG_DIRECT | NUG_ASK_CLOSE, "ClassiCube");
	if (win < 0)
		Process_Abort("Could not open a window");
	SetSize(w, h);
	Window_Main.Focused = true;
	Window_Main.Exists = true;
	Window_Main.UIScaleX = DEFAULT_UI_SCALE_X;
	Window_Main.UIScaleY = DEFAULT_UI_SCALE_Y;
	closing = 0;
}

void Window_Create2D(int width, int height) { in3d = false; DoCreateWindow(width, height, 1); }
void Window_Create3D(int width, int height) { in3d = true; DoCreateWindow(width, height, nug_half ? 2 : 1); }	/* (the world at half size or less: nugraster.inc's) */

void Window_Destroy(void)
{
	if (win >= 0)
		nug_close(win);
	win = -1;
}

void Window_SetTitle(const cc_string* title)
{
	char t[64];

	String_CopyToRawArray(t, title);
	if (win >= 0)
		nug_title(win, t);
}

void Clipboard_GetText(cc_string* value) { (void)value; }
void Clipboard_SetText(const cc_string* value) { (void)value; }

int Window_GetWindowState(void) { return WINDOW_STATE_NORMAL; }
cc_result Window_EnterFullscreen(void) { return ERR_NOT_SUPPORTED; }
cc_result Window_ExitFullscreen(void) { return 0; }
int Window_IsObscured(void) { return 0; }
void Window_Show(void) { }
void Window_SetSize(int width, int height) { (void)width, (void)height; }

void Window_RequestClose(void)
{
	closing = 1;
}

static void SetFocus(int on)
{
	if (Window_Main.Focused == on)
		return;
	Window_Main.Focused = on;
	if (!on)
		Input_Clear();
	Event_RaiseVoid(&WindowEvents.FocusChanged);
}

static int MouseBtn(void)
{
	int m = nug_mods();

	if (held_opt || (m & (NUG_MOD_ROPTION | NUG_MOD_LOPTION)))
		return CCMOUSE_R;
	if (held_cmd || (m & NUG_MOD_CMD))
		return CCMOUSE_M;
	return CCMOUSE_L;
}

static void Typed(const struct nug_event* e)
{
	int i;

	if (e->n >= 1 && e->key[0] == 27)	/* (an arrow's, a function key's) */
		return;
	for (i = 0; i < e->n; i++) {
		unsigned char c = (unsigned char)e->key[i];

		if (c >= 32 && c < 127)
			Event_RaiseInt(&InputEvents.Press, c);
	}
}

void Window_ProcessEvents(float delta)
{
	struct nug_event e;
	(void)delta;

	while (win >= 0 && nug_event(&e, 0) > 0) {
		switch (e.type) {
		case NUG_DOWN:
			if (e.win != win)
				break;
			SetFocus(1);
			if (!raw_on)
				Pointer_SetPosition(0, e.x / scale, e.y / scale);
			mouse_btn = MouseBtn();
			Input_SetPressed(mouse_btn);
			break;
		case NUG_UP:
			if (mouse_btn)
				Input_SetReleased(mouse_btn);
			mouse_btn = 0;
			break;
		case NUG_DRAG:
		case NUG_MOVE:
			if (e.win == win && !raw_on)
				Pointer_SetPosition(0, e.x / scale, e.y / scale);
			break;
		case NUG_KEY:
			if (e.win == win)
				Typed(&e);
			break;
		case NUG_SIZE:
			SetSize(e.x, e.y);
			Event_RaiseVoid(&WindowEvents.Resized);
			break;
		case NUG_EXPOSE:
			Event_RaiseVoid(&WindowEvents.RedrawNeeded);
			break;
		case NUG_CLOSED:
			closing = 1;
			break;
		case NUG_MENU:
			if (e.x == NUG_MQUIT)
				closing = 1;
			break;
		}
	}
	SetFocus(win >= 0 && nug_front(win));
	ReadKeys();
	if (closing) {
		closing = 0;
		Window_Main.Exists = false;
		Event_RaiseVoid(&WindowEvents.Closing);
	}
}

void Gamepads_PreInit(void) { }
void Gamepads_Init(void) { }
void Gamepads_Process(float delta) { (void)delta; }

static void Cursor_GetRawPos(int* x, int* y)
{
	if (win < 0 || !nug_pointer(win, x, y))
		*x = Pointers[0].x, *y = Pointers[0].y;
}

void Cursor_SetPosition(int x, int y) { (void)x, (void)y; }

static void Cursor_DoSetVisible(cc_bool visible) { (void)visible; }

static void ShowDialogCore(const char* title, const char* msg)
{
	Platform_LogConst(title);
	Platform_LogConst(msg);
}

cc_result Window_OpenFileDialog(const struct OpenFileDialogArgs* args) { (void)args; return ERR_NOT_SUPPORTED; }
cc_result Window_SaveFileDialog(const struct SaveFileDialogArgs* args) { (void)args; return ERR_NOT_SUPPORTED; }


/*########################################################################################################################*
*--------------------------------------------------------Timing-----------------------------------------------------------*
*#########################################################################################################################*/
/* (where a frame's time goes, each 5 s into ~/ClassiCube/timing.txt --
 * the world's drawing; the rest (its own work, the menus, the screen's too);
 * the world made big; the picture to the screen: to
 * know what's worth making faster) */
#include <time.h>
long long nug_prof[NUG_PROF_N];
long nug_cnt[NUG_CNT_N];
static const char* cnt_names[NUG_CNT_N] = { "quads (3D)", "polygons", " facing away", " under a pixel", " drawn", " their rows", " their pixels", "  (straight)", " quads off it", " pixels flat (C)", " textured (C)", " perspective" };
static long long prof_frames, prof_t0, prof_last;
static const char* prof_names[NUG_PROF_N] = { "the world", "the rest", "doubling", "to the screen",
	" chunks built", " game ticks", " 2D drawn" };

#include <signal.h>
#include <ucontext.h>
#include <sys/time.h>
#include <sys/resource.h>

/* (and where it is, each 10 ms of the processor's -- SIGPROF: the PC, into
 * ~/ClassiCube/pcs.txt with the rest, for classicube/profile.py) */
#define NPC 8192
static unsigned long pcs[NPC];
static unsigned pc_n[NPC];
static unsigned pc_lost, pc_total;

static void OnProf(int sig, siginfo_t* si, void* ctx)
{
#if defined(__powerpc__)	/* (glibc's: the registers through uc_regs, the PC gregs[32]) */
	unsigned long pc = (unsigned long)((ucontext_t*)ctx)->uc_mcontext.uc_regs->gregs[32];
#else
	unsigned long pc = (unsigned long)((ucontext_t*)ctx)->uc_mcontext.gregs[16];
#endif
	unsigned h = (unsigned)(pc >> 2) * 2654435761u >> 19, i;
	(void)sig, (void)si;

	pc_total++;
	for (i = 0; i < 16; i++, h = (h + 1) & (NPC - 1)) {
		if (pcs[h] == pc) {
			pc_n[h]++;
			return;
		}
		if (!pcs[h]) {
			pcs[h] = pc;
			pc_n[h] = 1;
			return;
		}
	}
	pc_lost++;
}

static void ProfStart(void)
{
	struct sigaction sa;
	struct itimerval it;

	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = OnProf;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigaction(SIGPROF, &sa, NULL);
	it.it_interval.tv_sec = 0, it.it_interval.tv_usec = 10000;
	it.it_value = it.it_interval;
	setitimer(ITIMER_PROF, &it, NULL);
}

/* (the program's functions: mksyms.py's, linked in the second time) */
extern const int nug_sym_n __attribute__((weak));
extern const unsigned long nug_sym_addr[] __attribute__((weak));
extern const char* const nug_sym_name[] __attribute__((weak));

static int SymOf(unsigned long pc)
{
	int lo = 0, hi = nug_sym_n - 1;

	if (!&nug_sym_n || !nug_sym_n || pc < nug_sym_addr[0])
		return -1;
	while (lo < hi) {
		int mid = (lo + hi + 1) / 2;

		if (nug_sym_addr[mid] <= pc)
			lo = mid;
		else
			hi = mid - 1;
	}
	return pc - nug_sym_addr[lo] < 0x40000 ? lo : -1;
}

/* the most sampled functions, into f: since the last */
static void ProfTop(FILE* f)
{
	static unsigned last[NPC];
	enum { TOP = 18 };
	int idx[TOP], cnt[TOP], i, j, k, n = 0, total = 0, other = 0;
	static int fsym[NPC], fn[NPC];
	int nf = 0;

	for (i = 0; i < NPC; i++) {
		int c = pc_n[i] - last[i], sy;

		if (!pcs[i] || c <= 0)
			continue;
		last[i] = pc_n[i];
		total += c;
		sy = SymOf(pcs[i]);
		if (sy < 0) {
			other += c;
			continue;
		}
		for (j = 0; j < nf && fsym[j] != sy; j++)
			;
		if (j == nf) {
			if (nf == NPC)
				continue;
			fsym[nf] = sy, fn[nf++] = 0;
		}
		fn[j] += c;
	}
	if (!total)
		return;
	for (k = 0; k < TOP; k++) {
		int best = -1;

		for (j = 0; j < nf; j++)
			if (fn[j] > 0 && (best < 0 || fn[j] > fn[best]))
				best = j;
		if (best < 0)
			break;
		idx[k] = fsym[best], cnt[k] = fn[best];
		fn[best] = -fn[best];
		n++;
	}
	for (j = 0; j < nf; j++)
		if (fn[j] < 0)
			fn[j] = -fn[j];
	fprintf(f, "where (%d samples):\n", total);
	for (k = 0; k < n; k++)
		fprintf(f, "  %3d%%  %s\n", cnt[k] * 100 / total, nug_sym_name[idx[k]]);
	if (other)
		fprintf(f, "  %3d%%  (libraries, the kernel's)\n", other * 100 / total);
}

static void ProfWritePCs(void)
{
	FILE* f = fopen("pcs.txt", "w");
	int i;

	if (!f)
		return;
	fprintf(f, "# %u samples, %u lost\n", pc_total, pc_lost);
	{	/* (where the program is: profile.py's base, the first of its own) */
		FILE* m = fopen("/proc/self/maps", "r");
		char l[256];

		while (m && fgets(l, sizeof(l), m))
			if (strstr(l, "ClassiCube")) {
				fprintf(f, "# map %s", l);
				break;
			}
		if (m)
			fclose(m);
	}
	for (i = 0; i < NPC; i++)
		if (pcs[i])
			fprintf(f, "%lx %u\n", pcs[i], pc_n[i]);
	fclose(f);
}

long long Nug_Micros(void)
{
	struct timespec t;

	static long long last, off;
	long long v;

	clock_gettime(CLOCK_MONOTONIC, &t);
	v = (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000 + off;
	/* (never back: QEMU's guest clock, its idle skipped, was seen to go
	 * back, the parts' times then negative -- on from where it was, not
	 * held there: held, a jump ahead and back stopped it for an hour) */
	if (v < last)
		off += last - v, v = last;
	last = v;
	return v;
}

static void ProfFrame(void)
{
	long long now = Nug_Micros();
	int i;

	static struct rusage ru0;

	if (!prof_t0) {
		prof_t0 = now;
		getrusage(RUSAGE_SELF, &ru0);
		ProfStart();
	}
	prof_frames++;
	if (now - prof_t0 >= 5000000) {
		FILE* f = fopen("timing.txt", "w");

		if (f) {
#if defined(__powerpc__)
			fputs("(the PowerPC 601's build)\n", f);
#elif defined(CC_BUILD_040)
			fputs("(the 68040's build)\n", f);
#else
			fputs("(the 68030's build)\n", f);
#endif
			fprintf(f, "%lld frames in %lld ms: %lld ms a frame\n", prof_frames,
				(now - prof_t0) / 1000, (now - prof_t0) / 1000 / prof_frames);
			for (i = 0; i < NUG_PROF_N; i++) {
				if (i == NUG_PROF_MAIN)	/* (the rest's parts, and the world's) */
					fputs(" of which:\n", f);
				fprintf(f, "  %-14s %6lld ms a frame\n", prof_names[i],
					nug_prof[i] / 1000 / prof_frames);
			}
			{
				struct rusage ru;

				getrusage(RUSAGE_SELF, &ru);
				/* (time_t 64 bits: each made a long for %ld) */
				fprintf(f, "  (the processor: %ld ms its own, %ld ms the kernel's for it)\n",
					(long)((ru.ru_utime.tv_sec - ru0.ru_utime.tv_sec) * 1000 +
					(ru.ru_utime.tv_usec - ru0.ru_utime.tv_usec) / 1000),
					(long)((ru.ru_stime.tv_sec - ru0.ru_stime.tv_sec) * 1000 +
					(ru.ru_stime.tv_usec - ru0.ru_stime.tv_usec) / 1000));
				fprintf(f, "  (page faults %ld, %ld from the disk; switches %ld waiting, %ld made to)\n",
					ru.ru_minflt - ru0.ru_minflt, ru.ru_majflt - ru0.ru_majflt,
					ru.ru_nvcsw - ru0.ru_nvcsw, ru.ru_nivcsw - ru0.ru_nivcsw);
				fprintf(f, "  (window %d x %d; frames to the screen %ld direct, %ld by the desktop)\n",
					win_w, win_h, frames_direct, frames_desk);
				frames_direct = frames_desk = 0;
				ru0 = ru;
			}
			fputs("a frame's 3D:\n", f);
			for (i = 0; i < NUG_CNT_N; i++)
				fprintf(f, "  %-15s %7ld\n", cnt_names[i], nug_cnt[i] / (long)prof_frames);
			ProfTop(f);
			fclose(f);
		}
		ProfWritePCs();
		memset(nug_prof, 0, sizeof(nug_prof));
		memset(nug_cnt, 0, sizeof(nug_cnt));
		prof_frames = 0;
		prof_t0 = now;
	}
	prof_last = now;
}


/*########################################################################################################################*
*------------------------------------------------------Framebuffer--------------------------------------------------------*
*#########################################################################################################################*/
void Window_AllocFramebuffer(struct Bitmap* bmp, int width, int height)
{
	bmp->scan0 = (BitmapCol*)Mem_Alloc(width * height, BITMAPCOLOR_SIZE, "window pixels");
	bmp->width = width;
	bmp->height = height;
	free(row8), free(row1), free(prev8);
	row8 = malloc((long)((win_w + 3) & ~3) * win_h + 16);	/* (rows a word apart: Nug_Row8's words) */
	prev8 = malloc((long)((win_w + 3) & ~3) * win_h + 16);	/* (what's on the screen: nug_pix8_diff's) */
	row1_words = (win_w + 15) / 16;
	row1 = malloc(row1_words * 2 * 2);	/* (two rows: a pixel's 2 x 2) */
}

/* a 32-bit color (B low, R at 16) to 15 bits */
#define C15(c)	((((c) >> 9) & 0x7C00) | (((c) >> 6) & 0x03E0) | (((c) >> 3) & 0x001F))

/* (the whole frame made 8-bit first, then to the screen at once: a row at
 * a time, each its own trip to the screen, was a frame seen painting down;
 * the 3D's pixels come in pairs, the same: a color's lookup kept) */
static void Draw8(Rect2D r, struct Bitmap* bmp)
{
	if (nug_direct(win) && nug_screen_depth() == 8)	/* (timing.txt's: the card written itself, or not) */
		frames_direct++;
	else
		frames_desk++;
	int x, y, k, s = scale, w = r.width * s, ws = (w + 3) & ~3;
	unsigned char* d0 = row8;

	for (y = r.y; y < r.y + r.height; y++) {
		const BitmapCol* src = Bitmap_GetRow(bmp, y) + r.x;
		unsigned char* d = d0;
		BitmapCol last = src[0] + 1;
		unsigned char v = 0;

		if (s == 1 && Nug_Row8(y, r.x, r.width, d0)) {	/* (the 8-bit world's: put together there) */
			d0 += ws;
			continue;
		}
		if (s == 2 && Nug_Row8(y, r.x, r.width, d0 + ws)) {	/* (so, then each pixel twice) */
			const unsigned char* q = d0 + ws;
			unsigned short* d2 = (unsigned short*)d;	/* (row8's rows long-aligned) */
			static unsigned short dbl[256];

			if (!dbl[255])
				for (x = 0; x < 256; x++)
					dbl[x] = (unsigned short)(x * 0x101);
			for (x = 0; x < r.width; x++)
				d2[x] = dbl[q[x]];
			memcpy(d0 + ws, d0, w);
			d0 += 2 * ws;
			continue;
		}
		for (x = 0; x < r.width; x++) {
			BitmapCol c = src[x];

			if (c != last)
				last = c, v = lut[C15(c)];
			if (s == 1)
				*d++ = v;
			else
				d[0] = d[1] = v, d += 2;
		}
		for (k = 1; k < s; k++)
			memcpy(d0 + k * ws, d0, w);
		d0 += s * ws;
	}
	/* (the whole window: only what changed sent -- the sky, the hand, the
	 * hotbar the same frame to frame, and the card's screen slow) */
	if (prev8 && r.x == 0 && r.y == 0 && w == win_w && r.height * s == win_h)
		nug_pix8_diff(win, 0, 0, w, win_h, row8, ws, prev8);
	else {
		int wsf = (win_w + 3) & ~3;

		nug_pix8(win, r.x * s, r.y * s, w, r.height * s, row8, ws);
		for (y = 0; prev8 && y < r.height * s; y++)	/* (what's there now) */
			memcpy(prev8 + (long)(r.y * s + y) * wsf + r.x * s, row8 + (long)y * ws, w);
	}
}

static void Draw1(Rect2D r, struct Bitmap* bmp)
{
	int y, k, s = scale;
	int x0 = r.x * s & ~15, x1 = (r.x + r.width) * s, words = (x1 - x0 + 15) / 16;

	for (y = r.y; y < r.y + r.height; y++) {
		const BitmapCol* src = Bitmap_GetRow(bmp, y);

		for (k = 0; k < s; k++) {
			int oy = y * s + k;
			const unsigned char* t = bayer[oy & 3];
			unsigned short* d = row1 + k * row1_words;
			unsigned short w = 0;
			int bit = 15, ox;

			for (ox = x0; ox < x0 + words * 16; ox++) {
				int sx = ox / s;
				int on = sx < bmp->width && lum[C15(src[sx])] < t[ox & 3];

				w |= on << bit;
				if (--bit < 0) {
					*d++ = w;
					w = 0;
					bit = 15;
				}
			}
		}
		nug_bits_stride(win, x0, y * s, words * 16, s, row1, row1_words, NUG_COPY);
	}
}

void Window_DrawFramebuffer(Rect2D r, struct Bitmap* bmp)
{
	if (win < 0 || !row8)
		return;
	if (r.x + r.width > bmp->width)
		r.width = bmp->width - r.x;
	if (r.y + r.height > bmp->height)
		r.height = bmp->height - r.y;
	if (r.width * scale > win_w)
		r.width = win_w / scale - r.x;
	if (r.height * scale > win_h)
		r.height = win_h / scale - r.y;
	if (r.width <= 0 || r.height <= 0)
		return;
	{
		long long t = Nug_Micros();

		if (color8)
			Draw8(r, bmp);
		else
			Draw1(r, bmp);
		nug_show();
		nug_prof[NUG_PROF_BLIT] += Nug_Micros() - t;
	}
	ProfFrame();
}

void Window_FreeFramebuffer(struct Bitmap* bmp)
{
	Mem_Free(bmp->scan0);
}

void OnscreenKeyboard_Open(struct OpenKeyboardArgs* args) { (void)args; }
void OnscreenKeyboard_SetText(const cc_string* text) { (void)text; }
void OnscreenKeyboard_Close(void) { }


/*########################################################################################################################*
*-------------------------------------------------------Raw mouse---------------------------------------------------------*
*#########################################################################################################################*/
void Window_EnableRawMouse(void)
{
	int dx, dy, down, presses;

	Input.RawMode = true;
	raw_on = 1;
	if (win >= 0)
		nug_capture(win, 1);
	nug_mouse(&dx, &dy, &down, &presses);	/* (the count started) */
	DisplayInfo.CursorVisible = false;
}

void Window_UpdateRawMouse(void)
{
	int dx, dy, down, presses;

	if (!raw_on)
		return;
	if (win >= 0 && !nug_captured(win) && nug_front(win))
		nug_capture(win, 1);	/* (taken back by the desktop meanwhile: again) */
	if (nug_mouse(&dx, &dy, &down, &presses) && (dx || dy))
		Event_RaiseRawMove(&PointerEvents.RawMoved, (float)dx, (float)dy);
}

void Window_DisableRawMouse(void)
{
	Input.RawMode = false;
	raw_on = 0;
	if (win >= 0)
		nug_capture(win, 0);
	DisplayInfo.CursorVisible = true;
}
#endif
