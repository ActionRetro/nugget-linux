#!/bin/sh
# LISA_TEST=test/drawtest.sh: the desktop's drawing by hand (userland/
# draw68000.S: fill_rows, text_row) against the C it replaced, on the
# machine (test/drawtest.c); the result to /dev/profile (test/report.py)
drawtest >/tmp/r 2>&1
echo END >>/tmp/r
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "drawtest written"
