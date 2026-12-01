#!/bin/sh
# LISA_TEST=test/serial.sh: both serial ports: Serial A at 9600, Serial B at
# 19200 (only B's clock divides to that). test/serial-run.sh runs it in a
# MAME built with lisa/mame-serial.patch, each port a null modem (their
# rates: test/serial-cfg) to test/serial-host.py, which sends 3000 bytes
# when it hears "hello" and takes back /etc/rc (then a line from microcom,
# on Serial A). The log goes to /dev/profile (test/report.py).
L=/tmp/log
for p in 0 1; do
  b=9600; [ $p = 1 ] && b=19200
  stty -F /dev/ttyS$p $b raw -echo cs8 -cstopb -parenb -crtscts clocal >>$L 2>&1
  cat /dev/ttyS$p > /tmp/rx$p &
  d=$!
  echo "hello from ttyS$p" > /dev/ttyS$p
  for t in 1 2 3 4 5 6 7 8 9 10; do
    sleep 2
    echo "ttyS$p $t:" >> $L
    cat /proc/uptime >> $L
    ls -l /tmp/rx$p >> $L
  done
  kill $d
  echo "ttyS$p: in" >> $L
  cat /tmp/rx$p >> $L
  echo "ttyS$p: out" >> $L
  cat /etc/rc > /dev/ttyS$p
  sleep 3
done
# microcom (the modem's terminal), its input from a pipe: out on Serial A
echo "AT from microcom" | microcom -t 3000 -s 9600 /dev/ttyS0 >> $L 2>&1
echo "microcom: $?" >> $L
dmesg | grep -i -E 'ttyS|scc|storm' >> $L
echo END >> $L
dd if=$L of=/dev/profile 2>/dev/null
echo "log written"
