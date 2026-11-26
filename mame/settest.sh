#!/bin/bash
# Boot a two-disk set in MAME like a one-drive Plus: disk 1 in the internal
# drive, and when the loader ejects it, DISK2 (after 3 s). Then run shell
# commands over the modem port, as fdtest.sh does.
#   ./settest.sh DISK1 DISK2 SECS 'cmd' ...      (MACPLUS_SHOTS=t,t,... for screenshots)
set -e
cd "$(dirname "$0")"
D1=$1 D2=$2 SECS=$3; shift 3
mkdir -p fdtest
cp "$D1" fdtest/set1.dsk
python3 serial-bridge.py --log serial.log --idle 600 --char-delay 0.005 "$@" > bridge.out 2>&1 &
BR=$!
sleep 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_DISK2="$D2" \
  mame macplus -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -flop1 fdtest/set1.dsk \
  -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle \
  -seconds_to_run "$SECS" -autoboot_script settest.lua > mame.out 2>&1 || true
kill $BR 2>/dev/null || true
grep -E "^\[(swap|shot)\]" mame.out || true
tr -d '\r' < serial.log
