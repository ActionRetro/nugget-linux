#!/bin/bash
# Host side of the shared 68K build. Both disk writers use the same
# boot blocks and the same desktop, including the apps and games.
set -e
cd "$(dirname "$0")/.."
case "$1" in
  shell) NET= ;;
  desktop) NET=1 ;;
  *) echo "usage: $0 shell|desktop" >&2; exit 1 ;;
esac
if [ ! -d src/linux/arch/m68k/68000/macplus ]; then
  echo "Missing patched src/linux. See Building in README.md." >&2
  exit 1
fi
if [ "$1" = desktop ] && ! grep -qs 'define _FILE_OFFSET_BITS 64' hfs/hfsutils-3.2.6/libhfs/os/unix.c; then
  echo "Missing large-disk support. Apply hfs/hfsutils.patch to fresh hfsutils 3.2.6 sources (see hfs/README.md)." >&2
  exit 1
fi

# The Nugget Linux banner at the top of the boot messages (edit asciilogo.txt;
# the userland build installs it too, for the console above the shell)
python3 -I mklogo.py asciilogo.txt > src/linux/arch/m68k/68000/macplus/nugget_logo.h

# Great Borrow Car 6: all its art from a bought city tileset, kept out of
# the tree (GBC/City, git-ignored) -- the header made from it into the
# build's own folder, never kept; no tileset there, no game. The disks
# built here have it in them; the repository never does. (Made again only
# when it's older than the tileset or its maker: a minute's work.)
mkdir -p floppy/build
rm -f floppy/build/gbc_city.h
H=floppy/build/gbcity_art.h
if [ -d GBC/City ]; then
  if [ ! -s $H ] || [ userland/nugapp/mkgbcity.py -nt $H ] || [ -n "$(find GBC/City -newer $H -name '*.png')" ]; then
    python3 userland/nugapp/mkgbcity.py GBC/City > $H.new && mv $H.new $H || rm -f $H $H.new
  fi
else
  rm -f $H
fi

# Hand the build inputs to the container. Keep disk formatting on the host.
docker run --rm -e CROSS=m68k-macplus-uclinux-uclibc- -e NET="$NET" \
  -e NUGDESK -e NUGDESK_CFLAGS -e TOOLS -e PROF -e MACPLUS_QUIET -e NUGDESK_TEST \
  -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
  -v "$PWD/src:/src" -v "$PWD:/out" -v "$PWD/docker:/scripts" -v "$PWD/floppy:/floppy" \
  -v "$PWD/userland:/userland" -v "$PWD/desktop:/desktop" -v "$PWD/hfs:/hfs" -v "$PWD/doom:/doom" \
  macplus-build bash /scripts/build-system.sh
