#!/bin/bash
# run.sh [SECS] [t] [gz] (QEMUX: more of qemu's options, "-icount shift=3" say): (t: nugg3t, the /ppc system in its initramfs;
# gz: the kernel gzip'd, as on the card, for boot601's unpacking) the Nugget PowerPC kernel's G3 build (ppc/out/vmlinux-nugg3.bin,
# make-ppc.sh) booted by boot601 in QEMU's g3beige (harness.c); its screen
# to out/qemu.png, the palette Nugget's (userland/nugpal8.h)
set -e
cd "$(dirname "$0")"
H=$PWD
R=$H/../../..
mkdir -p out
docker run --rm -v "$H/..":/boot601:ro -v "$R/mac030/boot":/boot:ro -v "$R/userland":/userland:ro -v "$H/out":/out macplus-ppc bash -c '
  set -e
  bash /boot601/build.sh
  powerpc-linux-gnu-gcc -mcpu=750 -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static -fno-pic \
    -mno-sdata -msoft-float -fno-asynchronous-unwind-tables -I/boot -T /boot601/qemu/harness.ld \
    -Wl,--build-id=none -o /out/harness.elf /boot601/qemu/harness.c'
rm -f out/scr.bin
K=$R/ppc/out/vmlinux-nugg3${2}.bin
[ "$3" = gz ] && { gzip -9 -n -c "$K" > out/k.gz; K=$H/out/k.gz; }
python3 -c "import struct,os,sys; open(sys.argv[2],'wb').write(struct.pack('>I', os.path.getsize(sys.argv[1])))" "$K" out/ksize
( sleep ${1:-25}; echo "info registers"; echo "pmemsave 0x07800000 491520 \"$H/out/scr.bin\""; sleep 1; echo quit ) |
  qemu-system-ppc -M g3beige -m 128 ${QEMUX:-} -bios out/harness.elf -display none -serial none -monitor stdio -nodefaults \
    -device loader,file=out/boot601.bin,addr=0x400000,force-raw=on \
    -device loader,file=$K,addr=0x800000,force-raw=on \
    -device loader,file=out/ksize,addr=0x7FFFF0,force-raw=on > out/qemu.log 2>&1 || true
grep -E "^NIP|^MSR" out/qemu.log | head -2
python3 - "$H/out/scr.bin" "$H/out/qemu.png" "$R/userland/nugpal8.h" <<'PY'
import sys, zlib, struct
d = open(sys.argv[1], "rb").read()
lo = [0x11, 0x22, 0x44, 0x77]
def pal8(i):
    j = i if i < 128 else 255 - i
    if j < 16:
        k, h = (0x55, 0xFF) if j & 8 else (0, 0xAA)
        c = [h if j & 4 else k, h if j & 2 else k, h if j & 1 else k]
        if j == 6: c[1] = 0x55
    elif j < 20: c = [lo[j - 16]] * 3
    else:
        v = j - 20; c = [v // 36 * 51, v // 6 % 6 * 51, v % 6 * 51]
    return bytes(255 - x for x in c) if i != j else bytes(c)
P = [pal8(i) for i in range(256)]
w, h, row = 640, 480, 1024
raw = b"".join(b"\0" + b"".join(P[d[y * row + x]] for x in range(w)) for y in range(h))
def chunk(t, b): return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
open(sys.argv[2], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
PY
echo "$H/out/qemu.png"
