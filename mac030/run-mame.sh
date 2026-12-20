#!/bin/bash
# run-mame.sh: a 68030 Mac in MAME, for a test or to watch.
#   MACHINE=m    macse30 (the default), maclc2 (the Mac TV's stand-in: MAME's
#                own mactv fails its startup test), mactv
#   RAM=8M       its memory
#   DISK=file    a SCSI disk image (MAME's -hard: raw, .hd), ID 0
#   FLOP=file    a floppy in the internal drive (MAME's -flop1: .dsk, 800K)
#   FLOPAT="t:file"  one put in at t seconds (the ROM ejects one it can't start from)
#   SECS=N       quit after N emulated seconds (else it runs till closed)
#   SHOTS=5,10   screenshots then (emulated seconds): OUT/shot-N.png
#   WAV=f.wav    the sound, recorded
#   OUT=dir      where they go (default mac030/out)
#   KEYS="t:text;..."  typed at those emulated seconds (\r Return)
#   MOUSE="t:dx:dy:b;..."  the ADB mouse moved (and its button) at those seconds:
#                the kernel's way, as a hand's (NUGDESK_SCRIPT moves the pointer alone)
#   WATCH=1      a window, at real speed (else headless, as fast as it goes)
# The ROMs: mame/roms (git-ignored): macse30.zip and adbmodem.zip;
# maclc2.zip, egret.zip; mactv.zip, cuda.zip.
set -e
cd "$(dirname "$0")"
M=$PWD
OUT=${OUT:-$M/out}
mkdir -p "$OUT"
rm -rf "$OUT/snap"
A=(-rompath "$M/../mame/roms" -cfg_directory "$(mktemp -d)" -ramsize "${RAM:-8M}" -window -nomaximize
   -snapshot_directory "$OUT/snap" -snapname "%i" -autoboot_script "$M/shot.lua")
[ -z "$DISK" ] || A+=(-hard "$DISK")
[ -z "$FLOP" ] || A+=(-flop1 "$FLOP")
[ -z "$SECS" ] || A+=(-seconds_to_run "$SECS")
[ -z "$WAV" ] || A+=(-wavwrite "$WAV")
if [ -z "$WATCH" ]; then
  export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
  A+=(-video none -sound none -nothrottle)
fi
MAC030_MOUSE=$MOUSE MAC030_FLOP=$FLOPAT MAC030_KEYS=$KEYS MAC030_SHOTS=$SHOTS mame "${MACHINE:-macse30}" "${A[@]}" > "$OUT/mame.log" 2>&1 || true
# (MAME numbers its snapshots; named by the times asked for, in order)
i=0
for t in ${SHOTS//,/ }; do
  f=$(printf "%s/snap/%04d.png" "$OUT" $i)
  [ -f "$f" ] && mv "$f" "$OUT/shot-$t.png"
  i=$((i + 1))
done
tail -2 "$OUT/mame.log"
