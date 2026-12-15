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
docker run --rm -e BB=${BB:-} -v macplus-work:/home/build/work -v "$N/../src":/src -v "$N":/next -v "$N/../userland":/userland -v "$N/../desktop":/desktop -v "$N/../floppy":/floppy -v "${GBROMS:-$N/../gbemu}":/gbroms:ro macplus-build bash -c '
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
  # (the network: eth-up, as the Plus'"'"'s; the name server where eth-up and
  # the desktop'"'"'s Network panel write it)
  cp /userland/eth-up $R/bin/ && chmod 755 $R/bin/eth-up
  ln -sf /tmp/resolv.conf $R/etc/resolv.conf
  # NugDesk (userland/nugdesk.c, -DNEXT): the Plus'"'"'s hard disk'"'"'s desktop,
  # its screen a picture we draw on, put on the NeXT'"'"'s in its colors
  /userland/nugdesk-fonts.sh /tmp
  mkdir -p /tmp/nxinc/asm && cp /src/linux/arch/m68k/include/asm/macplus_cursor.h /tmp/nxinc/asm/
  ${C}gcc -static -Os -m68040 -DMACPLUS -DNEXT -I/tmp/nxinc -I/tmp -I/desktop \
    -o $R/bin/nugdesk /userland/nugdesk.c /userland/draw68000.S 2>&1 | grep -E "error|warning: impl" || true
  [ -f $R/bin/nugdesk ]
  cp $R/bin/nugdesk /next/out/nugdesk.elf	# (its symbols: for debugging)
  ${C}strip $R/bin/nugdesk
  ln -sf nugdesk $R/bin/desktop
  mkdir -p $R/apps && for a in Eyes NugMon NugTerm; do ln -sf /bin/nugdesk "$R/apps/$a"; done
  # the apps and games (userland/nugapp: the Plus'"'"'s, built for the NeXT --
  # make-floppy.sh'"'"'s list, and FrogSurf NeXT; not DOOM'"'"'s launcher), in
  # /apps: the Apps menu; glibc'"'"'s libraries once
  mkdir -p $R/lib && cp -a /usr/m68k-linux-gnu/lib/ld.so.1 /usr/m68k-linux-gnu/lib/libc.so.6 \
    /usr/m68k-linux-gnu/lib/libm.so.6 /usr/m68k-linux-gnu/lib/libgcc_s.so.2 $R/lib/
  B=/next/build-app-next.sh N=/userland/nugapp A=$R/apps
  app() { "$B" "$@" 2>&1 | grep -E "error" || true; [ -f "$1" ] || echo "NOT BUILT: $1"; }
  app $A/Calculator $N/calculator.c
  app $A/NugIRC $N/nugirc.c
  CFLAGS=-I/tmp app $A/NugMUD $N/nugmud.c
  CFLAGS=-I/tmp app $A/Scribble $N/scribble.c
  # (NugEdit: the desktop'"'"'s own, as on the hard disk)
  for g in Bricks:bricks Bubbles:bubbles Facets:facets Landmine:landmine; do
    CFLAGS=-I/tmp app "$A/${g%%:*}" $N/${g#*:}.c
  done
  app $A/Doubles $N/doubles.c $N/rowblit.S
  CFLAGS=-I/tmp app $A/Solitaire $N/solitaire.c $N/rowblit.S
  app $A/LisaQuest $N/lisaquest.c
  CFLAGS=-I/tmp app "$A/Legend of Moof" $N/moof.c $N/moofblit.S
  if [ -f /floppy/build/gbcity_art.h ]; then	# (its bought art: never in the repository)
    CFLAGS="-I/tmp -I/floppy/build" app "$A/Great Borrow Car 6" $N/gbcity.c $N/gbcview.S
  fi
  app "$A/Chuck-a Puck" $N/chuckapuck.c $N/puckspan.S
  CFLAGS=-I/tmp app "$A/Time Guy 3D" $N/raycast.c $N/rayfill.S
  CFLAGS=-I/tmp app "$A/Super Action Guy" $N/actionguy.c $N/agcopy.S
  # (FrogSurf: the Plus'"'"'s, its Nano-X calls through the SDK -- glibc'"'"'s stdio,
  # not nugstdio)
  CFLAGS="-I$N/nx -I/desktop/frogsurf -I/desktop -I/tmp -DNUGNX_OFFSCREEN" app "$A/FrogSurf NeXT" \
    /desktop/frogsurf/nxfrogsurf.c /desktop/frogsurf/fsp.c /desktop/frogsurf/url.c \
    /desktop/frogsurf/doc.c /desktop/fmclient.c $N/nugnx.c
  CFLAGS="-I/tmp -O2 -DGB_JIT" app "$A/GB Emu" $N/nuggb.c $N/gbcore.c $N/gbjit.c $N/gbjit_s.S $N/gbdraw.S
  # (its ROMs: gbemu/, or GBROMS -- the user'"'"'s, in the image, never the
  # repository; a game'"'"'s save beside it, in memory till a disk driver)
  mkdir -p $R/Games/ROMs && cp /gbroms/*.gb /gbroms/*.gbc $R/Games/ROMs/ 2>/dev/null || true
  ls $R/Games/ROMs | tr "\n" " "; echo
  ls $A | tr "\n" " "; echo
  # the initramfs: that folder as a cpio archive (cpio itself: the kernel'"'"'s
  # list format splits names at spaces -- "Legend of Moof" was lost), then
  # the device nodes (gen_init_cpio, the kernel'"'"'s, from the list: no root
  # here to mknod), one archive after the other
  (cd $R && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet) > $W/root.cpio
  gcc -o /tmp/gen_init_cpio /src/linux/usr/gen_init_cpio.c
  /tmp/gen_init_cpio /next/init/initramfs.list > $W/dev.cpio
  cat $W/root.cpio $W/dev.cpio > $W/initramfs.cpio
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
