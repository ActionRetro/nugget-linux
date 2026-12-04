#!/bin/sh
# LISA_TEST=test/demo.sh: the desktop at boot, for showing it in MAME, its
# keys from Serial B at 19200 (lisa/demo.sh, lisa/keys.py: what's typed in
# MAME's window or the Mac's terminal) -- MAME's Lisa keyboard gives a key
# each 1.5 s and makes up keys of its own. demokeys turns the console's
# keyboard off and puts Serial B's bytes in its input, for the desktop and
# the shell after it alike. The mouse is the Lisa's own.
stty -F /dev/ttyS1 19200 raw -echo cs8 -cstopb -parenb -crtscts clocal
demokeys &
exec nugdesk
