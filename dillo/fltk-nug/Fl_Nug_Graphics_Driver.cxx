//
// FLTK's drawing on Nugget Linux's desktop: into a picture of 1 bit a pixel
// (Fl_Nug.H's NugBitmap), the way the Mac drew --
//
//  - a color is a gray, and a gray a pattern: white, the light gray, the
//    gray, the dark gray, black (the Mac's own five), for whatever's
//    filled; a line or a letter black or white (a gray's pattern on one
//    can't be read)
//  - a picture (fl_draw_image, an Fl_RGB_Image: a page's images) dithered
//    by an 8 x 8 ordered matrix laid on the window, so a part drawn again
//    comes out the same
//  - the text in X11's bitmap fonts (the Adobe 75 and 100 dpi: Helvetica,
//    Times, Courier, Symbol; mkfonts.py makes them one file, each font's
//    glyphs read from it as the font's first used)
//  - and the desktop's own system font, the ROM's Chicago 12 ("Chicago",
//    and "Chicago bold" as the Mac made it: each glyph twice, a pixel
//    apart), its Mac Roman as Unicode
//  - the clip a rectangle: a region is the box around its rectangles
//

#include "Fl_Nug.H"
#include <FL/Fl.H>
#include <FL/fl_draw.H>
#include <FL/fl_utf8.h>
#include <FL/Fl_RGB_Image.H>
#include <FL/Fl_Pixmap.H>
#include <FL/Fl_Bitmap.H>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>

extern "C" {
#include "nugpal8.h"                     // (the color Macs' palette: pal8, its nearest, DIM's)
}

int nug_c8;

// ---- pictures ----

NugBitmap *nug_bitmap_new(int w, int h) {
  NugBitmap *b = (NugBitmap *)calloc(1, sizeof(NugBitmap));
  nug_bitmap_size(b, w, h);
  return b;
}

void nug_bitmap_size(NugBitmap *b, int w, int h) {
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  free(b->bits);
  b->w = w; b->h = h;
  b->stride = (w + 15) >> 4;
  b->bits = (nugword *)calloc((size_t)b->stride * h, sizeof(nugword));
  free(b->pix);
  b->pix = 0;
  if (nug_c8 && (b->pix = (unsigned char *)malloc((size_t)w * h)))
    memset(b->pix, PAL8_WHITE, (size_t)w * h);
  b->dx0 = 0; b->dy0 = 0; b->dx1 = w; b->dy1 = h;
}

void nug_bitmap_free(NugBitmap *b) {
  if (!b) return;
  free(b->bits);
  free(b->pix);
  free(b);
}

// 16 bits of a row from bit x on (x may be anywhere; past the row: 0)
static inline nugword bits16(const nugword *row, int words, int x) {
  int w = x >> 4, s = x & 15;
  if (x < 0) {                  // (only the left edge's part)
    if (x <= -16) return 0;
    return row[0] >> -x;
  }
  if (w >= words) return 0;
  if (!s) return row[w];
  unsigned v = (unsigned)row[w] << 16 | (w + 1 < words ? row[w + 1] : 0);
  return (nugword)(v >> (16 - s));
}

static inline nugword lmask(int a, int b) {     // bits a..b-1 of a word (0: the top)
  return (nugword)((0xFFFFu >> a) & (0xFFFFu << (16 - b)));
}

void nug_blit(NugBitmap *dst, int dx, int dy, const NugBitmap *src, int sx, int sy, int w, int h) {
  if (sx < 0) { w += sx; dx -= sx; sx = 0; }
  if (sy < 0) { h += sy; dy -= sy; sy = 0; }
  if (dx < 0) { w += dx; sx -= dx; dx = 0; }
  if (dy < 0) { h += dy; sy -= dy; dy = 0; }
  if (sx + w > src->w) w = src->w - sx;
  if (sy + h > src->h) h = src->h - sy;
  if (dx + w > dst->w) w = dst->w - dx;
  if (dy + h > dst->h) h = dst->h - dy;
  if (w <= 0 || h <= 0) return;
  if (dst->pix && src->pix) {                   // (a byte a pixel: rows moved, from the
    int up8 = dst == src && dy > sy;            // end if they overlap downward)
    for (int i = 0; i < h; i++) {
      int r = up8 ? h - 1 - i : i;
      memmove(dst->pix + (size_t)(dy + r) * dst->w + dx, src->pix + (size_t)(sy + r) * src->w + sx, w);
    }
    nug_dirty(dst, dx, dy, dx + w, dy + h);
    return;
  }
  int up = (dst == src && dy > sy);             // (overlapping: rows from the end)
  int right = (dst == src && dy == sy && dx > sx);
  int w0 = dx >> 4, w1 = (dx + w - 1) >> 4;
  for (int i = 0; i < h; i++) {
    int r = up ? h - 1 - i : i;
    nugword *d = dst->bits + (size_t)(dy + r) * dst->stride;
    const nugword *s = src->bits + (size_t)(sy + r) * src->stride;
    if (right) {                                // (a row onto itself, further right)
      nugword tmp[256];
      int n = src->stride < 256 ? src->stride : 256;
      memcpy(tmp, s, n * sizeof(nugword));
      for (int k = w0; k <= w1; k++) {
        int a = k == w0 ? (dx & 15) : 0, b = k == w1 ? ((dx + w - 1) & 15) + 1 : 16;
        nugword m = lmask(a, b), v = bits16(tmp, n, sx + (k * 16 - dx));
        d[k] = (d[k] & ~m) | (v & m);
      }
      continue;
    }
    for (int k = w0; k <= w1; k++) {
      int a = k == w0 ? (dx & 15) : 0, b = k == w1 ? ((dx + w - 1) & 15) + 1 : 16;
      nugword m = lmask(a, b), v = bits16(s, src->stride, sx + (k * 16 - dx));
      d[k] = (d[k] & ~m) | (v & m);
    }
  }
  nug_dirty(dst, dx, dy, dx + w, dy + h);
}

// ---- the colors: grays, patterns ----

static const unsigned char PATS[5][8] = {
  { 0, 0, 0, 0, 0, 0, 0, 0 },                                   // white
  { 0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22 },           // light gray
  { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 },           // gray
  { 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD },           // dark gray
  { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },           // black
};

static const unsigned char BAYER[8][8] = {
  {  0, 32,  8, 40,  2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
  { 12, 44,  4, 36, 14, 46,  6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
  {  3, 35, 11, 43,  1, 33,  9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
  { 15, 47,  7, 39, 13, 45,  5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 },
};

static inline int lum_of(unsigned r, unsigned g, unsigned b) {
  return (int)((r * 77 + g * 150 + b * 29) >> 8);
}

void Fl_Nug_Graphics_Driver::set_pat_gray(int lum) {
  int k = lum >= 232 ? 0 : lum >= 168 ? 1 : lum >= 96 ? 2 : lum >= 40 ? 3 : 4;
  memcpy(pat_, PATS[k], 8);
  for (int i = 0; i < 8; i++) {
    patw_[i] = (nugword)(pat_[i] << 8 | pat_[i]);
    linew_[i] = lum < 200 ? 0xFFFF : 0;
  }
}

// (the dim color, Nug_Look.H's NUG_DIMMED: a fill with it clears every other
// pixel of what's there -- the Mac's grayed button or item, its text too)
#define NUG_DIM_COLOR 0x01020300u
static bool dim_;

// (what's drawn next: a fill's pattern, or a line's black or white)
#define FILLS() (cur_ = patw_, cur8_ = pat8_)
#define STROKES() (cur_ = linew_, cur8_ = line8_)

// (nug_c8) a channel's level in the cube (0-5) at a Bayer threshold 0-63 --
// floor(v * 5 / 255 + (t + 1/2) / 64) -- and DIM's table
static unsigned char lv8[64][256], dim8[256];
static bool lv8_made;

static void lv8_make() {
  for (int t = 0; t < 64; t++)
    for (int v = 0; v < 256; v++) {
      int q = (v * 5 * 128 + (2 * t + 1) * 255) / (255 * 128);
      lv8[t][v] = (unsigned char)(q > 5 ? 5 : q);
    }
  pal8_dim(dim8);
  lv8_made = true;
}

// the color for a fill (dithered over the cube, the window's Bayer matrix:
// what's filled again comes out the same) and for a line or a letter (its
// nearest: no dots in a letter)
void Fl_Nug_Graphics_Driver::set_pat8(unsigned char r, unsigned char g, unsigned char b) {
  unsigned rgb = (unsigned)r << 16 | g << 8 | b;
  if (rgb == rgb8_ && lv8_made) return;
  if (!lv8_made) lv8_make();
  rgb8_ = rgb;
  unsigned char n = (unsigned char)pal8_near(r, g, b);
  memset(line8_, n, sizeof(line8_));
  int nr, ng, nb;
  pal8(n, &nr, &ng, &nb);
  if (abs(nr - r) <= 14 && abs(ng - g) <= 14 && abs(nb - b) <= 14) {    // (there, or near
    memset(pat8_, n, sizeof(pat8_));    // enough: solid -- FLTK's grays, white)
    return;
  }
  for (int y = 0; y < 8; y++)
    for (int x = 0; x < 8; x++) {
      int t = BAYER[y][x];
      pat8_[y][x] = PAL8_CUBE(lv8[t][r], lv8[t][g], lv8[t][b]);
    }
}

void Fl_Nug_Graphics_Driver::color(Fl_Color c) {
  color_ = c;
  dim_ = c == NUG_DIM_COLOR;
  uchar r, g, b;
  Fl::get_color(c, r, g, b);
  set_pat_gray(lum_of(r, g, b));
  if (nug_c8) set_pat8(r, g, b);
}

void Fl_Nug_Graphics_Driver::color(uchar r, uchar g, uchar b) {
  color_ = fl_rgb_color(r, g, b);
  dim_ = false;
  set_pat_gray(lum_of(r, g, b));
  if (nug_c8) set_pat8(r, g, b);
}

Fl_Nug_Graphics_Driver::Fl_Nug_Graphics_Driver() {
  dst = 0;
  cur_ = patw_;
  cur8_ = pat8_;
  rgb8_ = 0xFFFFFFFFu;
  memset(pat8_, PAL8_BLACK, sizeof(pat8_));
  memset(line8_, PAL8_BLACK, sizeof(line8_));
  lw_ = 1;
  ndash_ = 0; dashlen_ = 0;
  cx0 = cy0 = cx1 = cy1 = 0;
  font_ = 0;
  font_face_ = 0;
  size_ = 12;
  set_pat_gray(0);
}

// ---- the clip ----

Fl_Region Fl_Nug_Graphics_Driver::XRectangleRegion(int x, int y, int w, int h) {
  NugRegion *r = (NugRegion *)malloc(sizeof(NugRegion));
  r->x0 = x; r->y0 = y; r->x1 = x + w; r->y1 = y + h;
  return (Fl_Region)r;
}

void Fl_Nug_Graphics_Driver::XDestroyRegion(Fl_Region r) { free(r); }

void Fl_Nug_Graphics_Driver::add_rectangle_to_region(Fl_Region rg, int x, int y, int w, int h) {
  NugRegion *r = (NugRegion *)rg;
  if (r->x0 >= r->x1 || r->y0 >= r->y1) {
    r->x0 = x; r->y0 = y; r->x1 = x + w; r->y1 = y + h;
    return;
  }
  if (x < r->x0) r->x0 = x;
  if (y < r->y0) r->y0 = y;
  if (x + w > r->x1) r->x1 = x + w;
  if (y + h > r->y1) r->y1 = y + h;
}

void Fl_Nug_Graphics_Driver::restore_clip() {
  Fl_Graphics_Driver::restore_clip();
  if (!dst) { cx0 = cy0 = cx1 = cy1 = 0; return; }
  cx0 = 0; cy0 = 0; cx1 = dst->w; cy1 = dst->h;
  NugRegion *r = (NugRegion *)rstack[rstackptr];
  if (r) {
    if (r->x0 > cx0) cx0 = r->x0;
    if (r->y0 > cy0) cy0 = r->y0;
    if (r->x1 < cx1) cx1 = r->x1;
    if (r->y1 < cy1) cy1 = r->y1;
  }
}

void Fl_Nug_Graphics_Driver::push_clip(int x, int y, int w, int h) {
  NugRegion *r;
  if (w > 0 && h > 0) {
    r = (NugRegion *)XRectangleRegion(x, y, w, h);
    NugRegion *cur = (NugRegion *)rstack[rstackptr];
    if (cur) {
      if (cur->x0 > r->x0) r->x0 = cur->x0;
      if (cur->y0 > r->y0) r->y0 = cur->y0;
      if (cur->x1 < r->x1) r->x1 = cur->x1;
      if (cur->y1 < r->y1) r->y1 = cur->y1;
    }
  } else {
    r = (NugRegion *)XRectangleRegion(0, 0, 0, 0);
  }
  if (rstackptr < region_stack_max) rstack[++rstackptr] = (Fl_Region)r;
  else { Fl::warning("Fl_Nug_Graphics_Driver::push_clip: clip stack overflow!\n"); free(r); }
  restore_clip();
}

int Fl_Nug_Graphics_Driver::not_clipped(int x, int y, int w, int h) {
  return x < cx1 && y < cy1 && x + w > cx0 && y + h > cy0;
}

int Fl_Nug_Graphics_Driver::clip_box(int x, int y, int w, int h, int &X, int &Y, int &W, int &H) {
  int x0 = x, y0 = y, x1 = x + w, y1 = y + h;
  NugRegion *r = (NugRegion *)rstack[rstackptr];
  if (!r) { X = x; Y = y; W = w; H = h; return 0; }
  if (x0 < r->x0) x0 = r->x0;
  if (y0 < r->y0) y0 = r->y0;
  if (x1 > r->x1) x1 = r->x1;
  if (y1 > r->y1) y1 = r->y1;
  if (x1 < x0) x1 = x0;
  if (y1 < y0) y1 = y0;
  X = x0; Y = y0; W = x1 - x0; H = y1 - y0;
  return W != w || H != h || X != x || Y != y;
}

// ---- spans, points, lines ----

void Fl_Nug_Graphics_Driver::span(int y, int x0, int x1) {
  if (y < cy0 || y >= cy1) return;
  if (x0 < cx0) x0 = cx0;
  if (x1 > cx1) x1 = cx1;
  if (x0 >= x1) return;
  if (dst->pix) {
    unsigned char *d = dst->pix + (size_t)y * dst->w;
    const unsigned char *pr = cur8_[y & 7];
    if (dim_) {                         // (each pixel halfway to white)
      if (!lv8_made) lv8_make();
      for (int x = x0; x < x1; x++) d[x] = dim8[d[x]];
    } else if (cur8_ == line8_)
      memset(d + x0, pr[0], x1 - x0);
    else
      for (int x = x0; x < x1; x++) d[x] = pr[x & 7];
    nug_dirty(dst, x0, y, x1, y + 1);
    return;
  }
  nugword *row = dst->bits + (size_t)y * dst->stride;
  nugword pw = cur_[y & 7];
  int w0 = x0 >> 4, w1 = (x1 - 1) >> 4;
  nugword m0 = (nugword)(0xFFFFu >> (x0 & 15)), m1 = (nugword)(0xFFFFu << (15 - ((x1 - 1) & 15)));
  if (dim_) {                           // (every other pixel cleared)
    nugword d = y & 1 ? 0x5555 : 0xAAAA;
    for (int k = w0; k <= w1; k++)
      row[k] &= ~(d & (k == w0 ? m0 : 0xFFFF) & (k == w1 ? m1 : 0xFFFF));
  } else if (w0 == w1) {
    nugword m = m0 & m1;
    row[w0] = (row[w0] & ~m) | (pw & m);
  } else {
    row[w0] = (row[w0] & ~m0) | (pw & m0);
    for (int k = w0 + 1; k < w1; k++) row[k] = pw;
    row[w1] = (row[w1] & ~m1) | (pw & m1);
  }
  nug_dirty(dst, x0, y, x1, y + 1);
}

void Fl_Nug_Graphics_Driver::plot(int x, int y) {
  if (x < cx0 || x >= cx1 || y < cy0 || y >= cy1) return;
  if (dst->pix) {
    dst->pix[(size_t)y * dst->w + x] = cur8_[y & 7][x & 7];
    nug_dirty(dst, x, y, x + 1, y + 1);
    return;
  }
  nugword *p = dst->bits + (size_t)y * dst->stride + (x >> 4);
  nugword m = (nugword)(0x8000u >> (x & 15));
  *p = (*p & ~m) | (cur_[y & 7] & m);
  nug_dirty(dst, x, y, x + 1, y + 1);
}

void Fl_Nug_Graphics_Driver::thick(int x, int y) {
  if (lw_ <= 1) { plot(x, y); return; }
  int a = x - (lw_ - 1) / 2, b = y - (lw_ - 1) / 2;
  for (int i = 0; i < lw_; i++) span(b + i, a, a + lw_);
}

void Fl_Nug_Graphics_Driver::bres(int x0, int y0, int x1, int y1, int *dp) {
  int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    int on = 1;
    if (ndash_) {
      int p = (*dp)++ % dashlen_, k = 0;
      while (p >= dash_[k]) p -= dash_[k++];
      on = !(k & 1);
    }
    if (on) thick(x0, y0);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void Fl_Nug_Graphics_Driver::line_style(int style, int width, char *dashes) {
  lw_ = width > 1 ? width : 1;
  ndash_ = 0; dashlen_ = 0;
  if (dashes && *dashes) {
    while (dashes[ndash_] && ndash_ < 16) { dash_[ndash_] = dashes[ndash_]; dashlen_ += dashes[ndash_]; ndash_++; }
    if (ndash_ & 1) ndash_ = 0;
  } else {
    int u = lw_;
    switch (style & 0xff) {
    case FL_DASH: dash_[0] = 3 * u; dash_[1] = u; ndash_ = 2; break;
    case FL_DOT: dash_[0] = u; dash_[1] = u; ndash_ = 2; break;
    case FL_DASHDOT: dash_[0] = 3 * u; dash_[1] = u; dash_[2] = u; dash_[3] = u; ndash_ = 4; break;
    case FL_DASHDOTDOT: dash_[0] = 3 * u; dash_[1] = u; dash_[2] = u; dash_[3] = u;
      dash_[4] = u; dash_[5] = u; ndash_ = 6; break;
    }
    for (int i = 0; i < ndash_; i++) dashlen_ += dash_[i];
  }
  if (!dashlen_) ndash_ = 0;
}

void Fl_Nug_Graphics_Driver::point(int x, int y) { STROKES(); plot(x, y); }

void Fl_Nug_Graphics_Driver::xyline(int x, int y, int x1) {
  STROKES();
  if (ndash_ || lw_ > 1) { line(x, y, x1, y); return; }
  if (x1 < x) { int t = x; x = x1; x1 = t; }
  span(y, x, x1 + 1);
}

void Fl_Nug_Graphics_Driver::yxline(int x, int y, int y1) {
  STROKES();
  if (ndash_ || lw_ > 1) { line(x, y, x, y1); return; }
  if (y1 < y) { int t = y; y = y1; y1 = t; }
  if (x < cx0 || x >= cx1) return;
  if (y < cy0) y = cy0;
  if (y1 >= cy1) y1 = cy1 - 1;
  if (y > y1) return;
  if (dst->pix) {
    for (int r = y; r <= y1; r++) dst->pix[(size_t)r * dst->w + x] = cur8_[r & 7][x & 7];
    nug_dirty(dst, x, y, x + 1, y1 + 1);
    return;
  }
  nugword m = (nugword)(0x8000u >> (x & 15));
  nugword *p = dst->bits + (size_t)y * dst->stride + (x >> 4);
  for (int r = y; r <= y1; r++, p += dst->stride) *p = (*p & ~m) | (cur_[r & 7] & m);
  nug_dirty(dst, x, y, x + 1, y1 + 1);
}

void Fl_Nug_Graphics_Driver::line(int x, int y, int x1, int y1) {
  STROKES();
  if (!ndash_ && lw_ <= 1) {
    if (y == y1) { xyline(x, y, x1); return; }
    if (x == x1) { yxline(x, y, y1); return; }
  }
  int d = 0;
  bres(x, y, x1, y1, &d);
}

void Fl_Nug_Graphics_Driver::rect(int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  STROKES();
  if (ndash_ || lw_ > 1) {
    int d = 0;
    bres(x, y, x + w - 1, y, &d);
    bres(x + w - 1, y, x + w - 1, y + h - 1, &d);
    bres(x + w - 1, y + h - 1, x, y + h - 1, &d);
    bres(x, y + h - 1, x, y, &d);
    return;
  }
  xyline(x, y, x + w - 1);
  if (h > 1) xyline(x, y + h - 1, x + w - 1);
  if (h > 2) {
    yxline(x, y + 1, y + h - 2);
    if (w > 1) yxline(x + w - 1, y + 1, y + h - 2);
  }
}

void Fl_Nug_Graphics_Driver::rectf(int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  if (w <= 2 || h <= 2) STROKES();      // (a line drawn as a fill: a border)
  else FILLS();
  int y0 = y < cy0 ? cy0 : y, y1 = y + h > cy1 ? cy1 : y + h;
  for (int r = y0; r < y1; r++) span(r, x, x + w);
}

void Fl_Nug_Graphics_Driver::colored_rectf(int x, int y, int w, int h, uchar r, uchar g, uchar b) {
  Fl_Color save = color_;
  unsigned char sp[8]; nugword sw[8];
  unsigned char s8[8][8], l8[8][8]; unsigned srgb = rgb8_;
  memcpy(sp, pat_, 8); memcpy(sw, patw_, sizeof(sw));
  memcpy(s8, pat8_, sizeof(s8)); memcpy(l8, line8_, sizeof(l8));
  set_pat_gray(lum_of(r, g, b));
  if (nug_c8) set_pat8(r, g, b);
  rectf(x, y, w, h);
  memcpy(pat_, sp, 8); memcpy(patw_, sw, sizeof(sw));
  memcpy(pat8_, s8, sizeof(s8)); memcpy(line8_, l8, sizeof(l8));
  rgb8_ = srgb;
  color_ = save;
}

void Fl_Nug_Graphics_Driver::focus_rect(int x, int y, int w, int h) {
  STROKES();
  // (a dotted outline: every other pixel)
  for (int i = 0; i < w; i += 2) { plot(x + i, y); plot(x + i, y + h - 1); }
  for (int j = 0; j < h; j += 2) { plot(x, y + j); plot(x + w - 1, y + j); }
}

// ---- polygons ----

static int cmp_float(const void *a, const void *b) {
  float d = *(const float *)a - *(const float *)b;
  return d < 0 ? -1 : d > 0;
}

void Fl_Nug_Graphics_Driver::fill_points(const XPOINT *p, int np) {
  if (np < 3) return;
  float ymin = p[0].y, ymax = p[0].y, xmin = p[0].x, xmax = p[0].x;
  for (int i = 1; i < np; i++) {
    if (p[i].y < ymin) ymin = p[i].y;
    if (p[i].y > ymax) ymax = p[i].y;
    if (p[i].x < xmin) xmin = p[i].x;
    if (p[i].x > xmax) xmax = p[i].x;
  }
  // (a thin one -- a border's side -- or a small one -- a bullet, an
  // arrow -- black or white, as a line: a pattern on it can't be seen)
  if (xmax - xmin <= 3 || ymax - ymin <= 3 || (xmax - xmin <= 10 && ymax - ymin <= 10)) STROKES();
  else FILLS();
  int ya = (int)floorf(ymin), yb = (int)ceilf(ymax);
  if (ya < cy0) ya = cy0;
  if (yb >= cy1) yb = cy1 - 1;
  float xs[256];
  for (int y = ya; y <= yb; y++) {
    float sy = y + 0.5f;
    int nx = 0;
    for (int i = 0; i < np && nx < 256; i++) {
      const XPOINT &a = p[i], &b = p[(i + 1) % np];
      if ((a.y <= sy && b.y > sy) || (b.y <= sy && a.y > sy))
        xs[nx++] = a.x + (sy - a.y) * (b.x - a.x) / (b.y - a.y);
    }
    if (nx < 2) continue;
    qsort(xs, nx, sizeof(float), cmp_float);
    for (int i = 0; i + 1 < nx; i += 2)
      span(y, (int)floorf(xs[i] + 0.5f), (int)floorf(xs[i + 1] + 0.5f) + 1);
  }
}

void Fl_Nug_Graphics_Driver::polygon(int x0, int y0, int x1, int y1, int x2, int y2) {
  XPOINT p[3] = { { (float)x0, (float)y0 }, { (float)x1, (float)y1 }, { (float)x2, (float)y2 } };
  fill_points(p, 3);
}

void Fl_Nug_Graphics_Driver::polygon(int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3) {
  XPOINT p[4] = { { (float)x0, (float)y0 }, { (float)x1, (float)y1 },
                  { (float)x2, (float)y2 }, { (float)x3, (float)y3 } };
  fill_points(p, 4);
}

void Fl_Nug_Graphics_Driver::end_points() {
  STROKES();
  for (int i = 0; i < n; i++) plot((int)floorf(xpoint[i].x + 0.5f), (int)floorf(xpoint[i].y + 0.5f));
}

void Fl_Nug_Graphics_Driver::end_line() {
  if (n < 2) { end_points(); return; }
  STROKES();
  int d = 0;
  for (int i = 1; i < n; i++)
    bres((int)floorf(xpoint[i - 1].x + 0.5f), (int)floorf(xpoint[i - 1].y + 0.5f),
         (int)floorf(xpoint[i].x + 0.5f), (int)floorf(xpoint[i].y + 0.5f), &d);
}

void Fl_Nug_Graphics_Driver::end_polygon() {
  fixloop();
  if (n < 3) { end_line(); return; }
  fill_points(xpoint, n);
}

void Fl_Nug_Graphics_Driver::end_complex_polygon() {
  gap();
  if (n < 3) { end_line(); return; }
  fill_points(xpoint, n);       // (the loops end to end: even-odd, near enough)
}

// points round an ellipse, a1 to a2 degrees (counterclockwise from 3
// o'clock); pie: its center too, and filled; else a line
void Fl_Nug_Graphics_Driver::ellipse_points(double cx, double cy, double rx, double ry,
                                            double a1, double a2, int pie) {
  if (a2 < a1) { double t = a1; a1 = a2; a2 = t; }
  double r = rx > ry ? rx : ry;
  int steps = (int)(fabs(a2 - a1) / 360.0 * (r * 2 * M_PI) / 2) + 4;
  if (steps > 250) steps = 250;
  XPOINT p[252];
  int k = 0;
  if (pie && a2 - a1 < 360) { p[k].x = (float)cx; p[k].y = (float)cy; k++; }
  for (int i = 0; i <= steps; i++) {
    double a = (a1 + (a2 - a1) * i / steps) * M_PI / 180;
    p[k].x = (float)(cx + rx * cos(a));
    p[k].y = (float)(cy - ry * sin(a));
    k++;
  }
  if (pie) { fill_points(p, k); return; }
  STROKES();
  int d = 0;
  for (int i = 1; i < k; i++)
    bres((int)floorf(p[i - 1].x + 0.5f), (int)floorf(p[i - 1].y + 0.5f),
         (int)floorf(p[i].x + 0.5f), (int)floorf(p[i].y + 0.5f), &d);
}

void Fl_Nug_Graphics_Driver::arc(int x, int y, int w, int h, double a1, double a2) {
  if (w <= 0 || h <= 0) return;
  ellipse_points(x + (w - 1) / 2.0, y + (h - 1) / 2.0, (w - 1) / 2.0, (h - 1) / 2.0, a1, a2, 0);
}

void Fl_Nug_Graphics_Driver::pie(int x, int y, int w, int h, double a1, double a2) {
  if (w <= 0 || h <= 0) return;
  ellipse_points(x + w / 2.0 - 0.5, y + h / 2.0 - 0.5, w / 2.0, h / 2.0, a1, a2, 1);
}

void Fl_Nug_Graphics_Driver::circle(double x, double y, double r) {
  double xt = transform_x(x, y), yt = transform_y(x, y);
  double rx = r * (m.c ? sqrt(m.a * m.a + m.c * m.c) : fabs(m.a));
  double ry = r * (m.b ? sqrt(m.b * m.b + m.d * m.d) : fabs(m.d));
  ellipse_points(xt, yt, rx, ry, 0, 360, what == POLYGON);
}

// ---- fonts ----

struct nfont {
  char family[24];
  int style, px, ascent, descent, n;
  unsigned off, len;            // its glyphs in the file
  const unsigned char *blk;     // (read when first used)
  const unsigned char *recs;
  const unsigned char *ascii[128];
  int bold;                     // (drawn twice, a pixel apart: a pixel wider)
};

static int ffd = -1;
static nfont *nfonts;
static int nnfonts = -1;
static void fonts_rom();

static inline unsigned be16(const unsigned char *p) { return p[0] << 8 | p[1]; }
static inline unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static const unsigned char *glyph_find(const nfont *f, unsigned c) {
  int lo = 0, hi = f->n - 1;
  while (lo <= hi) {
    int mid = (lo + hi) >> 1;
    unsigned k = be16(f->recs + mid * 12);
    if (k == c) return f->recs + mid * 12;
    if (k < c) lo = mid + 1; else hi = mid - 1;
  }
  return 0;
}

// the table of fonts only: each one's glyphs read as it's first used (the
// file's 1.6 MB, a page at a time from a disk, is most of a minute)
static void fonts_load() {
  if (nnfonts >= 0) return;
  nnfonts = 0;
  const char *path = getenv("NUGFONTS");
  if (!path) path = "/usr/share/fonts/nugfonts.bin";
  ffd = open(path, O_RDONLY | O_CLOEXEC);
  if (ffd < 0) { Fl::warning("no fonts: %s", path); fonts_rom(); return; }
  unsigned char h[6];
  if (pread(ffd, h, 6, 0) != 6 || memcmp(h, "NUGF", 4)) { fonts_rom(); return; }
  int n = be16(h + 4);
  unsigned char *t = (unsigned char *)malloc(n * 34);
  struct stat st;
  fstat(ffd, &st);
  if (pread(ffd, t, n * 34, 6) != n * 34) { free(t); fonts_rom(); return; }
  nfonts = (nfont *)calloc(n, sizeof(nfont));
  for (int i = 0; i < n; i++) {
    const unsigned char *e = t + i * 34;
    nfont *f = nfonts + i;
    memcpy(f->family, e, 24);
    f->family[23] = 0;
    f->style = e[24]; f->px = e[25]; f->ascent = e[26]; f->descent = e[27];
    f->n = be16(e + 28);
    f->off = be32(e + 30);
  }
  for (int i = 0; i < n; i++)   // (each block runs to the next's)
    nfonts[i].len = (i + 1 < n ? nfonts[i + 1].off : (unsigned)st.st_size) - nfonts[i].off;
  free(t);
  nnfonts = n;
  fonts_rom();
}

// ---- Chicago, from the ROM ----

// (the ROM: the kernel's nugget.rom= its physical address, mapped from
// /dev/mem as the desktop does -- or NUGROM, a ROM's file, for testing)
static const unsigned char *rom_get(unsigned long *size) {
  if (const char *path = getenv("NUGROM")) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) < 0) { if (fd >= 0) close(fd); return 0; }
    unsigned char *b = (unsigned char *)malloc(st.st_size);
    if (b && pread(fd, b, st.st_size, 0) != st.st_size) { free(b); b = 0; }
    close(fd);
    *size = st.st_size;
    return b;
  }
  char c[512];
  int fd = open("/proc/cmdline", O_RDONLY | O_CLOEXEC), n;
  if (fd < 0) return 0;
  n = read(fd, c, sizeof c - 1);
  close(fd);
  c[n > 0 ? n : 0] = 0;
  const char *p = strstr(c, "nugget.rom=");
  unsigned long a = p ? strtoul(p + 11, 0, 16) : 0;
  if (!a || (fd = open("/dev/mem", O_RDONLY | O_CLOEXEC)) < 0) return 0;
  void *m = mmap(0, 0x100000, PROT_READ, MAP_SHARED, fd, a);
  close(fd);
  if (m == MAP_FAILED) return 0;
  *size = 0x100000;
  return (const unsigned char *)m;
}

// FONT 12 in the ROM (the desktop's rom_font): a resource map's, or the
// 32-bit clean ROMs' list's (the IIci's, the IIsi's, BMOW's SE/30 ROM)
static const unsigned char *rom_font12(const unsigned char *r, unsigned long size) {
  unsigned long m = be32(r + 0x1a);
  if (m < 0x100 || m + 36 > size) return 0;
  if (be16(r + 8) >= 0x0300) {
    unsigned long o = be32(r + m);
    for (int i = 0; i < 4096 && o >= 0x100 && o + 24 <= size; i++) {
      const unsigned char *e = r + o;
      if (!memcmp(e + 16, "FONT", 4) && be16(e + 20) == 12) {
        unsigned long d = be32(e + 12);
        return d + 26 < size ? r + d : 0;
      }
      o = be32(e + 8);
    }
    return 0;
  }
  const unsigned char *map = r + m + 4, *tl = map + be16(map + 24);
  if (tl + 2 > r + size) return 0;
  int nt = be16(tl) + 1;
  for (int i = 0; i < nt && i < 64; i++) {
    const unsigned char *t = tl + 2 + 8 * i;
    if (t + 8 > r + size || memcmp(t, "FONT", 4)) continue;
    for (int j = 0; j <= (int)be16(t + 4); j++) {
      const unsigned char *e = tl + be16(t + 6) + 12 * j;
      if (e + 8 > r + size || be16(e) != 12) continue;
      unsigned long d = (unsigned long)be32(e + 4) & 0xffffff;
      return d + 26 < size ? r + d : 0;
    }
  }
  return 0;
}

// Mac Roman's upper half as Unicode
static const unsigned short MACROMAN[128] = {
  0xC4, 0xC5, 0xC7, 0xC9, 0xD1, 0xD6, 0xDC, 0xE1, 0xE0, 0xE2, 0xE4, 0xE3, 0xE5, 0xE7, 0xE9, 0xE8,
  0xEA, 0xEB, 0xED, 0xEC, 0xEE, 0xEF, 0xF1, 0xF3, 0xF2, 0xF4, 0xF6, 0xF5, 0xFA, 0xF9, 0xFB, 0xFC,
  0x2020, 0xB0, 0xA2, 0xA3, 0xA7, 0x2022, 0xB6, 0xDF, 0xAE, 0xA9, 0x2122, 0xB4, 0xA8, 0x2260, 0xC6, 0xD8,
  0x221E, 0xB1, 0x2264, 0x2265, 0xA5, 0xB5, 0x2202, 0x2211, 0x220F, 0x3C0, 0x222B, 0xAA, 0xBA, 0x3A9, 0xE6, 0xF8,
  0xBF, 0xA1, 0xAC, 0x221A, 0x192, 0x2248, 0x2206, 0xAB, 0xBB, 0x2026, 0xA0, 0xC0, 0xC3, 0xD5, 0x152, 0x153,
  0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0xF7, 0x25CA, 0xFF, 0x178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
  0x2021, 0xB7, 0x201A, 0x201E, 0x2030, 0xC2, 0xCA, 0xC1, 0xCB, 0xC8, 0xCD, 0xCE, 0xCF, 0xCC, 0xD3, 0xD4,
  0xF8FF, 0xD2, 0xDA, 0xDB, 0xD9, 0x131, 0x2C6, 0x2DC, 0xAF, 0x2D8, 0x2D9, 0x2DA, 0xB8, 0x2DD, 0x2DB, 0x2C7,
};

// the ROM's Chicago as one of ours: its glyphs as the file's records (12
// bytes: Unicode, advance, width, height, x offset, bottom above the
// baseline, its bits' offset), sorted, the bits after them -- 0 if none
static bool rom_chicago(nfont *f) {
  unsigned long size = 0;
  const unsigned char *r = rom_get(&size), *ft;
  if (!r || !(ft = rom_font12(r, size))) return false;
  int fc = be16(ft + 2), lc = be16(ft + 4), kern = (short)be16(ft + 8);
  int h = be16(ft + 14), asc = be16(ft + 18), rw = be16(ft + 24);
  if (fc > 32 || lc < 126 || lc > 255 || h < 8 || h > 20 || rw < 1 || asc > h) return false;
  const unsigned char *bits = ft + 26, *loc = bits + rw * 2 * h, *ow = loc + 2 * (lc - fc + 3);
  if (ow + 2 * (lc - fc + 3) > r + size) return false;
  struct gl { unsigned u; int c; } gs[256];
  int n = 0;
  for (int c = 32; c <= lc; c++) {
    if (c == 127) continue;
    if (be16(ow + 2 * (c - fc)) == 0xffff) continue;   // (a missing one)
    unsigned u = c < 128 ? c : MACROMAN[c - 128];
    int k = n++;
    while (k > 0 && gs[k - 1].u > u) { gs[k] = gs[k - 1]; k--; }
    gs[k].u = u; gs[k].c = c;
  }
  int nb_max = (lc + 16) / 8;
  unsigned char *b = (unsigned char *)calloc(1, n * 12 + n * h * 4 + nb_max);
  if (!b) return false;
  unsigned off = n * 12;
  for (int i = 0; i < n; i++) {
    int c = gs[i].c, owv = be16(ow + 2 * (c - fc));
    int x0 = be16(loc + 2 * (c - fc)), x1 = be16(loc + 2 * (c - fc) + 2), gw = x1 - x0;
    if (gw < 0 || gw > 32) gw = 0;
    unsigned char *e = b + i * 12;
    e[0] = gs[i].u >> 8; e[1] = gs[i].u;
    e[2] = owv & 0xff;                          // its advance
    e[3] = gw; e[4] = gw ? h : 0;
    e[5] = (signed char)((owv >> 8) + kern);
    e[6] = (signed char)(asc - h);              // (its bottom, under the baseline)
    e[8] = off >> 24; e[9] = off >> 16; e[10] = off >> 8; e[11] = off;
    int nb = (gw + 7) >> 3;
    for (int y = 0; y < h && gw; y++)
      for (int x = 0; x < gw; x++)
        if (bits[y * rw * 2 + (x0 + x) / 8] >> (7 - (x0 + x) % 8) & 1)
          b[off + y * nb + x / 8] |= 0x80 >> (x % 8);
    off += nb * h;
  }
  strcpy(f->family, "Chicago");
  f->style = 0; f->px = 12; f->ascent = asc; f->descent = h - asc; f->n = n;
  f->off = 0; f->len = off;
  f->blk = f->recs = b;
  for (int c = 32; c < 128; c++) f->ascii[c] = glyph_find(f, c);
  return true;
}

// (Chicago and its bold after the file's fonts: their glyphs the same)
static void fonts_rom() {
  nfont c;
  memset(&c, 0, sizeof c);
  if (!rom_chicago(&c)) return;
  nfont *a = (nfont *)realloc(nfonts, (nnfonts + 2) * sizeof(nfont));
  if (!a) return;
  nfonts = a;
  nfonts[nnfonts] = c;
  nfonts[nnfonts + 1] = c;
  nfonts[nnfonts + 1].style = 1;
  nfonts[nnfonts + 1].bold = 1;
  nnfonts += 2;
}

static nfont *font_ready(nfont *f) {
  if (!f || f->blk) return f;
  unsigned char *b = (unsigned char *)malloc(f->len);
  if (!b || pread(ffd, b, f->len, f->off) != (ssize_t)f->len) {
    free(b);
    static const unsigned char none[12] = { 0 };
    f->blk = f->recs = none;
    f->n = 0;
    return f;
  }
  f->blk = b;
  f->recs = b;
  for (int c = 32; c < 128; c++) f->ascii[c] = glyph_find(f, c);
  return f;
}

static inline const unsigned char *gbits(const nfont *f, const unsigned char *g) {
  return f->blk + (be32(g + 8) - f->off);
}

static inline const unsigned char *glyph(const nfont *f, unsigned c) {
  const unsigned char *g = c < 128 ? f->ascii[c] : glyph_find(f, c);
  if (!g) {
    if (c == 0xA0) return f->ascii[' '];
    if (c == 0x2018 || c == 0x2019) return f->ascii['\''];
    if (c == 0x201C || c == 0x201D) return f->ascii['"'];
    if (c == 0x2013 || c == 0x2014) return f->ascii['-'];
    g = f->ascii['?'];
  }
  return g;
}

// the faces: FLTK's 16, then any Fl::set_fonts adds -- "Family", with
// " bold", " italic" after it
static Fl_Fontdesc built_in_table[] = {
  { "Helvetica" }, { "Helvetica bold" }, { "Helvetica italic" }, { "Helvetica bold italic" },
  { "Courier" }, { "Courier bold" }, { "Courier italic" }, { "Courier bold italic" },
  { "Times" }, { "Times bold" }, { "Times italic" }, { "Times bold italic" },
  { "Symbol" }, { "Courier" }, { "Courier bold" }, { "Symbol" },
};
FL_EXPORT Fl_Fontdesc *fl_fonts = built_in_table;

Fl_Fontdesc *Fl_Nug_Graphics_Driver::calc_fl_fonts() { return built_in_table; }
const char *Fl_Nug_Graphics_Driver::font_name(int num) { return fl_fonts[num].name; }
void Fl_Nug_Graphics_Driver::font_name(int num, const char *name) {
  fl_fonts[num].name = name;
  fl_fonts[num].fontname[0] = 0;
  fl_fonts[num].first = 0;
}

static void face_parse(const char *name, char *family, int *style) {
  *style = 0;
  snprintf(family, 24, "%s", name ? name : "Helvetica");
  for (;;) {
    size_t l = strlen(family);
    if (l > 7 && !strcasecmp(family + l - 7, " italic")) { family[l - 7] = 0; *style |= 2; continue; }
    if (l > 8 && !strcasecmp(family + l - 8, " oblique")) { family[l - 8] = 0; *style |= 2; continue; }
    if (l > 5 && !strcasecmp(family + l - 5, " bold")) { family[l - 5] = 0; *style |= 1; continue; }
    break;
  }
}

// the nearest size of the face: its style, else the plain one, else Helvetica
static nfont *font_pick(const char *name, int px) {
  fonts_load();
  if (!nnfonts) return 0;
  char fam[24];
  int st;
  face_parse(name, fam, &st);
  for (int pass = 0; pass < 4; pass++) {
    const char *f = pass < 2 ? fam : "Helvetica";
    int s = pass & 1 ? 0 : st;
    nfont *best = 0;
    for (int i = 0; i < nnfonts; i++) {
      nfont *c = nfonts + i;
      if (c->style != s || strcasecmp(c->family, f)) continue;
      if (!best || abs(c->px - px) < abs(best->px - px) ||
          (abs(c->px - px) == abs(best->px - px) && c->px < best->px))
        best = c;
    }
    if (best) return font_ready(best);
  }
  return font_ready(nfonts);
}

// (the faces and sizes picked, remembered: FLTK sets the font again for
// nearly every character it measures -- Fl_Text_Display a character at a
// time -- and font_pick's search of every font by name, each time, was
// most of a key typed into a message; forgotten when a face is renamed)
#define FONT_MEMO 32
static struct { Fl_Font face; Fl_Fontsize size; nfont *f; } font_memo[FONT_MEMO];
static int font_memo_n;

void Fl_Nug_Graphics_Driver::font(Fl_Font face, Fl_Fontsize fsize) {
  if (face < 0) {                       // (Fl::set_font's reset: a face renamed)
    font_face_ = 0; size_ = 0; font_ = 0;
    font_memo_n = 0;
    return;
  }
  if (fsize <= 0) fsize = 12;
  if (font_ && face == font_face_ && fsize == size_) return;
  font_face_ = face;
  size_ = fsize;
  for (int i = 0; i < font_memo_n; i++)
    if (font_memo[i].face == face && font_memo[i].size == fsize) {
      font_ = font_memo[i].f;
      return;
    }
  font_ = font_pick(fl_fonts[face].name, fsize);
  int k = font_memo_n < FONT_MEMO ? font_memo_n++ : (int)(face * 7 + fsize) % FONT_MEMO;
  font_memo[k].face = face;
  font_memo[k].size = fsize;
  font_memo[k].f = (nfont *)font_;
}

static int nfont_count;
Fl_Font Fl_Nug_Graphics_Driver::set_fonts(const char *) {
  if (nfont_count) return FL_FREE_FONT + nfont_count;
  fonts_load();
  for (int i = 0; i < nnfonts; i++) {
    nfont *f = nfonts + i;
    if (i && !strcmp(f->family, nfonts[i - 1].family) && f->style == nfonts[i - 1].style) continue;
    char *name = (char *)malloc(48);
    snprintf(name, 48, "%s%s%s", f->family, f->style & 1 ? " bold" : "", f->style & 2 ? " italic" : "");
    Fl::set_font((Fl_Font)(FL_FREE_FONT + nfont_count), name);
    nfont_count++;
  }
  return FL_FREE_FONT + nfont_count;
}

const char *Fl_Nug_Graphics_Driver::get_font_name(Fl_Font fnum, int *ap) {
  const char *name = fl_fonts[fnum].name;
  if (ap) {
    char fam[24];
    int st;
    face_parse(name, fam, &st);
    *ap = (st & 1 ? FL_BOLD : 0) | (st & 2 ? FL_ITALIC : 0);
  }
  return name;
}

int Fl_Nug_Graphics_Driver::get_font_sizes(Fl_Font fnum, int *&sizep) {
  static int sizes[32];
  char fam[24];
  int st, n = 0;
  fonts_load();
  face_parse(fl_fonts[fnum].name, fam, &st);
  for (int i = 0; i < nnfonts && n < 32; i++)
    if (nfonts[i].style == st && !strcasecmp(nfonts[i].family, fam)) sizes[n++] = nfonts[i].px;
  sizep = sizes;
  return n;
}

int Fl_Nug_Graphics_Driver::height() {
  nfont *f = (nfont *)font_;
  return f ? f->ascent + f->descent : size_;
}

int Fl_Nug_Graphics_Driver::descent() {
  nfont *f = (nfont *)font_;
  return f ? f->descent : 0;
}

double Fl_Nug_Graphics_Driver::width(const char *s, int n) {
  nfont *f = (nfont *)font_;
  if (!f) return 0;
  const char *e = s + n;
  int w = 0;
  while (s < e) {
    unsigned c = (unsigned char)*s;
    if (c < 128) s++;
    else { int l; c = fl_utf8decode(s, e, &l); s += l; }
    const unsigned char *g = glyph(f, c);
    if (g) w += (signed char)g[2] + f->bold;
  }
  return w;
}

double Fl_Nug_Graphics_Driver::width(unsigned int c) {
  nfont *f = (nfont *)font_;
  if (!f) return 0;
  const unsigned char *g = glyph(f, c);
  return g ? (signed char)g[2] + f->bold : 0;
}

void Fl_Nug_Graphics_Driver::text_extents(const char *s, int n, int &dx, int &dy, int &w, int &h) {
  nfont *f = (nfont *)font_;
  dx = dy = w = h = 0;
  if (!f) return;
  const char *e = s + n;
  int x = 0, x0 = 1 << 20, x1 = -(1 << 20), top = -(1 << 20), bot = 1 << 20;
  while (s < e) {
    int l = 1;
    unsigned c = (unsigned char)*s;
    if (c >= 128) c = fl_utf8decode(s, e, &l);
    s += l;
    const unsigned char *g = glyph(f, c);
    if (!g) continue;
    int gw = g[3], gh = g[4], gx = (signed char)g[5], gy = (signed char)g[6];
    if (gw && gh) {
      if (x + gx < x0) x0 = x + gx;
      if (x + gx + gw > x1) x1 = x + gx + gw;
      if (gy + gh > top) top = gy + gh;
      if (gy < bot) bot = gy;
      x1 += f->bold;
    }
    x += (signed char)g[2] + f->bold;
  }
  if (x1 < x0) return;
  dx = x0; dy = -top; w = x1 - x0; h = top - bot;
}

void Fl_Nug_Graphics_Driver::text_run(const char *s, int n, int x, int y) {
  nfont *f = (nfont *)font_;
  if (!f || !dst) return;
  const char *e = s + n;
  int lx = x;
  while (s < e) {
    int l = 1;
    unsigned c = (unsigned char)*s;
    if (c >= 128) c = fl_utf8decode(s, e, &l);
    s += l;
    const unsigned char *g = glyph(f, c);
    if (!g) continue;
    int gw = g[3], gh = g[4], gx0 = lx + (signed char)g[5];
    int top = y - (signed char)g[6] - gh;
    lx += (signed char)g[2] + f->bold;
    for (int gx = gx0; gx <= gx0 + f->bold; gx++) {   // (bold: twice, a pixel apart)
    if (!gw || !gh || gx >= cx1 || gx + gw <= cx0 || top >= cy1 || top + gh <= cy0) continue;
    const unsigned char *b = gbits(f, g);
    int nb = (gw + 7) >> 3;
    int ma = gx > cx0 ? gx : cx0, mb = gx + gw < cx1 ? gx + gw : cx1;   // (the columns drawn)
    for (int r = 0; r < gh; r++, b += nb) {
      int yy = top + r;
      if (yy < cy0 || yy >= cy1) continue;
      if (dst->pix) {                   // (each of its pixels the letter's color)
        unsigned char *d = dst->pix + (size_t)yy * dst->w, c8 = line8_[0][0];
        for (int px = ma; px < mb; px++) {
          int i = px - gx;
          if (b[i >> 3] & (0x80 >> (i & 7))) d[px] = c8;
        }
        continue;
      }
      nugword *row = dst->bits + (size_t)yy * dst->stride;
      nugword pw = linew_[yy & 7];
      for (int k = 0; k < nb; k++) {
        if (!b[k]) continue;
        int px = gx + 8 * k;
        unsigned v = (unsigned)b[k] << (24 - (px & 15));   // (its top bit at px's place)
        int w = px >> 4;
        for (int h2 = 0; h2 < 2; h2++, w++) {
          nugword bits = h2 ? (nugword)(v & 0xFFFF) : (nugword)(v >> 16);
          if (!bits) continue;
          int a = w * 16 > ma ? w * 16 : ma, bb = w * 16 + 16 < mb ? w * 16 + 16 : mb;
          if (a >= bb) continue;
          nugword m = bits & lmask(a - w * 16, bb - w * 16);
          row[w] = (row[w] & ~m) | (pw & m);
        }
      }
    }
    nug_dirty(dst, ma, top > cy0 ? top : cy0, mb, top + gh < cy1 ? top + gh : cy1);
    }
  }
}

void Fl_Nug_Graphics_Driver::draw(const char *str, int n, int x, int y) { text_run(str, n, x, y); }
void Fl_Nug_Graphics_Driver::draw(int, const char *str, int n, int x, int y) { text_run(str, n, x, y); }
void Fl_Nug_Graphics_Driver::rtl_draw(const char *str, int n, int x, int y) {
  text_run(str, n, x - (int)width(str, n), y);
}

// ---- pictures: dithered ----

inline void Fl_Nug_Graphics_Driver::image_px8(int x, int y, int r, int g, int b) {
  int t = BAYER[y & 7][x & 7];
  dst->pix[(size_t)y * dst->w + x] = PAL8_CUBE(lv8[t][r], lv8[t][g], lv8[t][b]);
}

inline void Fl_Nug_Graphics_Driver::image_px(int x, int y, int lum) {
  nugword *p = dst->bits + (size_t)y * dst->stride + (x >> 4);
  nugword m = (nugword)(0x8000u >> (x & 15));
  if (lum < BAYER[y & 7][x & 7] * 4 + 2) *p |= m; else *p &= ~m;
}

// rows of pixels (D bytes each: gray, gray + alpha, RGB, RGBA; L a row's
// bytes, 0: W * D) at X, Y
void Fl_Nug_Graphics_Driver::draw_image_buf(const uchar *buf, int X, int Y, int W, int H, int D, int L, int mono) {
  if (!dst || W <= 0 || H <= 0) return;
  if (!L) L = W * D;
  int x0 = X > cx0 ? X : cx0, x1 = X + W < cx1 ? X + W : cx1;
  int y0 = Y > cy0 ? Y : cy0, y1 = Y + H < cy1 ? Y + H : cy1;
  if (x0 >= x1 || y0 >= y1) return;
  int gray = mono || D < 3, alpha = gray ? D == 2 : D == 4;
  if (dst->pix) {                       // (in color: dithered over the cube)
    if (!lv8_made) lv8_make();
    for (int y = y0; y < y1; y++) {
      const uchar *p = buf + (long)(y - Y) * L + (long)(x0 - X) * D;
      for (int x = x0; x < x1; x++, p += D) {
        if (alpha && p[D - 1] < 128) continue;
        if (gray) image_px8(x, y, p[0], p[0], p[0]);
        else image_px8(x, y, p[0], p[1], p[2]);
      }
    }
    nug_dirty(dst, x0, y0, x1, y1);
    return;
  }
  for (int y = y0; y < y1; y++) {
    const uchar *p = buf + (long)(y - Y) * L + (long)(x0 - X) * D;
    for (int x = x0; x < x1; x++, p += D) {
      if (alpha && p[D - 1] < 128) continue;
      image_px(x, y, gray ? p[0] : lum_of(p[0], p[1], p[2]));
    }
  }
  nug_dirty(dst, x0, y0, x1, y1);
}

void Fl_Nug_Graphics_Driver::draw_image(const uchar *buf, int X, int Y, int W, int H, int D, int L) {
  draw_image_buf(buf, X, Y, W, H, D, L, 0);
}

void Fl_Nug_Graphics_Driver::draw_image_mono(const uchar *buf, int X, int Y, int W, int H, int D, int L) {
  draw_image_buf(buf, X, Y, W, H, D, L, 1);
}

void Fl_Nug_Graphics_Driver::draw_image(Fl_Draw_Image_Cb cb, void *data, int X, int Y, int W, int H, int D) {
  if (W <= 0 || H <= 0) return;
  uchar *row = new uchar[(size_t)W * D];
  for (int r = 0; r < H; r++) {
    if (Y + r < cy0 || Y + r >= cy1) continue;
    cb(data, 0, r, W, row);
    draw_image_buf(row, X, Y + r, W, 1, D, 0, 0);
  }
  delete[] row;
}

void Fl_Nug_Graphics_Driver::draw_image_mono(Fl_Draw_Image_Cb cb, void *data, int X, int Y, int W, int H, int D) {
  if (W <= 0 || H <= 0) return;
  uchar *row = new uchar[(size_t)W * D];
  for (int r = 0; r < H; r++) {
    if (Y + r < cy0 || Y + r >= cy1) continue;
    cb(data, 0, r, W, row);
    draw_image_buf(row, X, Y + r, W, 1, D, 0, 1);
  }
  delete[] row;
}

void Fl_Nug_Graphics_Driver::draw_rgb(Fl_RGB_Image *img, int XP, int YP, int WP, int HP, int cx, int cy) {
  if (!img->d() || !img->array) { draw_empty(img, XP, YP); return; }
  int X, Y, W, H;
  if (start_image(img, XP, YP, WP, HP, cx, cy, X, Y, W, H)) return;
  int D = img->d(), L = img->ld() ? img->ld() : img->data_w() * D;
  const uchar *a = (const uchar *)img->array;
  if (img->w() == img->data_w() && img->h() == img->data_h()) {
    draw_image_buf(a + (long)cy * L + (long)cx * D, X, Y, W, H, D, L, 0);
    return;
  }
  // (drawn at another size: the nearest pixel of its own)
  uchar *row = new uchar[(size_t)W * D];
  for (int r = 0; r < H; r++) {
    int sy = (int)((long)(cy + r) * img->data_h() / img->h());
    for (int c = 0; c < W; c++) {
      int sx = (int)((long)(cx + c) * img->data_w() / img->w());
      memcpy(row + c * D, a + (long)sy * L + (long)sx * D, D);
    }
    draw_image_buf(row, X, Y + r, W, 1, D, 0, 0);
  }
  delete[] row;
}

void Fl_Nug_Graphics_Driver::draw_pixmap(Fl_Pixmap *pxm, int XP, int YP, int WP, int HP, int cx, int cy) {
  Fl_RGB_Image rgb(pxm, FL_WHITE);
  rgb.scale(pxm->w(), pxm->h(), 0, 1);
  draw_rgb(&rgb, XP, YP, WP, HP, cx, cy);
}

void Fl_Nug_Graphics_Driver::draw_bitmap(Fl_Bitmap *bm, int XP, int YP, int WP, int HP, int cx, int cy) {
  int X, Y, W, H;
  if (start_image(bm, XP, YP, WP, HP, cx, cy, X, Y, W, H)) return;
  int bw = (bm->data_w() + 7) >> 3;
  const uchar *a = bm->array;
  for (int r = 0; r < H; r++) {
    int sy = (int)((long)(cy + r) * bm->data_h() / bm->h());
    for (int c = 0; c < W; c++) {
      int sx = (int)((long)(cx + c) * bm->data_w() / bm->w());
      if (a[sy * bw + (sx >> 3)] & (1 << (sx & 7))) { STROKES(); plot(X + c, Y + r); }  // (XBM: bit 0 leftmost)
    }
  }
}

void Fl_Nug_Graphics_Driver::copy_offscreen(int x, int y, int w, int h, Fl_Offscreen pixmap, int srcx, int srcy) {
  NugBitmap *src = (NugBitmap *)pixmap;
  if (!src || !dst) return;
  // (cut to the clip first: the blit itself cuts only to the pictures)
  int X, Y, W, H;
  if (x < cx0) { srcx += cx0 - x; w -= cx0 - x; x = cx0; }
  if (y < cy0) { srcy += cy0 - y; h -= cy0 - y; y = cy0; }
  if (x + w > cx1) w = cx1 - x;
  if (y + h > cy1) h = cy1 - y;
  (void)X; (void)Y; (void)W; (void)H;
  if (w <= 0 || h <= 0) return;
  nug_blit(dst, x, y, src, srcx, srcy, w, h);
}
