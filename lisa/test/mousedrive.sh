#!/bin/sh
# LISA_TEST=test/mousedrive.sh with LISA_MOUSE=60,80: the real mouse moved
# (boot-linux.lua drives MAME's): /proc/lisa_mouse counts its reports
sleep 85
{ cat /proc/lisa_mouse; echo END; } >/tmp/r 2>&1
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "mousedrive written"
