#!/usr/bin/env python3
"""The Lisa's keyboard for lisa/demo.sh: what's typed -- in MAME's window
(mame/mackeys.lua writes it to the file given, argument 1) or in this
terminal -- goes to MAME's Serial B (its socket: MAME connects to
127.0.0.1:5551), where test/demo.sh's desktop reads its keys. Arrows, Return, Delete and
Escape come as the Lisa's console sends them; Control-letters are the
Command keys (Command-Q: Control-Q). Control-] ends it (and MAME)."""
import os, select, socket, sys, termios, tty

ls = socket.socket()
ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
ls.bind(('127.0.0.1', 5551))
ls.listen(1)
print('keys: waiting for MAME...', flush=True)
c, _ = ls.accept()
print('keys: connected. Type here: it goes to the Lisa. Control-] ends.\r', flush=True)
kf = open(sys.argv[1], 'rb') if len(sys.argv) > 1 else None
fd = sys.stdin.fileno()
old = termios.tcgetattr(fd)
tty.setraw(fd)
try:
    while True:
        r, _, _ = select.select([fd, c], [], [], 0.02)
        if c in r:
            if not c.recv(4096):		# (MAME's gone)
                break
        if fd in r:
            d = os.read(fd, 64)
            if not d or b'\x1d' in d:	# Control-]
                break
            c.sendall(d)
        if kf:				# (what MAME's window had typed)
            d = kf.read()
            if d:
                c.sendall(d)
finally:
    termios.tcsetattr(fd, termios.TCSADRAIN, old)
    print()
