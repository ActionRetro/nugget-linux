#!/bin/bash
# Runs in the macplus-build container: the Lisa's root filesystem, from the
# Plus's base one (userland/build-userland.sh) less what the Lisa can't use
# yet (the Plus's floppy and network tools, the serial-port login).
set -e
W=/home/build/work
R=$W/rootfs-lisa
rm -rf $R && cp -a $W/rootfs $R
cd $R/bin
for f in fdcopy nuggetinstall askfirst; do rm -f $f; done
# (evtest: only for a test that uses it)
[ -n "$LISA_TEST" ] && grep -qw evtest /lisa/$LISA_TEST 2>/dev/null || rm -f evtest
# BusyBox: the Lisa's own (busybox-lisa.frag: the Plus's, less the network
# code mount's CIFS brought, mount's labels, and eject), built from the
# Plus's tree (build-userland.sh's: patched), kept between builds
CROSS=m68k-macplus-uclinux-uclibc-
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
B=$W/busybox-lisa
FRAGS="/userland/busybox-nommu-base.config /userland/macplus.frag /lisa/busybox-lisa.frag"
[ -n "$LISA_FULLBB" ] || FRAGS="$FRAGS /lisa/busybox-lisa-slim.frag"
sum=$(cat $FRAGS $W/busybox/busybox-*/busybox_unstripped | md5sum; echo "$FRAGS")
if [ "$(cat $B/stamp 2>/dev/null)" != "$sum" ] || [ ! -f $B/busybox_unstripped ]; then
  rm -rf $B && cp -a $W/busybox/busybox-* $B && cd $B
  make ARCH=m68k CROSS_COMPILE=$CROSS clean >/dev/null
  /src/linux/scripts/kconfig/merge_config.sh -m -Q -O . $FRAGS >/dev/null
  yes "" | make ARCH=m68k CROSS_COMPILE=$CROSS oldconfig >/dev/null
  make ARCH=m68k CROSS_COMPILE=$CROSS -j$(nproc) busybox_unstripped busybox.links 2>&1 | grep -E "error|Error" || true
  $FLTHDR -s 10240 busybox_unstripped >/dev/null
  echo "$sum" > stamp
fi
cd $R
find . -type l -lname /bin/busybox -delete	# (the Plus's applets' links)
cp $B/busybox_unstripped bin/busybox
while read -r p; do
  case "$p" in ""|/bin/busybox) continue;; esac
  mkdir -p ".${p%/*}"; ln -sf /bin/busybox ".$p"
done < $B/busybox.links
cd $R/bin
# (and the Plus's test tools, if its last build had them: TOOLS=1)
for t in /userland/tools/*.c; do rm -f "$(basename "$t" .c)"; done
# fetch: the Lisa's (-DLISA: its picture, screen, clock and ProFile), built
# as build-userland.sh builds the Plus's
${CROSS}gcc --sysroot=$W/sysroot-bb -DLISA -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $R/bin/fetch /userland/fetch.c
rm -f $R/bin/fetch.gdb
$FLTHDR -s 4096 $R/bin/fetch >/dev/null
# pfs (pfs.c): files on the ProFile, a filesystem of its own in
# /dev/profile (the kernel's Minix and block layer were 134 KB): the
# desktop's ProFile disk (pfs -s, its helper), and the shell's pfs command
${CROSS}gcc --sysroot=$W/sysroot-bb -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $R/bin/pfs /lisa/pfs.c
mv -f $R/bin/pfs.gdb /lisa/build/pfs.gdb	# (its symbols: for the profiler)
$FLTHDR -s 4096 $R/bin/pfs >/dev/null
# modem (userland/modem.c): the WiFi modem on a serial port, the Lisa's
# way to the network (nugapp/nugmodem.c: the modem makes the connections)
${CROSS}gcc --sysroot=$W/sysroot-bb -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $R/bin/modem \
  /userland/modem.c /userland/nugapp/nugmodem.c
rm -f $R/bin/modem.gdb
$FLTHDR -s 4096 $R/bin/modem >/dev/null
# the apps that live on the ProFile (mklisa.py writes them to its files):
# the SDK's example, Scribble
# (the ProFile's apps in its Applications folder: mklisa.py makes it)
rm -rf /lisa/build/pfs && mkdir -p /lisa/build/pfs/Applications /lisa/build/pfs/Games
# (Scribble's text tool: the desktop's fixed font, font6x13.h)
/userland/nugdesk-fonts.sh /tmp
CFLAGS=-I/tmp STACK=6144 /userland/nugapp/build-app.sh /lisa/build/pfs/Applications/Scribble /userland/nugapp/scribble.c
# NugWrite, the word processor (built by writer/make-writer.sh): on the ProFile, run from RAM when opened
if [ -f /writer/NugWrite ]; then cp /writer/NugWrite /lisa/build/pfs/Applications/NugWrite; else echo "NOT BUILT: NugWrite (writer/make-writer.sh)"; fi
if [ -d /writer/examples ]; then mkdir -p /lisa/build/pfs/Examples && cp /writer/examples/* /lisa/build/pfs/Examples/; fi
# Calculator (nugdesk's, as an app of its own: on the ProFile, no RAM till it's used)
/userland/nugapp/build-app.sh /lisa/build/pfs/Applications/Calculator /userland/nugapp/calculator.c
# Wallpaper (the desktop's pattern: set, and kept on the ProFile)
/userland/nugapp/build-app.sh /lisa/build/pfs/Applications/Wallpaper /userland/nugapp/wallpaper.c
# Settings (the date and time: the system's, and the Lisa's own clock)
/userland/nugapp/build-app.sh /lisa/build/pfs/Applications/Settings /userland/nugapp/settings.c
# NugEdit (the text editor: nugdesk.c's, made an app by mknugedit.py)
python3 /userland/nugapp/mknugedit.py /userland/nugdesk.c /tmp/nugedit.c
STACK=6144 /userland/nugapp/build-app.sh /lisa/build/pfs/Applications/NugEdit /tmp/nugedit.c
# the games, in their own folder (the desktop's Apps menu lists them too)
/userland/nugapp/build-app.sh /lisa/build/pfs/Games/Landmine /userland/nugapp/landmine.c
/userland/nugapp/build-app.sh /lisa/build/pfs/Games/Doubles /userland/nugapp/doubles.c /userland/nugapp/rowblit.S
CFLAGS=-I/tmp /userland/nugapp/build-app.sh /lisa/build/pfs/Games/Solitaire /userland/nugapp/solitaire.c /userland/nugapp/rowblit.S
CFLAGS=-I/tmp /userland/nugapp/build-app.sh /lisa/build/pfs/Games/Bricks /userland/nugapp/bricks.c
/userland/nugapp/build-app.sh /lisa/build/pfs/Games/Facets /userland/nugapp/facets.c
/userland/nugapp/build-app.sh /lisa/build/pfs/Games/LisaQuest /userland/nugapp/lisaquest.c
/userland/nugapp/build-app.sh /lisa/build/pfs/Games/Bubbles /userland/nugapp/bubbles.c
/userland/nugapp/build-app.sh "/lisa/build/pfs/Games/Chuck-a Puck" /userland/nugapp/chuckapuck.c /userland/nugapp/puckspan.S
# and FrogSurf, where its source is (it isn't public: desktop/frogsurf): an
# app of its own on the ProFile, run from a copy in the RAM disk when opened
# (nothing in RAM till then), on the SDK's part of Nano-X (nugnx.c),
# through the WiFi modem (nugmodem.c), with the SDK's small printf and
# files (nugstdio.c) in place of the C library's stdio
if [ -f /desktop/frogsurf/nxfrogsurf.c ]; then
  CFLAGS="-I/userland/nugapp/nx -I/desktop/frogsurf -I/desktop -DLISA -include /userland/nugapp/nugstdio.h" \
    STACK=8192 /userland/nugapp/build-app.sh /lisa/build/pfs/Applications/FrogSurf /desktop/frogsurf/nxfrogsurf.c \
    /desktop/frogsurf/fsp.c /desktop/frogsurf/url.c /desktop/frogsurf/doc.c /desktop/fmclient.c \
    /userland/nugapp/nugnx.c /userland/nugapp/nugmodem.c /userland/nugapp/nugstdio.c
fi
# nugdesk (userland/nugdesk.c): the desktop, as the Plus's (the kernel's
# 6x11 for its system font: the Lisa's ROM has no Chicago)
/userland/nugdesk-fonts.sh /tmp
${CROSS}gcc --sysroot=$W/sysroot-bb -I/tmp -I/desktop -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $R/bin/nugdesk /userland/nugdesk.c \
  /userland/str68000.S /userland/draw68000.S	# (memcpy... and its fills' and text's rows by hand)
mv -f $R/bin/nugdesk.gdb /lisa/build/nugdesk.gdb	# (its symbols: for the profiler)
$FLTHDR -s 8192 $R/bin/nugdesk >/dev/null
# (its data, bss and stack: one block, under 32 KB, or a shell won't start)
per=$($FLTHDR $R/bin/nugdesk | awk '/Data Start/{ds=strtonum($3)} /BSS End/{be=strtonum($3)} /Stack Size/{st=strtonum($3)} END{print be-ds+st}')
[ "$per" -le 31744 ] || echo "WARNING: nugdesk needs a 64 KB block per process now ($per bytes): a shell may not start beside it" >&2
rm -rf $R/apps && mkdir -p $R/apps	# (not the Plus's, copied with its root)
for a in Eyes NugMon NugTerm; do ln -sf /bin/nugdesk "$R/apps/$a"; done	# (Doubles: on the ProFile)
# /dev: fixed nodes (genromfs makes @name,type,major,minor into one), not
# devtmpfs, which keeps each node's inode and entry in RAM and a thread
cd $R/dev
for d in console,c,5,1 tty,c,5,0 tty0,c,4,0 tty1,c,4,1 tty2,c,4,2 \
         null,c,1,3 zero,c,1,5 random,c,1,8 urandom,c,1,9 profile,c,10,245 \
         fb0,c,29,0 ptyp0,c,2,0 ptyp1,c,2,1 ttyp0,c,3,0 ttyp1,c,3,1 \
         ptyp2,c,2,2 ptyp3,c,2,3 ttyp2,c,3,2 ttyp3,c,3,3 \
         ttyS0,c,4,64 ttyS1,c,4,65; do
  touch "@$d"
done
mkdir -p input && touch input/@mice,c,13,63	# (the desktop: the screen, the mouse, ptys)
# init: nuginit (userland/nuginit.c: a few KB, where BusyBox's init holds
# ~28 KB for good), which mounts /proc and /tmp, runs /etc/rc, and keeps a
# shell on tty1 (/sbin/init was a link to BusyBox: not through it)
rm -f $R/sbin/init
${CROSS}gcc --sysroot=$W/sysroot-bb -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $R/sbin/init /userland/nuginit.c
rm -f $R/sbin/init.gdb $R/etc/inittab
$FLTHDR -s 2048 $R/sbin/init >/dev/null
cat > $R/etc/rc <<'RC'
cat /etc/banner
head -n 3 /proc/meminfo
echo 'Nugget Linux on the Lisa. Command = Ctrl, Option = Alt, Clear = Esc.'
echo 'nugdesk: the desktop (Option-N a terminal, Option-Q quits).'
RC
# LISA_TEST=script (under lisa/): run it at startup, before the shell (for
# testing in MAME, whose keyboard is too slow to type into)
if [ -n "$LISA_TEST" ]; then
  cp /lisa/$LISA_TEST $R/etc/test.sh && chmod +x $R/etc/test.sh
  # (and its script, if it has one: test/NAME.script)
  [ -f /lisa/${LISA_TEST%.sh}.script ] && cp /lisa/${LISA_TEST%.sh}.script $R/etc/desk.script
  echo 'exec /etc/test.sh' >> $R/etc/rc	# (no shell left behind it: RAM)
  # (the SDK's example app, when its script names it)
  if grep -qw Scribble /lisa/$LISA_TEST /lisa/${LISA_TEST%.sh}.script 2>/dev/null; then
    CFLAGS=-I/tmp STACK=6144 /userland/nugapp/build-app.sh $R/apps/Scribble /userland/nugapp/scribble.c
  fi
  # and the test programs (test/*.c) it names, as fetch is built (each
  # one in the root is RAM)
  for c in /lisa/test/*.c; do
    [ -e "$c" ] || continue
    grep -qw "$(basename $c .c)" /lisa/$LISA_TEST /lisa/${LISA_TEST%.sh}.script 2>/dev/null || continue
    b=$R/bin/$(basename $c .c)
    ${CROSS}gcc --sysroot=$W/sysroot-bb -Os -m68000 -msep-data -fno-common \
      -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
      -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $b $c \
      $(ls ${c%.c}.S 2>/dev/null)	# (and its assembly, if it has some)
    rm -f $b.gdb
    $FLTHDR -s 4096 $b >/dev/null
  done
fi
du -sk $R
