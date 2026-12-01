#!/bin/sh
# LISA_TEST=test/pfs.sh: files on the ProFile (pfs.c): the shell's pfs
# command, then the desktop's ProFile disk (test/pfs.script: a.txt dragged
# from the RAM disk to it). What the shell saw goes onto the ProFile as
# log.txt, for test/pfs-check.py to show from the image after.
L=/tmp/log
{
echo hello ProFile > /tmp/a.txt
pfs format && echo FORMAT-OK
pfs put /tmp/a.txt && pfs mkdir docs && pfs put /bin/fetch docs && echo PUT-OK
pfs ls; pfs ls docs
pfs get docs/fetch /tmp/f && cmp /bin/fetch /tmp/f && echo GET-SAME
pfs mv a.txt docs/b.txt && pfs get docs/b.txt /tmp/b && cat /tmp/b
pfs rm docs/fetch && pfs ls docs && pfs df
pfs put /tmp/nothere; pfs rm nothere; pfs mkdir docs
rm -f /tmp/f /tmp/b
pfs put /bin/fetch && pfs put /apps/Terminal && echo PUT-PROGRAMS
} > $L 2>&1
NUGDESK_SCRIPT=/etc/desk.script nugdesk &
p=$!
(sleep 170; kill -9 $p 2>/dev/null && echo "nugdesk stopped after 170 s") &
k=$!
wait $p; echo "nugdesk exited: $?" >> $L
kill $k 2>/dev/null
{ pfs ls; pfs ls docs; pfs df; ls -a /tmp; dmesg | grep -v '^ \|^Node\|^DMA\|^lowmem\|pages' | tail -12; } >> $L 2>&1
pfs put $L log.txt && echo LOG-SAVED
