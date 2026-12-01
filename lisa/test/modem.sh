#!/bin/sh
# LISA_TEST=test/modem.sh: the modem command (userland/modem.c) on Serial A,
# at 9600, against test/fakemodem.py (test/modem-run.sh runs it in MAME,
# with a web server of its own): a command, a 20 KB download (it goes to
# /dev/profile after the log, from block 64, for the check), a refused
# connection, and a 404.
L=/tmp/log
modem at I > $L 2>&1
echo "at: $?" >> $L
cat /proc/uptime >> $L
modem get http://127.0.0.1:8080/t.bin > /tmp/t.bin 2>>$L
echo "get: $?" >> $L
cat /proc/uptime >> $L
ls -l /tmp/t.bin >> $L
modem get http://127.0.0.1:1/x >> $L 2>&1
echo "refused: $?" >> $L
modem -i get http://127.0.0.1:8080/nothere 2>&1 | head -1 >> $L
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
dd if=/tmp/t.bin of=/dev/profile bs=512 seek=64 2>/dev/null
echo "log written"
