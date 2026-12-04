#!/bin/sh
# LISA_TEST=test/swapturns.sh, run with test/serb-run.sh: Calculator,
# Bubbles and Bricks opened, then Calculator and Bubbles brought to the
# front by turns (test/swapturns.script), each time back from swap and
# others out; /proc/lisaswap (KB written, kept, read; ms out, in) and the
# memory at each step on Serial B (test/memsnap.c). With lisa_keep=0 on the
# kernel's command line, read-only code's copy in swap isn't kept: compare.
memsnap 30:idle 95:three 45:calc1 30:bub1 25:calc2 30:bub2 25:calc3 30:bub3 &
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
