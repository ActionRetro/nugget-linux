#!/bin/bash
# make-next.sh: Nugget Linux for the NeXTstation Color -> next/out/nugget-next.hda,
# a SCSI disk (Previous: next/run-previous.sh; a BlueSCSI: HD00_512.hda)
#   - init (next/init) and the initramfs list
#   - the kernel: src/linux, arch/m68k/configs/next_defconfig, in its own
#     build tree (work/kbuild-next), with Debian's m68k-linux-gnu- (an MMU
#     kernel: the Plus's is nommu, its compiler uClinux's)
#   - the booter (next/boot/boot.S) with the kernel after it, as the
#     disk's boot program (mkboot.py, mkdisk.py)
set -e
cd "$(dirname "$0")"
N=$PWD
mkdir -p out
docker run --rm -e BB=${BB:-} -v macplus-work:/home/build/work -v "$N/../src":/src -v "$N":/next -v "$N/../userland":/userland -v "$N/../desktop":/desktop macplus-build bash -c '
  set -e
  C=m68k-linux-gnu-
  W=/home/build/work/next
  mkdir -p $W
  # BusyBox (the Plus'"'"'s version, with its patches), static, for an MMU
  # system: its own tree, made once (BB=1: again)
  BV=1.36.1
  B=/home/build/work/busybox-next/busybox-$BV
  if [ ! -f $B/busybox ] || [ -n "$BB" ]; then
    rm -rf /home/build/work/busybox-next && mkdir -p /home/build/work/busybox-next
    cd /home/build/work/busybox-next
    wget -q https://busybox.net/downloads/busybox-$BV.tar.bz2 && tar xf busybox-$BV.tar.bz2
    cd $B
    patch -s -p1 < /userland/busybox-ls.patch
    patch -s -p1 < /userland/busybox-mount-nonfs.patch
    make defconfig >/dev/null
    sed -i -e "s/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/" \
           -e "s/^CONFIG_TC=y/# CONFIG_TC is not set/" .config
    yes "" | make ARCH=m68k CROSS_COMPILE=$C oldconfig >/dev/null
    make ARCH=m68k CROSS_COMPILE=$C -j$(nproc) busybox 2>&1 | grep -E "error|Error" || true
    [ -f busybox ]
  fi
  # the root: next/rootfs, BusyBox and its links
  R=$W/rootfs
  rm -rf $R && mkdir -p $R/bin $R/sbin $R/usr/bin $R/usr/sbin
  cp -a /next/rootfs/. $R/
  cp $B/busybox $R/bin/busybox
  ${C}strip $R/bin/busybox
  (cd $B && make ARCH=m68k CROSS_COMPILE=$C busybox.links >/dev/null 2>&1)
  while read -r p; do
    case "$p" in ""|/bin/busybox) continue;; esac
    mkdir -p "$R${p%/*}"; ln -sf /bin/busybox "$R$p"
  done < $B/busybox.links
  ln -sf /bin/busybox $R/init
  # NugDesk (userland/nugdesk.c, -DNEXT): the Plus'"'"'s single disk'"'"'s desktop,
  # its screen a picture we draw on, put on the NeXT'"'"'s in its colors
  /userland/nugdesk-fonts.sh /tmp
  mkdir -p /tmp/nxinc/asm && cp /src/linux/arch/m68k/include/asm/macplus_cursor.h /tmp/nxinc/asm/
  ${C}gcc -static -Os -m68040 -DMACPLUS -DSINGLE -DNEXT -I/tmp/nxinc -I/tmp -I/desktop \
    -o $R/bin/nugdesk /userland/nugdesk.c /userland/draw68000.S 2>&1 | grep -E "error|warning: impl" || true
  [ -f $R/bin/nugdesk ]
  cp $R/bin/nugdesk /next/out/nugdesk.elf	# (its symbols: for debugging)
  ${C}strip $R/bin/nugdesk
  ln -sf nugdesk $R/bin/desktop
  mkdir -p $R/apps && for a in Eyes NugMon NugTerm; do ln -sf /bin/nugdesk "$R/apps/$a"; done
  # the initramfs: that folder, and the device nodes (the list)
  cp /next/init/initramfs.list $W/initramfs.list
  # the kernel
  O=/home/build/work/kbuild-next
  mkdir -p $O
  cd /src/linux
  if [ ! -f $O/.config ] || [ arch/m68k/configs/next_defconfig -nt $O/.config ]; then
    make O=$O ARCH=m68k CROSS_COMPILE=$C next_defconfig >/dev/null
  fi
  # (a failed build stops here: an old vmlinux was packaged once, the link
  # failure only in the output)
  make O=$O ARCH=m68k CROSS_COMPILE=$C -j$(nproc) vmlinux > $W/kbuild.log 2>&1 || { tail -20 $W/kbuild.log; exit 1; }
  grep -E "warning:" $W/kbuild.log || true
  ${C}objcopy -O binary $O/vmlinux $W/vmlinux.bin
  ST=$(${C}nm $O/vmlinux | awk "\$3==\"_stext\"{print \"0x\"\$1}")
  EN=$(${C}nm $O/vmlinux | awk "\$3==\"_end\"{print \"0x\"\$1}")
  # the booter (the ROM loads it; it reads the kernel from the disk itself)
  ${C}gcc -m68040 -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static \
    -Wl,-N -Wl,--build-id=none -Wl,-Ttext=0x05800000 -Wl,-e,_start -o $W/boot.elf \
    /next/boot/start.S /next/boot/boot.c -lgcc
  ${C}objcopy -O binary -R ".note*" -R .comment $W/boot.elf $W/boot.bin
  python3 /next/mkdisk.py /next/out/nugget-next.hda --boot $W/boot.bin --load 0x05800000 --size 64 \
    --kernel $W/vmlinux.bin --stext $ST --end $EN
  cp $O/System.map /next/out/System.map
'
ls -l out/nugget-next.hda
