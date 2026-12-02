#!/bin/bash
# Boot the Classic in MAME and check that BusyBox starts.
# Usage: mame/classic-test.sh [floppy|direct] [image] [emulated seconds] [MAME options...]
set -eu
cd "$(dirname "$0")/.."
mode=${1:-floppy}
case "$mode" in
  floppy)
    image=${2:-floppy/linux-classic-mame.dsk}
    export MACPLUS_NO_KERNEL=1
    ;;
  direct)
    image=${2:-image-classic-mame.bin}
    export MACPLUS_IMAGE="$image" MACPLUS_NO_KERNEL=0
    export MACPLUS_BOOT_AT=${MACPLUS_BOOT_AT:-25}
    ;;
  *) echo "Usage: $0 [floppy|direct] [image] [emulated seconds] [MAME options...]" >&2; exit 2 ;;
esac
seconds=${3:-300}
if [ "$#" -ge 3 ]; then shift 3; else set --; fi
[ -s "$image" ] || { echo "Missing image: $image" >&2; exit 1; }
if [ "$mode" = floppy ]; then set -- -flop1 "$image" "$@"; fi

state=$(mktemp -d)
trap 'rm -rf "$state"' EXIT
export MACPLUS_CONSOLE="$state/console"
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
export SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy}
mame macclasc -rompath "${MAME_ROMPATH:-mame/roms}" -ramsize 4M \
  -video none -sound none -nothrottle -seconds_to_run "$seconds" \
  -cfg_directory "$state/cfg" -nvram_directory "$state/nvram" \
  -snapshot_directory "$state/snap" -autoboot_script mame/classic-test.lua \
  "$@"
tr -d '\r' < "$MACPLUS_CONSOLE" > "$state/output"
cat "$state/output"
grep -Fqx 'Apple Macintosh Classic, 68000 without MMU' "$state/output" &&
  grep -Fqx 'nugget-adb-shell-ok' "$state/output" || {
  echo "Classic did not run the shell command entered through ADB" >&2
  exit 1
}
