#!/bin/sh
# LISA_TEST=test/execprof.sh: BusyBox started over and over (busybox true,
# 300 times), for mame/prof.lua to sample (nothing else running)
sleep 20
n=0
while [ $n -lt 300 ]; do busybox true; n=$((n + 1)); done
echo END > /dev/profile
