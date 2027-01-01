#!/bin/bash
# Runs in the macplus-build container: the A500's kernel, in its own tree
#   SERCON=1   its messages on the serial port too, a shell there at once
#   CHECK=1    just compile it, with Debian's gcc, in another tree
set -e
CROSS=m68k-macplus-uclinux-uclibc- O=/home/build/work/kbuild-amiga
[ -n "$CHECK" ] && CROSS=m68k-linux-gnu- O=/home/build/work/kbuild-amiga-check
cd /src/linux && mkdir -p $O
D=arch/m68k/configs/a500_defconfig
want=$(md5sum < $D; echo "$SERCON$CROSS")
if [ "$(cat $O/.stamp 2>/dev/null)" != "$want" ]; then
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS a500_defconfig >/dev/null
  scripts/config --file $O/.config $([ -n "$SERCON" ] && echo --enable || echo --disable) A500_SERIAL_EARLY
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS olddefconfig >/dev/null
  echo "$want" > $O/.stamp
fi
make O=$O ARCH=m68k CROSS_COMPILE=$CROSS -j$(nproc) vmlinux "$@"
${CROSS}size $O/vmlinux
