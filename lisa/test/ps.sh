#!/bin/sh
# LISA_TEST=test/ps.sh: the processes and memory at startup
ps
grep -E "MemFree|MemAvail|MmapCopy" /proc/meminfo
