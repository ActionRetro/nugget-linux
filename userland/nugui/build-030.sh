#!/bin/bash
# Runs in the macplus-build container: an app of nugui's (C++ on the SDK)
# for the 68030 Macs and up -- Debian's m68k-linux-gnu, -m68030 -DSE30,
# libstdc++ and libgcc in it (the root has none), glibc shared.
#   build-030.sh OUT SOURCE.cxx...   (CXXFLAGS, LIBS: more)
set -e
OUT=$1; shift
U=$(cd "$(dirname "$0")/.." && pwd); N=$U/nugapp; G=$U/nugui
O=/tmp/nugui-$$; mkdir -p $O
m68k-linux-gnu-gcc -I$N -DSE30 -Os -m68030 -c $N/nugapp.c -o $O/nugapp.o
m68k-linux-gnu-g++ -I$N -I$G $CXXFLAGS -DSE30 -Os -m68030 -fno-exceptions -c $G/nugui.cxx -o $O/nugui.o
m68k-linux-gnu-g++ -I$N -I$G $CXXFLAGS -DSE30 -Os -m68030 -fno-exceptions -c $G/nugui_text.cxx -o $O/nugui_text.o
objs=""
for s in "$@"; do
  o=$O/$(basename "$s").o
  m68k-linux-gnu-g++ -I$N -I$G $CXXFLAGS -DSE30 -Os -m68030 -fno-exceptions -c "$s" -o $o
  objs="$objs $o"
done
m68k-linux-gnu-g++ -m68030 -o "$OUT.elf" $objs $O/nugui.o $O/nugui_text.o $O/nugapp.o $LIBS -lpthread -lm -static-libstdc++ -static-libgcc
cp "$OUT.elf" "$OUT"
m68k-linux-gnu-strip "$OUT"
printf 'NUGAPP1\n' >> "$OUT"
rm -rf $O
ls -l "$OUT"
