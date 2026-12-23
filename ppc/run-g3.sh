#!/bin/bash
# run-g3.sh: ppc/out/vmlinux-g3 in QEMU's g3beige, its console here (serial)
cd "$(dirname "$0")"
exec qemu-system-ppc -M g3beige -m 128 -kernel out/vmlinux-g3 -append "console=ttyS0" -nographic "$@"
