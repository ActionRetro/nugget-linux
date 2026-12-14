#!/bin/bash
# Two cold boots of a compact Mac. Type on its keyboard, then check
# the file via the modem port so a command echoed on screen can't pass.
#   make test-hda [MACS=macse]
set -eu
here=$(cd "$(dirname "$0")/../../mame" && pwd)
probe="$here/../hda/tests/high_block.py"
disk=$1
shift
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
case $disk in /*) ;; *) disk="$PWD/$disk" ;; esac
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_NO_KERNEL=1

boot() {
  local log="$tmp/$1"
  # Put the drive on ID 0, as on the BlueSCSI, instead of MAME's usual 6.
  # Post Return separately from the long line (ADB can miss the final
  # keystroke). Allow key-up before disk transfers mask interrupts.
  local command="sleep 1; hmount /dev/hd0 && $2 && humount && halt"
  MACPLUS_KEYS="120:$command|150:\n|160:\n|170:\n" MACPLUS_CONSOLE="$log.serial" \
    "${MAME:-mame}" "$model" -ramsize 4M -rompath "${MAME_ROMS:-roms}" \
    -cfg_directory "$tmp/cfg" -nvram_directory "$tmp/nvram" -snapshot_directory "$tmp/snap" \
    -scsi:6 "" -scsi:0 harddisk -hard "$drive" -autoboot_script boot-linux.lua \
    -window -video none -sound none -nothrottle -skip_gameinfo -seconds_to_run 205 \
    > "$log.mame" 2>&1 || { cat "$log.mame" >&2; exit 1; }
  tr -d '\r' < "$log.serial" > "$log.txt"
  if ! grep -Fq 'nugget.boot=hd0' "$log.txt" || ! grep -Fq 'System halted' "$log.txt"; then
    cat "$log.mame" "$log.txt" >&2
    echo "$model $1 boot did not reach a clean halt" >&2
    exit 1
  fi
}

copy_disk() {
  case $(uname -s) in
    Linux) cp --sparse=always "$1" "$2" ;;
    *) cp "$1" "$2" ;;
  esac
  chmod u+w "$2"
}

cd "$here"
[ "$#" -gt 0 ] || { echo "Specify a MAME model" >&2; exit 1; }
for model do
  case $model in
    macplus|macse|macclasc) ;;
    *) echo "Unsupported compact Mac: $model" >&2; exit 1 ;;
  esac
done
source_disk=$disk
bytes=$(wc -c < "$disk")
drive="$tmp/test.hd"
if ((bytes > 2147483648)); then
  # Exercise addressing above the signed 32-bit limit. Small volumes get
  # normal allocation (growing their catalog can use the last block first).
  source_disk="$tmp/base.hd"
  copy_disk "$disk" "$source_disk"
  offset=$(python3 -I "$probe" "$source_disk")
fi
if ((bytes > 4294967296)); then
  # MAME 0.276 multiplies LBA by sector size in 32 bits for raw images.
  # Its CHD backend uses 64-bit addresses. Convert once, with exact geometry.
  echo "Preparing a writable CHD for MAME (the BlueSCSI image stays raw)"
  "${CHDMAN:-chdman}" createhd -i "$source_disk" -o "$tmp/base.chd" \
    -c none -hs 65536 -chs "$((bytes / 16384)),1,32" -np 4
  source_disk="$tmp/base.chd"
  drive="$tmp/test.chd"
fi
for model do
  copy_disk "$source_disk" "$drive"
  token="nugget-$$-$RANDOM"
  echo "Testing $model (4 MB, SCSI ID 0)"
  boot write "echo $token >/tmp/save && hcopy -r /tmp/save :documents:hd-test"
  if ((bytes > 2147483648)); then
    if [[ $drive == *.chd ]]; then
      "${CHDMAN:-chdman}" extracthd -i "$drive" -isb "$offset" -ib 512 \
        -o "$tmp/sector" -f >/dev/null
      python3 -I "$probe" "$tmp/sector" 0 "$token"
    else
      python3 -I "$probe" "$drive" "$offset" "$token"
    fi
    echo "Verified the saved file at byte $offset"
  fi
  boot read 'hcopy -r :documents:hd-test /tmp/read && cat /tmp/read >/dev/ttyS0'
  if ! grep -Fxq "$token" "$tmp/read.txt"; then
    cat "$tmp/read.txt" >&2
    echo "$model did not read back the file saved on the first boot" >&2
    exit 1
  fi
  echo "$model passed both SCSI boots and the HFS write/read check"
done
