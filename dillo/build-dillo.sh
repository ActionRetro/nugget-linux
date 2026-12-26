#!/bin/bash
# Runs in the macplus-build container (make-dillo.sh): Dillo 3.3.0 for the
# 68030 Macs, on FLTK for the Nugget platform (build-fltk.sh first) --
# zlib, libpng, libjpeg and mbedTLS static into build/sysroot, then Dillo
# itself (FLTK 1.4: --enable-experimental-fltk), installed into
# build/dillo-root (/usr, /etc: as it goes into the root).
# NUGARCH=ppc (in macplus-ppc): the PowerPC card's instead -- build-ppc/,
# for the 601, static (its /ppc has no shared libraries), C for the
# curves' arithmetic.
set -e
P=/p; D=$P/dillo; S=$D/src
if [ "$NUGARCH" = ppc ]; then
  T=powerpc-linux-gnu; B=$D/build-ppc; OPT="-mcpu=601 -Os -fsigned-char"; MC=; LDX=-static
else
  T=m68k-linux-gnu; B=$D/build; OPT="-m68020-40 -Os"; MC=-D__mc68020__; LDX=
fi
R=$B/sysroot
export CC="$T-gcc" CXX="$T-g++" AR=$T-ar RANLIB=$T-ranlib
mkdir -p $R/include $R/lib $B/bin
J=$(nproc)
if [ ! -f $R/lib/libz.a ]; then
  rm -rf $B/zlib && cp -r $S/zlib-1.3.2 $B/zlib && cd $B/zlib
  CFLAGS="$OPT" CHOST=$T ./configure --static --prefix=$R > /dev/null
  make -j$J libz.a > /dev/null && make install > /dev/null
fi
if [ ! -f $R/lib/libpng.a ]; then
  rm -rf $B/png && mkdir -p $B/png && cd $B/png
  CFLAGS="$OPT" CPPFLAGS="-I$R/include" LDFLAGS="-L$R/lib" $S/libpng-1.6.59/configure \
    --host=$T --prefix=$R --disable-shared --enable-static > /dev/null
  make -j$J > /dev/null && make install > /dev/null
fi
if [ ! -f $R/lib/libjpeg.a ]; then
  rm -rf $B/jpeg && mkdir -p $B/jpeg && cd $B/jpeg
  CFLAGS="$OPT" $S/jpeg-9f/configure --host=$T --prefix=$R --disable-shared --enable-static > /dev/null
  make -j$J > /dev/null && make install > /dev/null
fi
# mbedTLS, with P-256 and P-384 by tls68k/nugp256.c, nugp384.c (nugecp.h)
# and RSA's public operation by tls68k/nugrsa.c (mbedtls-nugget.patch hands
# them over: NUGGET_ECP, NUGGET_RSA), the curves' multiplies and squares
# in 68030 assembly (mkasm.py)
if [ ! -f $R/lib/libmbedtls.a ] || [ $D/mbedtls-nugget.patch -nt $R/lib/libmbedtls.a ] ||
   [ $D/tls68k/nugp256.c -nt $R/lib/libmbedtls.a ] || [ $D/tls68k/mkasm.py -nt $R/lib/libmbedtls.a ] ||
   [ $D/tls68k/nugp384.c -nt $R/lib/libmbedtls.a ] || [ $D/tls68k/nugecp.h -nt $R/lib/libmbedtls.a ] ||
   [ $D/tls68k/nugrsa.c -nt $R/lib/libmbedtls.a ] || [ $D/build-dillo.sh -nt $R/lib/libmbedtls.a ]; then
  rm -rf $B/mbedtls && cp -a $S/mbedtls-3.6.8 $B/mbedtls && cd $B/mbedtls
  patch -s -p1 < $D/mbedtls-nugget.patch
  # (the trusted CAs found by a callback: Dillo's, from one file, as needed)
  sed -i 's|^//#define MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK|#define MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK|' include/mbedtls/mbedtls_config.h
  grep -q '^#define MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK' include/mbedtls/mbedtls_config.h
  # (__mc68020__: mbedTLS's own 68020 assembly for its multiply-accumulate --
  # gcc defines it for -m68020, not -m68030; C's loop took twice as long)
  make -j$J -C library CC=$CC AR=$AR CFLAGS="$OPT $MC -DNUGGET_ECP -DNUGGET_RSA" static > /dev/null
  if [ "$NUGARCH" = ppc ]; then	# (the curves' C: nugecp.h's)
    $CC $OPT -Iinclude -c $D/tls68k/nugp256.c -o nugp256.o
    $CC $OPT -Iinclude -c $D/tls68k/nugp384.c -o nugp384.o
    $CC $OPT -Iinclude -Ilibrary -c $D/tls68k/nugrsa.c -o nugrsa.o
    $AR rs library/libmbedcrypto.a nugp256.o nugp384.o nugrsa.o
  else
    python3 $D/tls68k/mkasm.py nugecp_68k.S
    $CC $OPT -DNUGECP_ASM -Iinclude -c $D/tls68k/nugp256.c -o nugp256.o
    $CC $OPT -DNUGECP_ASM -Iinclude -c $D/tls68k/nugp384.c -o nugp384.o
    $CC -m68030 -c nugecp_68k.S -o nugecp_68k.o
    $CC $OPT -D__mc68020__ -Iinclude -Ilibrary -c $D/tls68k/nugrsa.c -o nugrsa.o
    $AR rs library/libmbedcrypto.a nugp256.o nugp384.o nugecp_68k.o nugrsa.o
  fi
  cp library/libmbedtls.a library/libmbedx509.a library/libmbedcrypto.a $R/lib/
  cp -r include/mbedtls include/psa $R/include/
  rm -f $B/dillo-build/src/dillo         # (linked again with it)
fi
# (FLTK: build-fltk.sh's, as fltk-config would tell; mbedTLS's three
# libraries told, in the order a static link needs them)
cat > $B/bin/fltk-config <<EOT
#!/bin/sh
for a; do case "\$a" in
  --version) echo 1.4.5 ;;
  --cflags|--cxxflags) echo "-I$B/fltk/include -DSE30" ;;
  --ldflags|--libs) echo "$B/fltk/lib/libfltk.a -lm" ;;
esac; done
EOT
chmod +x $B/bin/fltk-config
# (Dillo's source, with dillo-nugget.patch: the CA certificates read at the
# first HTTPS connection, not as it starts)
if [ ! -d $B/dillo-src ] || [ $D/dillo-nugget.patch -nt $B/dillo-src/.patched ]; then
  rm -rf $B/dillo-src $B/dillo-build && cp -a $S/dillo-3.3.0 $B/dillo-src
  (cd $B/dillo-src && patch -s -p1 < $D/dillo-nugget.patch && touch .patched)
fi
mkdir -p $B/dillo-build && cd $B/dillo-build
if [ ! -f Makefile ] || [ $D/build-dillo.sh -nt Makefile ]; then
  CFLAGS="$OPT" CXXFLAGS="$OPT" CPPFLAGS="-I$R/include" \
  LDFLAGS="-L$R/lib -static-libstdc++ -static-libgcc $LDX" FLTK_CONFIG=$B/bin/fltk-config \
  ac_cv_search_mbedtls_ssl_init=-lmbedtls ac_cv_search_mbedtls_pk_get_name="-lmbedx509 -lmbedcrypto" \
  ac_cv_search_mbedtls_x509_crt_init=-lmbedcrypto \
  $B/dillo-src/configure --host=$T --prefix=/usr --sysconfdir=/etc \
    --enable-experimental-fltk --disable-xembed --disable-webp --disable-brotli \
    --disable-openssl --enable-mbedtls --with-mbedtls-inc=$R/include --with-mbedtls-lib=$R/lib \
    --with-jpeg-inc=$R/include --with-jpeg-lib=$R/lib > configure.out
  grep -A40 "^Configuration summary" configure.out || tail -30 configure.out
fi
make -j$J > make.out 2>&1 || { grep -B2 -A8 "error" make.out | head -60; exit 1; }
rm -rf $B/dillo-root && make install DESTDIR=$B/dillo-root > /dev/null
# as it goes into the root: stripped; our settings; the app's trailer on
# dillo (the desktop's Apps menu runs it: /apps/Dillo); the CA certificates
# (Debian's: Mozilla's roots) in one file, /etc/ssl/nugget-ca.bin, each
# parsed only when needed -- a PEM bundle's base64, decoded in constant
# time, took minutes at 16 MHz, 148 DER files 20 s; no HSTS preload list (2016's, 10,000 lines read at each start:
# sites' own HSTS headers still kept); the fonts (mkfonts.py)
X=$B/dillo-root
rm -rf $X/usr/share/man $X/usr/share/applications $X/usr/share/icons $X/usr/bin/dillo-install-hyphenation
rm -f $X/etc/dillo/hsts_preload
cp $X/usr/bin/dillo $B/dillo.elf
for f in $X/usr/bin/* $(find $X/usr/lib/dillo -name "*.dpi"); do $T-strip "$f"; done
cp $D/dillorc $X/etc/dillo/dillorc
printf 'NUGAPP1\n' >> $X/usr/bin/dillo
mkdir -p $X/etc/ssl $X/usr/share/fonts
python3 - /etc/ssl/certs/ca-certificates.crt $X/etc/ssl/nugget-ca.bin <<'EOT'
# the trusted CAs as one file, each with its subject (Dillo's Tls_ca_cb
# parses only the one a certificate names as its issuer):
#   [u16 subject length][subject, DER][u32 certificate length][certificate]
import base64, re, struct, sys

def tlv(b, i):              # (tag, start of its value, end) at b[i]
    n = b[i + 1]
    if n < 0x80:
        return b[i], i + 2, i + 2 + n
    k = n & 0x7f
    return b[i], i + 2 + k, i + 2 + k + int.from_bytes(b[i + 2:i + 2 + k], "big")

def subject(der):
    _, s, _ = tlv(der, 0)                   # Certificate
    _, s, _ = tlv(der, s)                   # tbsCertificate
    i = s
    if der[i] == 0xa0:                      # [0] version
        i = tlv(der, i)[2]
    for _ in range(4):                      # serial, signature, issuer, validity
        i = tlv(der, i)[2]
    return der[i:tlv(der, i)[2]]            # subject, its tag and length too

pem = open(sys.argv[1]).read()
out = b""
n = 0
for c in re.findall(r"-----BEGIN CERTIFICATE-----(.*?)-----END CERTIFICATE-----", pem, re.S):
    der = base64.b64decode("".join(c.split()))
    sub = subject(der)
    out += struct.pack(">H", len(sub)) + sub + struct.pack(">I", len(der)) + der
    n += 1
open(sys.argv[2], "wb").write(out)
print("%d CA certificates in %s (%d bytes)" % (n, sys.argv[2], len(out)))
EOT
python3 $D/fltk-nug/mkfonts.py $X/usr/share/fonts/nugfonts.bin \
  $S/font-adobe-75dpi-1.0.4/{helv,tim,cour,symb}*.bdf $S/font-adobe-100dpi-1.0.4/{helv,tim,cour,symb}*.bdf
du -sh $X; ls -l $X/usr/bin
