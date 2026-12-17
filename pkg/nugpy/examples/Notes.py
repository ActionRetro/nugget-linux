#!/usr/bin/python3
# Notes: a small text editor -- File > Open and Save, with the desktop's
# file dialog.
import nug

nug.init("Notes")
win = nug.Window(400, 240, "Untitled", grow=True)
text = nug.TextArea(win, 0, 0, 400, 240)
path = None
changed = False


def edited():
    global changed
    changed = True


def open_file():
    global path, changed
    p = nug.choose_file("Open a text file:", path or "/hd")
    if p:
        try:
            with open(p, encoding="utf-8", errors="replace") as f:
                text.text = f.read()
        except OSError as e:
            nug.alert("Couldn't open it: %s" % e.strerror)
            return
        path, changed = p, False
        win.title = p.rsplit("/", 1)[-1]


def save_file():
    global path, changed
    p = path or nug.input("Save as:", "/hd/Notes.txt", "Save")
    if not p:
        return
    with open(p, "w", encoding="utf-8") as f:
        f.write(text.text)
    path, changed = p, False
    win.title = p.rsplit("/", 1)[-1]


def closing():
    if changed and not nug.ask("Close without saving?", "Cancel", "Close"):
        return
    nug.quit()


text.on_change = edited
win.on_close = closing
f = nug.menu("Notes")
f.item("Open...", "O", open_file)
f.item("Save", "S", save_file)
text.focus()
nug.run()
# NUGAPP1
