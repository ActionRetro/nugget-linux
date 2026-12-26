#!/bin/bash
# make-mail.sh: NugMail for the 68030 Macs (the SE/30), built in the
# macplus-build container -- a native app (userland/nugui on the SDK);
# mbedTLS from Dillo's build first (dillo/make-dillo.sh): build/NugMail, the
# app (the NUGAPP1 trailer); mac030/make-mac030.sh puts it in the root as
# /apps/NugMail. NUGARCH=ppc: the PowerPC card's, for the 601 (static
# glibc, Dillo's build-ppc) -- build-ppc/NugMail, for ppc/make-ppc.sh.
set -e
cd "$(dirname "$0")"
if [ "$NUGARCH" = ppc ]; then I=macplus-ppc; else I=macplus-build; fi
mkdir -p build build-ppc
docker run --rm -e NUGARCH -v "$PWD/..":/p $I bash -c '
set -e
if [ "$NUGARCH" = ppc ]; then X=powerpc-linux-gnu; C="-mcpu=601 -fsigned-char"; D=build-ppc; L=-static
else X=m68k-linux-gnu; C=-m68020-40; D=build; L=; fi
M=/p/mail; O=$M/$D; R=/p/dillo/$D/sysroot; U=/p/userland; N=$U/nugapp; G=$U/nugui
CXX="$X-g++ $C -Os -DSE30 -fno-exceptions -I$N -I$G -I$R/include"
for f in nugmail imap mime smtp rich; do $CXX -c $M/$f.cxx -o $O/$f.o; done
$CXX -c $G/nugui.cxx -o $O/nugui.o
$CXX -c $G/nugui_text.cxx -o $O/nugui_text.o
$X-gcc $C -Os -DSE30 -I$N -c $N/nugapp.c -o $O/nugapp.o
$X-gcc $C -Os -I$R/include -c $M/net.c -o $O/net.o
$X-g++ $C $L -o $O/nugmail.elf $O/nugmail.o $O/imap.o $O/mime.o $O/smtp.o $O/rich.o $O/net.o \
  $O/nugui.o $O/nugui_text.o $O/nugapp.o \
  -L$R/lib -lmbedtls -lmbedx509 -lmbedcrypto -lpthread -lm -static-libstdc++ -static-libgcc
cp $O/nugmail.elf $O/NugMail
$X-strip $O/NugMail
printf "NUGAPP1\n" >> $O/NugMail
ls -l $O/NugMail'
