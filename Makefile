# Nugget Linux 68K. All disk builds share the same compiler work area.
.NOTPARALLEL:
.PHONY: help hda check-hda test-hda shell set hd dist

help:
	@echo 'Nugget Linux 68K  |  Macintosh Plus, SE and Classic (4 MB)'
	@echo
	@echo '  make hda        Build hda/HD00_512.hda for BlueSCSI (128 MiB HFS)'
	@echo '  make hda SIZE=14G   A 14 GiB HFS volume for a 16 GB exFAT card'
	@echo '                  Choose 8M to 64G. Use the same SIZE for checks and tests.'
	@echo '  make check-hda  Check the partition map, driver and boot payload'
	@echo '  make test-hda   Check the disk and test persistence in MAME'
	@echo '                  Use MACS=macse to test just the SE'
	@echo
	@echo '  make shell      One 800K floppy without networking'
	@echo '  make set        Two network boot floppies and the apps and games disks'
	@echo '  make hd         The release HD20 and SCSI images and apps and games disks'
	@echo '  make dist       Gather the release disks in dist/'

hda check-hda test-hda:
	@$(MAKE) -C hda $@

shell set hd:
	@bash make-floppy.sh $@

dist:
	@bash make-dist.sh
