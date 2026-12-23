#!/bin/bash
# make-mail.sh: NugMail for the 68030 Macs (the SE/30), built in the
# macplus-build container -- a native app (userland/nugui on the SDK);
# mbedTLS from Dillo's build first (dillo/make-dillo.sh): build/NugMail, the
# app (the NUGAPP1 trailer); mac030/make-mac030.sh puts it in the root as
# /apps/NugMail.
set -e
cd "$(dirname "$0")"
mkdir -p build
docker run --rm -v "$PWD/..":/p macplus-build bash -c '
set -e
M=/p/mail; O=$M/build; R=/p/dillo/build/sysroot; U=/p/userland; N=$U/nugapp; G=$U/nugui
CXX="m68k-linux-gnu-g++ -m68020-40 -Os -DSE30 -fno-exceptions -I$N -I$G -I$R/include"
for f in nugmail imap mime smtp rich; do $CXX -c $M/$f.cxx -o $O/$f.o; done
$CXX -c $G/nugui.cxx -o $O/nugui.o
$CXX -c $G/nugui_text.cxx -o $O/nugui_text.o
m68k-linux-gnu-gcc -m68020-40 -Os -DSE30 -I$N -c $N/nugapp.c -o $O/nugapp.o
m68k-linux-gnu-gcc -m68020-40 -Os -I$R/include -c $M/net.c -o $O/net.o
m68k-linux-gnu-g++ -m68020-40 -o $O/nugmail.elf $O/nugmail.o $O/imap.o $O/mime.o $O/smtp.o $O/rich.o $O/net.o \
  $O/nugui.o $O/nugui_text.o $O/nugapp.o \
  -L$R/lib -lmbedtls -lmbedx509 -lmbedcrypto -lpthread -lm -static-libstdc++ -static-libgcc
cp $O/nugmail.elf $O/NugMail
m68k-linux-gnu-strip $O/NugMail
printf "NUGAPP1\n" >> $O/NugMail
ls -l $O/NugMail'
