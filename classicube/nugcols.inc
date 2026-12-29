/*
 * ClassiCube on Nugget Linux: Options > Graphics > Drawing's "Columns" --
 * the world drawn by the screen's columns, not by its quads (included by
 * nugraster.inc, so ClassiCube's Graphics_SoftGPU.c).
 *
 * The mesh renderer's time on a 68030 goes to quads: thousands a frame
 * transformed, most off the screen or a few pixels big. Here the cost is
 * the screen's: for each column of the world's picture, the map's cells
 * (x, z) along it from the eye out, nearest first (a 2D DDA); in each, the
 * blocks its still-open rows could see -- their faces toward the eye
 * (sides at the cell's near edge, tops below the eye, bottoms above it)
 * filled into those rows, each pixel once. The rows' heights come from the
 * pitch as a shear of the picture (the horizon moved up or down), right
 * near level and wrong looking far up or down: past ~35 degrees the mesh
 * renderer draws instead (Nug_DrawColumns returns false).
 *
 * Integer loops for the pixels: a side's texel steps down its column, a
 * top's comes from the row's distance (a table a frame) and two multiplies;
 * far tops, a tile's average color. Off the map: its sides' and edge's
 * blocks to their heights. What's left open: sky above the horizon, fog
 * below. Leaves and glass drawn solid, water solid, sprites (flowers) not
 * drawn. 8-bit screens only (the 1-bit SE/30: the mesh).
 */
#include "World.h"
#include "Camera.h"
#include "Lighting.h"
#include "TexturePack.h"
#include "Block.h"

#define CT	16			/* (a tile's texels each way, here) */
#define TEXFAR	10.0f			/* (tops and bottoms past it: flat) */
#define MAXOPEN	16			/* (a column's open row intervals) */

static cc_uint8* atlas8;		/* (each tile CT x CT palette indices) */
static cc_uint8 tile_avg[ATLAS1D_MAX_ATLASES];
static int atlas_n;			/* (its tiles; 0: made again) */
static const void* atlas_src;		/* (the atlas it was made from) */

static void Col_AtlasChanged(void* obj) { (void)obj; atlas_n = 0; }

/* (the terrain atlas a byte a texel: each tile resampled to CT x CT, its
 * see-through texels its own opaque ones' average) */
static cc_bool Col_Atlas(void)
{
	static cc_bool reg;
	int ts = Atlas2D.TileSize, n = Atlas2D.RowsCount * ATLAS2D_TILES_PER_ROW, t, u, v;

	if (!reg) {
		Event_Register_(&TextureEvents.AtlasChanged, NULL, Col_AtlasChanged);
		reg = true;
	}
	if (!Atlas2D.Bmp.scan0 || ts <= 0)
		return false;
	if (atlas_n == n && atlas_src == Atlas2D.Bmp.scan0)
		return true;
	if (n > ATLAS1D_MAX_ATLASES)
		n = ATLAS1D_MAX_ATLASES;
	Mem_Free(atlas8);
	atlas8 = (cc_uint8*)Mem_Alloc(n, CT * CT, "columns' atlas");
	for (t = 0; t < n; t++) {
		int x0 = (t % ATLAS2D_TILES_PER_ROW) * ts, y0 = (t / ATLAS2D_TILES_PER_ROW) * ts;
		int r = 0, g = 0, b = 0, k = 0, i;
		cc_uint8* d = atlas8 + t * CT * CT;
		cc_uint8 avg;

		for (v = 0; v < CT; v++)
			for (u = 0; u < CT; u++) {
				BitmapCol c = Bitmap_GetPixel(&Atlas2D.Bmp, x0 + u * ts / CT, y0 + v * ts / CT);

				if (BitmapCol_A(c) >= 128) {
					r += BitmapCol_R(c), g += BitmapCol_G(c), b += BitmapCol_B(c), k++;
					d[v * CT + u] = Near8(c);
				} else
					d[v * CT + u] = 0xFF;	/* (marked: the average, below) */
			}
		if (k)
			avg = Near8(BitmapCol_Make(r / k, g / k, b / k, 0xFF));
		else
			avg = 0xFF;
		tile_avg[t] = avg;
		for (i = 0; i < CT * CT; i++)
			if (d[i] == 0xFF && avg != 0xFF)
				d[i] = avg;
	}
	atlas_n = n;
	atlas_src = Atlas2D.Bmp.scan0;
	return true;
}

/* ---- a frame's, and a column's ---- */

static cc_uint8* c_out;			/* (the picture, its column's top) */
static int c_stride, c_rows;
static float c_px, c_py, c_pz;		/* (the eye) */
static float c_f, c_h;			/* (focal length in pixels; the horizon's row) */
static float c_dx, c_dz;		/* (the column's ray, its forward part 1) */
static int c_PX, c_PY, c_PZ;		/* (the eye in 16.16) */
static int c_H16, c_F16, c_IF24, c_Kmin;	/* (the horizon's row and f 16.16, 2^24 / f; t at or under it: k the most) */
static int c_DX, c_DZ, c_ey;		/* (the ray 16.16; the eye's block row) */
static int* c_inv;			/* (each row's f / (r + 0.5 - h), 16.16) */
static int c_inv_n;
static const cc_uint8* c_shade[2][4];	/* (shadow, lit; top, x side, z side, bottom) */
static int c_open, c_oa[MAXOPEN], c_ob[MAXOPEN];	/* (rows still open: [a, b)) */
static int c_sides_h, c_edge_h;

/* (what a span of rows is filled with) */
static struct {
	int kind;			/* (0 a side; 1 a top or bottom, textured; 2 flat) */
	const cc_uint8* tile;
	const cc_uint8* shade;
	int u, v0, dv;			/* (a side's: the texel's column; v at row 0 and a row's step, 16.16) */
	int kx, kz;			/* (a top's: (eye - H) * the ray's x and z, 16.16) */
	cc_uint8 flat;
} cp;

static CC_INLINE int Mul16(int a, int b) { return (int)(((long long)a * b) >> 16); }

static void Col_Fill(int lo, int hi)
{
	cc_uint8* p = c_out + lo * c_stride;
	const cc_uint8 *tile = cp.tile, *sh = cp.shade;
	int r;

	switch (cp.kind) {
	case 0: {
		int v = cp.v0 + lo * cp.dv, dv = cp.dv, u = cp.u;

		for (r = lo; r < hi; r++, p += c_stride, v += dv)
			*p = sh[tile[((v >> 16) & (CT - 1)) * CT + u]];
		break;
	}
	case 1: {
		int kx = cp.kx, kz = cp.kz, PX = c_PX, PZ = c_PZ;

		for (r = lo; r < hi; r++, p += c_stride) {
			int iv = c_inv[r], x = PX + Mul16(kx, iv), z = PZ + Mul16(kz, iv);

			*p = sh[tile[((z >> 12) & (CT - 1)) * CT + ((x >> 12) & (CT - 1))]];
		}
		break;
	}
	default: {
		cc_uint8 c = cp.flat;

		for (r = lo; r < hi; r++, p += c_stride)
			*p = c;
	}
	}
}

/* (rows [rs, re) filled where they're still open, and closed) */
static void Col_Paint(int rs, int re)
{
	int i, n = 0, na[MAXOPEN], nb[MAXOPEN];

	if (rs < 0)
		rs = 0;
	if (re > c_rows)
		re = c_rows;
	if (rs >= re)
		return;
	for (i = 0; i < c_open; i++) {
		int a = c_oa[i], b = c_ob[i], lo = a > rs ? a : rs, hi = b < re ? b : re;

		if (lo >= hi) {
			na[n] = a, nb[n++] = b;
			continue;
		}
		Col_Fill(lo, hi);
		if (a < lo && n < MAXOPEN)
			na[n] = a, nb[n++] = lo;
		if (hi < b && n < MAXOPEN)
			na[n] = hi, nb[n++] = b;
	}
	for (i = 0; i < n; i++)
		c_oa[i] = na[i], c_ob[i] = nb[i];
	c_open = n;
}

/* (a row's place from a continuous one: the first pixel whose center is past it) */
#define ROW(f)	ICeil((f) - 0.5f)
/* (the same from 16.16) */
#define ROWX(v)	(((v) + 0x7FFF) >> 16)

/* (16.16 products held to +-2^30: the rows past the screen, no wrap) */
static CC_INLINE int MulSat(int a, int b)
{
	long long p = ((long long)a * b) >> 16;

	if (p > 0x3FFFFFFF) return 0x3FFFFFFF;
	if (p < -0x3FFFFFFF) return -0x3FFFFFFF;
	return (int)p;
}

/* (a 16.16 over f) */
static CC_INLINE int DivF(int a) { return (int)(((long long)a * c_IF24) >> 24); }

/* (f / t, 16.16: the pixels a block is at t -- the 68030's divs.l, 64 bits
 * over 32, not the 68882's fdiv or a 64-bit divide's call) */
static CC_INLINE int Col_K(int T)
{
	if (T <= c_Kmin)
		return 0x3FFFFFFF;
#if defined(__mc68020__) || defined(__mc68030__) || defined(__mc68040__)
	{
		int q = c_F16 << 16, r = c_F16 >> 16;

		__asm__("divsl %2,%1:%0" : "+d"(q), "+d"(r) : "d"(T) : "cc");
		return q;
	}
#else
	return (int)(((long long)c_F16 << 16) / T);
#endif
}

static cc_uint8 c_solid[BLOCK_COUNT];	/* (a frame's: drawn here, not air or a sprite) */

/* (each map column's top: its highest solid block's y + 1, 0 none -- the
 * cells' heights looked at no higher; made for each world, kept by
 * Nug_ColBlock from Game_UpdateBlock) */
static cc_uint16* col_top;
static const void* col_world;
static int col_w, col_l;

static int Col_ScanTop(int x, int z)
{
	int y;

	for (y = World.Height - 1; y >= 0; y--)
		if (c_solid[World_GetBlock(x, y, z)])
			return y + 1;
	return 0;
}

static void Col_Heights(void)
{
	int x, z;

	if (col_world == World.Blocks && col_w == World.Width && col_l == World.Length)
		return;
	Mem_Free(col_top);
	col_top = (cc_uint16*)Mem_Alloc(World.Width * World.Length, 2, "columns' heights");
	for (z = 0; z < World.Length; z++)
		for (x = 0; x < World.Width; x++)
			col_top[z * World.Width + x] = (cc_uint16)Col_ScanTop(x, z);
	col_world = World.Blocks, col_w = World.Width, col_l = World.Length;
}

void Nug_ColBlock(int x, int y, int z, BlockID block)
{
	cc_uint16* t;

	if (!col_top || col_world != World.Blocks || x < 0 || z < 0 || x >= col_w || z >= col_l)
		return;
	t = col_top + z * col_w + x;
	if (Blocks.Draw[block] != DRAW_GAS && Blocks.Draw[block] != DRAW_SPRITE) {
		if (y + 1 > *t)
			*t = (cc_uint16)(y + 1);
	} else if (y + 1 == *t)
		*t = (cc_uint16)Col_ScanTop(x, z);
}

/* (a cell's blocks: the map's, or off it its sides' and edge's) */
static cc_bool c_in;
static int c_base, c_oney;

static CC_INLINE BlockID Col_Block(int y)
{
	if (c_in)
		return World_GetRawBlock(c_base + y * c_oney);
	if (y < c_sides_h)
		return Env.SidesBlock;
	if (y < c_edge_h)
		return Env.EdgeBlock;
	return BLOCK_AIR;
}

#define Col_Solid(b)	c_solid[b]

static CC_INLINE int Col_Lit(int x, int y, int z)
{
	if (x < 0 || z < 0 || x >= World.Width || z >= World.Length || y >= World.Height)
		return 1;
	if (y < 0)
		return 0;
	return Lighting.IsLit(x, y, z) ? 1 : 0;
}

static CC_INLINE const cc_uint8* Col_Tile(BlockID b, int face)
{
	TextureLoc t = Block_Tex(b, face);

	return atlas8 + (t < atlas_n ? t : 0) * CT * CT;
}

static CC_INLINE cc_uint8 Col_Avg(BlockID b, int face)
{
	TextureLoc t = Block_Tex(b, face);

	return tile_avg[t < atlas_n ? t : 0];
}

/* (a cell's blocks into the column: T0 and T1 where the ray's in it,
 * 16.16, K0 and K1 f over them; face the side it came in by -- -1, the
 * eye's own cell) */
static void Col_Cell(int x, int z, int T0, int T1, int K0, int K1, int face)
{
	cc_bool in = x >= 0 && z >= 0 && x < World.Width && z < World.Length;
	int top = in ? col_top[z * World.Width + x] : max(c_sides_h, c_edge_h);
	int y, y0, y1, ey = c_ey, a, b;

	if (top <= 0)
		return;
	/* (the blocks the open rows could see: from the first open row's and
	 * the last's heights at the cell's near and far edges) */
	a = c_H16 - (c_oa[0] << 16);
	b = c_H16 - (c_ob[c_open - 1] << 16);
	y1 = (c_PY + DivF(MulSat(a, a > 0 ? T1 : T0))) >> 16;
	y0 = (c_PY + DivF(MulSat(b, b > 0 ? T0 : T1))) >> 16;
	if (y0 < 0) y0 = 0;
	if (y1 > top - 1) y1 = top - 1;
	if (y0 > y1)
		return;
	c_in = in;
	c_base = in ? z * World.Width + x : 0;

	/* the sides toward the eye, at the cell's near edge */
	if (face >= 0) {
		int cls = face <= FACE_XMAX ? 1 : 2, u, vt;
		int nx = x + (face == FACE_XMIN ? -1 : face == FACE_XMAX ? 1 : 0);
		int nz = z + (face == FACE_ZMIN ? -1 : face == FACE_ZMAX ? 1 : 0);

		u = face <= FACE_XMAX ? c_PZ + Mul16(T0, c_DZ) : c_PX + Mul16(T0, c_DX);
		u &= 0xFFFF;
		if (face == FACE_XMAX || face == FACE_ZMIN)
			u = 0x10000 - u;
		cp.kind = 0;
		cp.u = (u >> 12) & (CT - 1);
		cp.dv = DivF(T0) * CT;
		/* (v at row r: (y + 1 - eye - (h - r - 0.5) / k0) * CT) */
		vt = c_PY + DivF(MulSat(c_H16 - 0x8000, T0));
		for (y = y0; y <= y1 && c_open; y++) {
			BlockID bl = Col_Block(y);

			if (!Col_Solid(bl))
				continue;
			cp.tile = Col_Tile(bl, face);
			cp.shade = c_shade[Col_Lit(nx, y, nz)][cls];
			cp.v0 = (((y + 1) << 16) - vt) * CT;
			Col_Paint(ROWX(c_H16 - MulSat(((y + 1) << 16) - c_PY, K0)),
				  ROWX(c_H16 - MulSat((y << 16) - c_PY, K0)));
		}
	}
	/* the tops below the eye, the highest first */
	for (y = min(y1, ey - 1); y >= y0 && c_open; y--) {
		BlockID bl = Col_Block(y);
		int D = c_PY - ((y + 1) << 16);

		if (!Col_Solid(bl) || (y + 1 < top && Col_Solid(Col_Block(y + 1))))
			continue;
		cp.shade = c_shade[Col_Lit(x, y + 1, z)][0];
		if (T0 < (int)(TEXFAR * 65536)) {
			cp.kind = 1;
			cp.tile = Col_Tile(bl, FACE_YMAX);
			cp.kx = Mul16(D, c_DX);
			cp.kz = Mul16(D, c_DZ);
		} else {
			cp.kind = 2;
			cp.flat = cp.shade[Col_Avg(bl, FACE_YMAX)];
		}
		Col_Paint(ROWX(c_H16 + MulSat(D, K1)), ROWX(c_H16 + MulSat(D, K0)));
	}
	/* the bottoms above it, the lowest first */
	for (y = max(y0, ey + 1); y <= y1 && c_open; y++) {
		BlockID bl = Col_Block(y);
		int D = c_PY - (y << 16);

		if (!Col_Solid(bl) || (y > 0 && Col_Solid(Col_Block(y - 1))))
			continue;
		cp.shade = c_shade[Col_Lit(x, y - 1, z)][3];
		if (T0 < (int)(TEXFAR * 65536)) {
			cp.kind = 1;
			cp.tile = Col_Tile(bl, FACE_YMIN);
			cp.kx = Mul16(D, c_DX);
			cp.kz = Mul16(D, c_DZ);
		} else {
			cp.kind = 2;
			cp.flat = cp.shade[Col_Avg(bl, FACE_YMIN)];
		}
		Col_Paint(ROWX(c_H16 + MulSat(D, K0)), ROWX(c_H16 + MulSat(D, K1)));
	}
}

static const cc_uint8* Col_Shade(PackedCol c) { return ctab[Nug_ColorTable(c)].s8; }

/* the world drawn, if Columns is on and it can be (else false: the mesh's) */
cc_bool Nug_DrawColumns(void)
{
	Vec2 o;
	Vec3 eye;
	float yaw, pitch, fx, fz, rx, rz, cx, maxd;
	int W, Hh, sx, r, i;
	cc_uint8 sky, fog;

	if (nug_draw != 2 || !N8 || !World.Blocks || !Camera.Active)
		return false;
	o = Camera.Active->GetOrientation();
	yaw = o.x, pitch = o.y;
	while (pitch > MATH_PI) pitch -= 2 * MATH_PI;
	while (pitch < -MATH_PI) pitch += 2 * MATH_PI;
	if (pitch > 0.61f || pitch < -0.61f)	/* (~35 degrees: the shear too wrong past it) */
		return false;
	if (!Col_Atlas())
		return false;
	Nug_SetMode(false);

	W = low_w, Hh = low_h;
	eye = Camera.CurrentPos;
	c_px = eye.x, c_py = eye.y, c_pz = eye.z;
	c_PX = FX(c_px), c_PY = FX(c_py), c_PZ = FX(c_pz);
	c_ey = c_PY >> 16;
	c_f = vp_hheight * Math_CosF(Camera.Fov * MATH_DEG2RAD * 0.5f) / Math_SinF(Camera.Fov * MATH_DEG2RAD * 0.5f);
	cx = vp_hwidth;
	c_oney = World.OneY;
	for (i = 0; i < BLOCK_COUNT; i++)
		c_solid[i] = Blocks.Draw[i] != DRAW_GAS && Blocks.Draw[i] != DRAW_SPRITE;
	Col_Heights();
	c_h = vp_hheight - c_f * Math_SinF(pitch) / Math_CosF(pitch);
	c_H16 = FX(c_h);
	c_F16 = FX(c_f);
	c_IF24 = RInt(16777216.0f / c_f);
	c_Kmin = (c_F16 >> 14) + 1;
	c_rows = Hh;
	c_stride = low8s;
	c_sides_h = Env_SidesHeight;
	c_edge_h = Env.EdgeHeight;
	maxd = (float)Game_ViewDistance;

	fx = Math_SinF(yaw), fz = -Math_CosF(yaw);	/* (the forward, level) */
	rx = Math_CosF(yaw), rz = Math_SinF(yaw);	/* (the right) */

	if (c_inv_n < Hh) {
		Mem_Free(c_inv);
		c_inv = (int*)Mem_Alloc(Hh, 4, "columns' rows");
		c_inv_n = Hh;
	}
	for (r = 0; r < Hh; r++) {
		float d = r + 0.5f - c_h, v;

		if (d > -0.01f && d < 0.01f)
			d = d < 0 ? -0.01f : 0.01f;
		v = c_f / d;
		if (v > 30000.0f) v = 30000.0f;
		if (v < -30000.0f) v = -30000.0f;
		c_inv[r] = FX(v);
	}
	c_shade[1][0] = Col_Shade(Env.SunCol);
	c_shade[0][0] = Col_Shade(Env.ShadowCol);
	c_shade[1][1] = Col_Shade(Env.SunXSide);
	c_shade[0][1] = Col_Shade(Env.ShadowXSide);
	c_shade[1][2] = Col_Shade(Env.SunZSide);
	c_shade[0][2] = Col_Shade(Env.ShadowZSide);
	c_shade[1][3] = Col_Shade(Env.SunYMin);
	c_shade[0][3] = Col_Shade(Env.ShadowYMin);
	sky = Near8(BitmapCol_Make(PackedCol_R(Env.SkyCol), PackedCol_G(Env.SkyCol), PackedCol_B(Env.SkyCol), 0xFF));
	fog = Near8(BitmapCol_Make(PackedCol_R(Env.FogCol), PackedCol_G(Env.FogCol), PackedCol_B(Env.FogCol), 0xFF));

	for (sx = 0; sx < W; sx++) {
		float s = (sx + 0.5f - cx) / c_f, tdx, tdz, tmx, tmz;
		int x = c_PX >> 16, z = c_PZ >> 16, stx, stz, face = -1, steps = 0;
		int TDX, TDZ, TMX, TMZ, T0 = 0, K0 = 0x3FFFFFFF, MAXD = (int)maxd << 16;

		c_dx = fx + s * rx, c_dz = fz + s * rz;
		c_DX = FX(c_dx), c_DZ = FX(c_dz);
		c_out = low8 + sx;
		c_open = 1, c_oa[0] = 0, c_ob[0] = Hh;
		stx = c_dx > 0 ? 1 : -1;
		stz = c_dz > 0 ? 1 : -1;
		/* (the DDA in 16.16, a line no further than 2^13 blocks) */
		tdx = Math_AbsF(c_dx) > 1.0f / 8192 ? Math_AbsF(1.0f / c_dx) : 8192.0f;
		tdz = Math_AbsF(c_dz) > 1.0f / 8192 ? Math_AbsF(1.0f / c_dz) : 8192.0f;
		tmx = (c_dx > 0 ? x + 1 - c_px : c_px - x) * tdx;
		tmz = (c_dz > 0 ? z + 1 - c_pz : c_pz - z) * tdz;
		TDX = FX(tdx), TDZ = FX(tdz);
		TMX = FX(min(tmx, 8192.0f)), TMZ = FX(min(tmz, 8192.0f));
		while (c_open && T0 < MAXD && steps++ < 4096) {
			int T1, K1, nface;

			if (TMX < TMZ) {
				T1 = TMX;
				nface = stx > 0 ? FACE_XMIN : FACE_XMAX;
			} else {
				T1 = TMZ;
				nface = stz > 0 ? FACE_ZMIN : FACE_ZMAX;
			}
			K1 = Col_K(T1);
			Col_Cell(x, z, T0, T1, K0, K1, face);
			if (TMX < TMZ)
				x += stx, TMX += TDX;
			else
				z += stz, TMZ += TDZ;
			T0 = T1, K0 = K1;
			face = nface;
		}
		/* (what's left: the sky, fog toward the horizon) */
		for (i = 0; i < c_open; i++) {
			int split = ROW(c_h - 0.08f * Hh);

			cp.kind = 2;
			cp.flat = sky;
			if (c_oa[i] < split)
				Col_Fill(c_oa[i], min(c_ob[i], split));
			cp.flat = fog;
			if (c_ob[i] > split)
				Col_Fill(max(c_oa[i], split), c_ob[i]);
		}
	}
	frame3d = true;
	return true;
}
