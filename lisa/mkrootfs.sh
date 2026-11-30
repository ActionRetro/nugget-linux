#!/bin/bash
# Runs in the macplus-build container: the Lisa's root filesystem, from the
# Plus's base one (userland/build-userland.sh) less what the Lisa can't use
# yet (the Plus's floppy and network tools, the serial-port login).
set -e
W=/home/build/work
R=$W/rootfs-lisa
rm -rf $R && cp -a $W/rootfs $R
cd $R/bin
for f in fdcopy nuggetinstall fetch askfirst evtest; do rm -f $f; done
# /dev: fixed nodes (genromfs makes @name,type,major,minor into one), not
# devtmpfs, which keeps each node's inode and entry in RAM and a thread
cd $R/dev
for d in console,c,5,1 tty,c,5,0 tty0,c,4,0 tty1,c,4,1 tty2,c,4,2 \
         null,c,1,3 zero,c,1,5 random,c,1,8 urandom,c,1,9 profile,c,10,245; do
  touch "@$d"
done
cat > $R/etc/inittab <<'TAB'
::sysinit:/bin/dmesg -n 4
::sysinit:/bin/mount -t proc proc /proc
::sysinit:/bin/mount -t ramfs tmp /tmp
::sysinit:/bin/cat /etc/banner
::sysinit:/bin/sed -n 1,3p /proc/meminfo
::sysinit:/bin/echo 'Nugget Linux on the Lisa. Command = Ctrl, Option = Alt, Clear = Esc.'
tty1::respawn:-/bin/sh
TAB
# LISA_TEST=script (under lisa/): run it at startup, before the shell (for
# testing in MAME, whose keyboard is too slow to type into)
if [ -n "$LISA_TEST" ]; then
  cp /lisa/$LISA_TEST $R/etc/test.sh && chmod +x $R/etc/test.sh
  sed -i 's|^tty1::respawn|::sysinit:/etc/test.sh\n&|' $R/etc/inittab
fi
du -sk $R
