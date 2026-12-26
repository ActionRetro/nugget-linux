//
// FLTK's windows, events and screen on Nugget Linux's desktop (NugDesk),
// through its SDK (nugapp.h):
//
//  - a window of FLTK's a window of the desktop's (nug_window: framed, the
//    title its label; a size box if it can be resized; its close box only
//    asks: FL_CLOSE), its picture here (Fl_Nug.H); what a flush changed
//    sent as a bitmap (nug_bits_stride), a scroll as the desktop's own
//    (nug_scroll) and what came into view
//  - a menu, a tooltip, a window inside another: a picture laid over its
//    top window's (the desktop has no window without a frame), the menus
//    kept inside that window (menu_window_area)
//  - the desktop's events as FLTK's, from its fd in FLTK's own wait: the
//    button (Option-click the right one: a context menu; Command-click the
//    middle), the pointer's moves (NUG_MOVES), the keys (arrows as ESC [ A,
//    Command-letters as Control-letters, Option-letters as Alt-letters),
//    a resize, the close box; Quit and Edit's Cut, Copy, Paste and Select
//    All from the menu bar
//

#include "Fl_Nug.H"
extern "C" {
#include "nugpal8.h"
}
#include <FL/Fl.H>
#include <FL/platform.H>
#include <FL/fl_draw.H>
#include <FL/fl_utf8.h>
#include <FL/Fl_Tooltip.H>
#include <FL/Fl_RGB_Image.H>
#include "Fl_Screen_Driver.H"
#include "Fl_System_Driver.H"
#include "drivers/Unix/Fl_Unix_System_Driver.H"
#include "Fl_Sys_Menu_Bar_Driver.H"
#include <FL/Fl_Sys_Menu_Bar.H>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>
static int nug_trace = -1;
static double now_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define TRACE(...) do { if (nug_trace < 0) nug_trace = getenv("NUGFLTK_TRACE") != 0; \
  if (nug_trace) { fprintf(stderr, "%8.0f ", now_ms()); fprintf(stderr, __VA_ARGS__); } } while (0)

#include <signal.h>
#include <ucontext.h>
#ifdef __powerpc__
#include <asm/ptrace.h>
#endif
// (NUGFLTK_DOG=N: every N seconds, where the program is -- its pc, and what
// on its stack looks like a return into the program: for a hang in MAME)
extern "C" char __executable_start[], etext[];
static void dog(int, siginfo_t *, void *uc) {
#ifdef __m68k__
  greg_t *g = ((ucontext_t *)uc)->uc_mcontext.gregs;
  unsigned long *sp = (unsigned long *)g[15], pc = g[16];
#elif defined(__powerpc__)
  struct pt_regs *r = ((ucontext_t *)uc)->uc_mcontext.regs;
  unsigned long *sp = (unsigned long *)r->gpr[1], pc = r->nip;
#else
  unsigned long *sp = (unsigned long *)&uc, pc = 0;
#endif
  fprintf(stderr, "DOG pc %lx:", pc);
  for (int i = 0, k = 0; i < 2048 && k < 16; i++)
    if (sp[i] >= (unsigned long)__executable_start && sp[i] < (unsigned long)etext && !(sp[i] & 1)) {
      fprintf(stderr, " %lx", sp[i]);
      k++;
    }
  fprintf(stderr, "\n");
}
__attribute__((constructor)) static void dog_init() {
  const char *d = getenv("NUGFLTK_DOG");
  if (!d) return;
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_sigaction = dog;
  sa.sa_flags = SA_SIGINFO | SA_RESTART;
  sigaction(SIGALRM, &sa, 0);
  struct itimerval t;
  memset(&t, 0, sizeof(t));
  t.it_value.tv_sec = t.it_interval.tv_sec = atoi(d);
  setitimer(ITIMER_REAL, &t, 0);
}

extern Fl_Window *fl_xfocus, *fl_xmousewin;   // (Fl.cxx's: the windows with the keys, the pointer)

// (an app's own About box, its text: nugfltk_about(), if the app has one --
// the application menu's "About NAME...", nug_about's; else the SDK's own)
extern "C" const char *nugfltk_about(void) __attribute__((weak));

Window fl_window;                       // (each platform's own: the window drawn in)
NugWin *nug_wins;
static NugWin *nug_active;              // the top window events last came to
static int nug_up;                      // nug_init done
static int nodesk;                      // (NUGFLTK_NODESK: a test, no desktop -- the
                                        // pictures drawn, NUGFLTK_DUMP the top one's
                                        // written as a PBM at each flush)

static Fl_Nug_Graphics_Driver *gdrv() { return (Fl_Nug_Graphics_Driver *)fl_graphics_driver; }

NugWin *nug_win_of(const Fl_Window *w) {
  Fl_X *x = w ? Fl_X::flx(w) : 0;
  return x ? (NugWin *)x->xid : 0;
}

static NugWin *nug_win_num(int win) {
  for (NugWin *n = nug_wins; n; n = n->next)
    if (n->win == win) return n;
  return 0;
}

// a laid-over window's place in its host's picture
static void laid_at(NugWin *n, int *ox, int *oy) {
  Fl_Window *w = n->fl;
  if (w->parent()) {                    // (a window inside another: its offset in it)
    int x = 0, y = 0;
    for (Fl_Window *p = w; p->parent(); p = p->window()) { x += p->x(); y += p->y(); }
    *ox = x; *oy = y;
    return;
  }
  *ox = w->x() - n->host->fl->x();      // (a menu: on the screen, as its host is)
  *oy = w->y() - n->host->fl->y();
}

static void dump(NugBitmap *b, int win) {
  const char *f = getenv("NUGFLTK_DUMP");
  char p[256];
  if (f && strstr(f, "%d")) {           // (one file a window: its number for %d)
    snprintf(p, sizeof p, f, win);
    f = p;
  }
  FILE *o = f ? fopen(f, "wb") : 0;
  if (!o) return;
  if (b->pix) {                         // (in color: a PPM, the palette's colors)
    fprintf(o, "P6\n%d %d\n255\n", b->w, b->h);
    for (size_t i = 0; i < (size_t)b->w * b->h; i++) {
      int r, g, bl;
      pal8(b->pix[i], &r, &g, &bl);
      putc(r, o); putc(g, o); putc(bl, o);
    }
    fclose(o);
    return;
  }
  fprintf(o, "P4\n%d %d\n", b->w, b->h);
  for (int y = 0; y < b->h; y++)
    fwrite(b->bits + (size_t)y * b->stride, 1, (b->w + 7) / 8, o);
  fclose(o);
}

// what each window's picture was when last sent: what's sent is only what
// differs from it, its rows and words -- a part drawn again just the same
// isn't sent (Fl_Text_Display, typing at the end of a message, cleared
// all below its text again each key: 470 x 170 of white sent, and drawn
// by the desktop, a key)
static struct Shadow { NugWin *n; nugword *bits; int w, h, stride; unsigned char *pix; } shadows[32];
static bool push_all_of_it;     // (an expose: the desktop wants all of it)

static Shadow *shadow_of(NugWin *n) {
  NugBitmap *b = n->bm;
  Shadow *f = 0;
  for (int i = 0; i < 32; i++)
    if (shadows[i].n == n) { f = &shadows[i]; break; }
  if (!f)
    for (int i = 0; i < 32; i++)
      if (!shadows[i].n) { f = &shadows[i]; break; }
  if (!f) return 0;
  if (f->n != n || f->w != b->w || f->h != b->h || f->stride != b->stride || !f->pix != !b->pix) {
    free(f->bits);
    free(f->pix);
    f->bits = (nugword *)calloc((size_t)b->stride * b->h + 1, sizeof(nugword));
    f->pix = b->pix ? (unsigned char *)malloc((size_t)b->w * b->h) : 0;
    f->n = f->bits && (!b->pix || f->pix) ? n : 0;
    f->w = b->w; f->h = b->h; f->stride = b->stride;
    if (!f->bits) return 0;
    return 0;                   // (new: all of what's changed sent, then kept)
  }
  return f;
}

static void shadow_keep(NugWin *n, int y0, int y1, int w0, int w1) {
  for (int i = 0; i < 32; i++)
    if (shadows[i].n == n && shadows[i].bits) {
      NugBitmap *b = n->bm;
      if (b->pix && shadows[i].pix) {   // (in color: w0, w1 its pixels then)
        for (int y = y0; y < y1; y++)
          memcpy(shadows[i].pix + (size_t)y * b->w + w0, b->pix + (size_t)y * b->w + w0, w1 - w0);
        return;
      }
      for (int y = y0; y < y1; y++)
        memcpy(shadows[i].bits + (size_t)y * b->stride + w0, b->bits + (size_t)y * b->stride + w0,
               (w1 - w0) * sizeof(nugword));
      return;
    }
}

static void shadow_free(NugWin *n) {
  for (int i = 0; i < 32; i++)
    if (shadows[i].n == n) {
      free(shadows[i].bits); shadows[i].bits = 0; shadows[i].n = 0;
      free(shadows[i].pix); shadows[i].pix = 0;
    }
}

void nug_push(NugWin *n) {
  NugBitmap *b = n->bm;
  if (n->win < 0 || b->dx0 >= b->dx1) return;
  if (b->pix) {                 // (in color: the same, by its pixels; nug_pix8)
    int x0 = b->dx0, x1 = b->dx1 > b->w ? b->w : b->dx1, y0 = b->dy0, y1 = b->dy1 > b->h ? b->h : b->dy1;
    Shadow *sh = push_all_of_it ? 0 : shadow_of(n);
    if (sh && sh->pix) {
      int fy = -1, ly = -1, fx = x1, lx = x0 - 1;
      for (int y = y0; y < y1; y++) {
        const unsigned char *r = b->pix + (size_t)y * b->w, *o = sh->pix + (size_t)y * b->w;
        int a = x0, z = x1 - 1;
        while (a <= z && r[a] == o[a]) a++;
        if (a > z) continue;
        while (z > a && r[z] == o[z]) z--;
        if (fy < 0) fy = y;
        ly = y;
        if (a < fx) fx = a;
        if (z > lx) lx = z;
      }
      if (fy < 0) { b->dx0 = b->dx1 = 0; return; }
      x0 = fx; x1 = lx + 1; y0 = fy; y1 = ly + 1;
    }
    shadow_keep(n, y0, y1, x0, x1);
    TRACE("push8 %d: %d,%d %dx%d\n", n->win, x0, y0, x1 - x0, y1 - y0);
    if (nodesk) { dump(b, n->win); b->dx0 = b->dx1 = 0; return; }
    if (x1 > x0 && y1 > y0)
      nug_pix8(n->win, x0, y0, x1 - x0, y1 - y0, b->pix + (size_t)y0 * b->w + x0, b->w);
    b->dx0 = b->dx1 = 0;
    return;
  }
  {                             // (only what differs from what was sent)
    int w0 = b->dx0 >> 4, w1 = (b->dx1 + 15) >> 4, y0 = b->dy0, y1 = b->dy1;
    if (w1 > b->stride) w1 = b->stride;
    Shadow *sh = push_all_of_it ? 0 : shadow_of(n);
    if (sh) {
      int fy = -1, ly = -1, fw = w1, lw = w0 - 1;
      for (int y = y0; y < y1; y++) {
        const nugword *r = b->bits + (size_t)y * b->stride, *o = sh->bits + (size_t)y * b->stride;
        int a = w0, z = w1 - 1;
        while (a <= z && r[a] == o[a]) a++;
        if (a > z) continue;
        while (z > a && r[z] == o[z]) z--;
        if (fy < 0) fy = y;
        ly = y;
        if (a < fw) fw = a;
        if (z > lw) lw = z;
      }
      if (fy < 0) { b->dx0 = b->dx1 = 0; return; }      // (all as it was)
      b->dy0 = fy; b->dy1 = ly + 1;
      b->dx0 = fw * 16; b->dx1 = (lw + 1) * 16;
      if (b->dx1 > b->w) b->dx1 = b->w;
      w0 = fw; w1 = lw + 1; y0 = fy; y1 = ly + 1;
    }
    shadow_keep(n, y0, y1, w0, w1);
  }
  TRACE("push %d: %d,%d %dx%d\n", n->win, b->dx0, b->dy0, b->dx1 - b->dx0, b->dy1 - b->dy0);
  if (nodesk) { dump(b, n->win); b->dx0 = b->dx1 = 0; return; }
  int x0 = b->dx0 & ~15, x1 = (b->dx1 + 15) & ~15;
  if (x1 > b->stride * 16) x1 = b->stride * 16;
  nug_bits_stride(n->win, x0, b->dy0, x1 - x0, b->dy1 - b->dy0,
                  b->bits + (size_t)b->dy0 * b->stride + (x0 >> 4), b->stride, NUG_COPY);
  b->dx0 = b->dx1 = 0;
}

static void nug_menus_send();
void nug_push_all() {
  nug_menus_send();
  // what's laid over a host's changes: laid on it again
  for (NugWin *n = nug_wins; n; n = n->next) {
    if (n->win >= 0 || !n->host || !n->fl->visible()) continue;
    NugBitmap *h = n->host->bm, *b = n->bm;
    int ox, oy;
    laid_at(n, &ox, &oy);
    if (h->dx0 < h->dx1 && ox < h->dx1 && oy < h->dy1 && ox + b->w > h->dx0 && oy + b->h > h->dy0)
      nug_dirty(b, 0, 0, b->w, b->h);
  }
  // (the last laid first in the list: laid in the order they came)
  NugWin *laid[32];
  int nl = 0;
  for (NugWin *n = nug_wins; n && nl < 32; n = n->next)
    if (n->win < 0 && n->host && n->fl->visible()) laid[nl++] = n;
  while (nl--) {
    NugWin *n = laid[nl];
    NugBitmap *b = n->bm;
    if (b->dx0 >= b->dx1) continue;
    int ox, oy;
    laid_at(n, &ox, &oy);
    nug_blit(n->host->bm, ox + b->dx0, oy + b->dy0, b, b->dx0, b->dy0, b->dx1 - b->dx0, b->dy1 - b->dy0);
    b->dx0 = b->dx1 = 0;
  }
  for (NugWin *n = nug_wins; n; n = n->next)
    if (n->win >= 0) nug_push(n);
  if (!nodesk) nug_show();
}

// ---- the window driver ----

void Fl_Nug_Window_Driver::makeWindow() {
  TRACE("makeWindow %dx%d\n", pWindow->w(), pWindow->h());
  Fl_Group::current(0);
  NugWin *n = new NugWin;
  memset(n, 0, sizeof(*n));
  n->fl = pWindow;
  n->win = -1;
  int laid = pWindow->parent() || pWindow->override() || pWindow->menu_window() ||
             pWindow->tooltip_window();
  if (laid) {
    n->host = pWindow->parent() ? nug_win_of(pWindow->top_window()) : nug_active;
    if (!n->host)
      for (NugWin *t = nug_wins; t && !n->host; t = t->next) if (t->win >= 0) n->host = t;
    if (!n->host) { delete n; return; }
  } else {
    int X, Y, W, H;
    Fl::screen_driver()->screen_work_area(X, Y, W, H, 0);
    int w = pWindow->w(), h = pWindow->h();
    if (w > W) w = W;
    if (h > H) h = H;
    if (w != pWindow->w() || h != pWindow->h()) pWindow->size(w, h);
    int flags = NUG_MOVES | NUG_ASK_CLOSE | (is_resizable() ? NUG_GROW : 0);
    const char *t = pWindow->label();
    static int fake;
    n->win = nodesk ? 100 + fake++ : nug_window(w, h, flags, t ? t : "");
    if (n->win < 0) { delete n; Fl::error("no more windows"); return; }
    int mw = 0, mh = 0;
    pWindow->get_size_range(&mw, &mh);
    if (is_resizable() && mw > 0 && !nodesk) nug_min_size(n->win, mw, mh > 0 ? mh : 40);
  }
  n->bm = nug_bitmap_new(pWindow->w(), pWindow->h());
  n->next = nug_wins;
  nug_wins = n;

  Fl_X *xp = new Fl_X;
  xp->xid = (fl_uintptr_t)n;
  xp->w = pWindow;
  xp->region = 0;
  flx(xp);
  xp->next = Fl_X::first;
  Fl_X::first = xp;
  wait_for_expose_value = 0;
  if (pWindow->modal()) Fl::modal_ = pWindow;
  pWindow->set_visible();
  pWindow->redraw();
  pWindow->handle(Fl::e_number = FL_SHOW);
  if (!laid) {
    nug_active = n;
    Fl::handle(FL_FOCUS, pWindow);
  }
}

void Fl_Nug_Window_Driver::take_focus() {
  if (shown() && !pWindow->parent()) Fl::handle(FL_FOCUS, pWindow);
}

void Fl_Nug_Window_Driver::flush() {
  if (!pWindow->damage()) return;
  double t = now_ms();
  int d = pWindow->damage();
  Fl_Window_Driver::flush();
  TRACE("flush %p %dx%d damage %x: %.0f ms\n", (void *)pWindow, pWindow->w(), pWindow->h(), d, now_ms() - t);
}

void Fl_Nug_Window_Driver::make_current() {
  NugWin *n = nug_win_of(pWindow);
  if (!n) return;
  fl_window = (Window)n;
  gdrv()->target(n->bm);
}

void Fl_Nug_Window_Driver::show() {
  if (!shown()) {
    fl_open_display();
    makeWindow();
  } else {
    Fl::handle(FL_SHOW, pWindow);
  }
}

void Fl_Nug_Window_Driver::resize(int X, int Y, int W, int H) {
  int sized = W != w() || H != h();
  NugWin *n = nug_win_of(pWindow);
  int ox = 0, oy = 0, ow = 0, oh = 0;
  if (n && n->win < 0 && n->host) { laid_at(n, &ox, &oy); ow = n->bm->w; oh = n->bm->h; }
  if (sized) pWindow->Fl_Group::resize(X, Y, W, H);
  else { x(X); y(Y); }
  if (!n) return;
  if (n->win < 0 && n->host)            // (laid over: where it was drawn again)
    n->host->fl->damage(FL_DAMAGE_EXPOSE, ox, oy, ow, oh);
  if (sized) {
    nug_bitmap_size(n->bm, W, H);
    pWindow->redraw();
  } else if (n->win < 0) {
    nug_dirty(n->bm, 0, 0, n->bm->w, n->bm->h);   // (laid again where it is now)
  }
}

void Fl_Nug_Window_Driver::label(const char *name, const char *) {
  NugWin *n = nug_win_of(pWindow);
  if (n && n->win >= 0 && !nodesk) nug_title(n->win, name ? name : "");
}

void Fl_Nug_Window_Driver::hide() {
  NugWin *n = nug_win_of(pWindow);
  Fl_X *ip = Fl_X::flx(pWindow);
  if (hide_common()) return;
  if (ip->region) { Fl_Graphics_Driver::default_driver().XDestroyRegion(ip->region); ip->region = 0; }
  if (n) {
    if (n->win >= 0 && !nodesk) nug_close(n->win);
    else if (n->host && n->host->fl->shown()) {
      int ox, oy;
      laid_at(n, &ox, &oy);
      n->host->fl->damage(FL_DAMAGE_EXPOSE, ox, oy, n->bm->w, n->bm->h);
    }
    for (NugWin **pp = &nug_wins; *pp; pp = &(*pp)->next)
      if (*pp == n) { *pp = n->next; break; }
    for (NugWin *t = nug_wins; t; t = t->next)         // (what was laid on it)
      if (t->host == n) t->host = 0;
    if (nug_active == n) {
      nug_active = 0;
      for (NugWin *t = nug_wins; t; t = t->next) if (t->win >= 0) { nug_active = t; break; }
    }
    shadow_free(n);
    nug_bitmap_free(n->bm);
    delete n;
  }
  delete ip;
}

void Fl_Nug_Window_Driver::size_range() {
  Fl_Window_Driver::size_range();
  NugWin *n = nug_win_of(pWindow);
  int mw = 0, mh = 0;
  pWindow->get_size_range(&mw, &mh);
  if (n && n->win >= 0 && mw > 0 && !nodesk) nug_min_size(n->win, mw, mh > 0 ? mh : 40);
}

void Fl_Nug_Window_Driver::menu_window_area(int &X, int &Y, int &W, int &H, int) {
  // (inside the window the menu's laid over)
  NugWin *h = nug_active;
  if (!h) { Fl::screen_driver()->screen_work_area(X, Y, W, H, 0); return; }
  X = h->fl->x(); Y = h->fl->y(); W = h->fl->w(); H = h->fl->h();
}

// fl_scroll: moved here, and on the desktop (its own copy moved: only
// what's come into view sent), when it can (whole bytes across)
int Fl_Nug_Window_Driver::scroll(int src_x, int src_y, int src_w, int src_h, int dest_x, int dest_y,
                                 void (*)(void *, int, int, int, int), void *) {
  NugWin *n = nug_win_of(pWindow);
  if (!n) return 1;
  NugBitmap *b = n->bm;
  int dx = dest_x - src_x, dy = dest_y - src_y;
  int on_desk = n->win >= 0 && !(dx & 7) && !nodesk;
  if (on_desk) nug_push(n);             // (what's changed first: the desktop's copy as ours)
  int saved0 = b->dx0, saved1 = b->dx1, sy0 = b->dy0, sy1 = b->dy1;
  nug_blit(b, dest_x, dest_y, b, src_x, src_y, src_w, src_h);
  if (on_desk) {
    b->dx0 = saved0; b->dx1 = saved1; b->dy0 = sy0; b->dy1 = sy1;
    int x0 = dx < 0 ? dest_x : src_x, y0 = dy < 0 ? dest_y : src_y;
    nug_scroll(n->win, x0, y0, x0 + src_w + abs(dx), y0 + src_h + abs(dy), dx, dy);
  }
  return 0;
}

// ---- the screen driver ----

Fl_Nug_Screen_Driver::Fl_Nug_Screen_Driver() {
  num_screens = 1;
}

void Fl_Nug_Screen_Driver::init() { num_screens = 1; }

int Fl_Nug_Screen_Driver::w() { return nug_screen_w > 0 ? nug_screen_w : 512; }
int Fl_Nug_Screen_Driver::h() { return nug_screen_h > 0 ? nug_screen_h : 342; }

void Fl_Nug_Screen_Driver::screen_xywh(int &X, int &Y, int &W, int &H, int) {
  X = 0; Y = 0; W = w(); H = h();
}

void Fl_Nug_Screen_Driver::screen_work_area(int &X, int &Y, int &W, int &H, int) {
  // (the menu bar's 20, a window's frame: its title 19, the edges)
  X = 0; Y = 0; W = w() - 4; H = h() - 20 - 19 - 4;
}

void Fl_Nug_Screen_Driver::beep(int) { nug_beep(); }

void Fl_Nug_Screen_Driver::flush() { nug_push_all(); }

void Fl_Nug_Screen_Driver::grab(Fl_Window *win) { Fl::grab_ = win; }

void Fl_Nug_Screen_Driver::get_system_colors() {
  // (the Mac's: black on white)
  Fl::background(255, 255, 255);
  Fl::foreground(0, 0, 0);
  Fl::background2(255, 255, 255);
  Fl::set_color(FL_SELECTION_COLOR, 0, 0, 0);
  Fl::set_color(FL_INACTIVE_COLOR, 128, 128, 128);
}

int Fl_Nug_Screen_Driver::compose(int &del) {
  // (as Wayland's: a Command- or Option-key, an arrow, Tab, Return... are
  // keys, not text)
  unsigned char ascii = (unsigned char)Fl::e_text[0];
  del = 0;
  if ((Fl::e_state & (FL_ALT | FL_META | FL_CTRL)) && ascii < 128) return 0;
  int k = Fl::e_keysym;
  if ((k >= FL_Shift_L && k <= FL_Alt_R) || (k >= FL_Home && k <= FL_Num_Lock) ||
      (k >= FL_F && k <= FL_F_Last) || k == FL_Tab || k == FL_Enter || k == FL_Escape ||
      k == FL_BackSpace || k == FL_Delete)
    return 0;
  if (!Fl::e_length || ascii <= 31 || ascii == 127) return 0;
  return 1;
}

Fl_RGB_Image *Fl_Nug_Screen_Driver::read_win_rectangle(int X, int Y, int w, int h, Fl_Window *win,
                                                       bool, bool *did) {
  if (did) *did = false;
  NugBitmap *b = 0;
  if (win) { NugWin *n = nug_win_of(win); if (n) b = n->bm; }
  else b = gdrv()->dst;
  if (!b || w <= 0 || h <= 0) return 0;
  uchar *d = new uchar[(size_t)w * h * 3];
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int px = X + x, py = Y + y, v = 255;
      uchar *p = d + ((size_t)y * w + x) * 3;
      if (b->pix) {                     // (in color: the palette's)
        int r = 255, g = 255, bl = 255;
        if (px >= 0 && py >= 0 && px < b->w && py < b->h) pal8(b->pix[(size_t)py * b->w + px], &r, &g, &bl);
        p[0] = (uchar)r; p[1] = (uchar)g; p[2] = (uchar)bl;
        continue;
      }
      if (px >= 0 && py >= 0 && px < b->w && py < b->h &&
          (b->bits[(size_t)py * b->stride + (px >> 4)] & (0x8000 >> (px & 15)))) v = 0;
      p[0] = p[1] = p[2] = (uchar)v;
    }
  Fl_RGB_Image *img = new Fl_RGB_Image(d, w, h, 3);
  img->alloc_array = 1;
  return img;
}

int Fl_Nug_Screen_Driver::get_mouse(int &x, int &y) {
  x = Fl::e_x_root; y = Fl::e_y_root;
  return 0;
}

static void nug_fd_cb(int, void *) { Fl_Nug_Screen_Driver::events(); }

void Fl_Nug_Screen_Driver::open_display_platform() {
  if (nug_up) return;
  if (getenv("NUGFLTK_NODESK")) {      // (a test: no desktop, nothing shown)
    nug_up = 1;
    nodesk = 1;
    nug_c8 = getenv("NUGFLTK_C8") != 0;
    nug_screen_w = nug_c8 ? 640 : 512; nug_screen_h = nug_c8 ? 480 : 342;
    get_system_colors();
    return;
  }
  if (nug_init() < 0) {
    Fl::fatal("not started by the desktop (NugDesk)");
    return;
  }
  nug_up = 1;
  nug_c8 = nug_colors() == 256 || getenv("NUGFLTK_C8");        // (the color Macs': in color)
  if (nugfltk_about) nug_about(nugfltk_about());
  nug_item_enable(NUG_MCUT, 1);
  nug_item_enable(NUG_MCOPY, 1);
  nug_item_enable(NUG_MPASTE, 1);
  nug_item_enable(NUG_MSELALL, 1);
  Fl::add_fd(nug_fd(), FL_READ, nug_fd_cb);
  Fl_Tooltip::disable();                // (a window laid over for each: not worth it)
  get_system_colors();
}

void Fl_Nug_Screen_Driver::offscreen_size(Fl_Offscreen o, int &width, int &height) {
  NugBitmap *b = (NugBitmap *)o;
  width = b ? b->w : 0; height = b ? b->h : 0;
}

int Fl_Nug_Screen_Driver::poll_or_select_with_delay(double time_to_wait) {
  nug_push_all();
  if (!nodesk && nug_queued()) { events(); return 1; }
  return Fl_Unix_Screen_Driver::poll_or_select_with_delay(time_to_wait);
}

int Fl_Nug_Screen_Driver::poll_or_select() {
  if (!nodesk && nug_queued()) return 1;
  return Fl_Unix_Screen_Driver::poll_or_select();
}

// ---- the clipboard: our own (the desktop's text fields keep theirs) ----

static char *clip_[2];
static int clip_len_[2];

void Fl_Nug_Screen_Driver::copy(const char *stuff, int len, int clipboard, const char *type) {
  if (!stuff || len < 0 || strcmp(type, Fl::clipboard_plain_text)) return;
  int c = clipboard ? 1 : 0;
  free(clip_[c]);
  clip_[c] = (char *)malloc(len + 1);
  memcpy(clip_[c], stuff, len);
  clip_[c][len] = 0;
  clip_len_[c] = len;
  if (clipboard >= 2) copy(stuff, len, 0, type);
}

void Fl_Nug_Screen_Driver::paste(Fl_Widget &receiver, int clipboard, const char *type) {
  int c = clipboard ? 1 : 0;
  if (strcmp(type, Fl::clipboard_plain_text)) return;
  Fl::e_text = clip_[c] ? clip_[c] : (char *)"";
  Fl::e_length = clip_[c] ? clip_len_[c] : 0;
  Fl::e_clipboard_type = Fl::clipboard_plain_text;
  receiver.handle(FL_PASTE);
}

int Fl_Nug_Screen_Driver::clipboard_contains(const char *type) {
  return !strcmp(type, Fl::clipboard_plain_text) && clip_[1] && clip_len_[1];
}

// ---- keys held: what the last keys and the modifiers say ----

static int last_key;
int Fl_Nug_Screen_Driver::event_key(int k) {
  if (k == FL_Shift_L || k == FL_Shift_R) return Fl::e_state & FL_SHIFT;
  if (k == FL_Control_L || k == FL_Control_R) return Fl::e_state & FL_CTRL;
  if (k == FL_Alt_L || k == FL_Alt_R) return Fl::e_state & FL_ALT;
  if (k > FL_Button && k <= FL_Button + 3) return Fl::e_state & (FL_BUTTON1 << (k - FL_Button - 1));
  return k == last_key;
}
int Fl_Nug_Screen_Driver::get_key(int k) { return event_key(k); }

// ---- the desktop's events as FLTK's ----

static int mods_state() {
  int m = nug_mods(), s = 0;
  if (m & NUG_MOD_SHIFT) s |= FL_SHIFT;
  if (m & NUG_MOD_CMD) s |= FL_CTRL;
  if (m & (NUG_MOD_LOPTION | NUG_MOD_ROPTION)) s |= FL_ALT;
  return s;
}

static int press_button;                // which FLTK button the press is
static int press_x, press_y;

static void mouse(NugWin *top, int type, int ex, int ey, int clicks) {
  Fl_Window *w = top->fl;
  int rx = w->x() + ex, ry = w->y() + ey;
  Fl_Window *t = w;
  for (NugWin *n = nug_wins; n; n = n->next)          // (a menu there: it, the newest first)
    if (n->host == top && n->win < 0 && !n->fl->parent() && n->fl->visible() &&
        rx >= n->fl->x() && ry >= n->fl->y() && rx < n->fl->x() + n->fl->w() && ry < n->fl->y() + n->fl->h()) {
      t = n->fl;
      break;
    }
  TRACE("mouse %d %d,%d\n", type, rx, ry);
  Fl::e_x_root = rx; Fl::e_y_root = ry;
  Fl::e_x = rx - t->x(); Fl::e_y = ry - t->y();
  Fl::e_state = (Fl::e_state & FL_BUTTONS) | mods_state();
  if (fl_xmousewin != w && type != NUG_UP) Fl::handle(FL_ENTER, w);
  switch (type) {
  case NUG_DOWN: {
    int m = nug_mods();
    press_button = m & (NUG_MOD_LOPTION | NUG_MOD_ROPTION) ? 3 : 1;
    if (press_button == 3) Fl::e_state &= ~FL_ALT;
    Fl::e_state |= FL_BUTTON(press_button);
    Fl::e_keysym = FL_Button + press_button;
    Fl::e_is_click = 1;
    Fl::e_clicks = clicks > 1 ? clicks - 1 : 0;
    press_x = rx; press_y = ry;
    Fl::e_dx = Fl::e_dy = 0;
    if (nug_active != top || fl_xfocus != w) { nug_active = top; Fl::handle(FL_FOCUS, w); }
    Fl::handle(FL_PUSH, t);
    break;
  }
  case NUG_UP:
    Fl::e_state &= ~FL_BUTTONS;
    Fl::e_keysym = FL_Button + (press_button ? press_button : 1);
    Fl::handle(FL_RELEASE, t);
    break;
  case NUG_DRAG:
  case NUG_MOVE:
    if (abs(rx - press_x) + abs(ry - press_y) > 3) Fl::e_is_click = 0;
    Fl::handle(type == NUG_DRAG ? FL_DRAG : FL_MOVE, t);
    break;
  }
}

static char key_text[16];

static void key(NugWin *top, int sym, const char *text, int len, int state) {
  if (len > 15) len = 15;
  memcpy(key_text, text, len);
  key_text[len] = 0;
  Fl::e_keysym = Fl::e_original_keysym = sym;
  Fl::e_text = key_text;
  Fl::e_length = len;
  Fl::e_state = (Fl::e_state & FL_BUTTONS) | state;
  last_key = sym;
  Fl_Window *w = top ? top->fl : (Fl_Window *)fl_xfocus;
  if (!w) return;
  Fl::handle(FL_KEYBOARD, w);
  key_text[0] = 0;
  Fl::e_length = 0;
  Fl::handle(FL_KEYUP, w);
  last_key = 0;
}

static void keys(NugWin *top, const char *s, int n) {
  int i = 0, base = mods_state() & FL_SHIFT;
  while (i < n) {
    unsigned char c = s[i];
    if (c == 033 && i + 1 < n && (s[i + 1] == '[' || s[i + 1] == 'O')) {   // (ESC [ ...)
      int j = i + 2, num = 0;
      while (j < n && s[j] >= '0' && s[j] <= '9') num = num * 10 + s[j++] - '0';
      char f = j < n ? s[j] : 0;
      int sym = 0;
      switch (f) {
      case 'A': sym = FL_Up; break;
      case 'B': sym = FL_Down; break;
      case 'C': sym = FL_Right; break;
      case 'D': sym = FL_Left; break;
      case 'H': sym = FL_Home; break;
      case 'F': sym = FL_End; break;
      case '~': sym = num == 1 || num == 7 ? FL_Home : num == 4 || num == 8 ? FL_End :
                      num == 2 ? FL_Insert : num == 3 ? FL_Delete : num == 5 ? FL_Page_Up :
                      num == 6 ? FL_Page_Down : 0; break;
      }
      if (sym) key(top, sym, "", 0, base);
      i = j + 1;
      continue;
    }
    if (c == 033 && i + 1 < n) {                // (Option-key: Alt)
      unsigned char k = s[i + 1];
      int sym = k >= 'A' && k <= 'Z' ? k + 32 : k == 0x7f || k == 8 ? FL_BackSpace : k;
      key(top, sym, "", 0, FL_ALT | (k >= 'A' && k <= 'Z' ? FL_SHIFT : 0));
      i += 2;
      continue;
    }
    if (c == 033) { key(top, FL_Escape, "\033", 1, base); i++; continue; }
    if (c == 8 || c == 0x7f) { key(top, FL_BackSpace, "\b", 1, base); i++; continue; }
    if (c == 9) { key(top, FL_Tab, "\t", 1, base); i++; continue; }
    if (c == 13 || c == 10) { key(top, FL_Enter, "\r", 1, base); i++; continue; }
    if (c >= 1 && c <= 26) {                    // (Command-letter)
      char t[1] = { (char)c };
      key(top, 'a' + c - 1, t, 1, FL_CTRL | base);
      i++;
      continue;
    }
    if (c < 0x20) { i++; continue; }
    // a character: UTF-8, or a byte of Latin-1
    int l = 1;
    unsigned u = c;
    char t[8];
    if (c >= 0x80) {
      u = fl_utf8decode(s + i, s + n, &l);
      if (l <= 1) { l = 1; u = c; }
    }
    int tl = fl_utf8encode(u, t);
    int sym = u >= 'A' && u <= 'Z' ? (int)u + 32 : (int)u;
    key(top, sym, t, tl, (u >= 'A' && u <= 'Z' ? FL_SHIFT : 0));
    i += l;
  }
}

static void menu_keys(NugWin *top, char k) {    // (Edit's items: as their Command-keys)
  char t[1] = { (char)(k - 'a' + 1) };
  key(top, k, t, 1, FL_CTRL);
}

static int nug_menu_pick(int id, NugWin *w);   // (the menu bar's: below)

void Fl_Nug_Screen_Driver::events() {
  struct nug_event e;
  for (;;) {
    int r = nug_event(&e, 0);
    if (r < 0) exit(0);                         // (the desktop's gone)
    if (r == 0) break;
    TRACE("event %d win %d %d,%d\n", e.type, e.win, e.x, e.y);
    NugWin *top = e.win >= 0 ? nug_win_num(e.win) : 0;
    switch (e.type) {
    case NUG_DOWN: case NUG_UP: case NUG_DRAG: case NUG_MOVE:
      if (top) mouse(top, e.type, e.x, e.y, e.clicks);
      break;
    case NUG_KEY:
      keys(top ? top : nug_active, e.key, e.n);
      break;
    case NUG_SIZE:
      if (top) {
        nug_bitmap_size(top->bm, e.x, e.y);
        top->fl->resize(top->fl->x(), top->fl->y(), e.x, e.y);
        top->fl->redraw();
      }
      break;
    case NUG_CLOSED:
      if (top) Fl::handle(FL_CLOSE, top->fl);
      break;
    case NUG_EXPOSE:
      if (top) {
        nug_dirty(top->bm, e.x, e.y, e.x1, e.y1);
        push_all_of_it = true;
        nug_push(top);
        push_all_of_it = false;
      }
      break;
    case NUG_MENU: {
      NugWin *w = top ? top : nug_active;
      switch (e.x) {
      case NUG_MQUIT:
        while (Fl::first_window()) {
          Fl_Window *f = Fl::first_window();
          f->do_callback(FL_REASON_CLOSED);
          if (Fl::first_window() == f) f->hide();
        }
        break;
      case NUG_MCUT: menu_keys(w, 'x'); break;
      case NUG_MCOPY: menu_keys(w, 'c'); break;
      case NUG_MPASTE: menu_keys(w, 'v'); break;
      case NUG_MSELALL: menu_keys(w, 'a'); break;
      default:
        nug_menu_pick(e.x, w);
      }
      break;
    }
    }
    if (!nug_queued()) break;
  }
}

// ---- offscreens and the copy surface: pictures of our own ----

Fl_Nug_Image_Surface_Driver::Fl_Nug_Image_Surface_Driver(int w, int h, int high_res, Fl_Offscreen off)
  : Fl_Image_Surface_Driver(w, h, high_res, off) {
  if (!offscreen) offscreen = (Fl_Offscreen)nug_bitmap_new(w, h);
  driver(new Fl_Nug_Graphics_Driver);
  pre_ = 0;
}

Fl_Nug_Image_Surface_Driver::~Fl_Nug_Image_Surface_Driver() {
  if (offscreen && !external_offscreen) nug_bitmap_free((NugBitmap *)offscreen);
  delete driver();
}

void Fl_Nug_Image_Surface_Driver::set_current() {
  Fl_Surface_Device::set_current();
  ((Fl_Nug_Graphics_Driver *)driver())->target((NugBitmap *)offscreen);
  fl_window = 0;
}

Fl_RGB_Image *Fl_Nug_Image_Surface_Driver::image() {
  NugBitmap *b = (NugBitmap *)offscreen;
  uchar *d = new uchar[(size_t)b->w * b->h * 3];
  for (int y = 0; y < b->h; y++)
    for (int x = 0; x < b->w; x++) {
      uchar *p = d + ((size_t)y * b->w + x) * 3;
      if (b->pix) {
        int r, g, bl;
        pal8(b->pix[(size_t)y * b->w + x], &r, &g, &bl);
        p[0] = (uchar)r; p[1] = (uchar)g; p[2] = (uchar)bl;
        continue;
      }
      uchar v = (b->bits[(size_t)y * b->stride + (x >> 4)] & (0x8000 >> (x & 15))) ? 0 : 255;
      p[0] = p[1] = p[2] = v;
    }
  Fl_RGB_Image *img = new Fl_RGB_Image(d, b->w, b->h, 3);
  img->alloc_array = 1;
  return img;
}

Fl_Nug_Copy_Surface_Driver::Fl_Nug_Copy_Surface_Driver(int w, int h) : Fl_Copy_Surface_Driver(w, h) {
  bm_ = nug_bitmap_new(w, h);
  driver(new Fl_Nug_Graphics_Driver);
}

Fl_Nug_Copy_Surface_Driver::~Fl_Nug_Copy_Surface_Driver() {
  nug_bitmap_free(bm_);
  delete driver();
}

void Fl_Nug_Copy_Surface_Driver::set_current() {
  Fl_Surface_Device::set_current();
  ((Fl_Nug_Graphics_Driver *)driver())->target(bm_);
}

// ---- the menu bar: an app's Fl_Sys_Menu_Bar as the desktop's menus ----
//
// FLTK's system menu bar (macOS's own menu bar) as the desktop's: each of
// the bar's menus one of the desktop's (nug_menu; "File" and "Edit" into
// its own: above Close, below Paste), each item an item (nug_item: its
// Command-key a Control- or Command-letter shortcut of its; a divider after
// it as "-"; dimmed if inactive; checked if a checked toggle) -- chosen, the
// item picked (Fl_Menu_::picked: its callback; a toggle flipped) in the
// window it was chosen in. Made once, as the app's menu first goes to the
// desktop (Dillo's: fixed); after, only the items' checks and dimming kept
// up. Its widget isn't shown.

#define NUGM_BASE	0x100		// (our items' ids: the SDK's from 1 to 0x7fef)
#define NUGM_MAX	64

class Fl_Nug_Sys_Menu_Bar_Driver : public Fl_Sys_Menu_Bar_Driver {
public:
  const Fl_Menu_Item *items[NUGM_MAX];
  int nitems, made, dirty;
  Fl_Nug_Sys_Menu_Bar_Driver() : nitems(0), made(0), dirty(0) {}
  void update() FL_OVERRIDE { dirty = 1; }
  void draw() FL_OVERRIDE {}
  int add(const char *l, int sc, Fl_Callback *cb, void *d, int f) FL_OVERRIDE {
    int r = bar->Fl_Menu_Bar::add(l, sc, cb, d, f); update(); return r; }
  int add(const char *str) FL_OVERRIDE { int r = bar->Fl_Menu_Bar::add(str); update(); return r; }
  int insert(int i, const char *l, int sc, Fl_Callback *cb, void *d, int f) FL_OVERRIDE {
    int r = bar->Fl_Menu_Bar::insert(i, l, sc, cb, d, f); update(); return r; }
  void menu(const Fl_Menu_Item *m) FL_OVERRIDE { bar->Fl_Menu_Bar::menu(m); update(); }
  void shortcut(int i, int sc) FL_OVERRIDE { bar->Fl_Menu_Bar::shortcut(i, sc); update(); }
  void setonly(Fl_Menu_Item *it) FL_OVERRIDE { bar->Fl_Menu_Bar::setonly(it); update(); }
  void clear() FL_OVERRIDE { bar->Fl_Menu_Bar::clear(); update(); }
  int clear_submenu(int i) FL_OVERRIDE { int r = bar->Fl_Menu_Bar::clear_submenu(i); update(); return r; }
  void remove(int i) FL_OVERRIDE { bar->Fl_Menu_Bar::remove(i); update(); }
  void replace(int i, const char *n) FL_OVERRIDE { bar->Fl_Menu_Bar::replace(i, n); update(); }
  void mode(int i, int fl) FL_OVERRIDE { bar->Fl_Menu_Bar::mode(i, fl); update(); }
  void send();                          // (to the desktop: nug_push_all's)
  int pick(int id, NugWin *w);          // (NUG_MENU's: 1 if one of ours)
};

static Fl_Nug_Sys_Menu_Bar_Driver *nug_menubar;

static char key_of(int sc)              // (a Command-key: a letter's)
{
  int k = sc & 0xffff;
  if (!(sc & (FL_CTRL | FL_META)) || k < 'a' || k > 'z') return 0;
  return (char)(k - 32);
}

void Fl_Nug_Sys_Menu_Bar_Driver::send()
{
  if (!dirty || !bar || !nug_up || nodesk) return;
  dirty = 0;
  const Fl_Menu_Item *t = bar->menu();
  if (!made) {
    made = 1;
    for (; t && t->label(); t = t->next()) {
      if (!t->submenu()) continue;
      const Fl_Menu_Item *c = (t->flags & FL_SUBMENU_POINTER) ? (const Fl_Menu_Item *)t->user_data() : t + 1;
      int num = !strcmp(t->label(), "File") ? NUG_FILE : !strcmp(t->label(), "Edit") ? NUG_EDIT :
                nug_menu(t->label());
      for (; c && c->label(); c = c->next()) {
        if (c->submenu() || nitems == NUGM_MAX) continue;
        int id = NUGM_BASE + nitems;
        items[nitems++] = c;
        nug_item(num, c->label(), id, key_of(c->shortcut()));
        if (c->flags & FL_MENU_DIVIDER) nug_item(num, "-", 0, 0);
      }
    }
  }
  for (int i = 0; i < nitems; i++) {    // (their dimming, their checks)
    const Fl_Menu_Item *c = items[i];
    nug_item_enable(NUGM_BASE + i, c->active());
    if (c->checkbox()) nug_item_check(NUGM_BASE + i, c->value() != 0);
  }
}

int Fl_Nug_Sys_Menu_Bar_Driver::pick(int id, NugWin *w)
{
  if (id < NUGM_BASE || id >= NUGM_BASE + nitems || !bar) return 0;
  if (w && fl_xfocus != w->fl) Fl::handle(FL_FOCUS, w->fl);   // (the window it's for)
  bar->picked(items[id - NUGM_BASE]);
  update();
  return 1;
}

class Fl_Nug_System_Driver : public Fl_Unix_System_Driver {
public:
  Fl_Sys_Menu_Bar_Driver *sys_menu_bar_driver() FL_OVERRIDE {
    if (!nug_menubar) nug_menubar = new Fl_Nug_Sys_Menu_Bar_Driver;
    return nug_menubar;
  }
};

static void nug_menus_send() { if (nug_menubar) nug_menubar->send(); }
static int nug_menu_pick(int id, NugWin *w) { return nug_menubar ? nug_menubar->pick(id, w) : 0; }

// ---- the platform: its drivers ----

Fl_System_Driver *Fl_System_Driver::newSystemDriver() { return new Fl_Nug_System_Driver(); }
Fl_Graphics_Driver *Fl_Graphics_Driver::newMainGraphicsDriver() { return new Fl_Nug_Graphics_Driver(); }
Fl_Copy_Surface_Driver *Fl_Copy_Surface_Driver::newCopySurfaceDriver(int w, int h) {
  return new Fl_Nug_Copy_Surface_Driver(w, h);
}
Fl_Screen_Driver *Fl_Screen_Driver::newScreenDriver() {
  if (!Fl_Screen_Driver::system_driver) Fl::system_driver();
  return new Fl_Nug_Screen_Driver();
}
Fl_Window_Driver *Fl_Window_Driver::newWindowDriver(Fl_Window *w) { return new Fl_Nug_Window_Driver(w); }
Fl_Image_Surface_Driver *Fl_Image_Surface_Driver::newImageSurfaceDriver(int w, int h, int high_res,
                                                                        Fl_Offscreen off) {
  return new Fl_Nug_Image_Surface_Driver(w, h, high_res, off);
}
