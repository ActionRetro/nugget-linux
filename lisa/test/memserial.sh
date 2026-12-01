#!/bin/sh
# LISA_TEST=test/memserial.sh (with LISA_SERCON=1): memory with the desktop
# up, idle, out on Serial B (test/modem-run.sh's console.log): meminfo,
# the free blocks by size, and the processes.
nugdesk &
sleep 40
{ cat /proc/meminfo | head -8; grep -E '^(Slab|KernelStack|Percpu|MmapCopy)' /proc/meminfo; cat /proc/buddyinfo; ps; } > /dev/ttyS1
sleep 5
