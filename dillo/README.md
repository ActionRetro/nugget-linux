# Dillo for Nugget Linux

Dillo 3.3.0 (2026-04-26, the newest) as an app of the desktop's own on the
68030 Macs (the SE/30: Apps > Internet > Dillo). There's no X11: Dillo is
built on FLTK 1.4.5, and FLTK gets a platform of its own, **Nug**
(`fltk-nug/`), that draws through the desktop's SDK (`userland/nugapp`).

## Building

    ./fetch.sh          # the sources, into src/ (git-ignored, never committed)
    ./make-dillo.sh     # FLTK, then Dillo and its libraries, into build/
    ../mac030/make-mac030.sh   # the image: build/dillo-root goes into the root

`make-dillo.sh test` builds `build/fltktest`, a window of FLTK's widgets.

Fetched (`fetch.sh`): Dillo 3.3.0, FLTK 1.4.5, mbedTLS 3.6.8 (HTTPS),
zlib 1.3.2, libpng 1.6.59, IJG libjpeg 9f, and X.org's Adobe 75 and 100 dpi
bitmap fonts.

## The Nug platform (fltk-nug/)

- `Fl_Nug_Graphics_Driver.cxx`: FLTK's drawing, done here into a picture of
  1 bit a pixel per window (`NugBitmap`: the SDK's bitmap format).
  - **Fills:** a gray is one of the Mac's five patterns.
  - **Lines and text:** black or white. So is a thin or small fill, such as
    a border or a bullet.
  - **Images:** dithered with an 8×8 ordered matrix laid on the window, so a
    part drawn again comes out the same.
  - **Fonts:** Helvetica, Times, Courier and Symbol from X11's BDFs.
    `mkfonts.py` makes them one file, `/usr/share/fonts/nugfonts.bin`, and
    each font's glyphs are read the first time that font is used. Also
    "Chicago", the desktop's system font, read from the ROM through
    `/dev/mem` (both ROM layouts, as the desktop reads it; Mac Roman as
    Unicode), and "Chicago bold" made the Mac's way: each glyph twice, a
    pixel apart.
  - **Dimming:** a fill in `NUG_DIMMED` clears every other pixel of what's
    there, for grayed controls.
- `Fl_Nug_Platform.cxx`: the screen, window and surface drivers.
  - **Windows:** each FLTK window is a desktop window, framed, with a size
    box if it's resizable. After a flush, what changed is sent with
    `nug_bits_stride`. A scroll becomes the desktop's own `nug_scroll`, plus
    the strip that came into view.
  - **Menus and tooltips:** laid over their window's picture, because the
    desktop has no frameless windows.
  - **Events:** the desktop's events come in on its fd, in FLTK's own wait.
    - Option-click is the right button.
    - Command-letters arrive as Control-letters.
    - Quit and Edit's Cut, Copy, Paste and Select All work from the menu
      bar.
- `Nug_Look.cxx`, `FL/Nug_Look.H`: the desktop's own look for an FLTK app,
  from `nug_look()`, for FLTK apps (ours are native now, on `../userland/nugui`;
  Dillo doesn't use it yet).
  - **Fonts:** FL_HELVETICA becomes Chicago. `NUG_TEXT_FONT` is Helvetica,
    for what's read.
  - **Controls:** rounded `Nug_Button`s (the default one ringed),
    `Nug_Choice` pop-up menus, `Nug_Check` boxes with an X, fields and lists
    in a black frame, and scroll bars with a gray track.
  - **Alerts:** `nug_alert`, `nug_ask` and `nug_input`, laid out as the
    desktop's own.
- Debugging, by environment variable:
  - `NUGFLTK_TRACE=1`: flushes, pushes and events, timed.
  - `NUGFLTK_DOG=N`: every N seconds, the pc and the return addresses on the
    stack (for a hang in MAME; resolve them with addr2line on
    `build/dillo.elf`).
  - `NUGFLTK_NODESK=1`: no desktop, for qemu-m68k. With
    `NUGFLTK_DUMP=file.pbm` it writes the window out at each flush; a `%d`
    in the name gives each window its own file.
  - `NUGROM=file`: a Mac ROM's file for Chicago, where there's no
    `/dev/mem` (qemu).

## Dillo's changes (dillo-nugget.patch, dillorc)

- **CA certificates:** read at the first HTTPS connection, not at startup.
  They're stored as one DER file each in `/etc/ssl/certs`; mbedTLS decoding a
  PEM bundle's base64 in constant time took minutes at 16 MHz.
- **No HSTS preload list:** it dates from 2016 and is 10,000 lines read at
  every start. HSTS headers that sites send are still kept.
- **dpid** closes the first 1024 inherited fds, not every one up to the
  limit.
- **file.dpi's Content-Length:** an `off_t` printed with `%ld` sent 0 for
  every file, because `off_t` is 64-bit and the 68030 is big-endian.
- **`dillorc`:**
  - the window sized to the screen, black on white, the tiny panel
  - the bitmap fonts, at 0.8 of Dillo's sizes
  - FrogFind as home, and first among the searches

The system's side: `/etc/init.d/rcS` brings up the loopback (dpid and the
dpis talk through it), and `/etc/profile` sets `HOME=/root`.

## HTTPS on a 16 MHz 68030

Timed in MAME (16 MHz 68030):

| Step | mbedTLS's own | Now |
|---|---|---|
| P-256 key exchange's secret | 6.8 s | 1.9 s |
| ECDSA P-256 signature check | 10.6 s | 3.4 s |
| ECDSA P-384 signature check | 23 s | 8.5 s |
| RSA-2048 signature check | 3.8 s | 1.0 s |
| RSA-4096 signature check | 14 s | 4.5 s |
| The 148 trusted CAs, at the first HTTPS connection | 20 s | one file read; a CA parsed when needed |

A handshake used to take about a minute and the servers gave up. The
changes:

- **Tiers** (`dillo-nugget.patch`). What's offered goes in three tiers,
  each tried only if the server refused the one before (alert 40):
  1. RSA key exchange: no forward secrecy. Its certificates' keyUsage says
     "digital signature" only (most now), the one complaint let go.
  2. ECDHE with an RSA certificate.
  3. Anything.

  A server picks its own favorite among what it's offered, so the cheap
  options are offered alone first. Sessions are resumed (tickets on).
- **Trusted CAs** (mbedTLS's trusted-CA callback): read from
  `/etc/ssl/nugget-ca.bin`, one file of Debian's (Mozilla's) roots, each
  with its subject, made by `build-dillo.sh`. A CA is parsed only when a
  certificate names it as its issuer.
- **P-256 and P-384, our own** (`tls68k/nugecp.h`, `nugp256.c`,
  `nugp384.c`):
  - The field is 8 or 12 words, with NIST's reductions (FIPS 186-4 D.2.3,
    D.2.4).
  - Points use Jacobian coordinates, with 4-bit windows; m·G + n·Q are done
    in one pass (Shamir's trick).
  - The multiplies and squares are unrolled 68030 assembly (`mkasm.py`:
    `mulu.l` by columns; a square's cross products once, added twice).
  - It isn't constant-time. A checked signature is public, and ECDH keys
    here are made for one connection.
- **RSA's public operation, our own** (`tls68k/nugrsa.c`): R² mod N by a
  long division (mbedTLS's own way cost the most of a 4096-bit check), then
  mbedTLS's Montgomery multiplication.
- **mbedTLS's own 68020 assembly for its multiply-accumulate**, turned on
  (`__mc68020__`, which `-m68030` doesn't define). Its unrolled 8-word
  version starts with `addx` while the X flag isn't cleared, which failed
  every EC key's check, so 8 of the single-word one are used instead
  (`mbedtls-nugget.patch`).
- **Checks.** `tls68k/test.c` checks the curves against mbedTLS (on the host
  and under qemu-m68k); `rsatest.c` does the same for RSA; mbedTLS's own
  self-tests all pass as m68k code. `tlstime.c`, `rsatime.c`, `certtime.c`
  and `bench.c` time them in MAME, in integer milliseconds (MAME's no-FPU
  builds get doubles wrong).

## Not yet

- Downloads: the downloads dpi is an FLTK program of its own, and it isn't
  started by the desktop, so it has no window.
- HTTPS and real pages: checked only on the real machine's network.
