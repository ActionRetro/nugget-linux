#!/bin/sh
# LISA_TEST=test/irqs.sh (with LISA_SERCON=1, test/modem-run.sh): what an
# idle prompt does in 20 s, to Serial B: the interrupts, the softirqs, and
# ksoftirqd's switches; then 5 s of what the keyboard reports (evtest)
p() {
  cat /proc/interrupts /proc/softirqs
  while read k v; do
    case $k in voluntary_ctxt_switches:|nonvoluntary_ctxt_switches:) echo "ksoftirqd $k $v";; esac
  done < /proc/7/status
}
{
sleep 5
p
sleep 20
p
echo keyboard:
evtest /dev/input/event0 &
sleep 5
kill $!
echo done
} > /dev/ttyS1 2>&1
exec sh
