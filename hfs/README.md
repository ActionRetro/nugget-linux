# Mac (HFS) disks

Nugget Linux reads and writes Macintosh floppies (HFS, as Mac OS makes them)
without a filesystem in the kernel: the kernel has no block layer, and the
floppy driver is a character device (/dev/fd0 internal, /dev/fd1 external).
libhfs, from hfsutils, works on the device directly.

- `hfsutils-3.2.6/`: hfsutils 3.2.6 (GPL), from
  http://deb.debian.org/debian/pool/main/h/hfsutils/hfsutils_3.2.6.orig.tar.gz
  (sha256 bc9d22d6d252b920ec9cdf18e00b7655a6189b3f34f42e58d5bb152957289840),
  with our changes in place. `hfsutils.patch` records them (it has a git repo
  of its own: `git -C hfsutils-3.2.6 diff`), all under `NUGGET`:
  - libhfs caches 16 blocks a volume (8 KB), not 128 (64 KB): RAM is short,
    and the floppy driver caches a track anyway
  - the tools keep their state (.hcwd) in /tmp, not the read-only $HOME
- `build-hfs.sh`: run by `userland/build-userland.sh` for the set: builds the
  tools as one bFLT program, hfsutil, with links hmount, hls, hcopy, hformat
  and the rest, and libhfs for the file manager (desktop/nxfiles.c). The
  tools are on the networking disk 2; the desktop disk 2 leaves them out (the
  root is held in RAM, and the file manager has libhfs built in).

Using them: `hmount /dev/fd1`, `hls`, `hcopy -t ":Read Me" /tmp/readme.txt`
(-t converts text: Mac line endings, type TEXT), `hcopy -t /tmp/x.txt ":"`,
`humount`. `hformat -l Name /dev/fd1` makes an empty volume on a disk that
has been formatted before; a never-formatted disk needs every track written
first (`dd if=/dev/zero of=/dev/fd1 bs=16k count=50`, a few minutes).

Floppy Saver does it all, and saves disks with a few bad sectors:
`floppysaver [-4 | -8] [-n NAME] [-y] [DRIVE]` writes every track (the
driver formats as it writes and checks each track), finds the sectors that
fail, and makes the HFS volume with them in its bad-block file, as Apple's
Disk Initialization did. 800K, or 400K (single-sided). It's an applet of
hfsutil (`floppysaver.c`); the work is `fsave.c`, which the desktop's file
manager has too (the FloppySaver app in Apps). `hfsutils.patch` lets libhfs take
volumes down to 400K (it wanted 800K at least).

The floppy driver holds one track in RAM until it moves to another track or
the drive is closed or synced: humount, or eject, before switching off.
The Plus's clock isn't read yet, so files written get 1970 dates.
