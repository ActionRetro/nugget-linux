#!/bin/bash
# Verify the copy in the guest, then compare again after eject and reload.
# GCR uses blank flux media to exercise formatting and preserve track data.
# HD uses raw sector media, which is also compared byte for byte on the host.
set -eu
cd "$(dirname "$0")/.."
mode=${1:-hd}
case "$mode" in
  gcr|hd|hd-repair) ;;
  *) echo "Usage: $0 [gcr|hd|hd-repair] [emulated seconds]" >&2; exit 2 ;;
esac
state=$(mktemp -d)
trap 'rm -rf "$state"' EXIT
export MACPLUS_IMAGE="$PWD/image-classic-mame.bin" MACPLUS_CONSOLE="$state/console"
export MACPLUS_NO_KERNEL=0 MACPLUS_BOOT_AT=${MACPLUS_BOOT_AT:-25}
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
export SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy}
export NUGGET_TEST_SOURCE="$state/source.dsk"
export NUGGET_TEST_TARGET="$state/target.dsk"
if [ "$mode" = gcr ]; then NUGGET_TEST_TARGET="$state/target.mfi"; fi
python3 -I - "$mode" "$NUGGET_TEST_SOURCE" "$NUGGET_TEST_TARGET" <<'PY'
from pathlib import Path
import struct
import sys

mode, source, target = sys.argv[1:]
sectors = 1600 if mode == 'gcr' else 2880
data = b''.join(
    ((f'block {block:04d} '.encode()) * 48)[:512] for block in range(sectors))
Path(source).write_bytes(data)
if mode == 'hd':
    Path(target).write_bytes(bytes(len(data)))
elif mode == 'hd-repair':
    # Match both ends of the source, with one damaged byte to repair.
    damaged = bytearray(data)
    damaged[len(damaged) // 2] ^= 1
    Path(target).write_bytes(damaged)
else:
    # MFI header and one empty track entry per cylinder and head.
    header = b'MAMEFLOPPYIMAGE\0' + struct.pack('<II4s4s', 80, 2, b'35  ', b'DSDD')
    Path(target).write_bytes(header + bytes(80 * 2 * 16))
PY
mame macclasc -rompath "${MAME_ROMPATH:-mame/roms}" -ramsize 4M \
  -video none -sound none -nothrottle -seconds_to_run "${2:-1900}" \
  -cfg_directory "$state/cfg" -nvram_directory "$state/nvram" \
  -snapshot_directory "$state/snap" -autoboot_script mame/classic-floppy-test.lua
tr -d '\r' < "$MACPLUS_CONSOLE" > "$state/output"
cat "$state/output"
grep -Fqx clone-reopened "$state/output"
if [ "$mode" != gcr ]; then cmp "$NUGGET_TEST_SOURCE" "$NUGGET_TEST_TARGET"; fi
