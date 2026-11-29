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
