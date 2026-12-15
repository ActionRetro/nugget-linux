# Nugget Linux on the NeXTstation Color

The target machine is a NeXTstation Color (non-Turbo):

- 25 MHz 68040, with an MMU
- 32 MB of RAM
- 1120 x 832 screen at 16 bits per pixel (4 bits each of red, green, blue and alpha)
- boots from a BlueSCSI; connected to Ethernet

The MMU means this is ordinary m68k Linux, not the Plus's nommu/uClibc build. NugDesk and the apps are shared with the Mac, using the same source with depth-aware drawing. They are not forked. NugDesk gets two looks on the NeXT, grayscale and color. Color starts light: the menu-bar triangle (▼) is purple.

## Emulator: Previous

`next/previous/` holds Previous's SVN trunk (r1889) and its build. It isn't in git.

To rebuild it:

    brew install subversion sdl3 libpng
    svn checkout https://svn.code.sf.net/p/previous/code/trunk next/previous/src
    cd next/previous/src && mkdir build && cd build
    cmake .. -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 && make -j10

Build arm64 only. Without that it builds universal, and Homebrew's SDL3 is arm64 only.

The app is `next/previous/src/build/src/Previous.app`. The ROM is `next/rom/Rev_2.5_v66.BIN`, the user's own dump, git-ignored. Previous's source also has `src/ROMV66-0001E-02588.ASM`, an annotated disassembly of this ROM, which is the reference for how it boots.

## Testing

`next/run-previous.sh` runs Previous as this machine: NeXTstation Color, 25 MHz, 32 MB, Rev 2.5 ROM. Each run gets its own settings folder, so the user's own Previous settings are never touched. It's driven by our patch, `patches/previous-nugget.patch`; apply it with `svn patch` in `next/previous/src`. The patch adds:

- `NUGGET_SHOTS` / `NUGGET_SECONDS`: screenshots, then quit, at points in emulated time
- `NUGGET_SERIAL`: what's sent on serial port A goes to a file (port B to `.b`)
- `NUGGET_MACHINE`, `NUGGET_ROM`, `NUGGET_DISK`, `NUGGET_BOOT`: the machine set up without the settings dialog
- `NUGGET_SCSILOG`: each SCSI read, logged
- a fix to the SCC: the transmit buffer now reads full until its byte is sent, as on the real chip. Before this, a program that waited for it to empty lost all but the last byte.

Example:

    OUT=/tmp/nx DISK=disk.img BOOT=scsi HEADLESS=1 SHOTS=10,25 SECONDS_=26 ./run-previous.sh

The ROM boot alone, with no disk, reaches the `NeXT>` prompt in about 10 emulated seconds. Emulated time runs at about real time.

## What we know (2026-12-13)

**Booting from SCSI** (from the ROM disassembly, and confirmed in Previous):

- The ROM reads the disk label from block 0. It accepts "NeXT", "dlV2" or "dlV3". `dl_label_blkno` must be the block the label was read from.
- The checksum: 16-bit words summed with end-around carry, over the first 0x230 bytes of a v3 label. The checksum word is at 0x22e and is zeroed while summing.
- The ROM then reads the boot program at `d_boot0_blkno[0]`, counted in 1024-byte sectors (block 64 of a 512-byte-block disk for 32).
- The boot program can be an a.out or a Mach-O. For an a.out, the word at offset 2 is 0x0107 (OMAGIC). Its text and data are loaded at `a_entry` and the ROM jumps there. Interrupts are still on, so the program masks them.
- `next/mkdisk.py` writes this label and boot program. `next/stub/hello.S`, loaded at 0x04380000, says hello on serial port A and paints the top 64 rows purple. Both worked in Previous on the first try.

**Memory map** (Color, non-Turbo):

- RAM: four 8 MB banks, one after another: 0x04000000 to 0x05FFFFFF, a single run. (The gray NeXTstation's banks are 16 MB, and only the first two are wired.) The ROM couldn't load our first booter at 0x07000000: a bus error there.
- Color screen: 0x2C000000. 16 bits per pixel, as red, green, blue and alpha nibbles, high nibble first. Rows are 1152 pixels (2304 bytes) apart, of which 1120 are shown.
- Gray screen (NeXTstation): 0x0B000000. 2 bits per pixel; 0 is white and 3 is black.
- SCC: 0x02018000 is control B, 0x02018001 control A, 0x02018002 data B, 0x02018003 data A. The RAMDAC is at 0x02018100.

## The kernel (2026-12-13)

`next/make-next.sh` builds everything into `next/out/nugget-next.hda`:

- BusyBox 1.36.1, static, with our two patches
- the kernel, from `arch/m68k/configs/next_defconfig` in its own build tree (`work/kbuild-next`), using Debian's `m68k-linux-gnu-` compiler; the root filesystem (`next/rootfs` plus BusyBox) is built into it
- the booter (`next/boot/boot.S`) with the kernel after it, as the disk's boot program

The kernel side, all in `src/linux` and saved to `patches/linux-7.3.5-macplus.patch`:

- `MACH_NEXT` (15), `CONFIG_NEXT`, `bootinfo-next.h` (`BI_NEXT_FLAGS`: Color, Turbo)
- `head.S`: early serial on SCC channel A (`earlyprintk`). The I/O is mapped at 0xFF000000, uncached, because virtual 0x02000000 is RAM.
- `arch/m68k/next/`: the interrupt controller (32 sources on 7 autovector levels), the hardclock tick at HZ, the event counter as clocksource, and the SCC as pmac_zilog's two "scc" devices. pmac_zilog only needed its data register 2 bytes after the control register, not 4.

In Previous it boots to a BusyBox shell on ttyS0 (serial port A) in about 13 emulated seconds. Most of that is unpacking the initramfs. `/proc/hardware` says "NeXTstation Color".

The booter loads at 0x05800000, the last 8 MB of RAM. It turns off the ROM's caches and transparent translation, copies the kernel to 0x04001000 (RAM + `_stext`), clears its bss, writes the bootinfo at RAM + `_end` and jumps.

## The screen, keyboard and mouse (2026-12-13)

- `drivers/video/fbdev/nextfb.c`: the Color at 0x2C000000 (RGBA 4444, 1152-pixel rows) or the gray NeXTstation at 0x0B000000 (2 bits a pixel, 0 white), chosen by `BI_NEXT_FLAGS`. The console is 140 x 52 with the 8x16 font. The gray path is written but untested.
- `drivers/input/keyboard/nextkm.c`: the keyboard and mouse through the monitor interface ("KMS", 0x0200e000):
  - each event is a long at +8, with interrupt bit 3 (level 3); reading it acknowledges it
  - keyboard: bits 0-6 the key, bit 7 up, bits 8-14 the modifiers, bit 15 valid. A modifier-only change comes as key 0.
  - mouse: 7-bit x and y, each the movement's negative, and the button bits (1 = up)
  - We rely on the ROM having left the keyboard and mouse polled.
- `inittab`: shells on tty1 (the screen) and ttyS0.
- Previous patch: `NUGGET_KEYS` / `KEYS=file` types on the NeXT keyboard.

**Speed** (2026-12-13):

- The ROM reads the boot program 8 KB per command and waits a 10 ms tick after each of its four steps: about 170 KB/s, half a minute for 4 MB. Logged with `NUGGET_IOLOG` (every write to the ESP and its DMA channel, timestamped). This is the ROM's own code, so the real machine is as slow.
- So the ROM loads only the booter (`next/boot`, C and `start.S`, under 2 KB). The booter reads the kernel itself: the raw binary at sector 2048, 32 KB per READ(10), straight into place through the NeXT's DMA. It follows the ROM's sequence without the waits. About 1.4 MB/s in Previous.
- The initramfs is uncompressed (`CONFIG_INITRAMFS_COMPRESSION_NONE`). It's 1.2 MB more to read, but the gzip unpacking cost about 8 s.
- In Previous: the ROM's self-test takes 10.9 s, the kernel loads in 3.9 s, and init starts 8.6 s later. That's about 23 s from power-on, down from about 52.
- `NUGGET_FASTSCSI` (on by default in `run-previous.sh`; `SLOWSCSI=1` turns it off) moves Previous's DMA bursts every 10 µs instead of 100. It didn't change the ROM's speed: the 10 ms waits dominate.

**The booter's SCSI read** (the ROM's recipe):
1. ESP command 0x01 (flush), the target's ID at +4, then 0x80 (IDENTIFY) and the 10-byte command into the FIFO, then command 0x42 (select with ATN). Wait for the interrupt.
2. 0x01, then the DMA channel: CSR 0x00140000 (reset, device to memory), next at 0x02004210, limit at 0x02004014, the chain at 0x02004018/1c (a spill buffer), then CSR 0x00070000.
3. The ESP's transfer count, commands 0x00 and 0x90, and the NeXT's SCSI DMA control at 0x02114020 set to 0xb8. Wait for the interrupt.
4. 0xbc/0xb8 four times to flush, then 0xa0, then CSR 0x00100000.
5. Commands 0x01 and 0x11 (status and message), wait, read both from the FIFO, then 0x12 (message accepted) and wait.

The ESP is at 0x02114000: count low and high, FIFO, command, status (written: the target), interrupt (read clears it). The caches are written back before the DMA and only emptied after it.

**The ROM's globals** ("mg"): the booter finds their address at VBR + 4, as NetBSD/next68k's boot loader does. (4(sp) at entry is not it: there it pointed to the string "sd()".)

- mg+0: one byte per SIMM bank. The low 2 bits: 0 empty, 1 large, 2 medium, 3 small. On the Color those are 8 MB, 2 MB and 512 KB; on the NeXTstation and the Cubes 16, 4 and 1 MB; on the Turbos 32, 8 and 2 MB. Bank n starts at 0x04000000 + n × the large size.
- mg+936: the machine. 1 is the NeXTstation, 3 the Color, 4 and 5 the Turbos (mono and color), 0 and 2 Cubes, 8 the Cube Turbo.
- The ROM keeps the last 8 KB of RAM.
- In Previous: Color, SIMMs 09 09 09 09, machine 3, 32 MB less 8 KB. Gray: 0d 0d 00 00, machine 1, two 16 MB banks.

The booter prints this on serial port A ("ROM: SIMMs ..., machine ..., RAM ...") and builds the kernel command line itself. On a gray machine it adds `vt.color=0x0f`: Linux's 4 grays run the other way from the NeXT's, so this makes the console black on white.

## NugDesk on the NeXT (2026-12-13)

`userland/nugdesk.c` built with `-DMACPLUS -DSINGLE -DNEXT`: the Plus's single-disk desktop (no Mac disks yet), glibc, static, at 1120 x 832.

- NugDesk draws as it always does, 1 bit a pixel, into its own copy of the screen in memory (`fb`/`scr_fb`, 140 bytes a row).
- `nx_present()`, called at `poll_set` before each wait, puts each changed byte on the real screen as 8 pixels: white or the ink on the Color, 0 or 3 on the gray screen. It only looks inside `nx_dirt`, which is collected where drawing hides the pointer (`ptr_hide_r0`) and where the pointer is drawn.
- The ink is black, except purple (`NX_PURPLE` 0x72DF) in the ▼'s menu-bar box.
- No `/dev/kcursor`, so NugDesk draws the pointer itself, as on the Lisa. The Plus ROM's Chicago isn't there, so the system font is the kernel's 6x11.
- The About box names the NeXT.
- Start it with `nugdesk` at the screen's shell. `NUGDESK_SCRIPT` works for tests: write the script with `printf` through `KEYS=`.

## Apps and GB Emu (2026-12-14)

- The Plus's apps are built with glibc by `next/build-app-next.sh` into `/apps`. The SDK doesn't map the screen (it isn't 1 bit), so everything draws through NugDesk.
- A window's lease still reaches the app as `nug_front()`. On the NeXT that means only "in front, nothing over it": GB Emu runs and grabs the keyboard then, and pauses otherwise.
- NugDesk on the NeXT has `APPMENUS`: the front app's menus are in the bar. It isn't the Finder build, so a plain `desk_focused()` stands in (no window open: the desktop's menus).
- **GB Emu's recompiler on the 68040:**
  - The translator reads flags with `move.w ccr,Dn` (0x42C0). The Plus's `move.w sr,Dn` is privileged on the 68010 and later.
  - Code written or patched is flushed with Linux's `cacheflush` (123: line scope, both caches). The C side flushes after each block is translated and after both C patches (the exit link and the no-stack-shortcut jump). `gbjit_s.S`'s `SYNC` macro flushes after each asm patch (the link, the return cache, the read and write inline caches). Without these, the 040's copyback data cache and its separate instruction cache run stale code.
  - Check mode (`/tmp/gbjitcheck`) passed in Previous over ~2,250 blocks of Princess and Wizard.
- GB Emu's ROMs are packed from `gbemu/` (or `GBROMS=`) into `/Games/ROMs` in the initramfs, and read and written as plain files. A game's `.sav` lives in RAM until there's a SCSI driver. 2 MB of pages (512) is kept, since the NeXT has room. The time comes from `CLOCK_MONOTONIC` in sixtieths, because the screen doesn't count blanks. The default view is the 2x window. Full screen falls back to it.
- Previous runs GB Emu at a full 60 fps, but its 040 isn't cycle-timed, so the real machine will be slower.

## Real hardware (2026-12-14)

- **Devices:** the 040 NeXTs reach most devices at 0x0211xxxx: the timer at 0x02116000, the event counter at 0x0211a000, the SCC at 0x02118000, SCSI at 0x02114000, Ethernet at 0x02106000, and the Color's video register at 0x02118180. Interrupts, DMA, the system control registers and the keyboard stay at 0x0200xxxx. Previous only decodes an address's low 17 bits, so it can't tell the two apart.
- **Event counter:** read one byte at a time, as the ROM does: byte 0 first (not used), then bytes 1–3, 20 bits. A long read is a bus error.
- **Timer:** acknowledged as NetBSD does, `csr |= UPDATE` as a read-modify-write, repeated while bit 29 is still set. Writing 0xc0 alone left the interrupt on.
- **Keyboard and mouse interface:** the 32-bit CSR is written back with INT (`0x00800000`) clear, then the event is read at +8. Reading the event alone left the interrupt on. The mouse reports one count at a time, about 50 times a second, so `nextkm` scales and accelerates it.
- **Command keys:** both report as `KEY_RIGHTCTRL`, the Plus kernel's Command, which NugDesk, the apps and the terminal treat as Command. The NeXT's own Control key is `KEY_LEFTCTRL`.
- **Timing:** HZ is 300. Every fifth tick bumps a 60 Hz blank count in a page that nextfb maps into programs (offset `0x01000000`, read only), plus the Plus's `MACPLUSFB_VBLS` and `MACPLUSFB_WAITVBL` calls. The SDK's `nug_vbl_counter()` and `nug_vbladdr()`, and the games' `NUG_VBL_SPIN()`, sleep on the NeXT instead of spinning, because the desktop draws for them.
- **Screen mapping:** nextfb maps the screen cache-inhibited but nonserialized, so the 040 buffers its writes.

## NugDesk: the hard disk's build (2026-12-14)

- NugDesk is built `-DMACPLUS -DNEXT`, like the Plus's HD desktop: Finder behavior, app menu bars, built-in NugEdit, and the Apps menu's submenus. The games are named into Games, and NuggetInstall is hidden. There's no Mac disk, so there are no disk apps and no hfsd.
- `nx_present` looks only at changed bytes, plus a one-byte, two-row border for the gray test. Plain bytes take a fast path, and pixels are written in pairs. While work is pending, the screen is updated at most 30 times a second.
- The pointer code always uses the screen picture (`scr_fb`), not `fb`, which can point at a band or a window's picture. Bands hide the pointer before being copied back. This fixed arrow trails. On the Plus the kernel draws the pointer, so this never came up there.
- `nug_front()` is the NeXT's "in front": games gate their play on it.
- Changes are tracked as a bit per byte per row (`nx_chg`), not a span from a row's first change to its last. A dragged outline used to make every byte of the window between its two edges get looked at again on each move.
- The 50% gray rule is looser: three of the four neighbors the other color, two of the four diagonals and three of the four two-away pixels the same. Requiring all of each left a ring of checkerboard dots around every icon, name box and window edge. Rows past the screen's edge count as mirrored, so the edges are gray too.

## Native drawing (2026-12-14)

NugDesk now draws in the NeXT's own pixels instead of a 1-bit picture converted at each update.

- **`pixb`:** what was a byte of 8 pixels is a `pixb`: on the Plus and the Lisa still a `u8`, on the NeXT (`NATIVE`) 8 of the Color's 16-bit pixels. Every write to it goes through `b_put` (under a mask), `b_set`, `b_or` (black), `b_clr` (white), `b_xor` and `b_cpy`. On the Mac these are macros for the same byte operations as before, so its code is unchanged. On the NeXT a `pixb` is a struct, so the compiler flags any code that still treats it as a byte; buffer sizes and copies are scaled by `sizeof(pixb)`.
- **Colors:** `fill` has its own pixel loop on the NeXT (`nfill`). WHITE, BLACK, GRAY and the desktop's 50% pattern are solid colors (`C_GRAY` 0x889F); INVERT flips the color bits; DIM lightens halfway to white; other patterns are drawn as black and white dots. `fill_c` and `blit_c` draw in any color (the purple ▼).
- **The screen:** the picture (`scr_fb`, 1120 × 832 × 2 bytes) is in RAM. `nx_present` copies only the changed rectangles (`nxd[]`, up to 32, merged when close) to the screen. The gray NeXTstation gets each pixel's 2-bit gray from a 4096-entry table.
- **The pointer:** a sprite drawn onto the screen after the copy, never into the picture. `ptr_hide_r0` only records the change, and `ptr_show` only says it's on. Where the pointer was is restored from the picture.
- **No banding:** the picture only reaches the screen at an update, so drawing in bands to avoid flashes is skipped (`NO_BANDS`).
- **The drag outline:** inverted with 0x8880 (each color's top bit), so it shows over gray as well as white, and only its four sides are marked changed.
- Not done yet: the glass terminal still draws its background as dots, and app pictures are still black and white.

## Ethernet and FrogSurf NeXT (2026-12-14)

- `drivers/net/ethernet/next/nextenet.c`: the MB8795 at 0x02106000, through the DMA's Ethernet channels (CSRs at 0x02000110 transmit, 0x02000150 receive; next/limit/start/stop at 0x02004000 + the channel; the saved limit at -0xc). Written from Previous's `ethernet.c` and `dma.c` and NetBSD's mb8795/nextdma.
- Transmit: one packet at a time from our own buffer. The limit has the top bit set (end of packet) and is 15 past the packet's end, the non-Turbo's quirk (Previous drops the 15).
- Receive: two 1536-byte buffers chained (`SETSUPDATE`); each goes back on the chain as it's read. A packet's length comes from its IPv4 header when it has one, else from the saved limit less the CRC.
- The 68040's caches: pushed before the DMA reads a buffer, cleared before we read what it wrote.
- The address is the ROM's, left in the chip (`00:00:0f:...`). Twisted pair is selected through the BMAP (`0x020c0034`, bits `0x90000000`) unless `nextenet.thin=1` is on the kernel command line.
- The kernel has IPv4, Unix sockets and packet sockets; no IPv6. `eth-up` is in /bin, and `/etc/resolv.conf` points at `/tmp/resolv.conf`, which `eth-up` and the desktop's Network panel (Settings) write.
- In Previous (`NET=tp` or `NET=thin` in `run-previous.sh`, our patch's `NUGGET_NET`: SLIRP, us 10.0.2.15, router 10.0.2.2, DNS 10.0.2.3): ping, DNS and HTTP work; a 138 KB download took 6.7 s with no errors and the right checksum. Previous paces its Ethernet, so the real machine should be faster.
- FrogSurf NeXT: FrogSurf built `-DNEXT` with glibc's stdio (not nugstdio). User-Agent `FrogSurf-NeXT/0.1 (NeXTstation)`; FrogFind already sends it FSP1 pages (it goes by the Accept header). Its window is 44 lines tall, centered on the NeXT's screen. Its source is in its own repo (`desktop/frogsurf/.git`).

## Plan

1. **Test harness.** (Done.) Patch Previous, as `patches/lisaem-nugget.patch` does for LisaEm: SCC output to a file, timed screenshots, and a config file per test.
2. **Boot stub.** (Done, from SCSI.) A small program the ROM loads that writes to the serial port and the screen. It tells us the load address, the ROM's handoff and the boot format. Two ways in:
   - a SCSI disk image with a NeXT disk label and a boot block (what the BlueSCSI will need)
   - netboot (BOOTP/TFTP; Previous serves it through SLiRP)
3. **Kernel to a shell on serial:** (Done in Previous, 2026-12-13.) a NeXT machine type in `arch/m68k`, with memory from the ROM, interrupts, the system timer, an SCC console, and an initramfs with BusyBox.
4. **Framebuffer, then keyboard and mouse:** a console on the screen. (Done in Previous: `nextfb` and `nextkm`, 2026-12-13.)
5. **SCSI:** NCR 53C90 behind NeXT DMA. Linux's `esp_scsi` core plus our own DMA glue.
6. **Ethernet:** MB8795 behind NeXT DMA.
7. **NugDesk:** a depth layer for 1-bit (Mac), 2-bit gray and 16-bit color, plus the bigger screen.
8. **A BlueSCSI release image.**

The hardware reference is NetBSD/next68k (its nextdma, esp, mb8795, nextkbd and nextdisplay drivers), plus Previous's source. We read these for registers and quirks and write our own code.
