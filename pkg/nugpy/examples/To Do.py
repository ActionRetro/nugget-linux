#!/usr/bin/python3
# To Do: things to do, kept in Nugget HD's "To Do.txt". Type one and press
# Return (or Add); double-click one when it's done.
import nug
import os

FILE = "/hd/To Do.txt"
nug.init("To Do")
win = nug.Window(300, 220, "To Do")
entry = nug.TextBox(win, 10, 10, 210)
add = nug.Button(win, 228, 10, 62, 20, "Add", default=True)
todo = nug.ListBox(win, 10, 38, 280, 148)
done = nug.Button(win, 10, 192, 90, 20, "Done")
status = nug.Label(win, 110, 194, 180, 16, "", align="right")


def load():
    if os.path.exists(FILE):
        with open(FILE) as f:
            todo.items = [l.rstrip("\n") for l in f if l.strip()]
    show()


def save():
    with open(FILE, "w") as f:
        f.write("".join(t + "\n" for t in todo.items))


def show():
    n = len(todo.items)
    status.text = "Nothing to do!" if n == 0 else "%d to do" % n


def add_it():
    t = entry.text.strip()
    if t:
        todo.items = todo.items + [t]
        entry.text = ""
        save()
        show()
    entry.focus()


def done_it():
    i = todo.index
    if i >= 0:
        items = todo.items
        del items[i]
        todo.items = items
        save()
        show()


add.on_click = add_it
entry.on_enter = add_it
done.on_click = done_it
todo.on_open = done_it
def clear_all():
    if nug.ask("Clear the whole list?", "Cancel", "Clear"):
        todo.items = []
        save()
        show()


m = nug.menu("List")
m.item("Clear All", None, clear_all)
load()
entry.focus()
nug.run()
# NUGAPP1
