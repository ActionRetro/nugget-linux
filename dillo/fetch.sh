#!/bin/bash
# fetch.sh: the sources Dillo for Nugget Linux is built from, into
# dillo/src (git-ignored: none of it is committed) --
#   Dillo 3.3.0 (dillo-browser.org), FLTK 1.4.5, mbedTLS 3.6.8 (HTTPS),
#   zlib 1.3.2, libpng 1.6.59, IJG's libjpeg 9f, and X.org's Adobe 75 and
#   100 dpi bitmap fonts (mkfonts.py makes the driver's font file of them)
set -e
cd "$(dirname "$0")"
mkdir -p src && cd src
get() { [ -e "$2" ] || { echo "fetching $1"; curl -fsSL "$1" | tar x${3:-z}f -; }; }
get https://dillo-browser.org/release/3.3.0/dillo-3.3.0.tar.gz dillo-3.3.0
[ -d fltk ] || git clone -q --depth 1 -b release-1.4.5 https://github.com/fltk/fltk.git fltk
get https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2 mbedtls-3.6.8 j
get https://github.com/madler/zlib/archive/refs/tags/v1.3.2.tar.gz zlib-1.3.2
get https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.59.tar.gz libpng-1.6.59
get https://www.ijg.org/files/jpegsrc.v9f.tar.gz jpeg-9f
get https://www.x.org/releases/individual/font/font-adobe-75dpi-1.0.4.tar.xz font-adobe-75dpi-1.0.4 J
get https://www.x.org/releases/individual/font/font-adobe-100dpi-1.0.4.tar.xz font-adobe-100dpi-1.0.4 J
ls
