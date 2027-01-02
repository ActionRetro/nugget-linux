# Mac (HFS) disks

Nugget Linux reads and writes Macintosh floppies (HFS, as Mac OS makes them)
without a filesystem in the kernel: the kernel has no block layer, and the
floppy driver is a character device (/dev/fd0 internal, /dev/fd1 external).
libhfs, from hfsutils, works on the device directly. On a
[BlueSCSI boot disk](../hda/README.md), the kernel exposes the HFS
partition as `/dev/hd0`. Use `hmount /dev/hd0` to work with that volume.

## Build from source

Download the [hfsutils 3.2.6 source archive](https://deb.debian.org/debian/pool/main/h/hfsutils/hfsutils_3.2.6.orig.tar.gz)
(GPL) and verify its SHA-256 digest before unpacking it.

```text
bc9d22d6d252b920ec9cdf18e00b7655a6189b3f34f42e58d5bb152957289840
```

From the repository root, start with a clean source tree. If you have an
older patched `hfs/hfsutils-3.2.6/`, move it aside first to preserve
local changes. Adjust the archive path below as needed.

```sh
tar -xzf ~/Downloads/hfsutils_3.2.6.orig.tar.gz -C hfs
patch -d hfs/hfsutils-3.2.6 -p1 < hfs/hfsutils.patch
```

The build runs `build-hfs.sh` to produce one bFLT program, hfsutil, with
links for hmount, hls, hcopy, hformat and the other tools. The desktop
uses the same library through `hfsd`. The patch limits the cache to 16
blocks (8 KiB) per volume and stores the tools' state in `/tmp/.hcwd`.

The 68000 build uses 32-bit longs. A signed 32-bit byte offset stops
short of 2 GiB. libhfs keeps 512-byte sector numbers in longs, widens
them **before** converting to byte offsets and uses 64-bit seeks.
Volume totals and free-space calculations also use 64-bit arithmetic.
After updating the patch, run `make -C hda system` to refresh any cached
BlueSCSI build before creating a new image.

## Using the tools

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
