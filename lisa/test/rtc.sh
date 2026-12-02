#!/bin/sh
# LISA_TEST=test/rtc.sh: the COPS's clock (/proc/lisa_rtc): read, set to a
# known time, read back twice a few seconds apart, the kernel's lines
L=/tmp/log
dmesg | grep -i "clock" >> $L
echo "read: $(cat /proc/lisa_rtc)" >> $L
echo 1796180000 > /proc/lisa_rtc && echo "set: ok" >> $L
echo "read: $(cat /proc/lisa_rtc) date: $(date)" >> $L
sleep 5
echo "read: $(cat /proc/lisa_rtc) date: $(date)" >> $L
echo END >> $L
while IFS= read -r l; do echo "$l"; done < $L > /dev/profile
