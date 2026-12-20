//
// FLTK on Nugget Linux's desktop (NugDesk): the "Nug" platform's own parts.
//
// Every window draws into a picture of its own here, 1 bit a pixel (as
// the SDK's nug_bits takes it: rows of 16-bit words, the top bit leftmost,
// 1 black); what a flush changed goes to the desktop's window then. A menu
// or a tooltip (the desktop has no windows without a frame) is a picture of
// its own too, laid over its top window's.
//

#ifndef FL_NUG_H
#define FL_NUG_H

#include <FL/Fl_Graphics_Driver.H>
#include <FL/Fl_Window.H>
#include "Fl_Window_Driver.H"            // (FLTK's src)
#include "drivers/Unix/Fl_Unix_Screen_Driver.H"
#include <FL/Fl_Image_Surface.H>
#include <FL/Fl_Copy_Surface.H>

extern "C" {
#include "nugapp.h"
}

typedef unsigned short nugword;

struct NugBitmap {
  int w, h, stride;             // stride: words a row
  nugword *bits;
  int dx0, dy0, dx1, dy1;       // changed since sent (dx0 >= dx1: nothing)
  unsigned char *pix;           // (nug_c8: the picture a byte a pixel, w a row --
                                // nugpal8.h's colors; bits not drawn in then)
};

// the screen has 256 colors (the color Macs: nug_colors), the pictures in
// them -- each NugBitmap's pix; else 1 bit, as ever. NUGFLTK_C8=1 says so
// (a test's: NUGFLTK_NODESK's dump in color)
extern int nug_c8;

NugBitmap *nug_bitmap_new(int w, int h);
void nug_bitmap_free(NugBitmap *b);
void nug_bitmap_size(NugBitmap *b, int w, int h);       // (white again)
static inline void nug_dirty(NugBitmap *b, int x0, int y0, int x1, int y1) {
  if (x0 >= x1 || y0 >= y1) return;
  if (b->dx0 >= b->dx1) { b->dx0 = x0; b->dy0 = y0; b->dx1 = x1; b->dy1 = y1; return; }
  if (x0 < b->dx0) b->dx0 = x0;
  if (y0 < b->dy0) b->dy0 = y0;
  if (x1 > b->dx1) b->dx1 = x1;
  if (y1 > b->dy1) b->dy1 = y1;
}
// src's sx, sy, w by h to dst's dx, dy (cut to both)
void nug_blit(NugBitmap *dst, int dx, int dy, const NugBitmap *src, int sx, int sy, int w, int h);

// a window of ours: a top one (the desktop's window: win >= 0) or one laid
// over one (a menu, a tooltip, a subwindow: host its top window)
struct NugWin {
  Fl_Window *fl;
  int win;                      // the desktop's number, -1 laid over
  NugWin *host;                 // (laid over) its top one
  NugBitmap *bm;
  NugWin *next;                 // all of them
};

extern NugWin *nug_wins;
NugWin *nug_win_of(const Fl_Window *w);
void nug_push(NugWin *w);       // its changes to the desktop
void nug_push_all();

// the region: a rectangle (what's needed of one here)
struct NugRegion { int x0, y0, x1, y1; };

class Fl_Nug_Graphics_Driver : public Fl_Graphics_Driver {
public:
  NugBitmap *dst;
  unsigned char pat_[8];        // the color, as a pattern (what's filled)
  nugword patw_[8];
  nugword linew_[8];            // ... as black or white (lines, text: a pattern's
                                // gray on a thin line or a letter can't be read)
  const nugword *cur_;          // the one in use
  unsigned char pat8_[8][8];    // (nug_c8) the color, dithered over the cube: a fill's
  unsigned char line8_[8][8];   // ... its nearest, solid: a line's, a letter's
  const unsigned char (*cur8_)[8];      // the one in use
  unsigned rgb8_;               // (the color they're made for: made again if not)
  int lw_;                      // the line's width
  char dash_[16]; int ndash_, dashlen_;
  // the clip: dst's, cut to the region's (cx0 >= cx1: none drawn)
  int cx0, cy0, cx1, cy1;
  void *font_;                  // (struct nfont *)
  Fl_Nug_Graphics_Driver();
  void target(NugBitmap *b) { dst = b; restore_clip(); }
  void set_pat_gray(int lum);
  void set_pat8(unsigned char r, unsigned char g, unsigned char b);
  void span(int y, int x0, int x1);             // (clipped) x1 past
  void plot(int x, int y);
  void thick(int x, int y);                     // a point of the line's width
  void bres(int x0, int y0, int x1, int y1, int *dashpos);
  void fill_points(const XPOINT *p, int n);   // even-odd
  void ellipse_points(double cx, double cy, double rx, double ry, double a1, double a2, int pie);
  void text_run(const char *s, int n, int x, int y);
  void image_px(int x, int y, int lum);         // dithered
  void image_px8(int x, int y, int r, int g, int b);    // (nug_c8) dithered in color
  void draw_image_buf(const uchar *buf, int X, int Y, int W, int H, int D, int L, int mono);

  void point(int x, int y) FL_OVERRIDE;
  void rect(int x, int y, int w, int h) FL_OVERRIDE;
  void rectf(int x, int y, int w, int h) FL_OVERRIDE;
  void colored_rectf(int x, int y, int w, int h, uchar r, uchar g, uchar b) FL_OVERRIDE;
  void line(int x, int y, int x1, int y1) FL_OVERRIDE;
  void xyline(int x, int y, int x1) FL_OVERRIDE;
  void yxline(int x, int y, int y1) FL_OVERRIDE;
  void polygon(int x0, int y0, int x1, int y1, int x2, int y2) FL_OVERRIDE;
  void polygon(int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3) FL_OVERRIDE;
  void focus_rect(int x, int y, int w, int h) FL_OVERRIDE;

  void push_clip(int x, int y, int w, int h) FL_OVERRIDE;
  int clip_box(int x, int y, int w, int h, int &X, int &Y, int &W, int &H) FL_OVERRIDE;
  int not_clipped(int x, int y, int w, int h) FL_OVERRIDE;
  void restore_clip() FL_OVERRIDE;
  void add_rectangle_to_region(Fl_Region r, int x, int y, int w, int h) FL_OVERRIDE;
  Fl_Region XRectangleRegion(int x, int y, int w, int h) FL_OVERRIDE;
  void XDestroyRegion(Fl_Region r) FL_OVERRIDE;

  void end_points() FL_OVERRIDE;
  void end_line() FL_OVERRIDE;
  void end_polygon() FL_OVERRIDE;
  void end_complex_polygon() FL_OVERRIDE;
  void circle(double x, double y, double r) FL_OVERRIDE;
  void arc(int x, int y, int w, int h, double a1, double a2) FL_OVERRIDE;
  void pie(int x, int y, int w, int h, double a1, double a2) FL_OVERRIDE;
  void line_style(int style, int width = 0, char *dashes = 0) FL_OVERRIDE;

  void color(Fl_Color c) FL_OVERRIDE;
  void color(uchar r, uchar g, uchar b) FL_OVERRIDE;
  Fl_Color color() FL_OVERRIDE { return color_; }

  void font(Fl_Font face, Fl_Fontsize size) FL_OVERRIDE;
  Fl_Font font() FL_OVERRIDE { return font_face_; }
  Fl_Fontsize size() FL_OVERRIDE { return size_; }
  double width(const char *str, int n) FL_OVERRIDE;
  double width(unsigned int c) FL_OVERRIDE;
  void text_extents(const char *, int n, int &dx, int &dy, int &w, int &h) FL_OVERRIDE;
  int height() FL_OVERRIDE;
  int descent() FL_OVERRIDE;
  void draw(const char *str, int n, int x, int y) FL_OVERRIDE;
  void draw(int angle, const char *str, int n, int x, int y) FL_OVERRIDE;
  void rtl_draw(const char *str, int n, int x, int y) FL_OVERRIDE;
  const char *get_font_name(Fl_Font fnum, int *ap) FL_OVERRIDE;
  int get_font_sizes(Fl_Font fnum, int *&sizep) FL_OVERRIDE;
  Fl_Font set_fonts(const char *name) FL_OVERRIDE;
  Fl_Fontdesc *calc_fl_fonts() FL_OVERRIDE;
  const char *font_name(int num) FL_OVERRIDE;
  void font_name(int num, const char *name) FL_OVERRIDE;

  void draw_image(const uchar *buf, int X, int Y, int W, int H, int D = 3, int L = 0) FL_OVERRIDE;
  void draw_image_mono(const uchar *buf, int X, int Y, int W, int H, int D = 1, int L = 0) FL_OVERRIDE;
  void draw_image(Fl_Draw_Image_Cb cb, void *data, int X, int Y, int W, int H, int D = 3) FL_OVERRIDE;
  void draw_image_mono(Fl_Draw_Image_Cb cb, void *data, int X, int Y, int W, int H, int D = 1) FL_OVERRIDE;
  void draw_rgb(Fl_RGB_Image *rgb, int XP, int YP, int WP, int HP, int cx, int cy) FL_OVERRIDE;
  void draw_pixmap(Fl_Pixmap *pxm, int XP, int YP, int WP, int HP, int cx, int cy) FL_OVERRIDE;
  void draw_bitmap(Fl_Bitmap *bm, int XP, int YP, int WP, int HP, int cx, int cy) FL_OVERRIDE;
  void copy_offscreen(int x, int y, int w, int h, Fl_Offscreen pixmap, int srcx, int srcy) FL_OVERRIDE;
  void uncache(Fl_RGB_Image *img, fl_uintptr_t &id_, fl_uintptr_t &mask_) FL_OVERRIDE { id_ = mask_ = 0; }
  void delete_bitmask(fl_uintptr_t) FL_OVERRIDE {}
private:
  Fl_Font font_face_;
};

class Fl_Nug_Screen_Driver : public Fl_Unix_Screen_Driver {
public:
  Fl_Nug_Screen_Driver();
  void init() FL_OVERRIDE;
  int x() FL_OVERRIDE { return 0; }
  int y() FL_OVERRIDE { return 0; }
  int w() FL_OVERRIDE;
  int h() FL_OVERRIDE;
  void screen_xywh(int &X, int &Y, int &W, int &H, int n) FL_OVERRIDE;
  void screen_dpi(float &h, float &v, int n = 0) FL_OVERRIDE { h = v = 72; }
  void screen_work_area(int &X, int &Y, int &W, int &H, int n) FL_OVERRIDE;
  void beep(int type) FL_OVERRIDE;
  void flush() FL_OVERRIDE;
  void grab(Fl_Window *win) FL_OVERRIDE;
  void get_system_colors() FL_OVERRIDE;
  int dnd(int) FL_OVERRIDE { return 0; }
  int compose(int &del) FL_OVERRIDE;
  Fl_RGB_Image *read_win_rectangle(int X, int Y, int w, int h, Fl_Window *win,
                                   bool may_capture_subwins, bool *did_capture_subwins) FL_OVERRIDE;
  int get_mouse(int &x, int &y) FL_OVERRIDE;
  void open_display_platform() FL_OVERRIDE;
  void close_display() FL_OVERRIDE {}
  void offscreen_size(Fl_Offscreen o, int &width, int &height) FL_OVERRIDE;
  void copy(const char *stuff, int len, int clipboard, const char *type) FL_OVERRIDE;
  void paste(Fl_Widget &receiver, int clipboard, const char *type) FL_OVERRIDE;
  int clipboard_contains(const char *type) FL_OVERRIDE;
  int event_key(int k) FL_OVERRIDE;
  int get_key(int k) FL_OVERRIDE;
  int poll_or_select_with_delay(double time_to_wait) FL_OVERRIDE;
  int poll_or_select() FL_OVERRIDE;
  static void events();         // the desktop's, all that have come
};

class Fl_Nug_Window_Driver : public Fl_Window_Driver {
public:
  Fl_Nug_Window_Driver(Fl_Window *w) : Fl_Window_Driver(w) {}
  void makeWindow() FL_OVERRIDE;
  void take_focus() FL_OVERRIDE;
  void flush() FL_OVERRIDE;
  void make_current() FL_OVERRIDE;
  void show() FL_OVERRIDE;
  void resize(int X, int Y, int W, int H) FL_OVERRIDE;
  void label(const char *name, const char *mininame) FL_OVERRIDE;
  void hide() FL_OVERRIDE;
  void map() FL_OVERRIDE {}
  void unmap() FL_OVERRIDE {}
  int set_cursor(Fl_Cursor) FL_OVERRIDE { return 1; }
  int set_cursor(const Fl_RGB_Image *, int, int) FL_OVERRIDE { return 1; }
  int scroll(int src_x, int src_y, int src_w, int src_h, int dest_x, int dest_y,
             void (*draw_area)(void *, int, int, int, int), void *data) FL_OVERRIDE;
  void wait_for_expose() FL_OVERRIDE {}
  void menu_window_area(int &X, int &Y, int &W, int &H, int nscreen = -1) FL_OVERRIDE;
  void size_range() FL_OVERRIDE;
  int can_do_overlay() FL_OVERRIDE { return 0; }
};

class Fl_Nug_Image_Surface_Driver : public Fl_Image_Surface_Driver {
  Fl_Surface_Device *pre_;
public:
  Fl_Nug_Image_Surface_Driver(int w, int h, int high_res, Fl_Offscreen off);
  ~Fl_Nug_Image_Surface_Driver();
  void set_current() FL_OVERRIDE;
  void translate(int x, int y) FL_OVERRIDE {}
  void untranslate() FL_OVERRIDE {}
  Fl_RGB_Image *image() FL_OVERRIDE;
};

class Fl_Nug_Copy_Surface_Driver : public Fl_Copy_Surface_Driver {
  NugBitmap *bm_;
public:
  Fl_Nug_Copy_Surface_Driver(int w, int h);
  ~Fl_Nug_Copy_Surface_Driver();
  void set_current() FL_OVERRIDE;
  void translate(int x, int y) FL_OVERRIDE {}
  void untranslate() FL_OVERRIDE {}
};

#endif
