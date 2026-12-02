# Macintosh Classic floppy issues

- [x] **High — Fix intermittent 1.44 MB write timeouts.** On MAME 0.289, a copy stopped at sector 568 with `MFM cylinder 15 head 1 write failed (-110)`. SWIM now waits across multiple revolutions and restarts the motor if no index pulse arrives. Repeated full-disk copies passed byte-for-byte comparison after eject and reload, including a run with index pulses suppressed until the initial write wait timed out. [Kernel patch](patches/linux-7.3.5-macplus.patch) · [Copy test](mame/classic-floppy-test.sh)

- [x] **Medium — Allow two-drive repairs when disk fingerprints match.** `fdcopy` checks fingerprints during same-drive swaps and checks capacity in both modes. The `hd-repair` test repairs a one-byte difference between disks with matching fingerprints and compares both images after eject and reload. [fdcopy](userland/fdcopy.c) · [Repair test](mame/classic-floppy-test.sh)

- [x] **Medium — Keep unwritable HD track sides out of HFS allocation.** The driver needs all 18 sectors on a side to be readable for partial writes. Floppy Saver reserves a failed side in full, and libhfs counts the reserved blocks as used. A simulated unreadable sector verified the bitmap and free-space count. Tests also verified rejection of failed sides containing the primary or alternate HFS volume header. [Floppy Saver](hfs/fsave.c) · [HFS patch](hfs/hfsutils.patch)
