#!/bin/sh
# LISA_TEST=test/clip.sh: one clipboard for the paint program and NugEdit
# (test/clip.script): text on it (as NugEdit leaves it) pasted as a
# picture, then typed in at the text tool's caret; a Copy of a picture then
# takes the text's place (/tmp/.clipboard gone: a folder NoText on the
# ProFile says so, for test/pfs-check.py)
printf 'Hello from NugEdit,\nthe clipboard.\n' > /tmp/.clipboard
(sleep 150; [ -e /tmp/.clipboard ] || pfs mkdir NoText; [ -e /tmp/.scribble-clip ] && pfs mkdir PicClip) </dev/null >/dev/null 2>&1 &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
