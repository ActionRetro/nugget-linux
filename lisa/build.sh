#!/bin/bash
# Runs in the macplus-build container (lisa/ at /lisa): builds the boot
# block, stage 2 and the test kernel's stream into /lisa/build. The kernel
# headers stage 2's zlib needs come from the Plus kernel's build tree.
set -e
cd /lisa
P=m68k-macplus-uclinux-uclibc-
K=/src/linux
KO=/home/build/work/kbuild
B=/lisa/build
mkdir -p $B /tmp/li

${P}gcc -m68000 -c -o /tmp/li/boot.o boot.S
${P}ld -Ttext=0x20000 --oformat binary -o $B/boot.bin /tmp/li/boot.o
echo "boot.bin: $(stat -c %s $B/boot.bin) bytes (max 512)"

CF="-m68000 -mno-sep-data -std=gnu11 -Os -ffreestanding -fno-builtin -nostdlib -fno-pic \
  -mstrict-align -fno-store-merging -fno-asynchronous-unwind-tables"
${P}gcc -m68000 -c -o /tmp/li/pfboot.o pfboot.S
${P}ld -Ttext=0x20000 --oformat binary -o $B/pfboot.bin /tmp/li/pfboot.o
echo "pfboot.bin: $(stat -c %s $B/pfboot.bin) bytes (max 512)"
[ $(stat -c %s $B/pfboot.bin) -le 512 ] || { echo "the ProFile boot block is too big"; exit 1; }
for t in hang screen; do
  ${P}gcc -m68000 $([ $t = screen ] && echo -DSCREEN_TEST) -c -o /tmp/li/pftest.o pftest.S
  ${P}ld -Ttext=0x20000 --oformat binary -o $B/pftest-$t.bin /tmp/li/pftest.o
done

${P}gcc $CF \
  -D__KERNEL__ -I$K/include -I$K/arch/m68k/include -I$KO/include -I$KO/arch/m68k/include/generated \
  -I$K/include/uapi -I$K/arch/m68k/include/uapi -I$KO/arch/m68k/include/generated/uapi \
  -include $K/include/linux/compiler-version.h -include $K/include/linux/kconfig.h \
  -c -o /tmp/li/stage2.o stage2.c
${P}ld -T stage2.ld -o /tmp/li/stage2.elf /tmp/li/stage2.o $(${P}gcc -print-libgcc-file-name)
${P}objcopy -O binary /tmp/li/stage2.elf $B/stage2.bin
end=$(${P}nm /tmp/li/stage2.elf | awk '/ _end$/{print $1}')
echo "stage2: $(stat -c %s $B/stage2.bin) bytes, ends at 0x$end (limit 0x1E4000)"
[ $((0x$end)) -le $((0x1E4000)) ] || { echo "stage 2 too big"; exit 1; }

# the memory test, in stage 2's place (nugget-memtest.image)
${P}gcc $CF \
  -D__KERNEL__ -I$K/include -I$K/arch/m68k/include -I$KO/include -I$KO/arch/m68k/include/generated \
  -I$K/include/uapi -I$K/arch/m68k/include/uapi -I$KO/arch/m68k/include/generated/uapi \
  -include $K/include/linux/compiler-version.h -include $K/include/linux/kconfig.h \
  -c -o /tmp/li/memtest.o memtest.c
${P}ld -T stage2.ld -o /tmp/li/memtest.elf /tmp/li/memtest.o $(${P}gcc -print-libgcc-file-name)
${P}objcopy -O binary /tmp/li/memtest.elf $B/memtest.bin
end=$(${P}nm /tmp/li/memtest.elf | awk '/ _end$/{print $1}')
[ $((0x$end)) -le $((0x1E4000)) ] || { echo "the memory test is too big"; exit 1; }

# the CPU test for emulators, in stage 2's place (nugget-cputest.image)
${P}gcc $CF -c -o /tmp/li/cputest.o cputest.c
${P}gcc -m68000 -DASMTEST -c -o /tmp/li/cputest-lib.o $K/arch/m68k/lib/lib68000.S
${P}objcopy --redefine-sym test__muldi3=__muldi3 --redefine-sym test__lshrdi3=__lshrdi3 \
  --redefine-sym test__ashrdi3=__ashrdi3 --redefine-sym test__ashldi3=__ashldi3 \
  --redefine-sym testmemcpy=memcpy --redefine-sym testmemset=memset /tmp/li/cputest-lib.o
${P}ld -T stage2.ld -o /tmp/li/cputest.elf /tmp/li/cputest.o /tmp/li/cputest-lib.o $(${P}gcc -print-libgcc-file-name)
# (libgcc's 64-bit divides and multiply call through a GOT nothing fills in;
# its 32-bit ones are leaves)
! ${P}nm /tmp/li/cputest.elf | grep -qE " (__udivdi3|__divdi3|__umoddi3)$" || \
  { echo "the CPU test links libgcc's 64-bit routines"; exit 1; }
${P}objcopy -O binary /tmp/li/cputest.elf $B/cputest.bin
end=$(${P}nm /tmp/li/cputest.elf | awk '/ _end$/{print $1}')
[ $((0x$end)) -le $((0x1E4000)) ] || { echo "the CPU test is too big"; exit 1; }

# the test kernel: 200 KB of random bytes (incompressible: they spread
# over most of the disk) and their sum
head -c 204800 /dev/urandom > $B/testdata.bin
python3 -c "
import struct
d = open('$B/testdata.bin', 'rb').read()
s = 0
for i in range(0, len(d), 4):
    s = (s + struct.unpack('>I', d[i:i + 4])[0]) & 0xffffffff
    s = (s << 1 | s >> 31) & 0xffffffff
open('$B/testsum.bin', 'wb').write(struct.pack('>I', s))"
${P}gcc -m68000 -c -o /tmp/li/testkern.o testkern.S
${P}ld -Ttext=0x1000 --oformat binary -o $B/testkern.bin /tmp/li/testkern.o
size=$(stat -c %s $B/testkern.bin)
{ gzip -9 -n -c $B/testkern.bin
  printf "$(printf '\\%03o' $((size >> 24 & 255)) $((size >> 16 & 255)) $((size >> 8 & 255)) $((size & 255)))"
} > $B/stream-test.bin
echo "test kernel: $size bytes -> $(stat -c %s $B/stream-test.bin)"

# The Linux image (mkimage.sh's build/image.bin: kernel, then its ROMfs at
# __bss_start) as the floppy wants it: the kernel's gzip stream, the
# ROMfs's, then their total size
if [ -f $B/image.bin ]; then
  KL=/home/build/work/kbuild-lisa
  klen=$(( 0x$(${P}nm $KL/vmlinux | awk '/ __bss_start$/{print $1}') - 0x1000 ))
  head -c $klen $B/image.bin > /tmp/li/kernel.bin
  tail -c +$((klen + 1)) $B/image.bin > /tmp/li/romfs.bin
  gz() { zopfli --gzip -i${ZOPFLI_ITER:-15} -c "$1"; }
  size=$(stat -c %s $B/image.bin)
  { gz /tmp/li/kernel.bin; gz /tmp/li/romfs.bin
    printf "$(printf '\\%03o' $((size >> 24 & 255)) $((size >> 16 & 255)) $((size >> 8 & 255)) $((size & 255)))"
  } > $B/stream-linux.bin
  echo "linux: kernel $klen + romfs $(stat -c %s /tmp/li/romfs.bin) -> $(stat -c %s $B/stream-linux.bin) bytes"
fi
