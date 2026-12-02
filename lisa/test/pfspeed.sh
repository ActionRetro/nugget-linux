#!/bin/sh
# LISA_TEST=test/pfspeed.sh: how fast the ProFile goes (on the screen, for
# LISA_SHOTS; mame/prof.lua for where the time goes): 100 KB read raw, a
# 51 KB file out with pfs get, and in again with pfs put (and out again:
# the same? speed.tmp and speed2.tmp are left on the ProFile: on the Mac,
# test/pfs-check.py IMAGE speed2.tmp OUT, and OUT compared with
# lisa/build/pfs/Applications/NugEdit)
t() { read u x < /proc/uptime; echo "$u $*"; }
sleep 3
t start
dd if=/dev/profile of=/dev/null bs=4096 count=25 2>/dev/null
t raw 100 KB read
pfs get Applications/NugEdit /tmp/ne
t pfs get 51 KB
pfs put /tmp/ne speed.tmp
t pfs put 51 KB
rm /tmp/ne
pfs get speed.tmp /tmp/ne2 && pfs put /tmp/ne2 speed2.tmp && echo ROUND-TRIP
rm /tmp/ne2
t round trip
exec sh
