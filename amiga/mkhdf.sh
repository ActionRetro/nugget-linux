#!/bin/bash
# The hard disk, from amiga/build's pieces (make-amiga.sh first):
#   build/hd/        Amiget and Amiget.sys: to copy onto any AmigaDOS disk
#                    (then "Amiget" in a CLI, or in its s/startup-sequence)
#   build/amiget.hdf a whole disk: a partition table (RDB), and a small
#                    AmigaDOS partition that Kickstart 1.3 and later starts;
#                    then Linux's own (type 0x4e554700, "NUG\0": /dev/hd0, pfs's
#                    format, the apps and games on it)
# Needs amitools (rdbtool, xdftool).
#   mkhdf.sh [--cmdline "a500.lace ..."]
set -e
cd "$(dirname "$0")"
H=build/hd D=build/amiget.hdf MB=10 BOOT_MB=3
mkdir -p $H
python3 -I mkadf.py --hd $H "$@"
command -v rdbtool >/dev/null && command -v xdftool >/dev/null || {
  echo "mkhdf: no amitools, so no $D; the two files are in amiga/$H"; exit 0; }
rm -f $D
printf 'Amiget\n' > build/startup-sequence
# (cylinders of 32 blocks, 16 KB; the first two the partition table's)
rdbtool $D create size=${MB}Mi + init rdb_cyls=2 >/dev/null
rdbtool $D add start=2 end=$((BOOT_MB * 64 + 1)) name=DH0 dostype=DOS0 bootable=True pri=0 >/dev/null
xdftool $D open part=DH0 + format Amiget ofs + write $H/Amiget Amiget + write $H/Amiget.sys Amiget.sys \
  + makedir s + write build/startup-sequence s/startup-sequence
xdftool $D open part=DH0 + list
LAST=$((MB * 64 - 1)) FIRST=$((BOOT_MB * 64 + 2))
rdbtool $D add start=$FIRST end=$LAST name=NUG0 dostype=0x4e554700 automount=False >/dev/null
python3 mkapps.py $D:$((FIRST * 32)):$(((LAST + 1 - FIRST) * 32)) "Hard Disk" build/apps/*
rdbtool $D list
