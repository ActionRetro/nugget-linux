#!/usr/bin/python3
# Clock: the time, each second (nug.every).
import nug
import time

nug.init("Clock")
win = nug.Window(200, 64, "Clock")
face = nug.Label(win, 10, 14, 180, 16, "", align="center")
date = nug.Label(win, 10, 34, 180, 16, "", align="center")


def tick():
    face.text = time.strftime("%I:%M:%S %p").lstrip("0")
    date.text = time.strftime("%A, %B %d").replace(" 0", " ")


tick()
nug.every(1000, tick)
nug.run()
# NUGAPP1
