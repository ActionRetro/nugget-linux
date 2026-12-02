#!/bin/bash
# Build kernel + ROMfs image, then boot it in MAME and show the console.
#   ./run.sh [seconds]
set -e
cd "$(dirname "$0")"
if [ "${NUGGET_BUILD_LOCKED:-}" != 1 ]; then
  exec python3 -I docker/with-build-lock.py bash ./run.sh "$@"
fi
SECS=${1:-30}
docker run --rm -e ROOTFS -e MACPLUS_SCC_TC -e CROSS=m68k-macplus-uclinux-uclibc- \
  -v macplus-xtools:/home/build/x-tools -v "${NUGGET_WORK_VOLUME:-macplus-work}:/home/build/work" \
  -v "$PWD/src":/src -v "$PWD":/out -v "$PWD/docker":/scripts \
  macplus-build flock /home/build/work/.build.lock bash -ec '
    mkdir -p /tmp/r/dev /tmp/r/proc /tmp/r/sbin
    /scripts/kbuild.sh >/tmp/kernel.log 2>&1 || { tail -80 /tmp/kernel.log; exit 1; }
    grep -E "error|warning:" /tmp/kernel.log || true
    /scripts/mkimage.sh "${ROOTFS:-/tmp/r}" /out/image.bin'
cd mame
rm -f console.log
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_CONSOLE=console.log MACPLUS_IMAGE=../image.bin mame macplus -window -nomaximize -rompath roms -kbd "" -ramsize 4M \
  -video none -sound none -nothrottle -seconds_to_run "$SECS" -autoboot_script boot-linux.lua 2>&1 | grep -v "^Average" || true
tr -d '\r' < console.log
