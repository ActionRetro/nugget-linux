#!/bin/sh
# LISA_TEST=test/nugwrite.sh: NugWrite opened from the ProFile's
# Applications: too big for the Lisa, it says so, and Calculator opens after
# (test/nugwrite.script); the screen says
# (LISA_SHOTS), the kernel's messages too (LISA_SERCON=1, test/modem-run.sh)
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
