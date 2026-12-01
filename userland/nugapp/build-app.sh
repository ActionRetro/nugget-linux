#!/bin/bash
# Runs in the macplus-build container: an app of the desktop's own (the
# SDK's, nugapp.h), for the Plus and the Lisa alike.
#   build-app.sh OUT SOURCE.c...    (OUT: the program; the library's added)
#   (CFLAGS: more options, -D and -I; nugmodem.c and nugnx.c, the modem and
#   the Nano-X part, are sources to name when used)
# The thread-free uClibc (as BusyBox), no stdio in the library; the stack
# 4 KB (-s: more if the app needs it); the last 8 bytes NP_TRAILER, which
# tells the desktop it's an app, not a command for a terminal.
set -e
OUT=$1; shift
W=/home/build/work
CROSS=m68k-macplus-uclinux-uclibc-
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
D=$(dirname "$0")
${CROSS}gcc --sysroot=$W/sysroot-bb -I$D $CFLAGS -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 \
  -o "$OUT" "$@" $D/nugapp.c
rm -f "$OUT.gdb"
$FLTHDR -s ${STACK:-4096} "$OUT" >/dev/null
printf 'NUGAPP1\n' >> "$OUT"
