#!/bin/sh
# LISA_TEST=test/deskoff.sh: the desktop's notice as the Lisa switches off
# (test/deskoff.script types poweroff in a terminal: as the power key does)
NUGDESK_SCRIPT=/etc/desk.script nugdesk </dev/tty1
