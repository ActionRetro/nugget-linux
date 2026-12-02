#!/bin/bash
# Build the hard disk loader with the Nugget Linux toolchain, where the floppy
# loader is built (installer/build.sh runs this, in the macplus-build
# container or natively):
#   loader/build.sh OUTDIR
# K: the kernel source tree, W: the work volume with a kernel build tree
# (for its headers), F: floppy/ (for the 4 MB message); the container's paths
# by default. Writes OUTDIR/loader.bin, the data fork of "NuggetLoader" (512
# bytes the ROM skips, sysentry.S, stage 2 padded to 16 KB), and
# OUTDIR/chooser.bin, the boot block code.
set -e
cd "$(dirname "$0")"
O=$(realpath -m "${1:?OUTDIR}")
P=m68k-macplus-uclinux-uclibc-
K=${K:-/src/linux}
F=${F:-/floppy}
W=${W:-/home/build/work}
KO=$(ls -d $W/kbuild-net $W/kbuild 2>/dev/null | head -1)
[ -n "$KO" ] || { echo "no kernel build tree in $W: build the floppies first"; exit 1; }
L=${TMPDIR:-/var/tmp}/hdloader
mkdir -p $L $O

${P}gcc -m68000 -I$F -c -o $L/sysentry.o sysentry.S
${P}ld -Ttext=0 --oformat binary -o $L/sysentry.bin $L/sysentry.o
${P}gcc -m68000 -c -o $L/chooser.o chooser.S
${P}ld -Ttext=0 --oformat binary -o $O/chooser.bin $L/chooser.o

${P}gcc -m68000 -mno-sep-data -std=gnu11 -Os -ffreestanding -fno-builtin -nostdlib -fno-pic \
  -mstrict-align -fno-store-merging -fno-asynchronous-unwind-tables \
  -D__KERNEL__ -I$K/include -I$K/arch/m68k/include -I$KO/include -I$KO/arch/m68k/include/generated \
  -I$K/include/uapi -I$K/arch/m68k/include/uapi -I$KO/arch/m68k/include/generated/uapi \
  -include $K/include/linux/compiler-version.h -include $K/include/linux/kconfig.h \
  -c -o $L/stage2.o stage2.c
${P}ld -T stage2.ld -o $L/stage2.elf $L/stage2.o $(${P}gcc -print-libgcc-file-name) 2>&1 | grep -v "RWX permissions" || true
${P}objcopy -O binary $L/stage2.elf $L/stage2.bin
end=$(${P}nm $L/stage2.elf | awk '/ _end$/{print $1}')
[ $((0x$end)) -le $((0x3C4000)) ] || { echo "stage 2 too big (ends at 0x$end)"; exit 1; }

python3 -I - $L/sysentry.bin $L/stage2.bin $O/loader.bin <<'PY'
import sys
entry, stage2, out = (open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read(), sys.argv[3])
assert stage2.startswith(b'MacPlusLinuxBoot') and len(stage2) <= 0x4000
head = b'Nugget Linux hard disk loader (stage 2 follows sysentry.S)'.ljust(512, b'\0')
open(out, 'wb').write(head + entry.ljust((len(entry) + 3) & ~3, b'\0') + stage2.ljust(0x4000, b'\0'))
PY
echo "loader.bin: $(stat -c %s $O/loader.bin) bytes (stage 2 ends at 0x$end), chooser.bin: $(stat -c %s $O/chooser.bin) bytes"
