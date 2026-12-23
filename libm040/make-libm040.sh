#!/bin/bash
# make-libm040.sh: libm040.so, the 68040 Macs' math functions (m040.c: why)
# -- fdlibm 5.3's sources (netlib's, Sun's notice: freely redistributable)
# fetched once into build/fdlibm, never committed; built for the 68040 in
# the macplus-build container -> build/libm040.so. mac030/make-mac030.sh
# puts it in the image; rcS preloads it on a 68040 only.
set -e
cd "$(dirname "$0")"
F="fdlibm.h e_acos.c e_asin.c e_atan2.c e_cosh.c e_exp.c e_fmod.c e_hypot.c e_log.c e_log10.c
  e_pow.c e_rem_pio2.c e_remainder.c e_sinh.c e_sqrt.c k_cos.c k_rem_pio2.c k_sin.c k_tan.c
  s_atan.c s_cbrt.c s_ceil.c s_copysign.c s_cos.c s_expm1.c s_fabs.c s_floor.c s_frexp.c
  s_log1p.c s_modf.c s_rint.c s_scalbn.c s_sin.c s_tan.c s_tanh.c s_ilogb.c s_ldexp.c
  s_finite.c s_isnan.c"
mkdir -p build/fdlibm
for f in $F; do
  [ -s build/fdlibm/$f ] || curl -sfL -o build/fdlibm/$f "https://www.netlib.org/fdlibm/$f"
done
docker run --rm -v "$PWD":/m macplus-build bash -c '
  set -e
  cd /m/build
  # (fdlibm: its K&R C, old enough to need gnu89; its words read as ints)
  # (-fno-builtin: else gcc makes floorf'"'"'s (float)floor((double)x) a call
  # to floorf -- itself, preloaded: a loop for ever (Dillo hung so);
  # -fno-math-errno: fsqrt alone, never a call to sqrt (itself) for errno;
  # -Bsymbolic: our calls to our own, never through what'"'"'s preloaded;
  # exports.map: only the standard names exported)
  m68k-linux-gnu-gcc -m68040 -O2 -fPIC -shared -std=gnu89 -fno-strict-aliasing -fno-builtin -fno-math-errno -w -I/m/build/fdlibm \
    -Wl,-Bsymbolic -Wl,--version-script=/m/exports.map \
    -Wl,-soname,libm040.so -o libm040.so fdlibm/*.c /m/m040.c
  m68k-linux-gnu-strip --strip-unneeded libm040.so
  n=$(m68k-linux-gnu-objdump -d libm040.so | cut -f3 | grep -cE "^f(intrz|int|movecr|sin|cos|tan|etox|twotox|tentox|logn|log10|log2|atan|asin|acos|sinh|cosh|tanh|mod|rem|scale|getexp|getman)" || true)
  echo "libm040.so: $(stat -c %s libm040.so) bytes, instructions a 68040 traps: $n"
  m68k-linux-gnu-nm -D --defined-only libm040.so | awk "\$2==\"T\"{print \$3}" | tr "\n" " "; echo
  # (none of ours may call its own name through the PLT: the loop above)
  m68k-linux-gnu-objdump -d libm040.so | grep -E "^[0-9a-f]+ <[a-z0-9]+@plt>:" | sed "s/^/  through the PLT: /" || true
'
