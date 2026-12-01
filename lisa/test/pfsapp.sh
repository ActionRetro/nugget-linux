#!/bin/sh
# LISA_TEST=test/pfsapp.sh: the image's own ProFile files (mklisa.py's: no
# pfs format first): the ProFile opened, Scribble double-clicked there
# (test/pfsapp.script).
pfs ls
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
p=$!
(sleep 170; kill -9 $p 2>/dev/null && echo "nugdesk stopped after 170 s") &
k=$!
wait $p; echo "nugdesk exited: $?"
kill $k 2>/dev/null
