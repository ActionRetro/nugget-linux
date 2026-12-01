#!/bin/sh
# LISA_TEST=test/doubles.sh: Doubles, played a little; the desktop, driven by a script (test/doubles.script:
# MAME's mouse can't be moved from Lua), then back to the shell; stopped
# after 70 s if it hasn't quit. Memory before and after, with the shell's
# own read and echo (there may be no room to start a program).
mem() { n=0; while read l && [ $n -lt 2 ]; do echo "$1 $l"; n=$((n+1)); done </proc/meminfo
	while read l; do echo "$1 $l"; done </proc/buddyinfo; }
mem before
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
p=$!
# (one sleep: each program started costs the Lisa ~1.5 s)
(sleep 170; kill -9 $p 2>/dev/null && echo "nugdesk stopped after 75 s") &
k=$!
wait $p; echo "nugdesk exited: $?"
kill $k 2>/dev/null
mem after
