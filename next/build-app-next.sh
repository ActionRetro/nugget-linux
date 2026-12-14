#!/bin/bash
# Runs in the macplus-build container: an app of the desktop's own (the
# SDK's, userland/nugapp) for the NeXT -- the same source as the Plus's and
# the Lisa's, built with Debian's m68k-linux-gnu (glibc, shared: the libraries
# once in the root, each app small), -DNEXT.
#   build-app-next.sh OUT SOURCE.c...   (CFLAGS: more options, as build-app.sh)
# The same trailer as build-app.sh's (NP_TRAILER), so the desktop knows it's
# an app, not a command for a terminal.
set -e
OUT=$1; shift
N=/userland/nugapp
m68k-linux-gnu-gcc -I$N $CFLAGS -DNEXT -Os -m68040 -o "$OUT" "$@" $N/nugapp.c -lm
m68k-linux-gnu-strip "$OUT"
printf 'NUGAPP1\n' >> "$OUT"
