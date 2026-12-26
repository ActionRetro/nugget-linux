#!/bin/bash
# Runs in the macplus-ppc container: an app of the desktop's own (the SDK's,
# userland/nugapp) for the PowerPC card's /ppc system -- the same source as
# the 68030's (mac030/build-app-030.sh), -DSE30 (it draws on the screen as
# there), static glibc for the 601, char signed as the 68K's.
#   build-app-ppc.sh OUT SOURCE.c...   (CFLAGS: more options)
# The same trailer (NP_TRAILER): the desktop knows it's an app.
set -e
OUT=$1; shift
N=/userland/nugapp
powerpc-linux-gnu-gcc -I$N $CFLAGS -DSE30 -Os -mcpu=601 -fsigned-char -static -o "$OUT" "$@" $N/nugapp.c -lm
powerpc-linux-gnu-strip "$OUT"
printf 'NUGAPP1\n' >> "$OUT"
