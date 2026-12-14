#!/bin/bash
# Inside macplus-build. Build the kernel, ROMfs, boot code and applications
# once, before the host lays them out on floppies or a hard disk.
set -eo pipefail
[ -d /home/build/work/sysroot-bb ] || /scripts/build-uclibc.sh | tail -1
/userland/build-userland.sh | grep -E "per-process|rootfs|WARNING"
# Save the full log for failed cross-builds. Never package a stale vmlinux.
if ! /scripts/kbuild.sh > /floppy/build/kernel.log 2>&1; then
  tail -80 /floppy/build/kernel.log >&2
  exit 1
fi
sed -nE '/no previous prototype|retain. attribute ignored/d; /warning:/p' /floppy/build/kernel.log
W=/home/build/work
if [ -n "$NET" ]; then
  D=$W/rootfs-desktop
  # (NUGDESK_TEST=file, under floppy/: a test, never a release -- the
  # desktop started at the login, driven by that script, NUGDESK_SCRIPT
  # in nugdesk.c: deterministic in MAME, whose ADB mouse is not)
  if [ -n "$NUGDESK_TEST" ]; then
    rm -rf /tmp/rootd && cp -a $D /tmp/rootd && D=/tmp/rootd
    cp /floppy/$NUGDESK_TEST $D/etc/nugdesk.script
    printf "export NUGDESK_SCRIPT=/etc/nugdesk.script\n[ /proc/self/fd/0 -ef /dev/tty1 ] && [ ! -e /tmp/.t ] && : > /tmp/.t && exec /bin/nugdesk\n" >> $D/etc/profile
  fi
  /scripts/mkimage.sh $D /out/image.bin
  /floppy/build.sh desktop=/out/image.bin
  make -C /out/hda driver
  # The apps and games shared by the floppies and hard disks.
  A=/floppy/build/apps
  rm -rf $A && mkdir -p $A/Applications $A/Games
  B=/userland/nugapp/build-app.sh N=/userland/nugapp
  /userland/nugdesk-fonts.sh /tmp	# (Scribble's text: font6x13.h)
  $B $A/Applications/Calculator $N/calculator.c
  STACK=6144 $B $A/Applications/NugIRC $N/nugirc.c
  CFLAGS=-I/tmp STACK=6144 $B $A/Applications/NugMUD $N/nugmud.c
  CFLAGS=-I/tmp STACK=6144 $B $A/Applications/Scribble $N/scribble.c
  python3 $N/mknugedit.py /userland/nugdesk.c /tmp/nugedit.c
  STACK=6144 $B $A/Applications/NugEdit /tmp/nugedit.c
  for g in Bricks:bricks Bubbles:bubbles Facets:facets Landmine:landmine; do
    CFLAGS=-I/tmp $B $A/Games/${g%%:*} $N/${g#*:}.c	# (-I/tmp: romfont.h needs font6x11.h)
  done
  $B $A/Games/Doubles $N/doubles.c $N/rowblit.S
  CFLAGS=-I/tmp $B $A/Games/Solitaire $N/solitaire.c $N/rowblit.S
  STACK=8192 $B $A/Games/LisaQuest $N/lisaquest.c
  CFLAGS=-I/tmp STACK=6144 $B "$A/Games/Legend of Moof" $N/moof.c $N/moofblit.S
  if [ -f /floppy/build/gbcity_art.h ]; then	# (made from the bought tileset: see above)
    CFLAGS="-I/tmp -I/floppy/build" STACK=6144 $B "$A/Games/Great Borrow Car 6" $N/gbcity.c $N/gbcview.S
  fi
  if [ -f /doom/build/image.bin ]; then	# (DOOM built: its launcher, on the hard disk alone)
    $B $A/Games/DOOM $N/bootdoom.c
  fi
  $B "$A/Games/Chuck-a Puck" $N/chuckapuck.c $N/puckspan.S
  CFLAGS=-I/tmp $B "$A/Games/Time Guy 3D" $N/raycast.c $N/rayfill.S
  CFLAGS=-I/tmp $B "$A/Games/Super Action Guy" $N/actionguy.c $N/agcopy.S
  CFLAGS="-I/tmp -O2 -DGB_JIT" $B "$A/Games/GB Emu" $N/nuggb.c $N/gbcore.c $N/gbjit.c $N/gbjit_s.S $N/gbdraw.S
  if [ -f /desktop/frogsurf/nxfrogsurf.c ]; then
    CFLAGS="-I$N/nx -I/desktop/frogsurf -I/desktop -I/tmp -DNUGNX_OFFSCREEN -include $N/nugstdio.h" \
      STACK=8192 $B $A/Applications/FrogSurf /desktop/frogsurf/nxfrogsurf.c \
      /desktop/frogsurf/fsp.c /desktop/frogsurf/url.c /desktop/frogsurf/doc.c /desktop/fmclient.c \
      $N/nugnx.c $N/nugstdio.c
  fi
  ls -l $A/Applications $A/Games
else
  /scripts/mkimage.sh $W/rootfs /out/image.bin
  /floppy/build.sh base=/out/image.bin
fi
