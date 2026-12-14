#!/bin/bash
# Doom on the Mac Plus, a boot image of its own: Doom64KB (plusdoom/) on the
# bare machine -- no Linux: plusdoom/bare.c in its place -- with its WADs in
# the image, unpacked at 0x1000 by stage 2 as a kernel would be.
#   doom/make-doom-image.sh  -> doom/build/image.bin (MAME's direct boot too)
# (The WADs: Doom64KB's, from the shareware DOOM1.WAD; never committed.)
# A test: DOOMARGS="-timedemo demo3" (its arguments), DOOMENV="DOOMDETAIL=0"
# (its environment); what it prints goes out the modem port, as always.
set -e
cd "$(dirname "$0")"
python3 tools/mkscreens.py ../doom-testing/DOOM1.WAD wad/SCREENS.BIN
python3 tools/mapstrip.py wad/DOOM64NM.WAD wad/DOOM64NM-E1M1.WAD E1M1 E1M7	# (E1M7: the demo's)
python3 tools/spritestrip.py wad/DOOM64NG.WAD wad/DOOM64NG-PLUS.WAD BOSS BAL7 PLAY	# (never drawn here)
cd ..
docker run --rm -e BARE=1 -e DOOMARGS -e DOOMENV -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
  -v "$PWD/doom":/doom macplus-build bash -c '
  set -e
  /doom/plusdoom/build.sh /doom/build/doom
  cp /doom/build/doom.bin /doom/build/image.bin'
# and as a disk for the Plus itself: the image compressed (floppy/build.sh's
# stream, the base kernel's), on a 5 MB hard disk -- .dsk for a Floppy Emu
# (HD20), .hda for a BlueSCSI. (Not in dist/: the WAD isn't ours to pass on.)
docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work -v "$PWD/src":/src \
  -v "$PWD/floppy":/floppy -v "$PWD/doom":/doom -v "$PWD/hda":/hda macplus-build bash -c '
  set -eo pipefail
  export PATH=$(dirname $(ls /home/build/x-tools/*/bin/*-gcc | head -1)):$PATH
  make -C /hda driver
  /floppy/build.sh doom=/doom/build/image.bin | grep -E "image|error"'
cd floppy
${PY:-../.venv/bin/python} -I mkfloppy.py --header bootblock-header.bin --boot boot.bin --stage2 build/stage2.bin \
  --stream doom,,build/stream-doom.bin --size $((5 * 1024 * 1024)) --volname "Doom" --out ../doom/build/nugget-68k-doom.dsk
python3 -I ../hda/mkhda.py ../doom/build/nugget-68k-doom.dsk ../hda/build/scsidrvr.bin ../doom/build/nugget-68k-doom.hda
ls -l ../doom/build/nugget-68k-doom.*
