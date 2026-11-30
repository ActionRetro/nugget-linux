#!/bin/bash
# Runs in the macplus-build container: the Lisa's root filesystem, from the
# Plus's base one (userland/build-userland.sh) less what the Lisa can't use
# yet (the Plus's floppy and network tools, the serial-port login).
set -e
W=/home/build/work
R=$W/rootfs-lisa
rm -rf $R && cp -a $W/rootfs $R
cd $R/bin
for f in fdcopy nuggetinstall askfirst evtest; do rm -f $f; done
# fetch: the Lisa's (-DLISA: its picture, screen, clock and ProFile), built
# as build-userland.sh builds the Plus's
CROSS=m68k-macplus-uclinux-uclibc-
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
${CROSS}gcc --sysroot=$W/sysroot-bb -DLISA -Os -m68000 -msep-data -fno-common \
  -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $R/bin/fetch /userland/fetch.c
rm -f $R/bin/fetch.gdb
$FLTHDR -s 4096 $R/bin/fetch >/dev/null
# /dev: fixed nodes (genromfs makes @name,type,major,minor into one), not
# devtmpfs, which keeps each node's inode and entry in RAM and a thread
cd $R/dev
for d in console,c,5,1 tty,c,5,0 tty0,c,4,0 tty1,c,4,1 tty2,c,4,2 \
         null,c,1,3 zero,c,1,5 random,c,1,8 urandom,c,1,9 profile,c,10,245; do
  touch "@$d"
done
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
sed -n 1,3p /proc/meminfo
echo 'Nugget Linux on the Lisa. Command = Ctrl, Option = Alt, Clear = Esc.'
RC
# LISA_TEST=script (under lisa/): run it at startup, before the shell (for
# testing in MAME, whose keyboard is too slow to type into)
if [ -n "$LISA_TEST" ]; then
  cp /lisa/$LISA_TEST $R/etc/test.sh && chmod +x $R/etc/test.sh
  echo /etc/test.sh >> $R/etc/rc
  # and the test programs (test/*.c), as fetch is built
  for c in /lisa/test/*.c; do
    [ -e "$c" ] || continue
    b=$R/bin/$(basename $c .c)
    ${CROSS}gcc --sysroot=$W/sysroot-bb -Os -m68000 -msep-data -fno-common \
      -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
      -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $b $c
    rm -f $b.gdb
    $FLTHDR -s 4096 $b >/dev/null
  done
fi
du -sk $R
