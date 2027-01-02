#!/bin/bash
# Nugget Linux for the Macintosh Plus, SE and Classic. Also runs in MAME,
# Snow and Mini vMac (the kernel finds out which: early.c, floppy.c).
#   ./make-floppy.sh shell -> floppy/nugget-68k-800k.dsk: one 800K floppy,
#                             a shell and the desktop, no networking
#   ./make-floppy.sh set   -> floppy/nugget-68k-1.dsk and -2.dsk: the
#                             desktop with networking (EN/SC, DaynaPORT,
#                             SLIP), and nugget-68k-apps.dsk and -games.dsk,
#                             the apps and the games, for either drive once
#                             it's up
#   ./make-floppy.sh hd    -> floppy/nugget-68k-hd.dsk: the set and the
#                             apps on one hard disk, for a Floppy Emu in
#                             HD20 mode or Mini vMac; and hda/nugget-68k-hd.hda,
#                             the same as a SCSI disk (BlueSCSI, Snow)
#   make hda [SIZE=14G]   -> see hda/README.md for custom BlueSCSI disks
#   ./make-floppy.sh all   -> the release disks (shell, set and hd)
# Each floppy as .dsk (raw) and .image (DiskCopy 4.2). SPLIT=<bytes> caps
# disk 1, to test the swap. (Old forms: "plus", "plus set", "plus set hd".)
set -e
cd "$(dirname "$0")"
case "$*" in
  ""|plus|mame|shell) WHAT=shell ;;
  "plus set"|"mame set"|"plus net"|set|net) WHAT=set ;;
  "plus set hd"|hd) WHAT=hd ;;
  "set hd") WHAT=sethd ;;	# (both from one build: all)
  all) WHAT=all ;;
  *) echo "usage: $0 shell|set|hd|all"; exit 1 ;;
esac
if [ "$WHAT" = all ]; then
  "$0" shell
  exec "$0" set hd
fi
PY=${PY:-$PWD/.venv/bin/python}
if [ "$WHAT" = shell ]; then
  bash docker/build-68k.sh shell
else
  bash docker/build-68k.sh desktop
fi
cd floppy
mk() {	# out.dsk [mkfloppy options]
  local out=$1; shift
  "$PY" -I mkfloppy.py --header bootblock-header.bin --boot boot.bin --stage2 build/stage2.bin "$@" --out "$out"
}

if [ $WHAT = shell ]; then
  mk nugget-68k-800k.dsk --stream base,,build/stream-base.bin
  [ ! -f nugget-68k-800k-2.dsk ] || { echo "the shell disk no longer fits one floppy"; exit 1; }
  FILES="nugget-68k-800k.dsk nugget-68k-800k.image"
else
  FILES="nugget-68k-apps.dsk nugget-68k-apps.image nugget-68k-games.dsk nugget-68k-games.image"
  if [ $WHAT = set ] || [ $WHAT = sethd ]; then
    # (mkfloppy names disk 2 after disk 1: nugget-68k-2)
    mk nugget-68k.dsk --stream desktop,DESKTOP,build/stream-desktop.bin ${SPLIT:+--split $SPLIT}
    mv nugget-68k.dsk nugget-68k-1.dsk && mv nugget-68k.image nugget-68k-1.image
    FILES="nugget-68k-1.dsk nugget-68k-1.image nugget-68k-2.dsk nugget-68k-2.image $FILES"
  fi
  if [ $WHAT != set ]; then
    PY="$PY" make -C ../hda release
    FILES="nugget-68k-hd.dsk $FILES"
  fi
  "$PY" -I mkappsdisk.py build/apps nugget-68k-apps.dsk Applications Apps
  NOFLOPPY="DOOM" "$PY" -I mkappsdisk.py build/apps nugget-68k-games.dsk Games Games	# (DOOM: the hard disk's only)
fi
ls -l $FILES
[ ! -d ../minivmac ] || cp $FILES ../minivmac/	# (Mini vMac boots its disk1.dsk)
