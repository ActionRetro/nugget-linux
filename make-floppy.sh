#!/bin/bash
# Build bootable 800K Linux floppies.
#   ./make-floppy.sh plus       -> floppy/linux-plus.dsk + .image  (real Mac Plus):
#                                  the base system on one disk
#   ./make-floppy.sh plus desktop -> floppy/linux-plus-desktop.dsk (disk 1) and
#                                  linux-plus-desktop-2.dsk: the Nano-X desktop,
#                                  without networking (its kernel is ~700 KB
#                                  smaller: that much more memory for programs)
#   ./make-floppy.sh plus set   -> floppy/linux-plus-set.dsk (disk 1) and two
#                                  disk 2s to choose from at boot:
#                                  linux-plus-set-2-net.dsk (networking: SLIP on
#                                  the printer port) and linux-plus-set-2-desktop.dsk
#                                  (networking + the Nano-X desktop)
#   ./make-floppy.sh mame [set] -> the same for MAME (its SCC clock differs)
# "net" is another name for "set". The set's kernel has networking, which is
# what puts it on two disks. SPLIT=<bytes> caps disk 1, to test the swap.
set -e
cd "$(dirname "$0")"
TARGET=${1:-plus}
case $TARGET in
  plus) TC=10 ;;
  mame) TC=11 ;;
  *) echo "usage: $0 plus|mame [set]"; exit 1 ;;
esac
NET= DESK=
case ${2:-} in
  set|net) NET=1 ;;
  desktop) DESK=1 ;;
  "") ;;
  *) echo "usage: $0 plus|mame [set|desktop]"; exit 1 ;;
esac
NAME=linux-$TARGET${NET:+-set}${DESK:+-desktop}
# Python with machfs (HFS writer): python3 -m venv .venv && .venv/bin/pip install machfs
PY=${PY:-$PWD/.venv/bin/python}
VOLS="-v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work -v $PWD/src:/src -v $PWD:/out -v $PWD/docker:/scripts -v $PWD/floppy:/floppy -v $PWD/userland:/userland -v $PWD/desktop:/desktop -v $PWD/hfs:/hfs"

# The Nugget Linux banner at the top of the boot messages (edit asciilogo.txt;
# the userland build installs it too, for the console above the shell)
python3 -I mklogo.py asciilogo.txt > src/linux/arch/m68k/68000/macplus/nugget_logo.h

# image.bin (for MAME's direct boot, mame/boot-linux.lua) is the base system,
# or the set with the desktop disk 2.
docker run --rm -e CROSS=m68k-macplus-uclinux-uclibc- -e MACPLUS_SCC_TC=$TC -e NET=$NET -e DESK=$DESK -e TOOLS=${TOOLS:-} -e PROF=${PROF:-} $VOLS macplus-build bash -c '
  set -e
  [ -d /home/build/work/sysroot-bb ] || /scripts/build-uclibc.sh | tail -1
  /userland/build-userland.sh | grep -E "per-process|rootfs|WARNING"
  /scripts/kbuild.sh 2>&1 | grep -iE "error|warning:" | grep -v -E "no previous prototype|retain. attribute ignored" || true
  W=/home/build/work
  if [ -n "$NET" ]; then
    /scripts/mkimage.sh $W/rootfs-net /out/image-net.bin
    /scripts/mkimage.sh $W/rootfs-desktop /out/image.bin
    /floppy/build.sh net=/out/image-net.bin desktop=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
    rm -f /out/image-net.bin
  elif [ -n "$DESK" ]; then
    /scripts/mkimage.sh $W/rootfs-desk /out/image.bin
    /floppy/build.sh desktop=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
  else
    /scripts/mkimage.sh $W/rootfs /out/image.bin
    /floppy/build.sh base=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
  fi'
cd floppy
if [ -n "$NET" ]; then
  STREAMS="--stream net,NETWORKING,build/stream-net.bin --stream desktop,DESKTOP,build/stream-desktop.bin"
elif [ -n "$DESK" ]; then
  STREAMS="--stream desktop,DESKTOP,build/stream-desktop.bin"
else
  STREAMS="--stream base,,build/stream-base.bin"
fi
# bootblock-header.bin: the first 138 bytes of a Mac OS boot floppy's boot blocks
$PY -I mkfloppy.py --header bootblock-header.bin --boot boot.bin --stage2 build/stage2.bin \
  $STREAMS --out $NAME.dsk ${SPLIT:+--split $SPLIT}
FILES=$(ls $NAME.dsk $NAME.image $NAME-2*.dsk $NAME-2*.image 2>/dev/null)
ls -l $FILES
# Real-Plus builds also go to minivmac/ (disk1.dsk is what Mini vMac boots).
if [ $TARGET = plus ]; then
  rm -f ../minivmac/$NAME-2*.dsk ../minivmac/$NAME-2*.image
  cp $FILES ../minivmac/
fi
