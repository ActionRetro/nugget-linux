#!/bin/sh
# LISA_TEST=test/memdesk.sh: memory with the desktop up (no script): free,
# the free blocks by size (buddyinfo), and each process's memory (its
# /proc/N/maps on nommu: its regions), to /dev/profile (test/report.py).
L=/tmp/log
nugdesk &
p=$!
sleep 60
cat /proc/meminfo >> $L
cat /proc/buddyinfo >> $L 2>&1
ps >> $L
for d in /proc/[0-9]*; do
  echo "== $d" >> $L
  cat $d/stat >> $L 2>/dev/null
  cat $d/maps >> $L 2>/dev/null
done
kill -9 $p
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
