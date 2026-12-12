#!/bin/bash
# Runs in the macplus-build container: builds boot.bin and stage2.bin, and
# from each kernel + ROMfs image given (NAME=FILE, made by mkimage.sh) a
# compressed stream build/stream-NAME.bin for mkfloppy.py: the kernel's
# gzip stream, the ROMfs's, then their total size (4 bytes, big endian).
# The kernel is the same in every image, so it's compressed once and every
# stream starts with the same bytes (what lets them share a disk 1).
set -e
cd /floppy
P=m68k-macplus-uclinux-uclibc-
K=/src/linux
KO=/home/build/work/kbuild${NET:+-net}
B=/floppy/build
mkdir -p /tmp/fl $B
# (the streams made before, but the small system's when it isn't being made:
# the set build's hd step makes the 2 MB disk from the shell build's)
for f in $B/stream-*.bin; do
  [ "$f" = $B/stream-small.bin ] && [ -z "${KERNEL:-}" ] && continue
  rm -f "$f"
done

${P}gcc -m68000 -c -o /tmp/fl/boot.o boot.S
${P}ld -Ttext=0 --oformat binary -o boot.bin /tmp/fl/boot.o
echo "boot.bin: $(stat -c %s boot.bin) bytes (max $((1024 - 0x8A)))"
# (and the small system's -- the shell's, that fits 2 MB: its stage 2 below
# 2 MB's top, at least 2 MB asked for -- S2_SMALL, layout.h)
${P}gcc -m68000 -DS2_SMALL -c -o /tmp/fl/boot-small.o boot.S
${P}ld -Ttext=0 --oformat binary -o $B/boot-small.bin /tmp/fl/boot-small.o
# scsidrvr.bin: the SCSI disk image's Mac OS driver (mkhda.py)
${P}gcc -m68000 -c -o /tmp/fl/scsidrvr.o scsidrvr.S
${P}ld -Ttext=0 --oformat binary -o $B/scsidrvr.bin /tmp/fl/scsidrvr.o

# stage2.bin at 0x3C0000; stage2-small.bin (S2_SMALL) at 0x1C0000
for v in "" -small; do
  at=0x3C0000; D=; [ -n "$v" ] && at=0x1C0000 D=-DS2_SMALL
  ${P}gcc -m68000 -mno-sep-data -std=gnu11 -Os -ffreestanding -fno-builtin -nostdlib -fno-pic \
    -mstrict-align -fno-store-merging -fno-asynchronous-unwind-tables $D \
    -D__KERNEL__ -I$K/include -I$K/arch/m68k/include -I$KO/include -I$KO/arch/m68k/include/generated \
    -I$K/include/uapi -I$K/arch/m68k/include/uapi -I$KO/arch/m68k/include/generated/uapi \
    -include $K/include/linux/compiler-version.h -include $K/include/linux/kconfig.h \
    -c -o /tmp/fl/stage2$v.o stage2.c
  sed "s/0x3C0000/$at/g" stage2.ld > /tmp/fl/stage2$v.ld
  ${P}ld -T /tmp/fl/stage2$v.ld -o /tmp/fl/stage2$v.elf /tmp/fl/stage2$v.o $(${P}gcc -print-libgcc-file-name)
  ${P}objcopy -O binary /tmp/fl/stage2$v.elf $B/stage2$v.bin
  s2=$(stat -c %s $B/stage2$v.bin)
  end=$(${P}nm /tmp/fl/stage2$v.elf | awk '/ _end$/{print $1}')
  echo "stage2$v: $s2 bytes, ends at 0x$end (limit $(printf 0x%X $((at + 0x4000))))"
  [ $((0x$end)) -le $((at + 0x4000)) ] || { echo "stage 2 too big"; exit 1; }
done

# (KERNEL=NAME=FILE: also a kernel alone, its own -- the 2 MB system's, a
# SMALL=1 build's vmlinux image without a ROMfs -- to build/stream-NAME.bin)
# zopfli writes standard gzip, just smaller than gzip -9
gz() { zopfli --gzip -i${ZOPFLI_ITER:-15} -c "$1"; }
be32() { printf "$(printf '\\%03o' $(($1 >> 24 & 255)) $(($1 >> 16 & 255)) $(($1 >> 8 & 255)) $(($1 & 255)))"; }
klen=$(( 0x$(${P}nm $KO/vmlinux | awk '/ __bss_start$/{print $1}') - 0x1000 ))
first=
for spec in "$@"; do
  name=${spec%%=*}; img=${spec#*=}
  head -c $klen $img > /tmp/fl/kernel.bin
  if [ -z "$first" ]; then
    first=$img
    cp /tmp/fl/kernel.bin /tmp/fl/kernel.first
    gz /tmp/fl/kernel.bin > /tmp/fl/kernel.gz
  else
    cmp -s /tmp/fl/kernel.bin /tmp/fl/kernel.first || { echo "$img: not the same kernel as $first"; exit 1; }
  fi
  tail -c +$((klen + 1)) $img > /tmp/fl/romfs.bin
  gz /tmp/fl/romfs.bin > /tmp/fl/romfs.gz
  { cat /tmp/fl/kernel.gz /tmp/fl/romfs.gz
    be32 $(stat -c %s $img); } > $B/stream-$name.bin
  echo "image $name: kernel $klen -> $(stat -c %s /tmp/fl/kernel.gz), romfs $(stat -c %s /tmp/fl/romfs.bin) -> $(stat -c %s /tmp/fl/romfs.gz) bytes"
done
if [ -n "$KERNEL" ]; then
  name=${KERNEL%%=*}; img=${KERNEL#*=}
  gz $img > /tmp/fl/k.gz
  { cat /tmp/fl/k.gz; be32 $(stat -c %s $img); } > $B/stream-$name.bin
  echo "image $name: kernel alone $(stat -c %s $img) -> $(stat -c %s /tmp/fl/k.gz) bytes"
fi
