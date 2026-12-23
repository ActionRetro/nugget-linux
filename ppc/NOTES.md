# Nugget Linux on the PowerPC 601 (the Color Classic's upgrade card)

Goal: one Nugget disk that runs on either processor of the Color Classic
Mystic (LC 575 board): the 68040 as now, or the 601 of Apple's 66 MHz
Macintosh Processor Upgrade Card when the control panel has it on. The same
boot blocks, the same home directories and settings, the right kernel and
programs for whichever CPU is running.

## The card

- Apple's **Macintosh Processor Upgrade Card** (codename STP, built by
  DayStar) for the LC 475/575 and Quadra 605/630 class: a PowerPC 601 at
  twice the bus (66 MHz on the 575's 33), 256 KB L2, its own 4 MB Power Mac
  ROM. It goes in the 68040's socket, the 68040 moved onto the card; one or
  the other runs, chosen at restart (not the Quadras' PDS "Power Macintosh
  Upgrade Card", which has 1 MB L2).
- Gestalt: `gestaltPowerMacLC575 = 105` ("Mac LC 575 & PPC Processor
  Upgrade Card"), Apple's Universal Interfaces Gestalt.h.
- The 601 sits on the 575's own 040 bus through DayStar's bridge, so RAM,
  the VIAs, Cuda, the 53C96 (ESP), DAFB, the EASC and the Comm Slot should
  be at **the 575's own addresses**, the ones mac030/ already drives. They
  are not the 6100's PDM/AMIC/HMC map. (Inferred: no developer note or
  memory map was found. To be checked on the card.)
- Unknown: whether its ROM is the 6100/7100/8100's (9FEB69B3); the bridge;
  how interrupts reach the 601.

## Which CPU starts

The 601 starts at power-on; the card's ROM reads PRAM byte $B0 and by its
bit 0 hands over to the 68040 (`_nkSwitchTo040`, the nanokernel's
mmuSwitchTo040, 28) or keeps the 601 (Apple's ROM source, OS/StartMgr/
USTStartUp.a, <SM38> 11/17/93 "forSTP601 read pram B0 to determine if
040 should boot"; elliotnunn/mac-rom). Apple's Service Source for the
card: switch, then Shut Down, not Restart; a PRAM reset turns the card
off. Which value means which on the shipping ROM isn't known (the source
says bit 0 set = the 68040, but a reset's zeros turn the card off), so
`cpuswitch ppc` (mac030/rootfs/usr/bin) keeps the 68040's own value in
/etc/cpuswitch.040 and flips bit 0; stage 2, on the 601, flips it back
(ppc_card: _ReadXPRam/_WriteXPRam), one PowerPC start per switch. The
"PowerPC Card Enabler (7.1.2)" disk (gbly, MACS) is Mac OS's support for
running on the card, not the switch.

Checked on the real CC (2026-12-22): `cpuswitch ppc` from the 68040,
power off, power on: the PowerPC's own startup chime. Flipping bit 0
from the 68040's value starts the 601 ($B0 was 01 there; 00 the
68040's). The card's Gestalt: mach $69, cput $101, 'ram ' 36 MB,
ROM version $77D (the PDM nanokernel), CPUFlag 2. The first try
stopped at the reset: the key only returns to the 68k code with PR and
EE cleared (kcResetSystem; d3 or'd in); EMILE then runs the image with
the emulator's $FE03 (sp pushed first). enter_ppc does that now.

The card test on the real card (2026-12-22), through the door:
- PVR 00010002 (601 v2.x), MSR 00001070 (supervisor, ME, IR/DR on),
  HID0 808100A0, HID1 0, SDR1 023C0003 (the nanokernel's hash table at
  0x023C0000, 256 KB), DEC and the RTC (SPR 4/5) running.
- SPRG0-3 023BE000 023BE000 403117E0 023BE420 (the nanokernel's data).
- IBAT0 40800043/4000015F: the ROM, EA 40800000 -> PA 40000000, 4 MB;
  IBAT1 68000003/40300147: EA 68000000 (the emulator) -> PA 40300000,
  1 MB; BAT2-3 free. SRn = n << 20.
- RAM, the screen (F9001000) and low memory mapped one to one by the page
  table: logical = physical.
- Our vectors at physical 0 took (MSR -> 00001030), a cache-inhibited BAT
  at D0000000 read: 0=40810000, FFC00000 and 40800000 the card ROM
  (6D9F19B9: the 575's ROM is hidden), FFF00100=48002F00 (the reset
  vector, a branch), F9000000 the screen, 5FFFFFFC A55A222E, the VIA
  50F01C00=A6, 50F14800=BB, 50F00000=FF -- no machine checks.
So a kernel can be loaded and entered from stage 2 by the same door.

## Taking over from the nanokernel

On a PPC Mac the boot blocks are 68k code run by the ROM's emulator, in
user (problem) state. Mixed Mode ($AAFE routine descriptors) runs native
code, but in user state too. The way in is the nanokernel's back door:

- a0 = 'Gary' (0x47617279), a1 = 0x05051956, d0 = the MSR bits to clear
  (0xC000: EE and PR), then the 68k `RESET` instruction. The nanokernel's
  handler for it (`KCallResetSystem`, github.com/elliotnunn/NanoKernel,
  SoftInts.s) returns to the context with that MSR: native, supervisor,
  interrupts off, with the nanokernel's MMU mappings still on.
- EMILE (github.com/vivier/EMILE, a 68k boot-block loader like ours) does
  it: second/switch_to_PPC.S (`_EnterPPC`: a register image on a 1 KB-
  aligned stack, the PC at +0xFC, GPRs +0x100, FPRs +0x200, then `reset`),
  second/bootx.c (BootX's boot_infos), second/bootstrapPPC.S (rfi to
  itself with IR/DR off, the TLB, BATs and segments cleared, the kernel
  copied into place).

So stage 2 (mac030/boot) gets one more branch: on a PowerPC (Gestalt
'sysa' = 2), load the PPC kernel and its boot info and `_EnterPPC`.

## The kernel

- Mainline dropped the 601 in v5.10 (Christophe Leroy's 2020 series:
  8b14e1dff067 "Remove support for PowerPC 601", f0ed73f3fa2c, a4c5a3554229
  __USE_RTC, 6601ec1c2ba9 get_tb_or_rtc, e42a64002a50, d2a5cd83ee98,
  ca1d3443b4dd, 2e38ea486615; 2019 prep 12c3f1fd87bf CPU_FTR_601,
  88fb309409ab CPU_FTR_USE_RTC, 39097b9c6d76, f7a0bf7d904e). To put back
  in 7.3.5's book3s32 code:
  - the 601's BATs (unified, IBATs only, 8 MB each, another format):
    head_32.S, mm/book3s32/mmu.c, btext;
  - the RTC (RTCU/RTCL) for the timebase: time, get_cycles, the vDSO,
    udelay; mftb trapped and emulated for programs;
  - no MSR[RI]; the 601's machine check; its cache block size.
- Never in mainline: the NuBus-era Power Macs. nubus-pmac (2.4, github.com/
  speakers-k64/linux-2.4.27-pmac-nubus: arch/ppc/platforms/nbpmac_*.c,
  arch/ppc/appleboot) is for the 6100 family's PDM hardware, never the
  upgrade cards. Ours is a new platform, arch/powerpc/platforms/nugget:
  the 575's devices behind the 601, its drivers taken from arch/m68k/mac
  where they're bus-neutral (via-cuda, mac_esp, macfb/DAFB, the SONIC of
  the Comm Slot card, the EASC, our ADB/keyboard).

## Programs

- Debian's powerpc-linux-gnu (gcc 14, glibc 2.41: docker/Dockerfile.ppc,
  image macplus-ppc), -mcpu=601. Its glibc has none of what the 601 lacks
  but AltiVec code chosen at run time (never on a 601); libstdc++ has
  lwsync (sync with L=1), to check on the 601 or emulate.
- Everything ours rebuilt: NugDesk, the SDK, nugui and the apps. The 68k
  assembly needs C (or PPC) versions: ClassiCube's nug_span8/nug_tri8, GB
  Emu's 68000 recompiler (gbjit: its interpreter instead, or a PPC JIT),
  DOOM's, libm040 (not needed: the 601's FPU has it all).

## Switching CPU

- One disk: the boot volume holds both kernels; stage 2 picks by CPU.
- The root: the shared files once (settings, /root, /home, documents,
  /usr/share), the programs per CPU. To work out: a second root partition
  for the PPC with /root and /home shared by mount, or one ext2 with
  /usr/lib/ppc and the like bound in place at boot by rcS.
- Packages (nugpkg) for each CPU.

## Testing

- QEMU has no 601 (and nothing like the 575 with a 601): its g3beige for
  the PPC kernel and programs in general (ppc/run-g3.sh).
- MAME's pmac6100 (a 601, MACHINE_NOT_WORKING, 0.289 here) needs the 6100
  ROM (9FEB69B3), not here. If the card's ROM is that one, a dump of the
  user's own card would run it. Best of all would be a card added to MAME's
  LC 575 (it has the 601 core): the 040 halted, the 601 on its bus, the
  card's own ROM.
- On the card: first a stage 2 that does the back door and writes to the
  screen from PPC code (the PVR, the MSR, the ROM's header), which tells us
  the takeover works and what the 601 sees.

## Steps

1. [x] The cross compilers (macplus-ppc); [x] BusyBox (-mcpu=601, static:
   only glibc's lwsync, which Linux emulates where it traps) and our 7.3.5
   kernel (pmac32_defconfig, no 8250, devtmpfs) to a shell in QEMU
   g3beige (make-ppc.sh, run-g3.sh), 2026-12-22.
2. [x] Stage 2's PPC branch, the card test (2026-12-22): stage 2 (mac030/
   boot/stage2.c's ppc_card) sees 'sysa' 2 before any MMU work, shows the
   68k side's Gestalt (mach proc cput pclk bclk ram rom romv), the ROM,
   MemTop, the screen; copies ppc/cardtest to CT_ADDR (0x400000, ct.h) and
   goes in by start.S's enter_ppc. Natively it shows PVR, MSR, HID0/1,
   SDR1, DEC, the RTC, SPRGs, the BATs and SRs; logical to physical (BATs,
   then the hashed table read with DR off) for the code, the screen, low
   memory, the ROM, MemTop; then puts its own vectors at physical 0 (IP
   off, ME on: stubs to r30, the vector in r31) and reads physical
   addresses through a free BAT, cache inhibited: a machine check shown
   MC, the bus hang seen by what's on the screen last. Checked: the 68k
   half on MAME's LC 575 (CT_FORCE, the door shut on a 68040: "stayed
   shut"), the native half on QEMU's G3 (cardtest/qemu/run.sh: a fake ROM
   with BAT and page table, a DSI caught with FAULT=1). On the 040 the
   disk boots as before. To do: a photo from the real card.
3. [~] The 601 back in our kernel (2026-12-22), from 5.10's removal
   commits (8b14e1dff067, f0ed73f3fa2c, a4c5a3554229): CONFIG_PPC_BOOK3S_601
   (a 601-only kernel): its cpu_specs entry; LOAD_BAT, clear_bats,
   initial_bats (3 x 8 MB), setup_disp_bat on IBATs only; mmu.c's setbat
   in the 601's format, 8 MB blocks, no separate IBATs, no NX/RO BATs, a
   16 MB first memblock limit; get_tb/mftb from the RTC (asm/vdso/
   timebase.h: ns, the "time base" at 1 GHz, the vDSO too); no MSR[RI]
   check in fast_exception_return. The platform, arch/powerpc/platforms/
   nugget ("nugget,stp601"): btext from the tree's display in probe,
   the 601's decrementer at 1 GHz, no interrupt controller yet. Config:
   allnoconfig + ppc/nugget.config (COMPAT_32BIT_TIME: BusyBox's glibc
   sleeps with the 32-bit nanosleep). make-ppc.sh -> out/vmlinux-nug601.bin
   (and nugg3, the same for QEMU). The boot: stage 2's ppc_boot reads it
   (mkdisk.py --ppc, header S2_PKOFF/S2_PKSIZE) to PB_KADDR, ppc/boot601
   (pb.h) turns the VIAs' and DAFB's interrupts off, makes the device tree
   at PB_FDT and enters it, MMU off, r3 the tree. Checked: the G3 build to
   the shell in QEMU's g3beige by the same boot601 (boot601/qemu/run.sh:
   fbcon on offb at 8 bits, the clock and sleep right); the 68040 boot as
   before in MAME's LC 575. To do: the card.
4. [ ] The nugget platform: memory, the VIAs and Cuda, the console on
   DAFB, then SCSI for the root.
5. [ ] The programs, and the shared root.

## The card's interrupt (from its ROM, 2026-12-23)

The 68040 bus's interrupt reaches the 601 latched by the card; nothing on
the board clears it. The nanokernel's external interrupt (ROM offset
0x310980, `ppc/stp601.rom`: our own card's ROM, copied by stage 2 with
`ROMDUMP=1 make-mac030.sh`, taken out by `ppc/romdump.py`, never
committed) does:

- `stw 0` to **0x5300001C**, then reads it back: the acknowledge (until
  then the 601's INT stays up: Linux saw interrupts with every VIA and SCC
  source off and nothing pending);
- reads **0x53000024**: its low three bits, inverted, are the IPL (0:
  spurious);
- hands the level to the 68k emulator (a halfword at a pointer in KDP+1660).

The nanokernel reaches 0x5xxxxxxx through SR5 = 0x87F00005 (T=1, BUID
0x7F: the 601's memory-forced I/O, uncached); a BAT or an ioremap works as
well. Other card registers seen: 0x53000007 bit 3, 0x5300000F, 0x53000017
bits 2-3 (the CPU switch's reset path, ROM 0x313E94).

Also learned on the card: the back door doesn't open on every boot (the
same image: one boot stuck at "Into the 601", the next fine) -- start.S's
$FE03 now gives up and stage 2 tries three times; the nanokernel fills its
hash table only on faults, so once boot601's vectors are in, RAM the 68k
never touched has no mapping (boot601 goes to real mode); the kernel is read
above the ROM's stack (between the system heap and stage 2 the back door
never opened -- or that was the flaky door: unproven).

## First shell on the 601 (2026-12-23)

The real card, Linux 7.3.5 (nug601) booted by stage 2 + boot601: offb's
console, /init, the shell. cpuinfo: 601, 66 MHz, pvr 0001 0002; MemTotal
29808 kB (the kernel took 32 MB of the 36 the card ROM reports); "sleep 2"
2.86 s by its own clock (the 601's DEC/RTC setup to check).

Open:
- one boot of the same kernel died at offb's ioremap -- vmap_pte_range
  found a PTE already there (BUG) -- the next didn't: something writing RAM
  behind Linux's back? (the Farallon card's SONIC bus-mastering, if the ROM
  left it running: unproven). mm/vmalloc.c prints the PTE and halts
  instead (Nugget-only, temporary).
- 36 MB of 132 seen; 32 of those used.
- no interrupt controller: the card's ack/IPL (above) is in get_irq, the
  sources aren't handled. Next: the VIA1 + Cuda (ADB keyboard) through
  the card's IPL 1, then SCSI (the 53C96) for a root.

## The keyboard and the colors (2026-12-23)

Typing works at the shell on the real card. The Cuda on VIA1, found by
boot601's `via-cuda` node (interrupt level 1 through the card's `pic`).
via-cuda's find_via_cuda is called from setup.c's arch initcall. adb.c and
adbhid.c each check machine_is(); both now let `nugget` through, and
adbhid's check was why no input device appeared at first.

The colors: a palette set through the ROM's driver in stage 2 doesn't last
the card's start (it came out tan on gray, then blue). boot601's quiet_575
writes nugpal8.h's 256 colors straight into DAFB's Antelope DAC instead:
F9800200 the index, then red, green and blue in turn to F9800210 (MAME's
dafb.cpp). The console is now white on black. boot601 includes nugpal8.h
from /userland (mounted by make-mac030.sh and qemu/run.sh).

## SCSI (2026-12-23)

The 601 reads the BlueSCSI: sda's partitions found, the ext2 root (sda4)
mounted read-only at /mnt by init-nugget, on the real card.
drivers/scsi/nugget_esp.c is mac_esp.c's chip by PIO only: its registers
at 0x50F10000, 16 bytes apart, cfreq 16.5 MHz. Its interrupt is VIA2's CB2,
negative edge (PCR 0x22); VIA2 is at 0x50F02000 on interrupt level 2,
mapped by setup.c's nugget_esp, which registers the platform device. The
chip says ESP236.

One fix in esp_scsi.c's core: with ESP_FLAG_NO_DMA_MAP, sg_dma_len() is a
field of its own on PowerPC (NEED_SG_DMA_LENGTH) and was never set, which
gave "DMA length is zero!". It is now set to s->length. That is a no-op on
the 68K, where the two are the same.
