#!/usr/bin/env python3
"""Serial bridge for MAME's Mac Plus modem port.

Listens on 127.0.0.1:PORT for MAME's null modem bitbanger, echoes what the
Mac sends to stdout and a log file, and types a list of commands one at a
time, each after the shell prompt appears.

  serial-bridge.py [--port 6502] [--log serial.log] [--prompt '# ']
                   [--idle 600] [cmd ...]
"""
import argparse
import socket
import sys
import time

ap = argparse.ArgumentParser()
ap.add_argument('--port', type=int, default=6502)
ap.add_argument('--log', default='serial.log')
ap.add_argument('--prompt', default='# ')
ap.add_argument('--idle', type=float, default=600,
                help='give up after this many seconds without output')
ap.add_argument('--char-delay', type=float, default=0.02,
                help='seconds between typed characters')
ap.add_argument('cmds', nargs='*')
a = ap.parse_args()

srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(('127.0.0.1', a.port))
srv.listen(1)
conn, _ = srv.accept()
conn.settimeout(1.0)

log = open(a.log, 'wb')
buf = b''
cmds = list(a.cmds)
last = time.time()
prompt = a.prompt.encode()

while True:
    try:
        data = conn.recv(4096)
        if not data:
            break
        last = time.time()
        log.write(data)
        log.flush()
        sys.stdout.write(data.replace(b'\r', b'').decode('latin-1'))
        sys.stdout.flush()
        buf = (buf + data)[-256:]
    except socket.timeout:
        pass
    if time.time() - last > a.idle:
        break
    if b'press Enter for a shell' in buf:	# (userland/askfirst.c)
        buf = b''
        conn.sendall(b'\r')
        continue
    if buf.rstrip(b' ').endswith(prompt.rstrip(b' ')) and buf.endswith(b' '):
        if not cmds:
            break
        cmd = cmds.pop(0)
        buf = b''
        for ch in (cmd + '\r').encode():
            conn.sendall(bytes([ch]))
            time.sleep(a.char_delay)
conn.close()
