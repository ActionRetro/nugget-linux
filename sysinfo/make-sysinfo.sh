#!/bin/bash
# make-sysinfo.sh: System Info for the 68030 and 68040 Macs, built
# in the macplus-build container -- a native app (userland/nugui on the
# SDK): build/System Info, the app (the NUGAPP1 trailer);
# mac030/make-mac030.sh puts it in the root's /apps. NUGARCH=ppc: the
# PowerPC card's, for the 601 (static glibc) -- build-ppc/, for
# ppc/make-ppc.sh.
set -e
cd "$(dirname "$0")"
if [ "$NUGARCH" = ppc ]; then I=macplus-ppc; else I=macplus-build; fi
mkdir -p build build-ppc
docker run --rm -e NUGARCH -v "$PWD/..":/p $I bash -c '
set -e
if [ "$NUGARCH" = ppc ]; then X=powerpc-linux-gnu; C="-mcpu=601 -fsigned-char"; D=build-ppc; L=-static
else X=m68k-linux-gnu; C=-m68020-40; D=build; L=; fi
M=/p/sysinfo; O=$M/$D; U=/p/userland; N=$U/nugapp; G=$U/nugui
CXX="$X-g++ $C -Os -DSE30 -fno-exceptions -I$N -I$G"
$CXX -Wall -c $M/sysinfo.cxx -o $O/sysinfo.o
$CXX -c $G/nugui.cxx -o $O/nugui.o
$X-gcc $C -Os -DSE30 -I$N -c $N/nugapp.c -o $O/nugapp.o
$X-g++ $C $L -o $O/sysinfo.elf $O/sysinfo.o $O/nugui.o $O/nugapp.o -lpthread -lm -static-libstdc++ -static-libgcc
cp $O/sysinfo.elf "$O/System Info"
$X-strip "$O/System Info"
printf "NUGAPP1\n" >> "$O/System Info"
ls -l "$O/System Info"'
