#!/bin/bash
# fetch.sh: the source VisualLua is built from, into vlua/src (git-ignored:
# none of it is committed) -- Lua 5.4.9 (MIT licensed), checked against
# lua.org's own checksum
set -e
cd "$(dirname "$0")"
mkdir -p src && cd src
V=lua-5.4.9
SUM=2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6
if [ ! -d $V ]; then
  echo "fetching $V"
  curl -fsSL https://www.lua.org/ftp/$V.tar.gz -o $V.tar.gz
  echo "$SUM  $V.tar.gz" | shasum -a 256 -c -
  tar xzf $V.tar.gz && rm $V.tar.gz
fi
ls
