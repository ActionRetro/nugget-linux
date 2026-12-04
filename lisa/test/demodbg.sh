#!/bin/sh
# LISA_TEST=test/demodbg.sh: demo.sh's relay (demokeys) without the desktop:
# its errors, whether it runs, what reaches the console, to /dev/profile
stty -F /dev/ttyS1 19200 raw -echo cs8 -cstopb -parenb -crtscts clocal
ls -l /bin/demokeys >/tmp/r 2>&1
demokeys >>/tmp/r 2>&1 &
sleep 2
ps >>/tmp/r 2>&1
read -t 120 line && echo "console read: $line" >>/tmp/r
echo END >>/tmp/r
dd if=/tmp/r of=/dev/profile 2>/dev/null
