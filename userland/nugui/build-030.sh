#!/bin/bash
# Runs in the macplus-build container (or the nugget-sdk image): an app for
# the 68030 Macs and up, on the SDK (nugapp.h) and nugui (nugui.h, C++) --
# Debian's m68k-linux-gnu, -m68020-40 -DSE30, libstdc++ and libgcc in it (the
# root has none), glibc shared.
#   build-030.sh OUT SOURCE...   (.c, .cxx/.cpp/.cc, .S)
#   (CFLAGS: more options for every source, -D and -I; LIBS: more to link;
#   KEEP_SYMS=1: OUT.gdb kept beside it, its symbols)
# The last 8 bytes NUGAPP1: the desktop's sign that it's an app.
set -e
OUT=$1; shift
U=$(cd "$(dirname "$0")/.." && pwd); N=$U/nugapp; G=$U/nugui
O=$(mktemp -d /tmp/nugui-XXXXXX)
trap 'rm -rf $O' EXIT
F="-I$N -I$G $CFLAGS -DSE30 -Os -m68020-40"
CC=m68k-linux-gnu-gcc; CXX="m68k-linux-gnu-g++ -fno-exceptions"
$CC $F -c $N/nugapp.c -o $O/nugapp.o
$CXX $F -c $G/nugui.cxx -o $O/nugui.o
$CXX $F -c $G/nugui_text.cxx -o $O/nugui_text.o
m68k-linux-gnu-ar rcs $O/libnugui.a $O/nugui.o $O/nugui_text.o $O/nugapp.o	# (what's used, linked)
objs=""
k=0
for s in "$@"; do
  k=$((k + 1))
  o=$O/$k-$(basename "$s").o
  case "$s" in
    *.c|*.S|*.s) $CC $F -c "$s" -o $o ;;
    *.cxx|*.cpp|*.cc|*.C) $CXX $F -c "$s" -o $o ;;
    *) echo "$0: $s: not C (.c), C++ (.cxx, .cpp, .cc) or assembly (.S)" >&2; exit 1 ;;
  esac
  objs="$objs $o"
done
m68k-linux-gnu-g++ -m68020-40 -o $O/app.elf $objs $O/libnugui.a $LIBS \
  -lpthread -lm -static-libstdc++ -static-libgcc
[ -n "$KEEP_SYMS" ] && cp $O/app.elf "$OUT.gdb"
cp $O/app.elf "$OUT"
m68k-linux-gnu-strip "$OUT"
printf 'NUGAPP1\n' >> "$OUT"
