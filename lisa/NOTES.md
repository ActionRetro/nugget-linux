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
4. A ProFile block driver, with the root filesystem on the disk rather than
   held in RAM (the block layer costs ~60-100 KB, which this pays back).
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
  the ROM's $535) in stage 2's header, jumps. Grey screen if it can't read.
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
initialises arrays and structs: odd-address long moves, address errors):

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

  Disk 1 is out at ~150 s; the prompt is up by ~200 s.
