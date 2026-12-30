# Nugget Linux on the 68030 Macs

One image (`mac030/out/HD00_512.hda`) for the 68030 Macs with an MMU: the user's SE/30 and Macintosh TV so far. The folder began as `mactv/`, for the Mac TV, and was renamed when the same booter and kernel booted the SE/30.

## The Macintosh TV

The user's Macintosh TV: a 32 MHz 68030 (with an MMU, no FPU), 8 MB, Cuda ADB, a 640 × 480 screen, LC-family I/O. It boots from a BlueSCSI. This is full MMU Linux, mainline's Mac support (which knows the machine: `MAC_MODEL_TV`, Gestalt 88), like the NeXT port, not the Plus's nommu build.

## Building

    mac030/make-mac030.sh          # -> mac030/out/HD00_512.hda (BB=1: BusyBox again)
    MACHINE=macse30 RAM=16M DISK=mac030/out/HD00_512.hda SECS=90 SHOTS=30,90 mac030/run-mame.sh

- **BusyBox:** the Plus's applet set (`userland/busybox-nommu-base.config`) plus `mac030/busybox.frag` (glibc, static, `-m68030`, its own init; the shell's line editing, history saved to `~/.hush_history`, Tab completion, and job control, which hush's saved history needs). 1.2 MB.
- **Kernel:** `src/linux/arch/m68k/configs/mac030_defconfig`: 68030 only, FPU emulation, Cuda ADB, `macfb`, the SCC, a gzipped initramfs. No block devices or networking yet.
- **Boot:** `boot/bb.S` (the boot blocks), `boot/start.S` and `boot/stage2.c` (stage 2), `boot/layout.h` (where things go).
- **Disk:** `mkdisk.py` (an HFS volume with one file, "Linux": stage 2 then the kernel), then `floppy/mkhda.py` (the partition map and the Plus's SCSI driver, `floppy/build/scsidrvr.bin`).

## How it boots

1. The ROM loads our driver from the disk's driver partition. It goes through the ROM's SCSI Manager, so it works on any Mac ROM, not just the Plus's. The ROM then mounts the HFS volume and runs its boot blocks: a System floppy's header with bbVersion's high byte set to 0x44 ('D'), else the ROM won't run our code.
2. `bb.S` reads stage 2 (the file's first 64 KB) to 0x700000 with `_Read` and jumps to it.
3. Stage 2, with the ROM still running, reads:
   - Gestalt 'mach' and 'proc'
   - MemTop
   - the main GDevice's PixMap (screen address, depth, row bytes, size)
   - SCCRd, VIA, ROMBase, Time
   - the MMU's TC and the CACR

   It prints all of this on the screen in the kernel's 8×16 font, at whatever depth the ROM set, so a photo shows what it found.
4. It reads the kernel 64 KB at a time with a progress bar, in whole 512-byte blocks (our driver reads no less). The first part goes to 0x100000–0x3E0000 and the rest to 0x420000–0x6F0000. The ROM's boot blocks and stack sit at MemTop / 2 (4 MB), as on the Plus, so the kernel goes either side of them. It checks the system heap ends below 0x100000 and the stack is where expected.
5. It writes the bootinfo (`MACH_MAC`, 68030, no FPU, the memory, the `BI_MAC_*` records), waits two seconds for a photo, then `go_linux` (start.S) does the rest:
   - interrupts off
   - the MMU off (TC, TT0, TT1)
   - the caches emptied and off
   - both parts copied down to 0x1000 and the bss cleared
   - the bootinfo put at `_end`
   - a jump to `_stext`

## Testing

- **MAME's `mactv` doesn't boot** (0.289): with or without a disk, at any memory size, the ROM fails startup test 0x0A (D7 = 0x01020A00) and sits in its serial Test Manager loop. Its ROMs are in `mame/roms` (git-ignored) and a copy of the ROM is in `mac030/rom/`.
- **MAME's `maclc2` at 8 MB is the stand-in:** an 030 with V8, which Linux also supports. `mac030/run-mame.sh` runs any of them (`MACHINE=`). For the LC II, run `mame maclc2 -ramsize 8M -hard file.hd` with `mac030/shot.lua` for screenshots.
- **2026-12-14, on the LC II:** stage 2 found machine 19 (the LC: the LC II's ROM says so), 8192 KB, the screen at 0x50F40000 (1 bit, 1024-byte rows), the MMU on (TC 0x80F84500), the system heap to 0xBBE8, and SP 0x40FDA4. Linux booted to the BusyBox shell: `macfb`, the SCC, Cuda/Egret ADB with the keyboard and mouse.

Lessons:
- An unpatched header (bbVersion 0x0017) gave the "?" disk.
- The kernel's font file has a hex comment before each glyph; those comments must be stripped before reading the glyph data.
- A read that isn't a whole number of blocks gets paramErr (-50) from our driver.
- With the full BusyBox and an untrimmed kernel, the initramfs's unpacking ran out of memory (3.3 MB free of 8).

## On the real Mac TV (2026-12-14)

- The Plus's hard disk image boots there as far as its loader: the ROM takes our driver, mounts the volume and runs its boot blocks.
- The first Mac TV image sat at the Happy Mac. The second, with progress blocks, showed two blocks, white, not black: the screen is in thousands or millions of colors, where an all-ones byte is white. So the boot blocks ran and found enough memory, but reading stage 2 (64 KB in one go, to 0x600000) failed all four tries.
- The third image (untried) reads the way the Plus's boot blocks do, 16 KB at a time to 0x3C0000, and reads the kernel 16 KB at a time too. Nothing goes above 0x500000. A failed read shows its error (negated) in binary as a second row of marks. It still boots on the LC II.
- Then the Mac TV's power supply failed, so the work is paused there.
- The user's archive has ROM EDE66CBD (Color Classic II, LC 550, Performa 275/550/560, Macintosh TV), copied to `mac030/rom/ede66cbd.rom`. In MAME's `mactv` it gives a white screen instead of gray, so it doesn't fix the emulator either. A second `cuda.zip` was identical to MAME's.

## The SE/30 (2026-12-14)

The same image boots the SE/30. The booter and kernel are for 68030 Macs, not just the Mac TV; stage 2 now says "Nugget Linux for 68030 Macs".

- MAME's `macse30`: `mame/roms/macse30.zip` (the user's: the 97221136 ROM and `se30vrom.uk6`), plus `adbmodem.zip` for the ADB chip. Boots to the shell at 8, 16 and 32 MB, with `macfb` on the built-in 512 × 342 screen and the Mac II ADB driver.
- **No Gestalt in the ROM** (it came with System 6.0.4): calling `_Gestalt` was a Sad Mac 0F/0C (unimplemented trap). Stage 2 checks the OS trap table first (`_Gestalt` the same as `_Unimplemented`: missing). Without it, the model is BoxFlag + 6 and the processor CPUFlag + 1. But BoxFlag + 6 made MAME's SE/30 a Portable (10), so the 97221136 ROM with a screen at 0xFExxxxxx is taken as the SE/30 (9).
- **The ROM's MMU:** in 24-bit mode it's on (TC 0x80F84500, its tables in ROM at 0x40800050). Logical 0–8 MB is RAM, above that the ROM and I/O; the screen's 0x00FE8040 is physically 0xFEE08040. Stage 2 asks the 030 with PTESTR for each address's physical one: the screen's, and the memory chunks (runs of physical pages, RAM only: below 0x40000000). It copies the kernel with the MMU still on, after checking that the kernel's place and stage 2 are the same with it off, then turns it off and jumps (`go_linux`'s zero from stage 2, not the stack).
- A bug, fixed: unmapped pages made fake chunks at 0xFFFFFFFF; at 16 MB the kernel crashed in its memory setup (PC 0xFFFFFFFF, A4 in `m68k_memory`).
- The kernel's console is also on the modem port (`console=ttyS0,9600 console=tty0`); MAME: `-modem null_modem -bitb1 socket.127.0.0.1:PORT` with `mame/serial-bridge.py`.
- `CONFIG_ADB_MACII` (the SE/30's VIA ADB) is on; `M68KFPU_EMU_ONLY` is off (the SE/30 has a 68882; the Mac TV has none, emulated). The bootinfo still says "no FPU": to do.
- **Still to do:** more than 8 MB. In 24-bit mode the ROM maps only 8 MB, so Linux gets that much. The rest needs finding (banks A at 0, B at 0x04000000).

## The real SE/30 boots (2026-12-15)

The user's SE/30 (BMOW ROM, 128 MB) reached the BusyBox shell. What it took:

- **BMOW's ROM** runs the SE/30 in 24-bit mode with 128 MB: TC 80F84500, its MMU tables at 0x07FFFD10 (the top of the 128 MB, short format), no TT. Its Gestalt says machine 9 and processor 4. It shows its own screen and a "Press R for RAM disk, X for ROM disk" prompt before booting from the disk.
- **Stage 2 moved:** a fixed 0x3C0000 was overwritten, so stage 2 crashed partway through its first line. It now goes 0x40000 under the ROM's stack (`bb.S` works it out) and is position independent (`-mpcrel`; the build links it at two addresses and compares). The kernel is read from past the system heap's real end.
- **The screen:** drawn through ScrnBase and ScreenRow, as the progress blocks are. The PixMap gives only the depth and size, when it's the same screen.
- **Interrupts:** off while stage 2 works, on only around the ROM's calls. (The two-second wait with interrupts on passed fine; the crash it was meant to catch was the next item.)
- **The MMU tables are read physically,** through a TT0 window (that address's 16 MB, cache inhibited) for each read: at 0x07FFFD10 they're beyond what 24-bit mode maps, and reading them through the MMU was a bus error. Stage 2 walks the tables itself, short or long descriptors as each pointer says (the LC II's are long; PTEST's last descriptor read as short gave nonsense), early termination included.
- **The RAM the ROM doesn't map** (8 of 128 MB) is found physically: a tag written in every megabyte up to MemTop, then each read back (a mirror shows), bus errors caught by a handler of stage 2's own (`probe_vec`), then everything put back. The SE/30's second bank (at 64 MB) is looked for when the first ends early. MAME at 32 and 64 MB: Linux gets it all ("61164K/65536K available").
- **The screen is cleared to black before the jump,** and `fbcon=margin:1` goes on the command line on 1-bit screens: the console's margin is color 0, white on MONO01, which left a white strip under the SE/30's 21 rows (336 of 342).
- **The SE/30 is identified** as 9 by its 64-byte-row screen (512 × 342), when the ROM has no Gestalt (the stock 97221136) or says a IIci or IIsi (11, 18, as BMOW's might). Gestalt 'fpu ' or, for the SE/30, a 68882 goes in the bootinfo.
- **MAME's SE/30 can't take the FPU:** with the bootinfo saying 68882, every program failed ("can't open /dev/tty1", `/dev` never mounted). The real SE/30 is fine. `NOFPU=1 ./make-mac030.sh` builds a MAME test image without it.
- **Bugs fixed along the way:**
  - A ROM call's result was read after `ints_off`, which reused the register: the LC II's machine came out as an address.
  - The long screen lines were cut off at 512 pixels; the lines are short now.

## The console and NugDesk on the SE/30 (2026-12-15)

- **Console speed:** with no hint from `macfb`, the console scrolled by redrawing all 64 × 21 glyphs for each new line, through the generic pixel-at-a-time `cfb_imageblit`. `macfb` now sets `FBINFO_HWACCEL_COPYAREA | FBINFO_READS_FAST`, and the config turns on `FRAMEBUFFER_CONSOLE_LEGACY_ACCELERATION`, so our fbcon patch's single block move applies. On 1-bit screens `macfb` also uses macplusfb's byte-wise glyph drawing and its `movem` row move. In MAME, a listing went from 8.9 s to 4.2 s. The `movem` uses A3, not the Plus's A2: in an MMU kernel A2 is `current`, and clobbering it crashed the scheduler.
- **The Command key:** `CONFIG_ADB_COMMAND_IS_CTRL` (our addition to `adbhid`) reports ADB Command (0x37) as `KEY_RIGHTCTRL`, as the Plus's and NeXT's kernels do, so Command-letter is the letter's control code to the console, NugDesk and the apps.
- **NugDesk:** built `-DMACPLUS -DSE30` (static glibc, `-m68030`) into the image. `SE30` means the Plus's 512 × 342 1-bit screen drawn on directly, at its offset into the mapped page (0xFE008040: 0x40 in); our own pointer, as there's no `/dev/kcursor`; and the ROM mapped through `/dev/mem` for Chicago, at the address stage 2 adds to the command line (`nugget.rom=`). `MMUMAC` (shared with the NeXT) means apps in `/apps` with the games among them, and no Plus installer. The About box takes the model from `/proc/hardware`. The kernel gets legacy ptys (NugTerm's `/dev/ptyp0`…) and `/dev/mem`.
- **In MAME's SE/30 at 32 MB:** the desktop in Chicago, the Apps menu and its submenus, NugTerm running a shell; `free` showed 26 MB free with the desktop up.

## Everything in, the root on the disk (2026-12-15)

- **The root on the BlueSCSI disk:** with every app and game in it, the initramfs made a 5.8 MB kernel image, past what stage 2 can stage under 8 MB. The root is now an ext2 partition, the disk's fourth (`mkhda030.py`: map, driver, HFS boot volume, root; Linux names them `sda1`–`sda4`). Stage 2 passes `root=/dev/sda4 rootwait rw`. The kernel has SCSI (`mac_scsi`), Mac partitions, ext2 and HFS, and no initramfs: 2.9 MB.
- **Building the root:** `make-mac030.sh` writes it as a tar (owned by root) in Docker, then on the host unpacks it and runs Homebrew's `mke2fs -d` (1 GB, `ROOT_MB=`: room for nugpkg's packages, build-essential's 125 MB and its download). That `mke2fs` takes no tarball, and the files come out owned by the Mac user's ID: harmless for now.
- **MAME's SE/30:** its 5380's pseudo-DMA made `macscsi_pread` jump to 0. `NOFPU=1` builds also pass `mac_scsi.setup_use_pdma=0`. Polled SCSI is slow there: a big app can sit in D state for a minute paging itself in.
- **The apps and games:** all built `-DSE30` (`build-app-030.sh`, shared glibc). The SDK draws straight on the screen as on the Plus, mapped at its page offset. The SE/30 desktop uses the Lisa's lease-aware pointer: none over a window that draws itself, the SDK drawing it there. GB Emu's MMU branches (ROMs as files in `/Games/ROMs`, `move ccr`, cache flushes in C and in `gbjit_s.S`) are NeXT-or-SE30.
- **The blanks:** `macfb` now has the Plus's `MACPLUSFB_VBLS` and `MACPLUSFB_WAITVBL` and a counter page at mmap offset 0x01000000, as `nextfb` does, ticked 60 times a second by an hrtimer. The SDK uses them on the SE/30 as on the NeXT.
- **fetch:** `-DSE30`. The model from `/proc/hardware`, the CPU, clock and FPU from `/proc/cpuinfo` (tab separated), and the root's ext2 size from `statfs`.
- **Chicago on BMOW's ROM:** the 32-bit clean ROMs (version 0x067C: IIci, IIsi, BMOW's SE/30 ROM) have a linked list of ROM resources at the header's offset, not a resource map. Each entry is a machine mask, the next entry's offset, the data's offset, the type and the ID. `rom_font` walks it for FONT 12 when the version word is 0x0300 or more. Checked against the IIsi and IIci ROMs: FONT 12 at 0x7DB90, Chicago, 15 pixels.
- **Keys:** the ADB keyboard has Control and Command both. `CONFIG_ADB_COMMAND_IS_ALT` (replacing `_IS_CTRL`) reports Command as Alt, so the console sends Escape before the key, and Option as AltGr. NugDesk `-DSE30` takes ESC+key as Command-key: the shortcuts, or in a terminal its menu (N, W, C, V, A), never to the shell. A real control code goes to the front window as it is, so Control-C is the shell's. The Plus keeps Command as Control.

## Nugget HD, full screen, sound and the DaynaPORT (2026-12-15)

- **Nugget HD:** the SE/30's first desktop disk is "Nugget HD" (`UNIXHD` in `nugdesk.c`), as on the Plus's hard disk, but it is `/hd` on the ext2 root, not an HFS volume: its `Applications` and `Games` hold links to `/apps` (where the Apps menu finds them), and the GB Emu ROMs are in `Games/ROMs`. It can be written to, as the RAM disk can, and is offered in Open and Save As. What goes from it to the Trash is deleted for good, after asking, as from the Plus's hard disk. `Applications` and `Games` can't be renamed or thrown away. Linux's own root (`/bin`, `/etc` ...) isn't shown as a disk.
- **Full screen:** the Plus's games flip between its two hardware screens; the SE/30 has one. The SDK's `nug_pages` gives two pages in memory and `nug_page_show` copies the one shown to the screen, writing only the longs that differ from a copy of what's there. Time Guy 3D, Super Action Guy and Great Borrow Car 6 use them (`PAGE_SHOW`), and GB Emu draws on the screen itself (`nug_page_screen`). Moof already managed without a second page. Checked in MAME: Time Guy's full-screen menu.
- **Sound:** `arch/m68k/mac/nugsound.c` (`CONFIG_MAC_NUGSOUND`) is the Plus's `/dev/sound` on the Apple Sound Chip, with `/proc/macplus_volume` and `/proc/macplus_beep`. The notes are synthesized as 8-bit samples into FIFO A at 22,257 Hz. A timer each tick (20 ms at the 68030 Macs' 50 Hz: no high-resolution timers) reads the status (bit 0 half empty, bit 1 empty or full; reading clears it) and tops FIFO A up to 7/8, from an upper bound on what it holds: what went in, less what's played since at 22,000 a second, at most half once it says half empty. No interrupt is used. (Adding 512 only at half empty left 3 ms to spare at 20 ms ticks; and taking bit 1 for empty when it meant full put 1,000 more into a full FIFO: a garbled, echo-y sound.) The chip is turned off once the queue has played out. Checked in MAME with `-wavwrite`: an 880 Hz beep, fading.
- **The DaynaPORT:** Linux's `mac_scsi` has the bus here, so `userland/dayna030.c` is a daemon. It finds the adapter on `/dev/sg*` by INQUIRY and speaks the Plus driver's commands through `SG_IO`. Frames go to Linux through a TAP device named `eth0`, with the adapter's address. It's started from `rcS` and says so if there's no adapter. The kernel now has IPv4, TUN and SCSI generic; BusyBox has the Plus's network applets (`macplus-net.frag`); `eth-up` and the Network panel work as on the Plus. FrogSurf is in Applications. Not testable in MAME, which has no DaynaPORT.
- **Room:** networking made the kernel 3.86 MB, past what stage 2 can stage under an 8 MB ROM layout. Trimming the printk buffers (`LOG_BUF_SHIFT=12`: they were 540 KB), the initrd decompressors, HID, core dumps and socket diagnostics brought it to 3.17 MB.
- **SCSI LUNs:** MAME's CD-ROM answered on all eight LUNs. `scsi_mod.max_luns=1` is now on the command line.
- **MAME's keyboard:** keys typed through MAME's natural keyboard never reached Linux's ADB keyboard (no events on `event0`). `run-mame.sh` has `KEYS=` for when that works. On the real SE/30 the keys work.

## Using the SE/30's memory, sampled sound, the floppy drives (2026-12-15)

- **Memory:** the MMU builds (`MMUMAC`: the SE/30 and the NeXT) raise NugDesk's Plus-sized limits: 24 windows (was 10), 8 terminals (8 legacy ptys in the kernel), 64 KB of scrollback each (8 KB), 256 KB of undo in NugEdit (16 KB), and 512 items dragged at once (48). FrogSurf keeps 32 pages and 1 MB in its back/forward cache (6, 32 KB), 64 history entries (16), and 512 KB of pictures on a page (48 KB). The page itself is still FrogFind's ~16 KB part. GB Emu keeps 2048 4 KB pages on the SE/30 (8 MB, the largest ROM, whole).
- **Sampled sound:** `nugsound.c` adds `/dev/pcm`: 8-bit unsigned samples, mono, at the chip's 22,257 Hz, written as they're to be played. It has a 32 KB buffer (about 1.5 s); a write waits while it's full. The samples are mixed with `/dev/sound`'s notes in the same FIFO fill. `ioctl(PCM_DROP)` (`_IO('S', 1)`) empties it, so a game's new sound replaces the last one, and `fsync` waits until it has played. The SDK has `nug_pcm(samples, n, cut)`. Checked in MAME: a 440 Hz tone for exactly 1 s, with an 880 Hz beep mixed in.
- **Alert sounds:** NugDesk `-DSE30` makes its five alert sounds (Beep, Chime, Click, Boing, Drip) as samples, not the Plus's square waves: sine partials under decaying envelopes (Chime is two bell notes a third apart, Boing a wobbling glide, Drip a falling drop and its echo). They are made the first time each is wanted, kept, and played through `/dev/pcm`, falling back to the notes without it.
- **The floppies:** `arch/m68k/mac/nugfloppy.c` (`CONFIG_MAC_NUGFLOPPY`) is the Plus's driver, `68000/macplus/floppy.c`, compiled again with `NUG030` for the SWIM at 0x50F16000. Its IWM mode has the same lines, 0x200 apart, and the head select is VIA 1's PA5, as on the Plus. `nugiwm.S` is the Plus's `iwm.S` at that address. It gives `/dev/fd0` and `/dev/fd1` (both bays) for 800K and 400K GCR disks. Mainline's `swim.c` reads only 1.44 MB MFM disks. The HD20 and Mini vMac parts are left out. `hfsutil` (hmount, hcopy, floppysaver, and `hfsd`, the desktop's Mac disks) is built for the 68030 into `/bin`, so the desktop shows a floppy when one is put in, as on the Plus.
  - **The SuperDrive** can start in its MFM mode (MAME's does). The driver sends "GCR mode on" (register 0x07 in the driver's numbering; MAME's 0xD) when the drive says it's a SuperDrive (0x05).
  - **Reading too fast:** the IWM keeps a byte in its data register about 14 of its clocks (~1 µs) after it's read, and MAME's SWIM keeps it longer with each read. A 68030 polling at once saw each byte two or three times, and no D5 AA 96 mark ever matched. With `IWM_GAP`, `GETB` pauses ~3 µs after each byte (`macplus_iwm_gap`, from `loops_per_jiffy`), in `d4`'s high word.
  - **Lost ticks:** the driver masks interrupts for a revolution at a time. `via.c` now has `mac_tick_mark`/`mac_tick_catchup` (the Plus's `macplus_tick_*`), and the next timer tick makes up the ticks lost.
  - **Checked in MAME** (`FLOPAT="t:file"` in `run-mame.sh` puts a disk in at t seconds: the ROM ejects at startup a disk it can't start from): `floppysaver -c` read an 800K disk in 28 s, 160 passes, every sector the first time. `hcopy` wrote a file, and the image on the Mac had it afterwards. The desktop showed the disk and opened it. Reading with `dd` while the desktop's `hfsd` also polls the drive is slow, as they take turns at the track cache.

## The SE/30's own blank (2026-12-15)

- **The interrupt:** the built-in video's blank comes as NuBus slot E's interrupt (VIA 2 port A bit 5, through CA1). It is on while VIA 1's PB6 is 0; mainline turns it off at boot. `macfb` now takes `IRQ_NUBUS_E` on the SE/30, turns it on, and answers each by setting PB6 to 1 and back to 0. Each interrupt adds the frames since the last one to the blank count (60.15 Hz), so the count stays 60 a second when MAME's comes every other frame (30 a second there: its `vblank_irq` toggles). The 60 Hz timer counts instead whenever no blank has come for 100 ms.
- **Pages copied after the blank:** `nug_page_show` now waits for the next blank, then copies the changed longs. The beam is at the top and the copy outruns it, so the frame doesn't tear. It returns the count before that blank, so the game's own wait before drawing into the other page (the Plus's flip only took effect at the next blank) is already over. The frame rate is the same as before: the wait used to come after the copy.
- **Checked in MAME:** `vbl` in `/proc/interrupts` at 30 a second, no storm, and Time Guy's full-screen menu drawn through it.
- **Already so:** SCSI pseudo-DMA is on in the real-hardware builds (`mac_scsi`'s default); only `NOFPU=1` (MAME) turns it off. The games with keys already take the arrows alongside WASD.

## DOOM (2026-12-15)

- **What it is:** id's DOOM itself, not the Plus's Doom64KB. It's doomgeneric (ozkl/doomgeneric, GPL: Chocolate Doom's portable code), fetched by `doom/se30/build-doom-030.sh` at a fixed commit (e257a09) into the work volume, never into the repository. `doom/se30/doomnug.c` is its platform: an app of the desktop's, "DOOM" in Games. It runs beside the desktop, with no reboot into a system of its own as on the Plus.
- **The WADs:** in Nugget HD's `Games/WADs`, copied in from `doom-testing/` (or `DOOMWADS=`), never the repository. The first found of DOOM.WAD, DOOM2.WAD, DOOM1.WAD, Plutonia, TNT, freedoom2, freedoom1 that this Doom can play. The project's DOOM1.WAD is the 1.1 shareware: its status bar is in halves (STMBARL, STMBARR), with no STBAR, and Chocolate Doom plays only 1.666 and later, so it's skipped (`wad_ok`). Freedoom 0.13's freedoom1.wad (BSD) plays. Doom's memory zone is a quarter of RAM (8–48 MB: `-mb`); the default 6 MB dropped Freedoom's lumps. Saves and settings are in `/root`; its messages go to `/root/doom.log`.
- **The screen:** full screen (`nug_fullscreen`), one SDK page. Doom's 320 × 200 goes to all 512 × 342. Its palette as it is now (the red when hurt) is made gray with brightness 0.06–0.62 stretched to black–white (tried on a demo's frames with a host build that saves them: a square-root curve washed it all to mid-gray), and a 4 × 4 ordered dither. 320 to 512 is 5 to 8, so each byte is 5 of Doom's pixels in a fixed 2, 2, 1, 2, 1, with the dither's columns lined up: five lookups in tables made when the palette changes (`ditherasm.S`, 11 instructions a byte). Rows whose Doom row is unchanged aren't dithered again. `nug_page_show` copies what changed after the blank.
- **Speed:** Low detail to start (half the columns; Options has High). Its column and span drawing are `drawlow.c` and `drawasm.S`, each pixel pair one word from the colormaps made words. In MAME's SE/30 (3.63 BogoMIPS, like a real one's), a busy demo ran at about 1 to 1.9 frames a second; profiled by sampling the PC each frame (`DOOM.elf` in `out/`), the drawing, the dither and the kernel's timers and SCSI share it.
- **The keys:** the ADB keyboard's events, grabbed: arrows, Control or Command fire (Command is Alt here), Option strafe, Shift run, Space use, comma and period sidestep, Escape the menu.
- **The sound:** effects mixed in the app (8 channels, 16.16 steps from their 11,025 or 22,050 Hz to the chip's 22,257) and written to `/dev/pcm` only while something plays, up to 0.4 s ahead; a new sound drops what's written and mixes again from now. Checked in MAME's WAV: the demo's sounds. No music yet.
- **Tests:** `DOOMARGS` (more of Doom's arguments: `-timedemo demo1`) and `DOOMFPS=1` (the rate, and where the time goes, in `doom.log`).

## Real-hardware fixes, the network driver, GB sound, DOOM 1.1 (2026-12-15)

- **Boot screen:** the Plus's -- stage 2 draws the penguin, NUGGET LINUX, the bar and its line (the Plus's 512 x 342 centered; `font6x11.h` and `icon.h` made by the build); the kernel goes on with STARTING THE DEVICES (macfb's probe) and STARTING THE SYSTEM (late initcall), `quiet` and `FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER` keeping the screen until the first program writes; macfb stops drawing the status once the console has drawn. adbhid's "not yet registered" is a warning now (it took the screen at once in MAME).
- **The DaynaPORT in the kernel:** `arch/m68k/mac/nugdayna.c` (MAC_NUGDAYNA), a SCSI upper-level driver bound by INQUIRY ("Dayna", "SCSI/Link"), eth0, polled from an ordered work queue only while eth0 is up (5 ms with traffic, 40 ms for 2 s, then 250 ms), enabled on open, disabled on stop. dayna030, TUN and SCSI generic gone. **mac_scsi: pseudo-DMA for disks only** -- the DaynaPORT answers a READ with less than asked (often 6 bytes) and pseudo-DMA's short reads lost the packets: ping failed with dayna030 and the first driver both. Works on the real SE/30.
- **Settings on Nugget HD:** the Network panel's (`/hd/NugPrefs/Network`, loaded at start and connected), Wallpaper's Save, and the apps' "@0:" requests (Time Guy's save, Solitaire, IRC, MUD) mapped to `/hd/...` in NP_DISK (`unix_app_ask`).
- **romfont.h** (Bricks, Solitaire) maps the ROM from /dev/mem (nugget.rom=) on the SE/30 -- reading 0x400000 crashed them, reported as "not enough memory".
- **The desktop at boot:** `/etc/profile` runs nugdesk on tty1's first login shell, as startx from a .profile; `/etc/default/nugdesk` DESKTOP=yes|no. Quit Desktop leaves the shell. (Test images set DESKTOP=no.)
- **A game's captured mouse** (Solitaire's drag) hides the desktop's own pointer on the SE/30 (the Plus's kernel pointer was the only one hidden).
- **GB Emu sound:** `userland/nugapp/gbapu.c` (GB_APU, SE/30 only, included by gbcore.c): the DMG's four channels, length, envelope, sweep, the 512 Hz frame sequencer, made up to each sound write's clock and at the frame's end, at 11,128 Hz given twice to /dev/pcm, paced by the clock (a lead of 1/20 s when dry, 1/4 s at most ahead). The JIT sends sound writes to C while `japu` (offset 330) is set. Machine > Sound (saved as "sound"); the music's code runs whenever it's on.
- **nugsound:** a FIFO that asks for nothing for 100 ms while samples wait is set up again (the ASC left in another mode: /dev/pcm had stayed full, EAGAIN, silence).
- **DOOM 1.1 shareware:** `doom/se30/oldwad.py` (run by build-doom-030.sh): STMBARL/STMBARR for STBAR, no STTMINUS/WIMINUS, missing music skipped, the old demo format (and no "is turbo!"). The image carries Freedoom only when there's no other WAD. Zone: a quarter of RAM, 4-48 MB.

## The SE/30 in Snow (2026-12-16)

Snow 1.6 runs the normal image (`out/HD00_512.hda`, the disk at SCSI ID 0)
with its own SE/30 ROM (97221136, plus the video ROM `se30vrom.uk6`) and
its default settings. Three kernel changes made that work. On real hardware
each takes a path that is never reached.

- **No IDENTIFY.** Snow's 5380 targets ignore ATN and go straight to the
  command phase: no MESSAGE OUT, as the Mac ROM never sends a message.
  Linux's driver (`drivers/scsi/NCR5380.c`) insisted on sending IDENTIFY,
  so every ID looked empty and the kernel waited for `/dev/sda4` forever.
  Now, if the phase after selection isn't MESSAGE OUT, it drops ATN and
  goes on without IDENTIFY, LUN 0 only. That's allowed for SCSI-1 targets.
- **Pseudo-DMA without the erratum fixup.** On reads, the driver moves one
  byte fewer than asked, then waits for the 5380 to latch the last byte and
  drop REQ. Snow never latches it, which showed as `PDMA fixup: !REQ
  timeout`, and Linux then fell back to slow polled I/O for good. Now that
  timeout turns `FLAG_DMA_FIXUP` off for the host (`fixup_dropped`), so
  whole transfers go by pseudo-DMA.
- **Snow's absolute mouse** (`arch/m68k/mac/nugsnow.c`). In its default
  mouse mode, Snow moves no ADB mouse (clicks still come by ADB). Instead it
  writes the host pointer's place into Mac OS's MTemp (0x828) and RawMouse
  (0x82C), through the CPU's tables, and only once RawMouse reads (15, 15),
  which the ROM sets as it boots.
  - The kernel leaves page 0 unmapped, to catch null pointers.
  - So once a disk answers INQUIRY with vendor `SNOW`, the driver maps
    page 0 for the kernel (SRP: supervisor mode, where the CPU idles) and
    writes (15, 15).
  - It then turns each change of MTemp into a relative move on a mouse of
    its own (`/dev/input/mice`): first far to the top left, then the place
    itself, so the desktop's pointer sits where Snow's is.

Keys always reached the kernel. Command-Q with no app open just does
nothing, which looked like a dead keyboard.

Testing in Snow:
- Swap `quiet loglevel=1` for `ignore_loglevel ` (same length) in
  `out/nugget-mac030.dsk` to see the boot messages.
- A line in `/etc/init.d/rcS` can log `/proc/interrupts` and raw
  `/dev/input/event*` to /root, read back with debugfs after Snow stops.
- Snow's TCP serial bridge (`--serial-bridge-a tcp:N`) streams NUL bytes
  into the modem port's shell, so it's no use for commands. Use macOS's
  `nc` with `-d` to read the port.

## Smoothness: the kernel draws the pointer (2026-12-17)

- **The pointer, as on the Plus:** macfb has `/dev/kcursor` too. The
  Plus's `struct macplus_cursor` (asm/macplus_cursor.h, its drawing code
  shared) is alone in a page: the desktop maps it read-write (the first to
  map it owns it; its file closed, the pointer goes), the SDK maps it for a
  leased window's drawing. The kernel draws the pointer at each blank
  (`macfb_vbl_count`: the SE/30's own interrupt, or the timer), unless the
  desktop's drawing (busy); an input handler on the pointing devices (ADB's
  mouse) moves x and y as the moves come, no acceleration (the desktop sets
  thresh high). So the pointer moves while the desktop waits on an app,
  draws a big window, or an app starts from the disk. `MPC_SCREEN(c)`: each
  side's own view of the screen (the kernel's `screen_base`, the SDK's
  `scr`; the Plus's `c->screen`). The page is mapped uncached for programs,
  and the kernel clears its cached copy before reading what they wrote.
- **A late lease answer's repaint** (an app slower than the desktop's 80 ms
  wait) is drawn by `leases_check`, before a lease may be given again: drawn
  from inside an app's batch, it came after a new lease and took it back,
  over and over (Bricks stayed white in MAME).
- **SCSI commands of 16 KB** (`max_sectors` 32, the MMU kernel's): a
  command's data moves with interrupts off, all of it.
- `/hd/nugui-trace` also logs the desktop's leases given and taken back,
  and what took one back.

## The 68040: the Color Classic's LC 575 board (2026-12-18)

The user's Color Classic "Mystic": an LC/Performa 575 board (Gestalt 92, MAC_MODEL_P575), a full 68040 at 43 MHz, 132 MB, a VGA mod; a 601 PowerPC card too (later). One image for both: the kernel is built for the 68030 and the 68040 (mac030_defconfig: CONFIG_M68040, CONFIG_SCSI_MAC_ESP for its 53C96), 3,276 KB.

- **Stage 2** checks CPUFlag (0x12F) before any `pmove`, an F-line trap on the 040. On a 68040: the MMU read with `movec` (TC, DTT0), addresses found with `ptestr` and MMUSR (T: a transparent window's, R: resident), physical reads and writes through DTT0 (cache inhibited); the data cache pushed (`cpusha`) before the ROM's tables are read; the bootinfo says 68040 CPU, FPU (Gestalt 'fpu ' 3) and MMU; `go_linux40` pushes the caches, turns them off, then TC, ITT0/1 and DTT0/1 off, `pflusha`.
- **The boot blocks** push the 040's caches before jumping to stage 2 (just read, copyback).
- **DAFB's blank interrupt** (the MEMCjr Macs: LC/Performa 475, 575, Quadra 605 -- Gestalt 89, 90, 92, 94, 95) is on slot F's line (VIA2 port A bit 6), held till it's cleared at the chip (Swatch: base 0xF9800000 + 0x100; +0x104 enables, +0x114 clears). The ROM leaves it on; Linux has no driver for it, and its slot dispatch looped there for good. Stage 2 turns it off and clears it.
- **The screen** is DAFB's 640 x 480, set by stage 2 as Mac OS would (`screen_mode`): the mode's VPBlock from the video's declaration ROM through the Slot Manager (the driver's slot and sResource from its DCE in the unit table; sRsrcInfo, sFindStruct 0x80 + log2 of the depth -- 0x80 1 bit, 0x83 8 -- and sGetBlock mVidParams: rows at +4, bounds at +6, pixel size at +32), then the driver's cscSetMode (_Control 2). At 1 bit, cscSetEntries 0 white, 1 black; at 8, stage 2 keeps the ROM's colors while it draws and sets ours last, just before the jump (`screen_pal8`: cscSetEntries, all 256 -- the kernel's own DAFB palette code is for the other DAFBs), then clears the screen to index 0. DAFB's rows are 1,024 bytes apart at every depth. QuickDraw's SetDepth answered nonsense this early, and DAFB's stride register read back 0 in MAME. VERBOSE builds put `nugget.setdepth=` (0 done, else the step that failed) and the VPBlock (`nugget.vp=`) on the command line.
- **NugDesk sizes itself** from the framebuffer at its start (SE30 builds: SW, SH and STRIDE variables, up to 1024 x 768, 1 bit; another depth, a message and the shell). Desktop pictures stay 512 x 342 files; on a bigger screen the desktop's copy has the picture in the middle and the pattern around it. About says the CPU, MMU and screen as they are. Checked at 640 x 480 in QEMU's q800 (`-g 640x480x1`: its rows 80 bytes; its 1-bit palette unset, two near-whites in a screendump) and on the SE/30 in MAME. Full-screen games' pages (`nug_pages`) still want 64-byte rows: refused elsewhere.
- **MAME `maclc575`:** `-ramsize 32M` (36M isn't one of its sizes: it gives 4 MB without a word, and the boot blocks stop at MIN_MEMTOP). Its turboscsi register takes no byte reads (a fatal error): `mac_esp.nopdma=1`, on the NOFPU build's command line. Its 68040 MMU refaults a user program's instruction fetch for ever (init at 0x80000314, an access error, fmt 7, the page mapped and the ATC entry flushed each time): MAME's. The same kernel and disk boot to the shell in QEMU's `q800` (`qemu-system-m68k -M q800 -m 32M -kernel vmlinux -append "console=ttyS0 root=/dev/sda4 rootwait rw" -drive file=HD.hda,format=raw`), CPU, MMU and FPU 68040.
- **VERBOSE=1 make-mac030.sh:** the kernel's messages (no `quiet loglevel=1`). MAME's serial: `-modem null_modem -bitb FILE`.

## The Color Classic on the real machine: memory, color, sound (2026-12-19)

- **The 040's copyback cache and /dev/kcursor:** the page was mapped uncached for the desktop, with a kernel cache_clear before each read -- right for the 030's write-through cache. On the 040, cache_clear pushes the line, and the kernel's stale copy wrote over the desktop's (its screen address 0): the desktop died at its first paint. macfb: on the 040, the page is cached in both views (the cache is physically tagged: one copy), and there's no clear. QEMU models no caches: a page shared by the kernel and a program needs a real 040.
- **MemTop isn't the memory:** in 24-bit mode the LC 575's MemTop says 8 MB, whatever is fitted. The kernel had 3.3 MB of it, so the desktop crawled, with programs read again from the disk all the time (free 256 KB, 150-330 disk interrupts a second). Stage 2 now probes physical RAM on the 040 as on BMOW's SE/30 (`ram_run`, a megabyte at a time up to 256 MB, the copyback cache pushed first). start.S's `probe_berr` handles the 040's format-7 access error: a read's PC is the faulting move's and runs again on rte, so it's stepped past (2 bytes: phys_read's `move.l (An),Dn`). The real CC: 00000000+8400000, 132 MB.
- **The palette** (`userland/nugpal8.h`; the desktop, the SDK and stage 2 share it): each entry's inverse at 255 less its index, so XOR 0xFF inverts as on a 1-bit screen (0 black, 255 white). 0-15 are the console's 16 colors as the kernel sets them, 16-19 four dark grays, 20-235 a 6 x 6 x 6 cube in 0x33 steps (symmetric), 236-255 the inverses of 0-19. The drag outline XORs with the gray (236): the gray goes black, white and black go gray.
- **The color desktop** (`nugdesk8`, `-DCOLOR8`; the 1-bit nugdesk execs it on an 8-bit screen): NATIVE pixels, a byte each, drawn straight into DAFB (STRIDE in 8-pixel units: 1,024 / 8). The pointer is the kernel's: `macplus_cursor` has an 8-bit mode (depth, ink8, paper8, save8; appended, so every user's layout before it is the same), drawn a pixel at a time at each blank. The menu's triangle is red (C_ACCENT, cube index 200). The NeXT's SHADOW way (a 16-bit picture in RAM, its changes converted) worked here first, but apps couldn't draw on the screen.
- **The SDK at 8 bits:** a lease that maps an 8-bit screen sets `scr8`. Fills (the gray solid, DIM through `pal8_dim`) and bitmaps (each 1-bit pixel black or white) are drawn a byte a pixel. `nug_screen_at` is NULL there, since its callers write 1-bit bytes (they fall back to nug_bits). `nug_screen_at8` and `nug_screen_depth` are for apps that render 8-bit themselves. Full screen (nug_pages) stays off on the color desktop for now.
- **Sound:** PrimeTime's EASC (MAME's asc.cpp, the real 575 the same) is always stereo, FIFO A left and B right, always 44,100 out; its sample-rate converter (0xF08 bit 7, the step less one at 0xF04: 0x8133 for 22,257) takes our rate, and its status isn't cleared by a read. nugsound writes each sample into both FIFOs. `nugsound.beep=1` (VERBOSE builds) beeps at the start: a kernel-only test for MAME's LC 575, which runs no programs (checked in its -wavwrite: 880 Hz, both channels).
- **Test rigs:** QEMU's q800 with `-g 640x480x8` runs the color desktop (stage 2 skipped: the palette set through macfb, `nugget.rom=` absent). NUGDESK_SCRIPT's `dbl` double-clicks (down/up pairs with waits in between didn't). MAME's `maclc575` runs stage 2 and the kernel only. `WAV=f.wav` in run-mame.sh records the sound.

## Color for the apps; the Color Classic's start and sound (2026-12-19)

- **The SDK in color:** `nug_colors()` (256 on an 8-bit screen, else 2), `nug_fill_c` (a palette color: NP_FILL pattern 6, its byte after) and `nug_pix8` (a picture a byte a pixel: on the screen itself when leased, else NP_PIX8 to the desktop; the 1-bit desktop draws both black or white by brightness). `nug_screen8`/`nug_palette8` are for a full-screen game. nugapp.h carries the palette's index macros (PAL8_CUBE, PAL8_BLACK...). **Apps built outside make-mac030.sh (NugMail, NugFTP, Dillo, VisualLua, Packages) link their own nugapp.c: rebuild them whenever it changes**, or they draw 1-bit bytes on an 8-bit lease.
- **Games:** Bricks (rainbow raised bricks on dark blue), Bubbles (lit, shaded balls, an ordered dither between the cube's steps), Facets (cut gems on slate), each picking its color art by nug_colors and keeping the 1-bit art otherwise. DOOM: full screen at 8 bits, its own palette in the hardware (flashes are only the palette), rows doubled to 640 x 400, lifted to the 0.7th power (dark on the CC's screen), menus in their red; the desktop puts its palette back as it takes the screen back.
- **Wallpapers:** a picture's 640 x 480 version also carries "NUGC", its pixels in the palette (Floyd-Steinberg, the cube and grays), read by the color desktop (desk_pic8, tied to the 1-bit desk_pic). mkwallpapers.py's POP makes one picture's reds pop inside an oval (the ladybug's).
- **Dillo:** NugBitmap has an 8-bit plane (pix) when the screen does; fills dithered over the cube by the window's Bayer matrix (solid when within 14 of a palette color: FLTK's grays), lines and letters the nearest color, images dithered; nug_push sends nug_pix8 against a shadow. `NUGFLTK_C8=1` makes NUGFLTK_NODESK's dump a color PPM.
- **FrogSurf:** links blue (nugnx's offscreen picture a byte a pixel on a color screen; its colors' nearest). Its pictures are still FrogFind's 1-bit (fmt=mac1): color needs FrogFind's help.
- **The start:** stage 2 inverts the loading screen's bytes after setting the palette (drawn in the ROM's 0-white colors, ours the other way), so it stays; macfb's nug_boot_status draws at 8 bits too.
- **The EASC's rate, measured** at start (FIFO A filled, the time to half empty): the real CC's DOOM music played fast and broken up, so one that plays 44,100 regardless of its converter gets each sample twice. The kernel says which (`nugsound: it plays N a second`).
- **The front buttons:** via-cuda logs ADB traffic from anything but the keyboard and mouse (`cuda adb:`), and unknown Cuda packets as before (`cuda_input:`) -- to find what the Color Classic's buttons send.
- **The close box**, held, is red on the color desktop.

## The Mac IIfx: its OSS, a RAM screen, page flips, the SCC IOP (2026-12-29)

- **The OSS's levels** (arch/m68k/mac/oss.c), by how long each handler runs and how soon it's needed, not A/UX's order: NuBus cards 1 (the Ethernet card's copies the longest), ADB's IOP 2, SCSI 3, the SCC IOP 4, the screen card's blank 5 (`oss_nubus_fast`, from macfb: its slot alone on the high level, the pointer never behind a packet), the VIA's timer 6. Checked in MAME's IIfx (SCSI DMA, ADB).
- **The RAM screen** (macfb `shadow`, on by itself for a NuBus card on a 68020/030; `macfb.shadow=0` off): the kernel and every program draw in RAM, fbdev's deferred I/O write-protecting each 4 KB page after a flush, so a program's first write to one lists it; each listed page goes to the card by the longwords that differ from a copy of what it has, 256 bytes at a time with interrupts off. The kernel pointer's two boxes go at once, from the blank. NugDesk's own copy (vsh) stands down when `/sys/module/macfb/parameters/shadow` is 1; `shadow_moved` counts the bytes sent. The 030's cache is cleared before each flush (the programs' writes, by their own addresses). Checked in QEMU's q800 (`macfb.shadow=1`): pixel-identical to the card drawn directly.
- **Page flips** (macfb `flip`): the 8•24's JMFB shows its memory from its base register (card + 0x200008, 32-byte steps), so a second screen past the first is shown by one write at the blank. `MACFB_PRESENT` (`_IO('F', 0x95)`, the SDK's `nug_present`): what's waiting put in the page not shown, its stale 4 KB pieces brought up to date, then shown from the next blank (the call doesn't wait; the next one does if the blank hasn't come). nug_page_show and DOOM's color frames call it. At start the kernel checks the register matches the screen's address and the card's memory has room (512 KB cards wrap): else no flips, and why in dmesg. Not testable in MAME (its IIfx hangs in the ROM with the card) or QEMU: the real card's.
- **The SCC IOP** (drivers/tty/serial/nugsccio.c, its firmware mac030/sccio/sccio.s, `mkfw.sh` -> nugsccio_fw.h with cc65's ca65): ttyS0/ttyS1 through the IOP, not bypass. Received bytes by the IOP's own DMA, the SCC's W/REQ asking, into a 2 KB ring a port in two 1 KB halves; sent bytes from a 256-byte ring the 6502 feeds the SCC; the host interrupted at the end of a burst (a quiet millisecond), each 128 bytes, at the send ring's half and empty, and on DCD/CTS changes; SCC registers written by the 6502 from a list in the port's block. The 6502 polls the PIC's flags with I set (no interrupt edge missed). `nugsccio=0` at boot: bypass and pmac_zilog as before. Checked in MAME: the console, a 3,290-byte file looped through the printer port (`-printer loopback`) at 9600, 38400 and 57600, md5s equal, 68 IOP interrupts for the run. 115200 and 230400 clock the SCC from RTxC directly (pmac_zilog's way): MAME doesn't model that (nothing came back, the same for pmac_zilog), so they're the real IIfx's to check. The null modem's socket input never reached the SCC in MAME (a rig problem: the loopback works).
- **cpubench** sweeps the working set (1 KB to 512 KB, a read each 16 bytes; code to 64 KB): where the 32 KB L2 ends the time steps up -- run `cpubench 40` on the IIfx before sizing tables for it.

### The real IIfx, first try (2026-12-30)

- dmesg: the RAM screen and "two screens on the card, flipped at the blank" (the base
  register and the alias test both passed on the real 8•24), nugsccio's two ports.
- cpubench 40 (it was built -m68040 at first: SIGILL on the 68882; now -m68020-40). The
  030's own data cache is 256 bytes, so its "in the cache (2 KB)" row is the L2. The
  "new cache line (4 MB)" row reads pages never written, all the one zero page: an L2 hit.
  Read sweep, a line each 16 B: about 20 cycles to 32 KB, 22 at 40, 23.6 at 48, 45.6 at
  64, 48.6 at 128 (37 at 512). So: the L2 is 32 KB, physically indexed (the scattered
  pages make 40-48 KB mostly hit), and a miss costs about 25 more cycles (0.6 µs) a line.
  Code, straight addqs (a second run; the first rows of a run are slower, warming up):
  2.4 cycles an addq from 3 to 16 KB, 2.6 at 24, 3.1 at 32, 3.4 at 48, 3.6 at 64. Code
  read in order hardly minds missing the L2 (the 030's burst fills); data read here and
  there does: it's tables read at random that pay, not code.
- DOOM broke two ways, both fixed in macfb.c: lines above and below the view (the second
  page's sh_sentv started as zeros while the card held garbage, so Doom's black, color 0,
  was never put there: now read from the card), and a buzz in the music (the flush in the
  kernel ran a whole frame, 80 ms, without yielding, past the sound thread's 45 ms:
  cond_resched each 256 bytes). And the worker no longer writes a flipping program's
  half-drawn frame to the page shown: while a program has presented in the last 2 s it
  flushes to the page not shown (after a pending flip); else it catches the shown page up.

### The real IIfx, second try (2026-12-30)

- DOOM: the lines above and below gone; a black line mid-screen every other frame; the
  buzz still there. Time Guy: bits flickering; after quitting, its last frame stayed up some
  30 s, the pointer "drawing through" it to the desktop beneath.
- Fixes: page 1 now at the card's 512 KB (0x80A00: both pages fit in 1 MB) -- just past page
  0 it crossed 0x80000 in the middle of row 335, the one row bad, on page 1 only (a guess:
  the 8•24's two banks); the pointer not put on the card while a program flips (the RAM
  holds its next frame half drawn); the flipping ended when the program closes /dev/fb, or
  2.2 s after its last flip (sh_end_work): page 0 caught up and shown at once. Before, the
  worker caught the shown page up only when something next drew -- the desktop finished
  drawing within the 2 s, so nothing did till the clock.
- /sys/module/macfb/parameters/flip is writable now: 0, no more flips (an A/B for the buzz).
- MAME's IIfx hangs in the ROM with its 8•24 (mdc824, nb9's default) still: no flip tests here.
