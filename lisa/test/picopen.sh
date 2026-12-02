#!/bin/sh
# LISA_TEST=test/picopen.sh: pictures (.pbm) opened from the desktop, in the
# paint program, from the ProFile and from the RAM disk; its icon in the
# Applications folder (test/picopen.script); the screen says (LISA_SHOTS)
{
printf 'P4\n64 32\n' > /tmp/pic.pbm
i=0
while [ $i -lt 32 ]; do
  if [ $((i / 8 % 2)) = 0 ]; then printf '\377\000\377\000\377\000\377\000'
  else printf '\000\377\000\377\000\377\000\377'; fi >> /tmp/pic.pbm
  i=$((i + 1))
done
pfs rm checks.pbm; pfs put /tmp/pic.pbm && pfs mv pic.pbm checks.pbm && pfs ls
} > /dev/null 2>&1
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
