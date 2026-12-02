#!/bin/sh
# LISA_TEST=test/ttycheck.sh: the serial driver there (its tty driver, the
# device nodes, an open and a write), to /dev/profile (test/report.py)
L=/tmp/log
{ cat /proc/tty/drivers; ls -l /dev/ttyS0 /dev/ttyS1; echo hello > /dev/ttyS0 && echo "write: ok"; dmesg | grep -i ttyS; } > $L 2>&1
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
