#!/bin/sh
# LISA_TEST=test/idle.sh: the prompt left alone while bytes arrive on Serial
# A with no one having it open (test/spew-run.sh), then a while with it
# open, read by cat: then the interrupt counts and the kernel's log
L=/tmp/log
sleep 40
cat /proc/interrupts >> $L
cat /dev/ttyS0 > /tmp/got &
sleep 30
kill $!
echo "== got $(wc -c < /tmp/got) bytes" >> $L
sleep 20
cat /proc/interrupts >> $L
dmesg | tail -20 >> $L
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
