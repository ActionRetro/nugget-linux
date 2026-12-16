#!/bin/bash
# make-mail.sh: NugMail for the 68030 Macs (the SE/30), built in the
# macplus-build container -- FLTK and mbedTLS from Dillo's build first
# (dillo/make-dillo.sh): build/NugMail, the app (the NUGAPP1 trailer);
# mac030/make-mac030.sh puts it in the root as /apps/NugMail.
set -e
cd "$(dirname "$0")"
mkdir -p build
docker run --rm -v "$PWD/..":/p macplus-build bash -c '
set -e
M=/p/mail; O=$M/build; B=/p/dillo/build; F=$B/fltk; R=$B/sysroot
CXX="m68k-linux-gnu-g++ -m68030 -Os -DSE30 -fno-exceptions -I$F/include -I/p/userland/nugapp -I$R/include"
for f in nugmail imap mime smtp; do $CXX -c $M/$f.cxx -o $O/$f.o; done
m68k-linux-gnu-gcc -m68030 -Os -I$R/include -c $M/net.c -o $O/net.o
m68k-linux-gnu-g++ -m68030 -o $O/nugmail.elf $O/nugmail.o $O/imap.o $O/mime.o $O/smtp.o $O/net.o \
  $F/lib/libfltk.a -L$R/lib -lmbedtls -lmbedx509 -lmbedcrypto -lpthread -lm -static-libstdc++ -static-libgcc
cp $O/nugmail.elf $O/NugMail
m68k-linux-gnu-strip $O/NugMail
printf "NUGAPP1\n" >> $O/NugMail
ls -l $O/NugMail'
