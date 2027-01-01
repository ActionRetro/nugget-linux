# Amiget Linux

Nugget Linux's port to the Amiga 500, based on Nugget Linux. The target: an A500 (68000, 7.09 MHz PAL), Kickstart
1.3, an A590 with 2 MB of fast RAM, and 512 KB in the trapdoor: 3 MB.
Developed in FS-UAE. It boots and works on a real one too (2027-01-01): an A500
with an A590 run from 5 V and a BlueSCSI in place of its disk, its boot ROM's
version not known.

    ./amiga/make-amiga.sh            amiga/build/amiga.adf (boot), apps.adf, amiget.hdf
    python3 amiga/emu.py --df0 amiga/build/amiga.adf --df1 amiga/build/apps.adf -f SCRIPT

make-amiga.sh's options (SERCON, FAST, TEST, CMDLINE, ...) and emu.py's
commands are at the top of each.

## Memory

- Chip, 512 KB: 0x20000-0x32800 kept by the kernel (layout: asm/a500.h -- the
  copper lists, the pointer's sprites, sound, the 40 KB screen, a floppy
  track, the ROM libraries' bases, the desktop's 128-row band); the rest Linux's.
- Fast, 2 MB at 0x200000: the kernel (at 0x220000), and programs.
- Trapdoor, 512 KB at 0xC00000: the root ROMfs, which can't outgrow it.

With a hard disk of ours (below), exec stays: it has its ~60 KB in the
trapdoor and the bottom of chip RAM, the root is in fast RAM, and Linux has
what exec had free. MemTotal: 1,260-1,272 KB, without exec 1,444.

## The screen (2027-01-01)

640x256 (NTSC 640x200), one bitplane: no flicker, pixels twice as tall as
wide. Interlaced, 640x512 (NTSC 640x400), with `a500.lace` on the kernel's
command line: the left mouse button held while it loads, `Amiget a500.lace`
from a hard disk, or make-amiga.sh's CMDLINE.
The apps fit in both (Doubles, Bubbles and Wallpaper by sizes of their own
behind -DAMIGA; the Mac's code came out the same). NTSC: not tried.
The pointer is a hardware sprite the kernel moves each field. Its struct is
at /dev/pointer (asm/a500_pointer.h), not the Plus's /dev/kcursor: under that name
the SDK took it for the Plus's struct, and the games read the mouse's y for its x
(a card picked up in Solitaire went far to the left), and counted in its fields.

## Kickstart's graphics.library (2027-01-01)

Topaz is the ROM's. The desktop's big fills and its copies (a window moved, a
scroll, the band put on the screen) are the ROM's RectFill and BltBitMap:
userland/amiga-rom.h. The loader keeps exec's and graphics.library's bases
in chip RAM for that. In FS-UAE, in ms:

| | 68000 | ROM |
|---|---|---|
| fill 300x200, solid | 15.8 | 4-6 |
| fill 300x200, the desktop's pattern | 15.8 | 7.5-8.3 |
| move 304x200 | 38 | 6 |
| 40 characters of Topaz | 24 | (Text hangs); our own new loop: 11 |

- Pens and modes only by SetAPen and SetDrMd: they work out the minterms
  kept in the RastPort. Written into its fields, white came out black.
- Text() hangs: it seems to want more of exec than is left. Not looked into.
- NUGDESK_CFLAGS=-DROMBENCH: a build that times these and compares them bit by
  bit with the 68000's own. 36 of 36 fills the same; of 24 texts and moves
  the only differences were in the console's cursor cell, outside them all.

- The blitter writes wherever it's told, and there's no MMU. The desktop draws an
  app's commands in the band, and that path (app_read_) didn't say which row the
  band starts at (rom_band_y): the fills went to the row an earlier repaint had,
  before the band or after it, over the ROM libraries' bases, the sound's and the
  floppies' buffers. Solitaire's Table Pattern froze the desktop each time; a
  window half off the screen lost a part of its picture. Fixed, and rom_fill and
  rom_copy now do nothing outside their bitmap (rom_in).

## Starting from a hard disk (2027-01-01)

Kickstart 1.3 starts a hard disk by its controller's ROM, which reads the
partition table (the RDB) and starts the partition's AmigaDOS: a boot block of
our own on it isn't run. So a small AmigaDOS (OFS, which is in the ROM)
partition, as a UEFI PC's: `Amiget` (boot/amiget.S), `Amiget.sys` (stage 2, the
kernel and the root, not packed), and an s/startup-sequence of one line.
mkhdf.sh makes build/amiget.hdf so (needs amitools), and the two files alone,
build/hd/, to copy onto a disk that's in use already. A bootable floppy in DF0
still comes first.

Tried with FS-UAE's own hard disk and with an A590's ROM (7.0). To init: 38 s
(packed 96 s, as from the floppy). Kickstart 2.05 and 3.1.4 start it too,
drawing by the 68000.

## The hard disk, by its ROM's driver (2027-01-01)

/dev/hd0 (68000/a500/romdisk.c) has no hardware of its own to know: it calls
the exec device in the controller's ROM, whatever that is. Exec and the driver
stay in memory, frozen. Each transfer goes through a gate (boot/gate.S), which
swaps the vectors, the interrupts and the stacks, lets exec do one DoIO, and
freezes it again. Linux stands still meanwhile: keys and mouse wait.

- It is one partition, the first of DosType 0x4E554700 ("NUG\0"), in the
  RDB; nothing outside it can be reached. mkhdf.sh makes it. On another disk:
  HDToolBox, a partition of that type, not automounted, then
  `PFS=/dev/hd0 pfs format`. pfs's files, as on the floppies: no block layer
  (with Minix, 134 KB of kernel). The desktop shows it as Hard Disk.
- None found, or `a500.norom` on the command line: exec's thrown away, as before.
- Found from a floppy start as well (expansion.library's MountList).
- The loader (boot/keep.c) retires trackdisk.device's and input.device's tasks,
  and two vertical-blank servers. graphics.library's sets CIA-B's line count
  back, by which Linux measures how long exec had the machine: with it there,
  the clock jumped 18 minutes at a time.
- mem_map has no entries for the 8 MB between fast RAM and the trapdoor (the
  kernel gives that part back): alloc_pages_run and nugget_free_run step over it
  (nugget_hole). Before, /proc/meminfo hung.

| ROM driver | |
|---|---|
| A590, 7.0, scsi.device; Kickstart 1.3 | starts; 1 MB written and read back the same; 490 KB/s read |
| A600's IDE, scsi.device; 3.1.4 | starts; 100 KB the same |
| FS-UAE's uaehf.device; 1.3 | starts; 200 KB the same |

The clock over 28 MB of reads: 56.28 s by uptime, 56.2 s by the host's. Kept over
a restart: what was written just before it. Not tried: other real cards (Buddha,
ACA500...), an A590's XT disk, a disk over 4 GB (our partition must be
below 4 GB), a disk's errors.

    python3 amiga/emu.py --hd amiga/build/amiget.hdf --a590 ROM -f SCRIPT

## Time

The Mac's apps take the vertical blanks they count as 1/60 s. PAL has 50, so
the kernel's count (a500_blanks) goes up 6 for every 5 fields.

## Floppies

/dev/fd0 and fd1, AmigaDOS's track format, by Paula's DMA; ~16 KB/s read.
pfs keeps files on them (lisa/pfs.c). Put, get, rm, mkdir and format tried,
files read back the same; the desktop's own Initialize, and disks swapped in
DF0 alone, not tried.

## Not done

- Starting takes ~90 s to init (FAST=1 builds): mostly inflating, in C.
- On the real machine Bricks once left a ball on the screen as a game began,
  and the desktop crashed with Wallpaper's window moved off the screen. Neither seen
  in FS-UAE; maybe both the blitter's fills outside the band (above). To try again there.
- LisaQuest's message and status lines are wider than its window in Topaz.
- NugEdit: built, not tried. Landmine, Scribble, Settings: opened, no more.
- Shut Down, the desktop's Restart (`reboot` works), and the right Amiga key's shortcuts: not tried.
- A German keymap. build-app-amiga.sh.
