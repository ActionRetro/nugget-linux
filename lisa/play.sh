#!/bin/sh
# Nugget Linux on MAME's Lisa, in a window: the mouse is the Lisa's, at its
# own speed -- but MAME's Lisa keyboard gives a key each 1.5 s (NOTES.md):
# to type, lisa/demo.sh (keys from a Mac terminal, over Serial B).
#   lisa/play.sh          the ProFile as you left it (lisa/build/play.image)
#   lisa/play.sh fresh    a fresh copy of the latest build (make-lisa.sh's)
#   lisa/play.sh full     full screen (fresh full: both); else a 720x546
#                         window (DEMO_SIZE=WxH for another;
#                         DEMO_SMOOTH=1 to smooth a smaller one)
# Anything else is passed to MAME (e.g. -nothrottle to hurry the boot).
# MAME's UI keys (Tab: its menu, Esc: quit) share the keyboard: its
# "UI toggle" key (Scroll Lock by default) gives every key to the Lisa,
# and gives them back. The image is a copy: builds don't touch it.
set -e
cd "$(dirname "$0")/mame"
IMG=../build/play.image
# (sharp, -nofilter; 720 wide, the Lisa's own width, 546 for 4:3)
VIEW="-window -nomaximize -resolution ${DEMO_SIZE:-720x546}"
# (DEMO_SMOOTH=1: smoothed, for a window under 720 wide -- there, sharp
# drops a column in five)
FILTER=-nofilter
[ -n "$DEMO_SMOOTH" ] && FILTER=-filter
while [ "$1" = fresh ] || [ "$1" = full ]; do
	[ "$1" = fresh ] && rm -f "$IMG"
	[ "$1" = full ] && VIEW="-nowindow"
	shift
done
[ -f "$IMG" ] || cp ../build/nugget-lisa.image "$IMG"
LISA_PROFILE=$IMG exec mame lisa210 -rompath ../../mame/roms $VIEW $FILTER \
	-mouse -autoboot_script boot-linux.lua "$@"
