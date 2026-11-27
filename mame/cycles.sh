#!/bin/bash
# Cycle measurements with MAME's debugger: boot image.bin, run shell commands
# over the modem port (as guitest.sh), and from emulated time AT (default
# 100) issue the debugger commands in DBGFILE; what their breakpoints log
# (logerror) ends up in error.log.
#   AT=100 SECS=175 ./cycles.sh DBGFILE 'command' ...
cd "$(dirname "$0")"
DBG=$1; shift
python3 serial-bridge.py --log serial.log --idle 600 --char-delay 0.005 "$@" > bridge.out 2>&1 &
BR=$!
sleep 1
MACPLUS_DBG_SCRIPT=$DBG MACPLUS_DBG_AT=${AT:-100} SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
  MACPLUS_IMAGE=../image.bin mame macplus -debug -debugger none -log -window -nomaximize \
  -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -modem null_modem \
  -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle \
  -seconds_to_run ${SECS:-175} -autoboot_script dbgarm.lua > mame.out 2>&1
kill $BR 2>/dev/null
grep -a "\[dbg\]" mame.out
