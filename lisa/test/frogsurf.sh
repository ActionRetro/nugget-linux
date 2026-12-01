#!/bin/sh
# LISA_TEST=test/frogsurf.sh: FrogSurf (in nugdesk with LISA_FROGSURF=1,
# where its source is: it isn't public), on FrogFind through the WiFi
# modem: in MAME, test/modem-run.sh's fake modem, which connects to
# frogfind.com itself (test/frogsurf.script: FrogSurf from the Apps menu).
# No shell left behind the desktop, as when it's started from the shell
# (that one sleeps, and goes to swap): the screen, and the kernel's
# messages on Serial B (LISA_SERCON=1), say what happened.
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
