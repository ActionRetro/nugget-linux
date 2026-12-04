#!/bin/sh
# LISA_TEST=test/memapps.sh, run with test/serb-run.sh: Calculator, Bubbles
# and Bricks, then NugEdit, typed into, then Calculator used again
# (test/memapps.script), the desktop as at a normal start (no shell beside
# it); the memory at each step out on Serial B (test/memsnap.c)
memsnap 30:idle 25:calc 42:bubbles 44:bricks 55:nugedit 30:typed 40:calc-again &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
