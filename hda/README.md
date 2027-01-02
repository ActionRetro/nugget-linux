# BlueSCSI hard disk

The Macintosh Plus, SE and Classic use the same bootable image. Each needs
4 MB of RAM. The Plus uses its original keyboard and mouse ports. The SE
and Classic use ADB. This is the 68000 build, including the original SE.

## Choose a size

Follow the [build setup](../README.md#building) once, including the
[current HFS patch](../hfs/README.md). Run Make from the project root
or from `hda/`. For a 16 GB card, for example, run

```sh
make hda SIZE=14G
make check-hda SIZE=14G
```

On Windows, run those commands in your WSL distribution. From PowerShell
in the repository root, the equivalent with Debian is
`wsl -d Debian -- make hda SIZE=14G`.

| SD card | Example command | File in `hda/` |
|---|---|---|
| Small default image | `make hda` | `HD00_512.hda` (128 MiB) |
| 4 GB | `make hda SIZE=3G` | `HD00_512-3GiB.hda` |
| 16 GB | `make hda SIZE=14G` | `HD00_512-14GiB.hda` |
| 32 GB | `make hda SIZE=28G` | `HD00_512-28GiB.hda` |
| 64 GB | `make hda SIZE=56G` | `HD00_512-56GiB.hda` |
| 128 GB or larger | `make hda SIZE=64G` | `HD00_512-64GiB.hda` |

`SIZE` sets the capacity of **one classic HFS volume**, from 8 MiB to
64 GiB. Use whole MiB (`512`, `512M`, `512MiB`) or GiB (`14G`, `14GiB`).
Equivalent sizes produce the same filename. The system, apps and HFS
metadata use some of that space. Classic HFS uses at most 65,535 allocation
blocks. At 64 GiB even a one-byte file needs a 1 MiB allocation block.
Smaller volumes suit a collection of small documents.

The Apple partition map and Mac driver add 48 KiB to the file. A card
sold as 16 GB holds about 14.9 GiB before formatting, so a 16 GiB image
needs a larger card. A 14 GiB volume makes a **15,032,434,688-byte** file.
Check the card's free space against the full file length. A sparse file
may use much less space on your build computer. Extra space outside the
image stays available to BlueSCSI.

## Rebuild or change capacity

The first build caches the kernel, boot code, driver and apps in
`hda/build/system/`. Run `make -C hda system` from the project root to
refresh those files after changing sources.

- **Repeat the same size** to check the existing image. The build leaves
  that file untouched, even when validation fails.
- **Start over at the same size** by backing up the old image and moving
  it out of the output path before running Make again.
- **Change sizes** to build a separate disk. Copy documents you want to
  keep from your old disk. The build does not migrate files or resize a
  live volume.

`make hd` builds the small release pair for HD20 and SCSI. It writes
`floppy/nugget-68k-hd.dsk` and `hda/nugget-68k-hd.hda`. Those release
files can be replaced by the next build. Use `make hda` for a personal
drive.

## Boot with BlueSCSI

1. Use an **exFAT** SD card for large images. FAT32 requires each file
   to be smaller than 4 GiB. The Mac sees only the HFS volume inside
   the disk image. The build never writes to the physical card.
2. Copy the complete `.hda` file to the root of the BlueSCSI SD card.
   The name selects SCSI ID 0, LUN 0 and 512-byte sectors. If ID 0 is
   already in use, choose a free ID. For example, `HD20_512.hda` selects
   ID 2. **Copy only one image per ID.** See the
   [BlueSCSI naming guide](https://bluescsi.com/docs/Usage).
   For a Plus, follow the [Mac Plus configuration and power instructions](https://bluescsi.com/docs/Compatibility).
3. Optionally verify the copy from the repository root before ejecting
   the card. Replace `/Volumes/BLUESCSI` with the card's mount point.
   The first command checks the structure and boot addresses. Its
   `--size` argument is the HFS capacity in MiB. The second compares
   every byte and can take several minutes.

   ```sh
   card=/Volumes/BLUESCSI/HD00_512-14GiB.hda
   python3 -I hda/check.py "$card" --size 14336
   cmp hda/HD00_512-14GiB.hda "$card"
   ```

4. Eject the card from the build computer. With the Mac off, connect
   the BlueSCSI and insert the card. Start the Mac with the floppy
   drives empty. Type `desktop` at the shell.

## Keep files between boots

Save work in **Nugget HD / Documents**. The desktop stores its settings
in **NugPrefs** on the same volume. The Linux root is read-only. Files on
the RAM disk (`/tmp`) disappear at shutdown.

To try this from the shell, quit the desktop first so that only one
program manages the HFS volume. Save a note with the HFS tools.

```sh
hmount /dev/hd0
echo hello >/tmp/note
hcopy -r /tmp/note :Documents:Note
humount
halt
```

Wait for the halt message before switching off. On the next boot, read
the note into a new file. The last command should print `hello`.

```sh
hmount /dev/hd0
hcopy -r :Documents:Note /tmp/recovered
humount
cat /tmp/recovered
```

Use the desktop's shutdown command or `halt` before removing the card.
Back up the entire `.hda` on your computer before replacing it.

## Disk layout

Each sector is 512 bytes. The disk contains one user volume.

| Sectors | Contents |
|---|---|
| 0 | Driver Descriptor Map, which tells the Mac ROM where to find the driver |
| 1–63 | Apple partition map with entries for the map, driver and HFS volume |
| 64–95 | Macintosh SCSI driver with the HFS start sector and length patched in |
| 96 onward | Nugget HD, the HFS volume exposed by Linux as `/dev/hd0` |

The ROM loads the driver and runs the HFS boot blocks. The loader reads
the **Linux** file by disk offset, so leave it in place. The builder keeps
this payload within the first 2 GiB of the volume. The driver uses
SCSI READ(10) and WRITE(10) commands. Once Linux starts, the kernel and
[HFS tools](../hfs/README.md) use 64-bit disk offsets to reach the rest of
the volume. Older Macintosh System Software has its own volume limits.

## Testing

| Command | What it checks |
|---|---|
| `make check-hda` | Drive size, partition bounds, driver checksum, HFS signature and loader offset. Only Python 3 is needed. |
| `make test-hda` | The same checks and two cold boots each on `macplus`, `macse` and `macclasc` in MAME. |
| `make test-hda MACS=macse` | Only the SE, useful with just that machine's firmware. |
| `make test-hda SIZE=14G` | All three models with the 16 GB card example, including a write to the last HFS allocation block. |

Use `mame macse -listroms` (or the other model names) to see the required
firmware. Place your ROM sets in `mame/roms/` or set `MAME_ROMS` to an
absolute path. Set `MAME` to the full executable path if needed. Use a
fresh image for testing. The large-image test needs the last block free.

Each model boots a private, writable copy at SCSI ID 0. The test types
on the Mac's keyboard, writes a unique string to Documents, unmounts and
halts. A new MAME process boots the same copy, reads the saved file and
sends it over the serial port for comparison. No kernel is injected.

For images over 2 GiB the test also checks the token at its physical byte
offset, so matching reads and writes at a wrapped address cannot pass.
Above 4 GiB, install `chdman` alongside MAME (or set `CHDMAN`). The
[MAME 0.276 raw disk backend](https://github.com/mamedev/mame/blob/mame0276/src/lib/util/harddisk.cpp#L110-L154)
wraps byte offsets at 4 GiB. The test converts its private copy to a
writable CHD and extracts the target sector independently. Conversion
reads the entire image and can take several minutes. Only the original
`.hda` goes on the card.

## Files

| Path | Purpose |
|---|---|
| `Makefile` | Build and test targets, including the smaller release image for `make hd` |
| `disk.sh` | Parse sizes, name drives and protect existing images |
| `mkvolume.sh` | Assemble the HFS contents using the shared boot and HFS code in `floppy/` |
| `scsidrvr.S` | Driver loaded by the Mac ROM before Linux starts |
| `mkhda.py` | Wrap the HFS volume in a whole SCSI drive and patch the driver |
| `check.py` | Read-only checks on the finished disk |
| `tests/persistence.sh` | MAME boot and persistence checks |
| `tests/high_block.py` | Direct a write to the last allocation block on a test copy and verify it |
| `build/` | Compiled driver, cached system files and temporary output |
