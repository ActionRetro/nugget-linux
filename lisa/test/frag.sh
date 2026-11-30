#!/bin/sh
# LISA_TEST=test/frag.sh: how fragmented the free memory is -- the largest
# mmap against what's free, before and after programs come and go
r() { echo "== $1" >>/tmp/r; grep -E 'MemFree|MemAvail' /proc/meminfo >>/tmp/r; cat /proc/buddyinfo >>/tmp/r; bigmap $2 >>/tmp/r; }
: >/tmp/r
r start
bigmap -h 128 >>/tmp/r
r "after 128 KB of small mappings, every other one freed (in that program)"
sleep 30 & sleep 30 & sh -c 'sleep 30' &
r "three programs in the background"
kill %1 %2 %3 2>/dev/null
echo END >>/tmp/r
# (with the shell's own echo: there may be no room to start dd)
while IFS= read -r l; do echo "$l"; done </tmp/r >/dev/profile
echo "frag test written"
