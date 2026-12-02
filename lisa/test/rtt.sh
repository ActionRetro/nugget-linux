#!/bin/sh
# LISA_TEST=test/rtt.sh: round trips between two processes, as the SDK's
# app and desktop make them (test/rtt.c), on the screen: select, poll
# and a blocking read, twice each
sleep 3
rtt; rtt p; rtt r; rtt; rtt p; rtt r
exec sh
