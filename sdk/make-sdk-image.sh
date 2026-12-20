#!/bin/bash
# sdk/make-sdk-image.sh [-o nugget-sdk.tar.gz]: the nugget-sdk Docker image,
# from the project's own build (the macplus-build image and its volumes:
# README.md, "Building" -- the toolchain built, and ./make-floppy.sh run
# once, for the C library). With -o, the image saved to a file too, to
# hand to others: they `docker load -i nugget-sdk.tar.gz` and build apps
# with sdk/build.sh, no toolchain of their own built (that takes hours).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=
[ "$1" = "-o" ] && OUT=$2
if [ -z "$(docker images -q macplus-build 2>/dev/null)" ]; then
  echo "$0: no macplus-build image: build the project's toolchain first (README.md)" >&2
  exit 1
fi
CTX=$(mktemp -d)
trap '[ -n "$CTX" ] && [ -d "$CTX" ] && rm -rf "$CTX"' EXIT
cp "$ROOT/sdk/Dockerfile" "$CTX/"
# (the toolchain, the C library and the fonts, out of the build's volumes)
docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
  -v "$ROOT/src":/src:ro -v "$ROOT/desktop":/desktop:ro -v "$ROOT/userland":/userland:ro \
  -v "$CTX":/ctx macplus-build bash -c '
    set -e
    [ -d /home/build/work/sysroot-bb ] || { echo "no C library yet: run ./make-floppy.sh once first" >&2; exit 1; }
    tar -C /home/build -cf /ctx/x-tools.tar x-tools/m68k-macplus-uclinux-uclibc
    tar -C /home/build/work -cf /ctx/sysroot.tar sysroot-bb
    mkdir -p /ctx/include && /userland/nugdesk-fonts.sh /ctx/include
    cp /src/linux/arch/m68k/include/asm/macplus_cursor.h /userland/nugpal8.h /ctx/include/'
docker build -t nugget-sdk "$CTX"
docker images nugget-sdk
if [ -n "$OUT" ]; then
  docker save nugget-sdk | gzip > "$OUT"
  ls -l "$OUT" | awk '{ print $NF ": " int($5 / 1048576) " MB" }'
fi
