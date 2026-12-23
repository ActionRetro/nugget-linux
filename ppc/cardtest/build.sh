#!/bin/bash
# build.sh: the card test (cardtest.c) -> /out/cardtest.bin, in macplus-ppc
# (make-mac030.sh runs it: stage 2 carries the bytes, ppcblob.S)
set -e
C=powerpc-linux-gnu-
cd /cardtest
${C}gcc -mcpu=601 -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static -fno-pic -mno-sdata \
  -msoft-float -ffixed-r30 -ffixed-r31 -fno-asynchronous-unwind-tables -I/boot ${CTFLAGS} \
  -Wall -Wno-unused-function -T ct.ld -Wl,--build-id=none -o /tmp/cardtest.elf cardtest.c
${C}objcopy -O binary /tmp/cardtest.elf /out/cardtest.bin
# (nothing the 601 lacks: no mftb, no lwsync)
${C}objdump -d /tmp/cardtest.elf | grep -wE "mftb|lwsync|tlbsync|dcba" && { echo "cardtest: not 601 code"; exit 1; }
echo "cardtest: $(stat -c %s /out/cardtest.bin) bytes, bss to 0x$(${C}nm /tmp/cardtest.elf | awk '$3=="_end"{print $1}')"
