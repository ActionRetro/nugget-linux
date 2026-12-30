#!/bin/bash
# (VERBOSE=1: the kernel's messages on the screen and serial, not quiet;
# NOFPU=1: stage 2 tells Linux there's no FPU, whatever the Mac has --
# for MAME's SE/30, whose 68882 breaks Linux's FPU state)
# (LOCALPKGS=1: a test image -- pkg/build/repo's packages in Nugget HD's Packages)
# make-mac030.sh: Nugget Linux for the 68030 Macs (the SE/30, the Macintosh
# TV: one image) -> mac030/out/HD00_512.hda,
# a SCSI disk image for the BlueSCSI (the ROM boots it as the Plus's):
#   - BusyBox, static, for the 68030 (its own tree, made once; BB=1: again)
#   - the root (mac030/rootfs, BusyBox's links, NugDesk, the apps): an ext2
#     partition on the disk (mke2fs -d, on the host: Homebrew's e2fsprogs)
#   - the kernel: src/linux, arch/m68k/configs/mac030_defconfig (mainline's
#     Mac support: an MMU kernel), Debian's m68k-linux-gnu-
#   - the boot blocks (boot/bb.S) and stage 2 (boot/start.S, stage2.c)
#   - the volume (mkdisk.py), then the disk (floppy/mkhda.py: the partition
#     map and the Plus's SCSI driver, floppy/build/scsidrvr.bin)
set -e
cd "$(dirname "$0")"
M=$PWD
mkdir -p out
# (the color desktop's Aluminum title bars: desktop/metal8.h from a photo in
# textures/, if there's one -- desktop/mktexture8.py, on the host: Pillow)
python3 ../desktop/mktexture8.py || echo "  (no Aluminum: mktexture8.py failed)"
# the PowerPC card test's native code (ppc/cardtest: stage 2 carries it,
# start.S's ppc_blob), in macplus-ppc (docker/Dockerfile.ppc)
docker run --rm -v "$M/../ppc/cardtest":/cardtest:ro -v "$M/boot":/boot:ro -v "$M/../userland":/userland:ro -v "$M/out":/out \
  macplus-ppc bash /cardtest/build.sh
# and the PowerPC boot's (ppc/boot601: the card's kernel entered by it)
docker run --rm -v "$M/../ppc/boot601":/boot601:ro -v "$M/boot":/boot:ro -v "$M/../userland":/userland:ro -v "$M/out":/out \
  macplus-ppc bash /boot601/build.sh
# (the C library: Debian's, from the snapshot nugpkg's packages come from --
# pkg/make-pkgs.py, fetched once into pkg/build/cache)
python3 "$M/../pkg/make-pkgs.py" --base "$M/out/base-glibc.tar"
# (the IIfx's SCC IOP firmware, sccio/sccio.s, into the kernel's
# nugsccio_fw.h -- cc65's ca65 on the host; without it, the copy there)
command -v ca65 >/dev/null && sccio/mkfw.sh
docker run --rm -e BB=${BB:-} -e NOFPU=${NOFPU:-} -e VERBOSE=${VERBOSE:-} -e LOCALPKGS=${LOCALPKGS:-} -v macplus-work:/home/build/work -v "$M/../src":/src -v "$M":/mac030 \
  -v "$M/../userland":/userland -v "$M/../desktop":/desktop -v "$M/../floppy":/floppy -v "$M/../hfs":/hfs -v "$M/../doom":/doom \
  -v "$M/../dillo/build":/dillo:ro \
  -v "$M/../mail/build":/mail:ro \
  -v "$M/../sysinfo/build":/sysinfo:ro \
  -v "$M/../ftp/build":/ftp:ro \
  -v "$M/../vlua":/vlua:ro \
  -v "$M/../writer/build":/writer:ro \
  -v "$M/../classicube/build":/classicube:ro \
  -v "$M/../libm040/build":/libm040:ro \
  -v "$M/../pkg/build":/pkg:ro \
  -v "${DOOMWADS:-$M/../doom-testing}":/doomwads:ro \
  -v "${GBROMS:-$M/../gbemu}":/gbroms:ro macplus-build bash -c '
  set -e
  C=m68k-linux-gnu-
  W=/home/build/work/mac030
  mkdir -p $W
  BV=1.36.1
  B=/home/build/work/busybox-mac030/busybox-$BV
  if [ ! -f $B/busybox ] || [ -n "$BB" ]; then
    rm -rf /home/build/work/busybox-mac030 && mkdir -p /home/build/work/busybox-mac030
    cd /home/build/work/busybox-mac030
    wget -q https://busybox.net/downloads/busybox-$BV.tar.bz2 && tar xf busybox-$BV.tar.bz2
    cd $B
    patch -s -p1 < /userland/busybox-ls.patch
    patch -s -p1 < /userland/busybox-mount-nonfs.patch
    # (the Plus'"'"'s applets: its base config, and ours over it)
    /src/linux/scripts/kconfig/merge_config.sh -m -Q -O . /userland/busybox-nommu-base.config \
      /userland/macplus-net.frag /mac030/busybox.frag >/dev/null
    yes "" | make ARCH=m68k CROSS_COMPILE=$C oldconfig >/dev/null
    make ARCH=m68k CROSS_COMPILE=$C -j$(nproc) busybox 2>&1 | grep -E "error|Error" || true
    [ -f busybox ]
  fi
  # the root
  R=$W/rootfs
  rm -rf $R && mkdir -p $R/bin $R/sbin $R/usr/bin $R/usr/sbin
  cp -a /mac030/rootfs/. $R/
  # (VERBOSE: the kernel'"'"'s messages kept on the disk too, each 5 s for
  # the first 5 minutes -- /root/dmesg.txt, for a start that stops -- and
  # the interrupts'"'"' counts and the CPU'"'"'s time, added to /root/stats.txt)
  if [ -n "$VERBOSE" ]; then
    printf "%s\n" "rm -f /root/nugdesk.trace /root/stats.txt" \
      "(i=0; while [ \$i -lt 60 ]; do { cat /proc/uptime /proc/loadavg; head -1 /proc/stat; cat /proc/interrupts; echo; } >> /root/stats.txt; dmesg > /root/dmesg.txt; sync; sleep 5; i=\$((i+1)); done) &" >> $R/etc/init.d/rcS
  fi
  cp $B/busybox $R/bin/busybox
  ${C}strip $R/bin/busybox
  (cd $B && make ARCH=m68k CROSS_COMPILE=$C busybox.links >/dev/null 2>&1)
  while read -r p; do
    case "$p" in ""|/bin/busybox) continue;; esac
    mkdir -p "$R${p%/*}"; ln -sf /bin/busybox "$R$p"
  done < $B/busybox.links
  ln -sf /bin/busybox $R/init
  # fetch (userland/fetch.c, -DSE30: the model and CPU from the kernel)
  ${C}gcc -Os -m68020-40 -DSE30 -o $R/bin/fetch /userland/fetch.c && ${C}strip $R/bin/fetch
  # the network: the BlueSCSI'"'"'s DaynaPORT as eth0 (the kernel'"'"'s: nugdayna.c),
  # eth-up as the Plus'"'"'s, the name server where eth-up and the desktop'"'"'s
  # Network panel write it
  # (sntp: the time from a time server, for the desktop'"'"'s clock -- the Plus
  # network set'"'"'s userland/sntp.c)
  ${C}gcc -Os -m68020-40 -o $R/bin/sntp /userland/sntp.c && ${C}strip $R/bin/sntp
  # (the screen'"'"'s memory, how fast: written, read, copied -- each way the 68040 can map it)
  ${C}gcc -O2 -m68020-40 -o $R/bin/fbbench /userland/fbbench.c && ${C}strip $R/bin/fbbench
  ${C}gcc -O2 -m68020-40 -o $R/bin/cpubench /userland/cpubench.c && ${C}strip $R/bin/cpubench
  ${C}gcc -Os -m68020-40 -o $R/bin/memcregs /userland/memcregs.c && ${C}strip $R/bin/memcregs
  cp /userland/eth-up $R/bin/ && chmod 755 $R/bin/eth-up
  # (the Color Classic'"'"'s PowerPC card: cpuswitch, the PowerPC or the 68040
  # from the next power-on -- the PowerPC'"'"'s system the same, make-ppc.sh --
  # and cudawake, the Mac powered on again after, by the Cuda)
  cp /userland/cpuswitch $R/usr/bin/cpuswitch && chmod 755 $R/usr/bin/cpuswitch
  ${C}gcc -Os -m68020-40 -o $R/usr/bin/cudawake /userland/cudawake.c && ${C}strip $R/usr/bin/cudawake
  # the floppies (the kernel'"'"'s nugfloppy: the Plus'"'"'s driver on the SWIM):
  # hfsutil as the Plus set'"'"'s (hfs/: hmount, hcopy ..., floppysaver, and
  # hfsd, the desktop'"'"'s Mac disks) -- glibc, for the 68030
  rm -rf $W/hfsutils && cp -a /hfs/hfsutils-3.2.6 $W/hfsutils
  cp /hfs/floppysaver.c /hfs/fsave.c /hfs/fsave.h /hfs/hfsd.c $W/hfsutils/
  (cd $W/hfsutils && CC=${C}gcc AR=${C}ar RANLIB=${C}ranlib \
    CFLAGS="-Os -m68020-40 -DNUGGET=1 -DSE30 -std=gnu89 -Wno-implicit-int -Wno-implicit-function-declaration" \
    ./configure --host=m68k-linux --build=x86_64-linux --without-tcl --without-tk >/dev/null &&
   make -s hfsutil CLIOBJS="hattrib.o hcd.o hcopy.o hdel.o hformat.o hls.o hmkdir.o hmount.o hpwd.o hrename.o hrmdir.o humount.o hvol.o floppysaver.o fsave.o hfsd.o" \
    2>&1 | grep -E "error|undefined" || true)
  install -m 755 $W/hfsutils/hfsutil $R/bin/hfsutil && ${C}strip $R/bin/hfsutil
  for t in hattrib hcd hcopy hdel hdir hformat hls hmkdir hmount hpwd hrename hrmdir humount hvol floppysaver hfsd; do
    ln -sf hfsutil $R/bin/$t
  done
  ln -sf /tmp/resolv.conf $R/etc/resolv.conf
  # NugDesk (userland/nugdesk.c, -DSE30): the Plus'"'"'s hard disk'"'"'s desktop,
  # on its 512 x 342 screen as it is -- static, glibc, for the 68030
  /userland/nugdesk-fonts.sh /tmp >/dev/null
  mkdir -p /tmp/nxinc/asm && cp /src/linux/arch/m68k/include/asm/macplus_cursor.h /tmp/nxinc/asm/
  ${C}gcc -static -Os -m68020-40 -DMACPLUS -DSE30 ${VERBOSE:+-DBOOTTRACE} -I/tmp/nxinc -I/tmp -I/desktop \
    -o $R/bin/nugdesk /userland/nugdesk.c /userland/draw68000.S 2>&1 | grep -E "error|warning: impl" || true
  [ -f $R/bin/nugdesk ]
  cp $R/bin/nugdesk /mac030/out/nugdesk.elf	# (its symbols: for debugging)
  ${C}strip $R/bin/nugdesk
  # (and in color, -DCOLOR8: the LC 575'"'"'s DAFB at 8 bits -- nugdesk runs it
  # there in its place)
  ${C}gcc -static -Os -m68020-40 -DMACPLUS -DSE30 -DCOLOR8 ${VERBOSE:+-DBOOTTRACE} -I/tmp/nxinc -I/tmp -I/desktop \
    -o $R/bin/nugdesk8 /userland/nugdesk.c /userland/draw68000.S 2>&1 | grep -E "error|warning: impl" || true
  [ -f $R/bin/nugdesk8 ]
  cp $R/bin/nugdesk8 /mac030/out/nugdesk8.elf
  ${C}strip $R/bin/nugdesk8
  ln -sf nugdesk $R/bin/desktop
  mkdir -p $R/apps && for a in Eyes NugMon NugTerm; do ln -sf /bin/nugdesk "$R/apps/$a"; done
  # the apps and games (userland/nugapp: the Plus'"'"'s, built for the 68030 --
  # -DSE30: they draw on the screen as on the Plus), in /apps; glibc'"'"'s
  # libraries once
  # (Debian'"'"'s, the snapshot'"'"'s: in /usr/lib/m68k-linux-gnu, /lib'"'"'s names for
  # it there -- the packages'"'"' compilers need it, and the apps built against
  # the cross compiler'"'"'s older one run on it)
  mkdir -p $R/lib && tar -xf /mac030/out/base-glibc.tar -C $R
  for f in ld.so.1 libc.so.6 libm.so.6 libgcc_s.so.2; do ln -sf /usr/lib/m68k-linux-gnu/$f $R/lib/$f; done
  [ -e $R/usr/lib/m68k-linux-gnu/ld.so.1 ] || { echo "no ld.so.1 in base-glibc.tar"; exit 1; }
  # nugpkg: packages (pkg/make-nugpkg.sh); its sources: the project'"'"'s release
  if [ -x /pkg/nugpkg ]; then cp /pkg/nugpkg $R/bin/nugpkg; else echo "NOT BUILT: nugpkg (pkg/make-nugpkg.sh)"; fi
  if [ -x /pkg/Packages ]; then mkdir -p $R/apps && cp /pkg/Packages $R/apps/Packages; else echo "NOT BUILT: Packages (pkg/make-nugpkg.sh)"; fi
  mkdir -p $R/etc/nugpkg && echo "https://github.com/ActionRetro/nugget-linux/releases/download/packages" > $R/etc/nugpkg/sources
  B=/mac030/build-app-030.sh N=/userland/nugapp A=$R/apps
  app() { "$B" "$@" 2>&1 | grep -E "error" || true; [ -f "$1" ] || echo "NOT BUILT: $1"; }
  app $A/Calculator $N/calculator.c
  # NugWrite, the word processor (built by writer/make-writer.sh)
  if [ -f /writer/NugWrite-030 ]; then cp /writer/NugWrite-030 $A/NugWrite; else echo "NOT BUILT: NugWrite (writer/make-writer.sh)"; fi
  # (its example documents, in the home folder: Open starts there)
  if [ -d /writer/examples ]; then rm -rf $R/root/Examples && mkdir -p $R/root && cp -r /writer/examples $R/root/Examples; fi
  # (the licenses of its fonts, which go with them)
  if [ -d /writer/licenses ]; then mkdir -p $R/usr/share/nugwrite && rm -rf $R/usr/share/nugwrite/licenses && cp -r /writer/licenses $R/usr/share/nugwrite/licenses; fi
  app $A/NugIRC $N/nugirc.c
  CFLAGS=-I/tmp app $A/NugMUD $N/nugmud.c
  CFLAGS=-I/tmp app $A/Scribble $N/scribble.c
  for g in Bricks:bricks Bubbles:bubbles Facets:facets Landmine:landmine; do
    CFLAGS=-I/tmp app "$A/${g%%:*}" $N/${g#*:}.c
  done
  app $A/Doubles $N/doubles.c $N/rowblit.S
  CFLAGS=-I/tmp app $A/Solitaire $N/solitaire.c $N/rowblit.S
  app $A/LisaQuest $N/lisaquest.c
  CFLAGS=-I/tmp app "$A/Legend of Moof" $N/moof.c $N/moofblit.S
  if [ -f /floppy/build/gbcity_art.h ]; then	# (its bought art: never in the repository)
    CFLAGS="-I/tmp -I/floppy/build" app "$A/Great Borrow Car 6" $N/gbcity.c $N/gbcview.S
  fi
  app "$A/Chuck-a Puck" $N/chuckapuck.c $N/puckspan.S
  CFLAGS=-I/tmp app "$A/Time Guy 3D" $N/raycast.c $N/rayfill.S
  CFLAGS=-I/tmp app "$A/Super Action Guy" $N/actionguy.c $N/agcopy.S
  # (FrogSurf: the Plus'"'"'s, its Nano-X calls through the SDK -- glibc'"'"'s stdio)
  if [ -f /desktop/frogsurf/nxfrogsurf.c ]; then
    CFLAGS="-I$N/nx -I/desktop/frogsurf -I/desktop -I/tmp -DNUGNX_OFFSCREEN" app "$A/FrogSurf" \
      /desktop/frogsurf/nxfrogsurf.c /desktop/frogsurf/fsp.c /desktop/frogsurf/url.c \
      /desktop/frogsurf/doc.c /desktop/fmclient.c $N/nugnx.c
  fi
  SYMS=1 CFLAGS="-I/tmp -O2 -DGB_JIT" app "$A/GB Emu" $N/nuggb.c $N/gbcore.c $N/gbjit.c $N/gbjit_s.S $N/gbdraw.S
  # DOOM: id'"'"'s, as doomgeneric has it (fetched at a fixed commit), with
  # doom/se30/doomnug.c its screen, keys and sound
  /doom/se30/build-doom-030.sh "$A/DOOM" | grep -E "error|DOOM:" || echo "NOT BUILT: DOOM"
  # ClassiCube: classicube/make-classicube.sh'"'"'s (its source fetched, our
  # window on the SDK), its own textures in /usr/share/classicube
  # (the 68040'"'"'s math functions: libm040/make-libm040.sh'"'"'s, preloaded by rcS on a 68040)
  if [ -f /libm040/libm040.so ]; then cp /libm040/libm040.so $R/usr/lib/m68k-linux-gnu/; else echo "NOT BUILT: libm040 (libm040/make-libm040.sh)"; fi
  if [ -x /classicube/ClassiCube ]; then
    cp /classicube/ClassiCube "$A/ClassiCube"
    mkdir -p $R/usr/share/classicube && cp /classicube/classicube.zip $R/usr/share/classicube/
    cp /classicube/ClassiCube-040 $R/usr/share/classicube/	# (the 68040'"'"'s: run by the other there)
  else
    echo "NOT BUILT: ClassiCube (classicube/make-classicube.sh)"
  fi
  # Dillo: dillo/make-dillo.sh'"'"'s (FLTK on the desktop'"'"'s SDK; its dpid
  # and dpis, settings, CA certificates, the fonts) -- the browser itself
  # the app /apps/Dillo, /usr/bin/dillo a link to it
  if [ -x /dillo/dillo-root/usr/bin/dillo ]; then
    cp -a /dillo/dillo-root/. $R/
    mv $R/usr/bin/dillo "$A/Dillo" && ln -s /apps/Dillo $R/usr/bin/dillo
  else
    echo "NOT BUILT: Dillo (dillo/make-dillo.sh)"
  fi
  # NugMail: mail/make-mail.sh'"'"'s (nugui, and mbedTLS as Dillo'"'"'s; its CA
  # certificates Dillo'"'"'s /etc/ssl/nugget-ca.bin)
  if [ -x /mail/NugMail ]; then cp /mail/NugMail "$A/NugMail"; else echo "NOT BUILT: NugMail (mail/make-mail.sh)"; fi
  # NugFTP: ftp/make-ftp.sh'"'"'s (FTP, FTPS, SFTP: libssh2 on Dillo'"'"'s mbedTLS)
  if [ -x /ftp/NugFTP ]; then cp /ftp/NugFTP "$A/NugFTP"; else echo "NOT BUILT: NugFTP (ftp/make-ftp.sh)"; fi
  # System Info: sysinfo/make-sysinfo.sh'"'"'s (nugui)
  if [ -x "/sysinfo/System Info" ]; then cp "/sysinfo/System Info" "$A/"; else echo "NOT BUILT: System Info (sysinfo/make-sysinfo.sh)"; fi
  # VisualLua: vlua/make-vlua.sh'"'"'s (Lua and nugui); its examples in Nugget HD'"'"'s VisualLua
  if [ -x /vlua/build/VisualLua ]; then cp /vlua/build/VisualLua "$A/VisualLua"; else echo "NOT BUILT: VisualLua (vlua/make-vlua.sh)"; fi
  # (its ROMs: gbemu/, or GBROMS -- the user'"'"'s, in the image, never the
  # repository)
  # Nugget HD (the desktop'"'"'s disk, /hd): its Applications and Games, as the
  # Plus'"'"'s hard disk'"'"'s -- links to /apps'"'"' (the apps menu'"'"'s), the ROMs in Games
  H=$R/hd && mkdir -p $H/Applications $H/Games/ROMs
  for a in $A/*; do
    n=${a##*/}; [ -L "$a" ] && continue
    case "$n" in "System Info"|Calculator|Dillo|FrogSurf|NugMail|NugFTP|NugIRC|NugMUD|Scribble|VisualLua|Packages) d=Applications;; *) d=Games;; esac
    ln -sf "/apps/$n" "$H/$d/$n"
  done
  cp /gbroms/*.gb /gbroms/*.gbc $H/Games/ROMs/ 2>/dev/null || true
  # (DOOM'"'"'s WADs: doom-testing/, or DOOMWADS -- the user'"'"'s, in the image,
  # never the repository; Freedoom'"'"'s only when there'"'"'s no other -- the
  # shareware DOOM1.WAD played first)
  mkdir -p $H/Games/WADs && for w in /doomwads/*.[Ww][Aa][Dd]; do [ -f "$w" ] && cp "$w" $H/Games/WADs/; done
  if ls $H/Games/WADs | grep -qiv "^freedoom"; then rm -f $H/Games/WADs/[Ff][Rr][Ee][Ee][Dd][Oo][Oo][Mm]*; fi
  # (the desktop'"'"'s pictures: the Plus hard disk'"'"'s Wallpapers, mkwallpapers.py'"'"'s
  # MacPaint documents -- made by ./make-floppy.sh into floppy/build)
  mkdir -p $H/Wallpapers && cp /floppy/build/wallpapers/* $H/Wallpapers/ 2>/dev/null || true
  mkdir -p $H/VisualLua/Examples && cp /vlua/examples/*.vlu $H/VisualLua/Examples/
  # LOCALPKGS=1 (for a test image): the packages made (pkg/make-pkgs.py) in
  # Nugget HD'"'"'s Packages, to install from the disk -- double-click one
  if [ -n "$LOCALPKGS" ] && ls /pkg/repo/*.nugpkg >/dev/null 2>&1; then
    mkdir -p $H/Packages && cp /pkg/repo/*.nugpkg /pkg/repo/INDEX $H/Packages/
    # (a source too, before the web: Update List, from the disk)
    { echo /hd/Packages; cat $R/etc/nugpkg/sources; } > /tmp/sources && mv /tmp/sources $R/etc/nugpkg/sources
  fi
  ls $A | tr "\n" " "; echo
  # the root, for the disk'"'"'s ext2 partition (mke2fs, on the host, from
  # this): its mount points too -- devtmpfs on /dev at the kernel'"'"'s start
  mkdir -p $R/dev $R/proc $R/sys $R/tmp $R/root $R/mnt
  tar -C $R --owner=0 --group=0 --numeric-owner -cf /mac030/out/rootfs.tar .
  # the kernel
  O=/home/build/work/kbuild-mac030
  mkdir -p $O
  cd /src/linux
  if [ ! -f $O/.config ] || [ arch/m68k/configs/mac030_defconfig -nt $O/.config ]; then
    make O=$O ARCH=m68k CROSS_COMPILE=$C mac030_defconfig >/dev/null
  fi
  make O=$O ARCH=m68k CROSS_COMPILE=$C -j$(nproc) vmlinux > $W/kbuild.log 2>&1 || { tail -30 $W/kbuild.log; exit 1; }
  grep -E "warning:" $W/kbuild.log || true
  ${C}objcopy -O binary $O/vmlinux /mac030/out/vmlinux.bin
  (${C}nm $O/vmlinux | awk "\$3==\"_stext\"{print \"0x\"\$1}"; ${C}nm $O/vmlinux | awk "\$3==\"_end\"{print \"0x\"\$1}") > /mac030/out/kaddr
  cp $O/System.map /mac030/out/System.map
  # the boot blocks and stage 2
  cd /mac030/boot
  python3 - <<PY
import re
s = open("/src/linux/lib/fonts/font_8x16.c").read()
s = re.sub(r"/\*.*?\*/", "", s[s.index("fontdata_8x16"):], flags=re.S)	# (each glyph'"'"'s comment names it in hex)
b = re.findall(r"0x([0-9a-fA-F]{2})", s)
assert len(b) >= 4096, len(b)
with open("font8x16.h", "w") as f:
    f.write("/* the kernel'"'"'s font_8x16.c: 256 glyphs, 16 rows (make-mac030.sh) */\n")
    f.write("static const unsigned char font8x16[4096] = {\n")
    for i in range(0, 4096, 16):
        f.write("\t" + ", ".join("0x" + x for x in b[i:i + 16]) + ",\n")
    f.write("};\n")
s = open("/src/linux/lib/fonts/font_6x11.c").read()
s = re.sub(r"/\*.*?\*/", "", s[s.index("fontdata_6x11"):], flags=re.S)
b = re.findall(r"0x([0-9a-fA-F]{2})", s)
assert len(b) == 2816, len(b)
with open("font6x11.h", "w") as f:
    f.write("/* the kernel'"'"'s font_6x11.c: 256 glyphs, 11 rows (make-mac030.sh) */\n")
    f.write("static const unsigned char font6x11[2816] = {\n")
    for i in range(0, 2816, 11):
        f.write("\t" + ", ".join("0x" + x for x in b[i:i + 11]) + ",\n")
    f.write("};\n")
PY
  cp /floppy/icon.h icon.h	# (the penguin: the Plus'"'"'s loader'"'"'s)
  ${C}gcc -m68030 -c -o /tmp/bb.o bb.S
  ${C}ld -Ttext=0 --oformat binary -o /mac030/out/bb.bin /tmp/bb.o
  ${C}gcc -m68030 -msoft-float -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static ${NOFPU:+-DNOFPU} ${VERBOSE:+-DVERBOSE} \
    -mpcrel -fno-reorder-functions -fno-asynchronous-unwind-tables -Wl,-N -Wl,--build-id=none -Wl,-Ttext=0 \
    -Wl,-e,_start -o /tmp/stage2.elf start.S stage2.c -lgcc
  ${C}objcopy -O binary -R ".note*" -R .comment /tmp/stage2.elf /mac030/out/stage2.bin
  # (position independent -- bb.S puts it under the ROM'"'"'s stack: linked
  # elsewhere too, the same bytes, or it isn'"'"'t)
  ${C}gcc -m68030 -msoft-float -Os -ffreestanding -fno-builtin -nostdlib -nostartfiles -static ${NOFPU:+-DNOFPU} ${VERBOSE:+-DVERBOSE} \
    -mpcrel -fno-reorder-functions -fno-asynchronous-unwind-tables -Wl,-N -Wl,--build-id=none -Wl,-Ttext=0x123400 \
    -Wl,-e,_start -o /tmp/stage2b.elf start.S stage2.c -lgcc
  ${C}objcopy -O binary -R ".note*" -R .comment /tmp/stage2b.elf /tmp/stage2b.bin
  cmp -s /mac030/out/stage2.bin /tmp/stage2b.bin || { echo "stage 2 is not position independent"; exit 1; }
  E=$(${C}nm /tmp/stage2.elf | awk "\$3==\"_end\"{print \$1}")
  echo "stage 2: $(stat -c %s /mac030/out/stage2.bin) bytes, with its bss 0x$E"
  [ $((0x$E)) -lt $((0xFE00)) ] || { echo "stage 2 is too big (its last 512 bytes, at 0xFE00, the display settings)"; exit 1; }
  ls -l /mac030/out/vmlinux.bin /mac030/out/rootfs.tar | awk "{print \$5, \$9}"
'
ST=$(sed -n 1p out/kaddr) EN=$(sed -n 2p out/kaddr)
PY=${PY:-$M/../.venv/bin/python}
# (the 601's kernel gzip'd: boot601 keeps it in bank 0 while it sets the
# SIMM's banks 64 Mbit, then unpacks it -- ppc/NOTES.md)
P6=$M/../ppc/out/vmlinux-nug601.bin
[ -f "$P6" ] && { [ "$P6.gz" -nt "$P6" ] || gzip -9 -n -c "$P6" > "$P6.gz"; }
PPCK=${PPCK:-$P6.gz}
$PY -I mkdisk.py out/nugget-mac030.dsk --boot out/bb.bin --stage2 out/stage2.bin \
  --kernel out/vmlinux.bin --stext $ST --end $EN \
  $( [ -f "$PPCK" ] && echo --ppc "$PPCK")
# the root: ext2, from the tarball (Homebrew'"'"'s e2fsprogs: mke2fs -d), ROOT_MB
MKE2FS=${MKE2FS:-/opt/homebrew/opt/e2fsprogs/sbin/mke2fs}
# (Homebrew's mke2fs takes no tarball: unpacked here first -- its files the
# Mac user's then, not root's: harmless on a single-user system)
rm -rf out/root.ext2 out/rootfs && mkdir out/rootfs && tar -C out/rootfs -xpf out/rootfs.tar
# (the PowerPC card's system, at /ppc: ppc/make-ppc.sh's)
[ -f ../ppc/out/ppcroot.tar ] && mkdir -p out/rootfs/ppc && tar -C out/rootfs/ppc -xpf ../ppc/out/ppcroot.tar
"$MKE2FS" -q -F -t ext2 -L nugget -E root_owner=0:0 -d out/rootfs out/root.ext2 ${ROOT_MB:-1024}M
$PY -I mkhda030.py out/nugget-mac030.dsk ../floppy/build/scsidrvr.bin out/root.ext2 out/HD00_512.hda
