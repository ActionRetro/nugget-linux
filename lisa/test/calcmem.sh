#!/bin/sh
# LISA_TEST=test/calcmem.sh: batch.script's run with the desktop in the
# background, then the kernel's log and the memory to /dev/profile (an app
# that "couldn't start: not enough memory": why)
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
sleep 100
{ dmesg; echo END; } >/tmp/r 2>&1
dd if=/tmp/r of=/dev/profile 2>/dev/null
wait
