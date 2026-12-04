#!/bin/sh
# Nugget Linux on MAME's Lisa, in a window: the mouse is the Lisa's, at its
# own speed -- but MAME's Lisa keyboard gives a key each 1.5 s (NOTES.md):
# to type, lisa/demo.sh (keys from a Mac terminal, over Serial B).
#   lisa/play.sh          the ProFile as you left it (lisa/build/play.image)
#   lisa/play.sh fresh    a fresh copy of the latest build (make-lisa.sh's)
# Anything else is passed to MAME (e.g. -nothrottle to hurry the boot).
# MAME's UI keys (Tab: its menu, Esc: quit) share the keyboard: its
# "UI toggle" key (Scroll Lock by default) gives every key to the Lisa,
# and gives them back. The image is a copy: builds don't touch it.
set -e
cd "$(dirname "$0")/mame"
IMG=../build/play.image
if [ "$1" = fresh ]; then
	shift
	rm -f "$IMG"
fi
[ -f "$IMG" ] || cp ../build/nugget-lisa.image "$IMG"
LISA_PROFILE=$IMG exec mame lisa210 -rompath ../../mame/roms -window -nomaximize \
	-mouse -autoboot_script boot-linux.lua "$@"
