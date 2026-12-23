#!/bin/bash
# make-nugpkg.sh: nugpkg (the command) for the 68030 Macs, built in the
# macplus-build container -- ../mail/net.c's HTTPS on Dillo's mbedTLS
# (../dillo/make-dillo.sh first): build/nugpkg; and Packages, its window
# (nugui): build/Packages. ../mac030/make-mac030.sh puts them in /bin and
# /apps
set -e
cd "$(dirname "$0")"
mkdir -p build
# (zlib, static, from the packages' Debian snapshot: nugpkg's gunzip)
[ -f build/zlib/libz.a ] || python3 make-pkgs.py --zlib build/zlib
docker run --rm -v "$PWD/..":/p macplus-build bash -c '
set -e
O=/p/pkg/build; R=/p/dillo/build/sysroot
m68k-linux-gnu-g++ -m68020-40 -Os -DSE30 -fno-exceptions -I/p/mail -I$R/include -I$O/zlib/include -c /p/pkg/nugpkg.cxx -o $O/nugpkg.o
m68k-linux-gnu-gcc -m68020-40 -Os -I$R/include -c /p/mail/net.c -o $O/net.o
m68k-linux-gnu-g++ -m68020-40 -o $O/nugpkg $O/nugpkg.o $O/net.o -L$R/lib -lmbedtls -lmbedx509 -lmbedcrypto $O/zlib/libz.a \
  -static-libstdc++ -static-libgcc
m68k-linux-gnu-strip $O/nugpkg
# Packages, its window (nugui): an app, the desktop'"'"'s mark at its end
N=/p/userland/nugapp; G=/p/userland/nugui; F="-m68020-40 -Os -DSE30 -I$N -I$G"
m68k-linux-gnu-gcc $F -c $N/nugapp.c -o $O/nugapp.o
m68k-linux-gnu-g++ $F -fno-exceptions -c $G/nugui.cxx -o $O/nugui.o
m68k-linux-gnu-g++ $F -fno-exceptions -c $G/nugui_text.cxx -o $O/nugui_text.o
m68k-linux-gnu-g++ $F -fno-exceptions -I/p/pkg -c /p/pkg/packages.cxx -o $O/packages.o
m68k-linux-gnu-g++ -m68020-40 -o $O/Packages $O/packages.o $O/nugui.o $O/nugui_text.o $O/nugapp.o -lm -static-libstdc++ -static-libgcc
m68k-linux-gnu-strip $O/Packages
printf "NUGAPP1\n" >> $O/Packages
ls -l $O/nugpkg $O/Packages'
