# One bootable drive for all three 4 MB compact Macs. Keep user data
# outside build/ and never replace a disk that might have been used.
.NOTPARALLEL:
.PHONY: hda check-hda test-hda system driver release

export SIZE ?= 128M
export PY ?= ../.venv/bin/python
MACS ?= macplus macse macclasc
DRIVER := build/scsidrvr.bin
HD20 := ../floppy/nugget-68k-hd.dsk
CROSS ?= m68k-macplus-uclinux-uclibc-

hda check-hda test-hda:
	@bash disk.sh $@ $(MACS)

# Keep the boot files and apps together. Later floppy builds replace the
# shared files in floppy/build, and the shell build has no desktop stream.
system:
	@bash ../docker/build-68k.sh desktop
	@mkdir -p build/system
	@rm -f build/system/ready
	@cp ../floppy/boot.bin ../floppy/build/stage2.bin ../floppy/build/stream-desktop.bin $(DRIVER) build/system/
	@rm -rf build/system/apps
	@cp -R ../floppy/build/apps build/system/
	@touch build/system/ready

# Called by make-floppy.sh after the shared desktop build. Keep the
# release pair independent of the larger BlueSCSI disk above.
release:
	@bash mkvolume.sh $(HD20)
	@python3 -I mkhda.py $(HD20) $(DRIVER) nugget-68k-hd.hda
	@python3 -I check.py nugget-68k-hd.hda

# Runs in macplus-build, with the same cross compiler as the boot blocks.
driver:
	@mkdir -p build
	$(CROSS)gcc -m68000 -c -o build/scsidrvr.o scsidrvr.S
	$(CROSS)ld -e 0 -Ttext=0 --oformat binary -o $(DRIVER) build/scsidrvr.o
