/*
 * Nugget Linux's 3D drawing for ClassiCube's software renderer
 * (Graphics_SoftGPU.c includes it, CC_NUG_RASTER: nugget.patch) -- for the
 * 68030 and 68040, where its own took seconds a frame:
 *
 *  - The world drawn at half the window's size, the menus, text and
 *    hotbar at its whole: 3D into a buffer of its own, a quarter the
 *    pixels, made twice as big into the window's when the 2D starts (its
 *    own at half size made the menus too big for the window).
 *  - Triangles by scanlines, not each pixel of the box round them tested;
 *    each pixel's depth, texture place stepped in integers, the
 *    perspective's divide once each 16 pixels (Quake's way: straight
 *    between); the depth buffer in integers; the vertex color's multiply
 *    by tables made for each color (a few kept), none for white.
 *  - On a color screen (nug_color8), the world a byte a pixel: each
 *    texture's texels kept as palette indices too, a color's light a
 *    table index to index, written into a byte buffer at half size; the
 *    menus, text and hotbar drawn 32-bit where they are only (16 x 16
 *    tiles, the world under them made 32-bit first), the frame put
 *    together a byte a pixel for the screen (Nug_Row8). No conversion of
 *    every pixel at the end, a quarter of the bytes written.
 *  - A quad's corners: one transformed, the others by its edges (a block
 *    face's: along one axis each), the fourth by the other three.
 *  - The textured span, the world's most: in 68k assembly (nug_span8).
 */

/* ---- the world at half size ---- */

#include "nugprof.h"
static long long mode_t0;		/* (when the mode now began: nugprof.h's) */

static BitmapCol* full_color;		/* (the window's) */
static int full_stride, full_w, full_h;
static float full_vphw, full_vphh;	/* (the viewport's half, the window's) */
static int full_maxX, full_maxY;	/* (the scissor's) */
static BitmapCol* low_color;		/* (the world's: half each way) */
static int* low_depth;
static int low_w, low_h;
/* (the world's pixel, the window's: 1 << low_sh each way -- 1, 2 x 2;
 * 2, Fast's 4 x 4: Options > Graphics > Drawing, nug_draw) */
static int low_sh = 1;
extern int nug_half;	/* (Window_Nug.c's: the game at half the window -- the world then its size over 2) */
int nug_frames;	/* (frames shown: Server.c's physics, a tick a frame at most; Nug_Row8's) */
static int last_w, last_h;		/* (Nug_Resize's, to size again) */
static int nug_mode = -1;		/* (1: 2D, the window's; 0: 3D, the half) */
static cc_bool low_drawn;		/* (3D drawn since the last made big) */

/* ---- the 8-bit world (a color screen's) ---- */
#include "nugpal8.h"
extern int nug_color8;			/* (Window_Nug.c's: the screen 256 colors) */
extern unsigned char nug_lut15[32768];	/* (its: 15-bit color to the palette's nearest) */
#define N15(c)	((((c) >> (BITMAPCOLOR_R_SHIFT + 3)) & 31) << 10 | \
		 (((c) >> (BITMAPCOLOR_G_SHIFT + 3)) & 31) << 5 | (((c) >> (BITMAPCOLOR_B_SHIFT + 3)) & 31))
#define Near8(c)	nug_lut15[N15(c)]
static cc_uint8* low8;			/* (the world: low_w x low_h, palette indices) */
static int low8s;			/* (its rows' bytes apart: low_w a word at least) */
static BitmapCol pal32[256];		/* (each index's color) */
static cc_uint8 id8[256];		/* (index to itself: a white light's table) */
static cc_uint16* curTex8;		/* (the bound texture's: alpha << 8 | index) */
#define TS	16			/* (a tile: 16 x 16 of the window's) */
static cc_uint8* tile_fill;		/* (2D drawn there: the world under it made 32-bit) */
static int tiles_w, tiles_h;
static cc_bool frame3d, any_tile;	/* (the world drawn this frame; a tile so) */
static cc_bool last3d;		/* (the world drawn last frame: still in low8) */
#define N8	(nug_color8 && low8)

void nug_span8(int* db, cc_uint8* cb, int n, int zi, int dzi, int ui, int du, int vi, int dv,
	       const cc_uint16* tex, int wmask, int vmask, const cc_uint8* shade);
/* (the assembly's spans: alpha tested, or on the 601 not (wmask's top bit
 * set; its masks' whole parts in 16 bits) -- the 68k's alpha tested only) */
#if defined(__powerpc__)
#define ASM_ALPHA_OK	((texHeightMask << texShift | texWidthMask) <= 0xFFFF)
#define ASM_WMASK	(gfx_alphaTest ? texWidthMask : (int)(texWidthMask | 0x80000000u))
#else
#define ASM_ALPHA_OK	gfx_alphaTest
#define ASM_WMASK	texWidthMask
#endif

/* (a small triangle's rows, all in nug_tri8: its edges, depth and texel
 * stepped row to row in it, each row's span as nug_span8's -- the C's
 * per row two calls of a dozen arguments, more than the row's pixels) */
struct Nug_Tri8 {
	int rows;			/*  0 */
	int* db; int dbs;		/*  4  8: the row's depth, the next's (bytes) */
	cc_uint8* cb; int cbs;		/* 12 16 */
	int xl, xls, xr, xrs;		/* 20 24 28 32: 16.16 */
	int zb, zx, zy;			/* 36 40 44: at x 0 */
	int ub, ux, uy;			/* 48 52 56 */
	int vb, vx, vy;			/* 60 64 68: times the width */
	const cc_uint16* tex;		/* 72 */
	int wmask, vmask;		/* 76 80 */
	const cc_uint8* shade;		/* 84 */
	int xmax;			/* 88: the last x + 1 */
	int pixels, nrows;		/* 92 96: counted */
};
void nug_tri8(struct Nug_Tri8* t);

/* n bytes at p (p and n a word's multiples) set to the word v (each cache
 * block made first by the 601's block-zeroing instruction, not to read
 * what's overwritten, crashed the real card at the first clear) */
static void Nug_Fill32(void* p, cc_uint32 v, unsigned long n)
{
	cc_uint32 *d = (cc_uint32*)p, *e = (cc_uint32*)((char*)p + n);

	while (d < e)
		*d++ = v;
}

static void Nug_Expand(void)
{
	int x, y;

	int S = 1 << low_sh, k;

	for (y = 0; y < low_h && S * y + S - 1 < full_h; y++) {
		const BitmapCol* s = low_color + y * low_w;
		BitmapCol* d0 = full_color + S * y * full_stride;

		for (x = 0; x < low_w; x++) {
			BitmapCol c = s[x];

			for (k = 0; k < S; k++)
				d0[S * x + k] = c;
		}
		for (k = 1; k < S; k++)
			Mem_Copy(d0 + k * full_stride, d0, low_w * S * sizeof(BitmapCol));
	}
	low_drawn = false;
}

static void Nug_SetMode(int is2D)
{
	long long now;

	if (nug_mode == is2D || !low_color)
		return;
	now = Nug_Micros();
	if (nug_mode >= 0 && mode_t0)
		nug_prof[nug_mode ? NUG_PROF_2D : NUG_PROF_3D] += now - mode_t0;
	mode_t0 = now;
	if (is2D) {
		if (low_drawn && !N8) {
			Nug_Expand();
			mode_t0 = Nug_Micros();
			nug_prof[NUG_PROF_EXPAND] += mode_t0 - now;
		}
		colorBuffer = full_color;
		cb_stride = full_stride;
		fb_width = full_w;
		fb_height = full_h;
		vp_hwidth = full_vphw;
		vp_hheight = full_vphh;
		fb_maxX = full_maxX;
		fb_maxY = full_maxY;
	} else {
		colorBuffer = low_color;
		cb_stride = low_w;
		fb_width = low_w;
		fb_height = low_h;
		vp_hwidth = full_vphw / (1 << low_sh);
		vp_hheight = full_vphh / (1 << low_sh);
		fb_maxX = ((full_maxX + 1) >> low_sh) - 1;
		fb_maxY = ((full_maxY + 1) >> low_sh) - 1;
		low_drawn = true;
		frame3d = N8;
	}
	nug_mode = is2D;
}

/* (Options > Graphics > Drawing: Full, the world at half the window's size;
 * Fast, at a quarter, its view 8 blocks; Columns, at a quarter, by
 * nugcols.inc's renderer, its view 16 -- the 68030's default, put there
 * by Window_Nug.c's Home the first time) */
static const char* const nug_draw_names[] = { "Full", "Fast", "Columns" };
static int nug_draw = -1;

static void Nug_LoadDraw(void)
{
	if (nug_draw >= 0)
		return;
	nug_draw = Options_GetEnum("nug-draw", 0, nug_draw_names, Array_Elems(nug_draw_names));
	low_sh = nug_half ? 1 : nug_draw >= 1 ? 2 : 1;
}

static int Nug_GetDraw(void) { Nug_LoadDraw(); return nug_draw; }

static void Nug_SetDraw(int v)
{
	cc_string str = String_FromReadonly(nug_draw_names[v]);

	Options_Set("nug-draw", &str);
	nug_draw = v;
	low_sh = nug_half ? 1 : v >= 1 ? 2 : 1;
	if (last_w)
		Nug_Resize(last_w, last_h);
	Game_UserSetViewDistance(v == 1 ? 8 : 16);
	if (v != 2)		/* (the mesh's again: its chunks as they are now) */
		MapRenderer_Refresh();
}

static void Nug_Resize(int width, int height)
{
	Nug_LoadDraw();
	Mem_Free(low_color);
	Mem_Free(low_depth);
	full_color = fb_bmp.scan0;
	full_stride = fb_bmp.width;
	full_w = last_w = width;
	full_h = last_h = height;
	low_w = max(width >> low_sh, 1);
	low_h = max(height >> low_sh, 1);
	low_color = (BitmapCol*)Mem_Alloc(low_w * low_h, 4, "3D buffer");
	low_depth = (int*)Mem_Alloc(low_w * low_h, 4, "depth buffer");
	depthBuffer = (float*)low_depth;
	db_stride = low_w;
	Mem_Free(low8);
	Mem_Free(tile_fill);
	low8 = NULL, tile_fill = NULL;
	if (nug_color8) {
		int i, r, g, b;

		for (i = 0; i < 256; i++) {
			pal8(i, &r, &g, &b);
			pal32[i] = BitmapCol_Make(r, g, b, 0xFF);
			id8[i] = (cc_uint8)i;
		}
		tiles_w = (width + TS - 1) / TS;
		tiles_h = (height + TS - 1) / TS;
		tile_fill = (cc_uint8*)Mem_AllocCleared(tiles_w * tiles_h, 1, "2D tiles");
		low8s = (low_w + 3) & ~3;
		low8 = (cc_uint8*)Mem_Alloc(low8s * low_h, 1, "8-bit world");
		Mem_Set(low8, 0, low8s * low_h);
	}
	frame3d = any_tile = last3d = false;
	nug_mode = -1;
}

/* (the clear: the world's sky color in bytes; the 2D's whole window its own) */
static cc_bool Nug_ClearColor(void)
{
	if (!N8)
		return false;
	if (nug_mode == 0) {
		Nug_Fill32(low8, Near8(clearColor) * 0x01010101u, (unsigned long)low8s * low_h);
		frame3d = true;
		return true;
	}
	Mem_Set(tile_fill, 1, tiles_w * tiles_h);
	any_tile = true;
	return false;
}

/* (a texture's texels as indices, its alpha above: x, y, w, h of it changed) */
static void Nug_Tex8(void* t, int x, int y, int w, int h)
{
	CCTexture* tex = (CCTexture*)t;
	int W = tex->width, i, j;
	cc_uint16* d = (cc_uint16*)(tex->pixels + W * tex->height);

	if (!nug_color8)
		return;
	for (j = y; j < y + h; j++)
		for (i = x; i < x + w; i++) {
			BitmapCol c = tex->pixels[j * W + i];

			d[j * W + i] = (cc_uint16)(BitmapCol_A(c) << 8 | Near8(c));
		}
}

static void Nug_Bind8(void* t)
{
	CCTexture* tex = (CCTexture*)t;

	curTex8 = tex ? (cc_uint16*)(tex->pixels + tex->width * tex->height) : NULL;
}

/* 2D about to be drawn over x, y (its vertices'): the tiles there made
 * 32-bit from the world first, the 2D drawn over them as it was */
static void Nug_Touch2D(const void* vv, int n)
{
	const Vertex* v = (const Vertex*)vv;
	float lx = v[0].x, hx = lx, ly = v[0].y, hy = ly;
	int i, tx0, tx1, ty0, ty1, tx, ty;

	if (!N8 || !frame3d)
		return;
	for (i = 1; i < n; i++) {
		lx = min(lx, v[i].x), hx = max(hx, v[i].x);
		ly = min(ly, v[i].y), hy = max(hy, v[i].y);
	}
	if (hx < 0 || hy < 0 || lx >= full_w || ly >= full_h)
		return;
	tx0 = lx <= 0 ? 0 : (int)lx / TS;
	ty0 = ly <= 0 ? 0 : (int)ly / TS;
	tx1 = hx >= full_w - 1 ? tiles_w - 1 : (int)hx / TS;
	ty1 = hy >= full_h - 1 ? tiles_h - 1 : (int)hy / TS;
	for (ty = ty0; ty <= ty1; ty++)
		for (tx = tx0; tx <= tx1; tx++) {
			cc_uint8* f = tile_fill + ty * tiles_w + tx;
			int x, y, xe = min((tx + 1) * TS, full_w), ye = min((ty + 1) * TS, full_h);

			if (*f)
				continue;
			*f = 1;
			for (y = ty * TS; y < ye; y++) {
				BitmapCol* d = full_color + y * full_stride;
				const cc_uint8* sr = low8 + min(y >> low_sh, low_h - 1) * low8s;

				for (x = tx * TS; x < xe; x++)
					d[x] = pal32[sr[min(x >> low_sh, low_w - 1)]];
			}
		}
	any_tile = true;
}

/* row y of the frame, x0 to x0 + w, as palette indices into out: the
 * world's bytes made twice as wide, the 2D's tiles theirs (0: none this
 * frame, the window's 32-bit picture then, all of it) */
int Nug_Row8(int y, int x0, int w, cc_uint8* out)
{
	const cc_uint8 *sr, *tf;
	int x = x0, xe = x0 + w;

	if (!N8 || !frame3d || y >= full_h)
		return 0;
	sr = low8 + min(y >> low_sh, low_h - 1) * low8s;
	tf = tile_fill + (y / TS) * tiles_w;
	if (low_sh != 1) {		/* (Fast's and Columns' 4 x 4: a byte to a long) */
		static cc_uint32 rep4[256];
		static const cc_uint8* last_out;
		static int last_y = -2, last_x0, last_w, last_clean, last_frame;
		int clean = 1, i;

		if (!rep4[1])
			for (i = 0; i < 256; i++)
				rep4[i] = i * 0x01010101u;
		if (any_tile)		/* (2D in this row's tiles: built, not copied) */
			for (i = 0; i < tiles_w && clean; i++)
				clean = !tf[i];
		/* (the row before's again: the same world row, no 2D in either) */
		if (clean && last_clean && y == last_y + 1 && (y >> low_sh) == (last_y >> low_sh) &&
		    x0 == last_x0 && w == last_w && last_out && last_frame == nug_frames) {
			Mem_Copy(out, last_out, w);
			last_out = out, last_y = y;
			return 1;
		}
		last_out = out, last_y = y, last_x0 = x0, last_w = w, last_clean = clean;
		last_frame = nug_frames;
		while (x < xe) {
			int seg = min((x / TS + 1) * TS, xe);

			if (any_tile && tf[x / TS]) {
				const BitmapCol* c = full_color + y * full_stride;

				for (; x < seg; x++)
					*out++ = Near8(c[x]);
			} else if (!(x & 3) && !((unsigned long)out & 3) && seg <= (low_w << 2)) {
				const cc_uint8* q = sr + (x >> 2);
				cc_uint32* o = (cc_uint32*)out;

				for (; x + 3 < seg; x += 4)
					*o++ = rep4[*q++];
				out = (cc_uint8*)o;
				for (; x < seg; x++)
					*out++ = sr[min(x >> 2, low_w - 1)];
			} else
				for (; x < seg; x++)
					*out++ = sr[min(x >> low_sh, low_w - 1)];
		}
		return 1;
	}
	while (x < xe) {
		int seg = min((x / TS + 1) * TS, xe);

		if (!(any_tile && tf[x / TS]) && !(x & 3) && !((unsigned long)out & 3)) {
			/* (the world's, tiles of it together: a word of the
			 * world's bytes (8 pixels) to two words, a word aligned
			 * each side -- most of every row) */
			const cc_uint32* q;
			cc_uint32* o = (cc_uint32*)out;

			while (seg < xe && !(any_tile && tf[seg / TS]))
				seg = min(seg + TS, xe);
			seg = min(seg, 2 * low_w) & ~7;
			if (seg > x && !((unsigned long)(sr + (x >> 1)) & 3)) {
				q = (const cc_uint32*)(sr + (x >> 1));
				for (; x < seg; x += 8, o += 2) {
					cc_uint32 s = *q++;	/* a b c d: a a b b, c c d d */

					o[0] = (s & 0xFF000000) | (s >> 8 & 0x00FFFF00) | (s >> 16 & 0xFF);
					o[1] = (s << 16 & 0xFF000000) | (s << 8 & 0x00FFFF00) | (s & 0xFF);
				}
				out = (cc_uint8*)o;
				continue;
			}
			seg = min((x / TS + 1) * TS, xe);
		}
		if (any_tile && tf[x / TS]) {
			const BitmapCol* c = full_color + y * full_stride;

			for (; x < seg; x++)
				*out++ = Near8(c[x]);
		} else if (seg <= 2 * low_w) {
			const cc_uint8* q = sr + (x >> 1);

			if (x & 1)
				*out++ = *q++, x++;
			for (; x + 1 < seg; x += 2, q++)
				out[0] = out[1] = *q, out += 2;
			if (x < seg)
				*out++ = *q, x++;
		} else
			for (; x < seg; x++)
				*out++ = sr[min(x >> 1, low_w - 1)];
	}
	return 1;
}


/* (a menu open: the world behind it the last frame's, not drawn again --
 * Game.c's; false if there's none to keep) */
cc_bool Nug_KeepWorld(void)
{
	if (!N8 || !last3d)
		return false;
	frame3d = true;
	return true;
}

static void Nug_FrameDone(void)
{
	nug_frames++;
	last3d = frame3d;
	if (any_tile)
		Mem_Set(tile_fill, 0, tiles_w * tiles_h);
	frame3d = any_tile = false;
}

/* ---- a quad's corners ---- */

/* (a corner from another's by the edge between: only the axes it moves on) */
static CC_INLINE void Nug_Edge(Vertex* o, const Vertex* v0, float dx, float dy, float dz)
{
	float x = v0->x, y = v0->y, z = v0->z, w = v0->w;

	if (dx != 0) x += dx * _mvp.row1.x, y += dx * _mvp.row1.y, z += dx * _mvp.row1.z, w += dx * _mvp.row1.w;
	if (dy != 0) x += dy * _mvp.row2.x, y += dy * _mvp.row2.y, z += dy * _mvp.row2.z, w += dy * _mvp.row2.w;
	if (dz != 0) x += dz * _mvp.row3.x, y += dz * _mvp.row3.y, z += dz * _mvp.row3.z, w += dz * _mvp.row3.w;
	o->x = x, o->y = y, o->z = z, o->w = w;
}

static CC_INLINE void Nug_UVC(const char* ptr, Vertex* vertex)
{
	if (gfx_format != VERTEX_FORMAT_TEXTURED) {
		const struct VertexColoured* v = (const struct VertexColoured*)ptr;

		vertex->u = 0.0f;
		vertex->v = 0.0f;
		vertex->c = v->Col;
	} else {
		const struct VertexTextured* v = (const struct VertexTextured*)ptr;

		vertex->u = (v->U + texOffsetX);
		vertex->v = (v->V + texOffsetY);
		vertex->c = v->Col;
	}
}

/* ---- the textured span in assembly: depth tested and written, the
 * texel's alpha tested, its index through the light's table -- the
 * world's most. zi in a2 (unsigned: one behind the eye, negative, fails
 * as one further than the depth), v given times the texture's width (its
 * mask the rows'), so a texel's place is v's whole part | u's ---- */
#if defined(__m68k__)
__asm__(
"	.text\n"
"	.even\n"
"	.globl	nug_span8\n"
"	.type	nug_span8,@function\n"
"nug_span8:\n"
"	moveml	%d2-%d7/%a2-%a6,%sp@-\n"
"	moveal	%sp@(48),%a0\n"		/* db */
"	moveal	%sp@(52),%a1\n"		/* cb */
"	movel	%sp@(56),%d6\n"		/* n */
"	moveal	%sp@(60),%a2\n"		/* zi */
"	moveal	%sp@(64),%a3\n"		/* dzi */
"	movel	%sp@(68),%d0\n"		/* ui */
"	movel	%sp@(72),%d1\n"		/* du */
"	movel	%sp@(76),%d2\n"		/* vi, times the width */
"	movel	%sp@(80),%d3\n"		/* dv, so */
"	moveal	%sp@(84),%a4\n"		/* the texels */
"	movel	%sp@(88),%d4\n"		/* u's mask */
"	movel	%sp@(92),%d5\n"		/* v's */
"	moveal	%sp@(96),%a5\n"		/* the light's table */
"	lea	%a0@(0,%d6:l:4),%a6\n"	/* (the end) */
"1:	cmpal	%a0@,%a2\n"
"	bhis	2f\n"				/* (further: not drawn) */
"	movel	%d2,%d6\n"
"	swap	%d6\n"
"	andl	%d5,%d6\n"
"	movel	%d0,%d7\n"
"	swap	%d7\n"
"	andl	%d4,%d7\n"
"	orl	%d7,%d6\n"
"	movew	%a4@(0,%d6:l:2),%d7\n"
"	cmpiw	#0x8000,%d7\n"
"	bcss	2f\n"				/* (alpha under half: not drawn) */
"	movel	%a2,%a0@\n"
"	andiw	#0xff,%d7\n"
"	moveb	%a5@(0,%d7:w),%a1@\n"
"2:	addql	#4,%a0\n"
"	addql	#1,%a1\n"
"	addal	%a3,%a2\n"
"	addl	%d1,%d0\n"
"	addl	%d3,%d2\n"
"	cmpal	%a6,%a0\n"
"	bcss	1b\n"
"	moveml	%sp@+,%d2-%d7/%a2-%a6\n"
"	rts\n"
"	.size	nug_span8,.-nug_span8\n"

"	.globl	nug_tri8\n"
"	.type	nug_tri8,@function\n"
"nug_tri8:\n"
"	moveml	%d2-%d7/%a2-%a6,%sp@-\n"
"	movel	%sp@(48),%sp@-\n"		/* (the struct, at sp@) */
"10:	moveal	%sp@,%a6\n"
"	subql	#1,%a6@\n"
"	bmiw	19f\n"
"	movel	%a6@(20),%d7\n"		/* xs: (xl + 0x7fff) >> 16, 0 at least */
"	addil	#0x7fff,%d7\n"
"	swap	%d7\n"
"	extl	%d7\n"
"	bpls	11f\n"
"	moveq	#0,%d7\n"
"11:	movel	%a6@(28),%d6\n"		/* xe: as, xmax at most */
"	addil	#0x7fff,%d6\n"
"	swap	%d6\n"
"	extl	%d6\n"
"	cmpl	%a6@(88),%d6\n"
"	bles	12f\n"
"	movel	%a6@(88),%d6\n"
"12:	subl	%d7,%d6\n"			/* n */
"	blew	18f\n"
"	addl	%d6,%a6@(92)\n"
"	addql	#1,%a6@(96)\n"
"	moveal	%a6@(4),%a0\n"
"	lea	%a0@(0,%d7:l:4),%a0\n"	/* db + xs */
"	moveal	%a6@(12),%a1\n"
"	addal	%d7,%a1\n"			/* cb + xs */
"	movel	%a6@(40),%d0\n"
"	moveal	%d0,%a3\n"			/* dzi */
"	mulsl	%d7,%d0\n"
"	addl	%a6@(36),%d0\n"
"	moveal	%d0,%a2\n"			/* zi */
"	movel	%a6@(52),%d1\n"		/* du */
"	movel	%d1,%d0\n"
"	mulsl	%d7,%d0\n"
"	addl	%a6@(48),%d0\n"		/* ui */
"	movel	%a6@(64),%d3\n"		/* dv */
"	movel	%d3,%d2\n"
"	mulsl	%d7,%d2\n"
"	addl	%a6@(60),%d2\n"		/* vi */
"	moveal	%a6@(72),%a4\n"
"	movel	%a6@(76),%d4\n"
"	movel	%a6@(80),%d5\n"
"	moveal	%a6@(84),%a5\n"
"	lea	%a0@(0,%d6:l:4),%a6\n"	/* (the end) */
"1:	cmpal	%a0@,%a2\n"
"	bhis	2f\n"
"	movel	%d2,%d6\n"
"	swap	%d6\n"
"	andl	%d5,%d6\n"
"	movel	%d0,%d7\n"
"	swap	%d7\n"
"	andl	%d4,%d7\n"
"	orl	%d7,%d6\n"
"	movew	%a4@(0,%d6:l:2),%d7\n"
"	cmpiw	#0x8000,%d7\n"
"	bcss	2f\n"
"	movel	%a2,%a0@\n"
"	andiw	#0xff,%d7\n"
"	moveb	%a5@(0,%d7:w),%a1@\n"
"2:	addql	#4,%a0\n"
"	addql	#1,%a1\n"
"	addal	%a3,%a2\n"
"	addl	%d1,%d0\n"
"	addl	%d3,%d2\n"
"	cmpal	%a6,%a0\n"
"	bcss	1b\n"
"	moveal	%sp@,%a6\n"
"18:	movel	%a6@(8),%d0\n"		/* the next row */
"	addl	%d0,%a6@(4)\n"
"	movel	%a6@(16),%d0\n"
"	addl	%d0,%a6@(12)\n"
"	movel	%a6@(24),%d0\n"
"	addl	%d0,%a6@(20)\n"
"	movel	%a6@(32),%d0\n"
"	addl	%d0,%a6@(28)\n"
"	movel	%a6@(44),%d0\n"
"	addl	%d0,%a6@(36)\n"
"	movel	%a6@(56),%d0\n"
"	addl	%d0,%a6@(48)\n"
"	movel	%a6@(68),%d0\n"
"	addl	%d0,%a6@(60)\n"
"	braw	10b\n"
"19:	addql	#4,%sp\n"
"	moveml	%sp@+,%d2-%d7/%a2-%a6\n"
"	rts\n"
"	.size	nug_tri8,.-nug_tri8\n");
#elif defined(__powerpc__)
/*
 * The PowerPC 601's (the Color Classic's upgrade card), made for it: every
 * value in a register, two pixels a turn of the loop (its pointers' adds
 * and the bdnz once for the two), each compare a few instructions before
 * its branch (the 601 waits on the CR). A pixel: its depth loaded and
 * compared unsigned; the texel's place from u and v as they are -- the
 * masks made 16.16's whole parts at the start, ANDed, ORed, shifted to the
 * halfword's (4, not 6); the alpha compared (not when the alpha test is off:
 * the map's sides and edge, the C's loop before); the depth and the light's
 * index stored. wmask's top bit set: no alpha test. The masks' whole parts
 * must fit 16 bits (the C's test). SVR4's calling: r3-r10, then 8(r1) on;
 * r14-r31 and cr2-cr4 kept.
 *
 *   nug_span8: r3 db  r4 cb  r27 n  r6 zi  r7 dzi  r8 ui  r9 du  r10 vi
 *              r11 dv  r12 tex  r29 wmask<<16  r30 vmask<<16  r31 shade
 *   (a pixel's scratch r0, r28, r5; cr5.lt: no alpha test)
 */
#define PPC_ALPHA(L) \
"	cmplwi	0,0x8000\n" \
"	blt	" #L "f\n"		/* (alpha under half: not drawn) */
#define PPC_PIX(dz, du, dv, od, oc, L, alpha) \
"	lwz	0," #od "(3)\n"		/* the depth there */ \
"	cmplw	6,0\n"			/* (unsigned: behind the eye fails) */ \
"	bgt	" #L "f\n"		/* (failed: 7 instructions, half the pixels) */ \
"	and	28,8,29\n"		/* u's whole part, at 16 */ \
"	and	5,10,30\n"		/* v's (times the width) */ \
"	or	28,28,5\n" \
"	srwi	28,28,15\n"		/* the halfword's place */ \
"	lhzx	0,12,28\n"		/* alpha << 8 | index */ \
alpha \
"	clrlwi	0,0,24\n" \
"	lbzx	0,31,0\n"		/* through the light's table */ \
"	stw	6," #od "(3)\n" \
"	stb	0," #oc "(4)\n" \
#L ":	add	6,6," #dz "\n" \
"	add	8,8," #du "\n" \
"	add	10,10," #dv "\n"
/* (n in N: one pixel if it's odd, then two a turn) */
#define PPC_SPAN(N, dz, du, dv, alpha3, alpha4, alpha6) \
"	andi.	28," #N ",1\n" \
"	srwi	" #N "," #N ",1\n" \
"	beq	5f\n" \
PPC_PIX(dz, du, dv, 0, 0, 6, alpha6) \
"	addi	3,3,4\n" \
"	addi	4,4,1\n" \
"5:	cmpwi	" #N ",0\n" \
"	beq	7f\n" \
"	mtctr	" #N "\n" \
"8:\n" \
PPC_PIX(dz, du, dv, 0, 0, 3, alpha3) \
PPC_PIX(dz, du, dv, 4, 1, 4, alpha4) \
"	addi	3,3,8\n" \
"	addi	4,4,2\n" \
"	bdnz	8b\n" \
"7:\n"

__asm__(
"	.text\n"
"	.align	2\n"
"	.globl	nug_span8\n"
"	.type	nug_span8,@function\n"
"nug_span8:\n"
"	cmpwi	5,0\n"
"	blelr\n"
"	stwu	1,-32(1)\n"
"	stw	27,12(1)\n"
"	stw	28,16(1)\n"
"	stw	29,20(1)\n"
"	stw	30,24(1)\n"
"	stw	31,28(1)\n"
"	mr	27,5\n"			/* n */
"	lwz	11,40(1)\n"		/* dv (the caller's 8(r1)) */
"	lwz	12,44(1)\n"		/* the texels */
"	lwz	29,48(1)\n"		/* u's mask (its top bit: no alpha test) */
"	lwz	30,52(1)\n"		/* v's */
"	lwz	31,56(1)\n"		/* the light's table */
"	cmpwi	5,29,0\n"
"	slwi	29,29,16\n"
"	slwi	30,30,16\n"
"	bc	12,20,9f\n"		/* (cr5.lt: no alpha test) */
PPC_SPAN(27, 7, 9, 11, PPC_ALPHA(3), PPC_ALPHA(4), PPC_ALPHA(6))
"	b	20f\n"
"9:\n"
PPC_SPAN(27, 7, 9, 11, "", "", "")
"20:	lwz	27,12(1)\n"
"	lwz	28,16(1)\n"
"	lwz	29,20(1)\n"
"	lwz	30,24(1)\n"
"	lwz	31,28(1)\n"
"	addi	1,1,32\n"
"	blr\n"
"	.size	nug_span8,.-nug_span8\n"

/* nug_tri8: r3 the struct (its offsets above), kept in r27; each row's xs,
 * xe, its span as nug_span8's, then the edges and bases stepped -- all in
 * registers, the steps loaded (not stored back till the end):
 *   r14 xl  r15 xr  r16 db  r17 cb  r18 zb  r19 ub  r20 vb  r21 rows
 *   r22 xmax  r23 zx  r24 ux  r25 vx  r26 pixels  r9 rows drawn
 *   a row's: r3 db  r4 cb  r7 n  r6 zi  r8 ui  r10 vi */
"	.globl	nug_tri8\n"
"	.type	nug_tri8,@function\n"
"nug_tri8:\n"
"	stwu	1,-96(1)\n"
"	stmw	14,16(1)\n"			/* r14-r31 */
"	mr	27,3\n"
"	lwz	12,72(27)\n"			/* the texels */
"	lwz	29,76(27)\n"			/* u's mask, its flag */
"	lwz	30,80(27)\n"			/* v's */
"	lwz	31,84(27)\n"			/* the light's table */
"	cmpwi	5,29,0\n"
"	slwi	29,29,16\n"
"	slwi	30,30,16\n"
"	lwz	21,0(27)\n"
"	lwz	14,20(27)\n"
"	lwz	15,28(27)\n"
"	lwz	16,4(27)\n"
"	lwz	17,12(27)\n"
"	lwz	18,36(27)\n"
"	lwz	19,48(27)\n"
"	lwz	20,60(27)\n"
"	lwz	22,88(27)\n"
"	lwz	23,40(27)\n"
"	lwz	24,52(27)\n"
"	lwz	25,64(27)\n"
"	li	26,0\n"
"	li	9,0\n"
"10:	addic.	21,21,-1\n"			/* rows less one: none left? */
"	blt	19f\n"
"	addi	3,14,0x7fff\n"			/* xs: (xl + 0x7fff) >> 16, 0 at least */
"	addi	7,15,0x7fff\n"			/* xe: so, xmax at most */
"	srawi	3,3,16\n"
"	srawi	7,7,16\n"
"	srawi	0,3,31\n"
"	cmpw	7,22\n"
"	andc	3,3,0\n"
"	ble	11f\n"
"	mr	7,22\n"
"11:	subf.	7,3,7\n"			/* n */
"	ble	18f\n"
"	mullw	6,23,3\n"			/* zi: zb + zx * xs */
"	mullw	8,24,3\n"			/* ui */
"	mullw	10,25,3\n"			/* vi */
"	add	26,26,7\n"			/* (counted) */
"	addi	9,9,1\n"
"	add	4,17,3\n"			/* cb + xs */
"	slwi	3,3,2\n"
"	add	3,16,3\n"			/* db + xs */
"	add	6,6,18\n"
"	add	8,8,19\n"
"	add	10,10,20\n"
"	bc	12,20,12f\n"			/* (cr5.lt: no alpha test) */
PPC_SPAN(7, 23, 24, 25, PPC_ALPHA(3), PPC_ALPHA(4), PPC_ALPHA(6))
"	b	18f\n"
"12:\n"
PPC_SPAN(7, 23, 24, 25, "", "", "")
"18:	lwz	0,24(27)\n"			/* the next row */
"	lwz	11,32(27)\n"
"	lwz	28,8(27)\n"
"	lwz	5,16(27)\n"
"	add	14,14,0\n"
"	add	15,15,11\n"
"	add	16,16,28\n"
"	add	17,17,5\n"
"	lwz	0,44(27)\n"
"	lwz	11,56(27)\n"
"	lwz	28,68(27)\n"
"	add	18,18,0\n"
"	add	19,19,11\n"
"	add	20,20,28\n"
"	b	10b\n"
"19:	stw	14,20(27)\n"			/* (where it got to: the C's next) */
"	stw	15,28(27)\n"
"	stw	16,4(27)\n"
"	stw	17,12(27)\n"
"	stw	18,36(27)\n"
"	stw	19,48(27)\n"
"	stw	20,60(27)\n"
"	lwz	0,92(27)\n"
"	add	0,0,26\n"
"	stw	0,92(27)\n"
"	lwz	0,96(27)\n"
"	add	0,0,9\n"
"	stw	0,96(27)\n"
"	li	0,0\n"
"	stw	0,0(27)\n"
"	lmw	14,16(1)\n"
"	addi	1,1,96\n"
"	blr\n"
"	.size	nug_tri8,.-nug_tri8\n");
#undef PPC_ALPHA
#undef PPC_PIX
#undef PPC_SPAN
#else
#error "nug_span8, nug_tri8: the 68k's or the PowerPC's"
#endif


/* (the game's viewport and scissor: the window's; the 3D's halved) */
static void Nug_Viewport(int w, int h)
{
	full_vphw = w / 2.0f;
	full_vphh = h / 2.0f;
	nug_mode = -1;
	Nug_SetMode(gfx_rendering2D);
}

static void Nug_Scissor(int x, int y, int w, int h)
{
	full_maxX = x + w - 1;
	full_maxY = y + h - 1;
	nug_mode = -1;
	Nug_SetMode(gfx_rendering2D);
}

static void Nug_ClearDepth(void)
{
	Nug_Fill32(low_depth, 0x7fffffff, (unsigned long)low_w * low_h * 4);
}

/* ---- the vertex color's multiply: tables, kept for a few colors ---- */

#define NCT 16
static struct {
	PackedCol col;
	unsigned age;
	cc_uint32 r[256], g[256], b[256];	/* (the channel times the color's, in place) */
	cc_uint8 s8[256];			/* (an index lit so: the nearest's) */
} ctab[NCT];
static unsigned ctab_age;

static int Nug_ColorTable(PackedCol col)
{
	static int last;
	int i, best = 0, k;

	if (ctab[last].age && ctab[last].col == col) {	/* (most often: the one before's) */
		ctab[last].age = ++ctab_age;
		return last;
	}
	for (i = 0; i < NCT; i++)
		if (ctab[i].age && ctab[i].col == col) {
			ctab[i].age = ++ctab_age;
			return last = i;
		}
	for (i = 1; i < NCT; i++)
		if (ctab[i].age < ctab[best].age)
			best = i;
	{
		int cr = PackedCol_R(col), cg = PackedCol_G(col), cb = PackedCol_B(col);

		for (k = 0; k < 256; k++) {
			ctab[best].r[k] = (cc_uint32)((k * cr) >> 8) << BITMAPCOLOR_R_SHIFT;
			ctab[best].g[k] = (cc_uint32)((k * cg) >> 8) << BITMAPCOLOR_G_SHIFT;
			ctab[best].b[k] = (cc_uint32)((k * cb) >> 8) << BITMAPCOLOR_B_SHIFT;
		}
		if (nug_color8)
			for (k = 0; k < 256; k++) {
				BitmapCol p = pal32[k];

				ctab[best].s8[k] = Near8(BitmapCol_Make(BitmapCol_R(p) * cr >> 8, BitmapCol_G(p) * cg >> 8,
									BitmapCol_B(p) * cb >> 8, 0xFF));
			}
	}
	ctab[best].col = col;
	ctab[best].age = ++ctab_age;
	return last = best;
}

/* ---- triangles ---- */

#if defined(__powerpc__)	/* (the perspective's divide each SUB pixels, SUB 1 << SUBSH:
				 * the 601's divide and its float-to-int dear, 32 -- the
				 * error at the world's half size under a texel) */
#define SUBSH	5
#else
#define SUBSH	4
#endif
#define SUB	(1 << SUBSH)
#define ZONE	16777216.0f	/* (z, 0..1, to the depth buffer's integers) */

/* (a float to the nearest int: fmove.l as the FPU's mode has it, nearest --
 * C's (int) truncates, and gcc does that on the 68040 (no fintrz there) by
 * changing the FPCR's mode and back each time: slow, dozens a triangle) */
static CC_INLINE int RInt(float f)
{
#if defined(__powerpc__)	/* (fctiw: the FPSCR's mode, nearest; its word out
				 * through memory -- the 601 has no stfiwx) */
	union { double d; int i[2]; } u;

	__asm__("fctiw %0,%1" : "=f"(u.d) : "f"(f));
	return u.i[1];
#else
	int i;

	__asm__("fmove.l %1,%0" : "=d"(i) : "f"(f));
	return i;
#endif
}

static CC_INLINE int ICeil(float f)
{
#if defined(__powerpc__)
	/* (the 601: f rounded in the float itself, 1.5 * 2^23 added and taken
	 * away, compared -- not the int made a float again, through memory
	 * (no fcfid); |f| under 2^22, beyond that f's whole near enough) */
	float r = (f + 12582912.0f) - 12582912.0f;

	return RInt(f) + (r < f);
#else
	int i = RInt(f);

	return i < f ? i + 1 : i;
#endif
}

#define FX(f)	RInt((f) * 65536.0f)	/* (16.16) */

/* (an edge's slope for 16.16: one steeper than this covers a row at most,
 * never stepped -- kept from overflowing) */
static CC_INLINE float SlopeClamp(float s)
{
	return s > 16384.0f ? 16384.0f : s < -16384.0f ? -16384.0f : s;
}

/* one row's pixels, xs to xe: depth, the texel, the color (each mode's) */
static CC_INLINE void Span(int* db, BitmapCol* cb, int x, int xe, int zi, int dzi,
			   int ui, int du, int vi, int dv, int mode, int ct, int texShift,
			   BitmapCol flat, int A, PackedCol color)
{
	if (mode <= 1 || mode == 5) {	/* (no texture: depth, a color) */
		for (; x < xe; x++, zi += dzi) {
			if (gfx_depthTest && (zi < 0 || zi > db[x]))
				continue;
			if (gfx_depthWrite)
				db[x] = zi;
			if (mode == 1)
				cb[x] = flat;
			else if (mode == 5) {
				BitmapCol dst = cb[x];
				int dR = BitmapCol_R(dst), dG = BitmapCol_G(dst), dB = BitmapCol_B(dst);

				cb[x] = BitmapCol_Make(dR + ((A * (BitmapCol_R(flat) - dR)) >> 8),
						       dG + ((A * (BitmapCol_G(flat) - dG)) >> 8),
						       dB + ((A * (BitmapCol_B(flat) - dB)) >> 8), 0xFF);
			}
		}
		return;
	}
	for (; x < xe; x++, zi += dzi, ui += du, vi += dv) {
		BitmapCol tc;
		cc_uint32 out;

		if (gfx_depthTest && (zi < 0 || zi > db[x]))
			continue;
		tc = curTexPixels[(((vi >> 16) & texHeightMask) << texShift) | ((ui >> 16) & texWidthMask)];
		if (gfx_alphaTest && BitmapCol_A(tc) < 0x80)
			continue;
		if (mode == 3)
			out = tc | BITMAPCOLOR_A_MASK;
		else if (mode == 2)
			out = ctab[ct].r[BitmapCol_R(tc)] | ctab[ct].g[BitmapCol_G(tc)] |
			      ctab[ct].b[BitmapCol_B(tc)] | BITMAPCOLOR_A_MASK;
		else {	/* (blended: the water's) */
			BitmapCol dst = cb[x];
			int a = PackedCol_A(color) * BitmapCol_A(tc) >> 8;
			int R = PackedCol_R(color) * BitmapCol_R(tc) >> 8;
			int G = PackedCol_G(color) * BitmapCol_G(tc) >> 8;
			int B = PackedCol_B(color) * BitmapCol_B(tc) >> 8;
			int dR = BitmapCol_R(dst), dG = BitmapCol_G(dst), dB = BitmapCol_B(dst);

			out = BitmapCol_Make(dR + ((a * (R - dR)) >> 8),
					     dG + ((a * (G - dG)) >> 8),
					     dB + ((a * (B - dB)) >> 8), 0xFF);
		}
		if (gfx_depthWrite)
			db[x] = zi;
		cb[x] = out;
	}
}

/* one row's pixels, as Span's, a byte a pixel (the 8-bit world's) */
static CC_INLINE void Span8(int* db, cc_uint8* cb, int x, int xe, int zi, int dzi,
			    int ui, int du, int vi, int dv, int mode, const cc_uint8* s8, int texShift,
			    cc_uint8 flat8, BitmapCol flat, int A, PackedCol color)
{
	if (x >= xe)
		return;
	if (mode <= 1 || mode == 5) {
		nug_cnt[NUG_CNT_CFLAT] += xe - x;
		for (; x < xe; x++, zi += dzi) {
			if (gfx_depthTest && (zi < 0 || zi > db[x]))
				continue;
			if (gfx_depthWrite)
				db[x] = zi;
			if (mode == 1)
				cb[x] = flat8;
			else if (mode == 5) {
				BitmapCol dst = pal32[cb[x]];
				int dR = BitmapCol_R(dst), dG = BitmapCol_G(dst), dB = BitmapCol_B(dst);

				cb[x] = Near8(BitmapCol_Make(dR + ((A * (BitmapCol_R(flat) - dR)) >> 8),
							     dG + ((A * (BitmapCol_G(flat) - dG)) >> 8),
							     dB + ((A * (BitmapCol_B(flat) - dB)) >> 8), 0xFF));
			}
		}
		return;
	}
	if (mode != 4 && gfx_depthTest && gfx_depthWrite && ASM_ALPHA_OK) {
		nug_span8(db + x, cb + x, xe - x, zi, dzi, ui, du, (int)((unsigned)vi << texShift),
			  (int)((unsigned)dv << texShift), curTex8, ASM_WMASK, texHeightMask << texShift,
			  mode == 3 ? id8 : s8);
		return;
	}
	nug_cnt[NUG_CNT_CTEX] += xe - x;
	for (; x < xe; x++, zi += dzi, ui += du, vi += dv) {
		cc_uint16 t;

		if (gfx_depthTest && (zi < 0 || zi > db[x]))
			continue;
		t = curTex8[(((vi >> 16) & texHeightMask) << texShift) | ((ui >> 16) & texWidthMask)];
		if (gfx_alphaTest && t < 0x8000)
			continue;
		if (mode == 3)
			cb[x] = (cc_uint8)t;
		else if (mode == 2)
			cb[x] = s8[t & 0xFF];
		else {	/* (blended: the water's) */
			BitmapCol tc = pal32[t & 0xFF], dst = pal32[cb[x]];
			int a = PackedCol_A(color) * (t >> 8) >> 8;
			int R = PackedCol_R(color) * BitmapCol_R(tc) >> 8;
			int G = PackedCol_G(color) * BitmapCol_G(tc) >> 8;
			int B = PackedCol_B(color) * BitmapCol_B(tc) >> 8;
			int dR = BitmapCol_R(dst), dG = BitmapCol_G(dst), dB = BitmapCol_B(dst);

			cb[x] = Near8(BitmapCol_Make(dR + ((a * (R - dR)) >> 8), dG + ((a * (G - dG)) >> 8),
						     dB + ((a * (B - dB)) >> 8), 0xFF));
		}
		if (gfx_depthWrite)
			db[x] = zi;
	}
}

static CC_INLINE int ZFix(float z)
{
	if (z <= 0)
		return z < 0 ? -1 : 0;
	if (z >= 127.0f)
		return 0x7ffffffe;
	return RInt(z * ZONE);
}

#define FXMAX	1.5e9f		/* (what a 16.16 or a depth may reach, with room) */
#define FXOK(base, gx, gy) \
	(__builtin_fabsf(base) < FXMAX && __builtin_fabsf(gx) * 1024.0f < FXMAX && __builtin_fabsf(gy) * 1024.0f < FXMAX)

/* (a section of a polygon's rows: between two corners' heights, the same
 * two edges left and right -- their x at the first row's middle, a row's
 * change) */
struct Nug_Sec { int r0, r1; float xl, sl, xr, sr; };

/* the rows of convex P (n corners) from ys to ye, by sections: the two
 * chains of edges down from the top corner to the bottom one, walked
 * together, a section each time either turns a corner (ry: each corner's
 * first row below it) -- each edge's slope once */
static CC_INLINE float Nug_Slope(Vertex** P, int a, int b)
{
	float dy = P[b]->y - P[a]->y;

	return dy > 0 ? (P[b]->x - P[a]->x) / dy : 0;
}

static int Nug_Sections(Vertex** P, const int* ry, int n, int ys, int ye, struct Nug_Sec* S)
{
	int top = 0, bot = 0, i, a0, a1, b0, b1, cur, ns = 0, swap = -1;
	float sa, sb;

	for (i = 1; i < n; i++) {
		if (P[i]->y < P[top]->y) top = i;
		if (P[i]->y >= P[bot]->y) bot = i;
	}
	if (top == bot)
		return 0;
	a0 = b0 = top;
	a1 = top + 1 < n ? top + 1 : 0;	/* (one chain forward round it, the other back) */
	b1 = top ? top - 1 : n - 1;
	sa = Nug_Slope(P, a0, a1), sb = Nug_Slope(P, b0, b1);
	cur = ry[top];
	for (;;) {
		int end = ry[a1] < ry[b1] ? ry[a1] : ry[b1];

		if (end > ye)
			end = ye;
		if (end > cur && end > ys) {
			int r0 = cur < ys ? ys : cur;
			float py = r0 + 0.5f;
			float xa = P[a0]->x + sa * (py - P[a0]->y), xb = P[b0]->x + sb * (py - P[b0]->y);

			if (swap < 0) {	/* (which is left: at this first section's middle) */
				float m = (end - r0) * 0.5f;

				swap = xa + sa * m > xb + sb * m;
			}
			S[ns].r0 = r0, S[ns].r1 = end;
			if (swap)
				S[ns].xl = xb, S[ns].sl = sb, S[ns].xr = xa, S[ns].sr = sa;
			else
				S[ns].xl = xa, S[ns].sl = sa, S[ns].xr = xb, S[ns].sr = sb;
			ns++;
		}
		if (end >= ye)
			break;
		if (end > cur)
			cur = end;
		if (ry[a1] <= cur) {	/* (a corner turned: the next edge) */
			if (a1 == bot)
				break;
			a0 = a1, a1 = a1 + 1 < n ? a1 + 1 : 0;
			sa = Nug_Slope(P, a0, a1);
		}
		if (ry[b1] <= cur) {
			if (b1 == bot)
				break;
			b0 = b1, b1 = b1 ? b1 - 1 : n - 1;
			sb = Nug_Slope(P, b0, b1);
		}
	}
	return ns;
}

/* A convex polygon's pixels: a triangle, or a quad's four corners whole
 * (a block's face: one setup, its rows once, not two triangles' --
 * the most of a frame's work after the pixels, more on the 601). P's
 * corners the screen's (ViewportVertex3D's), in order round it, area's
 * sign the facing. A quad's planes by its diagonals, its middle the
 * values' average: exact where the value is flat over the screen (the
 * depth; the perspective's u/w, v/w, 1/w), the straight u and v's error
 * shared by its corners -- and the same both sides of the diagonal. */
static int tex_w = -1, tex_h, tex_shift;	/* (DrawPoly3D's: the texture's size last seen) */
static float tex_wf, tex_hf;

static void DrawPoly3D(Vertex** P, int n)
{
	Vertex* V0 = P[0];
	float ax, ay, bx, by, area;
	float X0, Y0;			/* (the planes' place: V0's, or the quad's middle) */
	float inv;
	float dwdx, dwdy, dzdx, dzdy, dudx, dudy, dvdx, dvdy;
	float Zr, Ur, Vr;
	float u[4], v[4];
	int i, ys, ye, y, mode, texShift, A = 255, ns, si;
	PackedCol color = V0->c;
	cc_uint32 flat = 0;
	int ct = -1;
	cc_bool n8 = N8 && nug_mode == 0;
	cc_uint8 flat8 = 0;
	const cc_uint8* s8 = id8;
	struct Nug_Sec S[3];
	float lx, hx, ly, hy;
	int ry[4];

	nug_cnt[NUG_CNT_TRIS]++;
	if (n == 3)
		ax = P[1]->x - V0->x, ay = P[1]->y - V0->y, bx = P[2]->x - V0->x, by = P[2]->y - V0->y;
	else
		ax = P[2]->x - V0->x, ay = P[2]->y - V0->y, bx = P[3]->x - P[1]->x, by = P[3]->y - P[1]->y;
	area = ax * by - ay * bx;
	if (area == 0 || (faceCulling && area < 0)) {
		nug_cnt[NUG_CNT_CULLED]++;
		return;
	}
	lx = hx = V0->x, ly = hy = V0->y;
	for (i = 0; i < n; i++) {
		if (P[i]->w <= 0)
			return;
		lx = min(lx, P[i]->x), hx = max(hx, P[i]->x);
		ly = min(ly, P[i]->y), hy = max(hy, P[i]->y);
	}
	/* (off the screen, or between pixels' middles: nothing -- before the
	 * planes' work, most at this size) */
	if (hx < 0.5f || ly > fb_maxY + 0.5f || hy < 0.5f || lx > fb_maxX + 0.5f)
		return;
	ys = ye = ry[0] = ICeil(V0->y - 0.5f);	/* (each corner's first row below it) */
	for (i = 1; i < n; i++) {
		ry[i] = ICeil(P[i]->y - 0.5f);
		ys = ry[i] < ys ? ry[i] : ys;
		ye = ry[i] > ye ? ry[i] : ye;
	}
	if (ys >= ye || ICeil(lx - 0.5f) >= ICeil(hx - 0.5f)) {
		nug_cnt[NUG_CNT_TINY]++;
		return;
	}
	nug_cnt[NUG_CNT_DRAWN]++;

	/* the planes: each value's change a pixel across, a pixel down, and
	 * its value at X0, Y0 */
	inv = 1.0f / area;
	if (curTexWidth != tex_w || curTexHeight != tex_h) {	/* (the bound texture's size: floats, its shift) */
		tex_w = curTexWidth, tex_h = curTexHeight;
		tex_wf = (float)tex_w, tex_hf = (float)tex_h;
		for (tex_shift = 0; (1 << tex_shift) < tex_w; tex_shift++)
			;
	}
	texShift = tex_shift;
	for (i = 0; i < n; i++)
		u[i] = P[i]->u * tex_wf, v[i] = P[i]->v * tex_hf;
	if (n == 3)
		X0 = V0->x, Y0 = V0->y;
	else
		X0 = (V0->x + P[1]->x + P[2]->x + P[3]->x) * 0.25f, Y0 = (V0->y + P[1]->y + P[2]->y + P[3]->y) * 0.25f;
	/* (a's change fa, b's fb: f's gradient) */
#define GRAD2(fa, fb, ddx, ddy) \
	(ddx = ((fa) * by - (fb) * ay) * inv, ddy = ((fb) * ax - (fa) * bx) * inv)
#define GRAD(F, ddx, ddy, fr) do { \
	if (n == 3) { \
		GRAD2(F(1) - F(0), F(2) - F(0), ddx, ddy); \
		fr = F(0); \
	} else { \
		GRAD2(F(2) - F(0), F(3) - F(1), ddx, ddy); \
		fr = (F(0) + F(1) + F(2) + F(3)) * 0.25f; \
	} } while (0)
#define FZ(i)	(P[i]->z)
#define FU(i)	(u[i])
#define FV(i)	(v[i])
	GRAD(FZ, dzdx, dzdy, Zr);

	/* what each pixel is: 0 depth only, 1 flat color, 5 flat blended, 2
	 * textured, 3 textured white (the texel as it is), 4 textured blended */
	if (!colWrite)
		mode = 0;
	else if (!use_texturing || texSinglePixel)
		mode = gfx_alphaBlend ? 5 : 1;
	else if (gfx_alphaBlend)
		mode = 4;
	else
		mode = (color | 0xFF000000) == 0xFFFFFFFF ? 3 : 2;
	if (!use_texturing || texSinglePixel) {
		int R = PackedCol_R(color), G = PackedCol_G(color), B = PackedCol_B(color);

		A = PackedCol_A(color);
		if (use_texturing) {	/* (one texel: its color, as theirs) */
			float rawY = min(v[0], v[1]);
			BitmapCol tc = curTexPixels[(RInt(rawY + 0.01f - 0.5f) & texHeightMask) * curTexWidth];

			R = R * BitmapCol_R(tc) >> 8, G = G * BitmapCol_G(tc) >> 8;
			B = B * BitmapCol_B(tc) >> 8, A = A * BitmapCol_A(tc) >> 8;
		}
		if (gfx_alphaTest && A < 0x80)
			return;
		flat = BitmapCol_Make(R, G, B, 0xFF);
	} else if (mode == 2)
		ct = Nug_ColorTable(color);
	if (n8) {
		flat8 = Near8(flat);
		if (ct >= 0)
			s8 = ctab[ct].s8;
		if (mode >= 2 && mode <= 4 && !curTex8)
			return;
	}
	/* (a row's pixels, the 8-bit world's or the 32-bit's) */
#define SPAN(y_, x_, xe_, zi_, dzi_, ui_, du_, vi_, dv_) \
	(n8 ? Span8(low_depth + (y_) * db_stride, low8 + (y_) * low8s, x_, xe_, zi_, dzi_, ui_, du_, vi_, dv_, \
		    mode, s8, texShift, flat8, flat, A, color) \
	    : Span(low_depth + (y_) * db_stride, colorBuffer + (y_) * cb_stride, x_, xe_, zi_, dzi_, ui_, du_, \
		   vi_, dv_, mode, ct, texShift, flat, A, color))

	if (ys < 0)
		ys = 0;
	if (ye > fb_maxY + 1)
		ye = fb_maxY + 1;
	ns = Nug_Sections(P, ry, n, ys, ye, S);
	if (!ns)
		return;
	ys = S[0].r0, ye = S[ns - 1].r1;

	/* Most at this size are a few pixels, far off: the texture's place
	 * straight across (affine), not divided for the perspective -- its
	 * error under a pixel when the depth hardly changes over it, or it's
	 * small. Then every row's in integers: the edges, the depth, the
	 * texel stepped, no float. */
	{
		float wl = V0->w, wh = V0->w;
		float ext = max(hy - ly, hx - lx);
		cc_bool flatOnly = mode <= 1 || mode == 5;

		for (i = 1; i < n; i++)
			wl = min(wl, P[i]->w), wh = max(wh, P[i]->w);
		/* (the 601: more of them so, into its assembly -- near walls'
		 * textures a little less exact, 42% of the pixels the C's
		 * perspective before) */
#if defined(__powerpc__)
		if (flatOnly || wh <= wl * 1.3f || ext <= 10.0f) {
#else
		if (flatOnly || wh <= wl * 1.15f || ext <= 6.0f) {
#endif
			float py0 = ys + 0.5f, rx = 0.5f - X0, ry = py0 - Y0;
			float zbf = (Zr + dzdx * rx + dzdy * ry) * ZONE;
			float dUdx = 0, dUdy = 0, dVdx = 0, dVdy = 0, ubf = 0, vbf = 0;
			cc_bool ok = FXOK(zbf, dzdx * ZONE, dzdy * ZONE);

			if (!flatOnly) {
				GRAD(FU, dUdx, dUdy, Ur);
				GRAD(FV, dVdx, dVdy, Vr);
				ubf = (Ur + dUdx * rx + dUdy * ry) * 65536.0f;
				vbf = (Vr + dVdx * rx + dVdy * ry) * 65536.0f;
				ok = ok && FXOK(ubf, dUdx * 65536.0f, dUdy * 65536.0f) &&
				     FXOK(vbf, dVdx * 65536.0f, dVdy * 65536.0f);
			}
			if (ok) {
				int zb = RInt(zbf), zx = RInt(dzdx * ZONE), zy = RInt(dzdy * ZONE);
				int ub = RInt(ubf), ux = FX(dUdx), uy = FX(dUdy);
				int vb = RInt(vbf), vx = FX(dVdx), vy = FX(dVdy);

				if (n8 && (mode == 2 || mode == 3) && gfx_depthTest && gfx_depthWrite && ASM_ALPHA_OK) {
					struct Nug_Tri8 T;

					T.db = low_depth + ys * db_stride, T.dbs = db_stride * 4;
					T.cb = low8 + ys * low8s, T.cbs = low8s;
					T.zb = zb, T.zx = zx, T.zy = zy;
					T.ub = ub, T.ux = ux, T.uy = uy;
					T.vb = (int)((unsigned)vb << texShift), T.vx = (int)((unsigned)vx << texShift);
					T.vy = (int)((unsigned)vy << texShift);
					T.tex = curTex8, T.wmask = ASM_WMASK, T.vmask = texHeightMask << texShift;
					T.shade = mode == 3 ? id8 : s8;
					T.xmax = fb_maxX + 1;
					T.pixels = T.nrows = 0;
					for (si = 0; si < ns; si++) {	/* (each section's rows, the edges its) */
						T.xl = FX(S[si].xl), T.xls = FX(SlopeClamp(S[si].sl));
						T.xr = FX(S[si].xr), T.xrs = FX(SlopeClamp(S[si].sr));
						T.rows = S[si].r1 - S[si].r0;
						nug_tri8(&T);
					}
					nug_cnt[NUG_CNT_ROWS] += T.nrows;
					nug_cnt[NUG_CNT_PIXELS] += T.pixels;
					nug_cnt[NUG_CNT_AFFINE]++;
					return;
				}
				for (si = 0; si < ns; si++) {
					int la = FX(S[si].xl), lstep = FX(SlopeClamp(S[si].sl));
					int ra = FX(S[si].xr), rstep = FX(SlopeClamp(S[si].sr));

					for (y = S[si].r0; y < S[si].r1; y++, la += lstep, ra += rstep, zb += zy, ub += uy, vb += vy) {
						int xs = (la + 0x7FFF) >> 16;	/* (ceil(x - 0.5)) */
						int xe = (ra + 0x7FFF) >> 16;

						if (xs < 0)
							xs = 0;
						if (xe > fb_maxX + 1)
							xe = fb_maxX + 1;
						if (xs >= xe)
							continue;
						nug_cnt[NUG_CNT_ROWS]++;
						nug_cnt[NUG_CNT_PIXELS] += xe - xs;
						SPAN(y, xs, xe, zb + xs * zx, zx, ub + xs * ux, ux, vb + xs * vx, vx);
					}
				}
				nug_cnt[NUG_CNT_AFFINE]++;
				return;
			}
		}
	}

	/* (near, big: the perspective's -- u and v over w, and 1/w, each
	 * across it) */
	{
		float Wr;

		for (i = 0; i < n; i++)
			u[i] *= P[i]->w, v[i] *= P[i]->w;
#define FW(i)	(P[i]->w)
		GRAD(FW, dwdx, dwdy, Wr);
		GRAD(FU, dudx, dudy, Ur);
		GRAD(FV, dvdx, dvdy, Vr);
		for (si = 0; si < ns; si++)
		for (y = S[si].r0; y < S[si].r1; y++) {
			float py = y + 0.5f, xl, xr, xs_f, rw, iw, uw, vw;
			int xs, xe, x, zi, dzi;

			xl = S[si].xl + S[si].sl * (y - S[si].r0);
			xr = S[si].xr + S[si].sr * (y - S[si].r0);
			xs = ICeil(xl - 0.5f);
			xe = ICeil(xr - 0.5f);
			if (xs < 0)
				xs = 0;
			if (xe > fb_maxX + 1)
				xe = fb_maxX + 1;
			if (xs >= xe)
				continue;
			nug_cnt[NUG_CNT_ROWS]++;
			nug_cnt[NUG_CNT_PIXELS] += xe - xs;

			/* the values at the span's first pixel's middle */
			xs_f = xs + 0.5f - X0;
			{
				float ry = py - Y0;
				float z = Zr + dzdx * xs_f + dzdy * ry;
				float z2 = z + dzdx * (xe - 1 - xs);

				zi = ZFix(z);
				if (xe - 1 <= xs)
					dzi = 0;
				else if (z > 0 && z2 > 0 && z < 127.0f && z2 < 127.0f)
					dzi = RInt(dzdx * ZONE);	/* (neither end clamped: the slope's, no divide -- 36 cycles on the 601) */
				else
					dzi = (ZFix(z2) - zi) / (xe - 1 - xs);
				iw = Wr + dwdx * xs_f + dwdy * ry;
				uw = Ur + dudx * xs_f + dudy * ry;
				vw = Vr + dvdx * xs_f + dvdy * ry;
			}

			nug_cnt[NUG_CNT_PERSP] += xe - xs;
			if (mode <= 1 || mode == 5) {
				SPAN(y, xs, xe, zi, dzi, 0, 0, 0, 0);
				continue;
			}

			rw = 1.0f / iw;
			{
				int ui = FX(uw * rw), vi = FX(vw * rw);

				for (x = xs; x < xe; ) {
					int n_ = xe - x < SUB ? xe - x : SUB, du, dv;
					float rw2;

					iw += dwdx * n_, uw += dudx * n_, vw += dvdx * n_;
					rw2 = 1.0f / iw;
					{
						int ui2 = FX(uw * rw2), vi2 = FX(vw * rw2);

						if (n_ == SUB)	/* (a whole step: a shift, not a divide) */
							du = (ui2 - ui) >> SUBSH, dv = (vi2 - vi) >> SUBSH;
						else
							du = (ui2 - ui) / n_, dv = (vi2 - vi) / n_;
						SPAN(y, x, x + n_, zi, dzi, ui, du, vi, dv);
						x += n_, zi += dzi * n_;
						ui = ui2, vi = vi2;
					}
				}
			}
		}
	}
}
#undef FZ
#undef FU
#undef FV
#undef FW
#undef GRAD2

static void DrawTriangle3D(Vertex* V0, Vertex* V1, Vertex* V2)
{
	Vertex* P[3];

	P[0] = V0, P[1] = V1, P[2] = V2;
	DrawPoly3D(P, 3);
}

/* a whole quad's, v[0..3] round it (the screen's): drawn as
 * DrawTriangle3D(0, 2, 1) and (2, 0, 3) would be, in one -- unless it isn't
 * convex there, or its corners' colors differ (each triangle its first's) */
static void Nug_Quad3D(Vertex* v)
{
	Vertex* P[4];
	float c0, c1, c2, c3;

#define CR(a, b, c) ((v[b].x - v[a].x) * (v[c].y - v[a].y) - (v[b].y - v[a].y) * (v[c].x - v[a].x))
	c0 = CR(0, 3, 2), c1 = CR(3, 2, 1), c2 = CR(2, 1, 0), c3 = CR(1, 0, 3);
#undef CR
	if (v[0].c != v[2].c || !((c0 > 0 && c1 > 0 && c2 > 0 && c3 > 0) || (c0 < 0 && c1 < 0 && c2 < 0 && c3 < 0))) {
		DrawTriangle3D(&v[0], &v[2], &v[1]);
		DrawTriangle3D(&v[2], &v[0], &v[3]);
		return;
	}
	P[0] = &v[0], P[1] = &v[3], P[2] = &v[2], P[3] = &v[1];
	DrawPoly3D(P, 4);
}

/* The 3D's quads, count of them from j: each one's corners transformed, those
 * all off one side of the view thrown out before their u, v and color are
 * looked at (most sent), the rest drawn whole (Nug_Quad3D) or clipped. The
 * matrix's values locals, kept in registers over the loop (the 601's 32 --
 * the globals reloaded after each call or store, as far as gcc knows); a
 * corner from v0 by the edge to it: every axis multiplied on the 601 (its
 * multiply-adds a cycle each, its float compares slow to branch on), only
 * those it moves on on the 68k (each multiply dear). */
static void DrawClipped(int mask, Vertex* v0, Vertex* v1, Vertex* v2, Vertex* v3);
static void Nug_Quads3D(int j, int count)
{
	const float m1x = _mvp.row1.x, m1y = _mvp.row1.y, m1z = _mvp.row1.z, m1w = _mvp.row1.w;
	const float m2x = _mvp.row2.x, m2y = _mvp.row2.y, m2z = _mvp.row2.z, m2w = _mvp.row2.w;
	const float m3x = _mvp.row3.x, m3y = _mvp.row3.y, m3z = _mvp.row3.z, m3w = _mvp.row3.w;
	const float m4x = _mvp.row4.x, m4y = _mvp.row4.y, m4z = _mvp.row4.z, m4w = _mvp.row4.w;
	const int stride = gfx_stride;
	const char* p = (const char*)gfx_vertices + j * stride;
	Vertex v[4];
	int q;

	for (q = 0; q < count; q++, p += 4 * stride) {
		const Vector3 *a = (const Vector3*)p, *b = (const Vector3*)(p + stride);
		const Vector3 *c = (const Vector3*)(p + 2 * stride), *d = (const Vector3*)(p + 3 * stride);
		const float ax = a->x, ay = a->y, az = a->z;
		float x0, y0, z0, w0, x1, y1, z1, w1, x2, y2, z2, w2, x3, y3, z3, w3;
		int clip;

		x0 = ax * m1x + ay * m2x + az * m3x + m4x;
		y0 = ax * m1y + ay * m2y + az * m3y + m4y;
		z0 = ax * m1z + ay * m2z + az * m3z + m4z;
		w0 = ax * m1w + ay * m2w + az * m3w + m4w;
#if defined(__powerpc__)
#define CORNER(k, e) do { \
	float dx = (e)->x - ax, dy = (e)->y - ay, dz = (e)->z - az; \
	x##k = x0 + dx * m1x + dy * m2x + dz * m3x; \
	y##k = y0 + dx * m1y + dy * m2y + dz * m3y; \
	z##k = z0 + dx * m1z + dy * m2z + dz * m3z; \
	w##k = w0 + dx * m1w + dy * m2w + dz * m3w; } while (0)
#else
#define CORNER(k, e) do { \
	float dx = (e)->x - ax, dy = (e)->y - ay, dz = (e)->z - az; \
	float x = x0, y = y0, z = z0, w = w0; \
	if (dx != 0) x += dx * m1x, y += dx * m1y, z += dx * m1z, w += dx * m1w; \
	if (dy != 0) x += dy * m2x, y += dy * m2y, z += dy * m2z, w += dy * m2w; \
	if (dz != 0) x += dz * m3x, y += dz * m3y, z += dz * m3z, w += dz * m3w; \
	x##k = x, y##k = y, z##k = z, w##k = w; } while (0)
#endif
		CORNER(1, b);
		CORNER(3, d);
#if defined(__powerpc__)
		CORNER(2, c);	/* (a dozen multiply-adds: less than the compares) */
#else
		if (c->x == b->x + d->x - ax && c->y == b->y + d->y - ay && c->z == b->z + d->z - az)
			x2 = x1 + x3 - x0, y2 = y1 + y3 - y0, z2 = z1 + z3 - z0, w2 = w1 + w3 - w0;
		else
			CORNER(2, c);
#endif
#undef CORNER
		nug_cnt[NUG_CNT_QUADS]++;
		/* (all off one side: the planes x = +-w, y = +-w -- the clipped too) */
		if ((x0 > w0 && x1 > w1 && x2 > w2 && x3 > w3) ||
		    (x0 < -w0 && x1 < -w1 && x2 < -w2 && x3 < -w3) ||
		    (y0 > w0 && y1 > w1 && y2 > w2 && y3 > w3) ||
		    (y0 < -w0 && y1 < -w1 && y2 < -w2 && y3 < -w3)) {
			nug_cnt[NUG_CNT_QUADOUT]++;
			continue;
		}
		clip = (z0 >= 0.0f) | (z1 >= 0.0f) << 1 | (z2 >= 0.0f) << 2 | (z3 >= 0.0f) << 3;
		if (!clip)
			continue;
		v[0].x = x0, v[0].y = y0, v[0].z = z0, v[0].w = w0;
		v[1].x = x1, v[1].y = y1, v[1].z = z1, v[1].w = w1;
		v[2].x = x2, v[2].y = y2, v[2].z = z2, v[2].w = w2;
		v[3].x = x3, v[3].y = y3, v[3].z = z3, v[3].w = w3;
		Nug_UVC(p, &v[0]);
		Nug_UVC(p + stride, &v[1]);
		Nug_UVC(p + 2 * stride, &v[2]);
		Nug_UVC(p + 3 * stride, &v[3]);
		if (clip == 0x0F) {
			ViewportVertex3D(&v[0]);
			ViewportVertex3D(&v[1]);
			ViewportVertex3D(&v[2]);
			ViewportVertex3D(&v[3]);
			Nug_Quad3D(v);
		} else
			DrawClipped(clip, &v[0], &v[1], &v[2], &v[3]);
	}
}

#undef GRAD
#undef SPAN
#undef SUB
#undef ZONE

#include "nugcols.inc"	/* (Drawing's Columns) */
