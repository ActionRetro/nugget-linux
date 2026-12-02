# Nugget Installer: Nugget Linux on a Mac OS hard disk

Nugget Installer is a Mac OS application (System 6 and later, 68000 and up)
that installs Nugget Linux next to Mac OS on a hard disk: holding down **L**
at startup then starts Linux instead of Mac OS. It reads the ordinary Nugget
Linux floppies; they don't change. Linux is still loaded into RAM as from
the floppies: the root file system is the ROMfs on disk 2.

## Using it

Start up the Mac from its Mac OS hard disk and run Nugget Installer (from its
floppy, or copied to the hard disk). It shows the disk it would install on:
the startup disk first, and **Switch Disk** (or Tab) steps through the other
Mac OS hard disks that can start up the Mac (HFS, not locked, with a System
Folder), saying whether Nugget Linux is on each.

- **Install** asks for the Nugget Linux floppies, in any order and in any
  drive. Run from a floppy, it ejects its own first, as Apple's Installer
  does, and it never needs it back. It copies what it needs into the
  System Folder, checks that disk 2 goes with disk 1, and ejects each floppy
  when done with it. On a disk that has Nugget Linux already, the button is
  **Update**: it copies Linux again from the floppies, keeping the backup of
  the original boot blocks.
- **Remove** (Command-R) puts the disk's boot blocks back as they were and
  deletes the files.

## How it works

The Mac ROM boots a disk the same way on the Plus, SE, Classic and LC (from
their disassemblies): it reads the volume's boot blocks, calls their code if
bbVersion's high byte is `$44`, mounts the volume, opens the System file
named in the boot blocks *in memory* (offset 10) with `_InitResources`,
then runs that file's data fork past its first 512 bytes (read into a
`_NewPtr` block, `jsr`). System 7's boot block code does the same open from
the same name. So the installer puts on the disk:

- **"NuggetLoader"** in the System Folder: a data fork with our loader after
  512 bytes, `loader/sysentry.S` (4 MB check, stage 2 copied to `0x3C0000`)
  then `loader/stage2.c` (the floppy loader's stage 2, reading files with the
  ROM's File Manager instead of the floppy with `.Sony`); and a resource fork
  with the disk's original boot blocks (`NBBK` 128), for Remove.
- **"Linux"** and **"Linux 2"** next to it: disk 1's "Linux" file less the
  floppy loader's 16 KB stage 2, and disk 2's "Linux 2" as it is.
  NuggetLoader's stage 2 header gets disk 1's disk 2 length and build ID,
  which it checks "Linux 2" against.
- **`loader/chooser.S`** (56 bytes) in the boot blocks, keeping Apple's
  header and code: at the free end after System 7's code, or at `0x8A` over
  System 6's code (which never runs: its bbVersion is `$00xx`); the `bra` at
  offset 2 points to it and bbVersion's high byte becomes `$44`. With L held
  (`KeyMap`), it writes "NuggetLoader" over the System name in the boot
  blocks in memory and returns: the ROM opens our file as the System and
  runs its data fork, which starts Linux. Otherwise it jumps to the boot
  blocks' own code (System 7) or returns (System 6), and Mac OS starts as
  usual. The name on disk stays "System": if the chooser is lost (the Mac OS
  Installer rewrites boot blocks), Mac OS still starts.

The installer carries the loader and the chooser as resources (`NLDR` 128,
`NCHO` 128) and the Nugget penguin from `floppy/icon.h` as its icon.

## Building

After the floppies (`./make-floppy.sh plus set`, whose toolchain and kernel
build tree the loader needs), with [Retro68](https://github.com/autc04/Retro68)
built:

```sh
RETRO68=path/to/Retro68-build/toolchain installer/build.sh
```

The loader is built in the `macplus-build` container, as the floppies are
(or natively, with a native build). It writes
`installer/build/NuggetInstaller.bin` (MacBinary) and the floppy "Nugget
Installer" with it, `NuggetInstaller.dsk` and `.image` (DiskCopy 4.2; the
README's `.venv`, with machfs, writes them).

For hard disk images (emulators, BlueSCSI), `install-hd.py` does the same
from floppy images, on any host:

```sh
installer/install-hd.py --loader installer/build/loader.bin --chooser installer/build/chooser.bin \
  --disk1 floppy/linux-plus-set.dsk --disk2 floppy/linux-plus-set-2.dsk --image DISK.img
```

It rewrites the whole volume with machfs: fine for an image, not for a disk
whose contents matter.

## Tested

In the Snow emulator (Plus ROM): run from its floppy in the Finder of a
System 6.0.8 disk with one floppy drive, and as a startup application;
installed on that disk and, chosen with Switch Disk, on a System 7.5.3 disk;
each then starts Linux with L and Mac OS without; Remove leaves the original
boot blocks and none of the files; `install-hd.py` gives the same. Not yet on
a real Mac.
