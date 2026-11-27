#!/bin/bash
# Runs in the macplus-build container (from build-userland.sh, for the
# set): builds hfsutils (hfs/hfsutils-3.2.6, the command-line tools for
# Macintosh HFS disks: hmount, hls, hcopy, hformat ...) as one bFLT program,
# hfsutil, and installs it with its links into the root given.
set -e
R=$1
CROSS=${CROSS:-m68k-macplus-uclinux-uclibc-}
W=/home/build/work
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
S=$W/hfsutils
rm -rf $S && cp -a /hfs/hfsutils-3.2.6 $S
cd $S
SYS="--sysroot=$W/sysroot-bb"
export CC="${CROSS}gcc" AR="${CROSS}ar" RANLIB="${CROSS}ranlib"
export CFLAGS="$SYS -Os -m68000 -msep-data -fno-common -ffunction-sections -fdata-sections -DNUGGET=1 -std=gnu89 -Wno-implicit-int -Wno-implicit-function-declaration"
export LDFLAGS="$SYS -m68000 -msep-data -Wl,-elf2flt -Wl,--gc-sections -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3"
./configure --host=m68k-linux --build=x86_64-linux --without-tcl --without-tk >/dev/null
make -s hfsutil 2>&1 | grep -E "error|undefined|warning: implicit" || true
$FLTHDR -s 12288 hfsutil >/dev/null
install -m 755 hfsutil $R/bin/hfsutil
for t in hattrib hcd hcopy hdel hdir hformat hls hmkdir hmount hpwd hrename hrmdir humount hvol; do
  ln -sf hfsutil $R/bin/$t
done
echo "hfsutil: $(stat -c %s hfsutil) bytes"
# floppysaver: low-level format + an HFS volume, bad sectors set aside
$CC $CFLAGS -Ilibhfs /hfs/floppysaver.c libhfs/libhfs.a -o floppysaver $LDFLAGS 2>&1 | grep -E "error|undefined|warning" || true
$FLTHDR -s 8192 floppysaver >/dev/null
install -m 755 floppysaver $R/bin/floppysaver
echo "floppysaver: $(stat -c %s floppysaver) bytes"
