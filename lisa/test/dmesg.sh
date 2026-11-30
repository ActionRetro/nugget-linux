#!/bin/sh
# LISA_TEST=test/dmesg.sh: the kernel log to /dev/profile (test/report.py)
dmesg >/tmp/r
echo END >>/tmp/r
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "log written"
