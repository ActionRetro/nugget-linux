#!/bin/bash
# make-vlua.sh: VisualLua for the 68030 Macs (the SE/30), built in the
# macplus-build container -- Lua 5.4 from ./fetch.sh (never committed), its
# library made once into build/liblua.a; then the app, build/VisualLua (the
# NUGAPP1 trailer), on nugui and the SDK; the Web control's HTTPS on
# NugMail's net.c and Dillo's Mbed TLS (../dillo/make-dillo.sh first). ../mac030/make-mac030.sh puts it
# in the root as /apps/VisualLua, its examples in Nugget HD's VisualLua.
set -e
cd "$(dirname "$0")"
[ -d src/lua-5.4.9 ] || ./fetch.sh
mkdir -p build
docker run --rm -v "$PWD/..":/p -v "$PWD/../src":/src:ro macplus-build bash -c '
set -e
V=/p/vlua; O=$V/build; S=$V/src/lua-5.4.9/src; U=/p/userland; N=$U/nugapp; G=$U/nugui
F="-m68020-40 -Os -DSE30"
if [ ! -f $O/liblua.a ]; then
  mkdir -p $O/lua
  for f in $S/*.c; do
    case $(basename $f) in lua.c|luac.c) continue ;; esac
    m68k-linux-gnu-gcc $F -DLUA_USE_POSIX -c $f -o $O/lua/$(basename $f .c).o
  done
  m68k-linux-gnu-ar rcs $O/liblua.a $O/lua/*.o
fi
R=/p/dillo/build/sysroot; M=/p/mail	# (the Web control: NugMail'"'"'s net.c, Dillo'"'"'s Mbed TLS)
CXX="m68k-linux-gnu-g++ $F -fno-exceptions -I$N -I$G -I$S -I$M"
for f in vlua project widgets run web; do $CXX -c $V/$f.cxx -o $O/$f.o; done
m68k-linux-gnu-gcc $F -I$R/include -c $M/net.c -o $O/net.o
$CXX -c $G/nugui.cxx -o $O/nugui.o
$CXX -c $G/nugui_text.cxx -o $O/nugui_text.o
m68k-linux-gnu-gcc $F -I$N -c $N/nugapp.c -o $O/nugapp.o
m68k-linux-gnu-g++ -m68020-40 -o $O/vlua.elf $O/vlua.o $O/project.o $O/widgets.o $O/run.o $O/web.o $O/net.o \
  $O/nugui.o $O/nugui_text.o $O/nugapp.o $O/liblua.a -L$R/lib -lmbedtls -lmbedx509 -lmbedcrypto \
  -lpthread -lm -static-libstdc++ -static-libgcc
cp $O/vlua.elf $O/VisualLua
m68k-linux-gnu-strip $O/VisualLua
printf "NUGAPP1\n" >> $O/VisualLua
ls -l $O/VisualLua'
