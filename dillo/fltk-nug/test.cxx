// fltktest: FLTK's widgets in a NugDesk window -- buttons, a text field,
// a menu bar and a choice (menus laid over the window), a slider, text in
// the fonts, a dithered picture, a scrolled browser
#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Slider.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/fl_draw.H>
#include <stdio.h>

class Pic : public Fl_Box {
public:
  Pic(int x, int y, int w, int h) : Fl_Box(x, y, w, h) {}
  void draw() FL_OVERRIDE {
    static unsigned char img[64 * 48 * 3];
    for (int j = 0; j < 48; j++)
      for (int i = 0; i < 64; i++) {
        unsigned char *p = img + (j * 64 + i) * 3;
        p[0] = (unsigned char)(i * 4); p[1] = (unsigned char)(j * 5); p[2] = 128;
      }
    fl_draw_image(img, x(), y(), 64, 48);
    fl_color(FL_BLACK);
    fl_font(FL_TIMES_BOLD_ITALIC, 18);
    fl_draw("Times", x() + 70, y() + 18);
    fl_font(FL_COURIER, 12);
    fl_draw("Courier 12", x() + 70, y() + 34);
    fl_font(FL_HELVETICA, 10);
    fl_draw("Helvetica 10: caf\xc3\xa9 \xe2\x80\x94 \xe2\x82\xac" "5", x() + 70, y() + 46);
    fl_pie(x() + 180, y(), 40, 40, 0, 270);
    fl_line_style(FL_DASH, 2);
    fl_line(x() + 230, y(), x() + 260, y() + 40);
    fl_line_style(0);
  }
};

static Fl_Box *status;
static void cb(Fl_Widget *w, void *) {
  static char buf[64];
  snprintf(buf, sizeof buf, "clicked: %s", w->label() ? w->label() : "?");
  status->label(buf);
}

static void menu_cb(Fl_Widget *, void *d) { status->label((const char *)d); }

int main(int argc, char **argv) {

  Fl_Window *win = new Fl_Window(300, 250, "FLTK test");
  Fl_Menu_Bar *mb = new Fl_Menu_Bar(0, 0, 300, 22);
  mb->add("File/New", FL_CTRL + 'n', menu_cb, (void *)"File/New");
  mb->add("File/Open...", FL_CTRL + 'o', menu_cb, (void *)"File/Open");
  mb->add("File/Quit", 0, menu_cb, (void *)"File/Quit");
  mb->add("Edit/Copy", 0, menu_cb, (void *)"Edit/Copy");
  mb->add("Edit/Paste", 0, menu_cb, (void *)"Edit/Paste");
  Fl_Button *b = new Fl_Button(10, 30, 70, 22, "Button");
  b->callback(cb);
  Fl_Check_Button *c = new Fl_Check_Button(90, 30, 80, 22, "Check");
  c->callback(cb);
  Fl_Choice *ch = new Fl_Choice(220, 30, 70, 22, "Pick");
  ch->add("One|Two|Three");
  ch->value(0);
  Fl_Input *in = new Fl_Input(50, 58, 240, 22, "Text");
  in->value("Type here");
  Fl_Slider *s = new Fl_Slider(10, 86, 280, 16);
  s->type(FL_HOR_NICE_SLIDER);
  new Pic(10, 108, 280, 50);
  Fl_Hold_Browser *br = new Fl_Hold_Browser(10, 162, 280, 60);
  for (int i = 1; i <= 20; i++) {
    char t[32];
    snprintf(t, sizeof t, "Line %d of the browser", i);
    br->add(t);
  }
  status = new Fl_Box(10, 226, 280, 20, "ready");
  status->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
  win->end();
  win->show(argc, argv);
  return Fl::run();
}
