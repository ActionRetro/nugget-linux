#!/bin/bash
# Runs in the macplus-build container: an app of the desktop's own (the
# SDK's, userland/nugapp) for the 68030 Macs -- the same source as the Plus's and
# the Lisa's, built with Debian's m68k-linux-gnu (glibc, shared: the libraries
# once in the root, each app small), -DSE30, -m68030.
#   build-app-030.sh OUT SOURCE.c...   (CFLAGS: more options, as build-app.sh)
# The same trailer as build-app.sh's (NP_TRAILER), so the desktop knows it's
# an app, not a command for a terminal.
set -e
OUT=$1; shift
N=/userland/nugapp
m68k-linux-gnu-gcc -I$N $CFLAGS -DSE30 -Os -m68030 -o "$OUT" "$@" $N/nugapp.c -lm
m68k-linux-gnu-strip "$OUT"
printf 'NUGAPP1\n' >> "$OUT"
