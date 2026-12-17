#!/bin/bash
# sdk/build.sh: build a Nugget desktop app (or game) from C (and 68000
# assembly) sources, with the SDK's library -- in Docker, with the project's
# cross-compiler. Run it from anywhere; paths are your current directory's.
#
#   sdk/build.sh [--030] [-s STACK] [-I DIR]... [-D NAME[=V]]... OUT SOURCE...
#
#   OUT      the app to write (its name is the one on the disk and in menus)
#   SOURCE   .c and .S files (nugapp.c, the SDK, is added for you); with
#            --030, C++ too (.cxx, .cpp, .cc)
#   --030    for the 68030 Macs (the SE/30 image: the SE/30, the Mac TV): Debian's
#            m68k-linux-gnu gcc and g++, glibc, and nugui (C++ controls,
#            ../userland/nugui) linked in as well as the SDK. Not for the
#            Plus or the Lisa.
#   -s N     the app's stack, in bytes (default 4096; a recursive or
#            buffer-heavy app may need 8192); not with --030 (an MMU's
#            stack grows)
#   -I, -D   passed to the compiler
#
# The toolchain, either:
#   - the nugget-sdk image (sdk/make-sdk-image.sh makes it; docker load a
#     saved one), or
#   - the project's own build setup: the macplus-build image and its
#     macplus-xtools and macplus-work volumes (README.md, "Building").
# The SDK's headers (nugapp.h) come from this checkout; the fonts as C
# headers (font6x13.h ...) are on the include path too. Beside OUT: OUT.gdb,
# its symbols (an ELF file: nm it, to make sense of a profile).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
STACK=4096
FLAGS=
M030=
while [ $# -gt 0 ]; do
  case "$1" in
    --030) M030=1; shift ;;
    -s) STACK=$2; shift 2 ;;
    -I) FLAGS="$FLAGS -I/app/$2"; shift 2 ;;
    -I*) FLAGS="$FLAGS -I/app/${1#-I}"; shift ;;
    -D) FLAGS="$FLAGS -D$2"; shift 2 ;;
    -D*) FLAGS="$FLAGS $1"; shift ;;
    -h|--help) sed -n '2,26p' "$0"; exit 0 ;;
    *) break ;;
  esac
done
if [ $# -lt 2 ]; then
  echo "usage: $0 [--030] [-s STACK] [-I DIR] [-D NAME] OUT SOURCE..." >&2
  exit 2
fi
OUT=$1; shift
for f in "$@"; do
  [ -f "$f" ] || { echo "$0: $f: no such file" >&2; exit 1; }
  case "$(cd "$(dirname "$f")" && pwd)" in
    "$PWD"|"$PWD"/*) ;;
    *) echo "$0: $f: must be under the current directory (it's what the build sees)" >&2; exit 1 ;;
  esac
done
SRCS=
for f in "$@"; do SRCS="$SRCS /app/$f"; done

if [ -n "$M030" ]; then
  # (the 68030's: the same either way -- Debian's compiler in the image)
  IMG=nugget-sdk
  if [ -z "$(docker images -q nugget-sdk 2>/dev/null)" ] ||
     ! docker run --rm nugget-sdk sh -c 'command -v m68k-linux-gnu-g++' > /dev/null; then
    IMG=macplus-build
    [ -n "$(docker images -q macplus-build 2>/dev/null)" ] || {
      echo "$0: no toolchain for --030: load a nugget-sdk image made with it (sdk/make-sdk-image.sh)," >&2
      echo "  or build the project's (README.md, \"Building\")" >&2
      exit 1; }
  fi
  # (the kernel's cursor header: the image's copy, or the project's source)
  SRC=; [ -d "$ROOT/src/linux" ] && SRC="-v $ROOT/src:/src:ro"
  docker run --rm -v "$ROOT/userland":/userland:ro $SRC -v "$PWD":/app -w /app \
    -e CFLAGS="-I/opt/nugget/include$FLAGS" -e KEEP_SYMS=1 $IMG /userland/nugui/build-030.sh "/app/$OUT" $SRCS
elif [ -n "$(docker images -q nugget-sdk 2>/dev/null)" ]; then
  # (the SDK image: the toolchain, the C library and the fonts in it)
  docker run --rm -v "$ROOT/userland":/userland:ro -v "$PWD":/app -w /app \
    -e STACK="$STACK" -e CFLAGS="-I/opt/nugget/include$FLAGS" -e KEEP_SYMS=1 \
    nugget-sdk /userland/nugapp/build-app.sh "/app/$OUT" $SRCS
elif [ -n "$(docker images -q macplus-build 2>/dev/null)" ]; then
  # (the project's build: the fonts made from its sources each time)
  docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
    -v "$ROOT/userland":/userland:ro -v "$ROOT/src":/src:ro -v "$ROOT/desktop":/desktop:ro \
    -v "$PWD":/app -w /app -e STACK="$STACK" -e CFLAGS="-I/tmp/inc$FLAGS" -e KEEP_SYMS=1 macplus-build bash -c '
      set -e
      [ -d /home/build/work/sysroot-bb ] || { echo "no C library yet: run ./make-floppy.sh once first" >&2; exit 1; }
      mkdir -p /tmp/inc && /userland/nugdesk-fonts.sh /tmp/inc
      /userland/nugapp/build-app.sh "$0" "$@"' "/app/$OUT" $SRCS
else
  echo "$0: no toolchain: load the nugget-sdk image (docker load -i nugget-sdk.tar.gz)," >&2
  echo "  or build the project's (README.md, \"Building\")" >&2
  exit 1
fi
ls -l "$OUT" | awk '{ print $NF ": " $5 " bytes" }'
