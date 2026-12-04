#!/bin/sh
# LISA_TEST=test/mouserate.sh: /proc/lisa_mouse read, and a mouse command
# ($7C) sent through it, without harm (the rates are for the real Lisa)
{ cat /proc/lisa_mouse; echo 7c >/proc/lisa_mouse && echo "7c sent"; cat /proc/lisa_mouse
  echo 21 >/proc/lisa_mouse 2>/dev/null || echo "21 refused"; echo END; } >/tmp/r 2>&1
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "mouserate written"
