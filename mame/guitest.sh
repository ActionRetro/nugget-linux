#!/bin/bash
# GUI test in MAME: boot image.bin (./make-floppy.sh mame set: the desktop
# system), run shell commands over the modem port, move/click the mouse and
# take screenshots:
#   MACPLUS_SHOTS=t,t MACPLUS_MOUSE_SCRIPT="T:DX:DY:B ..." ./guitest.sh SECS 'cmd' ...
# Screenshots land in shot-T.png. MACPLUS_MAME_EXTRA: more MAME options
# (e.g. "-hard1 x.hd").
cd "$(dirname "$0")"
rm -f shot-*.pbm shot-*.png fdtest/.reset-done
python3 serial-bridge.py --log serial.log --idle 600 --char-delay ${BRIDGE_CHAR_DELAY:-0.005} "${@:2}" > bridge.out 2>&1 &
BR=$!
sleep 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin \
  mame macplus -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "${MACPLUS_KBD:-}" -ramsize 4M \
  -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle \
  -seconds_to_run "${1:-120}" ${MACPLUS_MAME_EXTRA:-} -autoboot_script guitest.lua > mame.out 2>&1 || true
kill $BR 2>/dev/null || true
grep -E "^\[(gui|shot)\]" mame.out || true
for f in shot-*.pbm; do [ -f "$f" ] && python3 -I pbm2png.py "$f" "${f%.pbm}.png"; done
tr -d '\r' < serial.log
