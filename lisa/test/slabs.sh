#!/bin/sh
# LISA_TEST=test/slabs.sh with the slab probe in the kernel: the report goes
# to /dev/profile (block 0), for test/report.py to read out of the image
cat /proc/nugget_slabs >/tmp/r
cat /proc/meminfo >>/tmp/r
ps >>/tmp/r
cat /proc/self/maps >>/tmp/r
echo END >>/tmp/r
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "report written"
