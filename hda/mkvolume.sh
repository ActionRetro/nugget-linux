#!/bin/bash
# Write a bootable HFS volume from the shared desktop build. With no
# options, use the release HD20 size (5 MiB, or 10 MiB with DOOM).
set -e
out=$1
size=${2:-}
case "$out" in /*) ;; *) out="$PWD/$out" ;; esac
cd "$(dirname "$0")/../floppy"
PY=${PY:-../.venv/bin/python}
opts=(--volname "Nugget HD")
if [ -n "$size" ]; then
  files=../hda/build/system
  wallpapers="$(dirname "$out")/wallpapers"
  boot=$files/boot.bin
  opts+=(--documents)
  GBROMS=${GBROMS:-../release-roms}
else
  files=build
  wallpapers=../hda/build/wallpapers
  rm -rf "$wallpapers"
  boot=boot.bin
  size=5
  [ ! -f ../doom/build/image.bin ] || size=10
fi
if [ -f "$files/apps/Games/DOOM" ]; then
  opts+=(--alt DOOM,../doom/build/image.bin)
fi
# As in make-dist.sh, GBROMS is relative to floppy/ unless absolute.
if [ -d "${GBROMS:-../gbemu}" ]; then
  opts+=(--roms "${GBROMS:-../gbemu}")
fi
if [ -d ../wallpapers ]; then
  "$PY" -I mkwallpapers.py ../wallpapers "$wallpapers"
  opts+=(--wallpapers "$wallpapers")
fi
"$PY" -I mkfloppy.py --header bootblock-header.bin --boot "$boot" \
  --stage2 "$files/stage2.bin" --stream "desktop,DESKTOP,$files/stream-desktop.bin" \
  --apps "$files/apps" --size $((size * 1024 * 1024)) "${opts[@]}" --out "$out"
