#!/bin/bash
# Every Nugget Linux disk, built and gathered in dist/:
#   Nugget Linux 68K (4 MB):
#     nugget-68k-800k       one floppy: a shell and the desktop, no networking
#     nugget-68k-1, -2      the desktop with networking (two floppies)
#     nugget-68k-apps       the apps floppy
#     nugget-68k-games      the games floppy
#     nugget-68k-hd.dsk     all of it on one hard disk (Floppy Emu HD20, Mini vMac)
#     nugget-68k-hd.hda     the same as a SCSI disk (BlueSCSI, Snow)
#   nugget-lisa.image   the Lisa's 5 MB ProFile image (ESProFile, LisaEm)
# Floppies as .dsk (raw: Floppy Emu, MAME, Snow) and .image (DiskCopy 4.2).
set -e
cd "$(dirname "$0")"
./make-floppy.sh all
lisa/make-lisa.sh
rm -rf dist && mkdir dist
cp floppy/nugget-68k-{800k,1,2,apps,games}.{dsk,image} floppy/nugget-68k-hd.dsk floppy/nugget-68k-hd.hda lisa/build/nugget-lisa.image dist/
ls -l dist
