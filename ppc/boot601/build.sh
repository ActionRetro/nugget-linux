#!/bin/bash
# build.sh: the PowerPC boot's native half (boot.c) -> /out/boot601.bin, in
# macplus-ppc (make-mac030.sh runs it: stage 2 carries the bytes, start.S)
set -e
C=powerpc-linux-gnu-
cd /boot601
${C}gcc -mcpu=601 -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static -fno-pic -mno-sdata \
  -msoft-float -fno-asynchronous-unwind-tables -I/boot -I/userland \
  -Wall -Wno-unused-function -T pb.ld -Wl,--build-id=none -o /tmp/boot601.elf boot.c -lgcc
${C}objcopy -O binary /tmp/boot601.elf /out/boot601.bin
${C}objdump -d /tmp/boot601.elf | grep -wE "mftb|lwsync|tlbsync|dcba" && { echo "boot601: not 601 code"; exit 1; }
end=$(${C}nm /tmp/boot601.elf | awk '$3=="_end"{print $1}')
[ $((0x$end)) -le $((0x3F0000)) ] || { echo "boot601: past 0x3F0000 (bank 0's end, less the room)"; exit 1; }
[ $(stat -c %s /out/boot601.bin) -le 65536 ] || { echo "boot601: past 64 KB"; exit 1; }
echo "boot601: $(stat -c %s /out/boot601.bin) bytes, bss to 0x$end"
