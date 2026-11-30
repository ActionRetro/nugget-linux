#!/usr/bin/env python3
"""The text a test script wrote to /dev/profile (from its block 0: ProFile
block 4096), out of the image (argument 1), up to its END line."""
import sys
img = open(sys.argv[1], 'rb').read()
out = b''
for b in range(4096, 4096 + 64):
    out += img[b * 532 + 20:(b + 1) * 532]
print(out.split(b'END')[0].decode(errors='replace'))
