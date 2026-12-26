/* (ClassiCube on Nugget Linux: a frame's time, by part -- Window_Nug.c) */
enum { NUG_PROF_3D, NUG_PROF_2D, NUG_PROF_EXPAND, NUG_PROF_BLIT, NUG_PROF_BUILD, NUG_PROF_TASKS, NUG_PROF_HUD, NUG_PROF_N };
#define NUG_PROF_MAIN	4	/* (the first four the frame; the rest parts of them) */
extern long long nug_prof[NUG_PROF_N];
long long Nug_Micros(void);
/* (and how much: counted a frame, for the timing) */
enum { NUG_CNT_QUADS, NUG_CNT_TRIS, NUG_CNT_CULLED, NUG_CNT_TINY, NUG_CNT_DRAWN, NUG_CNT_ROWS, NUG_CNT_PIXELS, NUG_CNT_AFFINE, NUG_CNT_QUADOUT, NUG_CNT_CFLAT, NUG_CNT_CTEX, NUG_CNT_PERSP, NUG_CNT_N };
extern long nug_cnt[NUG_CNT_N];
