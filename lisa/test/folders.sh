#!/bin/sh
# LISA_TEST=test/folders.sh: the paint program's Open and Save As in a
# ProFile folder (test/folders.script): a picture in Pictures opened, then
# saved there under a new name; test/pfs-check.py shows the ProFile after
{
printf 'P4\n64 32\n' > /tmp/pic.pbm
i=0
while [ $i -lt 32 ]; do
  if [ $((i / 8 % 2)) = 0 ]; then printf '\377\000\377\000\377\000\377\000'
  else printf '\000\377\000\377\000\377\000\377'; fi >> /tmp/pic.pbm
  i=$((i + 1))
done
pfs mkdir Pictures; pfs put /tmp/pic.pbm Pictures && pfs mv Pictures/pic.pbm Pictures/checks.pbm
rm /tmp/pic.pbm
} > /dev/null 2>&1
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
