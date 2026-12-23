#!/bin/bash
# make-nugpy.sh: libnugpy.so (nugpy.cxx: nugui as C calls, for Python's
# ctypes -- nug.py), built in the macplus-build container: nugui and the SDK
# inside it, shared (-fPIC); libstdc++ the system's (python3-nug brings it).
set -e
cd "$(dirname "$0")/.."
mkdir -p build/nugpy
docker run --rm -v "$PWD/..":/p macplus-build bash -c '
set -e
O=/p/pkg/build/nugpy; N=/p/userland/nugapp; G=/p/userland/nugui
F="-m68020-40 -Os -DSE30 -fPIC -I$N -I$G"
m68k-linux-gnu-gcc $F -c $N/nugapp.c -o $O/nugapp.o
m68k-linux-gnu-g++ $F -fno-exceptions -c $G/nugui.cxx -o $O/nugui.o
m68k-linux-gnu-g++ $F -fno-exceptions -c $G/nugui_text.cxx -o $O/nugui_text.o
m68k-linux-gnu-g++ $F -fno-exceptions -c /p/pkg/nugpy/nugpy.cxx -o $O/nugpy.o
m68k-linux-gnu-g++ -m68020-40 -shared -Wl,-soname,libnugpy.so -o $O/libnugpy.so \
  $O/nugpy.o $O/nugui.o $O/nugui_text.o $O/nugapp.o -lm
m68k-linux-gnu-strip --strip-unneeded $O/libnugpy.so
ls -l $O/libnugpy.so'
