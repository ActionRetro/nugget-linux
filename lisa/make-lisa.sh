#!/bin/bash
# Nugget Linux for the Lisa 2/10: the kernel, its root, and the floppy set
#   lisa/make-lisa.sh   -> lisa/build/nugget-lisa.dc42 (+ nugget-lisa-2.dc42)
#                          and lisa/build/nugget-lisa.image
#                          (and nugget-memtest.image: a memory test, booted
#                          from the ProFile as the system would be)
# DiskCopy 4.2 images of 400K disks, for MAME (-flop) and for writing to
# real disks; a 5 MB ProFile image for an ESProFile (or MAME, with
# mame/profile.lua). LISA_VERBOSE=1: the kernel's messages (printk) back,
# on the screen at boot and in dmesg, for ~90 KB of RAM (docker/kbuild.sh).
# LISA_FULLBB=1: BusyBox with the shell tools busybox-lisa-slim.frag leaves
# out (vi, sed, sort, dmesg ...), for the tests that use them.
# Needs the Plus's userland built first (./make-floppy.sh: it
# makes the BusyBox root this one starts from).
set -e
cd "$(dirname "$0")/.."
VOLS="-v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work -v $PWD/src:/src -v $PWD/docker:/scripts -v $PWD/lisa:/lisa -v $PWD/floppy:/floppy -v $PWD/userland:/userland -v $PWD/desktop:/desktop -v $PWD/writer/build:/writer:ro"
python3 -I mklogo.py asciilogo.txt > src/linux/arch/m68k/68000/macplus/nugget_logo.h
docker run --rm -e LISA=1 -e LISA_TEST=$LISA_TEST -e LISA_SERCON=$LISA_SERCON -e LISA_VERBOSE=$LISA_VERBOSE -e LISA_FULLBB=$LISA_FULLBB -e PRERELOC_SKEW=$PRERELOC_SKEW -e CROSS=m68k-macplus-uclinux-uclibc- $VOLS macplus-build bash -c '
  set -e
  /scripts/kbuild.sh 2>&1 | grep -iE " error|error:" || true
  /lisa/mkrootfs.sh >/dev/null
  /scripts/mkimage.sh /home/build/work/rootfs-lisa /lisa/build/image.bin
  cp /home/build/work/kbuild-lisa/System.map /lisa/build/
  python3 -I /lisa/prereloc.py /lisa/build/image.bin /lisa/build/System.map $PRERELOC_SKEW
  /lisa/build.sh 2>&1 | grep -vE "RWX|^test kernel"; test -f /lisa/build/stream-linux.bin'
# (the floppy set: only while it fits two 400K disks; the ProFile's anyway)
python3 -I lisa/mklisa.py lisa/build/boot.bin lisa/build/stage2.bin lisa/build/stream-linux.bin \
  lisa/build/nugget-lisa.dc42 || { echo "make-lisa: no floppy set this time (the ProFile image only)"; \
  rm -f lisa/build/nugget-lisa.dc42 lisa/build/nugget-lisa-2.dc42; }
python3 -I lisa/mklisa.py --profile lisa/build/pfboot.bin lisa/build/stage2.bin \
  lisa/build/image.bin lisa/build/nugget-lisa.image lisa/build/pfs/*
head -c 512 /dev/zero > lisa/build/memtest-payload.bin
python3 -I lisa/mklisa.py --profile lisa/build/pfboot.bin lisa/build/memtest.bin \
  lisa/build/memtest-payload.bin lisa/build/nugget-memtest.image
python3 -I lisa/mklisa.py --profile lisa/build/pfboot.bin lisa/build/cputest.bin \
  lisa/build/memtest-payload.bin lisa/build/nugget-cputest.image
