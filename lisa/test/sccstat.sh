#!/bin/sh
# LISA_TEST=test/sccstat.sh: the modem command once (test/modem-run.sh's
# fake modem), then /proc/tty/driver/lisa-scc, to /dev/profile
L=/tmp/log
modem at I > $L 2>&1
cat /proc/tty/driver/lisa-scc >> $L 2>&1
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
