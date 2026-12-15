# Nugget Linux on the Macintosh TV

The user's Macintosh TV: a 32 MHz 68030 (with an MMU, no FPU), 8 MB, Cuda ADB, a 640 × 480 screen, LC-family I/O. It boots from a BlueSCSI. This is full MMU Linux, mainline's Mac support (which knows the machine: `MAC_MODEL_TV`, Gestalt 88), like the NeXT port, not the Plus's nommu build.

## Building

    mactv/make-mactv.sh            # -> mactv/out/HD00_512.hda (BB=1: BusyBox again)

- **BusyBox:** the Plus's applet set (`userland/busybox-nommu-base.config`) plus `mactv/busybox.frag` (glibc, static, `-m68030`, its own init). 1.15 MB.
- **Kernel:** `src/linux/arch/m68k/configs/mactv_defconfig`: 68030 only, FPU emulation, Cuda ADB, `macfb`, the SCC, a gzipped initramfs. No block devices or networking yet.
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

- **MAME's `mactv` doesn't boot** (0.289): with or without a disk, at any memory size, the ROM fails startup test 0x0A (D7 = 0x01020A00) and sits in its serial Test Manager loop. Its ROMs are in `mame/roms` (git-ignored) and a copy of the ROM is in `mactv/rom/`.
- **MAME's `maclc2` at 8 MB is the stand-in:** an 030 with V8, which Linux also supports. `mactv/run-mame.sh` runs the Mac TV. For the LC II, run `mame maclc2 -ramsize 8M -hard file.hd` with `mactv/shot.lua` for screenshots.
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
- The user's archive has ROM EDE66CBD (Color Classic II, LC 550, Performa 275/550/560, Macintosh TV), copied to `mactv/rom/ede66cbd.rom`. In MAME's `mactv` it gives a white screen instead of gray, so it doesn't fix the emulator either. A second `cuda.zip` was identical to MAME's.
