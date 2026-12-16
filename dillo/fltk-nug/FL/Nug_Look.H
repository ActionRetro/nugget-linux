//
// Nug_Look.H: an FLTK app made to look as the desktop's own (NugDesk's)
// apps do -- the System 6 look: Chicago 12, the ROM's, for labels, menus
// and fields; rounded buttons, the default one ringed, pressed ones
// inverted; pop-up menus framed, a triangle at their right; fields and
// lists in a plain black frame; scroll bars with a gray track and a white
// thumb; grayed controls dimmed (every other pixel). Nug_Look.cxx.
//
// nug_look() first (before any window): the box types, the colors, the
// fonts -- FL_HELVETICA becomes Chicago (and its bold the Mac's bold), so
// every label, menu and field is in it; NUG_TEXT_FONT is Helvetica still,
// for what's read (a message, a page), with its bold and italic after it
// as FLTK's own faces are. Then Nug_Button, Nug_Choice and Nug_Check in
// place of Fl_Button, Fl_Choice and Fl_Check_Button.
//
#ifndef Nug_Look_H
#define Nug_Look_H

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Check_Button.H>

#define NUG_BUTTON_BOX        ((Fl_Boxtype)(FL_FREE_BOXTYPE + 0))
#define NUG_BUTTON_DOWN_BOX   ((Fl_Boxtype)(FL_FREE_BOXTYPE + 1))
#define NUG_DEFAULT_BOX       ((Fl_Boxtype)(FL_FREE_BOXTYPE + 2))  // (ringed: 4 pixels of ring around)
#define NUG_DEFAULT_DOWN_BOX  ((Fl_Boxtype)(FL_FREE_BOXTYPE + 3))
#define NUG_MENU_BOX          ((Fl_Boxtype)(FL_FREE_BOXTYPE + 4))  // (framed, its shadow right and under)
#define NUG_FRAME_BOX         ((Fl_Boxtype)(FL_FREE_BOXTYPE + 5))  // (a field's: a black frame)

// a fill in it clears every other pixel of what's there (the 1-bit
// driver's: the Mac's dimming)
#define NUG_DIMMED ((Fl_Color)0x01020300u)

extern Fl_Font NUG_TEXT_FONT;
void nug_look();
void nug_dim(int x, int y, int w, int h);     // (grayed: what's drawn there dimmed)

// a push button; def: the default one, ringed (Return pushes it) -- its
// box 8 pixels wider and taller than the button inside the ring
class Nug_Button : public Fl_Button {
public:
  Nug_Button(int X, int Y, int W, int H, const char *L = 0, bool def = false);
  void draw() override;
  int handle(int e) override;
private:
  bool def_;
};

// a pop-up menu: the choice in a frame, a triangle at its right
class Nug_Choice : public Fl_Choice {
public:
  Nug_Choice(int X, int Y, int W, int H, const char *L = 0);
  void draw() override;
};

// the desktop's alerts: the words at the top, the buttons at the bottom
// right, the default one (the rightmost) ringed; Return the default, Escape
// the other -- in place of fl_alert, fl_choice and fl_input.
void nug_alert(const char *fmt, ...);
int nug_ask(const char *msg, const char *cancel, const char *ok);  // 1: ok
const char *nug_input(const char *prompt, const char *def, const char *ok = "OK");  // 0: cancelled

// a check box: 11 x 11, an X in it when on
class Nug_Check : public Fl_Check_Button {
public:
  Nug_Check(int X, int Y, int W, int H, const char *L = 0);
  void draw() override;
};

#endif
