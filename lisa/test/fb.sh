#!/bin/sh
# LISA_TEST=test/fb.sh: the screen through /dev/fb0 (test/fbtest.c)
fbtest
cat /proc/bus/input/devices 2>/dev/null | grep Name
