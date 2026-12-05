#!/bin/bash
# Build bootable 800K Linux floppies.
#   ./make-floppy.sh plus       -> floppy/linux-plus.dsk + .image  (real Mac Plus):
#                                  the base system on one disk (a shell, no
#                                  networking: its kernel doesn't fit one disk)
#   ./make-floppy.sh plus set   -> floppy/linux-plus-set.dsk (disk 1) and
#                                  linux-plus-set-2.dsk: networking (the
#                                  EN/SC, SLIP on the printer port) and the
#                                  desktop (nugdesk, as the Lisa's); and
#                                  linux-plus-apps.dsk, the apps and games
#                                  (Applications, Games: the Lisa's ProFile's),
#                                  a floppy for either drive once it's up
#   ./make-floppy.sh mame [set] -> the same for MAME (its SCC clock differs)
#   ./make-floppy.sh plus set hd -> floppy/linux-plus-set-hd.dsk: the set on
#                                  one 5 MB hard disk image (raw), for Floppy
#                                  Emu's HD20 mode (the Plus ROM boots from
#                                  it) or Mini vMac: no disk 2 to insert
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
NET=
case ${2:-} in
  set|net) NET=1 ;;
  "") ;;
  *) echo "usage: $0 plus|mame [set] [hd]"; exit 1 ;;
esac
HD=
case ${3:-} in
  hd) HD=$((5 * 1024 * 1024)) ;;
  "") ;;
  *) echo "usage: $0 plus|mame [set] [hd]"; exit 1 ;;
esac
NAME=linux-$TARGET${NET:+-set}
[ -n "$HD" ] && NAME=$NAME-hd
# Python with machfs (HFS writer): python3 -m venv .venv && .venv/bin/pip install machfs
PY=${PY:-$PWD/.venv/bin/python}
VOLS="-v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work -v $PWD/src:/src -v $PWD:/out -v $PWD/docker:/scripts -v $PWD/floppy:/floppy -v $PWD/userland:/userland -v $PWD/desktop:/desktop -v $PWD/hfs:/hfs"

# The Nugget Linux banner at the top of the boot messages (edit asciilogo.txt;
# the userland build installs it too, for the console above the shell)
python3 -I mklogo.py asciilogo.txt > src/linux/arch/m68k/68000/macplus/nugget_logo.h

# image.bin (for MAME's direct boot, mame/boot-linux.lua) is the base system,
# or the set with the desktop disk 2.
docker run --rm -e CROSS=m68k-macplus-uclinux-uclibc- -e MACPLUS_SCC_TC=$TC -e NET=$NET -e NUGDESK=${NUGDESK:-} -e TOOLS=${TOOLS:-} -e PROF=${PROF:-} -e MACPLUS_QUIET=${MACPLUS_QUIET:-} $VOLS macplus-build bash -c '
  set -e
  [ -d /home/build/work/sysroot-bb ] || /scripts/build-uclibc.sh | tail -1
  (set -o pipefail; /userland/build-userland.sh | grep -E "per-process|rootfs|WARNING")	# (a failed build stops here)
  /scripts/kbuild.sh 2>&1 | grep -iE "error|warning:" | grep -v -E "no previous prototype|retain. attribute ignored" || true
  W=/home/build/work
  if [ -n "$NET" ]; then
    /scripts/mkimage.sh $W/rootfs-desktop /out/image.bin
    /floppy/build.sh desktop=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
    # the apps floppy'"'"'s programs: the Lisa'"'"'s (lisa/mkrootfs.sh), and FrogSurf
    # on the network (not the modem)
    A=/floppy/build/apps
    rm -rf $A && mkdir -p $A/Applications $A/Games
    B=/userland/nugapp/build-app.sh N=/userland/nugapp
    /userland/nugdesk-fonts.sh /tmp	# (Scribble'"'"'s text: font6x13.h)
    $B $A/Applications/Calculator $N/calculator.c
    CFLAGS=-I/tmp STACK=6144 $B $A/Applications/Scribble $N/scribble.c
    python3 $N/mknugedit.py /userland/nugdesk.c /tmp/nugedit.c
    STACK=6144 $B $A/Applications/NugEdit /tmp/nugedit.c
    for g in Bricks:bricks Bubbles:bubbles Doubles:doubles Facets:facets Landmine:landmine Solitaire:solitaire; do
      $B $A/Games/${g%%:*} $N/${g#*:}.c
    done
    STACK=8192 $B $A/Games/LisaQuest $N/lisaquest.c
    $B "$A/Games/Chuck-a Puck" $N/chuckapuck.c $N/puckspan.S
    if [ -f /desktop/frogsurf/nxfrogsurf.c ]; then
      CFLAGS="-I$N/nx -I/desktop/frogsurf -I/desktop -include $N/nugstdio.h" \
        STACK=8192 $B $A/Applications/FrogSurf /desktop/frogsurf/nxfrogsurf.c \
        /desktop/frogsurf/fsp.c /desktop/frogsurf/url.c /desktop/frogsurf/doc.c /desktop/fmclient.c \
        $N/nugnx.c $N/nugstdio.c
    fi
    ls -l $A/Applications $A/Games | grep -v total
  else
    /scripts/mkimage.sh $W/rootfs /out/image.bin
    /floppy/build.sh base=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
  fi'
cd floppy
if [ -n "$NET" ]; then
  STREAMS="--stream desktop,DESKTOP,build/stream-desktop.bin"
else
  STREAMS="--stream base,,build/stream-base.bin"
fi
# bootblock-header.bin: the first 138 bytes of a Mac OS boot floppy's boot blocks
$PY -I mkfloppy.py --header bootblock-header.bin --boot boot.bin --stage2 build/stage2.bin \
  $STREAMS --out $NAME.dsk ${SPLIT:+--split $SPLIT} ${HD:+--size $HD} \
  ${HD:+--volname "Nugget HD"} $([ -n "$HD" ] && [ -n "$NET" ] && echo --apps build/apps)
# the set's apps floppy (Applications, Games), the same for every set
if [ -n "$NET" ]; then
  $PY -I mkappsdisk.py build/apps linux-$TARGET-apps.dsk
fi
FILES=$(ls $NAME.dsk $NAME.image $NAME-2*.dsk $NAME-2*.image ${NET:+linux-$TARGET-apps.dsk linux-$TARGET-apps.image} 2>/dev/null || true)
ls -l $FILES
# Real-Plus builds also go to minivmac/ (disk1.dsk is what Mini vMac boots).
if [ $TARGET = plus ]; then
  rm -f ../minivmac/$NAME-2*.dsk ../minivmac/$NAME-2*.image
  cp $FILES ../minivmac/
fi
