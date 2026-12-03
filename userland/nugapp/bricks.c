/*
 * Bricks: a ball, a paddle and a wall of bricks, for the desktop
 * (nugapp.h): an app of its own, which on the Lisa lives in the ProFile's
 * Games folder.
 *
 * Knock out the bricks with the ball, and keep it from going past the
 * paddle: the paddle follows the mouse (no button needed; no pointer over
 * the field while it's drawn on the screen itself), or the arrow keys, or
 * the two Option keys held (left, right); a click or Space sends the ball
 * off. Where it hits the
 * paddle sets its angle. Higher rows are worth more. A cleared wall comes
 * back, the ball a little faster. Three balls; P pauses, N starts again,
 * F shows the frames a second, A has it play itself (again: you play),
 * Command-Q and -W close.
 *
 * Drawn as it changes: each frame, only the ball, the paddle and a brick
 * that's hit (a frame is a few fills). In front, with nothing over it, it
 * draws on the screen itself (NUG_DIRECT: the desktop leases it the
 * window), a frame each tick; else through the desktop, the next frame
 * only once it has drawn the last (nug_sync): frames sent faster than
 * they're drawn queue up, and the screen -- and the keys and the mouse,
 * which the desktop brings -- fall seconds behind. The game moves by the clock, not by
 * frames, so it plays at the same speed however fast the drawing is.
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include "nugapp.h"

#define COLS	10
#define FRAME	40			/* ms a frame (the Lisa's tick) */
#define ROWS	6

static int win, fh, tall;
/* the field and what's in it, in pixels (set for the screen in main) */
static int fw = 404, fhh, fx = 8, fy, bw, bh, gapb = 2, wall_y, pw = 56, ph, py, ballw = 6, ballh;
static int ww, wh;

static unsigned char brick[ROWS][COLS];
static int left_n;
static long score, best;
static int lives, level, running, paused, over;

/* the ball and paddle: positions in 1/256 pixel */
static long bx, by, vx, vy;		/* (v: 1/256 pixel a millisecond) */
static long padx;			/* the paddle's left edge */
static int drawn_bx = -1, drawn_by, drawn_px = -1;
static int key_dir;			/* (an arrow held: the next frames move) */
static int show_fps, fps, frames;	/* (F: frames a second, shown) */
static int demo;			/* (A: it plays itself) */
static int in_flight;			/* (a frame sent, not yet on the screen) */
static long flight_t;			/* (when) */
static long fps_t;
static long key_until;

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* ---- drawing ---- */

static void text(int x, int y, const char *s, int color)
{
	nug_text(win, x, y, NUG_SYSTEM, color, s, strlen(s));
}

/* each row its own pattern: black at the top (the most points) */
static const unsigned char pats[ROWS][8] = {
	{ 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
	{ 0xee, 0xbb, 0xee, 0xbb, 0xee, 0xbb, 0xee, 0xbb },
	{ 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55 },
	{ 0xcc, 0xcc, 0x33, 0x33, 0xcc, 0xcc, 0x33, 0x33 },
	{ 0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22 },
	{ 0xff, 0x80, 0x80, 0x80, 0xff, 0x08, 0x08, 0x08 },
};

static void brick_box(int r, int c, int *x0, int *y0)
{
	*x0 = fx + gapb + c * (bw + gapb);
	*y0 = wall_y + r * (bh + gapb);
}

static void draw_brick(int r, int c)
{
	int x0, y0;

	brick_box(r, c, &x0, &y0);
	if (!brick[r][c]) {
		nug_fill(win, x0, y0, x0 + bw, y0 + bh, NUG_WHITE);
		return;
	}
	nug_fill_pat(win, x0, y0, x0 + bw, y0 + bh, pats[r]);
	nug_frame(win, x0, y0, x0 + bw, y0 + bh);
}

static char *num(char *s, long v)
{
	char t[12];
	int k = 0;

	if (!v)
		t[k++] = '0';
	for (; v; v /= 10)
		t[k++] = '0' + v % 10;
	while (k)
		*s++ = t[--k];
	*s = 0;
	return s;
}

static char shown_l[80], shown_r[48];	/* (what the status line shows now) */

static void draw_status(void)
{
	char s[80], r[48], *p;
	int y = (fy - fh) / 2, rx;

	p = num(strcpy(s, "Score ") + 6, score);
	p = num(strcpy(p, "  Balls ") + 8, lives);
	p = num(strcpy(p, "  Wall ") + 7, level);
	num(strcpy(p, "  Best ") + 7, best);
	if (over)
		strcpy(r, "Game over: N to play again");
	else if (paused)
		strcpy(r, "Paused: P goes on");
	else if (!running && !demo)
		strcpy(r, "Click or Space: go");
	else if (show_fps)
		strcpy(num(r, fps), " frames a second");
	else
		r[0] = 0;
	/* (only the half that changed: text is the desktop's slowest drawing) */
	rx = ww - fx - nug_text_w(NUG_SYSTEM, "Game over: N to play again", 26) - 4;
	if (strcmp(s, shown_l)) {
		nug_fill(win, 0, 0, rx, fy - 1, NUG_WHITE);
		text(fx, y, s, NUG_TEXT_BLACK);
		strcpy(shown_l, s);
	}
	if (strcmp(r, shown_r)) {
		nug_fill(win, rx, 0, ww, fy - 1, NUG_WHITE);
		if (r[0])
			text(ww - fx - nug_text_w(NUG_SYSTEM, r, strlen(r)), y, r, NUG_TEXT_BLACK);
		strcpy(shown_r, r);
	}
}

static void draw_paddle(void)
{
	int x = padx >> 8;

	if (drawn_px == x)
		return;
	if (drawn_px >= 0)
		nug_fill(win, drawn_px, py, drawn_px + pw, py + ph, NUG_WHITE);
	nug_fill(win, x, py, x + pw, py + ph, NUG_BLACK);
	drawn_px = x;
}

static void draw_ball(void)
{
	int x = bx >> 8, y = by >> 8;

	if (drawn_bx == x && drawn_by == y)
		return;
	if (drawn_bx >= 0)
		nug_fill(win, drawn_bx, drawn_by, drawn_bx + ballw, drawn_by + ballh, NUG_WHITE);
	nug_fill(win, x, y, x + ballw, y + ballh, NUG_BLACK);
	drawn_bx = x, drawn_by = y;
}

static void draw_all(void)
{
	int r, c;

	nug_fill(win, 0, 0, ww, wh, NUG_WHITE);
	nug_frame(win, fx - 1, fy - 1, fx + fw + 1, fy + fhh + 1);
	shown_l[0] = shown_r[0] = 1;	/* (both halves drawn again) */
	draw_status();
	for (r = 0; r < ROWS; r++)
		for (c = 0; c < COLS; c++)
			draw_brick(r, c);
	drawn_px = drawn_bx = -1;
	draw_paddle();
	draw_ball();
}

/* ---- the game ---- */

static void new_wall(void)
{
	memset(brick, 1, sizeof(brick));
	left_n = ROWS * COLS;
}

/* the ball on the paddle, waiting to go */
static void serve(void)
{
	running = 0;
	bx = padx + ((long)(pw - ballw) << 7);
	by = (long)(py - ballh) << 8;		/* (on it, touching) */
}

static long speed(void)			/* 1/256 pixel a ms, across */
{
	return 40 + level * 5;		/* (~0.16 px/ms: 160 px/s, then faster) */
}

static void launch(void)
{
	if (running || over || paused)
		return;
	running = 1;
	vx = (rand() & 1) ? speed() / 2 : -speed() / 2;
	vy = -(speed() * (tall ? 2 : 3)) / 3;	/* (the Lisa's tall pixels: fewer) */
}

static void new_game(void)
{
	score = 0;
	lives = 3;
	level = 1;
	over = paused = 0;
	new_wall();
	padx = (long)(fx + (fw - pw) / 2) << 8;
	serve();
}

static void lose_ball(void)
{
	nug_beep();
	lives--;
	if (lives <= 0) {
		over = 1;
		if (score > best)
			best = score;
	}
	serve();
	draw_status();
}

/* which row and column each pixel of the wall is in (-1: a gap), made
 * once: a 68000's 32-bit divide is a library call, ~300 cycles, and this
 * is asked four times a pixel the ball moves near the wall */
#define MAXFW	512
#define MAXWH	(ROWS * 16)
static signed char row_of[MAXWH], col_of[MAXFW];

static void make_tables(void)
{
	int i;

	for (i = 0; i < MAXWH; i++)
		row_of[i] = i < ROWS * (bh + gapb) && i % (bh + gapb) < bh ? i / (bh + gapb) : -1;
	for (i = 0; i < MAXFW; i++) {
		int k = i - gapb;

		col_of[i] = k >= 0 && k < COLS * (bw + gapb) && k % (bw + gapb) < bw ? k / (bw + gapb) : -1;
	}
}

/* the brick the point (x, y) is in, if any */
static int brick_at(int x, int y, int *r, int *c)
{
	int cy = y - wall_y, cx = x - fx;

	if (cy < 0 || cy >= MAXWH || cx < 0 || cx >= MAXFW)
		return 0;
	cy = row_of[cy];
	cx = col_of[cx];
	if (cy < 0 || cx < 0)
		return 0;
	*r = cy, *c = cx;
	return brick[cy][cx];
}

static int status_due;			/* (a hit: the score drawn soon, not each time) */

static void hit_brick(int r, int c)
{
	brick[r][c] = 0;
	left_n--;
	score += (ROWS - r) * 10;
	draw_brick(r, c);
	status_due = 1;
	if (!left_n) {			/* a new wall, a faster ball */
		level++;
		new_wall();
		/* (the ball off first: its erasing, after, would leave a hole
		 * in the new wall) */
		if (drawn_bx >= 0)
			nug_fill(win, drawn_bx, drawn_by, drawn_bx + ballw, drawn_by + ballh,
				 NUG_WHITE);
		drawn_bx = -1;
		for (r = 0; r < ROWS; r++)
			for (c = 0; c < COLS; c++)
				draw_brick(r, c);
		serve();
		draw_status();
	}
}

/* STEP ms of the ball (the tests only when it's reached a new pixel: a
 * 68000's divides are slow, and it's a new pixel ~1 step in 3) */
#define STEP	2
static int step(void)			/* 1: off the paddle (the frame ends there) */
{
	long nx = bx + vx * STEP, ny = by + vy * STEP;
	int x = nx >> 8, y = ny >> 8, r, c;

	if (x == (bx >> 8) && y == (by >> 8)) {
		bx = nx, by = ny;
		return 0;
	}

	if (x < fx) {
		nx = (long)fx << 8;
		vx = -vx;
	} else if (x + ballw > fx + fw) {
		nx = (long)(fx + fw - ballw) << 8;
		vx = -vx;
	}
	if (y < fy) {
		ny = (long)fy << 8;
		vy = -vy;
	}
	/* the paddle: bounced up, the angle from where it hit */
	if (vy > 0 && y + ballh >= py && y + ballh <= py + ph + 2 &&
	    x + ballw > (padx >> 8) && x < (padx >> 8) + pw) {
		long off = (long)(x + ballw / 2 - (padx >> 8)) * 2000 / pw - 1000;	/* -1000..1000 */
		long s = speed();

		vx = s * off / 1000;
		if (vx > -s / 4 && vx < s / 4)
			vx = vx < 0 ? -s / 4 : s / 4;
		vy = -(s * (tall ? 2 : 3)) / 3;
		ny = (long)(py - ballh) << 8;	/* (touching it) */
		bx = nx, by = ny;
		return 1;
	}
	/* the bricks: the corners of the ball where it's going (only near
	 * the wall) */
	if (y < wall_y + ROWS * (bh + gapb) && y + ballh > wall_y) {
		if (brick_at(x, y, &r, &c) || brick_at(x + ballw - 1, y, &r, &c) ||
		    brick_at(x, y + ballh - 1, &r, &c) || brick_at(x + ballw - 1, y + ballh - 1, &r, &c)) {
			int oy = by >> 8, x0, y0;

			brick_box(r, c, &x0, &y0);
			/* (from the side: across reversed; else up and down) */
			if (oy + ballh > y0 && oy < y0 + bh)
				vx = -vx;
			else
				vy = -vy;
			hit_brick(r, c);
			nx = bx, ny = by;	/* (back where it was: no going through) */
		}
	}
	bx = nx, by = ny;
	if ((by >> 8) + ballh >= fy + fhh)	/* (gone before it's over the edge) */
		lose_ball();
	return 0;
}

static void paddle_to(int x)		/* its middle at x */
{
	int l = x - pw / 2;

	if (l < fx)
		l = fx;
	if (l > fx + fw - pw)
		l = fx + fw - pw;
	padx = (long)l << 8;
	if (!running && !over)
		serve();
}

/* ---- the app ---- */

int main(void)
{
	struct nug_event e;
	long last, next = 0, carry = 0, t, status_t = 0;
	int i, r, opt_dir = 0;

	if (nug_init() < 0)
		return 1;
	fh = nug_font_h(NUG_SYSTEM);
	tall = nug_screen_h < nug_screen_w / 2 + 40;	/* (the Lisa's tall pixels) */
	bw = (fw - gapb) / COLS - gapb;
	fw = COLS * (bw + gapb) + gapb;
	bh = tall ? 8 : 12;
	ph = tall ? 4 : 6;
	ballh = tall ? 4 : 6;
	fy = fh + 10;
	fhh = tall ? 230 : 250;
	if (fy + fhh + 8 > nug_screen_h - 40)
		fhh = nug_screen_h - 40 - fy - 8;
	wall_y = fy + (tall ? 24 : 36);
	py = fy + fhh - ph - (tall ? 6 : 8);
	make_tables();
	ww = fx + fw + 8;
	wh = fy + fhh + 8;
	srand(time(NULL) ^ getpid());
	new_game();
	/* (the menu bar's File: New Game, its N key) */
	nug_item_keys(NUG_FILE, "New Game", 'N', "N");
	nug_item(NUG_FILE, "-", 0, 0);
	if ((win = nug_window(ww, wh, NUG_REDRAWS | NUG_DIRECT | NUG_MOVES | NUG_NOPOINTER,
			      "Bricks")) < 0)
		return 1;
	last = now_ms();
	t = last;
	for (;;) {
		/* (a frame each FRAME ms: wait only what's left of it, none if
		 * it's late -- a wait is rounded up to the clock's 40 ms ticks;
		 * the clock read once a frame: a system call is ~1 ms here) */
		long w = next - t;

		if (in_flight && running && !paused) {
			/* (the last frame's on its way: wait for it, asleep -- woken
			 * every frame to step the ball, this took the desktop's time
			 * and it drew a frame a second; given up on, if lost) */
			w = t - flight_t < 500 ? 500 - (t - flight_t) : 0;
			if (!w)
				in_flight = 0;
		}
		else if (w < 0 || w > FRAME) {
			/* (late: no wait -- but the desktop, if it's waiting for
			 * the processor, gets it first) */
			w = 0;
			sched_yield();
		}
		/* (nothing moving: wait for an event -- but in front, with the
		 * ball to serve, a frame at a time: an Option key held moves the
		 * paddle, and a key held says nothing) */
		if (!(running && !paused) && !key_dir && !demo &&
		    (paused || over || running || !nug_direct(win)))
			w = -1;
		r = nug_event(&e, w);
		if (r < 0)
			break;
		if (r > 0)
			switch (e.type) {
			case NUG_DOWN:
				paddle_to(e.x);
				if (e.y > fy)
					launch();
				break;
			case NUG_DRAG:
			case NUG_MOVE:		/* (the paddle follows the mouse) */
				if (!demo)
					paddle_to(e.x);
				break;
			case NUG_KEY:
				for (i = 0; i < e.n; i++) {
					char c = e.key[i];

					if (c == 033 && i + 2 < e.n && e.key[i + 1] == '[') {
						c = e.key[i + 2];
						i += 2;
						if (c == 'C' || c == 'D') {	/* (held: it repeats) */
							key_dir = c == 'C' ? 1 : -1;
							key_until = t + 160;
						}
					} else if (c == ' ')
						launch();
					else if (c == 'p' || c == 'P') {
						if (!over)
							paused = !paused;
						draw_status();
					} else if (c == 'n' || c == 'N') {
						new_game();
						draw_all();
					} else if (c == 'a' || c == 'A') {
						demo = !demo;
						launch();
					} else if (c == 'f' || c == 'F') {
						show_fps = !show_fps;
						draw_status();
					} else if (c == 'Q' - '@' || c == 'W' - '@')
						return 0;
				}
				if (!running)
					draw_status();
				break;
			case NUG_EXPOSE:
				nug_clip(win, e.x, e.y, e.x1, e.y1);
				draw_all();
				nug_clip_off();
				break;
			case NUG_DONE:
				if (e.x == 2)		/* (the last frame's drawn) */
					in_flight = 0;
				break;
			case NUG_CLOSED:
				return 0;
			}
		/* the time gone by: the game moved on that much (none while it
		 * waited for a key or a click: paused, or the ball not off) */
		t = now_ms();
		if (w < 0)
			last = t;
		if (t >= next)
			next = t + FRAME;
		opt_dir = 0;			/* the Options held: left, right */
		if (nug_direct(win) && !paused && !over) {
			int m = nug_mods();

			opt_dir = (m & NUG_MOD_ROPTION ? 1 : 0) - (m & NUG_MOD_LOPTION ? 1 : 0);
		}
		if (key_dir || opt_dir) {	/* an arrow: 0.3 px a ms while it repeats */
			padx += (t - last) * 77 * (key_dir ? key_dir : opt_dir);
			if (t > key_until)
				key_dir = 0;
			if ((padx >> 8) < fx)
				padx = (long)fx << 8;
			if ((padx >> 8) > fx + fw - pw)
				padx = (long)(fx + fw - pw) << 8;
			if (!running && !over)
				serve();
		}
		if (running && !paused) {
			long n = t - last + carry;

			if (n > 200)		/* (a long stall: not all at once) */
				n = 200;
			/* (a bounce off the paddle ends the frame there, the rest
			 * of the time the next frame's: else the ball's drawn
			 * where it got to after, above the paddle, and seems to
			 * bounce off the air) */
			for (; n >= STEP && running; n -= STEP)
				if (step()) {
					n -= STEP;
					break;
				}
			carry = n;
		}
		last = t;
		if (demo && running)		/* (the paddle under the ball) */
			paddle_to((bx >> 8) + ballw / 2 + (vx > 0 ? 6 : -6));
		else if (demo && !over)
			launch();
		if (t - fps_t >= 1000) {	/* (each second: the count) */
			fps = frames * 1000 / (t - fps_t);
			frames = 0;
			fps_t = t;
			if (show_fps && running)
				status_due = 1;
		}
		if (nug_direct(win))		/* (drawn on the screen itself: at once) */
			in_flight = 0;
		if (in_flight)			/* (not yet: the game goes on, unseen) */
			continue;
		draw_paddle();
		draw_ball();
		/* (the status line is ~60 characters for the desktop to draw:
		 * from hits, at most once a second) */
		if (status_due && t - status_t >= 1000) {
			draw_status();
			status_due = 0;
			status_t = t;
		}
		if (!nug_direct(win)) {
			nug_sync();
			in_flight = 1;
			flight_t = t;
		}
		frames++;
	}
	return 0;
}
