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
echo "the MMU against user programs (killed: stopped by it):"
cat /tmp/r
dmesg | grep "Lisa MMU"
ls / >>/tmp/r 2>&1
dmesg >>/tmp/r
echo END >>/tmp/r
dd if=/tmp/r of=/dev/profile 2>/dev/null
echo "mmu test written"
