#!/bin/sh
# LISA_TEST=test/appstale.sh: a ProFile app's kept copy made again after
# the shell's pfs changes the ProFile (test/appstale.script): the paint
# program opened and closed; pfs mkdir from a shell behind the desktop;
# opened again, it says "Opening" (copied anew)
(sleep 62; pfs mkdir Junk) </dev/null >/dev/null 2>&1 &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
