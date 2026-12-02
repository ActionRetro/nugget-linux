#!/bin/sh
# LISA_TEST=test/compact.sh: memory in pieces (a fragcheck asleep,
# with every other 4 KB page of its own freed), then mappings bigger than
# the largest free run: compaction moves theirs aside for them (not swap),
# and they find their data the same when they wake
r() { echo "== $1" >>/tmp/r; grep -E 'MemFree' /proc/meminfo >>/tmp/r; cat /proc/buddyinfo /proc/lisaswap >>/tmp/r; }
: >/tmp/r
r start
fragcheck 20 60 >>/tmp/r &
sleep 5
r "a fragcheck asleep"
for k in 16 24 32 40; do bigmap -n $k >>/tmp/r; r "after a $k KB mapping"; done
wait
r "all done"
dmesg | grep -E "compact|swap:" >>/tmp/r
echo END >>/tmp/r
while IFS= read -r l; do echo "$l"; done </tmp/r >/dev/profile
