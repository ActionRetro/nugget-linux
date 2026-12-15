#!/bin/bash
# run-previous.sh: Previous (the NeXT emulator, next/previous, patched:
# patches/previous-nugget.patch) as the user's NeXTstation Color, for a test
# or to watch.
#   SECONDS_=N   quit after N emulated seconds (else it runs till closed)
#   SHOTS=5,10   screenshots then (emulated seconds), into OUT/shot-5.png...
#   OUT=dir      where the screenshots and serial.txt (channel A; .b: B) go
#   DISK=file    a SCSI disk image, target 0 (BOOT=scsi boots it)
#   BOOT=rom|scsi|net
#   IN=file      typed on serial port A (a line "@N": wait till N seconds)
#   KEYS=file    typed on the NeXT's keyboard (the same form)
#   GRAY=1       a NeXTstation (2-bit gray), not the Color
#   NET=tp|thin  the Ethernet plugged in (SLIRP: 10.0.2.15, router .2, DNS .3)
#   HEADLESS=1   no window (SDL's dummy video)
# Its own settings folder (a test's HOME), never the user's Previous's.
set -e
cd "$(dirname "$0")"
N=$PWD
OUT=${OUT:-$N/out}
mkdir -p "$OUT" "$OUT/home"
export HOME="$OUT/home"
export NUGGET_MACHINE=$([ -n "$GRAY" ] && echo station || echo station-color)
export NUGGET_ROM=$N/rom/Rev_2.5_v66.BIN
export NUGGET_SERIAL=$OUT/serial.txt
export NUGGET_SHOTDIR=$OUT
[ -z "$SHOTS" ] || export NUGGET_SHOTS=$SHOTS
[ -z "$SECONDS_" ] || export NUGGET_SECONDS=$SECONDS_
[ -z "$KEYS" ] || export NUGGET_KEYS=$(cd "$(dirname "$KEYS")" && pwd)/$(basename "$KEYS")
[ -z "$IN" ] || export NUGGET_SERIAL_IN=$(cd "$(dirname "$IN")" && pwd)/$(basename "$IN")
[ -z "$DISK" ] || export NUGGET_DISK=$(cd "$(dirname "$DISK")" && pwd)/$(basename "$DISK")
export NUGGET_BOOT=${BOOT:-rom}
[ -z "$NET" ] || export NUGGET_NET=$NET
[ -n "$SLOWSCSI" ] || export NUGGET_FASTSCSI=1	# (SLOWSCSI=1: Previous's own pace, 160 KB/s)
[ -z "$HEADLESS" ] || export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
exec "$N/previous/src/build/src/Previous.app/Contents/MacOS/Previous"
