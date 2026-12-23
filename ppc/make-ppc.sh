#!/bin/bash
# make-ppc.sh: Nugget Linux's PowerPC side (the 601 of Apple's Power
# Macintosh Upgrade Card -- ppc/NOTES.md), built in macplus-ppc
# (docker/Dockerfile.ppc). For now its first step, on QEMU's g3beige (QEMU
# has no 601): our kernel tree (src/linux, 7.3.5) for 32-bit PowerPC,
# BusyBox static in an initramfs -> ppc/out/vmlinux-g3 (ppc/run-g3.sh)
set -e
cd "$(dirname "$0")"
M=$PWD
mkdir -p out
docker run --rm -e BB=${BB:-} -v macplus-work:/home/build/work -v "$M/../src":/src -v "$M":/ppc \
  -v "$M/../userland":/userland:ro macplus-ppc bash -c '
  set -e
  C=powerpc-linux-gnu-
  W=/home/build/work/ppc
  mkdir -p $W
  BV=1.36.1
  B=$W/busybox-$BV
  if [ ! -f $B/busybox ] || [ -n "$BB" ]; then
    rm -rf $B && cd $W
    [ -f busybox-$BV.tar.bz2 ] || wget -q https://busybox.net/downloads/busybox-$BV.tar.bz2
    tar xf busybox-$BV.tar.bz2 && cd $B
    patch -s -p1 < /userland/busybox-ls.patch
    make ARCH=powerpc CROSS_COMPILE=$C defconfig >/dev/null
    sed -i "s/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/; s/^CONFIG_TC=y/# CONFIG_TC is not set/" .config
    yes "" | make ARCH=powerpc CROSS_COMPILE=$C oldconfig >/dev/null
    make ARCH=powerpc CROSS_COMPILE=$C EXTRA_CFLAGS=-mcpu=601 -j$(nproc) busybox 2>&1 | grep -E "error|Error" || true
    [ -f busybox ]
  fi
  # the initramfs: BusyBox and its links, /init a shell script
  R=$W/initramfs && rm -rf $R && mkdir -p $R/bin $R/sbin $R/usr/bin $R/usr/sbin $R/proc $R/sys $R/dev $R/tmp
  cp $B/busybox $R/bin/ && ${C}strip $R/bin/busybox
  (cd $B && make ARCH=powerpc CROSS_COMPILE=$C busybox.links >/dev/null 2>&1)
  while read -r p; do [ "$p" = /bin/busybox ] || ln -sf /bin/busybox "$R$p"; done < $B/busybox.links
  cp /ppc/init $R/init && chmod 755 $R/init
  # (its device nodes: a list beside the directory -- not made by a user)
  printf "dir /dev 0755 0 0\nnod /dev/console 0600 0 0 c 5 1\nnod /dev/null 0666 0 0 c 1 3\n" > $W/initramfs.list
  # the kernel: mainline pmac32_defconfig, its own tree, the initramfs built in
  O=$W/kbuild-g3
  cd /src/linux
  [ -f $O/.config ] || make O=$O ARCH=powerpc CROSS_COMPILE=$C pmac32_defconfig >/dev/null
  scripts/config --file $O/.config --set-str INITRAMFS_SOURCE "$R $W/initramfs.list" --disable MODULES --disable SERIAL_8250 --enable DEVTMPFS
  make O=$O ARCH=powerpc CROSS_COMPILE=$C olddefconfig >/dev/null
  make O=$O ARCH=powerpc CROSS_COMPILE=$C -j$(nproc) vmlinux 2>&1 | grep -E "error:|Error " || true
  cp $O/vmlinux /ppc/out/vmlinux-g3
  ls -l /ppc/out/vmlinux-g3
  # Nugget kernels (ppc/NOTES.md, step 3): our platform (platforms/nugget),
  # allnoconfig and nugget.config -- the 601 for the card (a raw image, stage
  # 2 reads it), and the same but a G3 for QEMU (ppc/boot601/qemu)
  N=$W/initramfs-nug && rm -rf $N && cp -a $R $N && cp /ppc/init-nugget $N/init && chmod 755 $N/init
  for V in 601 g3; do
    O=$W/kbuild-nug$V
    mkdir -p $O
    cp /ppc/nugget.config $O/frag
    [ $V = 601 ] && echo CONFIG_PPC_BOOK3S_601=y >> $O/frag || echo CONFIG_PPC_BOOK3S_601=n >> $O/frag
    echo "CONFIG_INITRAMFS_SOURCE=\"$N $W/initramfs.list\"" >> $O/frag
    make O=$O ARCH=powerpc CROSS_COMPILE=$C KCONFIG_ALLCONFIG=$O/frag allnoconfig >/dev/null
    for o in $(grep -o "^CONFIG_[A-Z0-9_]*=[yn]" $O/frag); do
      grep -q "^$o" $O/.config || { [ "${o#*=}" = n ] && ! grep -q "^${o%=*}=" $O/.config; } || echo "  ($V: $o not taken)"
    done
    make O=$O ARCH=powerpc CROSS_COMPILE=$C -j$(nproc) vmlinux 2>&1 | grep -E "error:|Error |warning: " || true
    cp $O/vmlinux /ppc/out/vmlinux-nug$V
    ${C}objcopy -O binary $O/vmlinux /ppc/out/vmlinux-nug$V.bin
    ls -l /ppc/out/vmlinux-nug$V.bin
    ${C}nm $O/vmlinux | grep -E " (_stext|_end)$"
  done
  ${C}objdump -d /ppc/out/vmlinux-nug601 | grep -cwE "mftb|mftbu|tlbsync|tlbia|lwsync" | sed "s/^/  vmlinux-nug601: instructions a 601 lacks: /"
  ${C}objdump -d $R/bin/busybox | cut -f3 | awk "{print \$1}" | grep -cE "^(mftb|mftbu|fsel|fres|frsqrte|stfiwx|fsqrts?|lwsync|isel)$" | sed "s/^/  busybox: instructions a 601 lacks: /"
'
