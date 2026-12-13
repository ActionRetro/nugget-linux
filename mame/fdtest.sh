#!/bin/bash
# Floppy driver test in MAME (build image.bin first: ./make-floppy.sh shell).
#   ./fdtest.sh SECS 'cmd' 'cmd' ...
# Disks: MACPLUS_BOOT_FLOP (below), MACPLUS_FLOP1 / MACPLUS_FLOP2 (see fd.lua). By default the internal
# drive gets fdtest/pattern.dsk (every block says which block it is) and the
# external one fdtest/blank.dsk, both made fresh here.
set -e
cd "$(dirname "$0")"
SECS=${1:-300}; shift
mkdir -p fdtest; rm -f fdtest/.reset-done
python3 -I - <<'EOF'
import os
blk = bytearray()
for b in range(1600):
    s = b'block %04d of the pattern disk ' % b
    blk += (s * (512 // len(s) + 1))[:512]
open('fdtest/pattern.dsk', 'wb').write(blk)
open('fdtest/blank.dsk', 'wb').write(bytes(819200))
EOF
# MACPLUS_BOOT_FLOP=x.dsk: boot that floppy (a copy, in flop1) like a real
# Plus, through the loader, instead of loading the kernel into RAM.
BOOT=
if [ -n "$MACPLUS_BOOT_FLOP" ]; then
  cp "$MACPLUS_BOOT_FLOP" fdtest/boot.dsk
  BOOT="-flop1 fdtest/boot.dsk"
  export MACPLUS_NO_KERNEL=1 MACPLUS_FLOP1=${MACPLUS_FLOP1-} MACPLUS_FLOP_AT=${MACPLUS_FLOP_AT:-140}
fi
export MACPLUS_FLOP1=${MACPLUS_FLOP1-fdtest/pattern.dsk}
export MACPLUS_FLOP2=${MACPLUS_FLOP2-fdtest/blank.dsk}
python3 serial-bridge.py --log serial.log --idle 600 --char-delay 0.005 "$@" > bridge.out 2>&1 &
BR=$!
sleep 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin \
  mame macplus -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M $BOOT \
  -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle \
  -seconds_to_run "$SECS" -autoboot_script fd.lua > mame.out 2>&1 || true
kill $BR 2>/dev/null || true
grep "^\[fd\]" mame.out || true
tr -d '\r' < serial.log
