#!/bin/bash
# make-dillo.sh [STEP...]: Dillo for Nugget Linux on the 68030 Macs, built
# in the macplus-build container (docker/Dockerfile). Steps (default: fltk
# dillo; ./fetch.sh first, once):
#   fltk    FLTK 1.4 for the Nugget platform (build-fltk.sh)
#   test    fltk-nug/test.cxx: a window of FLTK's widgets (build/fltktest)
#   dillo   Dillo itself, its libraries first (build-dillo.sh): build/dillo-root
# The sources: dillo/src (fetch.sh gets them; never committed).
set -e
cd "$(dirname "$0")"
D=$PWD
STEPS=${*:-fltk dillo}
# (NUGARCH=ppc: the PowerPC card's, in macplus-ppc: build-ppc/)
IMG=macplus-build; [ "$NUGARCH" = ppc ] && IMG=macplus-ppc
docker run --rm -e NUGARCH=${NUGARCH:-} -v "$D/..":/p $IMG bash -c "
set -e
for s in $STEPS; do
  case \$s in
  fltk) /p/dillo/build-fltk.sh ;;
  dillo) /p/dillo/build-dillo.sh ;;
  test)
    B=/p/dillo/build/fltk
    m68k-linux-gnu-g++ -m68020-40 -Os -DSE30 -I\$B/include -o /p/dillo/build/fltktest /p/dillo/fltk-nug/test.cxx \$B/lib/libfltk.a -lm -static-libstdc++ -static-libgcc
    m68k-linux-gnu-strip /p/dillo/build/fltktest
    printf 'NUGAPP1\n' >> /p/dillo/build/fltktest
    ls -l /p/dillo/build/fltktest ;;
  esac
done"
