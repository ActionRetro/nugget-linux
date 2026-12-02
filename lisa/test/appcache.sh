#!/bin/sh
# LISA_TEST=test/appcache.sh: a ProFile app kept on the RAM disk after it quits:
# the paint program opened, closed, opened again (sooner), then a picture
# opened in a second of it beside the first (test/appcache.script)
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
