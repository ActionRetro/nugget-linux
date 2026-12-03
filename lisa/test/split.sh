#!/bin/sh
# LISA_TEST=test/split.sh: mappings in two runs of RAM (test/splitcheck.c:
# where its window starts, its bytes, system calls across the join,
# realloc, the memory around it out of reach) and the MMU's own checks
# (test/mmutouch.c), out on Serial B (test/modem-run.sh's console.log).
# With lisa_split=force on the kernel's command line (lisa_defconfig's
# CONFIG_BOOTPARAM_STRING) every anonymous mapping is split; without it,
# only one with no run of RAM long enough.
echo "==== splitcheck" > /dev/ttyS1
splitcheck > /dev/ttyS1 2>&1
echo "==== exit $?" > /dev/ttyS1
t() { mmutouch "$1" "$2" > /dev/null 2>&1; echo "mmutouch $1 $2: $?" > /dev/ttyS1; }
t r 0; t w 0x2000; t r 0x180000; t w 0x1c0000; t r 0x7c0000; t r main; t w stack; t r 0x120000; t w 0x120000
for a in "s 0x2000" "S 0x180000" "s main"; do echo "mmutouch $a: $(mmutouch $a 2>&1)" > /dev/ttyS1; done
while read l; do echo "$l"; done < /proc/lisaswap > /dev/ttyS1
sleep 3
