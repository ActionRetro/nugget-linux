#!/bin/bash
# Build Nugget Installer, a Mac OS application, with its hard disk loader:
#   RETRO68=path/to/Retro68-build/toolchain installer/build.sh
# after the floppies (./make-floppy.sh plus set), whose toolchain and kernel
# build tree the loader needs: in the macplus-build container, as
# make-floppy.sh uses it, or natively when there's a native build
# (native/env.sh; DOCKER=1 for the container anyway). The application is
# built with Retro68. Writes installer/build/NuggetInstaller.bin (MacBinary)
# and the floppy "Nugget Installer" with it: NuggetInstaller.dsk (raw) and
# .image (DiskCopy 4.2).
set -e
cd "$(dirname "$0")"
: "${RETRO68:?RETRO68=path to Retro68-build/toolchain}"
mkdir -p build
if [ -z "${DOCKER:-}" ] && [ -f ../native/env.sh ] &&
   [ -x ../build/x-tools/m68k-macplus-uclinux-uclibc/bin/m68k-macplus-uclinux-uclibc-gcc ]; then
  . ../native/env.sh
  K=$NUGGET_TOP/src/linux F=$NUGGET_TOP/floppy W=$NUGGET_WORK loader/build.sh $PWD/build
else
  docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
    -v "$(realpath ../src)":/src -v "$(realpath ../floppy)":/floppy -v "$PWD":/installer \
    macplus-build /installer/loader/build.sh /installer/build
fi
# the loader and the chooser as Rez data resources
rez() { echo "data '$1' (128) {"; xxd -p -c 32 "$2" | sed 's/.*/\t$"&"/'; echo "};"; }
{ rez NCHO build/chooser.bin; rez NLDR build/loader.bin; } > build/loader.r
python3 -I mkicon.py ../floppy/icon.h > build/icon.r
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$RETRO68/m68k-apple-macos/cmake/retro68.toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release >/dev/null
# (loader.r is generated: rebuild everything, it takes seconds)
cmake --build build --clean-first 2>&1 | grep -E "warning|error|Error" || true
# the floppy, with the Finder's bundle bit set (machfs: the .venv of the README)
${PY:-../.venv/bin/python} -I mkdisk.py build/NuggetInstaller.bin build/NuggetInstaller.dsk
ls -l build/NuggetInstaller.bin build/NuggetInstaller.dsk build/NuggetInstaller.image
