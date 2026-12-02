#!/bin/bash
# Usage: bash mame/ensc-test.sh macplus|macclasc [networking image]
set -eu
cd "$(dirname "$0")/.."
board=${1:-}
case "$board" in
  macplus) image=${2:-image.bin}; model=Plus ;;
  macclasc) image=${2:-image-classic-mame-set.bin}; model=Classic ;;
  *) echo "Usage: $0 macplus|macclasc [networking image]" >&2; exit 2 ;;
esac
[ -s "$image" ] || { echo "Missing networking image: $image" >&2; exit 1; }

state=$(mktemp -d)
trap 'rm -rf "$state"' EXIT
export MACPLUS_IMAGE="$image" MACPLUS_CONSOLE="$state/console" MACPLUS_NO_KERNEL=0
export MACPLUS_BOOT_AT=${MACPLUS_BOOT_AT:-25}
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
export SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy}
mame "$board" -rompath "${MAME_ROMPATH:-mame/roms}" -ramsize 4M \
  -video none -sound none -nothrottle -seconds_to_run 210 \
  -cfg_directory "$state/cfg" -nvram_directory "$state/nvram" \
  -snapshot_directory "$state/snap" -autoboot_script mame/ensc-test.lua

tr -d '\r' < "$MACPLUS_CONSOLE" > "$state/output"
cat "$state/output"
grep -Fqx "Apple Macintosh $model, 68000 without MMU" "$state/output"
grep -Fq 'Asante EN/SC at SCSI ID 6, 00:00:94:00:00:02' "$state/output"
grep -Eq '2 packets (transmitted|sent), 2 packets received, 0% packet loss' "$state/output"
grep -Fqx 'nugget-ensc-ok' "$state/output"
