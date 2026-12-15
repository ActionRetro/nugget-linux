#!/bin/bash
# make-mactv.sh: Nugget Linux for the Macintosh TV -> mactv/out/HD00_512.hda,
# a SCSI disk image for the BlueSCSI (the ROM boots it as the Plus's):
#   - BusyBox, static, for the 68030 (its own tree, made once; BB=1: again)
#   - the root (mactv/rootfs, BusyBox's links), the initramfs
#   - the kernel: src/linux, arch/m68k/configs/mactv_defconfig (mainline's
#     Mac support: an MMU kernel), Debian's m68k-linux-gnu-
#   - the boot blocks (boot/bb.S) and stage 2 (boot/start.S, stage2.c)
#   - the volume (mkdisk.py), then the disk (floppy/mkhda.py: the partition
#     map and the Plus's SCSI driver, floppy/build/scsidrvr.bin)
set -e
cd "$(dirname "$0")"
M=$PWD
mkdir -p out
docker run --rm -e BB=${BB:-} -v macplus-work:/home/build/work -v "$M/../src":/src -v "$M":/mactv \
  -v "$M/../userland":/userland macplus-build bash -c '
  set -e
  C=m68k-linux-gnu-
  W=/home/build/work/mactv
  mkdir -p $W
  BV=1.36.1
  B=/home/build/work/busybox-mactv/busybox-$BV
  if [ ! -f $B/busybox ] || [ -n "$BB" ]; then
    rm -rf /home/build/work/busybox-mactv && mkdir -p /home/build/work/busybox-mactv
    cd /home/build/work/busybox-mactv
    wget -q https://busybox.net/downloads/busybox-$BV.tar.bz2 && tar xf busybox-$BV.tar.bz2
    cd $B
    patch -s -p1 < /userland/busybox-ls.patch
    patch -s -p1 < /userland/busybox-mount-nonfs.patch
    # (the Plus'"'"'s applets: its base config, and ours over it)
    /src/linux/scripts/kconfig/merge_config.sh -m -Q -O . /userland/busybox-nommu-base.config \
      /mactv/busybox.frag >/dev/null
    yes "" | make ARCH=m68k CROSS_COMPILE=$C oldconfig >/dev/null
    make ARCH=m68k CROSS_COMPILE=$C -j$(nproc) busybox 2>&1 | grep -E "error|Error" || true
    [ -f busybox ]
  fi
  # the root
  R=$W/rootfs
  rm -rf $R && mkdir -p $R/bin $R/sbin $R/usr/bin $R/usr/sbin
  cp -a /mactv/rootfs/. $R/
  cp $B/busybox $R/bin/busybox
  ${C}strip $R/bin/busybox
  (cd $B && make ARCH=m68k CROSS_COMPILE=$C busybox.links >/dev/null 2>&1)
  while read -r p; do
    case "$p" in ""|/bin/busybox) continue;; esac
    mkdir -p "$R${p%/*}"; ln -sf /bin/busybox "$R$p"
  done < $B/busybox.links
  ln -sf /bin/busybox $R/init
  (cd $R && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet) > $W/root.cpio
  gcc -o /tmp/gen_init_cpio /src/linux/usr/gen_init_cpio.c
  /tmp/gen_init_cpio /mactv/init/initramfs.list > $W/dev.cpio
  cat $W/root.cpio $W/dev.cpio > $W/initramfs.cpio
  # the kernel
  O=/home/build/work/kbuild-mactv
  mkdir -p $O
  cd /src/linux
  if [ ! -f $O/.config ] || [ arch/m68k/configs/mactv_defconfig -nt $O/.config ]; then
    make O=$O ARCH=m68k CROSS_COMPILE=$C mactv_defconfig >/dev/null
  fi
  make O=$O ARCH=m68k CROSS_COMPILE=$C -j$(nproc) vmlinux > $W/kbuild.log 2>&1 || { tail -30 $W/kbuild.log; exit 1; }
  grep -E "warning:" $W/kbuild.log || true
  ${C}objcopy -O binary $O/vmlinux /mactv/out/vmlinux.bin
  (${C}nm $O/vmlinux | awk "\$3==\"_stext\"{print \"0x\"\$1}"; ${C}nm $O/vmlinux | awk "\$3==\"_end\"{print \"0x\"\$1}") > /mactv/out/kaddr
  cp $O/System.map /mactv/out/System.map
  # the boot blocks and stage 2
  cd /mactv/boot
  python3 - <<PY
import re
s = open("/src/linux/lib/fonts/font_8x16.c").read()
s = re.sub(r"/\*.*?\*/", "", s[s.index("fontdata_8x16"):], flags=re.S)	# (each glyph'"'"'s comment names it in hex)
b = re.findall(r"0x([0-9a-fA-F]{2})", s)
assert len(b) >= 4096, len(b)
with open("font8x16.h", "w") as f:
    f.write("/* the kernel'"'"'s font_8x16.c: 256 glyphs, 16 rows (make-mactv.sh) */\n")
    f.write("static const unsigned char font8x16[4096] = {\n")
    for i in range(0, 4096, 16):
        f.write("\t" + ", ".join("0x" + x for x in b[i:i + 16]) + ",\n")
    f.write("};\n")
PY
  ${C}gcc -m68030 -c -o /tmp/bb.o bb.S
  ${C}ld -Ttext=0 --oformat binary -o /mactv/out/bb.bin /tmp/bb.o
  ${C}gcc -m68030 -msoft-float -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static \
    -fno-pic -fno-reorder-functions -fno-asynchronous-unwind-tables -Wl,-N -Wl,--build-id=none -Wl,-Ttext=0x3C0000 \
    -Wl,-e,_start -o /tmp/stage2.elf start.S stage2.c -lgcc
  ${C}objcopy -O binary -R ".note*" -R .comment /tmp/stage2.elf /mactv/out/stage2.bin
  E=$(${C}nm /tmp/stage2.elf | awk "\$3==\"_end\"{print \$1}")
  echo "stage 2: $(stat -c %s /mactv/out/stage2.bin) bytes, its bss to 0x$E"
  [ $((0x$E)) -lt $((0x3E0000)) ] || { echo "stage 2 is too big"; exit 1; }
  ls -l /mactv/out/vmlinux.bin $W/initramfs.cpio | awk "{print \$5, \$9}"
'
ST=$(sed -n 1p out/kaddr) EN=$(sed -n 2p out/kaddr)
PY=${PY:-$M/../.venv/bin/python}
$PY -I mkdisk.py out/nugget-mactv.dsk --boot out/bb.bin --stage2 out/stage2.bin \
  --kernel out/vmlinux.bin --stext $ST --end $EN
$PY -I ../floppy/mkhda.py out/nugget-mactv.dsk ../floppy/build/scsidrvr.bin out/HD00_512.hda
