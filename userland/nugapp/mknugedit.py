#!/usr/bin/env python3
"""NugEdit as an app of its own: mknugedit.py NUGDESK.C OUT.C

Takes nugdesk.c's NugEdit (the Plus's built-in text editor) as it is, and
makes it an SDK app (nugapp.h) on nugedit-shim.h, which stands in for the
parts of nugdesk it uses. Run by lisa/mkrootfs.sh, so the two stay one
editor: a change to NugEdit in nugdesk.c is the app's too.

The changes, each a small one (each must match, or this stops):
- ne_paint draws through the shim (the desktop clips to what shows);
- a scroll moves the rows that stay with nug_scroll, not the framebuffer;
- the title through nug_title;
- the dialogs' disks: the RAM disk, the ProFile (pfs -s, the shim's), the
  Nugget disk;
- the caret doesn't blink (each blink is a row the desktop draws again);
- the shift state from /dev/tty0 (an app's fd 0 isn't the console);
- its windows ask before closing (NUG_ASK_CLOSE: "Save changes?");
- a main: events to the windows;
- its menus the menu bar's (the SDK's), not a strip in its window.
"""
import sys

src = open(sys.argv[1]).read()
a = src.index('/* ---- NugEdit: the text editor ---- */')
b = src.index('static void nugedit(void)\n{', a)
b = src.index('\n}\n', b) + 3
ne = src[a:b]


def rep(old, new):
    global ne
    if old not in ne:
        sys.exit('mknugedit: nugdesk.c\'s NugEdit has changed: not found:\n' + old[:200])
    ne = ne.replace(old, new, 1)


def between(start, end):
    i = ne.index(start)
    return ne[i:ne.index(end, i)]


rep('#ifdef EDITOR\n', '')
# its menus the menu bar's (nugedit-main.c: the SDK's), no strip of its own
rep('#define NE_MB\t18\t\t/* the menu strip, its line at the bottom */',
    '#define NE_MB\t1\t\t/* (the app: its menus the menu bar\'s, no strip) */')
# (the desktop's menu bar's names for it: the app has its own bar)
rep('static const char *const ne_bar[] = { "File", "Edit", NULL };\n', '')
rep(', .app = "NugEdit", .mnames = ne_bar };', ' };')
rep('\t/* the strip: File and Edit */\n\tif (NE_STRIP && r.y0 < y + NE_MB) {',
    '\t/* the strip: File and Edit (none: the menu bar\'s) */\n\tif (0) {')
rep('static struct ed *E;			/* the one being worked on */', '''static void ne_alert(const char *msg, const char *b0, const char *b1, const char *b2, int cancel,
		     void (*k)(int, int), int ctx);

static void alert(const char *msg, const char *b0, const char *b1, const char *b2)
{
	ne_alert(msg, b0, b1, b2, 0, NULL, 0);
}

static struct ed *E;			/* the one being worked on */''')
old = between('/* part of the window drawn again: straight, if nothing\'s in front of it */', '\n}\n') + '\n}\n'
rep(old, '''/* part of the window drawn again (the desktop draws only what shows) */
static void ne_paint(struct rect r)
{
	do_draw(EW, r);
}
''')
rep(between('			int m = k > 0 ? k : -k, y0 = EW->y + NE_TY, bytes = E->tw / 8, y;',
            '			if (E->caret_on && E->caret_row >= 0) {'),
    '''			int m = k > 0 ? k : -k, y0 = EW->y + NE_TY, bytes = E->tw / 8;

			/* (the rows that stay, moved by the desktop: whole bytes) */
			nug_scroll(EW->id, 0, y0, bytes * 8, y0 + E->rows * FH, 0, k * FH);
			if (k > 0) {
				memmove(&E->shown[m], &E->shown[0], (E->rows - m) * sizeof(E->shown[0]));
				for (r = 0; r < m; r++)
					E->shown[r].valid = 0;
			} else {
				memmove(&E->shown[0], &E->shown[m], (E->rows - m) * sizeof(E->shown[0]));
				for (r = E->rows - m; r < E->rows; r++)
					E->shown[r].valid = 0;
			}
''')
rep('''	strncpy(EW->title, base_name(), sizeof(EW->title) - 1);
	EW->title[sizeof(EW->title) - 1] = 0;
	if (!EW->tile)
		repaint(w_title(EW));''', '''	strncpy(EW->title, base_name(), sizeof(EW->title) - 1);
	EW->title[sizeof(EW->title) - 1] = 0;
	nug_title(EW->id, EW->title);''')
rep('''	for (d = 0; d < 2; d++)
		if (dicons[2 + d].state == VS_HFS) {
			strcpy(f->v[f->nv].name, dicons[2 + d].name);
			f->v[f->nv].drive = d;
			f->v[f->nv].locked = dicons[2 + d].locked;
			f->nv++;
		}''', '''	d = 0;
	if (profile_name(f->v[f->nv].name, sizeof(f->v[0].name), &f->v[f->nv].locked)) {
		f->v[f->nv].drive = 0;		/* (the ProFile: drive 0, pfs -s) */
		f->nv++;
	}''')
rep(between('	/* the caret blinks (in front) */', '\n}\n'),
    '''	/* (the caret doesn't blink: each blink would be a row drawn again,
	 * the desktop's work, twice a second) */''')
rep('''	return ioctl(0, TIOCLINUX, &c) == 0 ? (u8)c : 0;''', '''	static int fd = -2;

	if (fd == -2)
		fd = open("/dev/tty0", O_RDONLY);
	return fd >= 0 && ioctl(fd, TIOCLINUX, &c) == 0 ? (u8)c : 0;''')
rep('''	w->flags = WF_GROW | WF_KEYS;	/* (keys in bursts: typed, then drawn once) */
	w->icon = I_COUNT + WMI_NUGEDIT;''', '''	w->flags = WF_GROW | WF_ASK;	/* (its close box asks: "Save changes?") */''')
rep('''static void nugedit(void)
{
	nugedit_open(-1, NULL);
}''', open(__file__.replace('mknugedit.py', 'nugedit-main.c')).read())

open(sys.argv[2], 'w').write('''/*
 * NugEdit as an app of its own: made from nugdesk.c's NugEdit by
 * userland/nugapp/mknugedit.py (see there). Don't edit this: edit
 * nugdesk.c, or the shim (nugedit-shim.h), or nugedit-main.c.
 */
#include "nugedit-shim.h"

''' + ne)
