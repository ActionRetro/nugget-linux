#!/bin/bash
# Boot in MAME with the modem port on a socket and type commands at the shell.
#   ./run-shell.sh SECONDS 'cmd1' 'cmd2' ...
set -e
cd "$(dirname "$0")"
if [ "${NUGGET_BUILD_LOCKED:-}" != 1 ]; then
  exec python3 -I docker/with-build-lock.py bash ./run-shell.sh "$@"
fi
SECS=$1; shift
MACPLUS_SCC_TC=11 ROOTFS=/home/build/work/rootfs ./run.sh 1 >/dev/null   # build only
cd mame
python3 serial-bridge.py --log serial.log --idle 120 "$@" > bridge.out 2>&1 &
BR=$!
sleep 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin \
  mame macplus -window -nomaximize -rompath roms -cfg_directory cfg -kbd "" -ramsize 4M \
  -modem null_modem -bitb socket.127.0.0.1:6502 -video none -sound none -nothrottle \
  -seconds_to_run "$SECS" -autoboot_script boot-linux.lua >/dev/null 2>&1 || true
kill $BR 2>/dev/null || true
tr -d '\r' < serial.log
