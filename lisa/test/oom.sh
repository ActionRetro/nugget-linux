#!/bin/sh
# LISA_TEST=test/oom.sh: programs started over and over while memhog takes
# what memory it can (out of memory during an exec: the kernel's bus error
# in load_flat_binary, 2026-12-01). Each round's result to the screen.
for r in 1 2 3 4 5 6; do
  memhog 400 &
  h=$!
  for i in 1 2 3 4 5 6 7 8; do
    ls /bin > /dev/null &
    cat /etc/rc > /dev/null &
    echo x | grep x > /dev/null
  done
  wait $!
  kill -9 $h
  echo "round $r done"
done
echo "oom test finished"
