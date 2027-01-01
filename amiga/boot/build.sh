#!/bin/bash
# Runs in the macplus-build container: boot.bin and stage2.bin, and the
# kernel's and the root's gzip streams, for mkadf.py (amiga/build/).
#   build.sh VMLINUX ROOTDIR
set -e
K=/src/linux KO=$(dirname "$1") B=/amiga/build P=m68k-macplus-uclinux-uclibc- T=/tmp/am
mkdir -p $T $B
cd /amiga/boot
${P}gcc -m68000 -c -o $T/boot.o boot.S
${P}ld -Ttext=0 --oformat binary -o $B/boot.bin $T/boot.o
${P}gcc -m68000 -c -o $T/amiget.o amiget.S
${P}objdump -r $T/amiget.o | grep R_68K && { echo 'amiget.S: a relocation'; exit 1; }
${P}ld -Ttext=0 --oformat binary -o $B/amiget.bin $T/amiget.o
${P}gcc -m68000 -mno-sep-data -std=gnu11 -O2 -ffreestanding -fno-builtin -nostdlib -fno-pic \
  -mstrict-align -fno-store-merging -fno-asynchronous-unwind-tables -fms-extensions \
  -D__KERNEL__ -I$K/include -I$K/arch/m68k/include -I$KO/include -I$KO/arch/m68k/include/generated \
  -I$K/include/uapi -I$K/arch/m68k/include/uapi -I$KO/arch/m68k/include/generated/uapi \
  -include $K/include/linux/compiler-version.h -include $K/include/linux/kconfig.h \
  -c -o $T/stage2.o stage2.c
${P}gcc -m68000 -D__KERNEL__ -D__ASSEMBLY__ -I$K/arch/m68k/include -c -o $T/gate.o gate.S
${P}ld -T stage2.ld -o $T/stage2.elf $T/stage2.o $T/gate.o $(${P}gcc -print-libgcc-file-name) 2>&1 | grep -v RWX || true
${P}objcopy -O binary $T/stage2.elf $B/stage2.bin
end=$(${P}nm $T/stage2.elf | awk '/ _end$/{print $1}')
size=$(stat -c %s $B/stage2.bin)
cp $T/stage2.elf $B/; echo "stage2: $size bytes, ends at 0x$end"
[ $size -le $((0x6000)) ] && [ $((0x$end)) -le $((0x58000)) ] || { echo "stage 2 too big"; exit 1; }
bss=0x$(${P}nm "$1" | awk '/ __bss_start$/{print $1}')
mem=0x$(${P}nm "$1" | awk '/ _end$/{print $1}')
${P}objcopy -O binary --pad-to=$bss "$1" $B/kernel.bin
echo $((mem - 0x220000)) > $B/kernel.mem
genromfs -f $B/root.romfs -d "$2" -V amiga
gz() {	# (kept while what it's of is the same: zopfli's slow)
  local s; s=$(sha1sum < "$1"; echo "$ZOPFLI_ITER")
  [ "$(cat "$2.sum" 2>/dev/null)" = "$s" ] && return
  if [ -n "$FAST" ]; then gzip -9c "$1" > "$2"; else zopfli --gzip -i${ZOPFLI_ITER:-15} -c "$1" > "$2"; fi
  echo "$s" > "$2.sum"
}
gz $B/kernel.bin $B/kernel.gz
gz $B/root.romfs $B/root.gz
echo "kernel $(stat -c %s $B/kernel.bin) -> $(stat -c %s $B/kernel.gz), $((mem - 0x220000)) in RAM; root $(stat -c %s $B/root.romfs) -> $(stat -c %s $B/root.gz)"
[ $(stat -c %s $B/root.romfs) -le $((0x80000)) ] || echo "WARNING: the root's over the trapdoor's 512 KB"
