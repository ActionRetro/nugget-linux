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
static BitmapCol pal32[256];		/* (each index's color) */
static cc_uint8 id8[256];		/* (index to itself: a white light's table) */
static cc_uint16* curTex8;		/* (the bound texture's: alpha << 8 | index) */
#define TS	16			/* (a tile: 16 x 16 of the window's) */
static cc_uint8* tile_fill;		/* (2D drawn there: the world under it made 32-bit) */
static int tiles_w, tiles_h;
static cc_bool frame3d, any_tile;	/* (the world drawn this frame; a tile so) */
#define N8	(nug_color8 && low8)

void nug_span8(int* db, cc_uint8* cb, int n, int zi, int dzi, int ui, int du, int vi, int dv,
	       const cc_uint16* tex, int wmask, int vmask, const cc_uint8* shade);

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

static void Nug_Expand(void)
{
	int x, y;

	for (y = 0; y < low_h && 2 * y + 1 < full_h; y++) {
		const BitmapCol* s = low_color + y * low_w;
		BitmapCol* d0 = full_color + 2 * y * full_stride;
		BitmapCol* d1 = d0 + full_stride;

		for (x = 0; x < low_w; x++) {
			BitmapCol c = s[x];

			d0[2 * x] = d0[2 * x + 1] = c;
		}
		Mem_Copy(d1, d0, low_w * 2 * sizeof(BitmapCol));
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
		vp_hwidth = full_vphw / 2;
		vp_hheight = full_vphh / 2;
		fb_maxX = (full_maxX + 1) / 2 - 1;
		fb_maxY = (full_maxY + 1) / 2 - 1;
		low_drawn = true;
		frame3d = N8;
	}
	nug_mode = is2D;
}

static void Nug_Resize(int width, int height)
{
	Mem_Free(low_color);
	Mem_Free(low_depth);
	full_color = fb_bmp.scan0;
	full_stride = fb_bmp.width;
	full_w = width;
	full_h = height;
	low_w = width / 2;
	low_h = height / 2;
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
		low8 = (cc_uint8*)Mem_Alloc(low_w * low_h, 1, "8-bit world");
		Mem_Set(low8, 0, low_w * low_h);
	}
	frame3d = any_tile = false;
	nug_mode = -1;
}

/* (the clear: the world's sky color in bytes; the 2D's whole window its own) */
static cc_bool Nug_ClearColor(void)
{
	if (!N8)
		return false;
	if (nug_mode == 0) {
		Mem_Set(low8, Near8(clearColor), low_w * low_h);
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
				const cc_uint8* sr = low8 + min(y >> 1, low_h - 1) * low_w;

				for (x = tx * TS; x < xe; x++)
					d[x] = pal32[sr[min(x >> 1, low_w - 1)]];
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
	sr = low8 + min(y >> 1, low_h - 1) * low_w;
	tf = tile_fill + (y / TS) * tiles_w;
	while (x < xe) {
		int seg = min((x / TS + 1) * TS, xe);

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

int nug_frames;	/* (frames shown: Server.c's physics, a tick a frame at most) */

static void Nug_FrameDone(void)
{
	nug_frames++;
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

/* the quad at j's four corners, as TransformVertex3D's four: the visible ones' bits */
static int Nug_TransformQuad(int j, void* vv)
{
	Vertex* v = (Vertex*)vv;
	const char* p = (const char*)gfx_vertices + j * gfx_stride;
	const Vector3 *a = (const Vector3*)p, *b = (const Vector3*)(p + gfx_stride);
	const Vector3 *c = (const Vector3*)(p + 2 * gfx_stride), *d = (const Vector3*)(p + 3 * gfx_stride);

	TransformVertex3D(j, &v[0]);
	Nug_Edge(&v[1], &v[0], b->x - a->x, b->y - a->y, b->z - a->z);
	Nug_Edge(&v[3], &v[0], d->x - a->x, d->y - a->y, d->z - a->z);
	if (c->x == b->x + d->x - a->x && c->y == b->y + d->y - a->y && c->z == b->z + d->z - a->z) {
		v[2].x = v[1].x + v[3].x - v[0].x, v[2].y = v[1].y + v[3].y - v[0].y;
		v[2].z = v[1].z + v[3].z - v[0].z, v[2].w = v[1].w + v[3].w - v[0].w;
	} else
		Nug_Edge(&v[2], &v[0], c->x - a->x, c->y - a->y, c->z - a->z);
	Nug_UVC(p + gfx_stride, &v[1]);
	Nug_UVC(p + 2 * gfx_stride, &v[2]);
	Nug_UVC(p + 3 * gfx_stride, &v[3]);
	return (v[0].z >= 0.0f) | (v[1].z >= 0.0f) << 1 | (v[2].z >= 0.0f) << 2 | (v[3].z >= 0.0f) << 3;
}

/* ---- the textured span in assembly: depth tested and written, the
 * texel's alpha tested, its index through the light's table -- the
 * world's most. zi in a2 (unsigned: one behind the eye, negative, fails
 * as one further than the depth), v given times the texture's width (its
 * mask the rows'), so a texel's place is v's whole part | u's ---- */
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
	int i, n = low_w * low_h;

	for (i = 0; i < n; i++)
		low_depth[i] = 0x7fffffff;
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
	int i, best = 0, k;

	for (i = 0; i < NCT; i++)
		if (ctab[i].age && ctab[i].col == col) {
			ctab[i].age = ++ctab_age;
			return i;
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
	return best;
}

/* ---- triangles ---- */

#define SUB	16		/* (the perspective's divide each SUB pixels) */
#define ZONE	16777216.0f	/* (z, 0..1, to the depth buffer's integers) */

/* (a float to the nearest int: fmove.l as the FPU's mode has it, nearest --
 * C's (int) truncates, and gcc does that on the 68040 (no fintrz there) by
 * changing the FPCR's mode and back each time: slow, dozens a triangle) */
static CC_INLINE int RInt(float f)
{
	int i;

	__asm__("fmove.l %1,%0" : "=d"(i) : "f"(f));
	return i;
}

static CC_INLINE int ICeil(float f)
{
	int i = RInt(f);

	return i < f ? i + 1 : i;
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
	if (mode != 4 && gfx_depthTest && gfx_depthWrite && gfx_alphaTest) {
		nug_span8(db + x, cb + x, xe - x, zi, dzi, ui, du, (int)((unsigned)vi << texShift),
			  (int)((unsigned)dv << texShift), curTex8, texWidthMask, texHeightMask << texShift,
			  mode == 3 ? id8 : s8);
		return;
	}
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

/* a quad all one side of the view (clip space, after the transform): none
 * of it drawn -- most of what's sent, thrown out before the divides */
static CC_INLINE cc_bool Nug_QuadOut(const Vertex* v)
{
	if (v[0].x > v[0].w && v[1].x > v[1].w && v[2].x > v[2].w && v[3].x > v[3].w) return true;
	if (v[0].x < -v[0].w && v[1].x < -v[1].w && v[2].x < -v[2].w && v[3].x < -v[3].w) return true;
	if (v[0].y > v[0].w && v[1].y > v[1].w && v[2].y > v[2].w && v[3].y > v[3].w) return true;
	if (v[0].y < -v[0].w && v[1].y < -v[1].w && v[2].y < -v[2].w && v[3].y < -v[3].w) return true;
	return false;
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

static void DrawTriangle3D(Vertex* V0, Vertex* V1, Vertex* V2)
{
	float x0 = V0->x, y0 = V0->y, x1 = V1->x, y1 = V1->y, x2 = V2->x, y2 = V2->y;
	float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
	Vertex *t, *m, *b;
	float inv, dy1, dy2, dx1, dx2;
	float dwdx, dwdy, dzdx, dzdy, dudx, dudy, dvdx, dvdy;
	float u0, u1, u2, v0, v1, v2;
	int ys, ye, y, mode, texShift, A = 255;
	PackedCol color = V0->c;
	cc_uint32 flat = 0;
	int ct = -1;
	cc_bool n8 = N8 && nug_mode == 0;
	cc_uint8 flat8 = 0;
	const cc_uint8* s8 = id8;

	nug_cnt[NUG_CNT_TRIS]++;
	if (area == 0 || (faceCulling && area < 0)) {
		nug_cnt[NUG_CNT_CULLED]++;
		return;
	}
	if (V0->w <= 0 || V1->w <= 0 || V2->w <= 0)
		return;
	/* (off the screen, or between pixels' middles: nothing -- before the
	 * planes' work, most triangles' at this size) */
	{
		float lx = min(x0, min(x1, x2)), hx = max(x0, max(x1, x2));
		float ly = min(y0, min(y1, y2)), hy = max(y0, max(y1, y2));

		if (hx < 0.5f || ly > fb_maxY + 0.5f || hy < 0.5f || lx > fb_maxX + 0.5f)
			return;
		if (ICeil(lx - 0.5f) >= ICeil(hx - 0.5f) || ICeil(ly - 0.5f) >= ICeil(hy - 0.5f)) {
			nug_cnt[NUG_CNT_TINY]++;
			return;
		}
	}
	nug_cnt[NUG_CNT_DRAWN]++;

	/* the planes: each value's change a pixel across, a pixel down */
	inv = 1.0f / area;
	dx1 = x1 - x0, dy1 = y1 - y0, dx2 = x2 - x0, dy2 = y2 - y0;
#define GRAD(a0, a1, a2, ddx, ddy) \
	ddx = (((a1) - (a0)) * dy2 - ((a2) - (a0)) * dy1) * inv; \
	ddy = (((a2) - (a0)) * dx1 - ((a1) - (a0)) * dx2) * inv
	GRAD(V0->z, V1->z, V2->z, dzdx, dzdy);
	/* (the texel's place at each corner: ViewportVertex3D's left u and v
	 * as they were, not divided by the depth) */
	u0 = V0->u * curTexWidth, u1 = V1->u * curTexWidth, u2 = V2->u * curTexWidth;
	v0 = V0->v * curTexHeight, v1 = V1->v * curTexHeight, v2 = V2->v * curTexHeight;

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
			float rawY = min(v0, v1);
			BitmapCol tc = curTexPixels[(RInt(rawY + 0.01f - 0.5f) & texHeightMask) * curTexWidth];

			R = R * BitmapCol_R(tc) >> 8, G = G * BitmapCol_G(tc) >> 8;
			B = B * BitmapCol_B(tc) >> 8, A = A * BitmapCol_A(tc) >> 8;
		}
		if (gfx_alphaTest && A < 0x80)
			return;
		flat = BitmapCol_Make(R, G, B, 0xFF);
	} else if (mode == 2)
		ct = Nug_ColorTable(color);
	for (texShift = 0; (1 << texShift) < curTexWidth; texShift++)
		;
	if (n8) {
		flat8 = Near8(flat);
		if (ct >= 0)
			s8 = ctab[ct].s8;
		if (mode >= 2 && mode <= 4 && !curTex8)
			return;
	}
	/* (a row's pixels, the 8-bit world's or the 32-bit's) */
#define SPAN(y_, x_, xe_, zi_, dzi_, ui_, du_, vi_, dv_) \
	(n8 ? Span8(low_depth + (y_) * db_stride, low8 + (y_) * low_w, x_, xe_, zi_, dzi_, ui_, du_, vi_, dv_, \
		    mode, s8, texShift, flat8, flat, A, color) \
	    : Span(low_depth + (y_) * db_stride, colorBuffer + (y_) * cb_stride, x_, xe_, zi_, dzi_, ui_, du_, \
		   vi_, dv_, mode, ct, texShift, flat, A, color))

	/* top, middle, bottom */
	t = V0, m = V1, b = V2;
	if (m->y < t->y) { Vertex* q = t; t = m; m = q; }
	if (b->y < t->y) { Vertex* q = t; t = b; b = q; }
	if (b->y < m->y) { Vertex* q = m; m = b; b = q; }
	if (b->y - t->y <= 0)
		return;
	ys = ICeil(t->y - 0.5f);
	ye = ICeil(b->y - 0.5f);
	if (ys < 0)
		ys = 0;
	if (ye > fb_maxY + 1)
		ye = fb_maxY + 1;

	{
		float lslope = (b->x - t->x) / (b->y - t->y);	/* (the long edge) */
		float sslope0 = m->y > t->y ? (m->x - t->x) / (m->y - t->y) : 0;
		float sslope1 = b->y > m->y ? (b->x - m->x) / (b->y - m->y) : 0;
		cc_bool longLeft = t->x + lslope * (m->y - t->y) < m->x;

		/* Most triangles at this size are a few pixels, far off: the
		 * texture's place straight across them (affine), not divided for
		 * the perspective -- its error under a pixel when the depth
		 * hardly changes over it, or it's small. Then every row's in
		 * integers: the edges, the depth, the texel stepped, no float. */
		{
			float wl = min(V0->w, min(V1->w, V2->w)), wh = max(V0->w, max(V1->w, V2->w));
			float ext = max(b->y - t->y, max(x0, max(x1, x2)) - min(x0, min(x1, x2)));
			cc_bool flatOnly = mode <= 1 || mode == 5;

			if (flatOnly || wh <= wl * 1.15f || ext <= 6.0f) {
				float py0 = ys + 0.5f, rx = 0.5f - x0, ry = py0 - y0;
				float zbf = (V0->z + dzdx * rx + dzdy * ry) * ZONE;
				float U0 = 0, U1 = 0, U2 = 0, Vv0 = 0, Vv1 = 0, Vv2 = 0;
				float dUdx = 0, dUdy = 0, dVdx = 0, dVdy = 0, ubf = 0, vbf = 0;
				cc_bool ok = FXOK(zbf, dzdx * ZONE, dzdy * ZONE);

				if (!flatOnly) {
					U0 = u0, U1 = u1, U2 = u2;
					Vv0 = v0, Vv1 = v1, Vv2 = v2;
					dUdx = ((U1 - U0) * dy2 - (U2 - U0) * dy1) * inv;
					dUdy = ((U2 - U0) * dx1 - (U1 - U0) * dx2) * inv;
					dVdx = ((Vv1 - Vv0) * dy2 - (Vv2 - Vv0) * dy1) * inv;
					dVdy = ((Vv2 - Vv0) * dx1 - (Vv1 - Vv0) * dx2) * inv;
					ubf = (U0 + dUdx * rx + dUdy * ry) * 65536.0f;
					vbf = (Vv0 + dVdx * rx + dVdy * ry) * 65536.0f;
					ok = ok && FXOK(ubf, dUdx * 65536.0f, dUdy * 65536.0f) &&
					     FXOK(vbf, dVdx * 65536.0f, dVdy * 65536.0f);
				}
				if (ok) {
					int ymid = ICeil(m->y - 0.5f);
					int la = FX(t->x + lslope * (py0 - t->y)), lstep = FX(SlopeClamp(lslope));
					int sa, sstep;
					int zb = RInt(zbf), zx = RInt(dzdx * ZONE), zy = RInt(dzdy * ZONE);
					int ub = RInt(ubf), ux = FX(dUdx), uy = FX(dUdy);
					int vb = RInt(vbf), vx = FX(dVdx), vy = FX(dVdy);

					if (ys < ymid)
						sa = FX(t->x + sslope0 * (py0 - t->y)), sstep = FX(SlopeClamp(sslope0));
					else
						sa = FX(m->x + sslope1 * (py0 - m->y)), sstep = FX(SlopeClamp(sslope1));
					if (n8 && (mode == 2 || mode == 3) && gfx_depthTest && gfx_depthWrite && gfx_alphaTest) {
						struct Nug_Tri8 T;
						int y1 = ymid < ys ? ys : ymid < ye ? ymid : ye;

						T.db = low_depth + ys * db_stride, T.dbs = db_stride * 4;
						T.cb = low8 + ys * low_w, T.cbs = low_w;
						T.zb = zb, T.zx = zx, T.zy = zy;
						T.ub = ub, T.ux = ux, T.uy = uy;
						T.vb = (int)((unsigned)vb << texShift), T.vx = (int)((unsigned)vx << texShift);
						T.vy = (int)((unsigned)vy << texShift);
						T.tex = curTex8, T.wmask = texWidthMask, T.vmask = texHeightMask << texShift;
						T.shade = mode == 3 ? id8 : s8;
						T.xmax = fb_maxX + 1;
						T.pixels = T.nrows = 0;
						for (y = ys; y < ye; y = y1, y1 = ye) {	/* (above the middle corner, then below) */
							if (y == ymid && y != ys)
								sa = FX(m->x + sslope1 * (y + 0.5f - m->y)), sstep = FX(SlopeClamp(sslope1));
							if (longLeft)
								T.xl = la, T.xls = lstep, T.xr = sa, T.xrs = sstep;
							else
								T.xl = sa, T.xls = sstep, T.xr = la, T.xrs = lstep;
							T.rows = y1 - y;
							if (T.rows > 0)
								nug_tri8(&T);
							la = longLeft ? T.xl : T.xr;
						}
						nug_cnt[NUG_CNT_ROWS] += T.nrows;
						nug_cnt[NUG_CNT_PIXELS] += T.pixels;
						nug_cnt[NUG_CNT_AFFINE]++;
						return;
					}
					for (y = ys; y < ye; y++, la += lstep, sa += sstep, zb += zy, ub += uy, vb += vy) {
						int xl, xr, xs, xe;

						if (y == ymid && y != ys)
							sa = FX(m->x + sslope1 * (y + 0.5f - m->y)), sstep = FX(SlopeClamp(sslope1));
						if (longLeft)
							xl = la, xr = sa;
						else
							xl = sa, xr = la;
						xs = (xl + 0x7FFF) >> 16;	/* (ceil(x - 0.5)) */
						xe = (xr + 0x7FFF) >> 16;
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
					nug_cnt[NUG_CNT_AFFINE]++;
					return;
				}
			}
		}

		/* (near, big: the perspective's -- u and v over w, and 1/w, each
		 * across the triangle) */
		u0 *= V0->w, u1 *= V1->w, u2 *= V2->w;
		v0 *= V0->w, v1 *= V1->w, v2 *= V2->w;
		GRAD(V0->w, V1->w, V2->w, dwdx, dwdy);
		GRAD(u0, u1, u2, dudx, dudy);
		GRAD(v0, v1, v2, dvdx, dvdy);
		for (y = ys; y < ye; y++) {
			float py = y + 0.5f, xl, xr, xa, xs_f, rw, iw, uw, vw;
			int xs, xe, x, zi, dzi;
			int* db = low_depth + y * db_stride;
			BitmapCol* cb = colorBuffer + y * cb_stride;

			xa = t->x + lslope * (py - t->y);
			if (py < m->y)
				xr = t->x + sslope0 * (py - t->y);
			else
				xr = m->x + sslope1 * (py - m->y);
			if (longLeft)
				xl = xa;
			else
				xl = xr, xr = xa;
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
			xs_f = xs + 0.5f - x0;
			{
				float ry = py - y0;
				float z = V0->z + dzdx * xs_f + dzdy * ry;
				float z2 = z + dzdx * (xe - 1 - xs);

				zi = ZFix(z);
				dzi = xe - 1 > xs ? (ZFix(z2) - zi) / (xe - 1 - xs) : 0;
				iw = V0->w + dwdx * xs_f + dwdy * ry;
				uw = u0 + dudx * xs_f + dudy * ry;
				vw = v0 + dvdx * xs_f + dvdy * ry;
			}

			if (mode <= 1 || mode == 5) {
				SPAN(y, xs, xe, zi, dzi, 0, 0, 0, 0);
				continue;
			}

			rw = 1.0f / iw;
			{
				int ui = FX(uw * rw), vi = FX(vw * rw);

				for (x = xs; x < xe; ) {
					int n = xe - x < SUB ? xe - x : SUB, du, dv;
					float rw2;

					iw += dwdx * n, uw += dudx * n, vw += dvdx * n;
					rw2 = 1.0f / iw;
					{
						int ui2 = FX(uw * rw2), vi2 = FX(vw * rw2);

						du = (ui2 - ui) / n, dv = (vi2 - vi) / n;
						SPAN(y, x, x + n, zi, dzi, ui, du, vi, dv);
						x += n, zi += dzi * n;
						ui = ui2, vi = vi2;
					}
				}
			}
		}
	}
}
#undef GRAD
#undef SPAN
#undef SUB
#undef ZONE
