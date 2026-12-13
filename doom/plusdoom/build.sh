#!/bin/bash
# Runs in the macplus-build container: Doom64KB for the Mac Plus, out to $1
# (default /doom/build/doom).
#   BARE=1: on the bare machine (bare.c: no Linux), linked where stage 2
#     unpacks an image (0x1000), its WADs in it: $1.bin, the image, and $1,
#     its ELF (the symbols). DOOMARGS (its arguments, e.g. "-timedemo demo3")
#     and DOOMENV (its environment, e.g. "DOOMDETAIL=0") built in, for tests.
#   Otherwise: a flat binary for nommu uClinux.
set -e
D=$(dirname "$0")
OUT=${1:-$D/build/doom}
mkdir -p $(dirname $OUT)
CROSS=m68k-macplus-uclinux-uclibc-
export PATH=$(dirname $(ls /home/build/x-tools/*/bin/*-gcc | head -1)):$PATH
VWIDTH=${VWIDTH:-60}	# (the view's columns: 60, low detail; or 120)
OPTS="-DMACPLUS -DFLAT_SPAN -DFLAT_NUKAGE1_COLOR=104 -DVIEWWINDOWWIDTH=$VWIDTH -DVIEWWINDOWHEIGHT=80 -DMAPWIDTH=$VWIDTH -DTEXTWIDTH=60 -DTEXTHEIGHT=40 \
  -DWAD_FILE=\"DOOM64NG.WAD\" -DMAP_WAD_FILE=\"DOOM64NM.WAD\" -DMACPLUS_WAD_DIR=\"/usr/share/doom\""
SRC="am_map.c d_items.c d_main.c f_finale.c f_libt.c g_game.c hu_text.c i_audio.c i_plus.c i_vplus.c info.c
  m_cheat.c m_fixed.c m_random.c m_text.c p_doors.c p_enemy.c p_enemy2.c p_floor.c p_inter.c p_lights.c
  p_map.c p_maputl.c p_mobj.c p_plats.c p_pspr.c p_setup.c p_sight.c p_spec.c p_switch.c p_telept.c
  p_tick.c p_user.c r_data.c r_draw.c r_plane.c r_sky.c r_things.c s_sound.c sounds.c st_pal.c st_text.c
  tables.c w_wad.c wi_libt.c wi_stuff.c z_bmallo.c z_zone.c"
cd $D
# (the hot ones fast, as the Neo Geo's build has them; the rest small)
# (tried, 2026-12-10: every file -O2, the same speed; the hot ones' loops
# unrolled too, slower)
HOT="i_vplus.c p_enemy2.c p_map.c p_maputl.c p_mobj.c p_sight.c p_tick.c r_data.c r_draw.c r_plane.c tables.c w_wad.c z_zone.c bare.c"
if [ -n "$BARE" ]; then
  # (no -msep-data: a5 free, the data at fixed addresses)
  # (-g: the symbols' file has its lines, for the profiler -- the image, objcopy's, hasn't)
  CF="--sysroot=/home/build/work/sysroot-bb -std=gnu17 -m68000 -g -fno-pic -fno-common -ffunction-sections -fdata-sections $OPTS -DBAREMETAL"
  SRC="$SRC bare.c"
else
  CF="--sysroot=/home/build/work/sysroot-bb -std=gnu17 -m68000 -msep-data -fno-common -ffunction-sections -fdata-sections $OPTS"
fi
O=/tmp/doomobj; rm -rf $O; mkdir -p $O
${CROSS}gcc $CF -DVW=$VWIDTH -DVH=80 -c -o $O/plusasm.o plusasm.S
for f in $SRC; do
  case " $HOT " in *" $f "*) lvl=-O2 ;; *) lvl=-Os ;; esac
  extra=()
  # (bare.c's memcpy and memset: not turned into calls to themselves)
  [ $f = bare.c ] && extra=(-fno-tree-loop-distribute-patterns -fno-builtin "-DBARE_ARGS=\"$DOOMARGS\"" "-DBARE_ENV=\"$DOOMENV\"")
  ${CROSS}gcc $CF $lvl "${extra[@]}" -c -o $O/${f%.c}.o $f
done

if [ -n "$BARE" ]; then
  ${CROSS}gcc -m68000 -c -o $O/bare0.o bare0.S
  ${CROSS}gcc -m68000 -Wa,-I$D/../wad -c -o $O/barefiles.o barefiles.S
  # (linked here, then copied out once: the bind mount's copy of a file
  # still being written is refused)
  ${CROSS}ld -T bare.ld --gc-sections -o $O/doom.elf $O/*.o $(${CROSS}gcc -m68000 -print-libgcc-file-name)
  ${CROSS}objcopy -O binary $O/doom.elf $O/doom.bin
  end=$(${CROSS}nm $O/doom.elf | awk '/ _end$/{print $1}')
  cp $O/doom.elf $OUT
  cp $O/doom.elf $(dirname $OUT)/doom.gdb	# (its symbols: for the profiler)
  cp $O/doom.bin $OUT.bin
  echo "doom (bare): image $(stat -c %s $O/doom.bin) bytes, its memory to 0x$end"
  exit 0
fi
${CROSS}gcc --sysroot=/home/build/work/sysroot-bb -m68000 -msep-data \
  -Wl,--gc-sections -Wl,-elf2flt -Wl,-move-rodata \
  -Wl,-u,__mulsi3,-u,__divsi3,-u,__udivsi3,-u,__modsi3,-u,__umodsi3 \
  -o $OUT $O/*.o
mv -f $OUT.gdb $(dirname $OUT)/doom.gdb 2>/dev/null || true	# (its symbols: for the profiler)
FLTHDR=$(ls /home/build/x-tools/*/bin/*flthdr | head -1)
$FLTHDR -s 8192 $OUT >/dev/null
$FLTHDR $OUT | grep -E "Data|BSS|Stack"
