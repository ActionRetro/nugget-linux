# nugapp: the Nugget Linux desktop SDK

Write an app for nugdesk, the Nugget Linux desktop. The same app runs on the
Macintosh Plus and on the Lisa. It opens windows, draws in them with the
desktop's own fonts and fills, and gets the mouse and keys there.

```c
#include "nugapp.h"

int main(void)
{
	struct nug_event e;
	int win;

	if (nug_init() < 0)
		return 1;		/* not started by the desktop */
	win = nug_window(200, 80, 0, "Hello");
	nug_text(win, 10, 10, NUG_SYSTEM, NUG_TEXT_BLACK, "Hello, world", 12);
	while (nug_event(&e, -1) >= 0)
		if (e.type == NUG_CLOSED)
			break;
	return 0;
}
```

Build it in the project's container with `build-app.sh OUT hello.c`. That
compiles the app with the library (`nugapp.c`) and marks it as an app. To
install it, put the result in `/apps`, where it appears in the Apps menu.
Or put it on any disk, and double-click it to start it. On the Lisa, an
app on the ProFile is run from a copy in the RAM disk, and the copy is
deleted when the app quits. `scribble.c` is a complete example.

## How it works

The desktop starts the app with two pipes, and the app sends it drawing
commands (`nugproto.h`). The desktop keeps each window's picture, draws
the commands into it, and shows what changed. So:

- **Uncovered windows reappear at once.** A window that's uncovered or
  moved is drawn again from its picture, and the app isn't asked.
- **Drawing never waits.** Commands are buffered and sent in a batch when
  you call `nug_show()` or `nug_event()`, and nothing waits for an answer.
  On a 68000, round trips are what's slow.
- **Resizing clears the window.** After a resize the window's picture is
  white and you get `NUG_SIZE`. Draw everything again then.

Memory: a window's picture is 1 bit a pixel, which is 7 KB for 300 by 180.
The library has no stdio or malloc, so Scribble is 7 KB in all.

## The calls

| Call | |
|---|---|
| `nug_init()` | 0, or -1 if the desktop didn't start this program |
| `nug_window(w, h, flags, title)` | a window (`NUG_GROW`: a size box); returns its number |
| `nug_title(win, title)`, `nug_close(win)` | |
| `nug_fill(win, x0, y0, x1, y1, pat)` | `NUG_WHITE`, `NUG_BLACK`, `NUG_GRAY`, `NUG_INVERT`; x1, y1 just past the edge |
| `nug_frame(win, x0, y0, x1, y1)` | a black outline |
| `nug_text(win, x, y, font, color, s, n)` | `NUG_SYSTEM` (Chicago on the Plus, 6x11 on the Lisa), or `NUG_MONO` (6x13); see below |
| `nug_text_w(font, s, n)`, `nug_font_h(font)`, `nug_font_ascent(font)` | measuring, done locally (the widths come with the desktop's hello) |
| `nug_bits(win, x, y, w, h, bits, how)` | a bitmap, rows of (w + 15) / 16 16-bit words, 1 = black; `NUG_COPY`, `NUG_OR`, `NUG_CLEAR`, `NUG_XOR` |
| `nug_scroll(win, x0, y0, x1, y1, dx, dy)` | moves part of the window; dx a multiple of 8 |
| `nug_show()` | sends what's drawn so far |
| `nug_event(&e, timeout_ms)` | 1 for an event, 0 on timeout, -1 if the desktop has gone (quit) |
| `nug_fd()` | for `select()`, with your own files or sockets |
| `nug_screen_w`, `nug_screen_h` | 512 by 342 on the Plus, 720 by 364 on the Lisa |

Text colors: `NUG_TEXT_BLACK` and `NUG_TEXT_WHITE` draw the glyphs only.
The fixed font can also paint whole cells: `NUG_CELLS` (black on white)
and `NUG_CELLS_INVERSE` (white on black).

Events, in `struct nug_event`:

| Event | Fields |
|---|---|
| `NUG_DOWN` | `x`, `y`, `clicks` (2 for a double click) |
| `NUG_DRAG` | `x`, `y`: moved with the button held |
| `NUG_UP` | `x`, `y` |
| `NUG_KEY` | `key[0..n-1]`: arrows come as ESC [ A..D, as in a terminal |
| `NUG_SIZE` | `x` by `y`: the new size |
| `NUG_CLOSED` | its close box was clicked, and the window is gone |

Coordinates are the window's own, with 0, 0 at the content's top left.
`win` says which window an event is for. An app may have up to 4 windows,
and up to 3 apps can run at a time.

## Not yet

Menus of the app's own, the clipboard, and alerts.
