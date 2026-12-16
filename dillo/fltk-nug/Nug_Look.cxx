//
// Nug_Look.cxx: the desktop's look for an FLTK app (FL/Nug_Look.H) -- drawn
// as nugdesk.c draws its own: rrect's corners, rbutton's ring, the Alert
// and Zone pop-ups' frame and triangle, the fields' frame, draw_scrollbar's
// gray and white.
//

#include <FL/Nug_Look.H>
#include <FL/fl_draw.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Input.H>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>

Fl_Font NUG_TEXT_FONT = FL_FREE_FONT;

// a black line, 1 pixel, as a fill: x0..x1 by y0..y1, not including the ends
static void line_fill(int x0, int y0, int x1, int y1) { fl_rectf(x0, y0, x1 - x0, y1 - y0); }

// nugdesk.c's rrect: its corners cut by a pixel
static void rrect(int x, int y, int w, int h) {
  fl_color(FL_BLACK);
  line_fill(x + 2, y, x + w - 2, y + 1);
  line_fill(x + 2, y + h - 1, x + w - 2, y + h);
  line_fill(x, y + 2, x + 1, y + h - 2);
  line_fill(x + w - 1, y + 2, x + w, y + h - 2);
  line_fill(x + 1, y + 1, x + 2, y + 2);
  line_fill(x + w - 2, y + 1, x + w - 1, y + 2);
  line_fill(x + 1, y + h - 2, x + 2, y + h - 1);
  line_fill(x + w - 2, y + h - 2, x + w - 1, y + h - 1);
}

static void button_in(int x, int y, int w, int h, Fl_Color c) {
  fl_color(c);
  fl_rectf(x + 1, y + 2, w - 2, h - 4);
  fl_rectf(x + 2, y + 1, w - 4, h - 2);
  rrect(x, y, w, h);
}

static void button_box(int x, int y, int w, int h, Fl_Color c) { button_in(x, y, w, h, c); }

// the default: two rings around, a pixel's gap, then the button
static void default_box(int x, int y, int w, int h, Fl_Color c) {
  rrect(x, y, w, h);
  rrect(x + 1, y + 1, w - 2, h - 2);
  fl_color(FL_WHITE);
  fl_rectf(x + 2, y + 2, w - 4, 2);
  fl_rectf(x + 2, y + h - 4, w - 4, 2);
  fl_rectf(x + 2, y + 4, 2, h - 8);
  fl_rectf(x + w - 4, y + 4, 2, h - 8);
  button_in(x + 4, y + 4, w - 8, h - 8, c);
}

// a square box framed: a scroll bar's arrows and thumb, what's "up" else
static void square_box(int x, int y, int w, int h, Fl_Color c) {
  fl_color(c);
  fl_rectf(x + 1, y + 1, w - 2, h - 2);
  fl_color(FL_BLACK);
  fl_rect(x, y, w, h);
}

// a field's, a list's: a black frame
static void frame_box(int x, int y, int w, int h, Fl_Color c) {
  fl_color(c);
  fl_rectf(x + 1, y + 1, w - 2, h - 2);
  fl_color(FL_BLACK);
  fl_rect(x, y, w, h);
}

// a menu's (a pop-up's list): framed, its shadow along the right and the
// bottom, as the Alert list's
static void menu_box(int x, int y, int w, int h, Fl_Color c) {
  fl_color(c);
  fl_rectf(x + 1, y + 1, w - 3, h - 3);
  fl_color(FL_BLACK);
  fl_rect(x, y, w - 1, h - 1);
  line_fill(x + 2, y + h - 1, x + w, y + h);
  line_fill(x + w - 1, y + 2, x + w, y + h);
}

void nug_dim(int x, int y, int w, int h) {
  fl_color(NUG_DIMMED);
  fl_rectf(x, y, w, h);
}

void nug_look() {
  static bool done;
  if (done) return;
  done = true;
  Fl::set_boxtype(NUG_BUTTON_BOX, button_box, 3, 2, 6, 4);
  Fl::set_boxtype(NUG_BUTTON_DOWN_BOX, button_box, 3, 2, 6, 4);
  Fl::set_boxtype(NUG_DEFAULT_BOX, default_box, 7, 6, 14, 12);
  Fl::set_boxtype(NUG_DEFAULT_DOWN_BOX, default_box, 7, 6, 14, 12);
  Fl::set_boxtype(NUG_MENU_BOX, menu_box, 1, 1, 3, 3);
  Fl::set_boxtype(NUG_FRAME_BOX, frame_box, 1, 1, 2, 2);
  // (FLTK's own: "up" a square framed box -- a scroll bar's parts; "down"
  // a field's frame)
  Fl::set_boxtype(FL_UP_BOX, square_box, 1, 1, 2, 2);
  Fl::set_boxtype(FL_DOWN_BOX, frame_box, 1, 1, 2, 2);
  Fl::set_boxtype(FL_THIN_UP_BOX, square_box, 1, 1, 2, 2);
  Fl::set_boxtype(FL_THIN_DOWN_BOX, frame_box, 1, 1, 2, 2);
  Fl::set_boxtype(FL_UP_FRAME, FL_BORDER_FRAME);
  Fl::set_boxtype(FL_DOWN_FRAME, FL_BORDER_FRAME);
  // the colors: white grounds; the scroll bar's track (FL_DARK2) the gray;
  // what's selected black
  Fl::background(255, 255, 255);
  Fl::background2(255, 255, 255);
  Fl::foreground(0, 0, 0);
  Fl::set_color(FL_DARK2, 128, 128, 128);
  Fl::set_color(FL_SELECTION_COLOR, 0, 0, 0);
  // the fonts: Chicago for the app's own words; Helvetica kept for what's read
  Fl::set_font(NUG_TEXT_FONT + 0, "Helvetica");
  Fl::set_font(NUG_TEXT_FONT + 1, "Helvetica bold");
  Fl::set_font(NUG_TEXT_FONT + 2, "Helvetica italic");
  Fl::set_font(NUG_TEXT_FONT + 3, "Helvetica bold italic");
  Fl::set_font(FL_HELVETICA, "Chicago");
  Fl::set_font(FL_HELVETICA_BOLD, "Chicago bold");
  Fl::set_font(FL_HELVETICA_ITALIC, "Chicago");
  Fl::set_font(FL_HELVETICA_BOLD_ITALIC, "Chicago bold");
  FL_NORMAL_SIZE = 12;
  Fl::scrollbar_size(16);
  Fl::visible_focus(0);
  Fl::menu_linespacing(4);
}

// ---- the button ----

Nug_Button::Nug_Button(int X, int Y, int W, int H, const char *L, bool def)
  : Fl_Button(X, Y, W, H, L), def_(def) {
  box(def ? NUG_DEFAULT_BOX : NUG_BUTTON_BOX);
  down_box(def ? NUG_DEFAULT_DOWN_BOX : NUG_BUTTON_DOWN_BOX);
  color(FL_WHITE);
  selection_color(FL_BLACK);
  labelsize(12);
  if (def) shortcut(FL_Enter);
}

void Nug_Button::draw() {
  Fl_Button::draw();
  if (!active_r()) {
    int i = def_ ? 5 : 1;
    nug_dim(x() + i, y() + i, w() - 2 * i, h() - 2 * i);
  }
}

int Nug_Button::handle(int e) {
  // (Return pushes the default even where a field has the focus)
  if (def_ && e == FL_SHORTCUT && (Fl::event_key() == FL_Enter || Fl::event_key() == FL_KP_Enter)) {
    if (!active_r()) return 0;
    simulate_key_action();
    do_callback(FL_REASON_SELECTED);
    return 1;
  }
  return Fl_Button::handle(e);
}

// ---- the pop-up menu ----

Nug_Choice::Nug_Choice(int X, int Y, int W, int H, const char *L) : Fl_Choice(X, Y, W, H, L) {
  box(NUG_FRAME_BOX);
  menu_box(NUG_MENU_BOX);
  color(FL_WHITE);
  selection_color(FL_BLACK);
  down_box(FL_FLAT_BOX);
  textsize(12);
  labelsize(12);
}

void Nug_Choice::draw() {
  int X = x(), Y = y(), W = w(), H = h();
  fl_color(FL_WHITE);
  fl_rectf(X + 1, Y + 1, W - 2, H - 2);
  fl_color(FL_BLACK);
  fl_rect(X, Y, W, H);
  for (int i = 0; i < 5; i++)             // (its triangle: a list)
    line_fill(X + W - 16 + i, Y + (H - 5) / 2 + i, X + W - 7 - i, Y + (H - 5) / 2 + i + 1);
  if (mvalue()) {
    Fl_Menu_Item m = *mvalue();
    m.labelfont(textfont());
    m.labelsize(textsize());
    m.labelcolor(textcolor());
    fl_push_clip(X + 1, Y + 1, W - 20, H - 2);
    m.draw(X + 4, Y, W - 24, H, this);
    fl_pop_clip();
  }
  draw_label();
  if (!active_r()) nug_dim(X + 1, Y + 1, W - 2, H - 2);
}

// ---- the check box ----

Nug_Check::Nug_Check(int X, int Y, int W, int H, const char *L) : Fl_Check_Button(X, Y, W, H, L) {
  labelsize(12);
}

void Nug_Check::draw() {
  int bx = x() + 2, by = y() + (h() - 11) / 2;
  fl_color(color());
  fl_rectf(x(), y(), w(), h());
  fl_color(FL_WHITE);
  fl_rectf(bx + 1, by + 1, 9, 9);
  fl_color(FL_BLACK);
  fl_rect(bx, by, 11, 11);
  if (value())                            // (a cross, as the Mac's)
    for (int k = 0; k < 9; k++) {
      line_fill(bx + 1 + k, by + 1 + k, bx + 2 + k, by + 2 + k);
      line_fill(bx + 9 - k, by + 1 + k, bx + 10 - k, by + 2 + k);
    }
  draw_label(x() + 18, y(), w() - 18, h());
  if (!active_r()) nug_dim(x(), y(), w(), h());
}

// ---- the alerts ----

// a window of words and buttons, shown till one's pushed: its number (0
// the leftmost; Escape or the close box: 0)
static int ask_done;
static void ask_cb(Fl_Widget *, void *d) { ask_done = (int)(long)d; }

class Nug_Alert_Window : public Fl_Window {
public:
  Nug_Alert_Window(int W, int H) : Fl_Window(W, H) {}
  int handle(int e) override {
    if (e == FL_SHORTCUT && Fl::event_key() == FL_Escape) { ask_done = 0; return 1; }
    return Fl_Window::handle(e);
  }
};

static int ask_run(const char *msg, const char *b0, const char *b1, Fl_Input **in,
                   const char *def) {
  nug_look();
  int W = 340, tw = W - 32, th = 0;
  fl_font(FL_HELVETICA, 12);
  fl_measure(msg, tw, th, 0);           // (wrapped to the width: its height)
  tw = W - 32;
  int H = 14 + th + 12 + (in ? 26 : 0) + 30 + 10;
  Nug_Alert_Window *w = new Nug_Alert_Window(W, H);
  Fl_Box *t = new Fl_Box(16, 14, tw, th, msg);
  t->align(FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
  t->labelsize(12);
  Fl_Input *f = 0;
  if (in) {
    f = new Fl_Input(16, 14 + th + 8, W - 32, 20);
    f->box(NUG_FRAME_BOX);
    f->textsize(12);
    f->value(def ? def : "");
    *in = f;
  }
  int bw1 = (int)fl_width(b1) + 24, bw0 = b0 ? (int)fl_width(b0) + 24 : 0;
  if (bw1 < 58) bw1 = 58;
  if (b0 && bw0 < 58) bw0 = 58;
  int by = H - 34;
  Nug_Button *d = new Nug_Button(W - 16 - bw1 - 8, by - 4, bw1 + 8, 28, b1, true);
  d->callback(ask_cb, (void *)1L);
  if (b0) {
    Nug_Button *c = new Nug_Button(W - 16 - bw1 - 8 - 12 - bw0, by, bw0, 20, b0);
    c->callback(ask_cb, (void *)2L);
  }
  w->end();
  w->set_modal();
  w->callback(ask_cb, (void *)0L);
  w->show();
  if (f) { f->take_focus(); f->insert_position(0, f->size()); }
  ask_done = -1;
  while (ask_done < 0 && w->shown()) Fl::wait();
  int r = ask_done < 0 ? 0 : ask_done;
  w->hide();
  Fl::delete_widget(w);
  return r;     // (1: the default; 2: the other; 0: Escape, the close box)
}

void nug_alert(const char *fmt, ...) {
  char b[1024];
  va_list a;
  va_start(a, fmt);
  vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  ask_run(b, 0, "OK", 0, 0);
}

int nug_ask(const char *msg, const char *cancel, const char *ok) {
  return ask_run(msg, cancel, ok, 0, 0) == 1;
}

const char *nug_input(const char *prompt, const char *def, const char *ok) {
  static std::string v;
  Fl_Input *f = 0;
  int r = ask_run(prompt, "Cancel", ok, &f, def);
  if (r != 1) return 0;
  v = f ? f->value() : "";
  return v.c_str();
}
