#!/bin/sh
# LISA_TEST=test/swap.sh: three sleeping programs with data of their own
# (test/swapcheck.c), then a mapping bigger than what's free: they go to the
# ProFile for it, and back when they wake, their data the same (sizes for
# the 2026-12 root: 24 KB each and 64 KB had stopped needing the swap)
r() { echo "== $1" >>/tmp/r; grep -E 'MemFree' /proc/meminfo >>/tmp/r; cat /proc/buddyinfo >>/tmp/r; }
: >/tmp/r
for i in 1 2 3; do swapcheck 12 60 >>/tmp/r & sleep 1; done
sleep 5
r "three swapchecks asleep"
bigmap -n 96 >>/tmp/r
cat /proc/lisaswap >>/tmp/r
r "after"
ps >>/tmp/r
wait
r "all done"
dmesg | grep -E "swap|profile" >>/tmp/r
echo END >>/tmp/r
while IFS= read -r l; do echo "$l"; done </tmp/r >/dev/profile
echo "== swap test (the whole report is on /dev/profile):"
grep -E "swapcheck|mmap|swap:" /tmp/r
