#!/bin/bash
# The Amiga 500's system: amiga/build/amiga.adf, the boot floppy, and
# amiga/build/apps.adf, the apps and games, for either drive once it's up.
#   SERCON=1    the kernel's messages on the serial port
#   FAST=1      gzip, not zopfli (quicker to build, a little bigger)
#   NODESK=1    no desktop: the shell
#   NOAPPS=1    the apps' disk left as it is
#   TEST=name   amiga/name.sh at the start, amiga/name.desk the desktop's script
#   CMDLINE=    added to the kernel's command line (a500.lace: interlaced)
set -eo pipefail
cd "$(dirname "$0")/.."
VOLS="-v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work -v $PWD/src:/src -v $PWD:/out -v $PWD/docker:/scripts -v $PWD/lisa:/lisa -v $PWD/floppy:/floppy -v $PWD/userland:/userland -v $PWD/desktop:/desktop -v $PWD/hfs:/hfs -v $PWD/amiga:/amiga"
python3 -I mklogo.py amiga/asciilogo.txt > src/linux/arch/m68k/68000/a500/amiget_logo.h
mkdir -p amiga/build
docker run --rm -e SERCON -e FAST -e NODESK -e TEST -e NUGDESK_CFLAGS -e NOAPPS -e ZOPFLI_ITER $VOLS macplus-build bash -c '
  set -eo pipefail
  W=/home/build/work
  /amiga/kbuild.sh > /amiga/build/kernel.log 2>&1 || { grep -E "error|undefined" -A3 /amiga/build/kernel.log | head -40; exit 1; }
  tail -1 /amiga/build/kernel.log
  if [ ! -x $W/rootfs/bin/busybox ]; then /userland/build-userland.sh | grep -E "per-process|rootfs|WARNING"; fi
  /amiga/mkrootfs.sh
  cp $W/kbuild-amiga/System.map /amiga/build/
  [ -n "$NOAPPS" ] || /amiga/mkapps.sh
  /amiga/boot/build.sh $W/kbuild-amiga/vmlinux $W/rootfs-amiga'
python3 -I amiga/mkadf.py amiga/build/amiga.adf --cmdline "$CMDLINE"
./amiga/mkhdf.sh --cmdline "$CMDLINE"
[ -n "$NOAPPS" ] || python3 amiga/mkapps.py amiga/build/apps.adf Apps amiga/build/apps/*
