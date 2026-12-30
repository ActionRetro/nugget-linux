# Nugget Linux on the Lisa

Target: the user's Lisa 2/10, 2 MB of RAM, an ESProFile (ProFile emulator).

## Plan

1. Bring-up in an emulator, then on the real Lisa.
2. Kernel: a `CONFIG_LISA` platform next to `CONFIG_MACPLUS`:
   - the Lisa's MMU set once at boot so memory maps straight through (no MMU
     use by Linux: the 68000 can't restart a faulted instruction)
   - the VIA timer and interrupts
   - a Z8530 serial console (the same chip as the Mac's)
   - a 720x364 screen console
   - a COPS keyboard and mouse driver
3. A boot block and loader: floppy (400K) first, then the ProFile.
4. Boot from the ProFile; then a ProFile driver for storage (a character
   device, as the Plus's floppy, not the block layer). Not the root: see
   "Booting from the ProFile" for why that would cost RAM, not save it.
5. Shell first. Networking and the desktop only if RAM allows.

Memory: 2 MB, less 32 KB for the screen; aim for a kernel under ~900 KB,
leaving about 1 MB for programs and the page cache.

## Emulators (checked 2026-11-29)

MAME 0.289 has `lisa`, `lisa2`, `lisa210` (Lisa 2/10) and `macxl`.
`src/mame/apple/lisa.cpp`, with `lisafdc.cpp`, `lisammu.cpp`, `lisavideo.cpp`.

- RAM is fixed at 2 MB (0x000000-0x1FFFFF), the same as the user's Lisa.
- The Lisa 2/10 has a 3.5" 400K GCR drive (`fdc:1`, 35sd; 35dd for 800K).
- The parallel port (`-pp profile` / `-pp widget`) is a stub
  (`src/devices/bus/applepp/storagehle.cpp`): no disk image, and its commands
  aren't carried out. So MAME can't boot from a ProFile (yet).
- The SCC (8530) isn't connected to any serial slot, so there's no
  serial console in MAME. Use the screen (an early screen console, as on
  the Plus) and the Lua debugger instead.
- ROMs (MAME set `lisa210`): boot ROM rev H (341-0175-h, 341-0176-h), COP
  341-0064a, the I/O board ROM 341-0281-d, the Widget ROMs 341-0288-a and
  341-0289-d, and the video state ROM 341-0229-a. The user supplies these
  (not downloaded).

So: MAME and a 400K floppy for kernel bring-up; LisaEm (which emulates a
ProFile) or the real Lisa for the ProFile.

## Booting (from the boot ROM, rev H; `rom/lisa-h.dis`, at $FE0000)

The ROM's two chips interleave: 341-0175 is the even (high) bytes, 341-0176
the odd. Reset vector: SSP $480, PC $FE00F6.

- Floppy ($FE1BCC): reads track 0 sector 0 through the I/O board's shared
  memory ($FCC001): 512 bytes to $20000, its 12 tag bytes to $1FFF4. If tag
  bytes 4-5 are $AAAA, it jumps to $20000 (else it tries again, then error 38).
- ProFile ($FE1ECE): the same with 20 tag bytes, at $1FFEC.
- The MMU is set up by then: $20000 and the screen are where they look.
- The screen (2 MB): the last 32 KB, $1F8000. 720x364 at 90 bytes a row.

`hello.S` + `mkdc42.py` (a 400K DiskCopy 4.2 image with tags; MAME takes
it with `-flop`) proved it: stripes over the whole screen (2026-11-29).
`mame/shot.lua` takes screenshots at the times in LISA_SHOTS. The ROM's own
self-test takes ~40 s of emulated time before it boots.

## The loader (2026-11-29, works in MAME)

Like the Plus's (floppy/), for a 400K disk:

- `boot.S` (218 bytes): sector 0. Reads sectors 1-32 (stage 2) to
  STAGE2_ADDR ($1E0000) through the I/O board, notes the boot drive (from
  the ROM's $535) in stage 2's header, jumps. Gray screen if it can't read.
- `stage2.c`: clears the screen, "NUGGET LINUX" and a progress bar, reads
  the compressed image (from sector 33) so it ends at HEAP_ADDR ($1C0000),
  unpacks it to KERNEL_ADDR ($1000) with the kernel's zlib, jumps. Text in
  the kernel's 8x8 font doubled across (the Lisa's pixels are tall).
- The floppy controller: drive at $FCC005, side $FCC007, sector $FCC009,
  track $FCC00B, $FCC00D 0, function $FCC003 (0 read), go $FCC001 = $81;
  wait for VIA bit 4 at $FCDD81; error byte $FCC011; then $CC to $FCC003
  and $85 to go to clear it, and wait for go to read 0. Tags at $FCC3E9,
  data at $FCC401, every other byte. Logical sectors map to tracks by the
  Sony 400K zones (12 sectors a track on 0-15, then 11, 10, 9, 8).
- `layout.h` has the addresses; `mklisa.py` writes the disk (DiskCopy 4.2,
  via `mkdc42.py`); `build.sh` builds it all in the macplus-build container
  (stage 2 takes zlib from the Plus kernel tree):
  ```
  docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
    -v $PWD/src:/src -v $PWD/lisa:/lisa macplus-build /lisa/build.sh
  python3 -I lisa/mklisa.py lisa/build/{boot,stage2,stream-test}.bin lisa/build/test.dc42
  ```
- `testkern.S`, a stand-in kernel: 200 KB of random bytes and their sum,
  stripes if they all arrived. They did: 200 KB read in under a minute of
  emulated time (one sector per command).

Room: 767 sectors after stage 2, ~383 KB of compressed image on one disk;
unpacked, kernel and ROMfs must stay below the compressed data (~1.4 MB).

## The kernel (2026-11-29: boots to /sbin/init in MAME)

`CONFIG_LISA` (arch/m68k/68000/lisa/, asm/lisa.h, configs/lisa_defconfig;
in patches/linux-7.3.5-macplus.patch with the Plus's):

- config.c: quiets both VIAs and the retrace interrupt, points user mode
  at MMU context 0 (SEG1/SEG2 cleared: the same one-to-one map as
  supervisor mode), the tick from VIA 2's timer 1 (1.27344 MHz on a 2/10,
  HZ 25), reset back into the boot ROM.
- ints.c, fault.S: autovectors (level 1 the tick, 7 NMI), the exception
  handling from the Plus.
- early.c: a screen console, the Nugget banner then the log (6x11 font,
  120x33). It's the only console for now: no tty on it yet.
- RAM: 0-0x1F7FFF (the screen above). Kernel 985 KB, 472 KB compressed:
  more than one 400K floppy holds, so the floppy loader needs a disk 2.

Build with the project's own gcc (Debian's ignores -mstrict-align when it
initializes arrays and structs: odd-address long moves, address errors):

    docker run --rm -e LISA=1 -e CROSS=m68k-macplus-uclinux-uclibc- \
      -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
      -v $PWD/src:/src -v $PWD/docker:/scripts macplus-build /scripts/kbuild.sh
    docker run --rm -e LISA=1 -e CROSS=m68k-macplus-uclinux-uclibc- ... \
      -v $PWD/lisa:/out macplus-build /scripts/mkimage.sh /home/build/work/rootfs /out/build/image.bin

Test without the floppy loader: `waitboot.S` (built into
build/waitboot.dc42) moves itself up and waits; `mame/boot-linux.lua`
writes the image into RAM through the MMU device's "ram" space (setting
the PC from Lua crashes MAME's Lisa) and then the go word:

    cd lisa/mame && LISA_IMAGE=../build/image.bin LISA_SHOTS=150,240 mame lisa210 \
      -rompath ../../mame/roms -flop ../build/waitboot.dc42 -video none -sound none \
      -nothrottle -seconds_to_run 241 -autoboot_script boot-linux.lua

Booting takes ~3 minutes of emulated time to reach init (5 MHz).

Next: a tty on the screen console (and later a framebuffer + fbcon), the
COPS keyboard, then the two-disk floppy set and the ProFile.

## Terminal and keyboard (2026-11-29: a shell prompt in MAME)

- The screen: macplusfb now builds for either machine (SCR_W/H/STRIDE),
  with VT + fbcon (6x11, 120x33) as on the Plus; the screen console hands
  over to it (lisa_screen_console_stop).
- `CONFIG_NUGGET` (selected by MACPLUS and LISA) now carries the Plus's
  small-machine tweaks in shared code (scheduler, workqueues, the 48 KB
  memory reserve instead of 128, slub, pipes, romfs, rhashtable, tty
  buffers, OOM). Plus-only hardware stays on CONFIG_MACPLUS.
- cops.c: the keyboard through the COPS (VIA 1 port A, CA1, level 2). Its
  key codes are LisaEm's keyscan.h: bit 7 down, Shift 7E, Command 7F
  (= Ctrl), Option 7C/4E (= Alt), Alpha Lock 7D, Clear 20 (= Esc), the
  keypad's + * / , as arrows. $80 then a code: FB the power key
  (orderly_poweroff), E0-EF the clock (5 bytes), FD keyboard unplugged.
  00 dx dy is the mouse (read, not used yet).
  The boot ROM sets CA2 to handshake: a byte must be read (port A) before
  the COPS sends another, so the driver reads one at start, flag or not.
- `mkrootfs.sh`: the Lisa's root (the Plus base, less the floppy/network
  tools and the serial login); it shows /proc/meminfo at boot.
- Memory with the shell up: 548 KB managed, 164 KB free, 108 KB available
  (kernel 1.1 MB + root 344 KB, all in RAM). Tight: the ProFile root (not
  in RAM) is the way out, and a smaller BusyBox.

MAME's keyboard isn't good enough to test typing: its keyboard COPS
delivers one event every 1.5 s, each followed by $80 $FD (unplugged) --
the boot ROM sees the same, so it's the emulation -- and its key labels
don't match the real codes (its "c" gives O's code). Typing needs the real
Lisa (or LisaEm). `mame/boot-linux.lua` can type anyway: LISA_KEYS (key by
key on the matrix) or LISA_TYPE (the natural keyboard); LISA_VIALOG logs
the keyboard VIA.

## The two-floppy set (2026-11-29: boots to the shell in MAME)

`lisa/make-lisa.sh` builds it all (the kernel with LISA=1 and our gcc,
mkrootfs.sh, mkimage.sh, build.sh, mklisa.py):
`lisa/build/nugget-lisa.dc42` and `nugget-lisa-2.dc42`. The image (kernel
1.1 MB + root 344 KB) compresses to ~731 KB: 392 KB on disk 1, the rest on
disk 2 (~70 KB spare).

- Disk 2: sector 0 "NuggetLisaDisk2", the build number, its length; the
  rest from sector 1. Stage 2's header has disk 1's length, disk 2's and
  the build number (mklisa.py: the time).
- Stage 2 reads disk 1's part, ejects it (function 2, as the boot ROM does
  before powering off), says INSERT NUGGET LINUX DISK 2 and tries to read
  sector 0 about once a second; a disk that isn't this set's disk 2 goes
  back out. Then the rest, then unpacking: the output may run on into
  where the compressed data was (what's been read is behind it).
- MAME: `LISA_FLOP2=../build/nugget-lisa-2.dc42` in boot-linux.lua puts
  disk 2 in 2 s after the eject:

      cd lisa/mame && LISA_FLOP2=../build/nugget-lisa-2.dc42 LISA_SHOTS=300 \
        mame lisa210 -rompath ../../mame/roms -flop ../build/nugget-lisa.dc42 \
        -video none -sound none -nothrottle -seconds_to_run 301 -autoboot_script boot-linux.lua

  Disk 1 is out at ~150 s, disk 2 read by ~250 s, unpacked and the
  kernel started by ~340 s; the prompt is up by ~380 s.

## Booting from the ProFile (2026-11-29: boots to the shell in MAME)

The boot ROM's ProFile code (rev H, $FE1F70) is the reference for the
Lisa's side; `pf.h` follows it. The port: VIA 2 ($FCD901), port A the data,
port B PB0 cable (0: a drive), PB1 BSY, PB2 bus enable, PB3 direction (0:
the Lisa drives), PB4 CMD; CA2 pulses (a strobe) on each ORA access, and
ORA_NH doesn't. A read: CMD, the drive drops BSY with $01 on the bus, the
Lisa answers $55 and lets go of CMD, BSY comes back; 6 command bytes (0,
block, retries 10, spare threshold 3); the same with $02; then 4 status
bytes, 20 tag bytes and 512 data bytes. (Writes: $03 + the 532 bytes, $06,
status. Block $FFFFFF: the spare table, "PROFILE", 9728 blocks.) With no
floppy in, the ROM boots the ProFile: block 0 to $20000, its tags to
$1FFEC, bytes 4-5 $AAAA.

- `pfboot.S` (482 bytes; it was C, 512 bytes exactly, with no room to say
  what went wrong): block 0. Reads stage 2 (blocks 1-32), sets S2_DRIVE to
  S2_DEV_PROFILE, jumps. It takes every exception itself (the ROM's
  handlers start the machine over: on the real Lisa, from the Selector, a
  loop of TESTING... screens) and shows what happens: a 16-pixel mark at
  the top left a block read; any exception, vertical stripes; a block
  that won't read, gray with 1-7 black bars (pf.h's error -1..-7: 1 BSY
  never dropped, 2 the wrong handshake byte, 3 BSY never came back, 4 the
  drive busy at the start, 5/6 (unused here), 7 a status error).
  `LISA_POKE=secs:addr:word` in boot-linux.lua tested the stripes (ILLEGAL
  into the loop); an image cut short after block 0 tested the bars.
- stage 2 reads through pf.h when S2_DRIVE says ProFile. The ProFile image
  is stored raw (S2_FLAGS S2_RAW: mkimage.sh's image.bin, 1.4 MB, read
  straight to 0x1000): reading it (24 s in MAME) beats reading half as
  much and unpacking it (12 s + 60 s).
- `mklisa.py --profile` (make-lisa.sh runs it): `build/nugget-lisa.image`, 5 MB,
  ESProFile's format: 9728 blocks of 532 bytes, each tags (20) then data
  (512). Blocks 0-4095 for booting (2,858 used), the rest free for storage.
- On the ESProFile: `nugget-lisa.image` on the SD card, chosen in the
  Selector (which is `profile.image`, what the drive starts with). The
  Selector doesn't go through the boot ROM: it switches the drive's image
  (a write to block $FFFFFD, "IMAGE:name"), reads block 0 itself to $20000
  (tags at $1FFEC) and JSRs to it, the machine as the Selector left it.
  So stage 2 sets the video base back to its screen, and catches every
  exception (vectors 2-63: EXCEPTION nn [address] PC xxxxxx, and stops)
  rather than leave them to handlers that may restart the machine.
- MAME has no ProFile (the parallel port device is a stub): `mame/profile.lua`
  is one, on the VIA's registers (read and write taps on I/O space
  0xD900-0xD97F), with the same image file. `LISA_PROFILE=image`, and
  `LISA_PFLOG=file` logs each handshake and command. The ROM boots from it,
  which checks it (and pf.h) against Apple's code:

      cd lisa/mame && LISA_PROFILE=../build/nugget-lisa.image LISA_SHOTS=110 \
        mame lisa210 -rompath ../../mame/roms -video none -sound none \
        -nothrottle -seconds_to_run 111 -autoboot_script boot-linux.lua

  The ROM's tests take 41 s, the image is read by 65 s, and the prompt is up
  by ~110 s (the floppy set: ~380 s). The emulated drive answers at once; a
  real one takes a little longer for each block.

Why the root stays in RAM: with no MMU, programs from the ROMfs in RAM run
in place, so every BusyBox process shares one copy of its code (316 KB of
the 344 KB root). From a disk, each process would get its own copy: init
and the shell alone would take 632 KB. So the ProFile is for booting, and
(next) storage: a character device and libhfs, as the Plus does floppies.

## On the real Lisa (2026-11-29: boots to the shell from the ESProFile)

Booted from the ESProFile through the Cameo/Aphid Selector (the drive's
`profile.image`, so ours is `nugget-lisa.image`). What the real machine
showed that MAME didn't:

- A loop of the ROM's TESTING... screens: part of the 2 MB was missing.
  The loaders work near its top (stack 0x1F0000, stage 2 0x1E0000), so the
  boot block faulted, and the ROM's handlers start over. pfboot.S shows
  faults since (see above); with the RAM in, it booted.
- The kernel froze after "clocksource: jiffies", when interrupts first go
  on: the floppy controller's interrupt (level 1, with the timer; likely
  the Selector's eject) that nothing cleared. config_BSP now disables and
  clears the controller's interrupts ($87/$88, $85/$CC, as the ROM at
  $FE1D46), resets the SCC (WR9 $C0), the level 1 handler clears FDIR if
  it shows anyway, and ints.c reports a storm (200 interrupts at a level
  within one tick) instead of freezing quietly.
- A white line at the bottom: fbcon's margin (33 rows of 11 = 363 of 364
  lines) in its margin color, 0, white on this screen: `fbcon=margin:1`,
  as the Plus has.
- Space and Backspace did nothing: dirty keyboard contacts (cleaned). The
  key table was right. cops.c now prints codes it doesn't know, and
  Command-Option-Clear logs every COPS byte on the screen.
- The keypad typed escape sequences (the console's keypad digits follow Num
  Lock, off, and the Lisa has none): it types what's on its keys now.

## /dev/profile (2026-11-29, tested in MAME)

`arch/m68k/68000/lisa/profile.c`: a misc character device, as the Plus's
floppies (no block layer): the disk after the boot area (from block 4096,
mklisa.py's BOOT_AREA; 5632 blocks, 2.75 MB on a 5 MB image) as 512-byte
blocks, tags written as zeros. Its size from the spare table (block
$FFFFFF, bytes 18-20). Reads and writes with pf.h's protocol plus writes
($01, command 1, $03, the 532 bytes, $06, status), polled with interrupts
on; write-through, partial blocks read first.

Tested with `LISA_TEST=test/profile-test.sh lisa/make-lisa.sh` (mkrootfs.sh
runs that script at startup: MAME's keyboard can't type commands) and
`test/profile-check.py` on the image after.

Memory was the limit then: ~108 KB available after boot, fragmented, and each
BusyBox process needs ~28 KB in one piece (a 32 KB block): a pipeline of
three failed, and the respawned shell with it. So the HFS tools (120 KB)
can't join the root (in RAM). Next: trim the kernel (1.1 MB: kernel/ 340
KB, fs/ 310, drivers/ 270 (tty 100), mm/ 160); then tools kept on the
ProFile, a romfs there (MTD), loaded only to run.

## Trimming the kernel's RAM (2026-11-29)

At the prompt: MemTotal 548 -> 604 KB, MemFree 164 -> 252 KB, MemAvailable
108 -> 196 KB. Pipelines of three programs (which failed, and took the
shell with them) run.

Measured first: `test/meminfo.sh`, then a temporary probe in mm/slub.c
(pages per cache, and the callers of kmallocs over 256 bytes, in
/proc/nugget_slabs; taken out again), its report written to /dev/profile by
`test/slabs.sh` and read out of the image by `test/report.py`. Of 384 KB
in use: slab 244 KB (some 25 caches, most a page or two for a few
objects), programs 92 (init and sh, ~28 KB each), kernel stacks 48 (4 KB
each already), percpu 32. SLUB_DEBUG (for /proc/slabinfo) doesn't fit.

All under CONFIG_NUGGET (so the Plus has them too; its desktop checked in
MAME):
- slab merging (mm/slab_common.c): a new cache shares the closest-fitting
  existing one that wastes at most half an object or 64 bytes, rather
  than one within a pointer's size; caches with constructors or RCU rules
  still can't. (At most twice the size put task_struct in kmalloc-2k:
  worse.)
- percpu (UP): an 8 KB first unit, not 32 KB (PCPU_MIN_UNIT_SIZE,
  PERCPU_DYNAMIC_EARLY_SIZE 6 KB): it grows by 8 KB chunks, 24 KB in use.
- static tables sized for big machines: NR_IRQS 8 (was 32), printk's 64
  records (PRB_AVGBITS 6, was 128) and 512-byte message buffers (was
  2048 + 1024, twice), MAX_NR_CONSOLES 8 (was 63; include/linux/vt.h
  overrides the UAPI value, which only it includes), the ucounts and
  in-lookup hash tables (4 bits, were 10), the page and bit wait tables
  (4 bits, were 8).
- macplusfb gives fbcon a 1 KB pixmap of its own (fbdev kmallocs 8 KB;
  fbcon splits runs to fit, and a row is 990 bytes).

Lisa only: no devtmpfs (a thread, a filesystem and each node's inode and
dentry in RAM): /dev is in the root, made by mkrootfs.sh with genromfs's
@name,c,major,minor files; /dev/profile has a fixed misc minor, 245.

What was left then (MemFree 252 at the prompt): slab ~196 KB (kmalloc caches; the
screen buffer 8 KB; inodes and dentries; task_struct + sighand ~2.5 KB a
task, 10 tasks of which 7 kernel threads), init and sh ~56 KB, stacks.
Next for RAM: BusyBox's own data and stack (each process ~28 KB), and
init (could the shell be it?).

### Second round (2026-11-29): MemAvailable ~250 KB with the shell up

- CONFIG_BUG off (Lisa): 51 KB of code and data (every WARN_ON's message
  and file/line). The checks still run; a failed one says nothing, and a
  BUG() hangs instead of saying where. Turn it back on to debug.
- CONFIG_FILE_LOCKING off (Lisa): 15.5 KB.
- mtdchar left out under CONFIG_NUGGET (/dev/mtdN: nothing uses them; it's
  no longer an option in 7.x): 7 KB, the Plus too (its desktop set checked
  in MAME: 660 KB available, was 652).
- nuginit (userland/nuginit.c) as /sbin/init: ~3 KB of data and stack
  where BusyBox's init holds ~26 KB for good. It mounts /proc and /tmp,
  sets the console log level, runs /etc/rc (the banner; LISA_TEST appends
  its script), keeps a login shell on tty1 (a session of its own, tty1 its
  controlling terminal; started again when it exits), reaps orphans, and
  on BusyBox's poweroff/reboot/halt signals (USR2/TERM/USR1; the power key
  runs poweroff) sends everything TERM, then KILL, syncs and reboots.
  `test/poweroff.sh` checked it in MAME.
- Power-off switches the Lisa off, as the boot ROM does ($FE2DDE): the
  floppy controller's interrupts on (its line says when a command is
  done; ours stay masked), both drives ejected, the controller put to
  sleep ($89), then $21 to the COPS ("power off now, timer off"). The
  command goes through the ROM's own COPSCMD (jump table $FE00A8): a copy
  in C completed the handshake (port A written, COPS-ready PB6 low, the
  port driven until PB6 is high) but the COPS didn't act on it; MAME, which
  runs the real COPS code and suspends the CPU when it switches the power
  off, went off only with the ROM's. If it's still on after 2 s, a message
  says so. (In the MAME trace, a powered-off Lisa shows the same PC every
  second.) Checked on the real Lisa: it switches off.
- fetch is on the Lisa (fetch.c -DLISA: a Lisa 2, its screen, 5 MHz, and
  /dev/profile's size), ~8 KB of the root.

Measuring the static size: `size vmlinux`, and per object the symbols that
survive the link (nm of each .o against nm of vmlinux), which is what
pointed at locks.o and mtdchar.o. Next: fs/namespace.o (33 KB: the new
mount API's system calls), the scheduler (~90 KB, not configurable in
7.x), BusyBox's own per-process data and stack.

## The MMU (2026-11-30: user programs in a context of their own; the real Lisa too)

The Lisa's MMU: four contexts, each 128 segments of 128 KB. A segment has
an origin (SOR: the physical address >> 9) and a limit and mode (SLR: bits
11-8 the mode -- 4 read-only stack, 5 read-only, 6 read-write stack, 7
read-write, 9 I/O, C invalid, F the ROM -- and 7-0 a length in 512-byte
pages). An ordinary segment reaches pages 0..n-1 (length 0x100 - n), a
stack segment pages p..255 (length 0xFF - p): so a segment's start, or
its end, never a middle. Supervisor mode always uses context 0; user mode
the one the SEG1/SEG2 latches choose ($FCE008/A, $FCE00C/E). The 68000
can't resume after a bus error, so this is protection only: no paging,
no swap (yet).

Linux is still built without an MMU (one address space: a pointer means
the same everywhere). `arch/m68k/68000/lisa/mmu.c`:

- The registers are reached in setup mode ($FCE010 on, $FCE012 off), where
  an address with bit 14 of its segment offset clear is the ROM or the
  MMU's registers (SLR at seg << 17 | $8000, SOR at +8, of the context the
  SEG latches choose), and only one with bit 14 set is RAM. So
  lisa_mmu_get/set run from .text.hot (the kernel's first text, $4000:
  bit 14 set; checked at boot), interrupts masked, with no stack access in
  setup mode.
- The limits are measured at boot: an ordinary segment 4 pages long, a
  stack segment of length $F7, and a read-only one are tried on a page at
  $400000, with a probe whose bus error ints.c turns into a return
  (lisa_probe_fixup). MAME's stack segments reach from page 0xFF - length;
  if the real one counted from a page later, mmu.c adjusts. If anything
  else is off, user programs stay in context 0 (as before).
- Context 1, for user programs: RAM where it is, but not the vectors, the
  kernel's code or data (below __init_begin: the freed init pages after
  it may be a program's), the screen, the I/O space or the ROM; the romfs
  (BusyBox's code) read-only. A segment with two kinds of page (where the
  kernel's data meets the init pages, or the romfs's ends meet RAM) is
  read-write. Then the SEG latches stay at 1: nothing to do on a context
  switch, and the kernel (context 0) still sees everything.
- A bus error in a user program is now SIGSEGV (the log says where).
- Signal handlers return through code the kernel writes on the user stack
  (as Linux with an MMU does: signal.c), not through ret_from_user_signal
  in the kernel's code, which they can't reach now. That was the first
  thing context 1 caught: sh's first signal.

`LISA_TEST=test/mmu.sh` (which also builds `test/*.c` into the root)
checks it with `mmutouch r|w ADDR`: the vectors, the kernel's code and
data, the screen, $400000, the I/O space and a write to the romfs are
killed (139); its own code, stack and a romfs read are not. In MAME:

    context 1: 07:6b7 700 08:500 800 09:500 900 0a:700 a00 ... 0f:740 f00

(segment 7 from $E9000, the romfs's whole segments read-only, segment F
up to the screen.) The real Lisa gave the same table, and the same limits
as MAME's ("reaches 7 no 8 yes 9 yes": stack segments from 0xFF - length).

MAME: its fdc_ram (nvram/lisa210) is saved at exit, and one saved with the
floppy controller mid-command ($87/$88 rather than $85/$CC) stopped the
ROM finding the ProFile on the next run ("Startup from" menu). Delete it.

### Windows (2026-11-30): each process sees only its own memory (the real Lisa too)

Memory a program gets is scattered among the kernel's in the 128 KB
segments (uClibc's malloc grows its heap by small mmaps), so with RAM where
it is, a segment can't show one process's memory without its neighbors'.
So each private mapping (do_mmap_private in mm/nommu.c: a program's data
and stack, each heap block, a copy of a file) is shown to its process
through a window: logical segments from $200000 (past the RAM) to the I/O
space, one per 128 KB of the mapping, onto where it is in RAM. The vma has
the window's address (what the process sees), the region the memory's.
Context 1 is then only the romfs (read-only, where it is: XIP code, whose
addresses are in the programs) and the current process's windows; the
kernel's context 0 has the same windows (copy_to_user and the rest work
on the process's addresses), and all of RAM as before.

- mmu.c: the windows of each mm (mm->context.lisa: a table of its 110
  segments, 440 bytes), lisa_window_map/unmap/resize, and lisa_switch_mm
  (switch_mm and activate_mm, asm/mmu_context.h) loading the next
  process's into both contexts and clearing what's left of the last's
  (lisa_mmu_load: a run of segments, from the setup-mode code at $4000).
  destroy_context frees the table.
- mm/nommu.c: the window made in do_mmap_private (and for a shared copy),
  dropped in delete_vma; access_remote_vm (ps's /proc/N/cmdline) and gup
  find the memory through nommu_vma_phys (mm/internal.h); a window can't
  be partly unmapped (uClibc unmaps whole blocks; it'd be EINVAL), and
  mremap resizes it in place.
- Direct mappings (the romfs's XIP code) stay where they are. A shared
  mapping of a ramfs file would be too, and out of reach (nothing does).
- `lisa_mmu=off` on the kernel's command line leaves user programs in
  context 0, with everything, as without an MMU.

`test/mmu.sh` in MAME: the vectors, the kernel, RAM ($180000, $1C0000:
other programs' memory), the screen, the I/O space, a window it doesn't
have, and writes to the romfs (its own code too) are killed; its own stack
($201F32: a window) and romfs reads aren't; ps and pipelines work. Against
lisa_mmu=off: the same memory free after 20 programs (both 8 KB down: the
kernel's caches), and a pipeline of 400 64-byte blocks (a switch each) as
fast (10.5 s, 10.7 s off): reloading windows doesn't show. 216 KB
available at the prompt (220 without windows). The real Lisa gave the same
table.

### System calls (2026-11-30): a program's pointers only into its own memory

Without an MMU, access_ok is always true: read(fd, p, n) with p anywhere
(the kernel, another program) wrote there. On the Lisa (asm/uaccess.h)
access_ok asks lisa_user_room (mmu.c) how much of the caller's memory
there is from p on: its windows, and the romfs -- its code, and its
constants (elf2flt's -move-rodata puts .rodata in the text, so a path
like "/dev/tty1" is in the romfs: refusing the romfs stopped init). The
romfs is only for reading: the writing ends of the user copies
(__put_user_fn, raw_copy_to_user, __clear_user in asm-generic/uaccess.h)
also want the address at lisa_user_wbase ($200000, the windows) or above.
strncpy_from_user and strnlen_user (which don't use access_ok for the
whole count) stop where the caller's memory does. Kernel threads, and
lisa_mmu=off, can still pass anything.

`test/mmu.sh` (mmutouch s|S|o: write(2) from, read(2) into, open(2) a
path at an address): the kernel's code and data, other programs' RAM, the
screen: EFAULT; read(2) into its own code (the romfs): EFAULT; write(2)
from its code, and both ways on its own stack: fine. In MAME, against
lisa_mmu=off on the same kernel: 2-5% slower (dd 400 x 64 bytes 4.9 s,
4.7 off; ten program starts 15.0 s, 14.6).

Checked on the real Lisa: the same table.

- The origins are checked at boot as well (lisa_mmu_adder): a 32 KB buffer
  of its own addresses read through a window at every page offset of a
  segment (16384 reads); a wrong one turns the windows off. The real Lisa
  gets them all right, as MAME.
- reboot: the ROM starts as after a real reset, in setup mode (its first
  read is the MMU's $FC8000), which the reset instruction doesn't give it,
  so it took a bus error (to the kernel's handlers, still there: a panic).
  lisa_mmu_rom (in the setup-mode code at $4000) turns setup mode on and
  jumps. Works on the real Lisa (MAME's ROM then stops at error 46: the
  emulated ProFile, test/reboot.sh).

### The real Lisa's RAM (2026-11-30)

One boot in four or so had a bit flipped, 0 to 1, in the odd byte of a
long (the 68000's D0-D7): BusyBox's GOT read 0x6B386 for 0x4B386 (bit
17), so every start of it failed ("reloc outside program": the bad word
was in the page cache), and once the loader's stack gave 0x9E20CC for
0x1E20CC (bit 23: a bus error, before Linux). Not MAME, not the MMU (the
loader runs on the ROM's map): the RAM, or a board's contacts. binfmt_flat
prints the GOT through the window and in RAM when it fails, to tell.
`nugget-memtest.image` (memtest.c, booted as stage 2 would be) tests all
the RAM but itself and the screen, over and over (addresses, complements,
zeros, ones, random; each read twice), counting the bits wrong on each
data line, the errors in each 128 KB, the last four, and level 7 (parity)
interrupts: ~2 minutes a pass.

Solved 2026-12-03: not the RAM (new, and the memtest clean) but a poorly
seated connection inside the Lisa. Warm, it had flipped screen pixels,
garbled a menu item and killed apps (SIGSEGV, SIGBUS) -- with the kernel
and apps of the last commit too, and during the boot loader's loading bar
(our code unchanged there for days), so not software. Reseated, the
latest image runs clean. A boot now and then showed the vertical retrace
(diagonal lines) and garbage scanlines at the bottom: the video timing,
on the same fault, it seems.

## Swap (2026-11-30: whole processes to the ProFile; the real Lisa too)

Measured first (test/frag.sh, test/bigmap.c): three small programs in the
background left 56 KB free and the largest mmap 16 KB, and a 28 KB dd
couldn't start. `arch/m68k/68000/lisa/swap.c` swaps whole processes, as
Unix did before paging (the 68000 can't restart an instruction after a
bus error: no faulting a page in, a process is all in or waits):

- out, when do_mmap_private finds no memory (an exec, a malloc): the
  process least recently switched to whose tasks all sleep (not init, not
  in exec, not exiting), its private copies written to 4 KB slots of the
  swap area -- the ProFile's last 1 MB (profile.c; /dev/profile is that
  much smaller) -- their pages freed (nommu_region_release: out of the
  region tree, vm_start 0, the slot in vm_region.lisa_slot), its windows
  out of the MMU, and its tasks given TIF_NOTIFY_RESUME.
- in, in the process itself: before it returns to user mode
  (do_notify_resume), or when the kernel first reaches for its memory
  (access_ok, through lisa_user_room): new pages (another process out for
  them, if need be; after ~20 s of no room it's killed), the slots read
  back, its windows set where they were. ps reads a swapped process's
  /proc/N/cmdline from the ProFile; gup refuses one.
- locking: nommu_region_sem for writing around regions going and coming;
  each process's swap_lock, taken by another process only with trylock
  (and its mmap_lock too); /dev/profile copies to and from user memory
  outside pf_mutex (a copy may wait for its process to come back, which
  reads the ProFile).
- what isn't covered: kernel code that reaches a process's memory without
  access_ok (binfmt_flat's GOT loop: no process in exec goes out), or an
  access_ok and a __get_user with a sleep between (none known).

Swapping frees memory in pieces, and alloc_pages_exact wants an aligned
power of two: with 160 KB free after swapping the largest block was 16 KB.
The windows don't care where a mapping starts, so on the Lisa it's
alloc_pages_run (mm/page_alloc.c): the shortest run of free blocks side by
side that holds the pages, wherever it is (blocks the buddy allocator
can't join, neighbors of different parents, still make one), the
watermark checked for the pages wanted (__isolate_free_page's check of a
whole block refused a 128 KB block for 28 KB).

`test/swap.sh` (test/swapcheck.c: 28 KB of a pattern, a sleep, a check):
three asleep, a 64 KB mmap -- three processes out (32, 40, 40 KB), the
mmap fine, the three back with their data the same, ps fine meanwhile. The
same on the real Lisa. 224 KB available at the prompt (the normal image).

Next: the kernel's own allocations (the page cache, slab) can't call
swap yet (a shrinker could).

### Compaction (2026-12-01)

Free memory is often enough but in pieces. The windows mean a process's
memory can be anywhere, so `lisa_get_run` (swap.c) makes a run of free
pages by moving other processes' memory out of the way, in RAM, before it
swaps anything:

- What can move: the same processes swap could take (asleep, not init,
  not in exec, not the one asking), their private copies used by one
  process, with no page held by anyone else (page_count 1). Nothing else
  moves: slab, page cache, kernel stacks, the RAM disk's files.
- Which range: a map of each page (free, can move, fixed), and of the
  ranges of n pages with nothing fixed, the one with the least to move.
  Its free pages are taken first (lisa_take_free, mm/page_alloc.c), so
  nothing moves into it; then each region in it is copied to a run
  elsewhere (alloc_pages_run), its windows set to the new place
  (lisa_window_set), and its old pages in the range kept.
- Not sleeping from the "all asleep" check to the windows being set
  (preempt_disable; the kernel isn't preemptive anyway), so none of the
  moved processes runs in between. Locks as swap's (trylock).
- lisa_room_for first: short of free pages (the watermark), not of a run,
  only swap helps, and compaction doesn't look.
- /proc/lisaswap has two more numbers: runs made, KB moved.

`test/compact.sh` (test/fragcheck.c: 4 KB mappings, every other one
unmapped, a sleep, a check): "compact: 28 KB in a row, 4 KB moved for
it", the fragcheck's data the same. In MAME most failures at the test's
memory (~104 KB free at its start) were the watermark (a single page),
which compaction rightly leaves to swap; the desktop with FrogSurf ran as
before.

On the real Lisa (2026-12-01), the first boot of this image stopped once
after the MMU's lines ("user programs run in context 1 ...") and before
"VFS: Mounted root"; the next boot of the same image went through, and MAME
boots it every time. If it happens again: initcall_debug on the command
line, to see which step it stops in.

Then, with the WiFi modem newly wired to Serial A (its connector fixed),
two panics at the prompt (an inode and a tty buffer's pointers gone wrong:
memory corrupted, nowhere in particular; compaction hadn't run, 160 KB
free), and then the boot ROM's "the disk couldn't be read": the image on
the ESProFile's card was damaged, and a fresh copy booted. MAME doesn't
show it (test/spew-run.sh, test/idle.sh: bytes arriving on Serial A, open
and closed). Suspects: the hardware (cables reseated in the open Lisa, the
modem's power). Since then profile.c refuses any write to the boot area
(below block 4096) and a swap slot past the swap area, so memory gone wrong
can't make the disk unbootable that way again.

Faster switches (contexts 2 and 3 holding other processes' maps) were
measured first and not done: 2-10 switches a second between processes with
the desktop and FrogSurf, ~16 segment writes each (~0.35 ms), under 0.5%
of the CPU. Context 0 needs the current process's windows anyway (the
kernel reaches user memory at the same addresses), so at most half of that
would go.

## The desktop: nugdesk (2026-11-30)

The Plus's desktop (Nano-X 144 KB, nxfiles 136 KB, nxapps 205 KB) can't
fit the Lisa (~200 KB for programs; the root is RAM, and the server and
its clients would swap each other in and out). `userland/nugdesk.c` is one
program, ~43 KB in the root, drawing straight to the screen: no window
server, no copy of what's under a window (an uncovered part is drawn
again, each pixel once: from the front window back, the desktop into
what's left).

- the kernel: the mouse (cops.c: the COPS's 0x00 dx dy and 0x86/0x06, as
  "Lisa mouse"), /dev/fb0, /dev/input/mice (mousedev, 720x364), 4 legacy
  ptys; a direct mapping (the screen) gets an MMU window too (do_mmap:
  lisa_window_direct; nommu_vma_phys from the region for any mapping);
  /proc/lisaswap (KB out, KB of swap, processes out, in). ~21 KB of kernel.
- the screen: the kernel's 6x11 font (mkrootfs.sh makes a header of it),
  the console in graphics mode while it runs (through /dev/tty0: its text
  and the kernel's messages not drawn over it), the keys from the console
  in raw mode. Option-N a terminal, Option-W closes, Option-Q quits.
- a menu bar (Nugget: About, Quit Desktop; New: Terminal, NugMon, Eyes;
  the clock: UTC, the Lisa's own clock isn't read yet), windows that move
  (an outline), come to the front, close; terminals (a pty and the shell;
  the VT100 codes BusyBox uses, ESC[6n answered; scrolling moves the
  pixels when nothing covers the window); NugMon (CPU from /proc/uptime,
  free, the largest free block, swap); Eyes (the pupils redrawn alone);
  About (the Plus's Action Retro logo, desktop/aboutlogo.h); the desktop's
  icons (Nugget: /, RAM Disk: /tmp) and folders of icons (double-click: a
  folder opens, a program runs in a terminal, a file in more).
- no stdio in it (printf and the time zones were 26 KB of its 58).
- NUGDESK_SCRIPT=file: the mouse and keys from a file (MAME's mouse can't
  be moved from Lua): `test/desk.sh` and `test/desk.script`. Test images
  carry only the test programs their script names (each is RAM).

Speed on the real Lisa: "surprisingly responsive". A command takes its
program's start (~1.5 s each on the Lisa). Selection redraws only the two
icon cells, so a double click's second click is read in time.

- Eyes draws its picture off the screen (480 bytes) and copies it through
  what shows of its window: drawn in place behind other windows it
  flickered black and white.
- the power key (or poweroff, reboot): nuginit writes which to
  /tmp/.shutdown before its TERM; nugdesk, at TERM, puts a notice up ("The
  Lisa is shutting down. It will switch itself off.", the Lisa's Wait
  triangle) and waits; nuginit puts the console back in text mode before
  a reboot or halt (not to switch off: the notice stays until the power
  goes). `test/deskoff.sh`.
- Booting with Alpha Lock down left the keyboard sending every letter as
  Command (Ctrl) held: ^Z for Z. Booting again without it was fine. (Not
  looked into: the keyboard log, Command-Option-Clear at the console, would
  show what the COPS sends then.)

## Files on the ProFile: pfs (2026-11-30, tested in MAME)

The first plan was a real filesystem (Minix) on /dev/profile, through the
kernel's block layer. A trial kernel with CONFIG_BLOCK and MINIX_FS grew
by 134 KB (885534 -> 1010272 bytes of text; block/ 128 KB of it), against
~150 KB free with the desktop up. Removing the RAM disk saves nothing
(/tmp is a ramfs: it holds only what's in it). So no filesystem in the
kernel: `pfs.c`, a filesystem of its own in /dev/profile, kept by a
program.

- the format (512-byte blocks of /dev/profile, 3584 on a 5 MB ProFile:
  1.75 MB): block 0 the superblock ("NUGPFS1", the size, a change count,
  the name), then the block map (a u16 a block: 0 free, $FFFF the last of
  a file, $FFFE reserved, else the next; 14 blocks), then the top folder.
  A folder is a chain of blocks of 64-byte entries (a name of up to 31,
  the size, the first block, the Unix mode, the kind: d, t text, a
  program, f). Written data, then map, then entry.
- `pfs -s`: nugdesk's helper, hfsd's protocol (hfs/hfsd.c) with the
  ProFile as drive 0 ("@0ProFile:docs:x"). nugdesk on the Lisa has MACDISK
  and PROFILE: the ProFile icon (desktop icon 2, the hard disk's picture)
  mounts at start; copy to and from it by dragging, folders, the Trash,
  Disk > Erase "ProFile"...; a text file there opens in more (a copy in
  /tmp). The first mount of a ProFile without the filesystem makes an
  empty one.
- a program there runs from a copy in /tmp (/tmp/.runN-name), in a
  terminal; the copy is deleted when the terminal closes (by nugdesk: an
  rm in the terminal's command often found no room to start; a running
  program keeps its file until it ends). pfs makes a file at its full size
  before writing it: ramfs without an MMU then keeps it in one piece, and
  binfmt_flat maps the program's code from it in place (as from the root's
  romfs) rather than loading a second copy. So a program from the ProFile
  costs what it would from the root while it runs, and nothing when it
  doesn't. One named as one of nugdesk's own (Terminal, Eyes...: /apps's
  links, copied as nugdesk itself) opens that one. A program fails to start
  when there's no room (`binfmt_flat: Unable to allocate RAM`); a test
  harness's subshells were enough to cause that (test/pfsrun.sh runs them
  plainly too).
- `pfs ls|get|put|rm|mkdir|mv|df|format`: the shell's (paths from the top,
  docs/x). The desktop's pfs and the shell's take turns (/tmp/.pfs, the
  owner's pid), and each reads the map again when the change count moves.
- no stdio or malloc (malloc brings sysconf and stdio; opendir, malloc):
  the map in mmap'd memory, folders read with getdents64. 14 KB in the
  root; while the desktop is up, an 8 KB process and the map (8 KB).
  nugdesk grew 4 KB.
- `LISA_TEST=test/pfs.sh`: the command (put, get, mv, rm, errors), then
  the desktop (test/pfs.script: the ProFile opened, fetch run from it,
  its copy of Terminal opened); what the shell saw goes onto the ProFile
  as log.txt.
  `test/pfs-check.py IMAGE` shows the tree and the log from the image.
- mklisa.py writes every block of nugget-lisa.image, /dev/profile's too:
  pfs's filesystem with the apps that live on the ProFile (mkrootfs.sh
  builds them into lisa/build/pfs: Scribble, the SDK's example). A new
  image put on the ESProFile replaces the files on it (`pfs get` them out
  first). `LISA_TEST=test/pfsapp.sh`: Scribble run from the image's own
  ProFile files.

## The Lisa's own BusyBox (2026-12-01)

mkrootfs.sh builds it (in $W/busybox-lisa, from build-userland.sh's
patched tree, again only when a config or the Plus's BusyBox changes):
the Plus's config plus `busybox-lisa.frag`. 329640 -> 291044 bytes, ~39
KB of the root (RAM, for good):

- mount went: its NFS fallback (mount host:/dir, built in even with NFS
  and CIFS off) called libbb's xconnect, which brought the C library's
  getaddrinfo, DNS, getifaddrs and sockets. With no block devices mount had
  only /proc and ramfs to mount, which nuginit does itself.
- mount's labels (volume_id's FAT, NTFS, UDF, HFS readers), CIFS, eject.

Measured from busybox_unstripped.map (each object's sections): of 333 KB,
the C library 129 (regex alone 33: sed, grep, expr, vi's search), libbb
60, hush 34; the applets themselves ~105. Moving applets to the ProFile
(as programs of their own) would free their code and regex (~50-65 KB),
but such a program needs its code in RAM in one piece while it runs, and
the largest free piece with the desktop up was 32 KB.

## Apps of their own: the SDK (2026-12-01, tested in MAME)

`userland/nugapp/` (its README): a program built with it is an app of
nugdesk's, on the Plus and the Lisa alike. nugdesk starts it with two
pipes (fds 3 and 4); it asks for windows and sends drawing commands
(nugproto.h, binary, buffered: no round trips). nugdesk keeps each
window's picture, 1 bit a pixel, and draws the commands into it with its
own drawing (fill, put_bits, text_n and frow take a surface now: fb,
stride, surf_w), then shows what changed through repaint. A window
uncovered or moved is drawn from its picture, the app not asked. Apps are
marked by their last 8 bytes ("NUGAPP1\n", build-app.sh appends it): in
/apps they're in the Apps menu, and double-clicked on any disk (the
ProFile too: run from its copy in /tmp) they start as apps, not in a
terminal. nugdesk +6 KB; Scribble (the example) 7 KB.

`LISA_TEST=test/sdk.sh` (test/sdk.script): Scribble from the Apps menu,
drawn in, typed in, double-clicked (inverted), moved, closed by its close
box (the app ends); then its copy on the ProFile double-clicked. Scribble
is in /apps only in that test's image; every image has it on the ProFile.

## The terminal's redrawing (2026-12-01, measured in MAME)

"Extremely slow to redraw on move and especially resize" (on the real
Lisa). `LISA_TEST=test/termmove.sh`: a terminal of ls /bin, resized, then
moved partly off the screen, shots a second apart. Old: the resize ~9
seconds' frames, the move ~8. Now: ~2, and the move within one. Same
final pictures (the shots' checksums). Why it was slow:

- frow (the 6x13 font's rows) took its fast way only with the whole row
  inside the clip; repaint draws in pieces, and a piece cutting the rows
  sent every cell, scanline by scanline, through put_bits (~16,000 calls
  for a 64x20 terminal). Now: the scanlines showing, the cells wholly
  inside the fast way, only the one or two cut by the clip's side slowly.
  text_n (the system font) the same.
- on a byte (a terminal's rows are), four 6-pixel cells are three bytes:
  put whole, each group's four glyphs walked down their scanlines (was
  ~10 text rows a second on the Lisa).
- a resize repainted the old outline, then the new: the window twice.
  Now the window, then only what it uncovered. A move partly off the
  screen did the same; now the window once, and the pixel copy (the fast
  way) is used when it goes down past the screen's bottom too.

Checked on the host against put_bits glyph by glyph (frow and text_n,
20,000 random strings and clips each: the same bytes).

Found on the way: the SDK's buffers (3 x 2 KB in bss) took nugdesk's data,
bss and stack from 25.6 to 32.4 KB: one 64 KB block, and no room left for
a terminal's shell (Option-N opened nothing). The buffers are malloc'd per
app now (26.3 KB), and the builds warn past 31 KB.

## The serial ports (2026-12-01, tested in a patched MAME)

`arch/m68k/68000/lisa/scc.c` (CONFIG_LISA_SCC): ttyS0 is Serial A (the
Z8530's channel A), ttyS1 Serial B. 8N1, no flow control. A plain tty
driver: the Plus's (drivers/tty/serial/macplus_scc.c) is serial_core's,
and that layer is 16 KB more of the kernel. With it the kernel grew 24 KB,
and the desktop swapped (MemTotal 544 KB, against 568 without a serial
driver); scc.c's is 4 KB (564), with its two 1 KB rings.

The hardware (the Lisa Hardware Manual 6.4, as quoted by the granny-smith
emulator's notes; MAME had it wrong):

- the registers at $FCD241 (B control), 43 (A control), 45, 47 (data),
  read and written at the same address.
- the clocks: PCLK is 4 MHz (from the floppy controller's 16 MHz), and
  channel B's RTxC a 3.6864 MHz oscillator; nothing drives channel A's
  RTxC. So A's baud rate generator runs from PCLK (WR14 $03), exact
  enough up to 9600 (19200 would be 7% off); B's from its RTxC (WR14
  $01): exact from 300 to 57600.
- level 6, autovectored. local_irq_disable() goes to IPL 5 (irqflags.h),
  so the SCC still gets in, as the Plus's does at IPL 1: the handler is
  FIQ-like (it doesn't call into the kernel).
- the drivers: Serial A RS-232 (1488/1489), Serial B RS-422 (26LS30/32,
  like the Mac's, which RS-232 devices generally take). A is the safer
  guess for a modem.

/dev/ttyS0 and ttyS1 are in the root, and BusyBox has microcom (1.3 KB):
`microcom -s 9600 /dev/ttyS0`, Ctrl-X quits. Closing a port drops DTR
(and RTS); opening raises them.

What testing showed (a 3000-byte burst in, /etc/rc out, each port):

- The ring was handed to the tty layer by a timer (as the Plus's driver
  did). On a 68000 softirqs often run past their 2 ms, and the kernel then
  leaves them all to ksoftirqd, an ordinary thread, which waited up to a
  second behind the shell: 3306 kicks, 8 timers armed, half the burst
  dropped at 9600. Now the kick hands the ring on itself, from the tick
  (each jiffy) or from the interrupt when 64 bytes wait, and wakes
  writers; the tty layer's own buffer is big, so its later delays lose
  nothing. The kick runs at IPL 5, so the SCC interrupts it (at 6 the chip
  overran). The Plus's driver has the same fix.
- The C path cost ~3500 cycles an interrupt (690 us at 5 MHz): ~65% of the
  CPU receiving at 9600, and too slow for 19200. The level 6 vector goes
  to an assembly fast path now (lisa_scc_entry, ints.c), which moves
  received bytes into scc.c's ring itself (lisa_scc_rxq: scc.c gives it
  the ring's addresses): 792 cycles (155 us), ~15% of the CPU at 9600.
  The rest goes on to the C path as before: transmit and status
  interrupts, errors, a full ring, a closed channel with a byte, and 64
  bytes waiting while interrupts were on (for the kick).
- 9600 on A and 19200 on B: every byte, both ways; microcom too. 38400 on
  B: the chip gets every byte, but the tty layer can't take 3.8 KB/s
  (the ring overflows): that would need flow control.
- The boot ROM sends ~25 bytes of noise out of Serial B as it tests the
  SCC, before Linux runs.

MAME: its Lisa leaves the SCC's interrupt unconnected, has no serial ports,
and gives the SCC the Mac's 7.8336 MHz. `lisa/mame-serial.patch` (on MAME
0.289's src/mame/apple/lisa.cpp) fixes all three. Built in the project,
gitignored (1.1 GB of source; ~20 minutes, an 85 MB binary):

    git clone --depth 1 --branch mame0289 https://github.com/mamedev/mame.git mame-src
    cd mame-src && git apply ../lisa/mame-serial.patch
    make SUBTARGET=lisa SOURCES=src/mame/apple/lisa.cpp -j10 NOWERROR=1

`LISA_TEST=test/serial.sh lisa/make-lisa.sh`, then `lisa/test/serial-run.sh`
(the ports in null modems to test/serial-host.py, at test/serial-cfg's
rates). `lisa/mame/dbg.lua` runs MAME debugger commands from
LISA_DBG_SCRIPT, as mame/dbg.lua does for the Plus (with -debug -debugger
none): how the cycles were counted.

## The WiFi modem: TCP without a network stack (2026-12-01, tested in MAME)

The Lisa has no room for Linux's networking (~650 KB of kernel). A WiFi
modem (TheOldNet's ESP8266 one, a Hayes modem that dials host:port) makes
the TCP connections itself, over the serial port:

- `userland/nugapp/nugmodem.c` (nugmodem.h, part of the SDK): open the
  port and wake the modem (+++ and ATH if it's still in a call), ATE0,
  ATV1, ATNET0 (no telnet handling: binary passes); dial (ATDThost:port,
  up to CONNECT); read, with the modem's "\r\nNO CARRIER (hh:mm:ss)\r\n"
  (the far end closed) taken out of the data: the whole line, so data with
  "NO CARRIER" in it isn't cut; hang up (+++ with a second's quiet either
  side, ATH).
- `modem` (userland/modem.c, 10.7 KB in the root): `modem at I`, `modem get
  http://host/path` (-i: with the headers), `modem -s 300 speed 9600` (the
  modem starts at 300: AT$SB, then AT&W). $MODEM, $MODEM_BAUD (/dev/ttyS0,
  9600).
- `test/fakemodem.py`: the firmware's behavior as its source has it
  (echo, CRLF results, CONNECT 9600, NO CARRIER (time), +++, NO ANSWER),
  making real TCP connections. `LISA_TEST=test/modem.sh`, then
  `test/modem-run.sh` (a web server of its own on 127.0.0.1:8080): ATI, a
  20 KB download byte for byte (decoy NO CARRIERs in it) in 26 s at 9600,
  a refused connection, a 404.

FrogSurf (not public: desktop/frogsurf): `nugnx.c` (nugnx.h, nx/nano-X.h)
is the part of Nano-X it uses, on the SDK; built with -DLISA its fetch()
goes through the modem. It builds (`LISA_FROGSURF=1 lisa/make-lisa.sh`
puts it on the ProFile), but doesn't fit yet: 82 KB of code (FrogSurf 34,
the C library 28: stdio, printf's floats, strerror's table; libgcc 6), a
32 KB block of data and stack, its 24 KB page, and its window's picture in
nugdesk (16 KB): ~170 KB, with ~110 KB free. The copy to the RAM disk
needs 128 KB in one piece and never gets it ("Opening FrogSurf..." for
good).

### Where the RAM goes, with the desktop up (2026-12-01, measured in MAME)

`test/memdesk.sh`: MemFree 64-72 KB; slab 220 KB, kernel stacks 52 (13
threads), percpu 24; programs ~88 KB in a session (nuginit 4, the login
shell 28, nugdesk 48: its 28 KB block and 20 KB of heap, pfs 8). The
largest free block: 32 KB (buddyinfo: 4 x 4 KB, 2 x 8, 1 x 32). So the
trouble for a big program isn't only the total but the pieces.

- A reserved block (128 KB taken at boot, its pages handed back to it when
  freed, a fallback for the RAM disk and programs' memory): tried, and
  taken out. Held for good, it left 64 KB free at the prompt (was 180),
  and the desktop alone ran out.
- The MMU can't join pieces: a segment maps one run of RAM (an origin and
  a length, no pages), so a window could be two runs only where it
  crosses a 128 KB boundary.
- Kept: the RAM disk's copies fall back as programs' memory does (a run of
  pages anywhere, else sleeping processes to the ProFile for one:
  lisa_alloc_run, mm/nommu.c; fs/ramfs/file-nommu.c).

### A panic after an out-of-memory kill (2026-12-01, fixed)

"Bus error ... in kernel mode" in load_flat_binary, at $207000: just past
a new program's 28 KB of data. The out-of-memory killer had chosen the
process in exec; with its SIGKILL pending, the page cache stopped reading
(read_code returned short, which binfmt_flat took as success), so the
data was left zero, its GOT without its -1 end, and our tight GOT loop
(no get_user) walked off the window. Now a short read is an error (EINTR,
or EIO), and the loop stops at the region's end. `test/oom.sh` (memhog
taking what it can, 6 rounds of programs started over and over): every
round through, the exec failures reported, the shell back after. A bus
error in the kernel at a window's address now says what the MMU had
there (lisa_mmu_explain: whose windows, the table, both contexts), which
is how this one was found.

### A second panic: select() into a swapped-out process (2026-12-01, fixed)

Found with a console on Serial B (`LISA_SERCON=1 lisa/make-lisa.sh`:
console=ttyS1 first on the command line; scc.c's polled console;
test/modem-run.sh keeps what comes in build/modem/console.log), the
desktop covering the screen's: "Bus error ... in kernel mode" in memcpy,
nugdesk's, at $207d1c on its stack, its windows out (swapped). It slept in
select() and was swapped out for a new process's memory; select() had
read the fd sets with copy_from_user (access_ok: swapped in), then wrote
them back after its sleep with __copy_to_user, which doesn't check. Now
the Lisa's raw copies and __get_user/__put_user (asm-generic/uaccess.h)
bring the process back first (lisa_user_back, mmu.c), or fail where it
can't wait; TIF_NOTIFY_RESUME, which a swapped process's tasks have, keeps
it to a flag test otherwise.

### FrogSurf in nugdesk (2026-12-01)

FrogSurf linked into nugdesk (where its source is; LISA_NO_FROGSURF=1
leaves it out)
(mkrootfs.sh: its files with -DLISA -Dmain=frogsurf_main), opened from
the Apps menu as nugdesk started again by the name FrogSurf (main): its
own process, an SDK app, its code in place in the root (no copy, no big
block). nugdesk's per-process block stays under 31 KB (23.2 KB of data
and bss with the 8 KB stack: the SDK's buffers are a page of their own
now, nugnx's queue malloc'd). But nugdesk grows from 86 to 150 KB (FrogSurf
29, the C library 30: stdio, printf; libgcc 9), and the root by 80 KB in
all with modem's 11: RAM for good. The kernel and root then miss the two
floppies (make-lisa.sh writes the ProFile image only), and with the desktop
up, programs can't start (28 KB for BusyBox), and nugdesk was swapped out
for good when FrogSurf asked for its 32 KB. So it's off by default.

Then (the same day), to make it fit:
- nugstdio.c (the SDK's: printf for %s %.Ns %d %ld %u %x %c, files on
  fds), FrogSurf built with -include nugstdio.h: the C library's stdio and
  printf's floats out. nugdesk 150 -> 135 KB; what FrogSurf brings of the C
  library now is 1.4 KB. The rest (~45 KB) is its own code.
- modem in nugdesk too (/bin/modem a link; argv[0] says which): the root
  474 KB, 56 KB more than without FrogSurf (was 80). Still past the two
  floppies: the ProFile image only.
- swap: lisa_swap_out_one tries the next process when the least recently
  run one can't go (a lock, a shared region), and says when none can.
- min_free_kbytes 16 on the Lisa (48, the Plus's, was a tenth of its RAM:
  alloc_pages_run checks it, and a program failed for a 4 KB page with
  that much free).
- tests: /etc/rc execs the test script (its shell isn't left behind,
  taking RAM); test/frogsurf.sh execs nugdesk.

`LISA_SERCON=1 LISA_TEST=test/frogsurf.sh lisa/make-lisa.sh`, then
`test/modem-run.sh 380` (the fake modem dials frogfind.com itself):
FrogSurf from the Apps menu, the modem woken and dialled, and FrogFind's
home page in its window (the search field, the links). Its picture
didn't come ("Pictures: 1 to come"), and the desktop and FrogSurf take
turns in swap (68 and 72 KB each way), which is slow.

### FrogSurf on the ProFile again, and windows without pictures (2026-12-01)

In nugdesk, FrogSurf took the desktop's memory away from everything else
for good (programs couldn't start with the desktop up, and on the real
Lisa it was slow to open). On its own now, it's 70 KB (was 98: the SDK's
nugstdio.c for its printf and files), 64 KB of code and a 16 KB block of
data and stack, on the ProFile: nothing in RAM until it's opened, run from
a copy (any run of pages now, or sleeping processes swapped out for one).

- nugdesk: its three big buffers (the request queue, the system font's
  bits, the test script's: 8.8 KB) malloc'd when the desktop runs, not
  bss; the desktop asks to stay in RAM (oom_score_adj -500: swap takes it
  only when nothing else can go, the out-of-memory killer passes it over),
  and every program it starts gives that up (execl).
- NUG_REDRAWS (the SDK): the desktop keeps no picture of the window (16 KB
  for FrogSurf's): its drawing goes onto the screen, into the parts that
  show (the windows in front, an open menu, cut out), and when a part is
  uncovered the app gets NUG_EXPOSE and draws it again. While a menu is
  open or a window is moving, its drawing waits (an exposure after). A
  scroll that isn't all on the screen is an exposure too.
- NUG_OWN_GROW: the app draws its size box (FrogSurf did: there were two);
  a drag in the content's bottom right 16 x 16 resizes, no grow strip.
  nugnx.c's windows use both (GROWINSIDE: OWN_GROW).
- FrogSurf (-DLISA): its page buffer mmap'd (malloc made 24 KB a 28 KB
  mapping), pictures 16 KB at once (48 on the Plus), and three headers to
  FrogFind (X-FrogSurf-Part-Max: 8000, -Pic-Max: 192x96, -Pixel-Aspect:
  2:3; desktop/frogsurf/FROGFIND-LISA.md, for whoever changes FrogFind).
- The serial port waits half a second for what's unsent on close, not 30
  (with nothing answering, FrogSurf sat at "Waking the modem"), and
  nugmodem.c flushes before it closes.

`LISA_SERCON=1 LISA_TEST=test/frogsurf.sh lisa/make-lisa.sh` and
`test/modem-run.sh 350`: FrogSurf from the ProFile, FrogFind's home page
through the (fake) modem, the window resized by its own box and moved,
each drawn again right. Its picture still doesn't come (FrogFind's side,
see the note). With the desktop idle (test/memserial.sh): ~44 KB free and
64 KB of page cache beside the test's shell.

### The real modem on the real Lisa (2026-12-01: banked, not working yet)

Where it was left, with a hardware fault on the bench not ruled out:

- At first nothing came back at all: a bad connector (fixed). Then the
  modem's banner came through on Serial A (microcom -s 300 /dev/ttyS0,
  on a modem reset), so the Lisa receives.
- What's typed comes back (the modem's end: unplugging it stops it), and
  Return comes back as a carriage return, but no command is answered:
  ATI, AT&F, capitals or not, CR or CR LF. `modem -s 300 at I` says no
  modem. /proc/tty/driver/lisa-scc (new: each port's bytes sent, received,
  lost, waiting, and RR0) after typing ATI and Return: tx:4 rx:4 lost:0 --
  the four bytes out, their four echoes back, nothing else. The driver
  isn't losing a reply: none came. CTS and DCD both up.
- Option-key junk sent once got "CHJ%" back: more like a far end (a
  telnet server's negotiation) than a modem's ERROR. A guess to check
  first: the modem connects to a saved host at power-on and passes
  everything through. Next: the whole banner; +++ with a second of quiet
  either side, then ATH and ATI; the modem on another machine.
- The kernel side checked in MAME meanwhile: test/sccstat.sh (the counts
  after modem at I: tx 25, rx 113), test/ttycheck.sh (the driver and its
  device nodes), test/spew-run.sh with test/idle.sh (bytes arriving on
  Serial A unasked, the port closed and then open: nothing wrong).
- Later the same day: the banner is TheOldNet's "SERIAL WIFI MODEM
  EMULATOR BUILD 04182022" (github.com/ssshake/vintage-computer-wifi-modem),
  "CONFIGURE SSID AND PASSWORD", then OK: in command mode, not online (so
  not the auto-connect guess). Capitals echo as capitals, digits as digits:
  the bytes arrive whole (no top bit set by a fast clock). The firmware
  (handleCommandMode, command, sendResult): a \r or \n ends the command
  and isn't echoed; command() starts with Serial.println() and every
  result is "\r\n" + result + "\r\n" -- ~7 bytes after a Return, where
  one came (rx:4 for ATI and Return). Its flow control isn't implemented,
  so the Lisa's RTS and DTR can't hold it back. The Return key gives \r
  (cops.c KEY_ENTER -> K_ENTER -> fn_enter), and microcom passes it as is
  (TERMIOS_RAW_INPUT | TERMIOS_RAW_CRNL). Open: why the reply stops after
  its first byte. Next try: the bytes as they come, without the keyboard
  -- hush said "bad file descriptor" to exec 3<>/dev/ttyS0, so a small
  raw mode in userland/modem.c (send a string, print what comes back,
  escaped) instead. MAME's keyboard can't type into it (natkeyboard's
  keys come out wrong and repeated on the Lisa: test/keys-run.sh,
  mame/keys.lua).

## Starting a program (2026-12-01, measured in MAME)

"A command takes ~1.5 s" on the real Lisa. `test/exectime.sh` (ten of
each, timed with the shell's own read of /proc/uptime) and a sampling
profiler (`mame/prof.lua`: the PC and SR each frame, mapped to System.map
and to the romfs's files):

                       before   after
    true (builtin)     0.08 s   0.08 s
    nop (empty C)      1.09     0.42
    busybox true       -        0.53
    ls /               1.72     0.92
    cat /proc/uptime   1.44     0.65

`test/spin.c` (18 cycles a turn): a program gets ~70% of 5 MHz, the
screen's share of RAM taking the rest, so nothing else was eating the CPU.

- The CRNG (drivers/char/random.c): never ready (no cycle counter, few
  interrupts), so every read of /dev/urandom ran try_to_generate_entropy
  first -- a few hundred ms on a 68000 -- and uClibc reads 4 bytes as each
  program starts (its stack guard), with a console warning each time.
  Under CONFIG_NUGGET it's called ready at boot (nugget_random_ready: the
  clock, the timer, low memory). Not secure; nothing here pretends to be.
  The biggest part: an empty program from 1.09 s to 0.43.
- Relocated ahead (`lisa/prereloc.py`, run by make-lisa.sh on image.bin):
  on the Lisa a program's code runs in place in the romfs (at __bss_stop)
  and its data is the new process's first window (0x200020), the same each
  exec; BusyBox's GOT (2,280 entries) and relocations were a seventh of its
  start. The script relocates each romfs program's GOT and data for those
  addresses, puts them in the header's filler ('NgPR', data, code), and
  fixes the romfs's superblock checksum (init's header is in its first 512
  bytes). binfmt_flat skips its loops when the addresses match, and puts
  each pointer back first when they don't (nugget_unrel): `PRERELOC_SKEW=0x20
  lisa/make-lisa.sh` makes every exec take that way (it ran, at the old
  speed). The ProFile's apps (copied into the RAM disk, anywhere) relocate
  as before.
- binfmt_flat's relocation table read in place after one access_ok (a
  get_user each was a walk of the windows), and the data's mapping not
  cleared before it's read over (MAP_UNINITIALIZED, honored only in exec:
  mm/nommu.c), the bss and stack cleared after: busybox true 0.71 to 0.66.
- Left: ~0.4 s an empty program, spread thin -- vfork ~50 ms, the child up
  to exec ~45, exec ~140, the C library ~40, exit to the parent ~50, the
  shell's own loop ~85 (a temporary trace, since taken out); the
  scheduler's and timekeeping's 64-bit arithmetic ~12% of it, memset and
  memcpy ~13%, alloc_pages_run's walk of every page ~3%.

## The rest of the desktop, as ProFile apps (2026-12-01, tested in MAME)

The Plus's desktop has Calculator, Settings, Wallpaper and NugEdit built
into nugdesk; on the Lisa each would be RAM for good (the root is RAM).
So they're apps of their own (the SDK's, userland/nugapp/), on the
ProFile, costing nothing until opened; each window NUG_REDRAWS (no
picture in the desktop).

- Calculator (calculator.c, 18 KB: most of it soft float): nugdesk's
  nxcalc, the same buttons, keys and clipboard. `test/calc.sh`: 12*34=
  shows 408.
- Wallpaper (wallpaper.c): the Plus's pattern editor (palette, fat bits,
  preview). The SDK got nug_desk_pattern(pat, save) (NP_DESKPAT) and the
  desktop's pattern in its hello (nug_desk_pat), and NUG_DONE (NE_DONE)
  for a request's answer. nugdesk saves it as ProFile:NugPrefs:Desktop
  (desk_save: the Plus's k/x/c through the helper, pfs -s) and reads it
  when the ProFile mounts (prefs_look, now the Lisa's too). A pattern
  change repaints only the desktop around the windows (repaint's
  desk_only): with every window drawn again too it took ~10 s in MAME.
  Picking a swatch draws only the two frames that change. `test/wall.sh`:
  a pattern picked and saved, and the same image booted again starts
  with it.
- Settings (settings.c): the date and time (the Plus's, without its
  Network and Wallpaper buttons). Set Clock writes /proc/lisa_rtc (or the
  Plus's /proc/macplus_rtc). Typing a year works now (the Plus's kept the
  digits in the year itself, so 2, 20, 202 never stuck). `test/settings.sh`
  (\cI for Tab: the script knows \n \r \e \cX): 1/1/2026, "The clock is set."
- The Lisa's clock (cops.c): the COPS keeps one on standby power -- $02
  reads it (80 Ey dd dh hm ms st: y binary 0-15, ddd hh mm ss BCD), $2C,
  sixteen $1n nibbles and $25 set it (always with the power bit on). The
  year is taken as 2024-2039. /proc/lisa_rtc as the Plus's: a Unix time
  written sets the system time and the clock, read gives the clock's; the
  system time from it at boot ("Lisa: clock ..." or "the clock isn't
  set"). `test/rtc.sh`: set, read back, ticking with the system time.
- (A screenshot shrunk for viewing shows the gray desktop as stripes:
  moire, not the pattern. Read the pixels before chasing it.)
- NugEdit (54 KB on the ProFile): nugdesk.c's own editor, made an app by
  userland/nugapp/mknugedit.py at build time (mkrootfs.sh), so the two
  stay one: the code as it is, on nugedit-shim.h (nugdesk's windows,
  drawing, the strip's menus drawn in the window, the disk helper), with
  a few changes the script makes and checks (ne_paint through the shim, a
  scroll by nug_scroll, the title by nug_title, the dialogs' disks: the
  RAM disk, the ProFile, the Nugget disk; no blinking caret: each blink
  was a row for the desktop to draw). Its main: nugedit-main.c.
  - the ProFile's files through the desktop's own helper (nug_disk:
    NP_DISK, NE_DISK each line of the answer): its own pfs -s couldn't
    get its 8 KB with the desktop up.
  - its windows ask before closing (NUG_ASK_CLOSE: NPF_ASK_CLOSE,
    nugdesk's try_close for the close box and Option-W): "Save changes?"
  - drawing: a clip (a part drawn again sends only that part's commands),
    win_redraw once a burst of events is done, the dialogs' fields drawn
    alone as they're typed in (win_redraw_r, in nugdesk.c: the Plus's
    too). Before, ten keys were ten whole dialogs, ~35 s in MAME.
  - keys to dialogs and alerts one at a time (a burst split; a document
    takes them in bursts, as in nugdesk).
  - a text file double-clicked (the RAM disk's, the Nugget disk's, the
    ProFile's) opens in NugEdit when the ProFile has it (nugdesk's
    edit_text: "s" for it, then copied and run as the ProFile's programs
    are, the file its argument: a path, or ProFile:folder:name); else in
    more, as before.
  `test/nugedit.sh`: typed, Save As to the RAM disk, then to the ProFile
  (Drive), File > Open lists the ProFile, lisa.txt opened. `test/nugedit2.sh`:
  a RAM disk note double-clicked opens in NugEdit; a change, then Option-W:
  "Save changes to "note.txt" before closing?".
- The Plus's builds of nugdesk.c (the set's and the single disk's) still
  compile; not run in an emulator with these changes.
- (2026-12-02, after the real Lisa) The ProFile's apps in an Applications
  folder (mklisa.py writes folders: a directory given is one, its files
  in it), each with its icon (the Plus's, by name: item_icon's K_MACAPP,
  and its minimized window's). The Apps menu: the built-in apps, /apps'
  and the ProFile's, by name (pf_apps_scan when the ProFile mounts);
  Settings... in the triangle menu opens the Settings app, whose
  Wallpaper... opens Wallpaper (nug_launch: NP_LAUNCH), Network... grayed
  (the Lisa has none). One way to run a ProFile program: pf_run.
- An app that ends badly is told of (app_reaped: its pid kept from
  app_gone): killed before it had a window, "couldn't start: there isn't
  enough memory" -- on the real Lisa NugEdit opened beside Calculator just
  vanished. It is memory: a program on the RAM disk runs from its copy,
  which must be in one piece; with Calculator's copy in the way (it can't
  move or swap while it runs), NugEdit's (48 KB) found no run, nor its
  private copy. And a window the desktop can't open (10 at most) is said.
- Drawing: an app's batch of commands was moved down its buffer after
  each one (memmove of up to 2 KB, a hundred times a batch: the desktop's
  time, profiled); now walked through, one move after. The pointer shown
  again once a batch, not after each command; fill's rows by stride, not
  a multiply each. NP_FRAME (a frame, one command, was four fills),
  nug_fill_pat (the desktop's PAT fill: a Wallpaper swatch was a bitmap,
  drawn a pixel at a time), NUG_DIM (the shim's was a bitmap a row).
  Apps draw on expose only (drawn at open too, then again for the first
  expose and the "Opening" notice), clipped to it (nug_clip, in nugapp),
  and nugapp merges queued exposes. In MAME: Calculator drawn once (~2 s
  from the window appearing), Wallpaper's palette ~2 s (was seconds for
  four swatches).
- NugEdit 2 KB less of stack (6 KB) and 3 KB of strerror (the shim's own).

## Scribble, a paint program (2026-12-02, tested in MAME)

The SDK's example, made a paint program in the MacPaint and MS Paint
manner (userland/nugapp/scribble.c, 31 KB on the ProFile, in
Applications): 1 bit, a 400 x 224 canvas (352 x 200 on the Plus).

- Tools: select (move, Cut, Copy, Paste, Clear), pencil (white on
  black), brush, eraser, spray, text (the 6x13 font), line, rectangle and
  oval (each outlined or filled), bucket. Three sizes, 16 patterns; Shift
  makes squares, circles and 45-degree lines. Undo (one level) swaps the
  canvas with its copy. A shape being dragged is an INVERT on the screen
  only, drawn into the canvas when the button comes up.
- Files: PBM (P4), which modern tools read. File and Edit menus in the
  window (a strip), command keys as on the Mac, and a dialog of its own
  (Open, Save As, "Save changes?") listing the RAM disk (getdents64) or
  the ProFile (nug_disk). The clipboard is /tmp/.scribble-clip.
- Memory: the canvas and undo copy come from mmap (11 KB each), with no
  malloc and no opendir (they bring in stdio). STACK=6144. Even so, two
  Scribbles don't fit beside the desktop: the second says "couldn't start:
  there isn't enough memory".
- A .pbm double-clicked (on the RAM disk or the ProFile, in any folder)
  opens in Scribble when the ProFile has it (nugdesk's pic_open, by name).
  Scribble keeps the picture's ProFile folder (doc_dir) for Save. Its
  dialogs work in the ProFile's top folder.
- Its icon (desktop/mkwmicons.py's PAINT: a picture and a brush) is the
  Plus's too, for an app named Scribble.
- Bugs found on the way: the line's Bresenham recomputed 2e between its
  two steps, looping forever on some slopes (found with prof.lua). A
  release with no drag before it now draws to where the button came up.
  Test-script drags need a wait between moves, or they arrive as one.
- The swap now never takes a process with oom_score_adj < 0 (the desktop):
  with Scribble up, the last-resort swap of nugdesk left no room to bring
  it back, and it was killed.
- The desktop: blit's byte-aligned copy is a memcpy of each row. An alert's
  long line breaks at a space.
- `test/paint.sh`: from the Apps menu; pencil, a rectangle filled with the
  bucket in a pattern, an oval, a thick line, text; Save As lisa.pbm,
  New, Open: it's back. `test/picopen.sh`: a .pbm on the ProFile and one
  on the RAM disk, each double-clicked, open in Scribble; its icon in
  Applications.
- The Plus's builds of nugdesk.c and Scribble compile; not run in an
  emulator with these changes.

## The CPU at idle, the ProFile, and the apps' copies kept (2026-12-02, measured in MAME)

### Half the CPU at idle: Command held down, by mistake

The desktop sitting still was ~52% busy (the plain prompt too). In 34 s
of an idle prompt (`test/irqs.sh`, with LISA_SERCON=1 and
test/modem-run.sh: to Serial B) there were 576 TIMER and 426 TASKLET
softirqs and 413 ksoftirqd switches, but only 4 COPS interrupts. A print
in input_repeat_key showed the keyboard repeating key 29 (KEY_LEFTCTRL, the
Command key) on every tick, for good: each repeat went through kbd_event,
the keyboard tasklet and the console's work item, with the scheduler's
64-bit sums each time.

The cause (cops.c's byte log from boot): the COPS's mouse report (00 dx dy)
had its first byte taken unread at start (lisa_cops_init takes whatever is
waiting). The next 00 began a report, the clock's reply (80 ef ff ff ff ff
ff) gave it its dy, and ef and five ff were read as keys: ff is Command
down. Now $80 always begins a reply, even in a mouse report. After:
TASKLET 0, TIMER 135, ksoftirqd 6 in the same time, and the desktop at
idle ~18% busy (was ~52%). On the real Lisa it would have happened
whenever a byte was waiting at start.

What's left at idle is the tick (HZ 25): timekeeping in 64 bits
(__timekeeping_advance, __muldi3, timekeeping_update_from_shadow's memcpy
of the timekeeper), the hrtimer queue, add_interrupt_randomness. That's
generic code, left as it is.

### The profiler was wrong too

mame/prof.lua sampled at each video frame's end. That's 60 a second to the
kernel's 25 ticks, so every sample fell at one of five points after a
tick. It now samples at random times 5-25 ms apart (a machine timer:
emu.wait in a coroutine; LISA_PROF_FRAMES=1 for the old way). The idle
figure (~55%) came out the same both ways, so it was real. But the earlier
profiles' fine detail (which tick-time function) is suspect. nugdesk's
and pfs's symbols are kept now (lisa/build/nugdesk.gdb, pfs.gdb), so a
sample in them names the function (an offset in the program file, less
its 64-byte header, against nm's addresses).

`test/everyday.sh` (the ProFile opened, Applications, a window dragged, a
menu, a terminal and an ls): even its busy stretches are now 66-77% idle,
and nugdesk's own drawing (frow, outline, text_n) a few percent. Its
everyday work is waiting, mostly on the ProFile.

### The ProFile: ~40% quicker reads, files in runs

`test/pfspeed.sh` (on the screen): in MAME the drive answers at once, so
this is the Lisa's own time.

| | before | after |
|---|---|---|
| 100 KB raw (dd bs=4096) | 3.52 s | 2.1-2.4 s |
| pfs get, 51 KB | 4.40 s | 2.36 s |
| pfs put, 51 KB | 3.48 s | 2.48 s |

- profile.c: the bytes move in the boot loader's loop (lisa/pfboot.S:
  move.b through ORA, dbra; proven on the real drive), ~22 cycles a byte
  and the VIA's wait. C's was ~54 (an indexed move, a 32-bit compare): 4 ms
  of a block. Tags are read and dropped, and written as zeros straight
  from a moveq (not clr.b: it reads first). A whole block goes straight
  to or from pf_rw's buffer, and the swap's straight to or from the page:
  no copy through pf_buf. The spare table is read as before (tags first).
- pfs.c: a file's blocks are mostly one after another (alloc takes the
  next free one), so a run of up to 8 is one pread or pwrite of the
  device, through a 4 KB buffer mapped only while a file is copied (pfs -s
  stays small). One block at a time it was lseek, read and write per
  block, three times the disk's own time. Single blocks use pread and
  pwrite: one system call, not two.
- Checked: pfspeed's file out, in, out and in again, compared on the Mac
  with the original (test/pfs-check.py IMAGE NAME OUT, new); test/swap.sh
  (now 3 x 12 KB and a 96 KB mapping: the old sizes no longer swapped)
  with 84 KB out and every swapcheck's data the same; test/nugedit.sh
  (saved to the ProFile, opened again).

### The apps' copies kept (nugdesk)

An app from the ProFile ran from a copy on the RAM disk, deleted as it
quit. Now each app's copy (/tmp/.runcK-Name, a table by its ProFile
location) stays:
- Opening it again skips the copy: in MAME Scribble's window was up and
  drawn ~13 s after the menu the first time and 4-5 s the next (it was
  ~20 s each time before these changes).
- A second of it runs from the same copy, so the code is shared, and
  Scribble beside Scribble fits. Before, it said there wasn't enough
  memory. A .pbm double-clicked with Scribble open opens in a second one
  in ~5 s.
- They're kept only while nothing needs the room. If an app can't start
  for memory, or its copy can't be made, the unused ones are deleted and
  it's tried again, once. A terminal or a ProFile shell program deletes
  them first, since the shell's programs need the room more. At most 96
  KB of them, and while MemAvailable stays over 32 KB, the oldest deleted
  first.
- A change on the ProFile where one came from forgets it: a copy onto it,
  a delete, a rename, the disk unmounted or ejected (pfc_touched, in
  hfs_ask). The shell's pfs command touches /tmp/.pfs-changed before a
  change (put, rm, mv, mkdir, format), and a copy older than it is made
  again.
- `test/appcache.sh`: opened, closed, opened again, then a picture
  double-clicked opens a second one beside it.

## Finishing touches: folders, stale copies, one clipboard (2026-12-02, tested in MAME)

- Scribble's Open and Save As browse the ProFile's folders: folders listed
  first (a folder's mark), "(up a folder)" at the top inside one,
  double-click or Return to go in. The disk button shows where
  ("ProFile:Pictures:", its end if long). Open picks the first picture, so
  Return opens it. A save goes in the folder shown, and the dialogs start
  in the picture's own folder. `test/folders.sh`: a picture in Pictures
  opened, saved there as copy.pbm (test/pfs-check.py shows it), Open lists
  both.
- The shell's pfs touches /tmp/.pfs-changed before a change; a kept app
  copy older than that is made again. `test/appstale.sh`: opened, closed,
  `pfs mkdir` from a shell behind the desktop, opened again: "Opening
  Scribble..." (copied anew).
- One clipboard, as the Mac's: Scribble's pictures (/tmp/.scribble-clip)
  and the desktop's and NugEdit's text (/tmp/.clipboard). Paste takes
  whichever was put there last (by mtime). Text goes in at the text tool's
  caret, typed, or else as a picture of it (the fixed font), selected for
  dragging. A Copy or Cut in Scribble deletes the text, so NugEdit's Paste
  is off rather than pasting old text. Scribble 33 KB (was 31).
  `test/clip.sh`: text pasted as a picture, then at a caret; Select All and
  Copy leave only the picture on the clipboard.

## Games on the ProFile (2026-12-02, tested in MAME)

A Games folder beside Applications (mkrootfs.sh builds into
lisa/build/pfs/Games), and the Apps menu lists it too (pf_apps_scan reads
both, and each app runs from its own folder: pf_dir). The icons are the
Plus's (Landmine, Doubles) and two new ones in desktop/mkwmicons.py
(SOLITAIRE, BRICKS).

- Doubles (doubles.c, 11 KB): nugdesk's built-in, as an app. On the Lisa
  it's no longer built into the desktop (DOUBLES only on the Plus set), so
  the desktop is smaller and Doubles costs nothing until it's opened.
- Landmine (landmine.c, 12.5 KB): Microwindows' game (nxmine.c, its rules
  and its guaranteed path), made again for the SDK in black and white.
  Cells are 18 x 12 on the Lisa (18 x 18 on the Plus), so they look
  square. Shift-click or the Mark button marks a suspected mine. Its
  Nano-X original has six sub-windows, which nugnx doesn't do.
- Solitaire (solitaire.c, 15 KB): Klondike, dealt one card at a time. Drag
  cards (an outline follows: cheap), double-click to send one to its
  foundation, Command-Z undoes one move. The suits are drawn from shape
  tests (integer maths, no floats) at the sizes the screen wants: hearts
  and diamonds in outline, spades and clubs solid.
- Bricks (bricks.c, 14 KB): a ball, a paddle and a wall. Hold the mouse
  button down and move to move the paddle (the SDK gets no moves without
  it), or use the arrow keys. A plays itself, F shows the frames a second.
- `test/games.sh`: the Games folder opened, each game opened and played a
  little, then the Apps menu.

### Animation, and what it cost to find

Bricks first reported 22-25 frames a second, but the screen got about 1:
- **The frames queued up.** The desktop reads up to NP_MAX (2 KB) of an
  app's commands a turn, and with Bricks running flat out it got a turn
  every 2 s or so. The pipe held about 40 frames, the screen fell behind
  in bursts, and so would the keys and mouse it has to pass on. Now the
  SDK has NP_SYNC (nug_sync): the desktop answers NE_DONE 2 when it has
  come to it, and Bricks draws the next frame only then, asleep in
  nug_event meanwhile. Waking every 40 ms to check took the desktop's
  time, and gave 1 frame a second.
- **Each frame got cheaper.** The wall's row and column come from
  tables, not 32-bit divides (library calls, ~300 cycles each). The ball
  moves in 2 ms steps, tested only on reaching a new pixel. The status
  line is drawn at most once a second, only the half that changed (text
  is the desktop's slowest drawing). The paddle is drawn only when it
  moves. The clock is read once a frame (a system call is ~1-2 ms).
- The desktop's now_ms() uses 32-bit sums from its start: it had a 64-bit
  multiply and divide (__muldi3, __divdi3) on every call, several a loop.
- Result: about 9 real frames a second, with the CPU shared. The rest is
  the round trip itself: a pipe each way, two process switches, and the
  desktop's loop, about 110 ms of a 5 MHz 68000 a frame. Much more would
  need a different design, such as the desktop drawing an app's frames
  from shared memory.

Ruled out on the way, with tools kept for next time:
- **The tick:** `lisa/mame/jiffies.lua` reads jiffies each emulated second;
  24-26 every second, none lost.
- **The screen mapping:** a temporary check on every tick compared the
  running process's MMU windows with its table (about 2,500 checks, no
  mismatch), and the desktop's window on the screen (0x1f8000) never moved.
- **The screen itself:** `lisa/mame/fbsum.lua` checksums the screen's RAM
  each second, and LISA_JIFFIES_AT adds jiffies, to line up with a
  program's own log on one clock.
- shot.lua prints when each shot was really taken. In the end the
  "stall" after Bricks was the desktop getting no turns while Bricks
  ran; the screenshots were right all along.
- A short select() sleeps one whole tick, 40 ms, whatever is asked
  (`test/seltime.sh`).

### Drawing on the screen itself, and cheaper round trips (2026-12-02, MAME)

- **The lease (NUG_DIRECT, NPF_DIRECT).** An app's NUG_REDRAWS window may
  draw on the screen itself while it's in front, wholly on the screen,
  with no menu open and nothing dragged (leases_check, each loop: the
  front window, aw_visible one piece equal to its content). The desktop
  sends NE_DIRECT 1 with the content's place, and the SDK maps
  /dev/fb0. No kernel change was needed: any process may map the screen,
  and the MMU windows do it for programs as for the desktop. The SDK then
  draws fills, patterns, frames and bitmaps itself, the same pixels as
  the desktop's (gray lined up with the screen, a pattern from the fill's
  corner). Text still goes through the desktop.
- **Taking it back (scr_touch).** Anything the desktop draws is preceded
  by ptr_hide_r(rect), so the guard lives there. Touching a leased rect
  (but not for that window's own commands: drawing_for) sends NE_DIRECT
  0 and waits up to 300 ms for the app's NP_DIRECT 0, reading its
  messages meanwhile. The SDK answers from inside nug_event, so it isn't
  drawing then. The pointer's own moves use ptr_hide_r0, which takes
  nothing back, and the pointer isn't drawn over a leased window
  (ptr_leased). A menu opened over Bricks drew cleanly, and the lease came
  back when it closed.
- The Lisa only: on the Plus the kernel draws the pointer (its own
  save-under), so no lease is given and drawing goes through the desktop.
- Bricks: 16 frames a second leased (from 9 through the desktop), 18 with
  the lighter waits below. The rest is a wake-up and a frame's work each
  40 ms tick, and frames that miss a tick wait for the next.

**Round trips** (`test/rtt.sh`, rtt.c: two processes, a byte each way):
select 42 ms, poll 37, a blocking read 33. Where 42 ms goes: the
scheduler ~22%, select ~15% (with its fd sets zeroed and copied), read,
write and the pipe ~8%, the tick, user-pointer checks, MMU loads. Spread
thin, with no one hot spot (the Plus's scheduler work, CONFIG_NUGGET, is
the Lisa's already).
- The SDK's nug_event waits in read() when there's no timeout, and in
  poll() when there is. The desktop's loop uses poll (poll_set: its fd
  set in and out as before).
- Tried and taken out: a fast path in memset for small zeroing. About 19
  calls a round trip (select's fd sets, a read's or write's kiocb and
  iov_iter, pollwake), counted by caller (a temporary table read from
  RAM with lisa/mame/memtab.lua), but no measurable change.
- `lisa/mame/dbgat.lua` runs MAME debugger commands at a set time.
  logerror wants %d (%X logs nothing), and d@ memory reads didn't work
  from it, though registers did.
- The Apps menu lists the games too, so the older test scripts' picks
  moved (calc, two, nugedit, paint, clip, folders, appcache, appstale,
  everyday: each item where it is now, by name).

### Facets (2026-12-02, tested in MAME)

A match-three game in the Games folder (facets.c, 15.5 KB). An 8 x 8
board; swap two gems side by side (a click on each, or a drag onto the
neighbor) to line up three or more. They flash and go, those above fall
a row at a time and new ones come in at the top, and what falls may make
more: each chain step worth more. A swap that makes nothing is undone,
with a beep. H (or Hint) flashes a move; with none left, the board is
shuffled. N deals again, A plays itself (the hint's moves). Seven gems,
told apart by shape and fill: a solid disc, triangle, cross and ring, a
gray diamond and octagon, an outlined square, made from shape tests at
the start (24 x 16 on the Lisa, 24 x 24 on the Plus). It draws on the
screen itself (NUG_DIRECT), or through the desktop a step at a time
(nug_sync).
- Its text still goes through the desktop while it's leased, a moment
  after its fills. Wiping the whole panel each move left it blank in
  between, so each line is now drawn only when it changes (as Bricks'
  status line).
- The Apps menu and the Games folder gained an item, so test scripts' picks
  moved again (games.script's folder clicks; the Apps menu below Eyes).
- `test/facets.sh`: from the Games folder, a hint, then 40 s playing
  itself (Score 300-510, a chain of 2).

### LisaQuest (2026-12-02, tested in MAME)

A dungeon crawl in the Games folder (lisaquest.c, 26 KB; an 8 KB stack until 2026-12-29: 4 KB now, its frames ~300 bytes at most, no recursion).
Ten levels, each made new: nine rooms in a 3 x 3 grid joined by
corridors, the stairs in one; the Golden Twiggy on the tenth, kept by a
dragon. Monsters (rat, bat, snake, goblin, slime, skeleton, orc, ghost,
troll) by depth; potions, scrolls, gold, weapons and armor (the better
worn at once). Walk into a monster to fight. X explores: the shortest way
over what's been seen to the nearest unknown, then to the stairs, a step
at a time, stopping when a monster comes into view. The pictures are 16 x
16 text in the source, sampled to 16 x 11 on the Lisa so they look square,
each cut out over the floor by a mask a pixel wider than itself; the
hero's room is lit, what's been seen stays faded, and only cells that
change are drawn (on the screen itself, NUG_DIRECT). The Plus would show a
29 x 15 view that scrolls.
- It crashed with a bus error when exploring: gcc (-msep-data) had made
  the BFS's cell number `n = ny * 40 + nx` as `&seen[ny][nx] - seen`,
  stored into a short with `subw %a5@(148)`: a word of the GOT slot for
  `seen`, its high half (0x0022) on the 68000, not its low. The queue
  filled with nonsense and the walk back read far past its array. Ints
  for the queue and the steps (3 KB more) get round it, and
  build-app.sh now refuses a program with a word or byte taken from a
  GOT slot (only slot starts, a multiple of 4: strings in the code
  disassemble as anything, and FrogSurf's did). No other app has it.
- Found with the MAME debugger: code is at 0x200040 + its address in the
  program (not 0x200000 +), which had put my breakpoints on the wrong
  instructions at first; then the queue shown on the screen.
- `test/lisaquest.sh`: from the Games folder, X a few times with walks in
  between (the dungeon is random, so where it ends differs).

### gcc's GOT bug fixed; the pointer over leased windows; games and Scribble (2026-12-02, tested in MAME)

- gcc (docker/patches/gcc/16.2.0/0002-m68k-read-a-got-slot-whole.patch):
  m68k_decompose_address took a GOT load with an addend, (const (plus
  (unspec [sym] RELOC_GOT) N)), and m68k_adjust_decorated_operand writes it
  "sym+N@GOT" -- the slot of sym+N, not N bytes into sym's. reload made one
  narrowing a pseudo with the GOT load as its equivalent memory (LisaQuest's
  short), adjust_address another storing a pointer a byte at a time into a
  packed field (-mstrict-align: BusyBox grep's cur_file = "(standard
  input)", which came out NULL, in all three BusyBoxes). Now a GOT load's
  address is mode-dependent (TARGET_MODE_DEPENDENT_ADDRESS_P: simplify_subreg
  leaves it whole) and takes no addend. LRA's hook
  (cannot_substitute_mem_equiv_p) did nothing: m68k still uses old reload
  (-mlra is undocumented). The toolchain was rebuilt (ct-ng, 10 min; the
  old one kept in the volume macplus-xtools-pre-gotfix), uClibc and both
  Plus BusyBoxes too; every program scanned clean (one hit left: a string
  in BusyBox's code, disassembled).
- make-floppy.sh: a one-disk build stopped (set -e) at listing its second
  disk's files, which it hasn't, before copying to minivmac/.
- The pointer over a leased window: the SDK draws it there (NE_MOVE brings
  its moves, NE_DIRECT 1 where it is), the desktop the part outside
  (under_m: the bits it drew, put back the same). Off before the SDK draws
  where it is, back as nug_event waits; off while the desktop draws text or
  scrolls for the window, back when NP_SYNC 3's NE_DONE 3 says it has. Facets
  and LisaQuest are played with it now; NPF_NOPTR (Bricks) hides it.
- Moves: NPF_MOVES, NE_MOVE with the button up. The SDK gives a run of moves
  or drags waiting as the last (Bricks drew a frame for each, behind the
  mouse). Bricks follows the mouse without the button, its paddle 56 wide
  (was 48), and the Options held (nug_mods: TIOCLINUX 6 on /dev/tty0; the
  right Option is AltGr, 2; the left Alt, 8). Not tried with real keys:
  MAME's script can't hold one.
- Solitaire draws directly (its drag outline at once, no message each),
  and lights where the cards dragged may go.
- An app that couldn't start for memory is now always tried again once
  (it was only if kept copies were let go): the user's LisaQuest said so
  on its first start on the real Lisa, and opened on the second.
- LisaQuest: WASD too.
- Scribble: a "Please Wait" window while the ProFile saves or opens (the
  desktop does it, drawing nothing meanwhile: the window's on the screen
  first, nug_sync); the picture written in one go; the window resizable,
  the canvas shown through a view with scroll bars; Edit > Canvas Size...
  (320 x 176 to 640 x 320; 1-5 as keys); a picture opened makes the canvas
  its own size; new eraser and bucket icons (~11 rows: the Lisa's tall
  pixels). A bigger canvas wasn't to be had in MAME: with Scribble open
  MemFree was 52 KB, and 16 KB more (480 x 272) was refused even after
  nug_room let go of the kept copies (~41 KB) -- no run that long, it
  seems. So a smaller one is offered too. Open question: one build (with a
  diagnostic reading /proc/meminfo in the dialog) wouldn't open Scribble
  at all, with no alert; the same code without it did.
- test/canvas.sh: test/paint.script, then Canvas Size 1, the size box
  dragged smaller (scroll bars), a click in one.
- Bricks left bits of the ball when the paddle moved before a serve: a
  lease given while fills sent through the desktop were still on their way
  there, and the SDK's own erase landed first, under them. A lease starts
  now only at NE_DONE 5 (an NP_SYNC 5 sent as NE_DIRECT 1 comes): drawn
  through the desktop till then.
- Bricks' ball bounced "off the air": it rested a pixel above the paddle
  (1.5 on the Lisa), and a bounce came between frames, the ball drawn
  where it got to after. Now it touches the paddle, and a bounce ends the
  frame there (step() says so; the rest of the time the next frame's).
- The Apps menu: the games in a Games submenu (opened at its item's right
  while the item's lit; its own items, and what's under it kept; letting
  go on Games keeps the menu open for a click). The test scripts' picks
  moved (Calculator 27, Eyes 43, FrogSurf 59, Games 75, NugEdit 91, NugMon
  107, Scribble 123, Terminal 139); games.script opens Facets through it.
- Solitaire lights only the pile the dragged cards are over, if they may
  go there (drop_at: up()'s, which took a drop left of the first column
  as the first column's).
- LisaQuest: the number keys too (8 4 6 2, 7 9 1 3, 5 rests).

### The desktop as a Finder (2026-12-02, tested in MAME)

nugdesk.c's FINDER (the Lisa's; the Plus's disk is full: 2 KB free):
- Folder cells 84 x 66 (were 72 x 54): "Applications" on a line, and a
  name on two lines past that (wrap2: at a space in the first line's room,
  else where it's full; the second cut with ".."). The desktop's icons
  too, in the same rows (84 wide), so the test scripts' clicks there hold;
  the Games window's moved (facets, games, lisaquest scripts).
- A View menu: as Icons, as List (check marks: mitem.check); by Name,
  Size, Kind. A list: a fixed header (the sorted column underlined; a
  click on one sorts by it), a row each, a small picture, the name, the
  size (the ProFile's from its listing, the RAM disk's by stat), the kind.
- Renaming: a click on the name of what's selected, and no second click
  within the double click's time (800 ms) nor a drag, puts a box there,
  the name selected (a key replaces it); Return or a click elsewhere takes
  it, Escape doesn't. Files on the RAM disk (rename()), the ProFile (pfs
  r); not Nugget's, nor the ProFile's Applications, Games and NugPrefs
  (the desktop finds them by name). The disks: Nugget's and the RAM disk's
  names are the desktop's (kept), the ProFile's its own: pfs n NAME (the
  superblock's; pfs ignores the name in paths, so nothing else changes);
  the open folders' paths and titles follow.
- Kept on the ProFile, NugPrefs:Desktop (the Wallpaper's pattern's file):
  "pattern=", "name0=", "name1=", "p\tN\tX\tY" (where each disk and the
  Trash are), "s\tVOL\tX\tY\tKIND\tNAME\tPATH" (each shortcut). Written
  whole each time (prefs_text; the buffers malloc'd: three static ones
  took the per-process block from 23 to 28 KB of its 31).
- Desktop icons dragged to an empty place stay there. Something dragged
  from a folder to the desktop makes a shortcut there (8 at most): its
  icon with an arrow in the corner; double-clicked, it opens what it's to
  (a folder, a file, an app: open_fi, open_item's, on a made-up folder and
  item); renamed as a disk is; dragged to the Trash, it's gone.
- The Trash keeps: what's dropped on it (or in its window) goes to its
  disk's .Trash (/tmp/.Trash; "ProFile:.Trash", hidden: the ProFile's
  listings leave out names with a dot), a same name there as "name 2" on
  the RAM disk, the ProFile's old one out first. Its icon full (I_TRASHFULL:
  the lid up at 45 degrees, off the can's top right) while anything's in
  either. Double-clicked: a window
  of both (each item knows its disk: item.vol); dragged out, from where it
  really is. Empty Trash... in the triangle menu, asked first. The RAM
  disk's Trash goes at a restart, as the RAM disk does.
- A disk's top folder minimized shows the disk's icon on its tile; the
  clock double-clicked opens Settings (its date and time).
- Its cost, measured (test: the desktop idle 50 s after the boot, then
  /proc/meminfo and buddyinfo written as file names on the RAM disk, read
  off the screen): nugdesk's file 100.7 -> 115.7 KB (the ROMfs, in RAM,
  440 -> 456 KB), the per-process block 23.2 -> 25.5 KB; MemFree 44 -> 24
  KB, the biggest free run 16 KB. NugEdit (from the ProFile) no longer
  starts on a fresh boot ("there isn't enough memory", even retried);
  before, it opened. Not yet answered.
- make-floppy.sh: a failed userland build stopped nothing (its output went
  through grep, whose status the pipeline had): a Plus disk was written
  without the desktop. Now it stops (pipefail, there).


### The desktop as a Finder, continued (2026-12-02, tested in MAME)

- View > Arrange: the desktop's icons back where they start (the disks
  and the Trash), the shortcuts in columns to their left. Only while the
  desktop has the focus: a click on it (or an icon) since the last on a
  window, or no window open (desk_focus, desk_focus_w).
- A shortcut to a folder opens titled with the folder's own name.
- Renaming what can't be: "Unable to rename this item."
- Empty Trash on the RAM disk did nothing: rm (a job: vfork, exec) exited
  badly, with ~24 KB free. The desktop deletes it itself now (rm_tree:
  8 deep at most, its path on the stack).
- Bricks (NPF_NOPTR): the pointer was hidden when any of its box touched
  the game, so on the title bar too. Now hidden only with its tip in the
  game; otherwise cut off at the game's edge (ptr_lease_bits, as for the
  apps that draw their own).
- The loader (stage2.c) draws the Plus's penguin (floppy/icon.h) above
  "NUGGET LINUX": doubled across and 32 rows stretched to 44, square on the
  Lisa's tall pixels. 280 bytes; make-lisa.sh mounts floppy/ for it.
- NugEdit from the Apps menu, with a shell alive beside the desktop (as
  after typing nugdesk at the prompt), kernel log on Serial B: "Allocation
  of length 28672 from process 19 (exe) failed" (binfmt_flat: its data;
  its code runs from the RAM disk's copy), with 24 KB free in 4-8 KB
  pieces, after three processes swapped out and no compaction run. The
  pre-Finder desktop fails the same way there (48 KB free); with no shell
  beside it (exec nugdesk) it opens, the new one doesn't. The margin is
  ~10-20 KB. MemTotal 520 -> 508 KB (the bigger ROMfs), nugdesk's VSZ 180
  -> 196 KB.
- Why compaction and swap don't save it: the desktop launches with vfork,
  so through the child's exec its memory is the child's too (not all its
  tasks asleep): it can't move or go out, and it's the biggest thing
  there. What can move (the shell, pfs) isn't enough, and what's fixed
  (slab, the page cache, the RAM disk's files) stays.
- dicons no longer data (filled in main): 1.9 KB less of the file.
- Tried: apps started by a small helper (nuglaunch: the desktop asked it
  over a pipe, the app's pipes named ones in /tmp), so that the desktop,
  not in a vfork through the exec, could be moved. It worked, and didn't
  help: the shortage is of free memory in all, not of a run (compaction
  needs the total first, lisa_room_for), and the desktop never swaps
  (oom_score_adj). It cost ~15 KB (its 6 KB file, its block, a task) and,
  that short, the out-of-memory killer took it and pfs. Taken out.
- Where it goes with the desktop up and NugEdit asked for (Serial B,
  shell builtins only: cat couldn't start): MemTotal 500, MemFree 20,
  slab 232, kernel stacks 48, percpu 24, programs' memory (MmapCopy) 132
  (the desktop's 60), the page cache 36.

### No printk (2026-12-02, tested in MAME)

The kernel measured, by what's linked (each symbol of vmlinux, its size,
put to its object through vmlinux.a's): 856 KB of code and 154 KB of data
in RAM for good (and 60 KB of init, freed), 940 KB of code in all. The
most: the scheduler 85, the VT 55, fbdev 42, /proc 43, time 40, the Lisa's
own code 40, printk 37 (and every message's text, everywhere). Nearly
every option that could go had gone; printk hadn't.

- lisa_defconfig: CONFIG_PRINTK off. 89.6 KB: code 39.7, data 43.5, bss
  6.4. kbuild.sh turns it back on for a LISA_SERCON=1 build (debugging,
  the messages on Serial B). What's lost: the kernel's messages, on the
  screen under the logo at boot (the logo stays: early.c draws it
  itself), in dmesg, and a panic's or the out-of-memory killer's words.
- With the desktop up, idle: MemTotal 500 -> 592 KB, MemFree ~20 -> 116,
  a 64 KB block free again (buddyinfo 6 1 2 0 1). NugEdit opens on a
  fresh boot again, and test/nugedit.sh goes through (Save As to the RAM
  disk and the ProFile, Open). test/games.sh: each game opens.
- LISA_VERBOSE=1 lisa/make-lisa.sh: printk back (the messages on the
  screen at boot, dmesg), for ~90 KB. kbuild.sh sets LOG_BUF_SHIFT 12 as
  it turns printk on: with printk off the setting goes, and back on it was
  the default 17, a 128 KB log (the kernel 200 KB bigger, not 90).
- Slab is still the most (216 KB): next, what's in it.

### The boot shown without printk (2026-12-02, tested in MAME)

With no messages, the screen was the logo alone on white (~6 s), then
black and empty (~9 s) till the shell's banner. Now:
- The loader's screen (stage2.c) a little lower (the penguin at row 98,
  the name, the bar at 234, its line at 258: about the middle), its text
  in the kernel's 6x11 font doubled across (was 8x8), as the kernel's.
- The kernel (no printk) keeps it, and says what it's doing on its line,
  the bar filling: STARTING LINUX (1/8, setup_arch), STARTING THE DEVICES
  (4/8, a subsys_initcall), STARTING THE SYSTEM (7/8, late_initcall_sync):
  lisa_boot_status, early.c, all __init.
- CONFIG_FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER: fbcon takes the screen
  at the first text (the rc's banner), not at macplusfb's probe; the probe
  no longer blacks it, macplusfb_open does as fbcon takes it.
- LISA_VERBOSE=1: as before (the logo and the messages on white).

### Scribble: the oval and the bucket (2026-12-02, tested in MAME)

The oval tool lagged, and a fill inside an oval took the CPU for good
(Scribble couldn't even be quit).
- The fill got out: an oval's top and bottom rows were drawn as a left
  and a right half, and with an even width the middle pixel between them
  wasn't drawn (the very top and bottom rows not at all). Now one span
  there. A host test (each width and height to 640 x 364, each line
  width, a flood from the middle): 0 of 10806 ovals leak.
- The fill was a pixel at a time (a call and a row multiply each): the
  whole canvas took the 68000 about a minute, with no events meanwhile.
  Now on the canvas's bytes (8 at a time where a byte's all one color),
  a row's address once a row, the pattern pass on the rows it touched
  without a divide. A dropped seed (the stack full: a busy region was
  left half filled, before as well) now brings a rescan of the pixels
  beside the changed ones. A host test against a plain flood: 0 of 3000
  random canvases differ.
- Each row's half-width once (oval_rows), not three times each with a
  square root and divides, in 32 bits that hold (A^2 dy^2 overflowed past
  ~200 pixels: wrong widths on big ovals).
- The outline shown while dragging: rows with the same span inverted as
  one fill (each fill is a message to the desktop), and a drag passed over
  when another is already waiting (nug_queued, new in the SDK), so the
  outline keeps up with the pointer instead of trailing it.

### What's in the slab (2026-12-02, measured in MAME)

A temporary probe in mm/slub.c (pages and live objects per cache, and
each live object's caller in a hash, summed by caller in the kernel: a
seq_file can't grow past a page that short of memory; read with the
shell's own read, cat couldn't start), with the desktop up: 57 pages, 228
KB, of which objects 174 KB. The most: the tasks (12: task_struct 1216 and
sighand 1296 each, ~36 KB), 13 superblocks (1 KB each, the kernel's own
mounts), the console's text (8 KB), inodes and dentries (~19 KB), the
devices (~17 KB), 12 workqueues (~10 KB), /proc's entries (58, 7 KB).
slab_nomerge (to see the merged caches) left too little to run the test.

- An emptied slab goes back at once on the Lisa (MIN_PARTIAL 0; the Plus
  keeps one, for Nano-X's socket traffic): the 8 KB cache kept two pages.
- No kswapd on the Lisa (kswapd_run returns): a thread is ~7 KB, and an
  allocation short of memory reclaims for itself.
- Kernel threads share kthreadd's signal handlers (CLONE_SIGHAND, with
  CLONE_VM: they have no mm), not a 1.3 KB copy each: sighand 12 -> 5.
  Only the usermode helper touches a kthread's handlers (SIGCHLD).
- With the desktop up, idle: MemFree 116 -> 132 KB, slab 216 -> 204,
  kernel stacks 48 -> 40. test/nugedit.sh and test/games.sh go through.
- Left: the superblocks (failfs, nsfs, pidfs, anon_inodes, pipefs, shmem's
  own mounts: needed by things that might be used, ~1.7 KB each), the
  idle-worker rules (already one kept, 30 s), half-full slabs (task_struct
  5 pages for 12 that fit in 4: what's freed is wherever it was).

### A mapping in two runs of RAM (2026-12-03, tested in MAME)

A private mapping needed one run of RAM as long as itself (a window maps
a segment onto one run), and that's what failed first as memory went to
pieces: NugEdit's 28 KB data, its 53 KB code's copy. Now it can be two:
a stack segment reaches a segment's last pages, so the window starts
partway into a segment, its first piece (the first run) filling that
segment's top, the rest (the second run) from the next segment's start.
The process sees one mapping.

- vm_region: lisa_split (the first run's bytes, from vm_start; 0: one
  run) and lisa_phys2 (the second's). lisa_region_phys(r, off) says where
  an offset is; nommu_vma_phys, the frees (region_free_pages), the
  zeroing, a file copy's reading (into each run), access_remote_vm (to
  the join: the caller asks again) and a shared copy's window follow it.
- do_mmap_private: one run (alloc_pages_run), else two (lisa_take_runs:
  the longest first run that's there, up to a segment), and only then
  compaction or swapping (lisa_get_run). A file's copy too.
- mmu.c: win_place puts a window anywhere (the first segment a stack one
  when it starts partway: its origin 128 KB less the piece below the
  run); lisa_user_room knows stack segments; unmap counts the segments a
  window spans; a window that starts partway isn't resized (mremap says
  ENOMEM: realloc copies).
- swap.c: out, page by page through lisa_region_phys; back, one run, or
  two again where its window starts partway (the first exactly the piece
  that fills that segment), else compaction or swap as before. Compaction
  leaves a split region where it is (it can still go out).
- lisa_split=force on the command line: every anonymous mapping split
  (testing). /proc/lisaswap's last number: how many were.
- test/split.sh (test/splitcheck.c), forced: the mapping starts partway
  into a segment, its bytes kept, write(2) from it and read(2) into it
  across the join, realloc growing; just below it and just past it out of
  reach (SIGSEGV); the MMU's checks as before (mmutouch). Forced too,
  test/nugedit.sh and test/games.sh go through, swapping split regions out
  and in. Not forced: the same, and MemFree 128 KB with the desktop up.

Found on the way: since printk went (5eb06c7) the windows had been off.
The setup-mode code has to run where bit 14 of a segment offset is set
($4000), and .text.hot, its place, moved to $2000 as .text.unlikely
shrank: lisa_mmu_code_ok failed and user programs stayed in context 0
(no protection, no swap). Now, if it isn't where it should be, it runs
from a copy in a small kmalloc whose address is (its branches relative),
called through wrappers (lisa_mmu_get and the rest).

### LisaQuest's new pictures (2026-12-03, tested in MAME)

- The hero and the monsters: 32 x 32 characters from the Doomsphere set
  (CC0), each its first (front-facing) frame, squashed to 32 x 22 for the
  Lisa's tall pixels (a row inked where 45% of what it covers was: thin
  lines kept better than the nearest row). The monsters renamed to fit
  them, the same strengths in the same order: goblin, skeleton, dark elf,
  orc, ghoul, skeleton knight, werewolf, vampire, owlbear, dragon (was
  rat, bat, snake, goblin, slime, skeleton, orc, ghost, troll, dragon).
- The floors, corridors, walls, doors and stairs: "Tileset 1bit Color" by
  Clint Bellanger (CC-BY 3.0, OpenGameArt), a 16 x 16 tile to a cell,
  twice as wide and its rows to 22. (Two by two at full detail looked
  busy, and made four little doors of a door.) Gold is its chest, 16 x 11
  as a thing; the potion, scroll, weapon, armor and Twiggy are still
  LisaQuest's own.
- Cells 32 x 22 (were 16 x 11): the 40 x 20 map no longer fits; the view
  (21 x 12 cells) moves as the hero nears its edge -- the code the Plus's
  smaller screen had, which on the Lisa had never been needed.
- userland/nugapp/mkquestart.py makes lisaquest_art.h from
  userland/nugapp/art/ (CREDITS.txt); run by hand, the header kept in the
  tree. c in the game shows the credits (the start says so). The README's
  credits are to have them too once the Lisa work is public.
- Scrolling painted the view a cell at a time, slowly: each cell was up
  to five drawings (terrain; a thing's mask and picture; a creature's),
  each a word at a time in nugapp.c's direct path (masks, shifts, three
  bytes read and written a word). Now each cell is made in memory
  (compose_cell) and a row's run of changed cells goes out as one drawing;
  and nug_bits copies a drawing that starts on a byte and lies inside the
  window a row at a time (memcpy), for any app. A whole new view (a test
  key moving the hero across the level, taken out again) appeared within
  one 0.3 s screenshot; before, it painted across in rows. test/games.sh
  goes through.
- fetch (the Lisa): "Lisa MMU" in its OS line while user programs run in
  context 1 (its own stack is a window's, from $200000), else "no MMU".
- The same for what isn't a plain copy: the desktop's blit (an icon is a
  mask and a picture, each 64 put_bits calls, each checking the clip and
  building masks) and the SDK's direct nug_bits, when all of it is inside
  the clip or the window, go a row at a time, a word shifted once and put
  in its three bytes. Checked against shots of the build before:
  test/folders.sh identical in all 17 (the desktop, folder windows, their
  icons); test/games.sh identical where nothing's moving (Facets' gems),
  the rest caught at other moments (drawing is quicker), the cards' suits
  as they should be.

### The pointer smoother (2026-12-03)

The pointer moved choppily, the outline of a window dragged smoothly:
- It was kept by its byte (under_x, by 8): a move of less than 8 pixels
  across, on the same row, wasn't seen as a move, so it went across in
  jumps of 8. Now its x is kept to the pixel (under_px).
- It was taken off whole, then drawn again: off the screen between, which
  the screen showed as flicker and lag. Now it moves in one pass down the
  screen, as the Plus's kernel cursor does (mpc_place): each row the old
  one's pixels put back, then the new one's drawn (and saved).
- It's drawn as soon as the mouse's bytes are read, not after the rest of
  the loop (the apps' messages, the terminals, the ticks).
Tested in MAME (its script moves the pointer, not the mouse): moves of a
pixel across and down over the desktop and a window, nothing left behind.
(A script is read 2 KB at most: a longer one stops there.) The Plus's
disks still build (the base disk's 2048 bytes free: no desktop on it).

### The menu bar, as System 7's (2026-12-03, tested in MAME)

With an app's window in front, the bar is the app's: the triangle menu
(Shut Down, Settings ... as before), the application menu (the app's name,
bold: the apps open, a check by the one in front, Nugget, and Quit, Cmd-Q),
then File, Edit and the app's own. With the desktop in front: the triangle,
Nugget (the same menu, without Quit), Apps, Disk, Edit, View.
- The protocol (nugproto.h): NP_MENUS, all of an app's menus in one
  message (a menu: 0xff, len, title; an item: id, key, flags, len, label;
  len 0 a line), and NP_MENUITEM, one item's gray or check changed. The
  desktop sends NE_MENU, the id, to the window in front.
- The SDK gives every app File (Close Cmd-W, which the desktop does itself,
  as the close box; Quit, the application menu's, the same for all) and Edit (Undo, Cut, Copy, Paste, Clear,
  gray until turned on). userland/nugapp/README.md has the calls.
- nugdesk (APPMENUS, the Lisa's): the bar's titles from bar_k[] (the
  desktop's menus, the app's, the switcher), set again by bar_check() in
  the main loop when the app in front or its menus change (and no menu is
  open). Command-keys go to the bar before the app: a letter with no
  enabled item goes on to the app as a key.
- Scribble and NugEdit: their menus moved from the strip in their windows
  to the bar (16 pixels more of the window for the picture or the text);
  each sets what's gray just before it waits. The games have File: New
  Game (Cmd-N, sent as their N key).
- The tests that used the strip (paint, canvas, clip, folders, nugedit)
  choose from the bar now, and the window's clicks are 16 higher; all
  pass, and games.

### LisaQuest's inventory and character (2026-12-03, tested in MAME)

LisaQuest has a pack now (12 things; fewer on a smaller screen, as many rows
as fit): five weapons (dagger to war hammer), four armors, two shields, two
helms, three rings (strength, warding, mending), four potions (healing,
strength, vigor, insight) and four scrolls (mapping, teleportation, enchant
weapon, enchant armor); the better kinds deeper down, now and then a +1.
The first of each sort found is put on at once; the rest wait in the pack.
- Its menus: File (New Game, About LisaQuest...: the credits and the keys),
  and Hero (Inventory... Cmd-I, Character... Cmd-L, Drink, Read, Rest,
  Explore Cmd-E, Go Down Cmd-D), grayed as they can't be done.
- The Inventory, the Character and About are modal dialogs over the map, as
  the Mac's: a double border, round buttons, the default ringed (Return),
  Escape to close. The inventory: a row picked (arrows, a click; a double
  click uses it), Wield/Wear/Put On/Take Off (no turn), Drink/Read (a
  turn: back to the map), Drop; what it does and the hero's attack and
  defense under it. Closed, only the cells under it are drawn again.
- With NUG_DIRECT fills reach the screen at once and text comes after,
  through the desktop: so a picked row is filled black, then its text white,
  never a fill over text (an invert would land under the text).
- test/questui.sh: the inventory, a cap taken off, the character, the Hero
  menu, About.
- American spellings everywhere in the project now (the user's wish):
  gray, color, center, armor, defense... (only our own lines in the
  patches, and the same in src/linux and desktop/microwindows).

### Bubbles (2026-12-03, tested in MAME)

A bubble shooter in the Games folder (userland/nugapp/bubbles.c), of our
own making (the genre's rules; its look and name ours). An 8-wide grid of
bubbles, each row half a bubble from the next; the mouse aims (NUG_MOVES:
the aim guide's dotted path follows the pointer, a bounce and all), a click
or Space shoots, the arrows aim too. Three or more of a kind pop, the rest
not hanging from the ceiling fall (10 << n points); a row pushes in every
8 shots (fewer each level, 4 at least); a bubble past the dotted line ends
it. Levels: more rows, up to six kinds.
- Six kinds told apart without color: black, white with a dot, gray,
  stripes, a ring, slanted stripes; 28 x 19 ellipses on the Lisa (round on
  its tall pixels), 20 x 20 on the Plus. Played in "round" units (y
  stretched by bw / bh), so bounces and touches are a circle's.
- Drawn: the field made in a buffer and copied at once (a bubble at a time
  on the screen, a pushed-in row redrew 96 of them: white, then filling in,
  for a third of a second); the shot in flight drawn on the screen itself;
  the guide's dots inverted (again to take them off).
- Its menus: File, New Game Cmd-N; Game, Pause Cmd-P and Aim Guide Cmd-G
  (checked). Its icon: a cluster of bubbles and the launcher's arrow
  (desktop/mkwmicons.py).
- In the Games folder it comes second: LisaQuest's and Solitaire's places
  moved (the lisaquest, questui, facets and games tests' clicks with them).
- test/bubbles.sh: shots aimed by the mouse and the keys, pops, falls, the
  guide off and on, a pause, a pushed-in row. Game over was seen with a row
  pushed every shot (a test build).

### Help menus (2026-12-03, tested in MAME)

Every game has a Help menu now, the bar's last, with "NAME Help...": a
quick guide (the goal, the rules, the keys) in a window of its own.
- The SDK's nug_help(name, text): the menu and the window both the SDK's.
  nug_event takes the window's events itself (its expose, OK, Return,
  Escape, its close box) and gives the app only NUG_MENU with NUG_MHELP as
  it opens (Bricks pauses then). A window, not a dialog in the game's own:
  the game's drawing (leased, direct) is left alone, and when the help
  closes the desktop exposes what it covered.
- LisaQuest's About keeps the credits; its keys moved to its Help.
- build-app.sh's check for gcc's GOT bug took Solitaire's help ("Build
  the four...": 0x4275, clr.w with a5 memory indirect) for the bug: now
  a5@(n)@(m), the 68020's memory indirect, never our code, is passed over.
- test/help.sh: Bubbles', LisaQuest's and Bricks' help opened from the bar
  and closed by Return.

### The bar, About boxes, centered windows, smoother games (2026-12-03, tested in MAME)

- The application menu: About NAME..., Minimize (Cmd-M), Quit NAME (Cmd-Q);
  the switcher's gone. The desktop has no application menu (triangle,
  Apps, Disk, Edit, View). About comes to the app as NE_MENU NPM_ABOUT with
  its name; the SDK opens its box (nug_about's text; every app has one).
  LisaQuest's own About (File) went: its credits are in its About box.
- A Terminal in front: its own bar (Terminal: About, Minimize, Quit
  Terminal -- every terminal; File: New Terminal, Close; Edit: Copy Screen,
  Paste, typed). No Command-keys there: Command is the shell's Control.
- New windows of apps (the SDK's, a dialog too, the Terminal, NugEdit,
  Calculator, Settings...) open centered (one already there: down and to
  the right of it); Eyes, NugMon and folders as before.
- The Wait box stays from the copy till the app's first window (or it
  ends, or 40 s): LisaQuest's pictures took a while, nothing on the screen.
  And LisaQuest's masks are made a row at a time (the same masks: a pixel
  at a time, nine looks each, was most of that while).
- A live tile with a window over it: only its parts that show drawn,
  clipped (through repaint the desktop's gray came first, over the window).
- Apps run at nice 4: a game busy every frame leaves the desktop the
  pointer. Bricks draws at most once in 30 ms, not for each event (a mouse
  moved by hand: dozens a second). test/brickload.sh: "sweep X0 X1 Y MS" in
  a desk script moves the pointer as a hand does (4 pixels each 16 ms).
- Bubbles: the field kept in memory, a change's rows copied; the shot in
  flight a strip of it with the shot put in, many small steps a tick (the
  clock moves in 40 ms ticks: by the time gone by it was 25 jumps a
  second); the panel only what changed.
- Landmine drawn on the screen itself (NUG_DIRECT): its grid was a message
  a fill. Help and About windows drawn once (on the expose, not before).
- The SDK: a direct fill over text not yet drawn waits for it (two button
  labels landed on one, in LisaQuest's inventory, flipped through fast).
- LisaQuest: "Stairs down (Return/Enter to take them)"; taking them shows
  the level cleared: floor explored (a scroll of mapping counts), enemies
  defeated, items found, as bars and percentages, each at 100% a bonus of
  5 x depth experience and 10 x depth gold, and what the floor gave.
- test/batch.sh: the desktop's bar, Calculator centered, its application
  menu, the Wait box, LisaQuest's About, explored, Return at the stairs.
- The tests written before windows were centered start with "cascade" (a
  desk script's first line): their clicks in apps' windows were made for
  the old placement. batch and brickload don't: centering's theirs to see.

### Bricks' lag: where the processor went (2026-12-03, profiled in MAME)

With the mouse moved as by hand (test/brickload.sh's sweep) the machine
was all kernel: ~66% (switches, polls, the scheduler's sums, the clock),
Bricks 18%, the desktop 12%, idle ~3%. What came of it:
- sched_yield() cost a turn up to a whole slice (the kernel's 100 ms, for
  the real 68000's livelock): Bricks' smooth play went 8 steps a second
  with it. No yields in play now (Bricks, Bubbles' shot).
- (Taken out again: the desktop's slice set to 30 ms with sched_setattr,
  so that woken it took the processor from a game at once (EEVDF's
  PREEMPT_SHORT). MAME was fine; the real Lisa froze in Bubbles -- the
  pointer, the power key, everything: a slice under the 40 ms tick is the
  livelock the kernel's 100 ms base slice prevents (a switch and the tick
  it delays outlast a tick on the real 68000). No slice under a tick, for
  any task.)
- A NUG_NOPOINTER window gets NE_MOVE at most each 30 ms (the last where
  it stopped); the mouse is read in one read, not a byte a system call
  (four a packet), and the packets waiting make one move; the desktop's
  loop reads the clock once a turn (loop_ms) for its ticks, the clock in
  the bar (once a second now), the drives and the tray.
- Bricks in play, leased: a small step drawn each turn, the tick's time
  shared over the last tick's turns and kept to the real clock (a slow
  turn caught up); the events and the clock looked at each third turn.
  ~90 steps a second with the mouse still, ~20-27 while it moves (in
  MAME; the sweep goes through the test script's own clock reads).
- Bubbles' shot the same way, at its old speed and a fifth faster; no
  yield.
- Closing a leased window takes its lease back first, waiting for the app:
  Bricks closed left its last frames on the desktop.
- Scribble asks the disk helper for the ProFile's name when first needed,
  not before its window opens.
- The mouse's order: /dev/input/mice (mousedev; no evdev on the Lisa)
  starts a packet as the button changes and adds the moves after it to
  that packet. Read late (the desktop drawing a menu), a click on a menu's
  title then a move down came as one packet: moved, then let go -- over
  an item, chosen. Now a packet's button change is made first, where the
  pointer was, then its moves (drivers/input/mousedev.c,
  mousedev_notify_readers).
- Bricks: the ball and the paddle drawn where they are first, then only
  the strips of where they were that the new doesn't cover taken off (off
  first, each was gone a moment every step: at ~90 a second, flicker).

### A clock between ticks (2026-12-03, tested in MAME)

The time of day moved in 40 ms steps (the jiffies clocksource): a game
timing itself by it moved in jumps, or guessed between ticks and ran
unevenly (Bricks' ball sped up and slowed down as bricks went or the
paddle moved). config.c registers "via2-t1": the ticks' counts so far plus
how far VIA 2's timer 1 has counted down in this one, its high byte (the
low byte's read clears the tick's flag): 256 counts, 0.2 ms, at 1.27 MHz;
a tick due but not yet taken (its flag up) counted, the counter read
again. sched_clock stays jiffies. The desktop's clock keeps time as before
(12:02 at the same MAME second). Bricks and Bubbles move by the time gone
by again, a step drawn each turn, no guessing.
- fetch's Lisa: a floppy drive in the faceplate's bottom right, for the
  circle.

## The 68000's helpers by hand (2026-12-03, tested in MAME)

`arch/m68k/lib/lib68000.S` (68000 kernels only, so the Plus's too):
`__muldi3`, `__lshrdi3`, `__ashrdi3`, `__ashldi3` and `memcpy` in
assembly, and `asm/mul68000.h`'s `mul_u32_u32`, always inline. The
generic C ones were called on every clock read (`ns = cycles * mult >>
shift`) and every task switch (EEVDF's sums); `__muldi3` called `__mulsi3`
twice more, `mul_u32_u32` was out of line under -Os, and `memcpy` copied
mismatched parities a byte at a time through an indexed loop. Now: no
calls inside, registers only, `memcpy` 32 bytes a turn with `move.l
(An)+,(An)+` (and 4 bytes a turn when the parities differ).

- Checked on the machine: `LISA_TEST=test/asmtest.sh` runs
  `test/asmtest.c` against libgcc and a byte loop (the kernel's own .S,
  built with ASMTEST): 8000 multiplies, 96000 shifts, 1392 copies (all
  sixteen alignments, lengths 0-260), none wrong. mkrootfs.sh builds a
  test's `NAME.S` with its `NAME.c`.
- Bricks playing itself (`test/brickload.sh`): the helpers 111 samples of
  878 -> 53; 14 frames a second -> 17-20 with the mouse still.
- Then fewer and lighter trips into the kernel:
  - The SDK's look for events without a wait (`nug_event(e, 0)`,
    `nug_queued`) was a poll and then a read; now the read alone, the pipe
    left non-blocking while the looks go on (one fcntl when that changes).
  - `access_ok` (every system call with a pointer) walked all of a
    program's segments from the pointer to its memory's end; now
    `lisa_user_ok` stops once the size fits (`lisa_user_room`, the whole
    answer, still for the string copies). 33 samples of 878 -> 7.
  - Bricks playing itself: 24-34 frames a second with the mouse still
    (17-20 before these two, 14 before the assembly), 15 with it moving.
  - A syscall-free clock (a page the kernel keeps the time in) isn't
    possible here: the fine time is the VIA timer's, out of a program's
    reach, and the tick's alone is the 40 ms steps that made Bricks' ball
    uneven.

## The mouse: its rate, and a game reading it itself (2026-12-03)

- `/proc/lisa_mouse` (cops.c): the COPS's mouse reports counted, and how
  far apart while it moves; `$70`-`$7F` written to it are sent to the COPS
  (nothing else: no power off by mistake). On the real Lisa: `$70` turns
  the mouse off (LisaEm's cops.c has it so), `$78 + n` on, a report each
  ~4n + 5 ms -- `$7C` 21 ms, `$7F` 34 ms; as it starts, 24 ms (42 a
  second). Left as it starts: `$7C` would gain nothing, `$7F` ~30% fewer
  for a coarser pointer.
- `nug_capture` (NP_CAPTURE / NE_CAPTURE): a game in play reads
  `/dev/input/mice` itself (mousedev gives each reader every report) and
  the desktop doesn't read it at all; given while the window is in front,
  leased, with no pointer, and the pointer over it; taken back (the app
  told) by `capture_check` each loop when that isn't so any more; the
  reports left meanwhile dropped. Bricks takes it while the ball moves
  (not between balls: the pointer was kept from the menus then) and gives
  it back paused (P, Escape) or the ball lost: the pointer where the
  paddle was.
- `LISA_MOUSE=from,to` (boot-linux.lua): MAME's own mouse swept, through
  the real COPS code -- the desktop's script `move`s are its own, and
  never reach /dev/input/mice. `test/mousedrive.sh` counts the reports
  (4802, 21.6 ms apart); `test/brickcap2.sh` (Bricks playing itself with
  the mouse its own: BRICKS_CAPTEST) against `brickcap3.sh` (through the
  desktop): 28-32 frames a second against 8-13 while it moves, 81-83 both
  with it still.
- The machine is still all busy while the mouse moves: each report is
  three COPS interrupts (a byte each), the input core and mousedev, and
  the entropy pool's mixing (`fast_mix`, `add_interrupt_randomness`) --
  ~16% of the time in the profile.

## More by hand: the programs' string routines, the desktop's rows (2026-12-03)

A profile of test/batch.sh (every app opened and used; 63% idle) had the
desktop's busy time in uClibc's memset and memcpy (generic C: memcpy
saved eleven registers a call, both lined up to 4 bytes where the 68000
needs 2), fill's rows, text and the pointer.

- `userland/str68000.S`: memcpy, memmove, memset (32 bytes a turn with
  move.l; 4 bytes a turn when the parities differ), linked into nugdesk
  (lisa/mkrootfs.sh, userland/build-userland.sh) and every app
  (build-app.sh, assembled apart: FrogSurf's CFLAGS -include C). Branches
  only to local labels: memmove's `jls memcpy` (a global name) assembled
  as an absolute jump the flat loader doesn't relocate in the code, and
  Calculator died at 0x140, memcpy's unmoved place (seen with
  LISA_VERBOSE=1's log: the desktop says "couldn't start: not enough
  memory" for any signal before an app's first window).
- The kernel's memset by hand too (lib68000.S).
- `userland/draw68000.S`: fill_rows (a fill's rows: the masks, the
  middle's layout and the pattern as eight longs worked out once in
  fill, not each row; put, invert, dim) and text_row (a line of text's
  scanline: the glyphs and widths looked up once a string). ptr_show
  looks for a leased window near the pointer once, not at each of its 48
  bytes.
- Checked on the machine: test/asmtest.sh (with userland's, 20880 copies,
  fills and moves: all alignments, lengths 0-260, overlapping both ways)
  and test/drawtest.sh (the new fill and text rows against the C they
  replaced, byte for byte on pretend screens: 2500 fills, 2000 rows).
- test/batch.sh, the same 130 s: the desktop 628 samples busy -> 485;
  uClibc's memset and memcpy 130 -> 18, fill ~150 -> 90, text 77 -> 48.

## MAME for showing it: lisa/demo.sh (2026-12-03)

MAME's Lisa keyboard can't be typed on (a key each 1.5 s, see "Terminal
and keyboard", and keys of its own: `5555...` at a shell), and in a window
its mouse mapping never reached the Lisa's mouse. So, for a screencast:

- `lisa/demo.sh build` makes `build/demo-base.image` (LISA_TEST=
  test/demo.sh: the desktop at boot), then the normal image again;
  `lisa/demo.sh` runs a copy (`build/demo.image`, kept between runs;
  `fresh` for a new one) in the MAME built with lisa/mame-serial.patch,
  in a window, Serial B a null modem to `lisa/keys.py` (with only Serial
  B's, its socket is `-bitb1`). MAME's output: `mame.log` in the temporary
  folder it prints, by `mouse.log`.
- Keys: `lisa/mame/mackeys.lua` (boot-linux.lua's, with LISA_KEYS_FILE)
  reads the Mac's keyboard while MAME's window has the focus and writes
  what a terminal would send (Shift; Control or Command with a letter, its
  control character; Option, Escape first; the arrows; repeating after
  0.5 s); keys.py sends that, and what's typed in its own terminal, to
  Serial B. On the Lisa, `demokeys` (test/demokeys.c) turns the console's
  keyboard off (KDSKBMODE K_OFF: MAME's made-up keys go nowhere) and puts
  Serial B's bytes in the console's input (TIOCSTI): the desktop, and the
  shell after it, read them as typed.
- The mouse: with LISA_HOSTMOUSE, mackeys.lua moves the Lisa's quadrature
  mouse (and its button) by the Mac's (512 of MAME's units a pixel), as
  LISA_MOUSE does.
- Checked in MAME: Escape-n opened a Terminal and an `echo` ran; Escape-q
  quit the desktop and `echo console ok` ran at the shell
  (test/demodbg.sh: the relay alone). On the user's Mac: typing and the
  mouse in the desktop.
- A letter that repeated for good at boot (the real Lisa too, and MAME): a
  key down whose up never came, repeated by the input layer (EV_REP);
  MAME's keyboard sends $80 $FD (unplugged) after each key. cops.c now
  lets go of every key held at each $80 (a reset, an unplugging or a
  reply).
- `lisa/play.sh` runs the normal image in a window, but MAME's keyboard.
- The window: 720x546 by default (the Lisa's own 720 across, a column a
  pixel, none doubled; 546 for 4:3), smoothing off (-nofilter). MAME's
  window isn't drawn at the Retina display's own resolution (no high-DPI
  in its SDL window): macOS doubles it, so under 720 across, sharp drops a
  column in five -- shrink a recording instead. `full` for full screen,
  DEMO_SIZE=WxH, DEMO_SMOOTH=1 (both scripts).

## LisaEm: runs, with patches/lisaem-nugget.patch (2026-12-04)

Nugget Linux boots in LisaEm to the desktop, apps and all, with
`patches/lisaem-nugget.patch` (against LisaEm's source at 43b476222f6d,
January 2026; the patch's header says how to build and run it). What
stood in the way, in the order found (LisaEm built with debugging hooks
of our own: the PC, registers, interrupt counts and memory on a signal):
- Its "2048 KB" was 1.5 MB (2 MB only built with ALLOW2MBRAM and
  FULL2MBRAM): the ROM mapped 12 segments, and the boot block's stack
  (under $1F0000) and screen ($1F8000) weren't there -- a bus error on the
  first jbsr, then on `caught`'s screen, the frames down into the code
  ("realms of chaos", and its dump of one word: a bug of its own).
- The kernel's tick was lost: a T1C-H read cleared T1's flag (our clock
  reads T1C-H), and a timer due while its level was masked fired and
  reloaded at once; and any VIA flag at all, enabled or not, interrupted
  (IER & IFR with bit 7).
- The COPS always had a byte: when its queue was empty, a read gave $00
  and queued a mouse report behind it, and the flag came back while its
  mouse queue wasn't empty (it steers by the Lisa OS's cursor in RAM, so
  under Linux it rarely was). cops_isr reads while the flag's up: it never
  left, the tick (a level below) shut out. cops_isr now takes at most 32 a
  time, and lisa_cops_init's drain at most 16 (both harmless on the Lisa).
- Its mouse steers by that cursor too: LISAEM_RELATIVE_MOUSE=1 sends the
  host's moves themselves.
- The 68000 core's flag skipping (NORMAL_GENERATOR_FLAGS) let a NEG.L skip
  X before a NEGX.L: GCC's 64-bit negate wrong by 2^32, the scheduler's
  avg_vruntime with it, and pick_task_fair looping for good (Calculator,
  Bubbles or init hung). Found with lisa/cputest.c (below); every flag
  computed now.
- With Bubbles, Calculator and Bricks open at once, it swapped for a
  minute and one quit for memory: 2 MB's limit, as on the Lisa.

### lisa/cputest.c: checking an emulator's 68000 (nugget-cputest.image)

In stage 2's place (make-lisa.sh builds nugget-cputest.image): 24 groups
of 64- and 32-bit arithmetic as GCC compiles it (adds, negates, shifts,
multiplies -- the kernel's own lib68000.S --, compares, divides), each over
the same pseudo-random operands and edges, each folded to a checksum at
$1000 ("CPUT" after them), and the 64-bit negate by hand at $1200. MAME
(lisa/mame/cputest.lua, the patched MAME) gives the right ones (a Python
model agrees); a group that differs elsewhere names the instructions.
libgcc's 64-bit routines can't be in it: they're -msep-data's and call
through a GOT nothing fills in here (build.sh checks).

## Memory: the kernel's kept apart, apps' code that can move and swap (2026-12-04, tested in MAME)

LisaEm's "Bubbles, Calculator and Bricks open at once, one quit for
memory" (above), measured: `test/memapps.sh` (its script opens Calculator,
Bubbles and Bricks, then NugEdit, types, uses Calculator again) with
`test/memsnap.c` beside the desktop (no shell: the test's own sh, with its
28 KB stack, had made every app fail) writing meminfo, buddyinfo,
/proc/lisaswap, each process's regions and the new /proc/lisamap to Serial
B, kept by `test/serb-run.sh` (build/serb/serb.txt).

/proc/lisamap (swap.c): each page of RAM, 64 a line: `.` free, `#` slab,
`=` a file's (the RAM disk), `+` the kernel's otherwise, a process's the
first letter of its name (lower case: compaction could move it now); then
the last 16 notes: allocations that failed (mmap, ramfs), swap that found
nothing to take, compaction's reason for giving up, an app's code taken or
copied. What it showed, and what changed:

- Single slab pages everywhere among programs' memory: with 170 KB free,
  no run of 14 pages without one, and compaction can't move slab. Now (the
  Lisa) the kernel's pages come from the bottom of memory
  (__rmqueue_smallest: the lowest free block big enough, of any order and
  type), and programs' from the top (alloc_pages_run: the highest run, its
  top pages); the per-CPU page lists are off (pcp_allowed_order), so each
  page goes straight back and is taken lowest first. The largest free run
  at the same point: 40 -> 72 KB.
- Calculator was killed (the out-of-memory killer) while the RAM disk took
  a copy of NugEdit: only programs' own allocations could swap. Now the
  kernel's (the page cache, slab, a stack) swap a sleeping process out
  first (lisa_swap_for_kernel, before __alloc_pages_may_oom; GFP_KERNEL
  callers only, nommu_region_sem by trylock).
- An app's code is its copy on the RAM disk, mapped in place: fixed for as
  long as it runs, even swapped out (Calculator's 28 KB). Now, when
  MemAvailable is under 160 KB as an app starts (PFC_ROOMY, nugdesk's
  ran_go: on the Lisa nearly always), the desktop marks the copy (the
  sticky bit), binfmt_flat reads the data first, and the code's pages are
  taken out of the file to be the program's own private copy
  (lisa_take_file_pages, mm/nommu.c; ramfs_lisa_consumable and
  ramfs_lisa_drop, fs/ramfs/file-nommu.c: only in an exec, only a marked
  ramfs file nothing else maps); the rest of the file dropped, and the
  desktop deletes it. The code then moves and swaps with the app. Not in
  one run (the copy was written as it came): copied instead, which needs
  the room twice. With more free, the copy is kept as before (reopening is
  quicker, two of an app share code).
- Compaction can move the memory of the process asking too (pfs, making
  an app's copy: its own pages were in the middle of what was free), not
  in an exec, nor holding its mmap_lock (mmap: the trylock fails).
- nugdesk: up to 5 apps (NAPPC; was 3, "No more apps can be open").

Result: Calculator, Bubbles and Bricks open together; Calculator, swapped
out, comes back and works (12*34 = 408). NugEdit as a fourth (60 KB of
code, 28 of data) doesn't fit beside Bricks in view (it waits to serve a
frame at a time, so it never sleeps to be swapped): 21 pages free with all
else out, 22 wanted. Also run: test/swap.sh (the three back, their data
the same), test/compact.sh (its mappings fit without compaction now),
test/mmu.sh and test/split.sh (as before), test/nugedit.sh,
test/games.sh, test/appcache.sh (a second Scribble with the picture; its
double-click was left of the icon, moved). Not yet on the real Lisa or
LisaEm.

### An app's code: written to swap once (2026-12-04, tested in MAME)

Code taken from its copy (above) is read-only, so its copy in swap stays
good: a region that can't be written keeps its slots when it comes back
(vm_region.lisa_kept, lisa_kept_n), and its next time out writes nothing,
its pages just freed. The slots go when the region does
(__put_nommu_region), or if it's written after all (access_remote_vm: a
debugger's breakpoint), or comes back a different size. lisa_keep=0 on the
command line: not kept (to compare). /proc/lisaswap has five more numbers:
KB written out, KB that went out kept (nothing written), KB read back, ms
going out, ms coming back.

`test/swapturns.sh` (Calculator, Bubbles and Bricks, then Calculator and
Bubbles brought to the front by turns, Calculator used each time), at the
same point (10 out, 8 back) in both: 240 KB written with the copies kept,
344 without (104 KB not written); going out 2.1 s against 2.9 in MAME. The
real ProFile moves ~22 KB/s (pfs get), so ~5 s less of the disk there.
Calculator right each time (408, 10, 42), Bubbles drawn again right;
test/swap.sh as before.

## Chuck-a-Puck (2026-12-04, tested in MAME; first look in LisaEm)

A table game of our own (userland/nugapp/chuckapuck.c, in Games): a long
table seen from a low angle at the near end, your paddle (the mouse, in
your half) against the computer's at the far end; a goal in a gap at each
end, first to 7. Keys: Escape or P pause, N a new game, A the computer
plays your paddle too (the test's way: a script's pointer isn't the
mouse the game reads), F frames a second. Help and About as the others.

- The picture: rows of a perspective table (row_z, xm_z), a background
  bitmap of the table (make_bg), and the puck and paddles as short
  cylinders, each a cache of spans per size; a frame is drawn in tiles
  (384 x 96): each row copied from the background, the pieces' spans put
  on (span(), userland/nugapp/puckspan.S: the 68000's), then nug_bits.
  Only the old and new boxes of what moved, each on its own (one box round
  both grew with a slow frame, and the next was slower).
- Steps of 8 ms, 16-bit multiplies by hand (-Os called __mulsi3); the
  computer reacts late and aims a little wrong, and strikes from the side
  when the puck sits at its end; paddle hits before the walls.
- Through the desktop (not drawn direct) a frame waits for the last
  (nug_sync), and coming back direct it's all drawn again: queued frames
  drawn after direct ones had left ghosts.
- SDK: nug_screen_x (the window's x on the screen, for byte-aligned
  bitmaps: nug_bits' fast path). Icon: desktop/mkwmicons.py's CHUCKAPUCK.
- It sorts third in Games, so the folder's clicks moved in the batch,
  calcmem, facets, games, help, lisaquest and questui scripts.
  test/chuckapuck.sh: opened, F, A, a while of play.

4-5 frames a second in MAME's demo (Bricks: 24-34); the profile has the
desktop at 10-20% meanwhile, unexplained. Next: the speed, then opponents.

## The kernel's code and the romfs, read-only to the kernel too (2026-12-04, tested in MAME)

The kernel's context 0 had every segment of RAM read-write (as the boot
ROM left it), so a stray write by the kernel landed anywhere: the real
Lisa's panics of 2026-12-01 were memory corrupted nowhere in particular.
Now (lisa_kro, mmu.c, after the limits are measured) the segments wholly
inside the kernel's code and read-only data (from 0: the vectors, set at
boot, then the code) and the romfs's middle are read-only in context 0
too: 768 + 384 KB of the normal kernel (1152 KB of the verbose one).
A segment has one mode, so the segments the romfs shares with the
kernel's data and with free RAM stay writable. Nothing writes there after
boot (no jump labels, ftrace or modules). A write there is a bus error at the
write, and lisa_exception_c says what it was ("a write by the kernel to its
own code or the romfs": pc is the culprit) -- on Serial B with a verbose
kernel (LISA_SERCON=1 LISA_VERBOSE=1); a quiet one stops there. Checked at
boot: a word of the code written back is refused, and read (else all left
read-write, and said). lisa_kro=off on the command line: not.

Tested: test/swapturns.sh with the verbose kernel (no false alarm through
three apps swapping by turns), test/mmu.sh as before, test/reboot.sh (the
ROM to its error 46 in MAME, as before).

## NugDesk on the Plus, as on the Lisa (2026-12-04, tested in MAME)

The Plus's set runs nugdesk (the Lisa's desktop) in Nano-X's place; Nano-X
is no longer built (desktop/build-desktop.sh kept, unused). The Plus's
apps and games are on a floppy of their own, as the Lisa's are on its
ProFile: `linux-plus-apps.dsk` (floppy/mkappsdisk.py: "Apps", with an
Applications and a Games folder, each file type APPL and creator NUGL),
made by `./make-floppy.sh plus set`. The same binaries as the Lisa's (the
apps ask the desktop the screen's size), and FrogSurf on the network
(built without -DLISA: sockets, not the modem).

- nugdesk.c: the Plus set (MACPLUS, not SINGLE) has FINDER and APPMENUS
  now, and APPDISK, the ProFile's app code made any disk's: the Applications
  and Games folders read when a disk is put in (pf_apps_scan: the first disk
  with them keeps them; pf_gone when it's ejected), each app run from a copy
  on the RAM disk (pf_run; its location keeps its drive, "@N...", as the
  copies' cache does), the Apps menu and its Games submenu, retrying when
  short of memory, Wallpaper's NP_DESKPAT. pf_vol: that disk's icon (the
  ProFile's always). An app's "@0" in its NP_DISK requests is that disk's
  drive. The Lisa-only parts stay PROFILE: pfs, the ProFile's mounting,
  icon, erasing and renaming, the kernel's taking of an app's code, 5 apps.
- An app on a Plus floppy is one of ours only by its creator, NUGL
  (nug_app_line): a Mac application (MacPaint's) is a file Linux can't run.
  An app of the disk's replaces a built-in one of the same name in the Apps
  menu (the Plus's Calculator, NugEdit, Doubles: built in still, for when
  the apps disk isn't in). Settings and Wallpaper stay the Plus's built-in
  ones (its Network panel), not the disk's apps.
- The Trash keeps what's put in it on each drive's disk (trash_mac[2],
  TRASH_VOLS: the ProFile's one, the Plus's two drives), and a Trash item
  knows its drive (listed_vol). Desktop prefs (NugPrefs:Desktop) on the
  apps disk. A floppy's volume can't be renamed (hfsd has no "n").
- The Plus's desktop icons keep their names on one line (Chicago is taller,
  the screen shorter): the apps floppy is named "Apps".
- hfs/hfsd.c: a copy to the RAM disk of an APPL/NUGL file is made
  executable (0755: it was 0644, so exec failed, which the desktop called
  "not enough memory"), at its full size first (ramfs keeps it in one
  piece, its code run in place, as pfs does).
- nugapp.c: nug_show cleared nm_dirty after nm_send, whose msg could call
  nug_show again with the buffer still full: the menus sent over and over
  till the stack ran into the data (FrogSurf on the Plus: no MMU to stop
  it; an illegal instruction at 0x800000, found with MAME's debugger and a
  trace: mame/guitest.lua's MACPLUS_DBG_CMDS now runs debugger commands).
- At the Plus's 342 lines: Chuck-a-Puck and Solitaire leave 52 for the
  menu bar and title (40 put the title under the menu bar); LisaQuest's
  view 64 narrower on the Plus (the Lisa's 21 columns kept). LisaQuest's
  long status lines are cut at the Plus's width.
- Networking: the menu bar's network icon is as Nano-X's (the same jack,
  solid with eth0 or sl0 up, gray without, looked at each 2 s, a click opens
  Network). Over SLIP in MAME (slip/mame-test.sh with MACPLUS_LUA=guitest.lua):
  net-up, the icon solid, FrogSurf from the apps floppy loads FrogFind with
  its picture. (Opened before the link was up, it says it can't find
  frogfind.com: Try again.)
- Disks: `plus` (the shell: it spills 3.5 KB onto a disk 2, as before),
  `plus set` (two floppies, the apps floppy), `plus set hd` (5 MB). The Lisa
  checked after: test/nugedit.sh, test/appcache.sh, test/picopen.sh.

### The Plus boots as the Lisa does (2026-12-04, tested in MAME)

- The loader (floppy/stage2.c): the Lisa's screen at the Plus's places
  (white, the penguin at 97, NUGGET LINUX at 141, the bar at 220, its line
  at 242; the 6x11 font, each letter in 8 pixels), not the penguin over the
  Happy Mac on the ROM's gray. LOADING (the bar gray), INSERT NUGGET LINUX
  DISK 2, UNPACKING (solid).
- (Then, at the user's word: the Plus shows the kernel's messages after
  all, as before: CONFIG_MACPLUS_BOOTLOG is on by default. Only the short
  of memory Macs, the Lisa, go without. What follows is MACPLUS_QUIET=1.)
- The kernel keeps it, with the Lisa's lines (macplus/early.c:
  macplus_boot_status; STARTING LINUX, THE DEVICES, THE SYSTEM) and
  FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER. printk stays (dmesg): "quiet"
  goes on the command line (macplus_boot_cmdline) so nothing takes the
  screen till the rc's banner.
- The rc as the Lisa's: the memory lines, then "nugdesk: the desktop".
- The HD image keeps the kernel and its ROMfs unpacked (S2_RAW, as the
  ProFile's): no minute of unpacking. Read in one piece below HEAP_ADDR it
  went over the ROM's stack (a Sad Mac 0F000E in Mini vMac): while the
  loader runs, the ROM's stack is at MemTop / 2 (sp 0x1FFB0E in MAME; the
  system heap ends at 0x4DF4). So 1.6 MB goes above it (ROM_STACK_HI to
  HEAP_ADDR), the rest below (from COMP_FLOOR), and take_over moves the
  two down to 0x1000. (The compressed images start above it, 0x25C000.)
- With the shell up (the set, from floppies): MemAvailable 972 KB.

### The HD20: /dev/hd0 (2026-12-04; works on the real Plus with a Floppy Emu)

- floppy.c: Apple's DCD protocol (the HD20's, the Floppy Emu's HD20 mode),
  from lampmerchant's tashnotes (macintosh/floppy/dcd/) and the Plus ROM's
  own .Sony code ($419400-$419D98: the send at $419A20, the receive at
  $41980E, the reset at $419C6C). iwm.S: macplus_dcd_send/recv, the
  timed parts. Found only when there's no external floppy drive (an HD20
  is "no drive" there): the sense line in states 5, 6, 7 (0, 1, 1), then
  its controller status for the size. /dev/hd0, as /dev/fdN: read 16
  blocks a command, write one; each command retried once after a reset;
  "hd0: block N: error E" says which step (hd_fail's numbers).
- The loader's boot drive past 2 (.Sony's HD20): nugget.boot=hd0.
- The HD image's volume ("Nugget HD") holds the Applications and Games
  too (mkfloppy.py --apps, --volname). hfsd's and nugdesk's drive 1 is
  /dev/hd0 when there's no /dev/fd1: the hard disk icon, no Eject or
  Erase (hfsd won't initialize it), the Apps menu's apps and the settings
  (NugPrefs) on it.
- In MAME (two floppy drives, no HD20) nothing changes: no hd0.
- Mini vMac (no HD20, no floppy hardware): floppy.c finds it by what it
  patched into the ROM (after its .Sony driver at 0x17D30: 0x5B17, 2,
  then the address: 0x00F40000 on a Plus, 0x50F0C000 a Mac II's) and makes
  /dev/hd0 the disk it booted from, through its "disk" extension (a
  parameter block's address written there;
  minivmac's GLOBGLUE.c and SONYEMDV.c): read, write, size. No floppy
  drives there (no more two Unreadable disks). Only a disk Mac OS mounted
  (the boot disk) can be read so.
- Apps from the HD image now and then ran in a terminal (Scribble after
  LisaQuest), or weren't found: their copies came out the right size but
  with another block's bytes in them. Not the disk: hfsd's own libhfs,
  whose cache we'd cut to 16 blocks, the same as a chain (HFS_BLOCKBUFSZ);
  reusing a dirty bucket flushes a chain's worth of the ring behind it,
  which then took in the buckets a read-ahead had just claimed. Found
  with hfsd built for the host against the image (the desktop's requests
  replayed: hfsd logged them in Mini vMac); 4 of 240 random copies wrong
  at 16/16, none at 16/8 or 24/16. libhfs.h (NUGGET): chains of 8 (its
  stack buffers 4 KB, not 8). The apps floppy had the same bug, unseen.
- On the real Plus (Floppy Emu, HD20 mode), found at once (states 5 6 7:
  0 1 1), its handshake in state 3 as the ROM's, but no answer to a
  command: the groups I sent were the drive's way round. From the Mac,
  each group's byte of low bits comes FIRST, then the seven (the ROM's
  send at $419AFC writes d4 before d1); from the drive the low bits come
  last (its receive decodes them last). tashnotes only shows the drive's
  side. With that, it works. (Found by logging each try's step, hd_fail:
  the "error 2" seen at first was the retry's, after a reset that left
  the drive mute; the first try's was 6, no answer.)
- The ROM selects it with the lines in state 7 (its $418934), then 7 ->
  6 -> 2 (hd_select does the same).
- Booted from the HD20, the internal drive reads "no drive" (after 1 and
  10 ms too): not understood yet.

### The Plus on the real thing: speed, the pointer, selection (2026-12-05)

From the real Plus (HD20 image), in turn:
- Games draw on the screen themselves on the Plus too (the lease was the
  Lisa's only). The kernel draws the pointer, everywhere, games' windows
  included: mpc_busy/mpc_done are a count (addq/subq to memory, one
  instruction: the desktop and a game each hold it once at most); the SDK
  steps the pointer aside as it draws (ptr_guard: busy, erased where it
  draws; ptr_on: let go) and draws none itself, so no moves go to a game
  just for its pointer. (Drawn by the game, over Solitaire it lagged, its
  bottom half behind its top at the edge.) A game with no pointer
  (NPF_NOPTR) gets a rectangle in the kernel's struct (lx0..ly1) where the
  pointer's pixels are left out (mpc_put, mpc_lbits), and captures the
  mouse as on the Lisa (the kernel's pointer off meanwhile). An app gone
  while holding busy: the count put back (app_gone).
- A small repaint (48 rows at most) drawn into a band of the screen's rows
  and put there in one go: no field, button or line flashed blank first.
  NugEdit's rows not blanked before their cells.
- Menus: drawn off the screen and shown at once; each kept (its bytes
  only, on the heap) and put back if it's the same (a hash of its items);
  drawn ahead after a second of nothing (menu_prerender). A repaint while
  a menu's open waits for it to close (the desktop drew over it).
- The terminal's first draw was ~1,300 blank cells as glyphs (0.7 s in
  MAME, the PC sampler put it in frow): blanks at a row's end are a fill.
- Drags to a game at most every 30 ms (the last always sent).
- Wallpaper, Network, alerts, About: the part that changed redrawn, not
  the window. Windows centered below the menu bar. Chuck-a-Puck is
  "Chuck-a Puck" (its name wraps).
- The HD20 driver waits for the drive's answer without sleeping for the
  first 50 ms (asleep, a game running, the answer came and went), and a
  reset first lets go of the drive.
- A shortcut put in the Trash is kept there (a file, NUGSHORT and what it
  opens) and dragged back to the desktop is a shortcut again.
- Several selected: Shift-click (a folder's items, the desktop's icons), a
  box drawn on a folder's space; a drop of several done one at a time
  (grp_step, each when the last's through), deleting asked once.
- Built-in apps' windows have their name and menus in the menu bar (NugEdit
  its File and Edit, no strip); Mini vMac's disk is /dev/hd0 and its
  pointer (RawMouse) followed; libhfs's cache bigger than its chain (a copy
  now and then had another block's bytes).

### Snow, and what GitHub brought (2026-12-05, tested in Snow 1.6.0)

Snow (snowemu.com) is in snow/ (not in git: its app, our disks); run as
`snow/Snow.app/Contents/MacOS/Snow --serial-bridge-a tcp:6510
--serial-bridge-b tcp:1985 --floppy DISK1 minivmac/vMac.ROM`. Its Plus has
one floppy drive (a second --floppy goes in the same one): disk 2 is
inserted by hand from its menu. The modem port on TCP 6510 is our console
(a script types into it and reads it back); the printer port on 1985 takes
SLIP (slip/ gateway in Docker on 5555, a relay joining the two ports).
- The absolute mouse (ozbenh's PR #7): MTemp with CrsrNew, set to 15, 15
  at start as Mac OS does (Snow waits for that), as well as RawMouse alone
  (Mini vMac's). The desktop follows Snow's pointer.
- GitHub issue #10, SLIP froze in Snow at the first byte received: Snow's
  SCC keeps a channel's Rx IP set in RR3 once a byte has come (only "int
  on next Rx" clears it; Reset Highest IUS isn't there at all), and our
  handler looped while RR3 showed anything. A receive bit with no
  character waiting (RR0 bit 0) is now stale and ends the loop. SLIP pings
  and DNS through the gateway in Snow.
- The DaynaPORT SCSI/Link (ozbenh's PR #5: dayna.c, the shared 5380 layer
  scsi.c, ensc.c on it): found at boot by INQUIRY (Snow: Drives > SCSI >
  attach Ethernet, then reset the machine: the probe is at boot only). Its
  NAT gateway is 10.0.0.1 on 10.0.0.0/8, no DNS: `eth-up 10.0.0.2 10.0.0.1
  1.1.1.1 255.0.0.0`; example.com fetched with wget.

### Back from the SE/30's two weeks (2026-12-18)

The shared desktop no longer built for the Plus or the Lisa (Force Quit's
buttons, rbutton, were in NugEdit's EDITOR part; the Lisa's NugEdit shim had
no check marks). Built, the Lisa's ProFile window wouldn't open: nugdesk's
two allocations failed and swap killed pfs. Bisected (userland at each
commit, test/frogsurf.sh, a kill or failed allocation in the kernel's
messages): no one commit -- the romfs grew 518 -> 530 KB over the SE/30's
work, and nugdesk runs in place from it, so every KB was RAM. 12 KB of it was
uClibc's stdio, brought in by five snprintf()s (Force Quit's list, the
terminal launchers): vfprintf with its floats and strerror's table. Now
cat()/put_num(): the romfs 512 KB, the ProFile and Applications open as on
Dec 13. **Never stdio in nugdesk.c** (check: `nm` on build/nugdesk.gdb for
vfprintf). FrogSurf from the ProFile still sits at "Opening FrogSurf..."
with those windows open, as it did with Dec 13's desktop (the RAM disk copy's
run of memory, above). test/frogsurf.script double-clicks FrogSurf's icon
where it is now.

## Every game in room again (2026-12-29, tested in MAME)

On the real Lisa, Bubbles and Bricks said "not enough memory"; in MAME so
did Chuck-a Puck, Facets (after another game), LisaQuest and Solitaire.
With the desktop up, idle, an app had ~112 KB (FreeRun ~60). A small
allocation that finds no page doesn't fail on the Lisa: the out-of-memory
killer takes the app ("quit: there wasn't enough memory"), so an app's
"no room: do without" paths never ran -- what it may use has to be capped
before it starts. /proc/lisamap's notes are the failures (mmap N by whom,
with how many pages free; "no range": no run that compaction could make).

- NugDesk: no stdio's sysconf (malloc's page size, ~5 KB of config
  parsing), its own strcasecmp, its time math in 32 bits (no __divdi3), its
  own number parsing: ~10 KB less code (XIP from the romfs: RAM). On the
  Lisa (PROFILE): no menus drawn ahead (menu_prerender's buffer, the
  screen's width by the menu's height, ~13 KB, came as an app started and
  took what it needed), 4 menus' pictures kept (was 10), and those freed
  when an app is short and tried again.
- Bubbles, Bricks, Facets: their 8-bit color compiled out but on SE30
  builds (Bubbles' block 106 -> 19 KB).
- Chuck-a Puck (the Lisa: tall pixels): its sprites and spans' caches
  allocated (pieces, not in its one data block: 33 -> 20 KB), 4 spans'
  sizes kept (12), its pictures' memory 12 KB at most (spr_alloc: the
  least used freed, not this frame's), none made ahead (sprites_all made
  every size, 16 shifts each: 116 KB when it was killed).
- Solitaire: its pictures ph rows (300 before), stk allocated, the drag's
  16 shifts kept only for a card's height on the Lisa (a tall pile's were
  ~30 KB, asked for mid-drag): taller ones shifted as drawn.
- LisaQuest: prev, q, shown, strip, big and bigmask allocated (block 44 ->
  26 KB), its stack 4 KB (was 8: its deepest frames ~300 bytes, no
  recursion -- -fstack-usage).
- BusyBox (busybox-lisa-slim.frag): no vi, sed, stty, top, expr, sort,
  xargs, du, tr, cut, seq, tee, uniq, cmp, ttysize, dmesg (the system runs
  none of them; the rc's sed is head now). 292 -> 228 KB, the romfs 510 ->
  444 KB: MemTotal 532 -> 596 KB. LISA_FULLBB=1 keeps them (older tests).

After: test/allgames.sh (Doubles, Facets, Landmine, LisaQuest, Solitaire,
then Chuck-a Puck, each opened and quit; memsnap) -- each opens, no failed
allocation; idle after, MemFree 160 KB, FreeRun 116. test/bricksopen.sh
(Bubbles, then Bricks), test/lisaquest.sh (exploring, a fight, gold),
test/chuckmem.sh (the computer playing it to 6-3) go through.
