#!/usr/bin/env python3
"""
mkboot.py BOOTER.bin VMLINUX.bin STEXT END OUT: the boot program for the
NeXT's ROM -- the booter (next/boot/boot.S, linked at 0x07000000) with the
kernel after it (objcopy's binary of vmlinux, from _stext), the booter's
header filled in ("NUGB", then the kernel's offset, size, _stext and _end).
next/mkdisk.py wraps OUT as the disk's a.out.
"""
import struct
import sys

booter, kernel, stext, end, out = sys.argv[1:6]
b = bytearray(open(booter, 'rb').read())
k = open(kernel, 'rb').read()
at = b.find(b'NUGB')
assert at > 0, 'no NUGB header in the booter'
off = (len(b) + 4095) & ~4095		# (the kernel on a page of its own)
b += b'\0' * (off - len(b))
struct.pack_into('>IIII', b, at + 4, off, len(k), int(stext, 0), int(end, 0))
open(out, 'wb').write(bytes(b) + k)
print('%s: booter %d bytes, kernel %d bytes at %d (_stext 0x%x, _end 0x%x)'
      % (out, at, len(k), off, int(stext, 0), int(end, 0)))
