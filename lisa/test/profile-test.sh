#!/bin/sh
# LISA_TEST=test/profile-test.sh lisa/make-lisa.sh: /dev/profile in MAME
# (with mame/profile.lua). One command at a time: there's little RAM.
# test/profile-check.py checks the image afterwards.
echo "== /dev/profile test"
ls -l /dev/profile
echo -n Nugget-was-here >/tmp/a
dd if=/tmp/a of=/dev/profile bs=1 seek=1000
dd if=/bin/busybox of=/dev/profile bs=512 seek=10 count=2
dd if=/dev/profile of=/tmp/b bs=1 skip=1000 count=15
cat /tmp/b
echo
dd if=/dev/profile of=/tmp/c bs=512 skip=5630 count=4
ls -l /tmp/c
rm /tmp/a /tmp/b /tmp/c
echo "== done"
