#!/bin/sh
# LISA_TEST=test/pipes.sh: pipelines of three programs (which ran out of
# memory before the kernel was trimmed)
echo "== pipes"
echo "bin has $(ls /bin | grep -v x | wc -l) entries without an x"
ls /bin | sort -r | head -3
grep -E 'MemFree|MemAvail' /proc/meminfo
echo "== done"
