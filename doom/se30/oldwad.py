#!/usr/bin/env python3
"""oldwad.py DOOMGENERIC_DIR: doomgeneric made to play the first shareware
DOOM1.WAD (v1.1, 1993) as well as later ones (build-doom-030.sh runs it;
safe to run again):

  - the status bar in two halves, STMBARL and STMBARR (STBAR, one, from
    v1.2 on): drawn side by side when there's no STBAR
  - WIMINUS and STTMINUS (the minus signs, v1.2 on): none, not drawn
  - a music lump that isn't there (D_INTROA, the intro's OPL version: v1.2
    on): none played, not an error
  - the old demos (v1.1's: no version byte -- skill first, then episode,
    map and the four players): read so, not refused -- and their running
    not taken for "is turbo!"
  - Nightmare (M_NMARE, its menu's picture: v1.2 on): not on the skill
    menu when the WAD hasn't it (drawn, it stopped Doom: "W_GetNumForName:
    M_NMARE not found!" as a new game began)
"""
import sys

D = sys.argv[1]
MARK = "/* (Nugget Linux: v1.1) */"


def edit(name, pairs):
    p = D + "/" + name
    s = open(p).read()
    if MARK in s:
        return
    for a, b in pairs:
        assert s.count(a) == 1, (name, a)
        s = s.replace(a, b)
    open(p, "w").write(MARK + "\n" + s)


edit("st_stuff.c", [
    ("#include \"st_stuff.h\"\n", "#include \"st_stuff.h\"\n#include \"i_swap.h\"\n"),
    ("static patch_t*\t\tsbar;\n",
     "static patch_t*\t\tsbar;\nstatic patch_t*\t\tsbar_r;\t/* (v1.1's right half: STMBARR) */\n"),
    ("\tV_DrawPatch(ST_X, 0, sbar);\n",
     "\tV_DrawPatch(ST_X, 0, sbar);\n"
     "\tif (sbar_r)\n"
     "\t    V_DrawPatch(ST_X + SHORT(sbar->width), 0, sbar_r);\n"),
    ("    callback(DEH_String(\"STBAR\"), &sbar);\n",
     "    if (W_CheckNumForName(DEH_String(\"STBAR\")) >= 0)\n"
     "        callback(DEH_String(\"STBAR\"), &sbar);\n"
     "    else\n"
     "    {\n"
     "        callback(\"STMBARL\", &sbar);\n"
     "        callback(\"STMBARR\", &sbar_r);\n"
     "    }\n"),
])

edit("wi_stuff.c", [
    ("    callback(DEH_String(\"WIMINUS\"), &wiminus);\n",
     "    if (W_CheckNumForName(DEH_String(\"WIMINUS\")) >= 0)\n"
     "        callback(DEH_String(\"WIMINUS\"), &wiminus);\n"),
    ("\tV_DrawPatch(x-=8, y, wiminus);\n",
     "\tif (wiminus)\n"
     "\t    V_DrawPatch(x-=8, y, wiminus);\n"),
])

edit("g_game.c", [
    ("#define TURBOTHRESHOLD\t0x32\n",
     "#define TURBOTHRESHOLD\t0x32\nstatic boolean olddemo;\t/* (v1.1's playing) */\n"),
    ("            if (cmd->forwardmove > TURBOTHRESHOLD)\n",
     "            if (cmd->forwardmove > TURBOTHRESHOLD && !(demoplayback && olddemo))\n"),
    ("    demoversion = *demo_p++;\n\n    if (demoversion == G_VanillaVersionCode())\n",
     "    demoversion = *demo_p++;\n\n"
     "    olddemo = demoversion >= 0 && demoversion <= 4;\n"
     "    if (olddemo)\n"
     "    {\n"
     "        /* (v1.1's: no version -- skill, episode, map, the players) */\n"
     "        longtics = false;\n"
     "        skill = demoversion;\n"
     "        episode = *demo_p++;\n"
     "        map = *demo_p++;\n"
     "        deathmatch = respawnparm = fastparm = nomonsters = false;\n"
     "        consoleplayer = 0;\n"
     "        for (i=0 ; i<4 ; i++)\n"
     "            playeringame[i] = *demo_p++;\n"
     "        netgame = netdemo = playeringame[1];\n"
     "        precache = false;\n"
     "        G_InitNew (skill, episode, map);\n"
     "        precache = true;\n"
     "        starttime = I_GetTime ();\n"
     "        usergame = false;\n"
     "        demoplayback = true;\n"
     "        return;\n"
     "    }\n"
     "    if (demoversion == G_VanillaVersionCode())\n"),
])

edit("s_sound.c", [
    ("        music->lumpnum = W_GetNumForName(namebuf);\n",
     "        music->lumpnum = W_CheckNumForName(namebuf);\n"
     "        if (music->lumpnum < 0)\n"
     "        {\n"
     "            music->lumpnum = 0;\n"
     "            return;\n"
     "        }\n"),
])

edit("st_lib.c", [
    ("    sttminus = (patch_t *) W_CacheLumpName(DEH_String(\"STTMINUS\"), PU_STATIC);\n",
     "    if (W_CheckNumForName(DEH_String(\"STTMINUS\")) >= 0)\n"
     "        sttminus = (patch_t *) W_CacheLumpName(DEH_String(\"STTMINUS\"), PU_STATIC);\n"),
    ("\tV_DrawPatch(x - 8, n->y, sttminus);\n",
     "\tif (sttminus)\n"
     "\t    V_DrawPatch(x - 8, n->y, sttminus);\n"),
])

edit("m_menu.c", [
    ("    if (gameversion < exe_ultimate)\n    {\n\tEpiDef.numitems--;\n    }\n",
     "    if (gameversion < exe_ultimate)\n    {\n\tEpiDef.numitems--;\n    }\n"
     "    if (W_CheckNumForName(\"M_NMARE\") < 0)\n"
     "        NewDef.numitems--;\t/* (v1.1's: no Nightmare -- its menu's last) */\n"),
])
