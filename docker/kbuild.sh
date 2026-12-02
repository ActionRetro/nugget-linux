#!/bin/bash
# Usage (in container): kbuild.sh [make targets...]   CROSS defaults to Debian's m68k-linux-gnu-
set -e
cd /src/linux
CROSS=${CROSS:-m68k-linux-gnu-}
BOARD=${BOARD:-macplus}
case "$BOARD" in
  macplus) V= ;;
  macclassic) V=-macclassic ;;
  *) echo "Unknown board $BOARD" >&2; exit 1 ;;
esac
O=/home/build/work/kbuild$V${NET:+-net}
mkdir -p $O
CONFIGS=macplus_defconfig
[ "$BOARD" != macclassic ] || CONFIGS="macplus_defconfig macclassic.config"
[ -z "$NET" ] || CONFIGS="$CONFIGS macplus_net.config"
regen=; [ -f $O/.config ] || regen=1
for c in $CONFIGS; do [ arch/m68k/configs/$c -nt $O/.config ] && regen=1; done
if [ -n "$regen" ]; then
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS $CONFIGS >/dev/null
fi
# Upgrade Classic networking caches made with the old EN/SC exclusion.
if [ "$BOARD" = macclassic ] && [ -n "$NET" ] &&
   ! grep -q '^CONFIG_MACPLUS_ENSC=y$' "$O/.config"; then
  scripts/config --file "$O/.config" --enable MACPLUS_ENSC
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS olddefconfig >/dev/null
fi
# keep an existing .config in step with defconfig changes that matter
if ! grep -q "^CONFIG_KERNELBASE=0x1000$" $O/.config; then
  scripts/config --file $O/.config --set-val KERNELBASE 0x1000
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS olddefconfig >/dev/null
fi
if [ -n "$MACPLUS_SCC_TC" ]; then
  scripts/config --file $O/.config --set-val MACPLUS_SCC_TC $MACPLUS_SCC_TC
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS olddefconfig >/dev/null
fi
# PROF=1: the sampling profiler (/proc/pcprof), for measuring only
want=$([ -n "$PROF" ] && echo y || echo n)
if ! grep -q "^CONFIG_MACPLUS_PROF=$want" $O/.config && { [ $want = y ] || grep -q "^CONFIG_MACPLUS_PROF=y" $O/.config; }; then
  scripts/config --file $O/.config $([ $want = y ] && echo --enable || echo --disable) MACPLUS_PROF
  make O=$O ARCH=m68k CROSS_COMPILE=$CROSS olddefconfig >/dev/null
fi
make O=$O ARCH=m68k CROSS_COMPILE=$CROSS -j$(nproc) "$@"
