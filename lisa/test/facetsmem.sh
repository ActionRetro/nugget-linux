#!/bin/sh
# LISA_TEST=test/facetsmem.sh, run with test/serb-run.sh: Doubles opened and quit, then Facets
# on a fresh start (test/facetsmem.script), the memory before and after out
# on Serial B (test/memsnap.c)
memsnap 30:idle 55:doubles-quit 35:facets &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
