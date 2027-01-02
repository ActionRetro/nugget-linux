#!/bin/bash
# Run from hda/ by Make. SIZE is the HFS capacity, excluding the map and driver.
set -eu
action=$1
shift
if [[ ! $SIZE =~ ^([1-9][0-9]{0,4})([MmGg]([Ii]?[Bb])?)?$ ]]; then
  echo "Use a whole number of MiB or GiB, e.g. make hda SIZE=128M or SIZE=14G" >&2
  exit 1
fi
mib=${BASH_REMATCH[1]}
case ${BASH_REMATCH[2]} in [Gg]*) mib=$((mib * 1024)) ;; esac
# At 64 GiB a classic HFS allocation block already occupies 1 MiB.
if ((mib < 8 || mib > 65536)); then
  echo "SIZE must be between 8 MiB and 64 GiB" >&2
  exit 1
fi
image=HD00_512.hda
if ((mib % 1024 == 0)); then
  image="HD00_512-$((mib / 1024))GiB.hda"
elif ((mib != 128)); then
  image="HD00_512-${mib}MiB.hda"
fi

if [[ $action == hda && ! -e $image ]]; then
  "$PY" -I -c 'import machfs, PIL' || {
    echo "Install machfs and Pillow as described in README.md" >&2
    exit 1
  }
  if [ ! -f build/system/ready ]; then
    make system
  fi
  # Use the host's temporary filesystem for the sparse HFS volume. This
  # avoids materializing two large files on a Windows drive under WSL.
  work=$(mktemp -d)
  trap 'rm -rf "$work"' EXIT
  tmp=$(mktemp -d build/disk.XXXXXXXX)
  trap 'rm -rf "$work" "$tmp"' EXIT
  bash mkvolume.sh "$work/nugget.dsk" "$mib"
  python3 -I mkhda.py "$work/nugget.dsk" build/system/scsidrvr.bin "$tmp/disk.hda"
  python3 -I check.py "$tmp/disk.hda" --size "$mib"
  # Publish only a complete disk. Never overwrite another concurrent build.
  ln "$tmp/disk.hda" "$image"
  echo "Ready for BlueSCSI: $image"
  exit 0
fi
python3 -I check.py "$image" --size "$mib"
if [ "$action" = test-hda ]; then
  bash tests/persistence.sh "$image" "$@"
fi
