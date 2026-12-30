#!/bin/sh
# LISA_TEST=test/chuckmem.sh, run with test/serb-run.sh: Chuck-a Puck opened
# first on a fresh start (test/chuckmem.script), the memory before and after
# out on Serial B (test/memsnap.c)
memsnap 100:playing 60:later &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
