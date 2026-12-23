#!/bin/bash
# make-sdk-lib.sh: the desktop's SDK for building on the machine itself
# (build-essential's): its headers into build/sdk/include, and nugui and
# the SDK built, as the 68030's apps are, into build/sdk/lib/libnugui.a
set -e
cd "$(dirname "$0")/.."
mkdir -p pkg/build/sdk/include pkg/build/sdk/lib
cp userland/nugapp/nugapp.h userland/nugapp/nugfield.h userland/nugapp/nugproto.h \
   userland/nugui/nugui.h src/linux/arch/m68k/include/asm/macplus_cursor.h pkg/build/sdk/include/
docker run --rm -v "$PWD":/p macplus-build bash -c '
set -e
O=$(mktemp -d); N=/p/userland/nugapp; G=/p/userland/nugui
F="-m68020-40 -Os -DSE30 -I$N -I$G -I/p/pkg/build/sdk/include"
m68k-linux-gnu-gcc $F -c $N/nugapp.c -o $O/nugapp.o
m68k-linux-gnu-g++ $F -fno-exceptions -c $G/nugui.cxx -o $O/nugui.o
m68k-linux-gnu-g++ $F -fno-exceptions -c $G/nugui_text.cxx -o $O/nugui_text.o
rm -f /p/pkg/build/sdk/lib/libnugui.a
m68k-linux-gnu-ar rcs /p/pkg/build/sdk/lib/libnugui.a $O/nugapp.o $O/nugui.o $O/nugui_text.o
ls -l /p/pkg/build/sdk/lib/libnugui.a
# (the lua package'"'"'s: Lua'"'"'s own interpreter, on VisualLua'"'"'s Lua -- vlua/fetch.sh,
# vlua/make-vlua.sh first)
L=/p/vlua/src/lua-5.4.9/src
if [ -f /p/vlua/build/liblua.a ]; then
  mkdir -p /p/pkg/build/lua
  m68k-linux-gnu-gcc -m68020-40 -Os -DLUA_USE_POSIX -I$L -o /p/pkg/build/lua/lua $L/lua.c /p/vlua/build/liblua.a -lm
  m68k-linux-gnu-strip /p/pkg/build/lua/lua
  ls -l /p/pkg/build/lua/lua
fi'
