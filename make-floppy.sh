#!/bin/bash
# Nugget Linux for the Mac Plus. The same disks boot a real Plus, MAME,
# Snow and Mini vMac (the kernel finds out which: early.c, floppy.c).
#   ./make-floppy.sh shell -> floppy/nugget-plus-shell.dsk: one 800K floppy,
#                             a shell and the desktop, no networking (2 MB);
#                             and nugget-plus-hd-2mb.dsk/.hda: the 2 MB system
#                             on a hard disk, the desktop and the apps
#                             (the set build's: hd remakes it with its own)
#   ./make-floppy.sh set   -> floppy/nugget-plus-1.dsk and -2.dsk: the
#                             desktop with networking (EN/SC, DaynaPORT,
#                             SLIP), and nugget-plus-apps.dsk and -games.dsk,
#                             the apps and the games, for either drive once
#                             it's up
#   ./make-floppy.sh hd    -> floppy/nugget-plus-hd.dsk: the set and the
#                             apps on one 5 MB disk, for a Floppy Emu in
#                             HD20 mode or Mini vMac; and nugget-plus-hd.hda,
#                             the same as a SCSI disk (BlueSCSI, Snow)
#   ./make-floppy.sh all   -> all of them
# Each floppy as .dsk (raw) and .image (DiskCopy 4.2). SPLIT=<bytes> caps
# disk 1, to test the swap. (Old forms: "plus", "plus set", "plus set hd".)
set -e
cd "$(dirname "$0")"
case "$*" in
  ""|plus|mame|shell) WHAT=shell ;;
  "plus set"|"mame set"|"plus net"|set|net) WHAT=set ;;
  "plus set hd"|hd) WHAT=hd ;;
  "set hd") WHAT=sethd ;;	# (both from one build: all)
  all) WHAT=all ;;
  *) echo "usage: $0 shell|set|hd|all"; exit 1 ;;
esac
if [ $WHAT = all ]; then "$0" shell || exit 1; exec "$0" set hd; fi	# (a shell disk that failed stops it: make-dist.sh copied a broken one)
NET=; [ $WHAT = shell ] || NET=1
# Python with machfs (HFS writer): python3 -m venv .venv && .venv/bin/pip install machfs
PY=${PY:-$PWD/.venv/bin/python}
VOLS="-v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work -v $PWD/src:/src -v $PWD:/out -v $PWD/docker:/scripts -v $PWD/floppy:/floppy -v $PWD/userland:/userland -v $PWD/desktop:/desktop -v $PWD/hfs:/hfs -v $PWD/doom:/doom"

# The Nugget Linux banner at the top of the boot messages (edit asciilogo.txt;
# the userland build installs it too, for the console above the shell)
python3 -I mklogo.py asciilogo.txt > src/linux/arch/m68k/68000/macplus/nugget_logo.h

# Great Borrow Car 6: all its art from a bought city tileset, kept out of
# the tree (GBC/City, git-ignored) -- the header made from it into the
# build's own folder, never kept; no tileset there, no game. The disks
# built here have it in them; the repository never does. (Made again only
# when it's older than the tileset or its maker: a minute's work.)
mkdir -p floppy/build
rm -f floppy/build/gbc_city.h
H=floppy/build/gbcity_art.h
if [ -d GBC/City ]; then
  if [ ! -s $H ] || [ userland/nugapp/mkgbcity.py -nt $H ] || [ -n "$(find GBC/City -newer $H -name '*.png')" ]; then
    python3 userland/nugapp/mkgbcity.py GBC/City > $H.new && mv $H.new $H || rm -f $H $H.new
  fi
else
  rm -f $H
fi

# image.bin (for MAME's direct boot, mame/boot-linux.lua) is the base system,
# or the set with the desktop disk 2.
docker run --rm -e CROSS=m68k-macplus-uclinux-uclibc- -e NET=$NET -e NUGDESK=${NUGDESK:-} -e NUGDESK_CFLAGS="${NUGDESK_CFLAGS:-}" -e TOOLS=${TOOLS:-} -e PROF=${PROF:-} -e MACPLUS_QUIET=${MACPLUS_QUIET:-} -e NUGDESK_TEST2MB=${NUGDESK_TEST2MB:-} $VOLS macplus-build bash -c '
  set -e
  [ -d /home/build/work/sysroot-bb ] || /scripts/build-uclibc.sh | tail -1
  (set -o pipefail; /userland/build-userland.sh | grep -E "per-process|rootfs|WARNING")	# (a failed build stops here)
  /scripts/kbuild.sh 2>&1 | grep -iE "error|warning:" | grep -v -E "no previous prototype|retain. attribute ignored" || true
  W=/home/build/work
  if [ -n "$NET" ]; then
    /scripts/mkimage.sh $W/rootfs-desktop /out/image.bin
    /floppy/build.sh desktop=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
    # the apps floppy'"'"'s programs: the Lisa'"'"'s (lisa/mkrootfs.sh), and FrogSurf
    # on the network (not the modem)
    A=/floppy/build/apps
    rm -rf $A && mkdir -p $A/Applications $A/Games
    B=/userland/nugapp/build-app.sh N=/userland/nugapp
    /userland/nugdesk-fonts.sh /tmp	# (Scribble'"'"'s text: font6x13.h)
    $B $A/Applications/Calculator $N/calculator.c
    STACK=6144 $B $A/Applications/NugIRC $N/nugirc.c
    CFLAGS=-I/tmp STACK=6144 $B $A/Applications/NugMUD $N/nugmud.c
    CFLAGS=-I/tmp STACK=6144 $B $A/Applications/Scribble $N/scribble.c
    python3 $N/mknugedit.py /userland/nugdesk.c /tmp/nugedit.c
    STACK=6144 $B $A/Applications/NugEdit /tmp/nugedit.c
    for g in Bricks:bricks Bubbles:bubbles Facets:facets Landmine:landmine; do
      $B $A/Games/${g%%:*} $N/${g#*:}.c
    done
    $B $A/Games/Doubles $N/doubles.c $N/rowblit.S
    CFLAGS=-I/tmp $B $A/Games/Solitaire $N/solitaire.c $N/rowblit.S
    STACK=8192 $B $A/Games/LisaQuest $N/lisaquest.c
    CFLAGS=-I/tmp STACK=6144 $B "$A/Games/Legend of Moof" $N/moof.c $N/moofblit.S
    if [ -f /floppy/build/gbcity_art.h ]; then	# (made from the bought tileset: see above)
      CFLAGS="-I/tmp -I/floppy/build" STACK=6144 $B "$A/Games/Great Borrow Car 6" $N/gbcity.c $N/gbcview.S
    fi
    if [ -f /doom/build/image.bin ]; then	# (DOOM built: its launcher, on the hard disk alone)
      $B $A/Games/DOOM $N/bootdoom.c
    fi
    $B "$A/Games/Chuck-a Puck" $N/chuckapuck.c $N/puckspan.S
    CFLAGS=-I/tmp $B "$A/Games/Time Guy 3D" $N/raycast.c $N/rayfill.S
    CFLAGS=-I/tmp $B "$A/Games/Super Action Guy" $N/actionguy.c $N/agcopy.S
    CFLAGS="-I/tmp -O2 -DGB_JIT" $B "$A/Games/GB Emu" $N/nuggb.c $N/gbcore.c $N/gbjit.c $N/gbjit_s.S $N/gbdraw.S
    if [ -f /desktop/frogsurf/nxfrogsurf.c ]; then
      CFLAGS="-I$N/nx -I/desktop/frogsurf -I/desktop -include $N/nugstdio.h" \
        STACK=8192 $B $A/Applications/FrogSurf /desktop/frogsurf/nxfrogsurf.c \
        /desktop/frogsurf/fsp.c /desktop/frogsurf/url.c /desktop/frogsurf/doc.c /desktop/fmclient.c \
        $N/nugnx.c $N/nugstdio.c
    fi
    ls -l $A/Applications $A/Games | grep -v total
  else
    /scripts/mkimage.sh $W/rootfs /out/image.bin
    # (and the 2 MB system, for the hard disks: its own kernel -- the root
    # read from the disk, not kept in RAM -- and that root, unpacked, apart)
    SMALL=1 /scripts/kbuild.sh 2>&1 | grep -iE "error|warning:" | grep -v -E "no previous prototype|retain. attribute ignored" || true
    ${CROSS}objcopy -O binary $W/kbuild-small/vmlinux /floppy/build/kernel-2mb.bin
    # (its kernel has no devtmpfs: the nodes of /dev in the root, as on the Lisa --
    # genromfs makes @name,type,major,minor into one; the minors asm/macplus.h fixes)
    rm -rf /tmp/root2; cp -a $W/rootfs-2mb /tmp/root2; mkdir -p /tmp/root2/dev/input
    (cd /tmp/root2/dev; for d in console,c,5,1 tty,c,5,0 tty0,c,4,0 tty1,c,4,1 tty2,c,4,2 \
       tty3,c,4,3 null,c,1,3 zero,c,1,5 random,c,1,8 urandom,c,1,9 fb0,c,29,0 \
       ptyp0,c,2,0 ptyp1,c,2,1 ptyp2,c,2,2 ptyp3,c,2,3 ttyp0,c,3,0 ttyp1,c,3,1 \
       ttyp2,c,3,2 ttyp3,c,3,3 ttyS0,c,4,64 ttyS1,c,4,65 hd0,c,10,246 \
       fd0,c,10,247 fd1,c,10,248 sound,c,10,249 kcursor,c,10,250 \
       input/mice,c,13,63 input/event0,c,13,64 input/event1,c,13,65; do
       case $d in */*) touch "${d%%/*}/@${d#*/}" ;; *) touch "@$d" ;; esac; done)
    # (NUGDESK_TEST2MB=file, under floppy/: a test, never a release -- the
    # desktop driven by that script, NUGDESK_SCRIPT in nugdesk.c, in MAME)
    if [ -n "$NUGDESK_TEST2MB" ]; then
      cp /floppy/$NUGDESK_TEST2MB /tmp/root2/etc/nugdesk.script
      sed -i "1i export NUGDESK_SCRIPT=/etc/nugdesk.script" /tmp/root2/etc/profile
    fi
    genromfs -f /floppy/build/root-2mb.romfs -d /tmp/root2 -V macplus
    KERNEL=small=/floppy/build/kernel-2mb.bin /floppy/build.sh base=/out/image.bin 2>&1 | grep -E "image|stage2|boot.bin|error"
  fi'
cd floppy
mk() {	# out.dsk [mkfloppy options]
  local out=$1; shift
  $PY -I mkfloppy.py --header bootblock-header.bin --boot ${BOOT:-boot.bin} --stage2 ${STAGE2:-build/stage2.bin} "$@" --out $out
}
# The 2 MB system on a hard disk -- an HD20's (Floppy Emu) and a SCSI disk's
# (BlueSCSI): the shell build's kernel (compressed) and root (unpacked after
# it and left there, read by the kernel as it's wanted), and the set build's
# apps beside, less those that need networking or 4 MB (FrogSurf, NugIRC,
# NugMUD; DOOM). Made by whichever build comes second (all: the set's).
mk2mb() {
  [ -f build/stream-small.bin ] && [ -f build/root-2mb.romfs ] || return 0
  local apps=
  if [ -d build/apps ]; then
    rm -rf build/apps-2mb && cp -a build/apps build/apps-2mb
    rm -rf build/apps-2mb/Applications/{FrogSurf,NugIRC,NugMUD} build/apps-2mb/Games/DOOM
    apps="--apps build/apps-2mb"
  fi
  BOOT=build/boot-small.bin STAGE2=build/stage2-small.bin mk nugget-plus-hd-2mb.dsk \
    --stream small,,build/stream-small.bin --root build/root-2mb.romfs $apps $ROMS \
    --size $((5 * 1024 * 1024)) --volname "Nugget HD" --packed
  python3 -I mkhda.py nugget-plus-hd-2mb.dsk build/scsidrvr.bin nugget-plus-hd-2mb.hda
  FILES="$FILES nugget-plus-hd-2mb.dsk nugget-plus-hd-2mb.hda"
}
# (the user's Game Boy cartridges, if gbemu/ has any: a ROMs folder -- in
# the hard disks, never the repository; GBROMS: another folder of them)
ROMS=; ls ${GBROMS:-../gbemu}/*.gb >/dev/null 2>&1 && ROMS="--roms ${GBROMS:-../gbemu}"
if [ $WHAT = shell ]; then
  # (the shell system fits a 2 MB Mac: its loader the small one -- stage 2
  # below 2 MB's top, at least 2 MB asked for; layout.h's S2_SMALL)
  BOOT=build/boot-small.bin STAGE2=build/stage2-small.bin mk nugget-plus-shell.dsk --stream base,,build/stream-base.bin
  [ ! -f nugget-plus-shell-2.dsk ] || { echo "the shell disk no longer fits one floppy"; exit 1; }
  FILES="nugget-plus-shell.dsk nugget-plus-shell.image"
  mk2mb
else
  S="--stream desktop,DESKTOP,build/stream-desktop.bin"
  FILES="nugget-plus-apps.dsk nugget-plus-apps.image nugget-plus-games.dsk nugget-plus-games.image"
  if [ $WHAT != hd ]; then
    # (mkfloppy names disk 2 after disk 1: nugget-plus-2)
    mk nugget-plus.dsk $S ${SPLIT:+--split $SPLIT}
    mv nugget-plus.dsk nugget-plus-1.dsk && mv nugget-plus.image nugget-plus-1.image
    FILES="nugget-plus-1.dsk nugget-plus-1.image nugget-plus-2.dsk nugget-plus-2.image $FILES"
  fi
  if [ $WHAT != set ]; then
    # (DOOM, if it's been built -- doom/make-doom-image.sh, from a WAD that
    # isn't ours to pass on: its own system, booted from the desktop's
    # "Boot into DOOM"; the disk then 10 MB)
    if [ -f ../doom/build/image.bin ]; then
      mk nugget-plus-hd.dsk $S --size $((10 * 1024 * 1024)) --volname "Nugget HD" --apps build/apps --alt DOOM,../doom/build/image.bin $ROMS
    else
      mk nugget-plus-hd.dsk $S --size $((5 * 1024 * 1024)) --volname "Nugget HD" --apps build/apps $ROMS
    fi
    # the same as a SCSI disk (BlueSCSI, Snow, MAME): its driver, then that
    python3 -I mkhda.py nugget-plus-hd.dsk build/scsidrvr.bin nugget-plus-hd.hda
    FILES="nugget-plus-hd.dsk nugget-plus-hd.hda $FILES"
    mk2mb	# (and the 2 MB one, with these apps, if the shell build's been)
  fi
  $PY -I mkappsdisk.py build/apps nugget-plus-apps.dsk Applications Apps
  NOFLOPPY="DOOM" $PY -I mkappsdisk.py build/apps nugget-plus-games.dsk Games Games	# (DOOM: the hard disk's only)
fi
ls -l $FILES
cp $FILES ../minivmac/	# (Mini vMac boots its disk1.dsk)
