#!/bin/sh
# LISA_TEST=test/sdk.sh: an app of the desktop's own (the SDK's Scribble,
# in /apps for this test): started from the Apps menu, drawn in, typed in,
# resized, closed; then a copy run from the ProFile (test/sdk.script).
pfs format && pfs put /apps/Scribble
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
p=$!
(sleep 170; kill -9 $p 2>/dev/null && echo "nugdesk stopped after 170 s") &
k=$!
wait $p; echo "nugdesk exited: $?"
ps
kill $k 2>/dev/null
