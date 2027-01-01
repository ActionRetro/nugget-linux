#!/bin/bash
# Runs in the macplus-build container: the apps and games for the Amiga's
# second floppy, in amiga/build/apps (mkapps.py makes the disk).
set -e
A=/amiga/build/apps N=/userland/nugapp
rm -rf $A && mkdir -p $A/Applications $A/Games
/userland/nugdesk-fonts.sh /tmp
python3 $N/mknugedit.py /userland/nugdesk.c /tmp/nugedit.c
app() {	# DIR/NAME SOURCES...
  local out=$1; shift
  CFLAGS="-DAMIGA -I/tmp" $N/build-app.sh "$A/$out" "$@"
}
STACK=6144 app Applications/Scribble $N/scribble.c
STACK=6144 app Applications/NugEdit /tmp/nugedit.c
app Applications/Calculator $N/calculator.c
app Applications/Wallpaper $N/wallpaper.c
app Applications/Settings $N/settings.c
app Games/Landmine $N/landmine.c
app Games/Doubles $N/doubles.c $N/rowblit.S
app Games/Solitaire $N/solitaire.c $N/rowblit.S
app Games/Bricks $N/bricks.c
app Games/Facets $N/facets.c
app Games/LisaQuest $N/lisaquest.c
app Games/Bubbles $N/bubbles.c
app "Games/Chuck-a Puck" $N/chuckapuck.c $N/puckspan.S
ls -l $A/* | awk '{s+=$5} END {print "apps: " int(s/1024) " KB"}'
