#!/bin/sh
# LISA_TEST=test/kthreads.sh: the kernel's threads and the memory picture
# at the prompt (ps, /proc/meminfo, slabinfo if there), to /dev/profile
L=/tmp/log
sleep 10
ps >> $L
grep -E "MemTotal|MemFree|MemAvail|Slab|SReclaim|SUnreclaim|KernelStack|Percpu|Cached|Buffers" /proc/meminfo >> $L
cat /proc/slabinfo >> $L 2>&1
echo END >> $L
while IFS= read -r l; do echo "$l"; done < $L > /dev/profile
