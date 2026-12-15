#!/bin/bash
# run-mame.sh: MAME's Macintosh TV (mactv, 8 MB), for a test or to watch.
#   DISK=file    a SCSI disk image (MAME's -hard: raw, .hd), ID 0
#   SECS=N       quit after N emulated seconds (else it runs till closed)
#   SHOTS=5,10   screenshots then (emulated seconds): OUT/shot-N.png
#   OUT=dir      where they go (default mactv/out)
#   WATCH=1      a window, at real speed (else headless, as fast as it goes)
# The ROMs: mame/roms/mactv.zip and cuda.zip (git-ignored).
set -e
cd "$(dirname "$0")"
M=$PWD
OUT=${OUT:-$M/out}
mkdir -p "$OUT"
rm -rf "$OUT/snap"
A=(-rompath "$M/../mame/roms" -cfg_directory "$(mktemp -d)" -ramsize 8M -window -nomaximize
   -snapshot_directory "$OUT/snap" -snapname "%i" -autoboot_script "$M/shot.lua")
[ -z "$DISK" ] || A+=(-hard "$DISK")
[ -z "$SECS" ] || A+=(-seconds_to_run "$SECS")
if [ -z "$WATCH" ]; then
  export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
  A+=(-video none -sound none -nothrottle)
fi
MACTV_SHOTS=$SHOTS mame mactv "${A[@]}" > "$OUT/mame.log" 2>&1 || true
# (MAME numbers its snapshots; named by the times asked for, in order)
i=0
for t in ${SHOTS//,/ }; do
  f=$(printf "%s/snap/%04d.png" "$OUT" $i)
  [ -f "$f" ] && mv "$f" "$OUT/shot-$t.png"
  i=$((i + 1))
done
tail -2 "$OUT/mame.log"
