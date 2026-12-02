#!/bin/bash
# Build bootable Nugget Linux floppies.
#   ./make-floppy.sh plus       -> floppy/linux-plus.dsk + .image  (real Mac Plus):
#                                  the base system on one disk (a shell, no
#                                  networking: its kernel doesn't fit one disk)
#   ./make-floppy.sh plus set   -> floppy/linux-plus-set.dsk (disk 1) and
#                                  linux-plus-set-2.dsk: networking (the
#                                  EN/SC, SLIP on the printer port) and the Nano-X
#                                  desktop with FrogSurf. (It had a networking-only
#                                  disk 2 as well, with the command-line HFS
#                                  tools: dropped, the desktop does it all.)
#   ./make-floppy.sh mame [set] -> linux-plus-scc11*.dsk + .image (alternate SCC clock)
#   ./make-floppy.sh classic-mame [set] -> linux-classic*.dsk + .image (800K and 1.44 MB)
# "net" is another name for "set". The set's kernel has networking, which is
# what puts it on two disks. SPLIT=<bytes> caps disk 1, to test the swap.
set -e
cd "$(dirname "$0")"
if [ "${NUGGET_BUILD_LOCKED:-}" != 1 ]; then
  exec python3 -I docker/with-build-lock.py bash ./make-floppy.sh "$@"
fi
TARGET=${1:-plus}
BOARD=macplus
case $TARGET in
  plus) DISK_MODEL=plus; TC=10 ;;
  mame) DISK_MODEL=plus-scc11; TC=11 ;;
  classic-mame) DISK_MODEL=classic; BOARD=macclassic; TC=11 ;;
  *) echo "usage: $0 plus|mame|classic-mame [set]"; exit 1 ;;
esac
NET=
case ${2:-} in
  set|net) NET=1 ;;
  "") ;;
  *) echo "usage: $0 plus|mame|classic-mame [set]"; exit 1 ;;
esac
NAME=linux-$DISK_MODEL${NET:+-set}
IMAGE=image.bin
[ "$BOARD" = macplus ] || IMAGE=image-$TARGET${NET:+-set}.bin
# Python with machfs (HFS writer): python3 -m venv .venv && .venv/bin/pip install machfs
PY=${PY:-$PWD/.venv/bin/python}
VOLS=(-v macplus-xtools:/home/build/x-tools -v "${NUGGET_WORK_VOLUME:-macplus-work}:/home/build/work"
  -v "$PWD/src:/src" -v "$PWD:/out" -v "$PWD/docker:/scripts" -v "$PWD/floppy:/floppy"
  -v "$PWD/userland:/userland" -v "$PWD/desktop:/desktop" -v "$PWD/hfs:/hfs")

# The Nugget Linux banner at the top of the boot messages (edit asciilogo.txt;
# the userland build installs it too, for the console above the shell)
python3 -I mklogo.py asciilogo.txt > src/linux/arch/m68k/68000/macplus/nugget_logo.h

# image.bin (for MAME's direct boot, mame/boot-linux.lua) is the base system,
# or the set with the desktop disk 2.
docker run --rm -e CROSS=m68k-macplus-uclinux-uclibc- -e BOARD="$BOARD" -e IMAGE="$IMAGE" -e MACPLUS_SCC_TC=$TC -e NET=$NET -e TOOLS=${TOOLS:-} -e PROF=${PROF:-} "${VOLS[@]}" \
  macplus-build flock /home/build/work/.build.lock bash -c '
  set -eo pipefail
  [ -d /home/build/work/sysroot-bb ] || /scripts/build-uclibc.sh | tail -1
  /userland/build-userland.sh >/tmp/userland.log 2>&1 || { tail -80 /tmp/userland.log; exit 1; }
  grep -E "per-process|rootfs|WARNING" /tmp/userland.log
  /scripts/kbuild.sh >/tmp/kernel.log 2>&1 || { tail -80 /tmp/kernel.log; exit 1; }
  ROOT=/home/build/work/rootfs
  if [ "$BOARD" = macclassic ]; then ROOT=$ROOT-macclassic; fi
  if [ -n "$NET" ]; then
    /scripts/mkimage.sh "$ROOT-desktop" "/out/$IMAGE"
    /floppy/build.sh "desktop=/out/$IMAGE"
  else
    /scripts/mkimage.sh "$ROOT" "/out/$IMAGE"
    /floppy/build.sh "base=/out/$IMAGE"
  fi'
cd floppy
if [ -n "$NET" ]; then
  STREAMS="--stream desktop,DESKTOP,build/stream-desktop.bin"
else
  STREAMS="--stream base,,build/stream-base.bin"
fi
# bootblock-header.bin: the first 138 bytes of a Mac OS boot floppy's boot blocks
"$PY" -I mkfloppy.py --header bootblock-header.bin --boot boot.bin --stage2 build/stage2.bin \
  $STREAMS --out $NAME.dsk ${SPLIT:+--split $SPLIT}
shopt -s nullglob
FILES=("$NAME.dsk" "$NAME.image" "$NAME"-2*.dsk "$NAME"-2*.image)
if [ "$BOARD" = macclassic ]; then
  "$PY" -I mkfloppy.py --header bootblock-header.bin --boot boot.bin --stage2 build/stage2.bin \
    $STREAMS --format 1440k --out "$NAME-hd.dsk" ${SPLIT:+--split $SPLIT}
  FILES+=("$NAME-hd.dsk" "$NAME-hd.image" "$NAME"-hd-2*.dsk "$NAME"-hd-2*.image)
fi
ls -l "${FILES[@]}"
# Real-Plus builds also go to minivmac/ (disk1.dsk is what Mini vMac boots).
if [ "$TARGET" = plus ] && [ -d ../minivmac ]; then
  rm -f ../minivmac/$NAME-2*.dsk ../minivmac/$NAME-2*.image
  cp "${FILES[@]}" ../minivmac/
fi
