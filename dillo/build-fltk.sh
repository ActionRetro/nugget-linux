#!/bin/bash
# Runs in the macplus-build container (make-dillo.sh): FLTK 1.4 for the
# Nugget platform (fltk-nug: drawn through the desktop's SDK), for the
# 68030 Macs -- Debian's m68k-linux-gnu, -m68030 -DSE30 -- into
# /p/dillo/build/fltk: lib/libfltk.a (with the SDK in it), include/FL.
set -e
# (NUGARCH=ppc: the PowerPC card's, for the 601 -- build-ppc/fltk)
P=/p; D=$P/dillo; F=$D/src/fltk; N=$P/userland/nugapp
if [ "$NUGARCH" = ppc ]; then T=powerpc-linux-gnu; B=$D/build-ppc/fltk; CPU="-mcpu=601 -fsigned-char"
else T=m68k-linux-gnu; B=$D/build/fltk; CPU=-m68020-40; fi
O=$B/obj
mkdir -p $O $B/lib $B/include
rm -rf $B/include/FL && cp -r $F/FL $B/include/FL && cp $D/fltk-nug/FL/fl_config.h $D/fltk-nug/FL/Nug_Look.H $B/include/FL/
CXX="$T-g++ $CPU -Os -DSE30 -DFL_LIBRARY -D_GNU_SOURCE -I$D/fltk-nug -I$B/include -I$F/src -I$F -I$N -I$P/userland -fno-exceptions -w"
CC="$T-gcc $CPU -Os -DSE30 -DFL_LIBRARY -D_GNU_SOURCE -I$D/fltk-nug -I$B/include -I$F/src -I$F -I$N -I$P/userland -w"
# FLTK's own, as its CMakeLists.txt's CPPFILES (no Cairo, no printing)
CPP=$(sed -n '/^set(CPPFILES$/,/^)/{p;/^)/q;}' $F/src/CMakeLists.txt | sed '1d;$d' | tr -d ' ')
SRCS=""
for f in $CPP drivers/Posix/Fl_Posix_System_Driver.cxx drivers/Unix/Fl_Unix_System_Driver.cxx \
         drivers/Unix/Fl_Unix_Screen_Driver.cxx Fl_Native_File_Chooser_FLTK.cxx; do
  SRCS="$SRCS $F/src/$f"
done
SRCS="$SRCS $D/fltk-nug/Fl_Nug_Graphics_Driver.cxx $D/fltk-nug/Fl_Nug_Platform.cxx $D/fltk-nug/Nug_Look.cxx"
CS="$F/src/flstring.c $F/src/numericsort.c $F/src/vsnprintf.c $F/src/xutf8/is_right2left.c
    $F/src/xutf8/is_spacing.c $F/src/xutf8/case.c $F/src/scandir_posix.c"
obj() { echo $O/$(echo "$1" | sed "s|^$P/||; s|/|_|g").o; }
export -f obj; export O P
build() {       # (only what changed, or its headers: the driver's)
  s=$1; o=$(obj $s)
  if [ ! -f $o ] || [ $s -nt $o ] || [ $D/fltk-nug/Fl_Nug.H -nt $o ] || [ $D/fltk-nug/config.h -nt $o ]; then
    case $s in *.c) $CC -c $s -o $o ;; *) $CXX -c $s -o $o ;; esac || { echo "FAILED: $s"; return 1; }
  fi
}
export -f build; export CC CXX D
printf '%s\n' $SRCS $CS $N/nugapp.c | xargs -P $(nproc) -I{} bash -c 'build {}'
OBJS=$(for s in $SRCS $CS $N/nugapp.c; do obj $s; done)
rm -f $B/lib/libfltk.a
$T-ar rcs $B/lib/libfltk.a $OBJS
echo "libfltk.a: $(stat -c %s $B/lib/libfltk.a) bytes"
