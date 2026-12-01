#!/bin/sh
# LISA_TEST=test/pfsrun.sh: a program run from the RAM disk: copied plainly,
# and made at its full size first (pfs get), as the desktop runs the
# ProFile's programs. Each with a time limit; the results onto the ProFile
# as log.txt (test/pfs-check.py).
L=/tmp/log
try() {
	( "$1" > /tmp/o 2>&1; echo "rc=$?" >> /tmp/o ) &
	p=$!
	n=0; while [ $n -lt 20 ] && kill -0 $p 2>/dev/null; do sleep 1; n=$((n+1)); done
	kill -0 $p 2>/dev/null && { echo "$1: still running after 20 s"; kill -9 $p; }
	echo "== $1"; cat /tmp/o | tr -d "\033" | tail -4
}
{
pfs format; pfs put /bin/fetch
try /bin/fetch
cp /bin/fetch /tmp/fc; try /tmp/fc
pfs get fetch /tmp/ff; ls -l /tmp/ff; try /tmp/ff
/tmp/fc > /tmp/o2 2>&1; echo "direct rc=$?"; tail -c 200 /tmp/o2 | tr -d '\033'
dmesg | tail -15
grep -i free /proc/meminfo
} > $L 2>&1
pfs put $L log.txt && echo LOG-SAVED
