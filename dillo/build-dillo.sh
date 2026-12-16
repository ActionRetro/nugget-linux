#!/bin/bash
# Runs in the macplus-build container (make-dillo.sh): Dillo 3.3.0 for the
# 68030 Macs, on FLTK for the Nugget platform (build-fltk.sh first) --
# zlib, libpng, libjpeg and mbedTLS static into build/sysroot, then Dillo
# itself (FLTK 1.4: --enable-experimental-fltk), installed into
# build/dillo-root (/usr, /etc: as it goes into the root).
set -e
P=/p; D=$P/dillo; S=$D/src; B=$D/build; R=$B/sysroot
export CC="m68k-linux-gnu-gcc" CXX="m68k-linux-gnu-g++" AR=m68k-linux-gnu-ar RANLIB=m68k-linux-gnu-ranlib
OPT="-m68030 -Os"
mkdir -p $R/include $R/lib $B/bin
J=$(nproc)
if [ ! -f $R/lib/libz.a ]; then
  rm -rf $B/zlib && cp -r $S/zlib-1.3.2 $B/zlib && cd $B/zlib
  CFLAGS="$OPT" CHOST=m68k-linux-gnu ./configure --static --prefix=$R > /dev/null
  make -j$J libz.a > /dev/null && make install > /dev/null
fi
if [ ! -f $R/lib/libpng.a ]; then
  rm -rf $B/png && mkdir -p $B/png && cd $B/png
  CFLAGS="$OPT" CPPFLAGS="-I$R/include" LDFLAGS="-L$R/lib" $S/libpng-1.6.59/configure \
    --host=m68k-linux-gnu --prefix=$R --disable-shared --enable-static > /dev/null
  make -j$J > /dev/null && make install > /dev/null
fi
if [ ! -f $R/lib/libjpeg.a ]; then
  rm -rf $B/jpeg && mkdir -p $B/jpeg && cd $B/jpeg
  CFLAGS="$OPT" $S/jpeg-9f/configure --host=m68k-linux-gnu --prefix=$R --disable-shared --enable-static > /dev/null
  make -j$J > /dev/null && make install > /dev/null
fi
# mbedTLS, with P-256 by tls68k/nugp256.c (mbedtls-nugget.patch hands it
# over: NUGGET_P256), its multiply and square in 68030 assembly (mkasm.py)
if [ ! -f $R/lib/libmbedtls.a ] || [ $D/mbedtls-nugget.patch -nt $R/lib/libmbedtls.a ] ||
   [ $D/tls68k/nugp256.c -nt $R/lib/libmbedtls.a ] || [ $D/tls68k/mkasm.py -nt $R/lib/libmbedtls.a ]; then
  rm -rf $B/mbedtls && cp -a $S/mbedtls-3.6.8 $B/mbedtls && cd $B/mbedtls
  patch -s -p1 < $D/mbedtls-nugget.patch
  make -j$J -C library CC=$CC AR=$AR CFLAGS="$OPT -DNUGGET_P256" static > /dev/null
  python3 $D/tls68k/mkasm.py nugp256_68k.S
  $CC $OPT -DNUGP256_ASM -Iinclude -c $D/tls68k/nugp256.c -o nugp256.o
  $CC -m68030 -c nugp256_68k.S -o nugp256_68k.o
  $AR rs library/libmbedcrypto.a nugp256.o nugp256_68k.o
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
  LDFLAGS="-L$R/lib -static-libstdc++ -static-libgcc" FLTK_CONFIG=$B/bin/fltk-config \
  ac_cv_search_mbedtls_ssl_init=-lmbedtls ac_cv_search_mbedtls_pk_get_name="-lmbedx509 -lmbedcrypto" \
  ac_cv_search_mbedtls_x509_crt_init=-lmbedcrypto \
  $B/dillo-src/configure --host=m68k-linux-gnu --prefix=/usr --sysconfdir=/etc \
    --enable-experimental-fltk --disable-xembed --disable-webp --disable-brotli \
    --disable-openssl --enable-mbedtls --with-mbedtls-inc=$R/include --with-mbedtls-lib=$R/lib \
    --with-jpeg-inc=$R/include --with-jpeg-lib=$R/lib > configure.out
  grep -A40 "^Configuration summary" configure.out || tail -30 configure.out
fi
make -j$J > make.out 2>&1 || { grep -B2 -A8 "error" make.out | head -60; exit 1; }
rm -rf $B/dillo-root && make install DESTDIR=$B/dillo-root > /dev/null
# as it goes into the root: stripped; our settings; the app's trailer on
# dillo (the desktop's Apps menu runs it: /apps/Dillo); the CA certificates
# (Debian's: Mozilla's roots) each a DER file in /etc/ssl/certs -- a PEM
# bundle's base64, decoded in constant time, took mbedTLS minutes at 16
# MHz; no HSTS preload list (2016's, 10,000 lines read at each start:
# sites' own HSTS headers still kept); the fonts (mkfonts.py)
X=$B/dillo-root
rm -rf $X/usr/share/man $X/usr/share/applications $X/usr/share/icons $X/usr/bin/dillo-install-hyphenation
rm -f $X/etc/dillo/hsts_preload
cp $X/usr/bin/dillo $B/dillo.elf
for f in $X/usr/bin/* $(find $X/usr/lib/dillo -name "*.dpi"); do m68k-linux-gnu-strip "$f"; done
cp $D/dillorc $X/etc/dillo/dillorc
printf 'NUGAPP1\n' >> $X/usr/bin/dillo
mkdir -p $X/etc/ssl/certs $X/usr/share/fonts
python3 - /etc/ssl/certs/ca-certificates.crt $X/etc/ssl/certs <<'EOT'
import base64, re, sys
pem = open(sys.argv[1]).read()
certs = re.findall(r"-----BEGIN CERTIFICATE-----(.*?)-----END CERTIFICATE-----", pem, re.S)
for i, c in enumerate(certs):
    open("%s/ca%03d.der" % (sys.argv[2], i), "wb").write(base64.b64decode("".join(c.split())))
print("%d CA certificates (DER)" % len(certs))
EOT
python3 $D/fltk-nug/mkfonts.py $X/usr/share/fonts/nugfonts.bin \
  $S/font-adobe-75dpi-1.0.4/{helv,tim,cour,symb}*.bdf $S/font-adobe-100dpi-1.0.4/{helv,tim,cour,symb}*.bdf
du -sh $X; ls -l $X/usr/bin
