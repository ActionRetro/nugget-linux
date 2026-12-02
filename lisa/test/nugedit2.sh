#!/bin/sh
# LISA_TEST=test/nugedit2.sh: a text file double-clicked opens in NugEdit
# (the ProFile's), and a change then the close box asks "Save changes?"
# (test/nugedit2.script); the screen says (LISA_SHOTS)
echo "A note on the RAM disk, for NugEdit to open." > /tmp/note.txt
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
