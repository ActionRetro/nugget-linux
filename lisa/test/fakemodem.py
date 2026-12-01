#!/usr/bin/env python3
"""A stand-in for TheOldNet's WiFi modem (its firmware, as read from
theoldnet_serial_wifi_modem.ino), on the far end of MAME's null modem
(-bitb1 socket.127.0.0.1:PORT). Command mode: AT commands ended by CR,
echoed while E1 (as it starts), results as "\\r\\nOK\\r\\n"; ATDThost:port
makes a real TCP connection ("\\r\\nCONNECT 9600\\r\\n"), and data passes
both ways until the far end closes ("\\r\\nNO CARRIER (00:00:01)\\r\\n") or
+++ with a second's quiet either side (then OK; ATH hangs up). Speeds
aren't modelled (the null modem's rate is the line's).

  fakemodem.py [--port 5550] [--log FILE]
"""
import argparse, select, socket, time

ap = argparse.ArgumentParser()
ap.add_argument('--port', type=int, default=5550)
ap.add_argument('--log', default=None)
a = ap.parse_args()
log = open(a.log, 'w') if a.log else None

def note(s):
    if log:
        log.write('%.2f %s\n' % (time.time(), s))
        log.flush()

srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(('127.0.0.1', a.port))
srv.listen(1)
ser, _ = srv.accept()
note('MAME connected')

echo, verbose, telnet = True, True, False
cmd = b''
tcp = None
cmdmode = True        # (False: data passes)
connected_at = 0
last_in = time.time()
plus = 0              # +++ seen after quiet
plus_at = 0

def result(s):
    ser.sendall(b'\r\n' + s.encode() + b'\r\n')
    note('-> ' + s)

def hang_up():
    global tcp, cmdmode
    cmdmode = True
    if tcp:
        tcp.close()
        tcp = None
    t = int(time.time() - connected_at)
    result('NO CARRIER (%02d:%02d:%02d)' % (t // 3600, t // 60 % 60, t % 60))

def command(c):
    global echo, verbose, telnet, tcp, connected_at, cmdmode
    note('<- ' + c)
    u = c.upper()
    if not u.startswith('AT'):
        return
    u, c = u[2:], c[2:]
    if u == '':
        result('OK')
    elif u in ('E0', 'E1'):
        echo = u == 'E1'; result('OK')
    elif u in ('V0', 'V1'):
        verbose = u == 'V1'; result('OK')
    elif u in ('NET0', 'NET1'):
        telnet = u == 'NET1'; result('OK')
    elif u == 'I':
        for l in ('WIFI STATUS: CONNECTED (fake)', 'SSID.......: test', 'IP ADDRESS.: 127.0.0.1'):
            ser.sendall(l.encode() + b'\r\n')
        result('OK')
    elif u == 'H':
        hang_up()
    elif u[:2] in ('DT', 'DP', 'DI'):
        host = c[2:]
        port = 23
        if ':' in host:
            host, port = host.rsplit(':', 1)
            port = int(port)
        try:
            tcp = socket.create_connection((host, port), timeout=10)
            tcp.settimeout(None)
            connected_at = time.time()
            cmdmode = False
            result('CONNECT 9600')
        except OSError as e:
            note('dial failed: %s' % e)
            result('NO ANSWER')
    elif u.startswith('$SB=') or u.startswith('&W') or u.startswith('&K'):
        result('OK')
    else:
        result('ERROR')

while True:
    socks = [ser] + ([tcp] if tcp else [])
    r, _, _ = select.select(socks, [], [], 0.1)
    now = time.time()
    if plus == 3 and now - plus_at >= 1.0:      # +++ and a second's quiet
        plus = 0
        note('+++: command mode')
        cmdmode = True
        result('OK')
    if ser in r:
        d = ser.recv(4096)
        if not d:
            break
        if not cmdmode:
            # data mode: watch for +++ after a second's quiet
            if d == b'+' * len(d) and (plus or now - last_in >= 1.0) and plus + len(d) <= 3:
                plus += len(d)
                plus_at = now
            else:
                if plus:
                    tcp.sendall(b'+' * plus)
                    plus = 0
                tcp.sendall(d)
        else:
            for ch in d:
                b = bytes([ch])
                if echo:
                    ser.sendall(b)
                if b == b'\r':
                    command(cmd.decode('latin1').strip())
                    cmd = b''
                elif b != b'\n':
                    cmd += b
        last_in = now
    if tcp is not None and tcp in r:
        try:
            d = tcp.recv(4096)
        except OSError:
            d = b''
        if not d:
            note('far end closed')
            hang_up()
        else:
            ser.sendall(d)
