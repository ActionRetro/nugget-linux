#!/bin/sh
# LISA_TEST=test/mmu.sh: user programs against the MMU's context 1
# (test/mmutouch.c): the results on the screen, and with the kernel log to
# /dev/profile (test/report.py)
t() {
	mmutouch "$1" "$2" >>/tmp/r 2>&1
	s=$?
	[ $s = 0 ] || echo "killed ($s)" >>/tmp/r
}
: >/tmp/r
t r 0              # the vectors
t r 0x2000         # the kernel's code
t w 0x2000
t w 0xc8000        # its data
t r 0x1f8000       # the screen
t r 0x400000       # nothing there
t r 0xfc0000       # the I/O space
t r main           # its own code
t w main
t w stack          # its own data
t r 0x120000       # the romfs
t w 0x120000
t r 0x180000       # RAM: other programs' memory, the kernel's
t w 0x1c0000
t r 0x7c0000       # a window it doesn't have
# system calls given those addresses (EFAULT: the kernel wouldn't)
t s 0x2000         # write(2) from the kernel's code
t S 0xc8000        # read(2) into its data
t S 0x180000       # into RAM: other programs' memory
t s main           # from its own code (the romfs: its constants too)
t S main           # into it
t S stack          # into its own memory
t s stack
t o 0x2000         # open(2) of a path in the kernel
t o 0x1f8000       # in the screen
echo "the MMU against user programs (killed: stopped by it):"
cat /tmp/r
dmesg | grep "Lisa MMU"
# leaks: memory free before and after 20 programs; and a pipeline's time
# (each block a switch between the two: their windows reloaded)
grep MemFree /proc/meminfo >>/tmp/r
i=0; while [ $i -lt 20 ]; do mmutouch r stack >/dev/null; i=$((i+1)); done
grep MemFree /proc/meminfo >>/tmp/r
cut -d' ' -f1 /proc/uptime >>/tmp/r
dd if=/dev/zero bs=64 count=400 2>/dev/null | cat >/dev/null
cut -d' ' -f1 /proc/uptime >>/tmp/r
ls / | wc -l >>/tmp/r 2>&1
ps >>/tmp/r 2>&1
sed -n 1,3p /proc/meminfo >>/tmp/r
dmesg >>/tmp/r
cat /proc/buddyinfo >>/tmp/r
echo END >>/tmp/r
# (with the shell's own echo: there may be no room to start dd)
while IFS= read -r l; do echo "$l"; done </tmp/r >/dev/profile
echo "mmu test written"
