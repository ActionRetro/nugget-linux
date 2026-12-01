#!/bin/sh
# LISA_TEST=test/frogsurf.sh: FrogSurf (in nugdesk, where its source is:
# it isn't public), on FrogFind through the WiFi modem: in MAME,
# test/modem-run.sh's fake modem, which connects to frogfind.com itself
# (test/frogsurf.script: FrogSurf from the Apps menu).
# What the shell saw goes to /dev/profile (test/report.py).
L=/tmp/log
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
p=$!
sleep 150
cat /proc/meminfo | head -3 >> $L
ps >> $L
sleep 100
kill -9 $p
dmesg | tail -8 >> $L
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
