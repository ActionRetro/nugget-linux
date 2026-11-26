#!/bin/bash
# Time `fetch` drawn on the framebuffer console (tty1) in MAME, via the serial shell.
T='read u _ </proc/uptime; echo T=$u'
(python3 serial-bridge.py --log serial.log --idle 300 --char-delay 0.005 "$T; fetch >/dev/tty1; $T" "$T; fetch >/dev/null; $T" > bridge.out 2>&1 &)
sleep 2
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin mame macplus -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle -seconds_to_run ${SECS:-600} -autoboot_script ${LUA:-boot-linux.lua} > mame.out 2>&1
pkill -f serial-bridge.py
tr -d '\r' < serial.log | grep "T="
