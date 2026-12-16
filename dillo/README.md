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
    each font's glyphs are read the first time that font is used.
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
- Debugging, by environment variable:
  - `NUGFLTK_TRACE=1`: flushes, pushes and events, timed.
  - `NUGFLTK_DOG=N`: every N seconds, the pc and the return addresses on the
    stack (for a hang in MAME; resolve them with addr2line on
    `build/dillo.elf`).
  - `NUGFLTK_NODESK=1`: no desktop, for qemu-m68k. With
    `NUGFLTK_DUMP=file.pbm` it writes the window out at each flush.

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

Timed with mbedTLS in MAME:

| Step | mbedTLS's own | Now |
|---|---|---|
| P-256 key exchange (each half) | 6.8 s | 1.9 s |
| ECDSA P-256 signature check | 10.6 s | 3 s |
| ECDSA P-384 signature check | 23 s | 23 s |
| RSA signature check | ms | ms |

A whole ECDSA handshake took over a minute, so servers gave up. Three changes,
in `dillo-nugget.patch` and `tls68k/`:

- **Tiers.** What's offered goes in three tiers, tried in turn when a
  server refuses (alert 40):
  1. RSA key exchange: the 68030 does one RSA public-key operation, a few
     ms. There's no forward secrecy.
  2. ECDHE with an RSA certificate.
  3. Anything.

  A server picks its own favorite among what it's offered, so the cheap
  options are offered alone first. Sessions are resumed (tickets on), so a
  site's second connection skips the public-key work.
- **P-256, our own** (`tls68k/nugp256.c`):
  - The field is 8 words, with NIST's reduction.
  - Points use Jacobian coordinates, with 4-bit windows; m·G + n·Q are done
    in one pass (Shamir's trick).
  - The 256-bit multiply and square are unrolled 68030 assembly
    (`mkasm.py`: `mulu.l` by columns, 36 multiplies for a square).
  - `mbedtls-nugget.patch` hands mbedTLS's P-256 point multiplications to it
    after mbedTLS's own checks.
  - It isn't constant-time. A checked signature is public, and ECDH keys
    here are made for one connection.
- **Checks.** `tls68k/test.c` checks it against mbedTLS's own results (300
  random and edge cases, on the host and under qemu-m68k); `bench.c` times
  it.

Also note: MAME's SE/30 runs these builds without its FPU, and the kernel's
FPU emulation gets doubles wrong (benchmarks: integer time only).

## Not yet

- **P-384 the same way:** many sites' intermediate certificates are signed
  with it (Let's Encrypt's E-series, for example), at 23 s a check.

- Downloads: the downloads dpi is an FLTK program of its own, and it isn't
  started by the desktop, so it has no window.
- HTTPS and real pages: checked only on the real machine's network.
