# Nugget Linux

[![Nugget Linux on a Mac Plus (video)](https://img.youtube.com/vi/66Vu42qfWV4/maxresdefault.jpg)](https://youtu.be/66Vu42qfWV4)

Mainline Linux on a stock Macintosh Plus: a 68000 at 7.83 MHz with no MMU,
4 MB of RAM, booting from 800K floppies. It has a shell, networking and a
small desktop with a mashup of Mac, Lisa and NeXT styling.

The original Macintosh Classic is also supported in MAME's `macclasc`
machine with 4 MB of RAM. It uses ADB input and supports 800K GCR and
1.44 MB MFM floppies. Both desktop builds include serial SLIP and the
Asante EN/SC SCSI Ethernet driver.

![Nugget Linux](nugget-penguin.png)

## What you need

- A Macintosh Plus with 4 MB of RAM. The boot disk checks for this and stops
  with a message if there's less.
- An 800K floppy drive. A second (external) drive makes installing easier;
  a Floppy Emu works as either drive.
- For networking (optional), either:
  - an Asante EN/SC SCSI Ethernet adapter, or
  - SLIP over a serial cable on the printer port.

## The disks

There are two ways to run it:

| Disks | What you get |
|---|---|
| `linux-plus.dsk` | One 800K floppy: boot the Mac into a BusyBox shell from a single disk. No networking. |
| `linux-plus-set.dsk` + `linux-plus-set-2.dsk` | Two 800K floppies: full desktop with networking. Boot disk 1; it asks for disk 2. |

The Macintosh Plus desktop needs two 800K disks. The Classic desktop fits
on one 1.44 MB disk.

Write the images to 800K floppies, or load them in a Floppy Emu, and boot
the Plus from disk 1. Once it's running, `nuggetinstall` at the shell, or the
NuggetInstall app on the desktop, copies the disks onto blank floppies.

At the shell, type `desktop` to start the desktop.
For Ethernet, `eth-up 192.168.1.250` (your own address) or the Network
control panel on the desktop.

## The desktop

The Nugget Advanced Desktop System (NADS) is a custom ultra-light desktop environment built on Nano-X (Microwindows)
with a window manager and file manager written for the Plus. It has:

- a Finder-like file manager that reads and writes Mac (HFS) floppies, a
  menu bar, and a RAM disk
- Terminal, NugEdit (a text editor), Calculator, Eyes, NugMon (a system
  monitor), Doubles, Floppy Saver, NuggetInstall, and the Network, Settings
  and Wallpaper control panels
- the Plus ROM's own Chicago font and cursors

Settings saved from the desktop go in a `NugPrefs` folder on a Mac floppy
and come back when that disk is inserted.

The released two-disk set also includes FrogSurf, a web browser that uses
FrogFind. FrogSurf's source isn't in this repository; a build from this
source has Landmine in its place.

See [desktop/README.md](desktop/README.md) for how the desktop works.

## Building

The build runs in Docker. On macOS the Linux kernel tree needs a
case-sensitive volume.

1. Build the image and the toolchain (crosstool-ng, m68k uClinux with
   uClibc-ng and elf2flt):
   ```sh
   docker build -t macplus-build docker
   docker run --rm --user root -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
     macplus-build chown build:build /home/build/x-tools /home/build/work
   docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
     -v "$PWD/docker:/scripts" macplus-build flock /home/build/work/.build.lock /scripts/build-toolchain.sh
   ```
2. Get the third-party sources into the places the build expects, and apply
   our patches:
   - `src/linux`: [crmaykish/mackerel-linux](https://github.com/crmaykish/mackerel-linux)
     at commit `4fa7985a3` (Linux 7.3.5), plus
     `patches/linux-7.3.5-macplus.patch`
   - `desktop/microwindows`: [ghaerr/microwindows](https://github.com/ghaerr/microwindows)
     at `3b20527`, plus `desktop/microwindows.patch`
   - `hfs/hfsutils-3.2.6`: hfsutils 3.2.6 (see [hfs/README.md](hfs/README.md)),
     plus `hfs/hfsutils.patch`
   - BusyBox is downloaded by the build.
3. A Python with machfs, for writing HFS:
   `python3 -m venv .venv && .venv/bin/pip install machfs`
4. Build:
   ```sh
   ./make-floppy.sh plus        # floppy/linux-plus.dsk
   ./make-floppy.sh plus set    # floppy/linux-plus-set.dsk and -set-2.dsk
   ```
   `./make-floppy.sh mame [set]` builds the same disks for the MAME emulator,
   whose serial clock differs. These images use the `linux-plus-scc11`
   prefix so both Plus builds can coexist. The `mame/` directory has the test scripts.

   To build with a fresh work volume and the installed toolchain, initialize
   a new volume's ownership with the `chown` command above and set
   `NUGGET_WORK_VOLUME` to its name for the build.

## Macintosh Classic in MAME

MAME 0.289 requires the Classic's 512 KB ROM (SHA-1
`ccd10904ddc0fb6a1d216b2e9effd5ec6cf5a83d`) and the ADB modem ROM
`342s0440-b.bin`. Use `mame -listroms macclasc` to see the filenames for
your MAME release. Put the Classic ROM under `mame/roms/macclasc/` and
`adbmodem.zip` directly under `mame/roms/`. Verify them with
`mame -rompath mame/roms -verifyroms macclasc`.

```sh
./make-floppy.sh classic-mame
mame macclasc -rompath mame/roms -ramsize 4M -flop1 floppy/linux-classic.dsk
```

The Classic build emits both densities as raw `.dsk` and Disk Copy 4.2
`.image` files. The shell build emits `linux-classic.dsk` (800K) and
`linux-classic-hd.dsk` (1.44 MB). Use the raw `.dsk` files in MAME.
The console uses the emulated ADB keyboard. Command sends Control and Option
sends Alt.

Build the desktop with `./make-floppy.sh classic-mame set` and boot
`floppy/linux-classic-set-hd.dsk` for the full desktop on one disk.
For 800K media, boot `linux-classic-set.dsk` and insert
`linux-classic-set-2.dsk` in the same drive when prompted. Type
`desktop` at the shell with either build.

For writable 800K copies in MAME, use an MFI (`.mfi`) target, a flux image
format. In MAME 0.289, a raw 800K target can lose sectors when the emulator
exports the track data on eject, even after a byte-for-byte check in the
guest. [MAME raw GCR writer](https://github.com/mamedev/mame/blob/mame0289/src/lib/formats/ap_dsk35.cpp#L365)

The headless smoke test checks the Classic kernel banner and runs a shell
command through the emulated ADB keyboard. It can also inject the raw
kernel and ROMfs for debugging.

```sh
mame/classic-test.sh
mame/classic-test.sh direct
mame/classic-test.sh floppy floppy/linux-classic-set-hd.dsk 440
MACPLUS_DISK2="$PWD/floppy/linux-classic-set-2.dsk" \
  mame/classic-test.sh floppy floppy/linux-classic-set.dsk 420
mame/classic-floppy-test.sh hd
mame/classic-floppy-test.sh gcr
```

### Asante EN/SC in MAME

Build `./make-floppy.sh mame set` for the Plus and
`./make-floppy.sh classic-mame set` for the Classic. For the Plus test,
install the Plus system ROMs under `mame/roms/macplus/` and place
`mackbd_m0110a.zip`, containing keyboard ROM `341-0332-a.bin`, directly
under `mame/roms/`. Use `mame -listroms macplus` to check the ROM
filenames for your MAME release.

```sh
bash mame/ensc-test.sh macplus
bash mame/ensc-test.sh macclasc
```

Stock MAME has no EN/SC device. These tests model the SCSI controller and
adapter at their memory-mapped interface so the real guest driver can
probe the adapter, configure `eth0`, resolve ARP and exchange ICMP packets
with a peer inside the emulator. Serial SLIP remains available for host
networking in stock MAME.

Physical Classic timing, floppy interchange, CRT brightness and EN/SC
still need hardware validation.

## Where things are

| Directory | What's in it |
|---|---|
| `patches/` | The kernel changes: the Mac Plus platform, the floppy (IWM), serial, SCSI Ethernet, keyboard, mouse and framebuffer drivers |
| `floppy/` | The boot blocks, the second-stage loader, and the disk image writer |
| `userland/` | The BusyBox configuration and patches, and our own commands (`nuggetinstall`, `eth-up`, `fetch` ...) |
| `desktop/` | The desktop: our apps and our changes to Microwindows |
| `hfs/` | Mac disk support (libhfs) and Floppy Saver |
| `docker/` | The build image and toolchain |
| `mame/` | Emulator tests and profiling scripts |
| `asante/` | Notes from working out the Asante EN/SC's protocol |
| `slip/` | A SLIP gateway for testing networking |

## Credits

- The 68000 port this started from is Colin Maykish's
  [Mackerel-08](https://github.com/crmaykish/mackerel-linux).
- Linux, BusyBox, uClibc-ng, Microwindows (Nano-X) and hfsutils are the work of
  their authors, under their own licenses.

## Notes

Developed using Claude.

## License

Our own code is under the GNU General Public License, version 2: see
[LICENSE](LICENSE). The kernel and BusyBox changes are GPL-2.0 as those
projects are. Third-party code keeps its own license.
