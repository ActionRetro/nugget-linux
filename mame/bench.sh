#!/bin/bash
# CPU benchmark in MAME over the serial shell: a 1000-iteration hush loop,
# fetch >/dev/null, and 5 execs of /bin/true. Prints elapsed emulated seconds.
T='read u _ </proc/uptime; echo T=$u'
(python3 serial-bridge.py --log serial.log --idle 300 --char-delay 0.005 \
  "$T; i=0; while [ \$i -lt 1000 ]; do i=\$((i+1)); done; $T; fetch >/dev/null; $T; true; /bin/true; /bin/true; /bin/true; /bin/true; /bin/true; $T" > bridge.out 2>&1 &)
sleep 2
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin mame macplus -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle -seconds_to_run ${SECS:-400} -autoboot_script ${LUA:-boot-linux.lua} > mame.out 2>&1
pkill -f serial-bridge.py
tr -d '\r' < serial.log | grep "^T=" | awk -F= 'NR>1{printf "%s %.2f s\n", (NR==2?"loop ":NR==3?"fetch":"5exec"), $2-p} {p=$2}'
