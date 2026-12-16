/* FL/fl_config.h for the Nugget platform (fltk-nug): by hand, not CMake's.
 * FLTK_USE_WAYLAND only so FL/platform.H takes a platform without X11 (its
 * wayland.H declares, nothing more); the drivers are fltk-nug's. */
#ifndef _FL_fl_config_h_
#define _FL_fl_config_h_
#define FLTK_HAVE_FORMS 1
#define FLTK_USE_WAYLAND 1
#define FLTK_USE_STD 0
#define FLTK_USE_SVG 0
#define FLTK_NUG 1
#endif
