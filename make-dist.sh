#!/bin/bash
# Every Nugget Linux disk, built and gathered in dist/:
#   nugget-plus-shell   one floppy: a shell and the desktop
#   nugget-plus-1, -2   the desktop with networking (two floppies)
#   nugget-plus-apps    the apps floppy
#   nugget-plus-games   the games floppy
#   nugget-plus-hd.dsk  all of it on one 5 MB disk (Floppy Emu HD20, Mini vMac)
#   nugget-plus-hd.hda  the same as a SCSI disk (BlueSCSI, Snow)
#   nugget-plus-hd-2mb  without networking, for 2 MB: the desktop and the apps
#                       on a hard disk (.dsk: HD20, Mini vMac; .hda: SCSI)
#   nugget-lisa.image   the Lisa's 5 MB ProFile image (ESProFile, LisaEm)
# Floppies as .dsk (raw: Floppy Emu, MAME, Snow) and .image (DiskCopy 4.2).
set -e
cd "$(dirname "$0")"
./make-floppy.sh all
lisa/make-lisa.sh
rm -rf dist && mkdir dist
cp floppy/nugget-plus-{shell,1,2,apps,games}.{dsk,image} floppy/nugget-plus-hd.dsk floppy/nugget-plus-hd.hda floppy/nugget-plus-hd-2mb.dsk floppy/nugget-plus-hd-2mb.hda lisa/build/nugget-lisa.image dist/
ls -l dist
