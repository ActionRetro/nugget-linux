#!/bin/bash
# make-ftp.sh [STEP...]: NugFTP for the 68030 Macs (the SE/30), built in the
# macplus-build container -- a native app (userland/nugui on the SDK);
# mbedTLS from Dillo's build first (../dillo/make-dillo.sh), libssh2 from
# ./fetch.sh. Steps (default: ssh app):
#   ssh   libssh2, static, its cryptography mbedTLS's: build/sysroot
#   app   NugFTP itself: build/NugFTP (the NUGAPP1 trailer);
#         ../mac030/make-mac030.sh puts it in the root as /apps/NugFTP
# NUGARCH=ppc: the PowerPC card's, for the 601 (static glibc, Dillo's
# build-ppc) -- build-ppc/NugFTP, for ppc/make-ppc.sh.
set -e
cd "$(dirname "$0")"
if [ "$NUGARCH" = ppc ]; then I=macplus-ppc; else I=macplus-build; fi
mkdir -p build build-ppc
STEPS=${*:-ssh app}
docker run --rm -e NUGARCH -v "$PWD/..":/p -v "$PWD/../src":/src $I bash -c "
set -e
if [ \"\$NUGARCH\" = ppc ]; then X=powerpc-linux-gnu; C='-mcpu=601 -fsigned-char'; D=build-ppc; L=-static; SP=powerpc
else X=m68k-linux-gnu; C=-m68020-40; D=build; L=; SP=m68k; fi
M=/p/ftp; O=\$M/\$D; B=/p/dillo/\$D; F=\$B/fltk; R=\$B/sysroot; Q=\$O/sysroot
for s in $STEPS; do
  case \$s in
  ssh)
    rm -rf \$O/libssh2 && mkdir -p \$O/libssh2 \$Q && cd \$O/libssh2
    cmake \$M/src/libssh2-1.11.1 -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=\$SP \
      -DCMAKE_C_COMPILER=\$X-gcc -DCMAKE_C_FLAGS=\"\$C -Os -DSE30\" \
      -DCMAKE_FIND_ROOT_PATH=\$R -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
      -DCRYPTO_BACKEND=mbedTLS -DMBEDTLS_INCLUDE_DIR=\$R/include \
      -DMBEDTLS_LIBRARY=\$R/lib/libmbedtls.a -DMBEDX509_LIBRARY=\$R/lib/libmbedx509.a \
      -DMBEDCRYPTO_LIBRARY=\$R/lib/libmbedcrypto.a \
      -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF \
      -DENABLE_ZLIB_COMPRESSION=OFF -DCMAKE_INSTALL_PREFIX=\$Q > \$O/libssh2.log 2>&1 || { tail -20 \$O/libssh2.log; exit 1; }
    make -j\$(nproc) install >> \$O/libssh2.log 2>&1 || { tail -30 \$O/libssh2.log; exit 1; }
    ls -l \$Q/lib/libssh2.a ;;
  app)
    U=/p/userland; N=\$U/nugapp; G=\$U/nugui
    CXX=\"\$X-g++ \$C -Os -DSE30 -fno-exceptions -I\$N -I\$G -I\$R/include -I\$Q/include -I/p/mail\"
    for f in nugftp ftp sftp; do \$CXX -c \$M/\$f.cxx -o \$O/\$f.o; done
    \$CXX -c \$G/nugui.cxx -o \$O/nugui.o
    \$X-gcc \$C -Os -DSE30 -I\$N -c \$N/nugapp.c -o \$O/nugapp.o
    \$X-gcc \$C -Os -I\$R/include -c /p/mail/net.c -o \$O/net.o
    \$X-g++ \$C \$L -o \$O/nugftp.elf \$O/nugftp.o \$O/ftp.o \$O/sftp.o \$O/nugui.o \$O/nugapp.o \$O/net.o \
      \$Q/lib/libssh2.a -L\$R/lib -lmbedtls -lmbedx509 -lmbedcrypto -lpthread -lm -static-libstdc++ -static-libgcc
    cp \$O/nugftp.elf \$O/NugFTP
    \$X-strip \$O/NugFTP
    printf 'NUGAPP1\\n' >> \$O/NugFTP
    ls -l \$O/NugFTP ;;
  esac
done"
