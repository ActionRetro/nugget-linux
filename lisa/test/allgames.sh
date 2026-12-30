#!/bin/sh
# LISA_TEST=test/allgames.sh: the games in the ProFile's Games opened in
# turn (Doubles, Facets, Landmine, LisaQuest, Solitaire, then Chuck-a Puck
# after them all) and quit, a failure's alert clicked away
# (test/allgames.script); the screen says (LISA_SHOTS), the memory goes
# out on Serial B at each of the last three (test/serb-run.sh, test/memsnap.c)
memsnap 175:pre-lq 40:lq 50:sol 55:chuck &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
