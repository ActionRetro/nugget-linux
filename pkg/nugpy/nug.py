"""nug: desktop apps for Nugget Linux, in Python.

Windows, buttons, text boxes, lists and menus, drawn as the desktop draws
its own (the same controls as NugMail's and VisualLua's). A program:

    import nug

    nug.init("Hello")
    win = nug.Window(240, 100, "Hello")
    label = nug.Label(win, 12, 12, 216, 16, "Nothing yet.")
    button = nug.Button(win, 12, 40, 100, 20, "Click Me")
    button.on_click = lambda: label.set_text("Clicked!")
    win.on_close = nug.quit
    nug.run()

To be an app (the Apps menu, a double-click), the file is executable,
starts "#!/usr/bin/python3" and ends with the line "# NUGAPP1": put it in
/apps, or anywhere in Nugget HD. The examples are in Nugget HD's Python
folder.

What there is: Window; Label, Button, TextBox, CheckBox, ComboBox, ListBox,
TextView, TextArea, ProgressBar (each .text, .value or .items, .enabled,
.visible, .move(), .focus(), and on_click, on_change, on_enter, on_select,
on_open as they have them); menu(title).item(label, key, fn); after(ms, fn);
alert, ask, input, choose_file; about, help; run, quit.
"""
import ctypes
import os
import sys

_lib = ctypes.CDLL("/usr/lib/nug/libnugpy.so")
_CB = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p)
_TAG = ctypes.CFUNCTYPE(None, ctypes.c_int)

_objs = {}         # handle -> the Python object
_tags = {}         # menu items' and timers' numbers -> their functions
_next_tag = [1]

E_CLICK, E_CHANGE, E_ENTER, E_SELECT, E_OPEN, E_CLOSE, E_LINK = range(7)
_EVENTS = {E_CLICK: "on_click", E_CHANGE: "on_change", E_ENTER: "on_enter",
           E_SELECT: "on_select", E_OPEN: "on_open", E_LINK: "on_link"}


def _s(t):
    return ("" if t is None else str(t)).encode("utf-8")


def _dispatch(handle, event, text):
    o = _objs.get(handle)
    if o is None:
        return
    if event == E_CLOSE:
        o._closed()
        return
    f = getattr(o, _EVENTS.get(event, ""), None)
    if f:
        if event == E_LINK:
            f(text.decode("utf-8", "replace"))
        else:
            f()


def _tagged(tag):
    f = _tags.get(tag)
    if f:
        f()


_cb = _CB(_dispatch)       # (kept: the library holds these for good)
_tag_cb = _TAG(_tagged)


def _tag(fn, once=False):
    t = _next_tag[0]
    _next_tag[0] += 1
    if once:
        def run():
            _tags.pop(t, None)
            fn()
        _tags[t] = run
    else:
        _tags[t] = fn
    return t


_p = ctypes.c_void_p
for _name, _args, _res in [
        ("np_init", [ctypes.c_char_p, _CB, _TAG], ctypes.c_int),
        ("np_window", [ctypes.c_int, ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_window_close", [_p], None), ("np_window_w", [_p], ctypes.c_int), ("np_window_h", [_p], ctypes.c_int),
        ("np_label", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_char_p, ctypes.c_int], _p),
        ("np_button", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_char_p, ctypes.c_int], _p),
        ("np_button_width", [ctypes.c_char_p], ctypes.c_int),
        ("np_field", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_check", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_char_p, ctypes.c_int], _p),
        ("np_popup", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_list", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_textview", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_textedit", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_progress", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], _p),
        ("np_set_text", [_p, ctypes.c_char_p], None), ("np_get_text", [_p], ctypes.c_char_p),
        ("np_get_value", [_p], ctypes.c_int), ("np_set_value", [_p, ctypes.c_int], None),
        ("np_set_items", [_p, ctypes.POINTER(ctypes.c_char_p), ctypes.c_int], None),
        ("np_enable", [_p, ctypes.c_int], None), ("np_show", [_p, ctypes.c_int], None),
        ("np_focus", [_p], None), ("np_move", [_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int], None),
        ("np_menu", [ctypes.c_char_p], ctypes.c_int),
        ("np_item", [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_int], ctypes.c_int),
        ("np_item_enable", [ctypes.c_int, ctypes.c_int], None), ("np_item_check", [ctypes.c_int, ctypes.c_int], None),
        ("np_after", [ctypes.c_int, ctypes.c_int], ctypes.c_int), ("np_cancel", [ctypes.c_int], None),
        ("np_alert", [ctypes.c_char_p], None),
        ("np_ask", [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p], ctypes.c_int),
        ("np_input", [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)], ctypes.c_char_p),
        ("np_choose_file", [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)], ctypes.c_char_p),
        ("np_about", [ctypes.c_char_p], None), ("np_help", [ctypes.c_char_p, ctypes.c_char_p], None),
        ("np_screen_w", [], ctypes.c_int), ("np_screen_h", [], ctypes.c_int), ("np_run", [], None)]:
    _f = getattr(_lib, _name)
    _f.argtypes = _args
    _f.restype = _res


# ---- the app ----

def init(name):
    """The app's name (the menu bar's, the About box's): first of all."""
    if not _lib.np_init(_s(name), _cb, _tag_cb):
        sys.exit("nug: no desktop (run it from the desktop: the Apps menu, or a double-click)")


def run():
    """Waits for what happens -- clicks, keys, timers -- and does it, till quit()."""
    _lib.np_run()


def quit():
    """The app's end (from a button, a menu, a timer too: ctypes swallows the
    SystemExit sys.exit raises inside its callbacks)."""
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(0)


def about(text):
    """The app menu's About box: its words."""
    _lib.np_about(_s(text))


def help(title, text):
    """The Help menu's window: its title and words."""
    _lib.np_help(_s(title), _s(text))


def screen_size():
    return _lib.np_screen_w(), _lib.np_screen_h()


def after(ms, fn):
    """fn() in ms milliseconds, once; its number (for cancel)."""
    return _lib.np_after(int(ms), _tag(fn, once=True))


def every(ms, fn):
    """fn() every ms milliseconds; an object whose stop() stops it."""
    class _Every:
        def __init__(self):
            self.id = None
            self.running = True
            self._arm()

        def _arm(self):
            self.id = after(ms, self._tick)

        def _tick(self):
            if self.running:
                fn()
                if self.running:
                    self._arm()

        def stop(self):
            self.running = False
            cancel(self.id)
    return _Every()


def cancel(timer):
    _lib.np_cancel(int(timer))


def alert(message):
    _lib.np_alert(_s(message))


def ask(message, cancel="Cancel", ok="OK"):
    """True if ok was pressed."""
    return bool(_lib.np_ask(_s(message), _s(cancel), _s(ok)))


def input(prompt, value="", ok="OK"):
    """The words typed, or None if Cancel was pressed."""
    got = ctypes.c_int(0)
    r = _lib.np_input(_s(prompt), _s(value), _s(ok), ctypes.byref(got))
    return r.decode("utf-8", "replace") if got.value else None


def choose_file(prompt="Open a file:", start="", ok="Open"):
    """A file picked from the disks (its path), or None."""
    got = ctypes.c_int(0)
    r = _lib.np_choose_file(_s(prompt), _s(start), _s(ok), ctypes.byref(got))
    return r.decode("utf-8", "replace") if got.value else None


class _Menu:
    def __init__(self, title):
        self.id = _lib.np_menu(_s(title))

    def item(self, label, key=None, fn=None):
        """An item: its words, its Command-key ("N", or None), what it does
        ("-" for a line between). Its object's enabled and checked set it."""
        return _Item(self.id, label, key, fn)


class _Item:
    def __init__(self, menu, label, key, fn):
        self.fn = fn
        self._enabled = True
        self._checked = False
        self.id = _lib.np_item(menu, _s(label), ord(key.upper()) if key else 0,
                               _tag(lambda: self.fn and self.fn()))

    @property
    def enabled(self):
        return self._enabled

    @enabled.setter
    def enabled(self, on):
        self._enabled = bool(on)
        _lib.np_item_enable(self.id, int(bool(on)))

    @property
    def checked(self):
        return self._checked

    @checked.setter
    def checked(self, on):
        self._checked = bool(on)
        _lib.np_item_check(self.id, int(bool(on)))


def menu(title):
    """A menu of the app's own, after File and Edit."""
    return _Menu(title)


# ---- windows and controls ----

class Window:
    """A window: width, height, title (grow=True: it can be resized; x, y
    where it opens -- else centered). on_close(): what its close box does
    (unset: it closes; the last window closed, the app quits)."""
    def __init__(self, width, height, title="", grow=False, x=-1, y=-1):
        self.handle = _lib.np_window(int(width), int(height), _s(title), int(bool(grow)), int(x), int(y))
        self.on_close = None
        self.open = True
        _objs[self.handle] = self

    def _closed(self):
        if self.on_close:
            self.on_close()
        else:
            self.close()
            if not any(isinstance(o, Window) and o.open for o in _objs.values()):
                quit()

    def close(self):
        if self.open:
            self.open = False
            _lib.np_window_close(self.handle)
            _objs.pop(self.handle, None)

    @property
    def title(self):
        return getattr(self, "_title", "")

    @title.setter
    def title(self, t):
        self._title = t
        _lib.np_set_text(self.handle, _s(t))

    @property
    def size(self):
        return _lib.np_window_w(self.handle), _lib.np_window_h(self.handle)


class _Control:
    def _made(self, handle):
        self.handle = handle
        _objs[handle] = self

    @property
    def text(self):
        return _lib.np_get_text(self.handle).decode("utf-8", "replace")

    @text.setter
    def text(self, t):
        _lib.np_set_text(self.handle, _s(t))

    def set_text(self, t):
        self.text = t

    @property
    def enabled(self):
        return getattr(self, "_enabled", True)

    @enabled.setter
    def enabled(self, on):
        self._enabled = bool(on)
        _lib.np_enable(self.handle, int(bool(on)))

    @property
    def visible(self):
        return getattr(self, "_visible", True)

    @visible.setter
    def visible(self, on):
        self._visible = bool(on)
        _lib.np_show(self.handle, int(bool(on)))

    def focus(self):
        _lib.np_focus(self.handle)

    def move(self, x, y, width, height):
        _lib.np_move(self.handle, int(x), int(y), int(width), int(height))


class Label(_Control):
    """Words; align "left", "center" or "right"."""
    def __init__(self, win, x, y, width, height, text="", align="left"):
        a = {"left": -1, "center": 0, "right": 1}.get(align, -1)
        self._made(_lib.np_label(win.handle, int(x), int(y), int(width), int(height), _s(text), a))


class Button(_Control):
    """A button; default=True: Return pushes it (ringed). on_click()."""
    def __init__(self, win, x, y, width, height, text, default=False):
        self.on_click = None
        if width is None:
            width = _lib.np_button_width(_s(text))
        self._made(_lib.np_button(win.handle, int(x), int(y), int(width), int(height), _s(text), int(bool(default))))


class TextBox(_Control):
    """A line to type in (password=True: shown as dots). on_change(),
    on_enter() (Return)."""
    def __init__(self, win, x, y, width, height=20, text="", password=False):
        self.on_change = self.on_enter = None
        self._made(_lib.np_field(win.handle, int(x), int(y), int(width), int(height), int(bool(password))))
        if text:
            self.text = text


class CheckBox(_Control):
    """A box to check; .value True or False. on_change()."""
    def __init__(self, win, x, y, width, height, text, value=False):
        self.on_change = None
        self._made(_lib.np_check(win.handle, int(x), int(y), int(width), int(height), _s(text), int(bool(value))))

    @property
    def value(self):
        return bool(_lib.np_get_value(self.handle))

    @value.setter
    def value(self, v):
        _lib.np_set_value(self.handle, int(bool(v)))


class _Rows(_Control):
    @property
    def items(self):
        return list(getattr(self, "_items", []))

    @items.setter
    def items(self, v):
        self._items = [str(x) for x in v]
        arr = (ctypes.c_char_p * max(1, len(self._items)))(*[_s(x) for x in self._items])
        _lib.np_set_items(self.handle, arr, len(self._items))

    @property
    def index(self):
        """The row picked (from 0), or -1."""
        return _lib.np_get_value(self.handle)

    @index.setter
    def index(self, i):
        _lib.np_set_value(self.handle, int(i))

    value = index


class ComboBox(_Rows):
    """A pop-up menu of choices: .items, .index (.text the one picked). on_change()."""
    def __init__(self, win, x, y, width, height=20, items=()):
        self.on_change = None
        self._made(_lib.np_popup(win.handle, int(x), int(y), int(width), int(height)))
        if items:
            self.items = items


class ListBox(_Rows):
    """A list to pick from: .items, .index (.text the one picked).
    on_select(), on_open() (a double-click, Return)."""
    def __init__(self, win, x, y, width, height, items=()):
        self.on_select = self.on_open = None
        self._made(_lib.np_list(win.handle, int(x), int(y), int(width), int(height)))
        if items:
            self.items = items


class TextView(_Control):
    """Words to read, scrolled (set .text; its paragraphs at its newlines)."""
    def __init__(self, win, x, y, width, height, text=""):
        self.on_link = None
        self._made(_lib.np_textview(win.handle, int(x), int(y), int(width), int(height)))
        if text:
            self.text = text


class TextArea(_Control):
    """Lines of text to type in, scrolled. on_change()."""
    def __init__(self, win, x, y, width, height, text=""):
        self.on_change = None
        self._made(_lib.np_textedit(win.handle, int(x), int(y), int(width), int(height)))
        if text:
            self.text = text


class ProgressBar(_Control):
    """A bar filling: .value from 0.0 to 1.0."""
    def __init__(self, win, x, y, width, height=12):
        self._made(_lib.np_progress(win.handle, int(x), int(y), int(width), int(height)))

    @property
    def value(self):
        return _lib.np_get_value(self.handle) / 1000.0

    @value.setter
    def value(self, v):
        _lib.np_set_value(self.handle, int(max(0.0, min(1.0, float(v))) * 1000))
