#!/bin/sh
# LISA_TEST=test/exectime.sh: what starting a program costs: ten each of a
# builtin, an empty C program (test/nop.c), BusyBox doing nothing
# (busybox true), and BusyBox's ls and cat; timed by /proc/uptime read with
# the shell's own read
L=/tmp/log
up() { read u i < /proc/uptime; echo "$1 $u" >> $L; }
sleep 20
up start
for i in 1 2 3 4 5 6 7 8 9 10; do true; done
up "10 x true (builtin)"
for i in 1 2 3 4 5 6 7 8 9 10; do nop; done
up "10 x nop"
for i in 1 2 3 4 5 6 7 8 9 10; do busybox true; done
up "10 x busybox true"
for i in 1 2 3 4 5 6 7 8 9 10; do ls / > /dev/null; done
up "10 x ls /"
for i in 1 2 3 4 5 6 7 8 9 10; do cat /proc/uptime > /dev/null; done
up "10 x cat"
echo END >> $L
while IFS= read -r l; do echo "$l"; done < $L > /dev/profile
