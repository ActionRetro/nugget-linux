#!/bin/bash
# run.sh: the card test in QEMU's g3beige (harness.c), its screen to
# out/qemu.png. Builds the test and the harness in macplus-ppc first.
set -e
cd "$(dirname "$0")"
H=$PWD
R=$H/../../..
mkdir -p out
docker run --rm -e CTFLAGS=${FAULT:+-DCT_FAULTTEST} -v "$H/..":/cardtest:ro -v "$R/mac030/boot":/boot:ro -v "$H/out":/out macplus-ppc bash -c '
  set -e
  bash /cardtest/build.sh
  C=powerpc-linux-gnu-
  ${C}gcc -mcpu=750 -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static -fno-pic -mno-sdata \
    -msoft-float -fno-asynchronous-unwind-tables -I/boot -T /cardtest/qemu/harness.ld -Wl,--build-id=none \
    -o /out/harness.elf /cardtest/qemu/harness.c
  python3 - <<PY
import re
s = open("/boot/font8x16.h").read()
b = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", s[s.index("{"):]))
assert len(b) == 4096
open("/out/font.bin", "wb").write(b)
PY'
rm -f out/scr.bin
( sleep ${SECS:-4}; echo "info registers"; echo "pmemsave 0x01000000 307200 \"$H/out/scr.bin\""; sleep 1; echo quit ) |
  qemu-system-ppc -M g3beige -m 64 -bios out/harness.elf -display none -serial none -monitor stdio -nodefaults \
    -device loader,file=out/cardtest.bin,addr=0x400000,force-raw=on \
    -device loader,file=out/font.bin,addr=0x310000,force-raw=on > out/qemu.log 2>&1 || true
grep -E "^NIP|^MSR|SRR0" out/qemu.log | head -3
python3 - "$H/out/scr.bin" "$H/out/qemu.png" <<'PY'
import sys, zlib, struct
d = open(sys.argv[1], "rb").read()
w, h = 640, 480
raw = b"".join(b"\0" + bytes(0 if d[y * w + x] else 255 for x in range(w)) for y in range(h))
def chunk(t, b): return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
open(sys.argv[2], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
PY
echo "out/qemu.png"
