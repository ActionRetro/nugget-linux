#!/bin/sh
# LISA_TEST=test/termmove.sh: a terminal full of text moved and resized
# (test/termmove.script), for how long its redrawing takes (shots a second
# apart).
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
p=$!
(sleep 170; kill -9 $p 2>/dev/null) &
wait $p
