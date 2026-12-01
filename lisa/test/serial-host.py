#!/usr/bin/env python3
"""The far end of test/serial.sh's null modems (MAME: -bitb1
socket.127.0.0.1:5550 -bitb2 socket.127.0.0.1:5551). For each port: wait
for "hello", send 3000 bytes of numbered lines, then keep what comes back
in serial-rxN.bin, and say what it got."""
import socket, sys, threading, time

def payload():
    s = b''.join(b'line %04d abcdefghijklmnopqrstuvwxyz0123456789\n' % i for i in range(100))
    return s[:3000]

def serve(port, n, out):
    ls = socket.socket()
    ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    ls.bind(('127.0.0.1', port))
    ls.listen(1)
    c, _ = ls.accept()
    got = b''
    while b'hello' not in got or not got.endswith(b'\n'):
        d = c.recv(256)
        if not d:
            return
        got += d
    print('[host %d] heard %r' % (n, got[-40:]), flush=True)
    time.sleep(0.5)
    c.sendall(payload())
    print('[host %d] sent 3000 bytes' % n, flush=True)
    back = b''
    c.settimeout(1)
    while True:
        try:
            d = c.recv(4096)
        except socket.timeout:
            continue
        if not d:
            break
        back += d
        open('%s/serial-rx%d.bin' % (out, n), 'wb').write(back)

t0 = time.time()
out = sys.argv[1] if len(sys.argv) > 1 else '.'
for n, port in ((0, 5550), (1, 5551)):
    threading.Thread(target=serve, args=(port, n, out), daemon=True).start()
while True:
    time.sleep(1)
