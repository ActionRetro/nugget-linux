#!/bin/sh
# LISA_TEST=test/asmtest.sh: the kernel's 68000 helpers (lib68000.S) checked
# against libgcc's on the machine (test/asmtest.c); the result to
# /dev/profile (test/report.py)
asmtest >/tmp/r 2>&1
echo END >>/tmp/r
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "asmtest written"
