# Macintosh Classic TODO

## 1.44 MB floppy support

The Classic kernel switches its SuperDrive to native SWIM MFM mode for high-density media. The floppy device exposes 2,880 logical sectors, validates address and data CRCs, and verifies track writes. The installers and Floppy Saver detect capacity and use it to copy, check, or format the disk. Classic builds emit both 800K and 1.44 MB images. The desktop currently fits on one 1.44 MB disk. [Kernel patch](patches/linux-7.3.5-macplus.patch) · [Image builder](floppy/mkfloppy.py) · [Build instructions](README.md#macintosh-classic-in-mame)

### Outstanding floppy validation

- Cold-boot a 4 MB physical Classic from the 1.44 MB shell and desktop images. Format an HD disk, install onto it and cold-boot the copy. Repeat with the 800K set and check a GCR-only external drive.
- Check write protection, damaged-sector handling, one-drive swaps, and full-disk HFS interchange with Mac OS on physical media. Measure interrupt latency during floppy transfers with ADB and networking active.
- Investigate occasional read errors when scanning an entire HD disk immediately after rewriting it in MAME 0.289. Track-by-track write verification and the exported raw image matched. The installers use the driver's track verification for HD copies. [Regression test](mame/classic-floppy-test.sh)
- Follow up on MAME 0.289's raw 800K sector export. Guest byte-for-byte verification passed, but one sector became zero in the raw file after eject. Copying to MFI and comparing after eject and reload passed. [Regression test](mame/classic-floppy-test.sh) · [MAME raw GCR writer](https://github.com/mamedev/mame/blob/mame0289/src/lib/formats/ap_dsk35.cpp#L365)

## Outstanding networking validation

- Test a physical Classic with an EN/SC. Record the ROM, adapter revision and SCSI ID. Check ARP and ping in both directions, measure receive latency, and compare file checksums after a transfer while using the desktop keyboard and mouse. [EN/SC protocol notes](asante/NOTES.md)
- Verify host Ethernet connectivity when an emulator with a native EN/SC target is available. The current MAME test uses a peer inside the emulator. [Emulator coverage](README.md#asante-ensc-in-mame)
