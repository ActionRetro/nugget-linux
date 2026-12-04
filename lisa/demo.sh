#!/bin/bash
# Nugget Linux on MAME's Lisa, to show in a screencast: the desktop comes
# up by itself, the mouse is the Lisa's (MAME captures it: click in its
# window), and what's typed in MAME's window -- or in this terminal -- goes
# to the Lisa over Serial B (mame/mackeys.lua, keys.py), since MAME's Lisa
# keyboard only manages a key every 1.5 s.
#   lisa/demo.sh          run (its ProFile as you left it: build/demo.image)
#   lisa/demo.sh fresh    run from a fresh copy of the demo build
#   lisa/demo.sh full     full screen (with fresh too: fresh full); else a
#                         720x546 window (DEMO_SIZE=WxH for another;
#                         DEMO_SMOOTH=1 to smooth a smaller one)
#   lisa/demo.sh build    make the demo build (test/demo.sh's) from the
#                         tree as it is; the normal image is made again after
# Needs the MAME built with lisa/mame-serial.patch (NOTES.md: its serial
# ports): ../mame-src/lisa. Anything else is passed to MAME.
set -e
cd "$(dirname "$0")"
M=$PWD/../mame-src/lisa
[ -x "$M" ] || { echo "demo.sh: needs $M (lisa/NOTES.md, \"The serial ports\")"; exit 1; }
if [ "$1" = build ]; then
	(cd .. && LISA_TEST=test/demo.sh ./lisa/make-lisa.sh >/dev/null && \
	 cp lisa/build/nugget-lisa.image lisa/build/demo-base.image && ./lisa/make-lisa.sh >/dev/null)
	rm -f build/demo.image
	echo "demo.sh: built build/demo-base.image"
	exit 0
fi
[ -f build/demo-base.image ] || { echo "demo.sh: run lisa/demo.sh build first"; exit 1; }
# (the Lisa's pixels kept sharp, -nofilter: scaled up, not smoothed. 720
# wide, its own width: a column a pixel, none doubled -- and 546, 4:3)
VIEW="-window -nomaximize -resolution ${DEMO_SIZE:-720x546}"
# (DEMO_SMOOTH=1: smoothed, for a window under 720 wide -- there, sharp
# drops a column in five)
FILTER=-nofilter
[ -n "$DEMO_SMOOTH" ] && FILTER=-filter
while [ "$1" = fresh ] || [ "$1" = full ]; do
	[ "$1" = fresh ] && rm -f build/demo.image
	[ "$1" = full ] && VIEW="-nowindow"
	shift
done
[ -f build/demo.image ] || cp build/demo-base.image build/demo.image
CFG=$(mktemp -d)
cp test/serial-cfg/lisa210.cfg "$CFG/"	# (Serial B at 19200; MAME rewrites it)
: > "$CFG/keys"				# (mackeys.lua's typing, for keys.py)
echo "demo.sh: MAME's mouse seen moving, each second: $CFG/mouse.log"
# (MAME in a window can ignore a plain kill: a second later, -9. CFG kept:
# its mouse.log, for after)
trap 'kill $P 2>/dev/null; sleep 1; kill -9 $P 2>/dev/null' EXIT
# MAME in the background, a second after keys.py starts listening for it;
# keys.py in front, where the typing is
(sleep 1; cd mame && exec env LISA_PROFILE=../build/demo.image LISA_KEYS_FILE="$CFG/keys" \
	LISA_MOUSE_LOG="$CFG/mouse.log" LISA_HOSTMOUSE=1 "$M" lisa210 \
	-rompath ../../mame/roms $VIEW $FILTER -mouse -cfg_directory "$CFG" \
	-autoboot_script boot-linux.lua -serial_b null_modem \
	-bitb1 socket.127.0.0.1:5551 "$@" >"$CFG/mame.log" 2>&1) &
P=$!
python3 -I keys.py "$CFG/keys"
