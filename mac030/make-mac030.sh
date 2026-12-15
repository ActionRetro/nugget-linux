#!/bin/bash
# (NOFPU=1: stage 2 tells Linux there's no FPU, whatever the Mac has --
# for MAME's SE/30, whose 68882 breaks Linux's FPU state)
# make-mac030.sh: Nugget Linux for the 68030 Macs (the SE/30, the Macintosh
# TV: one image) -> mac030/out/HD00_512.hda,
# a SCSI disk image for the BlueSCSI (the ROM boots it as the Plus's):
#   - BusyBox, static, for the 68030 (its own tree, made once; BB=1: again)
#   - the root (mac030/rootfs, BusyBox's links), the initramfs
#   - the kernel: src/linux, arch/m68k/configs/mac030_defconfig (mainline's
#     Mac support: an MMU kernel), Debian's m68k-linux-gnu-
#   - the boot blocks (boot/bb.S) and stage 2 (boot/start.S, stage2.c)
#   - the volume (mkdisk.py), then the disk (floppy/mkhda.py: the partition
#     map and the Plus's SCSI driver, floppy/build/scsidrvr.bin)
set -e
cd "$(dirname "$0")"
M=$PWD
mkdir -p out
docker run --rm -e BB=${BB:-} -e NOFPU=${NOFPU:-} -v macplus-work:/home/build/work -v "$M/../src":/src -v "$M":/mac030 \
  -v "$M/../userland":/userland -v "$M/../desktop":/desktop macplus-build bash -c '
  set -e
  C=m68k-linux-gnu-
  W=/home/build/work/mac030
  mkdir -p $W
  BV=1.36.1
  B=/home/build/work/busybox-mac030/busybox-$BV
  if [ ! -f $B/busybox ] || [ -n "$BB" ]; then
    rm -rf /home/build/work/busybox-mac030 && mkdir -p /home/build/work/busybox-mac030
    cd /home/build/work/busybox-mac030
    wget -q https://busybox.net/downloads/busybox-$BV.tar.bz2 && tar xf busybox-$BV.tar.bz2
    cd $B
    patch -s -p1 < /userland/busybox-ls.patch
    patch -s -p1 < /userland/busybox-mount-nonfs.patch
    # (the Plus'"'"'s applets: its base config, and ours over it)
    /src/linux/scripts/kconfig/merge_config.sh -m -Q -O . /userland/busybox-nommu-base.config \
      /mac030/busybox.frag >/dev/null
    yes "" | make ARCH=m68k CROSS_COMPILE=$C oldconfig >/dev/null
    make ARCH=m68k CROSS_COMPILE=$C -j$(nproc) busybox 2>&1 | grep -E "error|Error" || true
    [ -f busybox ]
  fi
  # the root
  R=$W/rootfs
  rm -rf $R && mkdir -p $R/bin $R/sbin $R/usr/bin $R/usr/sbin
  cp -a /mac030/rootfs/. $R/
  cp $B/busybox $R/bin/busybox
  ${C}strip $R/bin/busybox
  (cd $B && make ARCH=m68k CROSS_COMPILE=$C busybox.links >/dev/null 2>&1)
  while read -r p; do
    case "$p" in ""|/bin/busybox) continue;; esac
    mkdir -p "$R${p%/*}"; ln -sf /bin/busybox "$R$p"
  done < $B/busybox.links
  ln -sf /bin/busybox $R/init
  # NugDesk (userland/nugdesk.c, -DSE30): the Plus'"'"'s hard disk'"'"'s desktop,
  # on its 512 x 342 screen as it is -- static, glibc, for the 68030
  /userland/nugdesk-fonts.sh /tmp >/dev/null
  mkdir -p /tmp/nxinc/asm && cp /src/linux/arch/m68k/include/asm/macplus_cursor.h /tmp/nxinc/asm/
  ${C}gcc -static -Os -m68030 -DMACPLUS -DSE30 -I/tmp/nxinc -I/tmp -I/desktop \
    -o $R/bin/nugdesk /userland/nugdesk.c /userland/draw68000.S 2>&1 | grep -E "error|warning: impl" || true
  [ -f $R/bin/nugdesk ]
  cp $R/bin/nugdesk /mac030/out/nugdesk.elf	# (its symbols: for debugging)
  ${C}strip $R/bin/nugdesk
  ln -sf nugdesk $R/bin/desktop
  mkdir -p $R/apps && for a in Eyes NugMon NugTerm; do ln -sf /bin/nugdesk "$R/apps/$a"; done
  (cd $R && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet) > $W/root.cpio
  gcc -o /tmp/gen_init_cpio /src/linux/usr/gen_init_cpio.c
  /tmp/gen_init_cpio /mac030/init/initramfs.list > $W/dev.cpio
  cat $W/root.cpio $W/dev.cpio > $W/initramfs.cpio
  # the kernel
  O=/home/build/work/kbuild-mac030
  mkdir -p $O
  cd /src/linux
  if [ ! -f $O/.config ] || [ arch/m68k/configs/mac030_defconfig -nt $O/.config ]; then
    make O=$O ARCH=m68k CROSS_COMPILE=$C mac030_defconfig >/dev/null
  fi
  make O=$O ARCH=m68k CROSS_COMPILE=$C -j$(nproc) vmlinux > $W/kbuild.log 2>&1 || { tail -30 $W/kbuild.log; exit 1; }
  grep -E "warning:" $W/kbuild.log || true
  ${C}objcopy -O binary $O/vmlinux /mac030/out/vmlinux.bin
  (${C}nm $O/vmlinux | awk "\$3==\"_stext\"{print \"0x\"\$1}"; ${C}nm $O/vmlinux | awk "\$3==\"_end\"{print \"0x\"\$1}") > /mac030/out/kaddr
  cp $O/System.map /mac030/out/System.map
  # the boot blocks and stage 2
  cd /mac030/boot
  python3 - <<PY
import re
s = open("/src/linux/lib/fonts/font_8x16.c").read()
s = re.sub(r"/\*.*?\*/", "", s[s.index("fontdata_8x16"):], flags=re.S)	# (each glyph'"'"'s comment names it in hex)
b = re.findall(r"0x([0-9a-fA-F]{2})", s)
assert len(b) >= 4096, len(b)
with open("font8x16.h", "w") as f:
    f.write("/* the kernel'"'"'s font_8x16.c: 256 glyphs, 16 rows (make-mac030.sh) */\n")
    f.write("static const unsigned char font8x16[4096] = {\n")
    for i in range(0, 4096, 16):
        f.write("\t" + ", ".join("0x" + x for x in b[i:i + 16]) + ",\n")
    f.write("};\n")
PY
  ${C}gcc -m68030 -c -o /tmp/bb.o bb.S
  ${C}ld -Ttext=0 --oformat binary -o /mac030/out/bb.bin /tmp/bb.o
  ${C}gcc -m68030 -msoft-float -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static ${NOFPU:+-DNOFPU} \
    -mpcrel -fno-reorder-functions -fno-asynchronous-unwind-tables -Wl,-N -Wl,--build-id=none -Wl,-Ttext=0 \
    -Wl,-e,_start -o /tmp/stage2.elf start.S stage2.c -lgcc
  ${C}objcopy -O binary -R ".note*" -R .comment /tmp/stage2.elf /mac030/out/stage2.bin
  # (position independent -- bb.S puts it under the ROM'"'"'s stack: linked
  # elsewhere too, the same bytes, or it isn'"'"'t)
  ${C}gcc -m68030 -msoft-float -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static ${NOFPU:+-DNOFPU} \
    -mpcrel -fno-reorder-functions -fno-asynchronous-unwind-tables -Wl,-N -Wl,--build-id=none -Wl,-Ttext=0x123400 \
    -Wl,-e,_start -o /tmp/stage2b.elf start.S stage2.c -lgcc
  ${C}objcopy -O binary -R ".note*" -R .comment /tmp/stage2b.elf /tmp/stage2b.bin
  cmp -s /mac030/out/stage2.bin /tmp/stage2b.bin || { echo "stage 2 is not position independent"; exit 1; }
  E=$(${C}nm /tmp/stage2.elf | awk "\$3==\"_end\"{print \$1}")
  echo "stage 2: $(stat -c %s /mac030/out/stage2.bin) bytes, with its bss 0x$E"
  [ $((0x$E)) -lt $((0x10000)) ] || { echo "stage 2 is too big"; exit 1; }
  ls -l /mac030/out/vmlinux.bin $W/initramfs.cpio | awk "{print \$5, \$9}"
'
ST=$(sed -n 1p out/kaddr) EN=$(sed -n 2p out/kaddr)
PY=${PY:-$M/../.venv/bin/python}
$PY -I mkdisk.py out/nugget-mac030.dsk --boot out/bb.bin --stage2 out/stage2.bin \
  --kernel out/vmlinux.bin --stext $ST --end $EN
$PY -I ../floppy/mkhda.py out/nugget-mac030.dsk ../floppy/build/scsidrvr.bin out/HD00_512.hda
