#!/bin/bash
# Runs in the macplus-build container: the Amiga's root (the trapdoor's
# 512 KB ROMfs), from the Plus's base one (userland/build-userland.sh), as
# the Lisa's is (lisa/mkrootfs.sh), with a BusyBox of its own.
set -e
W=/home/build/work R=$W/rootfs-amiga
CROSS=m68k-macplus-uclinux-uclibc-
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
U=/userland
# a program: cc OUT STACK SOURCES... (libgcc's divide and multiply in at
# once: they call each other with 16-bit branches)
cc() {
  local out=$1 stack=$2; shift 2
  ${CROSS}gcc --sysroot=$W/sysroot-bb -Os -m68000 -msep-data -fno-common \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
    -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 -o $out "$@"
  mkdir -p /amiga/build/gdb && mv -f $out.gdb /amiga/build/gdb/
  $FLTHDR -s $stack $out >/dev/null
}
rm -rf $R && cp -a $W/rootfs $R
cd $R/bin
rm -f fdcopy nuggetinstall desktop nugdesk
[ -n "$TEST" ] || rm -f evtest

B=$W/busybox-amiga
FRAGS="$U/busybox-nommu-base.config $U/macplus.frag /lisa/busybox-lisa.frag /amiga/busybox-amiga.frag"
sum=$(cat $FRAGS $W/busybox/busybox-*/busybox_unstripped | md5sum)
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
find . -type l -lname /bin/busybox -delete
cp $B/busybox_unstripped bin/busybox
while read -r p; do
  case "$p" in ""|/bin/busybox) continue;; esac
  mkdir -p ".${p%/*}"; ln -sf /bin/busybox ".$p"
done < $B/busybox.links
rm -f sbin/init
cc sbin/init 2048 $U/nuginit.c
cc bin/askfirst 1024 -DAMIGA $U/askfirst.c
cc bin/fetch 4096 -DLISA -DAMIGA $U/fetch.c
cc bin/pfs 4096 -DAMIGA /lisa/pfs.c

$U/nugdesk-fonts.sh /tmp
if [ -z "$NODESK" ]; then
  cc bin/nugdesk 8192 -DAMIGA $NUGDESK_CFLAGS -I/tmp -I/desktop -I/src/linux/arch/m68k/include \
    $U/nugdesk.c $U/str68000.S $U/draw68000.S
  per=$($FLTHDR bin/nugdesk | awk '/Data Start/{ds=strtonum($3)} /BSS End/{be=strtonum($3)} /Stack Size/{st=strtonum($3)} END{print be-ds+st}')
  echo "nugdesk: $(stat -c %s bin/nugdesk) bytes, $per a process"
  [ "$per" -le 31744 ] || echo "WARNING: nugdesk needs a 64 KB block per process now"
  ln -sf nugdesk bin/desktop
fi
rm -rf apps && mkdir -p apps
for a in Eyes NugMon NugTerm; do ln -sf /bin/nugdesk apps/$a; done

# /dev: fixed nodes (genromfs makes @name,type,major,minor into one)
rm -rf dev && mkdir -p dev/input && cd dev
for d in console,c,5,1 tty,c,5,0 tty0,c,4,0 tty1,c,4,1 tty2,c,4,2 \
         null,c,1,3 zero,c,1,5 random,c,1,8 urandom,c,1,9 \
         fb0,c,29,0 ttyS0,c,4,64 fd0,c,10,240 fd1,c,10,241 hd0,c,10,244 sound,c,10,242 pointer,c,10,243 \
         ptyp0,c,2,0 ptyp1,c,2,1 ptyp2,c,2,2 ptyp3,c,2,3 \
         ttyp0,c,3,0 ttyp1,c,3,1 ttyp2,c,3,2 ttyp3,c,3,3; do
  touch "@$d"
done
touch input/@mice,c,13,63
cd $R
rm -f etc/inittab
{ printf '\033[H\033[2J'; cat /amiga/asciilogo.txt; echo; } > etc/banner
cat > etc/rc <<'RC'
cat /etc/banner
head -n 3 /proc/meminfo
echo 'On the Amiga 500. The Amiga keys are Ctrl too. nugdesk: the desktop.'
RC
sed -i "s/macplus:/amiga:/" etc/profile
[ -n "$NODESK" ] && sed -i '/^if \[ -x/,$d' etc/profile
# TEST=dir (under amiga/): its script.sh run at the start, test.desk the desktop's
if [ -n "$TEST" ]; then
  [ -f /amiga/$TEST.sh ] && install -m 755 /amiga/$TEST.sh etc/test.sh && echo '/etc/test.sh' >> etc/rc
  [ -f /amiga/$TEST.desk ] && cp /amiga/$TEST.desk etc/test.desk && sed -i '1i export NUGDESK_SCRIPT=/etc/test.desk' etc/profile
fi
echo "root: $(du -sk --apparent-size $R | cut -f1) KB, busybox $(stat -c %s bin/busybox)"
