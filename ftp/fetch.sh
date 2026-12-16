#!/bin/bash
# fetch.sh: the sources NugFTP is built from, into ftp/src (git-ignored:
# none of it is committed) -- libssh2 1.11.1 (SFTP), with Dillo's mbedTLS
# (../dillo/fetch.sh, ../dillo/make-dillo.sh) for its cryptography
set -e
cd "$(dirname "$0")"
mkdir -p src && cd src
get() { [ -e "$2" ] || { echo "fetching $1"; curl -fsSL "$1" | tar x${3:-z}f -; }; }
get https://libssh2.org/download/libssh2-1.11.1.tar.gz libssh2-1.11.1
ls
