#!/bin/sh
# LISA_TEST=test/brickcap2.sh with LISA_MOUSE=166,196: Bricks playing itself with the
# mouse its own (BRICKS_CAPTEST), the real mouse moving: its frame rate
export BRICKS_CAPTEST=1
NUGDESK_SCRIPT=/etc/desk.script exec nugdesk
