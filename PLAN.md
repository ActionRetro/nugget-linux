# Mainline Linux on a Mac Plus (68000, 4 MB, no MMU)

## Reference: Mackerel-08 (Colin Maykish)
- Mainline Linux 7.1+ on a 68008 @ 14 MHz with 3.5 MB RAM; boots to a BusyBox shell
  "with a few hundred KB of RAM to spare".
  https://hackaday.io/project/183861-mackerel-68k-linux-sbcs
- Tree: https://github.com/crmaykish/mackerel-linux (branch `mackerel`, cloned to
  ./mackerel-linux). Now based on Linux 7.3.5. Board support for a 68000 nommu
  machine is about 400 lines (arch/m68k/68000/mackerel/{config,ints}.c, asm/mackerel.h,
  Kconfig.machine entry, 68000/Makefile change) plus a serial driver.
- Toolchain: crosstool-ng `m68k-*-uclinux-uclibc` (uClibc-ng + elf2flt), BusyBox 1.36.1
  as a bFLT binary. Kernel cflag `-m68000 -fno-store-merging` (GCC otherwise merges
  stores into misaligned wider ones, which fault on a 68000).
- Mackerel-08 defconfig: CONFIG_RAMBASE=0, RAMSIZE=0x380000, VECTORBASE=0, no BLOCK,
  BINFMT_FLAT, SLUB_TINY, BASE_SMALL, no VT/INPUT/SYSFS/SYSCTL, rootfs = ROMfs on MTD.
- Key difference: Mackerel-08 keeps its ROMfs in flash and runs programs in place, so
  program code costs no RAM. The Plus has no flash; everything lives in the 4 MB.

## Mac Plus facts we build against
- RAM 0x000000-0x3FFFFF; ROM 0x400000; 5380 SCSI 0x580000; SCC read 0x9FFFF8,
  write 0xBFFFF9; IWM 0xDFE1FF; VIA 0xEFE1FE (registers 0x200 apart).
- Autovectored interrupts: level 1 = VIA (VBL 60.15 Hz, 1-second, keyboard, timers),
  level 2 = SCC, level 4 = programmer's switch.
- Screen buffer: 512x342x1, 21,888 bytes at RAM top - 0x5900 (0x3FA700 on 4 MB);
  sound buffer at RAM top - 0x300.
- VIA timer clock 783.36 kHz.

## Phases
0. Environment: Docker (aarch64 Debian, case-sensitive volume) for crosstool-ng
   uclinux-uclibc + elf2flt and kernel builds; MAME 0.289 (brew) `macplus` driver for
   bring-up; Retro68 (Docker image) for the Mac-side loader.
1. Kernel platform `CONFIG_MACPLUS` on Linux 7.3.x, modeled on Mackerel-08:
   - head/setup: RAMBASE 0, RAMSIZE 0x3F0000 (leave screen + sound buffers alone)
   - timer: VIA VBL (60 Hz) or VIA T1 at 100 Hz -> legacy_timer_tick
   - interrupts: level 1 dispatch on VIA IFR, level 2 SCC
   - early console: polled SCC channel A (modem port), plus a tiny
     "print to the screen buffer" debug console for no-serial bring-up
2. Loader "PlusBoot" (Mac OS app): reads kernel image + ROMfs from its folder,
   disables interrupts, copies a trampoline to high RAM, moves the kernel to its
   link address, jumps. ROMfs appended at __bss_start (the uclinux MTD path in
   68000 head.S) so programs run in place from RAM, not copied per process.
3. Userland: BusyBox (bFLT, uClibc-ng) with a minimal applet set; nolibc test binaries.
4. Bring-up in MAME with the SCC on a socket/terminal, then real hardware via a
   Mini-DIN-8 to USB serial cable.
5. Stretch: 1-bit framebuffer console + Plus keyboard driver (no serial needed);
   then the 5380 SCSI driver for a persistent root on BlueSCSI.

## Memory budget (estimate, to verify after the first build)
4 MB - ~32 KB (screen/sound) - kernel (~0.7-1 MB) - ROMfs (~0.3-0.5 MB)
= roughly 2.3-2.8 MB for page cache, kernel heap and programs.
