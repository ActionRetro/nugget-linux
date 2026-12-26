#!/bin/bash
# Runs in the macplus-build container (from mac030/make-mac030.sh): DOOM for
# the 68030 Macs, an app of the desktop's -- doomgeneric (ozkl/doomgeneric,
# GPL), fetched once at a fixed commit into the work volume, with
# doom/se30/doomnug.c as its platform (the screen, keys, sound) and the SDK.
#   build-doom-030.sh OUT
# (NUGARCH=ppc: the PowerPC card's, in macplus-ppc -- static, for the 601,
# doom/se30/doomc.c in place of the 68030's assembly)
set -e
OUT=$1
REV=e257a09527062bfb986b6e5e0780839b6cbd5b71
W=/home/build/work/doomgeneric-$REV
if [ ! -f $W/doomgeneric/doomgeneric.c ]; then
  rm -rf $W && mkdir -p $W && cd $W
  wget -q -O dg.tar.gz https://github.com/ozkl/doomgeneric/archive/$REV.tar.gz
  tar xzf dg.tar.gz --strip-components=1 && rm dg.tar.gz
  # (its sound through our module, DG_sound_module: SDL_mixer not wanted)
  sed -i 's|^#include <SDL_mixer.h>|/* (Nugget Linux: no SDL_mixer) */|' doomgeneric/i_sound.c
fi
D=$W/doomgeneric
# (Low detail to start -- half the columns drawn: the 68030's speed; Doom's
# Options menu has High)
sed -i 's/^int\t\t\tdetailLevel = 0;/int\t\t\tdetailLevel = 1;/' $D/m_menu.c
# (the column and span drawing, Low and High detail: doom/se30/drawlow.c's
# and drawasm.S's, r_draw.c's kept as R_DrawColumnLow_c, R_DrawSpanLow_c,
# R_DrawColumn_c, R_DrawSpan_c)
sed -i 's/^void R_DrawColumnLow (void)/void R_DrawColumnLow_c (void)/; s/^void R_DrawSpanLow (void)/void R_DrawSpanLow_c (void)/; s/^void R_DrawColumn (void)/void R_DrawColumn_c (void)/; s/^void R_DrawSpan (void)/void R_DrawSpan_c (void)/' $D/r_draw.c
# (FixedMul and FixedDiv inline, the 68030's muls.l and divs.l: fixed030.h,
# m_fixed.c not built)
sed -i 's|^fixed_t FixedMul\t(fixed_t a, fixed_t b);|#include "fixed030.h"|; /^fixed_t FixedDiv\t(fixed_t a, fixed_t b);/d' $D/m_fixed.h
# (the frame read from Doom's own screen by doomnug.c's I_FinishUpdate, not
# copied first)
sed -i 's/^void I_FinishUpdate (void)/void I_FinishUpdate_c (void)/' $D/i_video.c
# (the monster sight checks: P_DivlineSide inlined in its callers -- a call
# each a line of each subsector along the line of sight, about a third of
# its time the call; the arithmetic as it was, so the game's the same)
sed -i 's/^P_DivlineSide$/__attribute__((always_inline)) static inline P_DivlineSide/' $D/p_sight.c
# (an error's message said in a window, not only in doom.log: the desktop
# else knows only that DOOM ended before opening one, "not enough memory")
grep -q nug_doom_error $D/i_system.c || \
  sed -i 's|^    // Shutdown. Here might be other errors.|    { extern void nug_doom_error(const char *); nug_doom_error(msgbuf); }\n    // Shutdown. Here might be other errors.|' $D/i_system.c
# (W, S, A, D as the arrows, Q and E stepping aside: the keys as well as
# the arrows -- in the moving only, so what's typed is still the letters:
# cheats, saved games' names)
grep -q "gamekeydown\['w'\]" $D/g_game.c || sed -i \
  -e "s/gamekeydown\[key_up\]/(gamekeydown[key_up] || gamekeydown['w'])/g" \
  -e "s/gamekeydown\[key_down\]/(gamekeydown[key_down] || gamekeydown['s'])/g" \
  -e "s/gamekeydown\[key_left\]/(gamekeydown[key_left] || gamekeydown['a'])/g" \
  -e "s/gamekeydown\[key_right\]/(gamekeydown[key_right] || gamekeydown['d'])/g" \
  -e "s/gamekeydown\[key_strafeleft\]/(gamekeydown[key_strafeleft] || gamekeydown['q'])/g" \
  -e "s/gamekeydown\[key_straferight\]/(gamekeydown[key_straferight] || gamekeydown['e'])/g" $D/g_game.c
# (gamma 2 to start, as the Plus's: lighter, its grays further apart; F11
# steps through them)
sed -i 's/^int usegamma = 0;/int usegamma = 2;/' $D/i_video.c
# (the menus and the messages drawn through doomnug.c's table: their red
# text, dark gray in grays, made light -- nug_xlat, set while they draw)
grep -q nug_xlat $D/v_video.c || sed -i \
  -e 's|^#include "v_video.h"|#include "v_video.h"\nextern byte *nug_xlat;|' \
  -e 's|^                \*dest = \*source++;|                *dest = nug_xlat ? nug_xlat[*source++] : *source++;|' $D/v_video.c
# (and the rows they drew on, said: doomnug.c dithers those whole, not by
# Low detail's pairs)
grep -q nug_overlay $D/v_video.c || sed -i \
  -e 's|^extern byte \*nug_xlat;|extern byte *nug_xlat;\nextern void nug_overlay(int, int);|' \
  -e 's|^    V_MarkRect(x, y, SHORT(patch->width), SHORT(patch->height));|&\n    if (nug_xlat) nug_overlay(y, SHORT(patch->height));|' $D/v_video.c
sed -i 's/^void M_Drawer (void)/void M_Drawer_c (void)/' $D/m_menu.c
sed -i 's/^void HU_Drawer(void)/void HU_Drawer_c(void)/' $D/hu_stuff.c
# (the first shareware DOOM1.WAD, 1.1's, played too: doom/se30/oldwad.py)
python3 /doom/se30/oldwad.py $D
N=/userland/nugapp
SRC="dummy am_map doomdef doomstat dstrings d_event d_items d_iwad d_loop d_main d_mode d_net
  f_finale f_wipe g_game hu_lib hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound i_system
  i_timer memio m_argv m_bbox m_cheat m_config m_controls m_menu m_misc m_random p_ceilng
  p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj p_plats p_pspr p_saveg p_setup
  p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs r_sky
  r_things sha1 sounds statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum w_file
  w_main w_wad z_zone w_file_stdc i_input i_video doomgeneric"
O=/tmp/doomobj && rm -rf $O && mkdir -p $O
if [ "$NUGARCH" = ppc ]; then X=powerpc-linux-gnu- CPU="-mcpu=601 -fsigned-char"; else X=m68k-linux-gnu- CPU=-m68020-40; fi
F="-O2 $CPU -fomit-frame-pointer -DSE30 -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -DCMAP256
  -DFEATURE_SOUND -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I/doom/se30 -I$D -I$N"
printf '%s\n' $SRC | xargs -P "$(nproc)" -I{} ${X}gcc $F -w -c $D/{}.c -o $O/{}.o
${X}gcc $F -Wall -c /doom/se30/doomnug.c -o $O/doomnug.o
${X}gcc $F -Wall -c /doom/se30/nugmus.c -o $O/nugmus.o
${X}gcc $F -Wall -c /doom/se30/drawlow.c -o $O/drawlow.o
${X}gcc $F -c $N/nugapp.c -o $O/nugapp.o
if [ "$NUGARCH" = ppc ]; then
  ${X}gcc $F -Wall -c /doom/se30/doomc.c -o $O/doomc.o
  ${X}gcc -static -o "$OUT" $O/*.o -lm
else
  ${X}gcc -m68030 -c /doom/se30/ditherasm.S -o $O/ditherasm.o
  ${X}gcc -m68030 -c /doom/se30/drawasm.S -o $O/drawasm.o
  ${X}gcc -m68030 -c /doom/se30/mixasm.S -o $O/mixasm.o
  ${X}gcc -m68020-40 -o "$OUT" $O/*.o -lm
  [ -d /mac030/out ] && cp "$OUT" /mac030/out/DOOM.elf	# (its symbols: for profiling)
fi
${X}strip "$OUT"
printf 'NUGAPP1\n' >> "$OUT"	# (the desktop's mark: an app, not a command)
echo "DOOM: $(stat -c %s "$OUT") bytes"
