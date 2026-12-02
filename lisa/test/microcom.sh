#!/bin/sh
# LISA_TEST=test/microcom.sh: microcom on Serial A, for mame/keys.lua to
# type into (test/keys-run.sh logs what reaches the other end)
sleep 5
exec microcom -s 9600 /dev/ttyS0
