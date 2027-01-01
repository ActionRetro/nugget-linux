#!/usr/bin/env python3
"""
Drive FS-UAE from a script, on a screen of its own (Xvfb in a container:
nothing on the desktop), its serial port on a pty.

  emu.py [options] [COMMAND...]     commands from the arguments, or -f FILE, a line each

  expect TEXT [SECS]    wait for TEXT on the serial port (default 120 s)
  send TEXT             to the serial port (\\n as in C)
  type TEXT             on the Amiga's keyboard (\\n Return)
  key NAME...           keys by X's names (Up, F1, ctrl+c)
  keydown/keyup NAME
  move DX DY            the mouse, in the Amiga's pixels
  down / up / click     its button (rdown, rup, rclick: the right one)
  sleep SECS
  shot FILE.png         the screen
  insert N FILE         a disk into DFn: (only with disks given by --swap)
  echo TEXT

The machine is an A500 as the port's for: Kickstart 1.3, 512 KB chip, 512
KB in the trapdoor, 2 MB fast. KICKSTART= another ROM. --warp: as fast as
the host can; the commands' times are the host's. --a590 ROM: the hard disk
on an A590, with its boot ROM (16 KB), not by FS-UAE's own driver.
"""
import argparse, os, pty, re, select, shlex, subprocess, sys, tempfile, time, tty

HERE = os.path.dirname(os.path.abspath(__file__))
ROM = os.environ.get('KICKSTART') or os.path.expanduser(
    '~/Dokumente/FS-UAE/Kickstarts/Kickstart-v1.3-rev34.5-1987-Commodore-A500-A1000-A2000-CDTV.rom')
DISPLAY = os.environ.get('EMU_DISPLAY', ':77')


def sh(*a, **k):
    return subprocess.run(a, capture_output=True, text=True, **k)


def start_x():
    env = dict(os.environ, DISPLAY=DISPLAY)
    if sh('xdotool', 'getdisplaygeometry', env=env).returncode == 0:
        return
    if sh('docker', 'image', 'inspect', 'amiga-xvfb').returncode:
        subprocess.run(['docker', 'build', '-q', '-t', 'amiga-xvfb', HERE + '/xvfb'], check=True)
    subprocess.run(['docker', 'run', '-d', '--rm', '--name', 'amiga-xvfb', '--ipc=host',
                    '--user', '%d:%d' % (os.getuid(), os.getgid()),
                    '-v', '/tmp/.X11-unix:/tmp/.X11-unix', 'amiga-xvfb', DISPLAY,
                    '-screen', '0', '800x640x24', '-ac', '+extension', 'GLX', '-nolisten', 'tcp'],
                   check=True, stdout=subprocess.DEVNULL)
    time.sleep(2)


class Emu:
    def __init__(self, df0=None, df1=None, hd=None, swap=(), warp=False, extra=(), log=None, echo=True):
        start_x()
        self.env = dict(os.environ, DISPLAY=DISPLAY, SDL_AUDIODRIVER='dummy')
        self.env.pop('WAYLAND_DISPLAY', None)
        self.m, s = pty.openpty()
        tty.setraw(s)
        tty.setraw(self.m)
        self.s = s
        self.out = b''
        self.mark = 0
        self.echo = echo
        self.slog = open(log, 'wb') if log else None
        self.base = tempfile.mkdtemp(prefix='emu-')
        a = ['fs-uae', '--amiga_model=A500', '--chip_memory=512', '--slow_memory=512',
             '--fast_memory=2048', '--kickstart_file=' + ROM, '--base_dir=' + self.base,
             '--serial_port=' + os.ttyname(s), '--automatic_input_grab=1', '--initial_input_grab=1',
             '--joystick_port_0=mouse', '--joystick_port_1=none', '--fullscreen=0',
             '--window_width=752', '--window_height=576', '--floppy_drive_volume=0',
             '--floppy_drive_speed=' + ('0' if warp else '100')]
        if df0:
            a.append('--floppy_drive_0=' + os.path.abspath(df0))
        if df1:
            a += ['--floppy_drive_1=' + os.path.abspath(df1), '--floppy_drive_count=2']
        for i, f in enumerate(swap):
            a.append('--floppy_image_%d=%s' % (i, os.path.abspath(f)))
        if hd:
            a.append('--hard_drive_0=' + os.path.abspath(hd))
        if warp:
            a.append('--warp_mode=1')
        # (the first of two counts for FS-UAE: ours out, where extra has its own)
        own = {x.split('=')[0] for x in extra}
        a = [x for x in a if x.split('=')[0] not in own] + list(extra)
        self.ulog = self.base + '/stdout.log'
        self.p = subprocess.Popen(a, env=self.env, stdout=open(self.ulog, 'w'), stderr=subprocess.STDOUT)
        self.t0 = time.time()
        self.win = None

    def pump(self, t=0.05):
        end = time.time() + t
        while True:
            r = select.select([self.m], [], [], max(0, end - time.time()))[0]
            if not r:
                break
            d = os.read(self.m, 4096)
            self.out += d
            if self.slog:
                self.slog.write(d)
                self.slog.flush()
            if self.echo:
                sys.stdout.write(d.decode('latin1').replace('\r', ''))
                sys.stdout.flush()
        if self.p.poll() is not None:
            raise SystemExit('\nemu: FS-UAE ended (%s)' % self.ulog)

    def sleep(self, t):
        self.pump(float(t))

    def expect(self, text, secs=120):
        text = text.encode('latin1')
        end = time.time() + float(secs)
        while True:
            i = self.out.find(text, self.mark)
            if i >= 0:
                self.mark = i + len(text)
                return
            if time.time() > end:
                self.shot('/tmp/emu-timeout.png')
                raise SystemExit('\nemu: no %r within %s s (the screen: /tmp/emu-timeout.png)' % (text, secs))
            self.pump(0.1)

    def send(self, text):
        for c in text.encode('latin1'):
            os.write(self.m, bytes([c]))
            self.pump(0.02)

    def x(self, *a):
        if self.win is None:
            w = sh('xdotool', 'search', '--name', 'FS-UAE', env=self.env).stdout.split()
            if w:
                self.win = w[-1]
                sh('xdotool', 'windowfocus', self.win, env=self.env)
                time.sleep(0.2)
        r = sh('xdotool', *a, env=self.env)
        self.pump(0.02)
        return r

    SYMS = {'\n': 'Return', ' ': 'space', '/': 'slash', '-': 'minus', '.': 'period', ',': 'comma',
            ';': 'semicolon', "'": 'apostrophe', '=': 'equal', '[': 'bracketleft', ']': 'bracketright',
            '\\': 'backslash', '`': 'grave', '\t': 'Tab'}
    SHIFT = dict(zip('!@#$%^&*()_+:"<>?{}|~', '1234567890-=;\',./[]\\`'))

    def type(self, text):
        for c in text:
            shift = c.isupper() or c in self.SHIFT
            k = self.SHIFT.get(c, c).lower()
            k = self.SYMS.get(k, k)
            if shift:
                self.x('keydown', 'shift')
            self.x('keydown', k)
            self.pump(0.06)
            self.x('keyup', k)
            if shift:
                self.x('keyup', 'shift')
            self.pump(0.06)

    def key(self, *names):
        for n in names:
            ks = n.split('+')
            for k in ks:
                self.x('keydown', k)
                self.pump(0.06)
            for k in reversed(ks):
                self.x('keyup', k)
                self.pump(0.06)

    def move(self, dx, dy):
        dx, dy = int(dx), int(dy)
        while dx or dy:         # (in steps: the counters are 8 bits)
            sx, sy = max(-40, min(40, dx)), max(-40, min(40, dy))
            self.x('mousemove_relative', '--', str(sx), str(sy))
            self.pump(0.04)
            dx, dy = dx - sx, dy - sy

    def shot(self, f):
        subprocess.run(['import', '-window', 'root', '-crop', '752x576+24+32', '+repage', f], env=self.env)

    def close(self):
        if self.p.poll() is None:
            self.p.terminate()
            try:
                self.p.wait(10)
            except subprocess.TimeoutExpired:
                self.p.kill()

    def run(self, line):
        w = line.split(None, 1)
        if not w or w[0].startswith('#'):
            return
        c, rest = w[0], w[1] if len(w) > 1 else ''
        esc = lambda s: s.replace('\\n', '\n').replace('\\t', '\t').replace('\\e', '\x1b')
        if c == 'expect':
            m = re.match(r'(.*?)(?:\s+(\d+))?$', rest)
            self.expect(m[1], m[2] or 120)
        elif c in ('send', 'type'):
            getattr(self, c)(esc(rest))
        elif c in ('key', 'move', 'shot', 'sleep'):
            getattr(self, c)(*rest.split())
        elif c in ('keydown', 'keyup'):
            self.x(c, rest)
        elif c in ('down', 'up', 'rdown', 'rup'):
            self.x('mouse' + c.lstrip('r'), '3' if c[0] == 'r' else '1')
            self.pump(0.1)
        elif c in ('click', 'rclick'):
            b = '3' if c[0] == 'r' else '1'
            self.x('mousedown', b)
            self.pump(0.1)
            self.x('mouseup', b)
            self.pump(0.1)
        elif c == 'echo':
            print('\n## %s (%.1f s)' % (rest, time.time() - self.t0))
        else:
            raise SystemExit('emu: what is %r?' % c)


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--df0')
    a.add_argument('--df1')
    a.add_argument('--hd')
    a.add_argument('--a590', metavar='ROM')
    a.add_argument('--swap', action='append', default=[])
    a.add_argument('--warp', action='store_true')
    a.add_argument('--log')
    a.add_argument('--quiet', action='store_true')
    a.add_argument('-x', action='append', default=[], help='an option more for fs-uae')
    a.add_argument('-f')
    a.add_argument('cmds', nargs='*')
    a = a.parse_args()
    if a.a590:
        a.x += ['--hard_drive_0_controller=scsi0_a2091',
                '--uae_a2091_rom_file=' + os.path.abspath(a.a590)]
    e = Emu(a.df0, a.df1, a.hd, a.swap, a.warp, a.x, a.log, not a.quiet)
    try:
        for l in (open(a.f).read().split('\n') if a.f else a.cmds):
            e.run(l.strip())
    finally:
        e.close()
