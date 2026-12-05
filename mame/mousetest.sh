#!/bin/bash
# Mouse driver test in MAME: ./mousetest.sh SECS 'cmd' ...
# (build with TOOLS=1 ./make-floppy.sh shell for evtest)
cd "$(dirname "$0")"
python3 serial-bridge.py --log serial.log --idle 600 --char-delay 0.005 "${@:2}" > bridge.out 2>&1 &
BR=$!
sleep 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin \
  mame macplus -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M \
  -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle \
  -seconds_to_run "${1:-120}" -autoboot_script mouse.lua > mame.out 2>&1 || true
kill $BR 2>/dev/null || true
grep "^\[mouse\]" mame.out || true
tr -d '\r' < serial.log
