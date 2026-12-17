// run.h: a VisualLua program running -- its form a window, its controls
// Lua objects (Button1.Caption = "Done"), its code's handlers called as
// things happen (Button1_Click), a timer's every Interval ms
#ifndef VLUA_RUN_H
#define VLUA_RUN_H
#include "project.h"
#include "widgets.h"

struct lua_State;

namespace vl {

class Runner {
public:
	Runner();
	~Runner();
	// the program started: false if its code won't load (err, and line)
	bool start(const Project &p, int x, int y, string &err, int &line);
	void stop();			// (it ends when the code is out of the way)
	bool running() const { return L != 0; }
	std::function<void(const string &msg, int line)> on_error;	// (after it's stopped)
	std::function<void()> on_stopped;				// (stopped, no error)
	std::function<void(const string &)> on_print;
	Window *win;

	// (the Lua side's)
	struct Obj {			// (a control, the form or a timer as Lua has it)
		Runner *run;
		int type;
		string name;
		Widget *w;		// (0: the form, or a timer)
		int interval;		// (a timer's)
		bool enabled;
		int timer_id;
		int item_id;		// (a menu item's: its id in the menu bar)
		bool checked;
		// (a Web's: its request going -- 0 none -- and its last answer)
		int req = 0, status = 0;
		string text, url;
	};
	int menus_base;			// (the menus before the program's: back to that at its end)
	vector<Obj *> objs;
	lua_State *L;
	int depth;			// (handlers running, one inside another)
	long long started;		// (the outermost's start: an endless loop's)
	bool stopping, failed;
	string caption;			// (the form's title)
	int gen;			// (each run's: a teardown left over from the last isn't this one's)
	string fail_msg;
	void fail(const string &msg);
	bool fire(const string &fname, std::function<int()> args = nullptr);
	void timer_arm(Obj *o);
private:
	void teardown(int g);
	bool torn;
};

// the alerts (VLUA_TEST: printed, not waited on -- no one to answer them)
void say(const string &msg);
bool ask_yes(const string &msg, const string &cancel, const string &ok);
bool ask_text(const string &prompt, string &value, const string &ok = "OK");

int error_line(const string &msg);	// ("code:12: ..." -> 12; 0 none)
string error_text(const string &msg);	// (the message, "code:12: " off)

}  // namespace vl

#endif
