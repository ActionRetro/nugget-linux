#!/usr/bin/python3
# Hello: a window, a label and a button -- the smallest app there is.
# (Double-click it to run it. Open it in an editor to change it: the
# last line, "# NUGAPP1", is what makes the desktop run it as an app.)
import nug

nug.init("Hello")
win = nug.Window(260, 96, "Hello")
label = nug.Label(win, 16, 16, 228, 16, "Hello from Python!", align="center")
clicks = 0


def clicked():
    global clicks
    clicks += 1
    label.text = "Clicked %d time%s." % (clicks, "" if clicks == 1 else "s")


button = nug.Button(win, 80, 52, 100, 20, "Click Me", default=True)
button.on_click = clicked
nug.run()
# NUGAPP1
