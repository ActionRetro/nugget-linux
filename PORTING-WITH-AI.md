# Porting Nugget Linux to your own vintage computer with an AI assistant

This document is for you and your AI coding assistant. Give the assistant this
file (or point it at this repository and tell it to read this first). It
explains what Nugget Linux is, how the existing ports are built, and a
step-by-step way to bring it up on a machine of your own: another 68K
computer, a PowerPC Mac, or something with a different CPU entirely.

> **Naming your port.** If you share your port with anyone, it can't be
> called "Nugget Linux". Give it a name of its own. You're welcome to
> say it's based on Nugget Linux.

---

## For the AI assistant: read this first

You're helping someone port Nugget Linux to hardware they own. Some ground
rules that have worked well on every port so far:

1. **Ask about the machine before you write code.** Get the exact model, CPU
   and speed, RAM, whether the CPU has an MMU, the screen (resolution,
   depth, and how it's driven), the keyboard and mouse interface, storage
   (floppy, SCSI, IDE, SD card, BlueSCSI or another emulator), serial ports,
   and how the machine boots (its ROM or firmware, and what it expects on a
   disk). Ask whether there's an emulator for it, and whether the owner has
   a serial cable and a terminal.
2. **Find out what mainline Linux already supports.** Many machines have a
   kernel platform already (m68k: Macs, Amiga, Atari, the Sun 3, the HP 300;
   PowerPC: many Power Macs; ARM and x86: nearly everything). Reusing it is
   far less work than writing one. The Mac Plus and the Lisa needed new
   platforms because they have no MMU support in mainline. The NeXT needed
   one because mainline never had it.
3. **Get a console first, and nothing else.** A serial console or a text
   console on the screen, a kernel that boots, and a BusyBox shell. The
   desktop, sound and networking all come later.
4. **Test in an emulator, then on the real machine, and believe the real
   machine.** Emulators get things wrong (see "Lessons" below). Have the
   owner photograph the screen or capture serial output, and read it
   carefully.
5. **Keep notes as you go.** Each port has a `NOTES.md` (`next/NOTES.md`,
   `mac030/NOTES.md`, `lisa/NOTES.md`, `ppc/NOTES.md`) recording what was
   found, what was measured, and why things are the way they are. Start one
   for the new port in its own folder, and write dated sections as you work.
6. **Never commit ROMs, disk images with copyrighted software, or other
   people's files.** The owner supplies ROM dumps for emulators; they stay
   git-ignored.
7. **Pick a new name before the port is shared.** A port that's shared
   with anyone can't be called "Nugget Linux". Help the owner choose a name
   of its own, and use it in the port's boot messages, About boxes, disk
   names and documentation. Saying it's based on Nugget Linux is fine.

---

## What Nugget Linux is

Nugget Linux is mainline Linux, cut down to run on old personal computers,
with a small desktop of its own called **NugDesk**. It started on a 4 MB
Macintosh Plus (a 7.83 MHz 68000 with no MMU, booting from 800K floppies)
and has since been ported to the Lisa, the 68030 and 68040 Macs, a
PowerPC 601 upgrade card, and the NeXTstation Color.

The layers are:

| Layer | What it is | Where |
|---|---|---|
| Booter | Boot blocks and a second-stage loader that the machine's ROM runs. It loads the kernel, tells it about the machine, and jumps to it. | `floppy/` (Plus), `lisa/`, `mac030/boot/`, `next/boot/`, `ppc/boot601/` |
| Kernel | Linux 7.3.5 (from the Mackerel-08 68000 tree), with our platforms and drivers in one patch | `src/linux` (not in git), `patches/linux-7.3.5-macplus.patch` |
| Userland | BusyBox with our patches and config, an `/etc/profile` that starts the desktop on the screen's console, our own commands | `userland/`, each port's `rootfs/` |
| Desktop | NugDesk: one program that draws the menu bar, windows, Finder-like file manager, terminal and control panels straight to the framebuffer | `userland/nugdesk.c` |
| Apps | Programs on the SDK (`nugapp`), which talk to NugDesk for windows, menus and events, or borrow the whole screen for games | `userland/nugapp/`, `sdk/` |

Every port boots straight into NugDesk. Quitting it leaves a shell.

---

## The repository

| Path | What's there |
|---|---|
| `patches/linux-7.3.5-macplus.patch` | Every kernel change, against commit `4fa7985a3` of [crmaykish/mackerel-linux](https://github.com/crmaykish/mackerel-linux) |
| `docker/` | The build image (`Dockerfile`), the 68000 toolchain build (`build-toolchain.sh`), the PowerPC image (`Dockerfile.ppc`) |
| `make-floppy.sh`, `floppy/` | The Mac Plus, SE and Classic: boot blocks, stage 2, disk image writers |
| `lisa/` | The Lisa 2/10 |
| `mac030/` | The 68030 and 68040 Macs (SE/30, IIfx, Macintosh TV, the Color Classic with an LC 575 board) |
| `ppc/` | The PowerPC 601 upgrade card for the LC 575 |
| `next/` | The NeXTstation Color |
| `userland/` | NugDesk, the SDK (`nugapp/`), the C++ toolkit (`nugui/`), commands, BusyBox configs |
| `sdk/` | The guide for app developers, `build.sh`, disk tools, templates |
| `mame/` | MAME test scripts and Lua helpers |
| `desktop/` | Fonts and icons NugDesk uses; the older Nano-X desktop, kept for reference |

Read these before starting a port: this file, `README.md`, `sdk/README.md`,
and the `NOTES.md` of whichever existing port is most like your machine.

---

## The existing ports and their toolchains

All builds run in Docker (on macOS, the kernel tree needs a case-sensitive
volume). One image, `macplus-build`, holds both 68K toolchains.

### Setting up the build image

```sh
docker build -t macplus-build docker
docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
  -v $PWD/docker:/scripts macplus-build /scripts/build-toolchain.sh
# PowerPC, on top of it:
docker build -t macplus-ppc -f docker/Dockerfile.ppc docker
```

Then fetch the kernel tree into `src/linux` at `4fa7985a3` and apply
`patches/linux-7.3.5-macplus.patch` (the README's "Building" section has the
other sources: Microwindows' fonts and hfsutils). For writing HFS disks, make
a virtualenv with `machfs`: `python3 -m venv .venv && .venv/bin/pip install machfs`.

### The ports

| Port | CPU, MMU | Compiler and C library | Kernel | Build | Output | Emulators |
|---|---|---|---|---|---|---|
| **Mac Plus, SE, Classic** | 68000, no MMU, 4 MB | `m68k-macplus-uclinux-uclibc-` (crosstool-ng, built by `docker/build-toolchain.sh`): uClibc-ng, FLAT binaries via elf2flt, `-msep-data` so programs run in place from ROMfs | `CONFIG_MACPLUS` (`arch/m68k/68000/macplus/`), `macplus_defconfig` | `./make-floppy.sh shell\|set\|hd` | 800K floppies, an HD20 image, a SCSI `.hda` | MAME (`macplus`), Snow, Mini vMac |
| **Lisa 2/10** | 68000, its MMU set once to a flat map, 2 MB | The same uClinux toolchain | `CONFIG_LISA` (`arch/m68k/68000/lisa/`), `lisa_defconfig` | `lisa/make-lisa.sh` (after `./make-floppy.sh`, whose BusyBox root it starts from) | 400K DiskCopy images, a 5 MB ProFile image | LisaEm with `patches/lisaem-nugget.patch`; MAME `lisa210` (no ProFile boot) |
| **68030/68040 Macs** | 68030 or 68040, full MMU | Debian's `m68k-linux-gnu-` (gcc, glibc) in `macplus-build`; apps `-m68020-40` | Mainline's Mac support plus our drivers, `mac030_defconfig` | `mac030/make-mac030.sh` | `mac030/out/HD00_512.hda` | MAME (`macse30`, `maciifx`), Snow (SE/30), QEMU `q800` |
| **PowerPC 601 card** | PowerPC 601 | Debian's `powerpc-linux-gnu-` in `macplus-ppc`; `-mcpu=601 -fsigned-char`, static | Our tree for 32-bit PowerPC, from `pmac32_defconfig` | `ppc/make-ppc.sh` | A PowerPC system under `/ppc` on the 68K disk | QEMU `g3beige` (QEMU has no 601) |
| **NeXTstation Color** | 68040, full MMU | Debian's `m68k-linux-gnu-` | Our `CONFIG_NEXT` platform (`arch/m68k/next/`), `nextfb`, `nextkm`; `next_defconfig` | `next/make-next.sh` | `next/out/nugget-next.hda` | Previous, with `patches/previous-nugget.patch` (`next/run-previous.sh`) |

Apps are built per port by a small script that compiles the app together with
`userland/nugapp/nugapp.c`:

- `userland/nugapp/build-app.sh`: the Plus and the Lisa
- `mac030/build-app-030.sh` (`-DSE30`)
- `next/build-app-next.sh` (`-DNEXT`)
- `ppc/build-app-ppc.sh` (`-DSE30 -mcpu=601`)

`sdk/build.sh` wraps these for app developers (`--030` for the 68030 Macs, with C++ and nugui).

### The two kinds of 68K port

- **No MMU (the Plus, the Lisa):** uClinux-style. Programs are FLAT
  binaries, there's no `fork()` (only `vfork()`), and memory is tight: every
  kilobyte counts, so these builds use a slimmed BusyBox and the desktop
  avoids stdio. Use this route only for a CPU that truly has no MMU.
- **MMU (the 68030/68040 Macs, the NeXT):** ordinary Linux with glibc,
  shared libraries and Debian's cross compilers. **This is the model for
  almost every new port**, including non-68K ones.

---

## How a port fits together

### The booter

The existing booters all do the same job:

1. Get loaded by the machine's own ROM or firmware (a Mac's boot blocks on an
   HFS volume, the NeXT ROM's boot program after a disk label, the Lisa's
   ProFile boot block).
2. While the ROM is still usable, ask it about the machine. Each booter
   records its own set:
   - the model
   - memory size
   - the screen's address, depth and row bytes
   - the I/O addresses
   - the MMU and cache state
3. Print what it found on the screen, so a photo shows it.
4. Read the kernel into RAM, out of the ROM's way.
5. Write the m68k `bootinfo` records the kernel reads (`MACH_MAC`, the CPU,
   the memory, the `BI_MAC_*` or `BI_NEXT_*` records).
6. Turn off the MMU, caches and interrupts, copy the kernel into place, and
   jump to it.

`mac030/NOTES.md` ("How it boots") and `next/NOTES.md` ("What we know") are
step-by-step accounts of building one.

**On a machine with a standard bootloader** (U-Boot, GRUB, Open Firmware,
an SBC's boot ROM), use it and skip all of this.

### The kernel

- Start from the closest existing defconfig, or your architecture's own.
- Keep the kernel small and the config minimal:
  - The 68030 kernel must stay under about 3.6 MB to fit below the ROM's
    boot area.
  - On small machines, every driver you leave out is RAM for programs.
- Get these working, in order:
  1. early console
  2. timer and interrupts
  3. serial console
  4. framebuffer
  5. keyboard and mouse (as Linux input devices)
  6. storage
  7. then sound and network

### What NugDesk needs from the machine

This is the contract a new port has to meet:

| NugDesk needs | Usually provided by |
|---|---|
| `/dev/fb0`: a framebuffer, through the fbdev ioctls (`FBIOGET_VSCREENINFO` and friends) and `mmap` | Your machine's fbdev driver (or `simplefb`/`efifb`/DRM's fbdev emulation) |
| Keyboard and mouse | Linux input: `/dev/input/event0` and `/dev/input/mice` on the 68030 Macs; the Plus has its own drivers |
| A terminal for NugTerm | Legacy BSD ptys (`/dev/ptyp0`... and `/dev/ttyp0`...): enable `CONFIG_LEGACY_PTYS` |
| Started at boot | `/etc/profile`: on `tty1`'s first login shell it runs `nugdesk`, once (see `mac030/rootfs/etc/profile`) |
| Optional | `/dev/kcursor` (a kernel-drawn pointer, on the 68030 Macs), `/dev/pcm` and `/dev/sound` (sound), an RTC, `/dev/nvram` |

**How NugDesk draws:**

- NugDesk draws 1 bit per pixel into its own copy of the screen in memory.
- On the Plus that copy is the screen itself.
- Everywhere else, a small per-platform present step puts the changed bytes
  onto the real screen, converted to its format:
  - **The NeXT:** `nx_present()` writes each changed byte as eight 16-bit pixels.
  - **The 68030/68040 Macs:** a color build (`-DCOLOR8`, installed as `nugdesk8`) draws in 8 bits.
- **For a new framebuffer format** (32-bit XRGB on an ARM board, say), the
  easiest start is another present step like `nx_present()`.
- Platform differences are `#if` blocks in `userland/nugdesk.c` and
  `userland/nugapp/nugapp.c`: `MACPLUS`, `SE30`, `NEXT`, `COLOR8`, `SINGLE`,
  and `__powerpc__`. A new port gets its own symbol, and the build script
  for its apps passes it.

**The UX rules every port keeps:**

- Redraw only what changed: nothing may flash or visibly redraw.
- WASD works wherever the arrow keys do, because some Mac keyboards have no
  arrow keys.

---

## Porting to a machine that isn't a 68K

Nugget Linux's own code is mostly portable C. The PowerPC port is the
proof: the same NugDesk and apps, rebuilt with another compiler. To port to
ARM, x86, MIPS, RISC-V, SPARC or anything else:

1. **Use your architecture's kernel support.** Mainline Linux supports far
   more machines than our patch touches. Our patch matters only for the
   machines it adds; on an ARM board you'd start from mainline (or the
   vendor's tree) and our tree's version only if you want our drivers.
2. **Add a cross compiler to the Docker image.** Make a `Dockerfile` like
   `docker/Dockerfile.ppc`: `FROM macplus-build`, then
   `apt-get install gcc-<arch>-linux-gnu g++-<arch>-linux-gnu libc6-dev-<arch>-cross`
   (Debian packages: `aarch64`, `arm-linux-gnueabihf`, `i686`, `x86-64`,
   `mips`, `riscv64`, and more). Write a `build-app-<port>.sh` and a
   `make-<port>.sh` modeled on `ppc/`.
3. **Watch for 68K assumptions.** The likely ones:
   - **Byte order.** 68K and PowerPC are big-endian; ARM, x86 and RISC-V
     run little-endian. Look at code that reads longs out of byte buffers
     (screen rows, file formats, network data), and at how the screen's
     pixels are packed.
   - **`char` signedness.** It's signed on the 68K and unsigned on PowerPC
     and ARM. The PowerPC apps build with `-fsigned-char`; do the same.
   - **Assembly.** Some games and the Game Boy emulator have 68000 assembly
     (`userland/nugapp/*.S`). Several already have C versions the PowerPC
     build uses: `agcopy_c.c`, `gbcview_c.c`, and `gbjit_none.c` (the Game Boy
     emulator with no recompiler). Where there's no C version, write one or
     leave that app out at first.
   - **Fixed sizes.** The Plus screen is 512 x 342; NugDesk has maximum
     sizes (`SW_MAX`, `SH_MAX`) that a big modern screen may exceed.
4. **Bring it up in this order:**
   1. a shell over serial or on the screen
   2. NugDesk drawing to the screen
   3. keyboard and mouse
   4. NugTerm
   5. the apps, one by one

---

## A porting plan to follow

1. **Survey.** Fill in the machine's facts (the list under "read this
   first"). Find documentation, emulator source, NetBSD or OpenBSD's port
   for the machine (often the best hardware reference), and any annotated
   ROM disassembly.
2. **Choose the route.** MMU or not; mainline platform or new one; how
   it will boot.
3. **Hello world from the boot path.** Before Linux, make the smallest
   program the ROM will run: write to serial, paint the screen. The
   NeXT port's `next/stub/hello.S` did exactly this, and it worked the first
   time because the disk label had been worked out from the ROM's code.
4. **A kernel to a shell.** An initramfs with static BusyBox is the
   quickest root.
5. **The screen, then input.** A framebuffer driver and the console on it,
   then the keyboard and mouse as input devices.
6. **Storage and a real root filesystem.** The 68030 Macs use an ext2 root
   on a SCSI disk (a BlueSCSI on the real machines).
7. **NugDesk.** Add the port's `#if`, its present step if needed, and
   `/etc/profile`'s autostart.
8. **Apps, sound, networking**, each on its own.
9. **Measure on the real machine.** Write small benchmarks
   (`userland/cpubench.c`, `userland/fbbench.c`) before optimizing:
   real hardware is rarely what the emulator suggests.

---

## Testing

- **Script the emulator.**
  - **MAME:** Lua (`-autoboot_script`) can type keys, take snapshots, and
    read the kernel's log out of emulated RAM when the machine hangs before
    a console works. The pointer for that is `log_buf`, found in `System.map`.
  - **Previous:** `next/run-previous.sh` takes screenshots at set times and
    captures serial output.
  - **QEMU:** its monitor's `screendump` saves the screen to a file.
- **Script the desktop.** `NUGDESK_SCRIPT=/path/to/script` makes NugDesk
  play a script: `wait`, `open AppName`, `key text\n`, `move x y`, `down`
  and `up`. Combine it with screenshots to check a change without anyone
  at the keyboard.
- **On real hardware**, ask the owner for photos of the screen and the
  output of `dmesg`. Give each new driver a boot option that turns it off.
  Then a broken change costs the owner one edit to the kernel's boot
  options, not a rebuilt disk.

---

## Lessons from the existing ports

- **On a slow CPU, the scheduler's slice must be longer than a timer tick.**
  - The real Mac Plus livelocked: tasks kept being switched with no work
    done.
  - It recurred on the Lisa from a 30 ms per-task slice.
  - Fixed with a 100 ms slice. Emulators running fast never show this.
- **Emulators lie in small ways.** Examples so far:
  - MAME's SE/30 never delivers keys to ADB.
  - MAME's IIfx hangs in its ROM with the 8•24 video card installed.
  - MAME's Z8530 doesn't model some baud clocks.
  - Previous's SCC lost bytes until we patched it.

  Patch the emulator when it matters, and record each quirk in your notes.
- **The ROM is a resource.** Query it in stage 2 for the machine's
  layout instead of hard-coding addresses. Then one disk boots several
  models (the 68030 image covers the SE/30, IIfx, TV and Color Classic).
- **Slow video memory changes everything.** On NuBus cards and old
  framebuffers, write only what changed; drawing in RAM and copying the
  changes can be many times faster than drawing on the card.
- **Memory on small machines:**
  - Static binaries
  - No stdio in programs that must stay small
  - A slimmed BusyBox
  - A RAM-based root on the Lisa is itself RAM, so everything on it costs
    memory twice
- **Write it down.** Every port's `NOTES.md` is the record of why. The next
  person (or assistant) will need it.

---

## Conventions for contributions

- A port you share with anyone needs its own name, not "Nugget Linux"
  (saying it's based on Nugget Linux is fine).
- C for the kernel and the 68000 machines; C++ is allowed for apps on the
  MMU machines (on `nugui`).
- American spelling in code, comments and documentation.
- Kernel changes go into `patches/linux-7.3.5-macplus.patch`, regenerated
  from `src/linux` with `git diff 4fa7985a3`.
- GPL-2.0 for our own code (see `LICENSE`); third-party code keeps its own
  license.
- Never commit ROMs, copyrighted disk images or game data (WADs, bought art),
  or fetched third-party sources: they are git-ignored.
- Each port gets a folder, a `make-<port>.sh`, a `build-app-<port>.sh`, and a
  `NOTES.md`.
