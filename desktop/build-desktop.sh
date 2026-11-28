#!/bin/bash
# Runs in the macplus-build container (from build-userland.sh): builds
# Nano-X (Microwindows, desktop/microwindows) and adds the desktop to the
# root given, ~/work/rootfs-desktop.
set -e
R=$1
CROSS=${CROSS:-m68k-macplus-uclinux-uclibc-}
W=/home/build/work
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
S=$W/nanox
# A fresh copy of the source with our files and changes
rm -rf $S && mkdir -p $S && cp -a /desktop/microwindows/src/. $S/
cp /desktop/Makefile.nugget /desktop/m68kmem.S $S/
cp /desktop/nxfiles.c /desktop/nxdoubles.c /desktop/nugedit.c /desktop/nugmon.c $S/demos/nanox/
mkdir -p $S/demos/nanox/frogsurf && cp /desktop/frogsurf/*.[ch] $S/demos/nanox/frogsurf/
cp /hfs/fsave.c /hfs/fsave.h /hfs/floppysaver.c $S/demos/nanox/	# Floppy Saver (app, command)
cp /desktop/mwconfig.nugget $S/include/
# the cursor the kernel draws, shared with the server (engine/devmouse.c)
cp /src/linux/arch/m68k/include/asm/macplus_cursor.h $S/include/
# (desktop/microwindows has our changes in place; microwindows.patch records them)
make -s -C $S -f Makefile.nugget -j$(nproc) CROSS=$CROSS FLTHDR=$FLTHDR 2>&1 | grep -E "error|warning: implicit|undefined" || true
for b in $S/bin/*; do
  [ -f "$b" ] && [ "${b%.gdb}" = "$b" ] || continue
  # FrogSurf needs the network: only on the networking set's desktop disk
  [ "${b##*/}" = frogsurf ] && [ -z "$NET" ] && continue
  # ... where Landmine makes room for it (the root is held in RAM)
  [ "${b##*/}" = nxmine ] && [ -n "$NET" ] && continue
  install -m 755 $b $R/bin/
done
install -m 755 /desktop/desktop $R/bin/desktop
install -m 755 /desktop/quitdesktop $R/bin/quitdesktop
# FloppySaver: the file manager run under that name (its code runs in place:
# a link costs no RAM, a program of its own would hold a second libhfs)
ln -sf nxfiles $R/bin/FloppySaver
ln -sf nxfiles $R/bin/floppysaver	# the command, as on the networking disk
# /apps: the desktop's programs, under their own names (the file manager's
# Applications)
mkdir -p $R/apps
for a in "Terminal:nxterm" "Clock:nxclock" "Calculator:nxcalc" "Landmine:nxmine" \
         "NugEdit:nugedit" "NugMon:nugmon" "Doubles:nxdoubles" "FloppySaver:FloppySaver" "Quit Desktop:quitdesktop"; do
  [ -e "$R/bin/${a#*:}" ] && ln -sf "/bin/${a#*:}" "$R/apps/${a%%:*}"
done
[ -n "$NET" ] && ln -sf /bin/frogsurf "$R/apps/FrogSurf"
ls -l $S/bin | grep -v gdb | awk 'NR>1 {printf "%s %s, ", $9, $5} END {print ""}'
