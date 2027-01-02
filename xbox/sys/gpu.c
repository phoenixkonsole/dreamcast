/* What the video chip of the Xbox draws, for the PowerVR: corners through the programs or the fixed calculations of the chip, its "combiners" as the two
 * colours of a corner, textures into 16 bits. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include <stdlib.h>
#include "krnl.h"
#include "nv2a.h"
#include "draw.h"
#include "vsh.h"
static u32 R[0x800];                                /* the last value of every command */
#define F(m) (((float *)R)[(m) >> 2])
#define r(m) R[(m) >> 2]
static float attr[16][4];                           /* what corners have that do not come from memory */
static int load_slot, load_part, const_at;
static u32 base_tex[2], base_vert[2], base_colour, base_pal[2];

/* ---- the scene. Who draws into which picture, and what was last shown */
static u32 target; static int tw, th, screenlike; static float sx, sy; static int scene_used, blended;
static float layer; static int epoch; static u32 drew[8]; static int drew_n;
static float za, zb; static int z_known;            /* 1/w = za + zb * depth, as the last perspective had it */
static u32 clear_colour; static int dirty_state;
int gpu_drew(u32 a) { a &= 0x03FFFFFF; for (int i = 0; i < 8; i++) if (drew[i] == (a | 1)) return 1; return 0; }
static u32 scene_at, content, copied, shown_ = ~0u;               /* the surface for the screen that this scene is for, the one it was drawn into, where that was copied from, and the last one that was shown */
static int copying;                                 /* what is drawn now only copies the scene into another surface */
static void note(u32 a) { if (gpu_drew(a)) return; drew[drew_n++ & 7] = a | 1; }
static void remember(u32 a) { if (screenlike) scene_at = content = a; note(a); }
static void begin(void) { scene_used = 0; scene_at = content = copied = ~0u; copying = 0; blended = 0; epoch = 0; layer = 1; dirty_state = 1; }
static u32 tick;                                    /* textures are looked at once per picture, and those of this one stay where they are */
static void finish(void) { if (!scene_used) return; tick++; shown_ = copied != ~0u ? copied : content; draw_show(1); clock_picture(); nv_stats.shown++; begin(); }
void gpu_flip(u32 a) { if (scene_used && (a == ~0u || a == target || a == scene_at)) finish(); }       /* the picture before this one may become visible while this one is drawn: then nothing ends */
int gpu_open(void) { return scene_used; }
void gpu_finish(void) { finish(); }
/* Many programs draw into a surface of double width, and copy that to the screen as one large triangle. The PowerVR has the picture already */
static int reads(u32 a) { for (int i = 0; i < 4; i++) if (r(0x1B0C + i * 64) & 1 << 30 && r(0x1E70) >> i * 5 & 31 && ((base_tex[(r(0x1B04 + i * 64) & 3) == 2] + r(0x1B00 + i * 64)) & 0x03FFFFFF) == a) return 1; return 0; }
static void surface(int drawing) {
	u32 a = (base_colour + r(0x210)) & 0x03FFFFFF, p = r(0x20C) & 0xFFFF; int w = r(0x200) >> 16, h = r(0x204) >> 16, kind = r(0x208) >> 8 & 15, aa = r(0x208) >> 12 & 15, big = kind != 2 && w >= 320 && h >= 200;
	(void)p; copying = 0;
	if (big && drawing && scene_used && a != content && reads(content)) { copied = content; scene_at = content = a; copying = 1; } else if (big && drawing && scene_used && a == content && copied != ~0u && reads(copied)) copying = 1;
	else if (big && drawing && !scene_used && a != shown_ && reads(shown_)) copying = 1;            /* it was shown before it was copied */
	if (copying) note(a);
	if (big && scene_used && a != content) finish(); target = a; screenlike = big;
	tw = w; th = h; if (!w || !h) return; (void)aa; sx = 640.f / w; sy = 480.f / h;
}

/* ---- textures: into 16 bits, no larger than 512 points a side, 1024 for pictures that lie in lines; while space is short 256 */
#define TEXTURES 512
static struct Tex { u32 at, format, size, pal, sum; s16 id; u8 kind, alpha, laps, wide; u32 used; int w, h; } tex[TEXTURES]; static int tex_n;
/* Did a picture change? 256 words of it are looked at. What the Dreamcast packed meanwhile (mem_stamp) stays packed if it was seen before */
static u32 part(u32 a, u32 n, u32 step) {
	static struct { u32 a, n, step, stamp, sum; } seen[1024]; u32 st = mem_stamp(a), h = (a >> 7 ^ a >> 16 ^ n >> 5) & 1023, s = 0; if (st && seen[h].stamp == st && seen[h].a == a && seen[h].n == n && seen[h].step == step) return seen[h].sum;
	for (u32 i = 0; i + 4 <= n; i += step) s = (s << 5 | s >> 27) ^ G32(a + i); if (st) { seen[h].a = a; seen[h].n = n; seen[h].step = step; seen[h].stamp = st; seen[h].sum = s; } return s;
}
static u32 check(u32 a, u32 n) { u32 s = n, step = n / 256 * 4; if (step < 4) step = 4; for (u32 e = a + n; a < e; ) { u32 k = 65536 - (a & 65535); if (k > e - a) k = e - a; s = (s << 5 | s >> 27) * 3 + part(a, k, step); a += k; } return s; }
static u16 to565(u32 c) { return (c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 31); }
static u16 to4444(u32 c) { return (c >> 16 & 0xF000) | (c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 15); }
static u32 from565(u32 v) { u32 x = v >> 11, g = v >> 5 & 63, b = v & 31; return 0xFF000000 | (x << 3 | x >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }
static u32 spread(u32 v) { v = (v | v << 8) & 0x00FF00FF; v = (v | v << 4) & 0x0F0F0F0F; v = (v | v << 2) & 0x33333333; return (v | v << 1) & 0x55555555; }
static u32 swizzle(int x, int y, int lw, int lh) { int m = lw < lh ? lw : lh; u32 k = (1 << m) - 1; return spread(x & k) | spread(y & k) << 1 | (u32)((lw > lh ? x >> m : y >> m)) << (2 * m); }
static int limit = 512;
static u16 buf[256 * 256] __attribute__((aligned(32)));
static const u8 bytes_of[0x42] = { 1, 1, 2, 2, 2, 2, 4, 4, 0, 0, 0, 1, 0, 0, 0, 0, 2, 2, 4, 1, 0, 0, 2, 2, 0, 1, 2, 1, 2, 2, 4, 1, 2, 0, 0, 0, 2, 2, 0, 2, 2, 2, 4, 4, 2, 2, 4, 4, 2, 2, 2, 4, 2, 2, 4, 4, 0, 0, 4, 4, 4, 0, 0, 4, 4, 4 };
static int linear(int f) { return (f >= 0x10 && f <= 0x17) || (f >= 0x1B && f <= 0x25) || f == 0x2E || f == 0x30 || f == 0x31 || f == 0x34 || f == 0x35 || f == 0x36 || (f >= 0x3F && f <= 0x41); }
static int alpha_of(int f) { switch (f) { case 2: case 0x10: case 0x0C: return 1; case 1: case 4: case 6: case 0x0B: case 0x0E: case 0x0F: case 0x12: case 0x19: case 0x1A: case 0x1B: case 0x1D: case 0x1F: case 0x20: case 0x3A: case 0x3B: case 0x3C: case 0x3F: case 0x40: case 0x41: return 2; } return 0; }
static u32 point(u32 a, int f, u32 pal) {           /* one point as ARGB */
	u32 v;
	switch (f) {
	case 0: case 0x13: v = G8(a); return 0xFF000000 | v * 0x10101; case 1: case 0x1B: return G8(a) * 0x01010101u; case 0x19: case 0x1F: return G8(a) << 24 | 0xFFFFFF; case 0x1A: case 0x20: v = G16(a); return v >> 8 << 24 | (v & 255) * 0x10101;
	case 2: case 0x10: case 3: case 0x1C: { v = G16(a); u32 x = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; return (f == 2 || f == 0x10 ? (v >> 15) * 0xFF000000u : 0xFF000000u) | (x << 3 | x >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); }
	case 4: case 0x1D: v = G16(a); return (v >> 12) * 17u << 24 | (v >> 8 & 15) * 17 << 16 | (v >> 4 & 15) * 17 << 8 | (v & 15) * 17; case 5: case 0x11: return from565(G16(a));
	case 6: case 0x12: return G32(a); case 7: case 0x1E: return G32(a) | 0xFF000000; case 0x0B: return G32(pal + G8(a) * 4); case 0x3A: case 0x3F: v = G32(a); return (v & 0xFF00FF00) | (v & 255) << 16 | (v >> 16 & 255); case 0x3B: case 0x40: return __builtin_bswap32(G32(a)); case 0x3C: case 0x41: v = G32(a); return v >> 8 | v << 24;
	case 0x28: case 0x17: v = G16(a); return 0xFF000000 | v; case 0x29: case 0x16: v = G16(a); return 0xFF000000 | v >> 8 << 16 | (v & 255); case 0x27: v = G16(a); return 0xFF000000 | (v >> 10) * 4 << 16 | (v >> 5 & 31) * 8 << 8 | (v & 31) * 8;
	case 0x24: case 0x25: { u32 w = G32(a & ~3u); int odd = a >> 1 & 1, y = f == 0x24 ? (odd ? w >> 16 & 255 : w & 255) : odd ? w >> 24 : w >> 8 & 255, u = (f == 0x24 ? w >> 8 & 255 : w & 255), q = (f == 0x24 ? w >> 24 : w >> 16 & 255); int cb = u - 128, cr = q - 128, e = (y - 16) * 298 + 128, x = (e + 409 * cr) >> 8, g = (e - 100 * cb - 208 * cr) >> 8, b = (e + 516 * cb) >> 8;
#define CL(k) ((k) < 0 ? 0 : (k) > 255 ? 255 : (k))
		return 0xFF000000 | CL(x) << 16 | CL(g) << 8 | CL(b); }
	case 0x35: case 0x32: v = G16(a) >> 8; return 0xFF000000 | v * 0x10101;
	}
	return 0xFFFF00FF;
}
static void block(u32 a, int f, u16 *o, int pitch, int alpha4) {       /* DXT: 4 x 4 points */
	u64 al = 0; u32 at = a; if (f != 0x0C) { al = G32(a) | (u64)G32(a + 4) << 32; at = a + 8; }
	u32 c0 = G16(at), c1 = G16(at + 2), bits = G32(at + 4); u32 p[4] = { from565(c0), from565(c1) };
#define MIX(x, y, n, m, d) (((((x) & 0xFF00FF) * (n) + ((y) & 0xFF00FF) * (m)) / (d)) & 0xFF00FF)
	for (int i = 2; i < 4; i++) { p[i] = 0xFF000000; for (int s = 0; s < 24; s += 8) { u32 x = p[0] >> s & 255, y = p[1] >> s & 255, v = f != 0x0C || c0 > c1 ? i == 2 ? (2 * x + y) / 3 : (x + 2 * y) / 3 : i == 2 ? (x + y) / 2 : 0; p[i] |= v << s; } }
	if (f == 0x0C && c0 <= c1) p[3] = 0;
	u8 av[8]; if (f == 0x0F) { int x = al & 255, y = al >> 8 & 255; av[0] = x; av[1] = y; for (int i = 1; i < 7; i++) av[i + 1] = x > y ? (x * (7 - i) + y * i) / 7 : i < 5 ? (x * (5 - i) + y * i) / 5 : i == 5 ? 0 : 255; al >>= 16; }
	for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++, bits >>= 2) {
		u32 c = p[bits & 3]; if (f == 0x0E) { c = (c & 0xFFFFFF) | (u32)(al & 15) * 17 << 24; al >>= 4; } else if (f == 0x0F) { c = (c & 0xFFFFFF) | (u32)av[al & 7] << 24; al >>= 3; }
		o[y * pitch + x] = alpha4 == 2 ? to4444(c) : alpha4 == 1 ? (c >> 16 & 0x8000) | (c >> 9 & 0x7C00) | (c >> 6 & 0x3E0) | (c >> 3 & 31) : to565(c);
	}
}
static int room_for(const struct Tex *t, int w, int h, int kind, const u16 *p, int order) {       /* the ones that were not used for longest go */
	int id = -1; for (int tries = 0; tries < 48 && id < 0; tries++) { int old = -1; for (int k = 0; k < tex_n; k++) if (tex[k].id >= 0 && &tex[k] != t && tex[k].used != tick && (old < 0 || tex[k].used < tex[old].used)) old = k; if (old < 0) break; draw_free(tex[old].id); tex[old].id = -1; if (tries % 6 == 5) id = draw_texture(-1, w, h, kind, p, order); }
	return id < 0 ? draw_texture(-1, w, h, kind, p, order) : id;
}
static int tries_;
/* the middle of two colours; what cannot be seen has no say */
static u32 between(u32 a, u32 b) { if (!(a >> 24)) a = b & 0xFFFFFF; if (!(b >> 24)) b = a & 0xFFFFFF; return (a & b) + ((a ^ b) >> 1 & 0x7F7F7F7F); }
static struct Tex *texture(int s) {
	u32 b = 0x1B00 + s * 0x40, fm = r(b + 4), at = (base_tex[(fm & 3) == 2] + r(b)) & 0x03FFFFFF, size = r(b + 0x1C), palr = r(b + 0x20), pal = (base_pal[palr & 1] + (palr & ~63u)) & 0x03FFFFFF;
	int f = fm >> 8 & 255; if (f >= 0x42) return NULL;
	int lw = fm >> 20 & 15, lh = fm >> 24 & 15, lin = linear(f), dxt = f >= 0x0C && f <= 0x0F, w = lin ? (int)(size >> 16) : 1 << lw, h = lin ? (int)(size & 0xFFFF) : 1 << lh, pitch = r(b + 0x10) >> 16, by = bytes_of[f]; u32 key = lin ? size ^ (u32)pitch << 13 : 0;
	if (!w || !h || (!by && !dxt) || at >= RAM_SIZE) return NULL;
	u32 n = lin ? (u32)pitch * h : dxt ? (u32)((w + 3) / 4) * ((h + 3) / 4) * (f == 0x0C ? 8 : 16) : (u32)w * h * by; if (at + n > RAM_SIZE) n = RAM_SIZE - at;
	struct Tex *t = NULL; u32 fkey = fm & 0x0FFFFF04;
	static u16 look_at[256]; u32 hk = (at >> 7 ^ at >> 15) & 255; int i = look_at[hk]; if (i < tex_n && tex[i].at == at && tex[i].format == fkey && tex[i].size == key && (f != 0x0B || tex[i].pal == pal)) t = &tex[i];
	else for (i = 0; i < tex_n; i++) if (tex[i].at == at && tex[i].format == fkey && tex[i].size == key && (f != 0x0B || tex[i].pal == pal)) { t = &tex[i]; break; }
	if (t && t->used == tick) { look_at[hk] = i; return t->id < 0 ? NULL : t; }
	u32 sum = check(at, n) ^ (f == 0x0B ? check(pal, 1024) * 3 : 0);
	if (!t) { if (tex_n < TEXTURES) i = tex_n++; else { i = 0; for (int k = 1; k < tex_n; k++) if (tex[k].used < tex[i].used) i = k; draw_free(tex[i].id); } t = &tex[i]; t->id = -1; t->at = at; t->format = fkey; t->size = key; t->pal = pal; t->sum = ~sum; }
	look_at[hk] = i; t->used = tick; if (t->sum == sum && t->id >= 0) return t;
	t->sum = sum; t->w = w; t->h = h; t->alpha = alpha_of(f); int al = t->alpha; if (f == 0x0C) { al = t->alpha = 0; for (u32 k = 0; k < n; k += 8) if (G16(at + k) <= G16(at + k + 2)) { u32 v = G32(at + k + 4); if (v & v >> 1 & 0x55555555) { al = t->alpha = 1; break; } } }
	/* a smaller copy for the distance is there often: taken when this one is too large */
	int levels = fm >> 16 & 15, most = lin && limit > 256 ? 1024 : limit; u32 from = at; if (!lin) while (levels > 1 && (w > most || h > most) && w >= 8 && h >= 8) { from += dxt ? (u32)(w / 4) * (h / 4) * (f == 0x0C ? 8 : 16) : (u32)w * h * by; w >>= 1; h >>= 1; lw--; lh--; levels--; }
	/* Letters often lie in one long row, 2048 points and more: too wide for the PowerVR. Such a strip comes in several rows of 1024 one below the other, each half a row further than the
	 * one before, so that each letter is whole in one of them (laps; see polygon). And while there is enough space, pictures keep their 1024 points */
	t->laps = 0; if (limit == 256) t->wide = 0;         /* wide: 1: every point, 2: every second one */
	else if (!lin && !dxt && w > 512) for (int q = t->wide ? t->wide : 1; q < 3; q++) {
		int rows = w / q / 512 - 1, strip = w / q > 1024 && rows * h <= 512, high = 8; if (q == 2 && !strip) break; while (high < (strip ? rows * h : h)) high <<= 1;
		if (!t->wide && (strip || (w == 1024 && h <= 512)) && draw_space() > (q == 2 ? 64u << 10 : strip ? 192u << 10 : 1500u << 10) + high * 2048) t->wide = q; if (t->wide == q) { most = 1024; if (strip) { t->laps = rows; t->w = w / q; } break; }
	}
	int laps = t->laps, full = h; if (laps) h *= laps;
	int ow = 8, oh = 8; while (ow < w && ow < most) ow <<= 1; while (oh < h && oh < most) oh <<= 1; int order = 0, kind = al == 2 ? T_4444 : al == 1 ? T_1555 : T_565;
	int fits = ow * oh <= 65536, rows = fits ? oh : 65536 / ow & ~3, id = t->id;
	if (!fits) { id = draw_texture(id, ow, oh, kind, NULL, 0); if (id < 0) id = room_for(t, ow, oh, kind, NULL, 0); if (id < 0) { limit = 256; t->sum = ~sum; t->used = 0; t->id = -1; return tries_ ? NULL : (tries_ = 1, t = texture(s), tries_ = 0, t); } }
	for (int top = 0; top < oh; top += rows) {
		int end = top + rows; u16 *o = buf;
		if (laps) { memset(buf, 0, (end - top) * ow * 2); for (int y = top; y < end && y < h; y++) for (int x = 0; x < ow; x++) { int xx = (y / full * 512 + x) * t->wide; u32 c = point(from + swizzle(xx, y % full, lw, lh) * by, f, pal); if (t->wide == 2) c = between(c, point(from + swizzle(xx + 1, y % full, lw, lh) * by, f, pal)); buf[(y - top) * ow + x] = kind == T_4444 ? to4444(c) : kind == T_1555 ? (c >> 16 & 0x8000) | (c >> 9 & 0x7C00) | (c >> 6 & 0x3E0) | (c >> 3 & 31) : to565(c); } }
		else if (dxt && ow == w && oh == h && w >= 8 && h >= 8) { for (int y = top; y < end; y += 4) for (int x = 0; x < w; x += 4, from += f == 0x0C ? 8 : 16) block(from, f, buf + (y - top) * w + x, w, al); }
		else if (dxt) { static u16 b4[16]; static u32 was; was = ~0u; for (int y = top; y < end; y++) for (int x = 0; x < ow; x++) { int xx = x * w / ow, yy = y * h / oh; u32 q = from + ((yy >> 2) * ((w + 3) / 4) + (xx >> 2)) * (f == 0x0C ? 8 : 16); if (q != was) block(was = q, f, b4, 4, al); *o++ = b4[(yy & 3) * 4 + (xx & 3)]; } }
		else if (fits && !lin && by == 2 && f >= 2 && f <= 5 && f != 3 && ow == w && oh == h) { order = 1; kind = f == 2 ? T_1555 : f == 4 ? T_4444 : T_565; memcpy(buf, GP(from), w * h * 2); }
		else if (fits && !lin && ow == w && oh == h) { order = 1; if (f == 6 || f == 7) { const u32 *s = GP(from); if (al) for (int k = 0; k < w * h; k++) buf[k] = to4444(s[k]); else for (int k = 0; k < w * h; k++) buf[k] = to565(s[k]); } else for (int k = 0; k < w * h; k++) { u32 c = point(from + k * by, f, pal); buf[k] = al ? to4444(c) : to565(c); } }
		else for (int y = top; y < end; y++) for (int x = 0; x < ow; x++) { int xx = (x * 2 + 1) * w / (ow * 2), yy = (y * 2 + 1) * h / (oh * 2); u32 c = point(from + (lin ? (u32)yy * pitch + xx * by : swizzle(xx, yy, lw, lh) * by), f, pal); *o++ = kind == T_4444 ? to4444(c) : kind == T_1555 ? (c >> 16 & 0x8000) | (c >> 9 & 0x7C00) | (c >> 6 & 0x3E0) | (c >> 3 & 31) : to565(c); }
		if (!fits) draw_rows(id, top, rows, buf);
	}
	if (laps) h = full; nv_stats.textures++; nv_stats.texels += ow * oh;
	if (fits) { id = draw_texture(id, ow, oh, kind, buf, order); if (id < 0) id = room_for(t, ow, oh, kind, buf, order); }
	t->id = id; return id < 0 ? NULL : t;
}

/* ---- combiners. Their result is a sum: one part is multiplied with the texture and the other is not. That is what the PowerVR does with the
 * two colours of a corner. Both parts depend on the colours that the program of the corners made; how, is found out by trying it */
typedef struct { float t1, k[2][4][3]; } Model;     /* [with texture 0, without][channel][constant, colour 1, colour 2] */
static Model model; static int second, tex_matters, uses_fog, model_ok; static float fog_rgb[3];
static void combine(const float v0[4], const float v1[4], const float t[4][4], float out[4]) {
	float g[16][4]; memset(g, 0, sizeof g); int n = r(0x1E60) & 255, c0 = r(0x1E60) >> 12 & 15, c1 = r(0x1E60) >> 16 & 15; if (n > 8) n = 8;
	for (int i = 0; i < 3; i++) g[3][i] = (r(0x2A8) >> i * 8 & 255) / 255.f; g[3][3] = 1;
	memcpy(g[4], v0, 16); memcpy(g[5], v1, 16); for (int i = 0; i < 4; i++) memcpy(g[8 + i], t[i], 16); g[12][3] = t[0][3];
#define ARGB(d, v) do { u32 v_ = (v); (d)[0] = (v_ >> 16 & 255) / 255.f; (d)[1] = (v_ >> 8 & 255) / 255.f; (d)[2] = (v_ & 255) / 255.f; (d)[3] = (v_ >> 24) / 255.f; } while (0)
	for (int s = 0; s < n; s++) {
		float in[2][4][3]; ARGB(g[1], r(0xA60 + (c0 ? s : 0) * 4)); ARGB(g[2], r(0xA80 + (c1 ? s : 0) * 4));
		for (int a = 0; a < 2; a++) { u32 w = r((a ? 0x260 : 0xAC0) + s * 4); for (int i = 0; i < 4; i++) { u32 b = w >> (24 - i * 8) & 255, k = b & 15; for (int j = 0; j < (a ? 1 : 3); j++) { float x = a ? b & 16 ? g[k][3] : g[k][2] : b & 16 ? g[k][3] : g[k][j], p = x < 0 ? 0 : x; switch (b >> 5) { case 0: x = p; break; case 1: x = 1 - (p > 1 ? 1 : p); break; case 2: x = 2 * p - 1; break; case 3: x = 1 - 2 * p; break; case 4: x = p - .5f; break; case 5: x = .5f - p; break; case 7: x = -x; break; } in[a][i][j] = x; } } }
		u32 oc = r(0x1E40 + s * 4), oa = r(0xAA0 + s * 4); float ab[4], cd[4], sum[4];
		if (oc & 1 << 13) ab[0] = ab[1] = ab[2] = in[0][0][0] * in[0][1][0] + in[0][0][1] * in[0][1][1] + in[0][0][2] * in[0][1][2]; else for (int j = 0; j < 3; j++) ab[j] = in[0][0][j] * in[0][1][j];
		if (oc & 1 << 12) cd[0] = cd[1] = cd[2] = in[0][2][0] * in[0][3][0] + in[0][2][1] * in[0][3][1] + in[0][2][2] * in[0][3][2]; else for (int j = 0; j < 3; j++) cd[j] = in[0][2][j] * in[0][3][j];
		ab[3] = in[1][0][0] * in[1][1][0]; cd[3] = in[1][2][0] * in[1][3][0]; int left = g[12][3] >= .5f;
		for (int j = 0; j < 4; j++) { u32 o = j < 3 ? oc : oa; sum[j] = o & 1 << 14 ? left ? cd[j] : ab[j] : ab[j] + cd[j]; static const float by[8] = { 1, 1, 2, 2, 4, 4, .5f, .5f }; float m = by[o >> 15 & 7], sub = o >> 15 & 1 ? .5f : 0;
#define OUTC(x) (x = (x - sub) * m, x = x < -1 ? -1 : x > 1 ? 1 : x)
			OUTC(ab[j]); OUTC(cd[j]); OUTC(sum[j]); }
		for (int j = 0; j < 4; j++) { u32 o = j < 3 ? oc : oa; if (o >> 4 & 15) g[o >> 4 & 15][j] = ab[j]; if (o & 15) g[o & 15][j] = cd[j]; if (o >> 8 & 15) g[o >> 8 & 15][j] = sum[j]; }
		if (oc >> 19 & 1 && oc >> 4 & 15) g[oc >> 4 & 15][3] = ab[2]; if (oc >> 18 & 1 && oc & 15) g[oc & 15][3] = cd[2];
	}
	u32 f0 = r(0x288), f1 = r(0x28C); ARGB(g[1], r(0x1E20)); ARGB(g[2], r(0x1E24));
	if (!f0 && !f1) { memcpy(out, g[12], 16); return; }
	float e[3], fi[3], sp[3]; for (int j = 0; j < 3; j++) { float x = g[12][j], y = g[5][j]; if (f1 & 32) x = 1 - x; if (f1 & 64) y = 1 - y; sp[j] = x + y; if (f1 & 128 && sp[j] > 1) sp[j] = 1; if (sp[j] < 0) sp[j] = 0; }
#define FIN(w, s, j) ({ u32 b_ = (w) >> (s) & 255, k_ = b_ & 15; float x_ = k_ == 14 ? sp[j] : k_ == 15 ? e[j] * fi[j] : b_ & 16 ? g[k_][3] : g[k_][j]; if (x_ < 0) x_ = 0; b_ & 32 ? 1 - x_ : x_; })
	for (int j = 0; j < 3; j++) { e[j] = 0; fi[j] = 0; e[j] = FIN(f1, 24, j); fi[j] = FIN(f1, 16, j); }
	for (int j = 0; j < 3; j++) { float a = FIN(f0, 24, j), b = FIN(f0, 16, j), c = FIN(f0, 8, j), d = FIN(f0, 0, j); out[j] = a * b + (1 - a) * c + d; }
	{ u32 b = f1 >> 8 & 255; float x = b & 16 ? g[b & 15][3] : g[b & 15][2]; if (x < 0) x = 0; out[3] = b & 32 ? 1 - x : x; }
}
static void find_model_(int stages);
static void find_model(int stages) {                /* most programs take turns with a few of them */
	static const u16 parts[][2] = { { 0x260, 8 }, { 0x288, 2 }, { 0x2A4, 2 }, { 0xA60, 32 }, { 0x1E20, 2 }, { 0x1E40, 9 } };
	static struct { u32 key[56]; Model m; int second, tex, fog; float rgb[3]; } had[24]; static int had_n, next; u32 key[56], n = 0, h; key[n++] = stages; for (int i = 0; i < 6; i++) { memcpy(key + n, &r(parts[i][0]), parts[i][1] * 4); n += parts[i][1]; }
	for (h = 0; h < (u32)had_n; h++) if (!memcmp(had[h].key, key, sizeof key)) { model = had[h].m; second = had[h].second; tex_matters = had[h].tex; uses_fog = had[h].fog; memcpy(fog_rgb, had[h].rgb, 12); model_ok = 1; return; }
	find_model_(stages); h = next; next = (next + 1) % 24; if (had_n < 24) had_n++; memcpy(had[h].key, key, sizeof key); had[h].m = model; had[h].second = second; had[h].tex = tex_matters; had[h].fog = uses_fog; memcpy(had[h].rgb, fog_rgb, 12);
}
static void find_model_(int stages) {
	static const float zero[4], one[4] = { 1, 1, 1, 1 }; float o[3][2][4]; second = 0;
	float t[4][4]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t[i][j] = stages >> i & 1 ? 1 : j == 3 && !(stages >> i & 1);
	static const float *const c[3][2] = { { zero, zero }, { one, zero }, { zero, one } };
	for (int q = 0; q < 2; q++) { for (int j = 0; j < 4; j++) t[0][j] = stages & 1 ? 1 - q : j == 3; for (int k = 0; k < 3; k++) combine(c[k][0], c[k][1], t, o[k][q]); }
	tex_matters = 0;
	for (int j = 0; j < 4; j++) for (int k = 0; k < 3; k++) {
		float without = o[k][1][j], with = o[k][0][j] - without, w0 = o[0][1][j], x0 = o[0][0][j] - w0;
		model.k[0][j][k] = k ? with - x0 : with; model.k[1][j][k] = k ? without - w0 : without; if (fabsf(with) > .002f) tex_matters |= j < 3 ? 1 : 2;
	}
	/* does the second texture multiply, or is it added? */
	if (stages & 2) { float w1[4], w0[4], n0[4]; for (int j = 0; j < 4; j++) t[0][j] = 1; combine(one, zero, t, w1); for (int j = 0; j < 4; j++) t[1][j] = 0; combine(one, zero, t, w0); for (int j = 0; j < 4; j++) t[0][j] = 0; combine(one, zero, t, n0); float d = fabsf(w1[1] - w0[1]); second = d < .01f ? 0 : w0[1] < .01f || w0[1] < w1[1] * .3f ? 1 : 2; if (second == 1 && !(stages & 1)) second = 0; (void)n0; }
	u32 f = r(0x288); uses_fog = r(0x2A4) && ((f >> 24 & 31) == 0x13 || (f >> 24 & 15) == 3); for (int i = 0; i < 3; i++) fog_rgb[i] = (r(0x2A8) >> i * 8 & 255) / 255.f;
	if (second == 2) { for (int j = 0; j < 4; j++) { float v[4]; for (int q = 0; q < 4; q++) t[0][q] = t[1][q] = 0; combine(one, zero, t, v); (void)v; } }
	model_ok = 1;
}

/* ---- corners */
typedef struct { float x, y, z, w; float uv[2][2]; u32 argb, oargb; float pz; u8 out, side; s16 px, py; } Vert;       /* side: 1, 2, 4, 8: left, right, above, below of the picture; 16: far too large; 32: the distance is 1. px, py: the first point of the screen whose middle is not left of it, or above */
#define VERTS 2048
static Vert vert[VERTS]; static u32 tagv[VERTS]; static u32 draw_no = 1; static int stages, vprog, uv_linear[2]; static struct Tex *bound[2]; static int tex_of[2]; static u32 indices[32768]; static int index_n; static int inline_n; static u32 inline_at[16384];
static inline float half(s16 v) { return v < 0 ? v / 32768.f : v / 32767.f; }
#define AT32(a) any32(GP(a))
static void fetch_attr(int i, u32 fm, u32 a, float *o) {
	int n = fm >> 4 & 15; (void)i; const u8 *q = GP(a); static const float by = 1 / 255.f, by15 = 1 / 32767.f;
	switch (fm & 15) {
	case 2: if (!((u32)a & 3)) { const float *f = (const float *)q; if (n == 7) { o[0] = f[0]; o[1] = f[1]; o[2] = 0; o[3] = f[2]; return; } o[0] = f[0]; o[1] = n > 1 ? f[1] : 0; o[2] = n > 2 ? f[2] : 0; o[3] = n > 3 ? f[3] : 1; return; } break;
	case 0: { u32 v = AT32(a); o[0] = (s32)(v >> 16 & 255) * by; o[1] = (s32)(v >> 8 & 255) * by; o[2] = (s32)(v & 255) * by; o[3] = (s32)(v >> 24) * by; return; }
	case 4: if (n == 4) { for (int k = 0; k < 4; k++) o[k] = (s32)q[k] * by; return; } break;
	}
	o[0] = o[1] = o[2] = 0; o[3] = 1; if (n == 7) n = 3; if (n > 4) n = 4;
	switch (fm & 15) {
	case 1: for (int k = 0; k < n; k++) o[k] = (s16)any16(q + k * 2) * by15; break; case 2: for (int k = 0; k < n; k++) { u32 v = AT32(a + k * 4); memcpy(&o[k], &v, 4); } if ((fm >> 4 & 15) == 7) { o[3] = o[2]; o[2] = 0; } break;
	case 4: for (int k = 0; k < n; k++) o[k] = (s32)q[k] * by; break; case 5: for (int k = 0; k < n; k++) o[k] = (s16)any16(q + k * 2); break;
	case 6: { s32 v = AT32(a); o[0] = (v << 21 >> 21) / 1023.f; o[1] = (v << 10 >> 21) / 1023.f; o[2] = (v >> 22) / 511.f; break; }
	}
}
#if defined __sh__ && !defined __linux__
static inline __attribute__((always_inline)) float dot4(const float *m, const float *v) {
	register float a asm("fr4") = m[0], b asm("fr5") = m[1], c asm("fr6") = m[2], d asm("fr7") = m[3], e asm("fr8") = v[0], f asm("fr9") = v[1], g asm("fr10") = v[2], h asm("fr11") = v[3];
	asm("fipr fv8,fv4" : "+f"(d) : "f"(a), "f"(b), "f"(c), "f"(e), "f"(f), "f"(g), "f"(h)); return d;
}
static inline float over_root(float x) { asm("fsrra %0" : "+f"(x)); return x; }
#else
static inline float dot4(const float *m, const float *v) { return m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3] * v[3]; }
static inline float over_root(float x) { return 1 / sqrtf(x); }
#endif
static inline void clamp01(float *c, int n) { while (n--) { *c = *c < 0 ? 0 : *c > 1 ? 1 : *c; c++; } }
static inline __attribute__((always_inline)) void fixed_(float in[16][4], float o[16][4], int where) { /* the calculations of the chip without a program. where: only the place */
	const float *p = in[0], *cm = &F(0x680), *mv = &F(0x480); float cl[4]; for (int i = 0; i < 4; i++) cl[i] = dot4(cm + i * 4, p);
	float w = cl[3], iw = w == 0 ? 1e18f : 1 / w; for (int i = 0; i < 3; i++) o[0][i] = cl[i] * iw + (i < 2 ? F(0xA20 + i * 4) : F(0xA28)); o[0][3] = w; if (where) return;
	float e[4], n[3]; int light = r(0x314), gen = 0; for (int s = 0; s < 2; s++) if (bound[s]) gen |= r(0x3C0 + s * 16) | r(0x3C4 + s * 16); if (light || gen || r(0x2A4)) { for (int i = 0; i < 4; i++) e[i] = dot4(mv + i * 4, p); const float *im = &F(0x580); for (int i = 0; i < 3; i++) n[i] = im[i * 4] * in[2][0] + im[i * 4 + 1] * in[2][1] + im[i * 4 + 2] * in[2][2]; if (r(0x3A4)) { float l = n[0] * n[0] + n[1] * n[1] + n[2] * n[2]; if (l > 0) { l = over_root(l); n[0] *= l; n[1] *= l; n[2] *= l; } } }
	memcpy(o[3], in[3], 16); memcpy(o[4], in[4], 16);
	if (light) {
		u32 cmt = r(0x298), on = r(0x3BC); float d[4] = { 0 }, sp[3] = { 0 }; const float *vd = in[3];
		for (int i = 0; i < 3; i++) d[i] = F(0xA10 + i * 4) * ((cmt >> 2 & 3) == 1 ? vd[i] : 1) + ((cmt & 3) == 1 ? vd[i] : F(0x3A8 + i * 4));
		for (int l = 0; l < 8; l++) {
			int k = on >> l * 2 & 3; if (!k) continue; u32 b = l * 0x80; float L[3], at = 1;
			if (k == 1) for (int i = 0; i < 3; i++) L[i] = F(0x1034 + b + i * 4);
			else { float q = 0; for (int i = 0; i < 3; i++) { L[i] = F(0x105C + b + i * 4) - e[i]; q += L[i] * L[i]; } float dist = sqrtf(q); if (dist > F(0x1024 + b)) continue; at = 1 / (F(0x1068 + b) + F(0x106C + b) * dist + F(0x1070 + b) * q); dist = dist > 0 ? 1 / dist : 0; for (int i = 0; i < 3; i++) L[i] *= dist;
				if (k == 3) { float c = -(L[0] * F(0x104C + b) + L[1] * F(0x1050 + b) + L[2] * F(0x1054 + b)) ; (void)c; } }
			float nl = n[0] * L[0] + n[1] * L[1] + n[2] * L[2]; for (int i = 0; i < 3; i++) { d[i] += at * F(0x1000 + b + i * 4) * ((cmt >> 2 & 3) == 1 ? vd[i] : 1); if (nl > 0) d[i] += at * nl * F(0x100C + b + i * 4) * ((cmt >> 4 & 3) == 1 ? vd[i] : 1); }
			if (r(0x3B8) && nl > 0) { float H[3]; if (k == 1) for (int i = 0; i < 3; i++) H[i] = F(0x1028 + b + i * 4); else { H[0] = L[0]; H[1] = L[1]; H[2] = L[2] - 1; } float q = H[0] * H[0] + H[1] * H[1] + H[2] * H[2], nh = q > 0 ? (n[0] * H[0] + n[1] * H[1] + n[2] * H[2]) / sqrtf(q) : 0; if (nh > 0) { nh *= nh; nh *= nh; nh *= nh; nh *= nh; for (int i = 0; i < 3; i++) sp[i] += at * nh * F(0x1018 + b + i * 4); } }
		}
		d[3] = (cmt >> 4 & 3) == 1 ? vd[3] : F(0x3B4); memcpy(o[3], d, 16); memcpy(o[4], sp, 12); o[4][3] = in[4][3];
	}
	for (int s = 0; s < 2; s++) {
		if (!bound[s]) continue; float t[4]; memcpy(t, in[9 + s], 16); u32 g[3] = { r(0x3C0 + s * 16), r(0x3C4 + s * 16), r(0x3C8 + s * 16) };
		if (g[0] | g[1] | g[2]) {
			float q = e[0] * e[0] + e[1] * e[1] + e[2] * e[2]; q = q > 0 ? over_root(q) : 0; float u[3] = { e[0] * q, e[1] * q, e[2] * q }, nu = 2 * (n[0] * u[0] + n[1] * u[1] + n[2] * u[2]), R_[3] = { u[0] - n[0] * nu, u[1] - n[1] * nu, u[2] - n[2] * nu }, mm = R_[0] * R_[0] + R_[1] * R_[1] + (R_[2] + 1) * (R_[2] + 1), m = mm > 0 ? .5f * over_root(mm) : 0;
			for (int i = 0; i < 3; i++) switch (g[i]) { case 0x2400: t[i] = dot4(&F(0x840 + s * 64 + i * 16), e); break; case 0x2401: t[i] = dot4(&F(0x840 + s * 64 + i * 16), p); break; case 0x2402: t[i] = R_[i] * m + .5f; break; case 0x8512: t[i] = R_[i]; break; case 0x8511: t[i] = n[i]; break; }
		}
		if (r(0x420 + s * 4)) for (int i = 0; i < 4; i++) o[9 + s][i] = dot4(&F(0x6C0 + s * 64 + i * 16), t); else memcpy(o[9 + s], t, 16);
	}
	o[5][0] = r(0x2A0) == 0 ? in[4][3] : r(0x2A0) == 6 ? in[5][0] : fabsf(e[2]);
}
/* what is the same for all corners of a draw. plain: 1: both colours never change, 2: the first is the colour of the corner and the second never changes, 0: neither */
static struct { int plain, points; u32 argb, oargb; float front, su[2], sv[2], right, below; } fin;
#define PACK(c) ((u32)(s32)((c)[3] * 255) << 24 | (u32)(s32)((c)[0] * 255) << 16 | (u32)(s32)((c)[1] * 255) << 8 | (u32)(s32)((c)[2] * 255))
static void colours(const float *i0, const float *i1, float d, u32 *argb, u32 *oargb) {
	float c0[4], c1[4]; memcpy(c0, i0, 16); memcpy(c1, i1, 16); clamp01(c0, 4); clamp01(c1, 4);
	float f = 1; if (uses_fog) { switch (r(0x29C)) { case 0x2601: case 0x804: f = F(0x9C0) + d * F(0x9C4) - 1; break; case 0x800: case 0x802: f = exp2f(-fabsf(d * F(0x9C4)) * 8) ; break; default: f = F(0x9C0) + d * F(0x9C4) - 1; } f = f < 0 ? 0 : f > 1 ? 1 : f; }
	float q[2][4]; for (int k = 0; k < 2; k++) for (int j = 0; j < 4; j++) { const float *m = model.k[k][j]; q[k][j] = m[0] + m[1] * c0[j] + m[2] * c1[j]; if (uses_fog && j < 3) q[k][j] = q[k][j] * f + (k ? fog_rgb[j] * (1 - f) : 0); }
	if (!tex_matters) for (int j = 0; j < 4; j++) q[0][j] = q[1][j]; else if (!(tex_matters & 2)) q[0][3] = q[1][3];
	clamp01(q[0], 4); clamp01(q[1], 4); *argb = PACK(q[0]); *oargb = PACK(q[1]);
}
static void same_for_all(void) {
	static const float none[4]; int c0 = 0, other = uses_fog, c1 = 0;
	for (int j = 0; j < 4; j++) {
		int k = !tex_matters || (j == 3 && !(tex_matters & 2)); const float *m = model.k[k][j], *n = model.k[1][j];     /* m: for the first colour */
		if (fabsf(m[1]) > .002f) c0 = 1; if (fabsf(m[2]) > .002f || fabsf(n[2]) > .002f) c1 = 1; if (!(fabsf(m[0]) < .002f && fabsf(m[1] - 1) < .002f)) other |= 2; if (tex_matters && fabsf(n[1]) > .002f) other |= 4;
	}
	if (!tex_matters) other |= 8;                   /* the second colour follows the first, and is not shown */
	fin.plain = uses_fog || c1 || other & 4 ? 0 : !c0 ? 1 : other & 2 ? 0 : 2; colours(none, none, 0, &fin.argb, &fin.oargb);
	fin.front = F(0x394); fin.right = tw; fin.below = th; for (int s = 0; s < 2; s++) { fin.su[s] = bound[s] && uv_linear[s] ? 1.f / bound[s]->w : 1; fin.sv[s] = bound[s] && uv_linear[s] ? 1.f / bound[s]->h : 1; }
}
static inline u32 part255(float x) { return x > 0 ? x < 1 ? (u32)(s32)(x * 255) : 255 : 0; }
static void mixed(const float *a, const float *b, Vert *v) {      /* as colours(), without fog */
	float x[4], y[4]; for (int j = 0; j < 4; j++) { float p = a[j], q = b[j]; x[j] = p > 0 ? p < 1 ? p : 1 : 0; y[j] = q > 0 ? q < 1 ? q : 1 : 0; }
	static const u8 at[4] = { 16, 8, 0, 24 }; u32 c = 0, o = 0;
	for (int j = 0; j < 4; j++) { const float *n = model.k[1][j], *m = model.k[!tex_matters || (j == 3 && !(tex_matters & 2))][j]; c |= part255(m[0] + m[1] * x[j] + m[2] * y[j]) << at[j]; o |= part255(n[0] + n[1] * x[j] + n[2] * y[j]) << at[j]; }
	v->argb = c; v->oargb = o;
}
static void fixed(float in[16][4], float o[16][4]) { fixed_(in, o, 0); } static void fixed_place(float in[16][4], float o[16][4]) { fixed_(in, o, 1); }
static void paint_vert(Vert *v, float o[16][4]) {
	if (fin.plain == 1) { v->argb = fin.argb; v->oargb = fin.oargb; } else if (fin.plain) { const float *c = o[3]; v->argb = part255(c[3]) << 24 | part255(c[0]) << 16 | part255(c[1]) << 8 | part255(c[2]); v->oargb = fin.oargb; }
	else if (!uses_fog) mixed(o[3], o[4], v); else colours(o[3], o[4], o[5][0], &v->argb, &v->oargb);
	for (int s = 0; s < 2; s++) if (bound[s]) { const float *t = o[9 + tex_of[s]]; float a = t[0], b = t[1], q = t[3]; if (q != 1 && q != 0) { q = 1 / q; a *= q; b *= q; } v->uv[s][0] = a * fin.su[s]; v->uv[s][1] = b * fin.sv[s]; }
}
static void place_vert(Vert *v, float o[16][4]) {
	float w = o[0][3]; if (w == 0) w = 1; float x = o[0][0], y = o[0][1], z = o[0][2]; v->x = x; v->y = y; v->z = z; v->w = w;
	v->side = (x < 0) | (x > fin.right) << 1 | (y < 0) << 2 | (y > fin.below) << 3 | !(fabsf(x) < 1e6f && fabsf(y) < 1e6f) << 4 | (w == 1) << 5;
	if (fin.points && !(v->side & 16)) { v->px = (s32)(x * sx + 1023.5f) ; v->py = (s32)(y * sy + 1023.5f); if (v->side & 15) { v->px = x * sx < -1000 ? -2000 : x * sx > 2000 ? 4000 : v->px; v->py = y * sy < -1000 ? -2000 : y * sy > 2000 ? 4000 : v->py; } }
	v->out = w < 1e-6f || z * w < fin.front * w - fabsf(w) * .01f;
	float d = w == 1 ? 1 : 1 / w; if (!(d > 1e-7f)) d = 1e-7f; v->pz = d * layer;
	nv_stats.verts++;
}
#define in_ vsh_mem.in
#define out_ vsh_mem.out
static void (*vgo)(void);
static void fresh(void) { memset(out_, 0, sizeof out_); for (int i = 9; i < 13; i++) out_[i][3] = 1; out_[3][3] = out_[4][3] = 1; }
/* before the first corner of several: what stays the same for all of them */
static void prepare(void) {
	same_for_all(); fresh(); for (int k = 0; k < 16; k++) memcpy(in_[k], attr[k], 16); vgo = NULL; if (!vprog) return;
	u8 need[16] = { 15 }; for (int c = 0; c < 2; c++) for (int j = 0; j < 4; j++) if ((fabsf(model.k[0][j][1 + c]) > .002f && tex_matters & (j < 3 ? 1 : 2)) || fabsf(model.k[1][j][1 + c]) > .002f) need[3 + c] |= 1 << j;
	if (uses_fog) need[5] = 1; for (int s = 0; s < 2; s++) if (bound[s]) need[9 + tex_of[s]] = 11; vgo = vsh_ready(r(0x1EA0) & 255, need);
}
static void shade(Vert *v) { if (vgo) VSH_GO(vgo); else if (vprog) { fresh(); vsh_run(r(0x1EA0) & 255, in_, out_); } else fixed(in_, out_); place_vert(v, out_); paint_vert(v, out_); }
static u32 arr_at[16], arr_fm[16]; static u16 arr_on;
/* The corners of this draw. vert: the different ones, in the order they came; tagv, which: for a number, where it is. Many programs do not number their corners but write each
 * of them again for every triangle: those are found by what they are made of (alike), and calculated once. raw: where the corners lie if all their parts are together */
static u16 which[VERTS]; static int vert_n; static struct { u32 tag; u16 v; } alike[1024]; static const u32 *raw; static u32 raw_words; static int unlike;
static void corners_new(void) { vert_n = 0; if (!(++draw_no & 4095)) { memset(tagv, 0, sizeof tagv); memset(alike, 0, sizeof alike); draw_no++; } }
/* Which corners of a long list are alike does not change while the thing moves. So it is kept for some of them: shape[].same[k] is the first one that is like corner k. A few are
 * compared each time. now_shape: the one for this list, first: the number of its corner 0 */
#define LONG 4608
static struct { const u32 *at; u32 words, n, used; u16 same[LONG]; } shape[4]; static __typeof__(&shape[0]) now_shape; static u32 shape_first;
/* In a list of triangles many turn their back or are too small: for its corners only the place is calculated first, light and texture when one of its triangles is shown. unpainted: the number of the corner + 1 */
static u32 unpainted[VERTS]; static int lazy;
static void corners_begin(void) {
	u32 lo = ~0u, hi = 0, by = 0, ok = 1; for (int k = 0; k < 16; k++) if (arr_on >> k & 1) { if (arr_at[k] < lo) lo = arr_at[k]; if (arr_at[k] > hi) hi = arr_at[k]; if (by && by != arr_fm[k] >> 8) ok = 0; by = arr_fm[k] >> 8; }
	corners_new(); unlike = 0; now_shape = NULL; raw = ok && by && !((by | lo) & 3) && by <= 128 && hi - lo < by ? (const u32 *)GP(lo) : NULL; raw_words = by / 4;
}
static int alike_(const u32 *p, const u32 *q, u32 n) { while (n--) if (*p++ != *q++) return 0; return 1; }
static void shape_find(const u32 *at, u32 n) {
	static u32 clock; now_shape = NULL; if (!raw || n < 600 || n > LONG || at[n - 1] - at[0] != n - 1 || at[n / 2] - at[0] != n / 2) return; const u32 *p = raw + at[0] * raw_words; int old = 0;
	for (int k = 0; k < 4; k++) {
		if (shape[k].used < shape[old].used) old = k; if (shape[k].at != p || shape[k].words != raw_words || shape[k].n != n) continue;
		static u32 dice; int ok = 1; for (int j = 0; j < 12 && ok; j++) { dice = dice * 1103515245 + 12345; u32 x = (dice >> 8) % n; ok = alike_(p + x * raw_words, p + shape[k].same[x] * raw_words, raw_words); }
		if (!ok) { shape[k].used = 0; old = k; break; } shape[k].used = ++clock; now_shape = &shape[k]; shape_first = at[0]; return;
	}
	static s16 head_[1024]; memset(head_, 255, sizeof head_); __typeof__(&shape[0]) f = &shape[old]; u32 some = 0;
	for (u32 k = 0; k < n; k++) { const u32 *q = p + k * raw_words; u32 h = 0; for (u32 j = 0; j < raw_words; j++) h = (h << 5 | h >> 27) ^ q[j]; h = (h ^ h >> 11 ^ h >> 21) & 1023; if (head_[h] >= 0 && alike_(q, p + head_[h] * raw_words, raw_words)) { f->same[k] = head_[h]; some++; } else head_[h] = f->same[k] = k; }
	f->at = p; f->words = raw_words; f->n = n; f->used = ++clock; if (some > n / 4) { now_shape = f; shape_first = at[0]; } else { f->used = 0; f->at = NULL; }
}
static Vert *corner(u32 i) {
	if (now_shape) i = shape_first + now_shape->same[i - shape_first];
	u32 t = draw_no << 20 | (i & 0xFFFFF), k = i & (VERTS - 1); if (tagv[k] == t) return &vert[which[k]]; if (vert_n == VERTS) { corners_new(); t = draw_no << 20 | (i & 0xFFFFF); } tagv[k] = t;
	if (raw && unlike < 64 && !now_shape) {
		const u32 *p = raw + i * raw_words; u32 h = 0, n = raw_words; for (u32 q = 0; q < n; q++) h = (h << 5 | h >> 27) ^ p[q]; h = (h ^ h >> 11 ^ h >> 21) & 1023;
		if (alike[h].tag >> 20 == (draw_no & 4095)) { const u32 *o = raw + (alike[h].tag & 0xFFFFF) * n; u32 q = 0; while (q < n && o[q] == p[q]) q++; if (q == n) { unlike = -100000; return &vert[which[k] = alike[h].v]; } }
		alike[h].tag = t; alike[h].v = vert_n; unlike++;
	}
	u32 m = vert_n++; Vert *v = &vert[which[k] = m]; unpainted[m] = 0; if (lazy) { unpainted[m] = i + 1; fetch_attr(0, arr_fm[0], arr_at[0] + i * (arr_fm[0] >> 8), in_[0]); fixed_place(in_, out_); place_vert(v, out_); return v; }
	for (u32 on = arr_on, q = 0; on; on >>= 1, q++) if (on & 1) fetch_attr(q, arr_fm[q], arr_at[q] + i * (arr_fm[q] >> 8), in_[q]);
	shade(v); return v;
}

/* ---- pieces for the PowerVR */
static Look look[2]; static int passes; static u32 look_sum; static int flat_z;
static u8 depth_of(u32 f) { static const u8 m[8] = { F_NEVER, F_NEARER, F_SAME, F_NEAR_OR_SAME, F_LESS, F_NOT_SAME, F_NOT_NEARER, F_ALWAYS }; return m[f & 7]; }
static u8 blend_of(u32 f, int dst) { switch (f) { case 0: return B_ZERO; case 1: return B_ONE; case 0x300: return dst ? B_OTHER : B_ALPHA; case 0x301: return dst ? B_NOT_OTHER : B_REST; case 0x302: return B_ALPHA; case 0x303: return B_REST; case 0x304: return B_ONE; case 0x305: return B_ZERO; case 0x306: return dst ? B_ALPHA : B_OTHER; case 0x307: return dst ? B_REST : B_NOT_OTHER; } return B_ONE; }
static void wrap(Look *l, u32 m, int lin) { int u = m & 15, v = m >> 8 & 15; l->clamp_u = lin || u >= 3; l->clamp_v = lin || v >= 3; l->flip_u = u == 2; l->flip_v = v == 2; }
static void state(void) {
	surface(1); if (copying) { dirty_state = 0; return; } vprog = (r(0x1E94) & 3) == 2; stages = 0; int st = r(0x1E70);
	for (int i = 0; i < 4; i++) { int k = st >> i * 5 & 31; if (k && r(0x1B0C + i * 64) & 1 << 30 && k <= 7) stages |= 1 << i; }
	tex_of[0] = 0; tex_of[1] = 1; if (!(stages & 1) && stages) { }                  /* only the first two count */
	for (int i = 0; i < 2; i++) { bound[i] = NULL; if (stages >> i & 1 && (st >> i * 5 & 31) == 1) bound[i] = texture(i); uv_linear[i] = bound[i] && linear(r(0x1B04 + i * 64) >> 8 & 255); }
	find_model((bound[0] ? 1 : 0) | (bound[1] ? 2 : 0));
	Look *l = &look[0]; memset(look, 0, sizeof look); int ztest = r(0x30C), ab = r(0x304), at = r(0x300);
	l->tex = bound[0] && tex_matters ? bound[0]->id : -1; l->texalpha = (tex_matters & 2) != 0; l->offset = 1; l->depth = ztest ? depth_of(r(0x354)) : F_ALWAYS; l->write = ztest && r(0x35C); l->src = B_ONE; l->dst = B_ZERO; l->list = L_OPAQUE; if (!ztest) l->write = 0;
	if (bound[0]) { wrap(l, r(0x1B08), uv_linear[0]); l->smooth = (r(0x1B14) >> 24 & 15) != 1; }
	if (at && !ab) { u32 fn = r(0x33C) & 7; if ((fn == 4 || fn == 6) && r(0x340) < 250 && (r(0x340) || fn == 4)) { l->list = L_CUT; } }
	if (ab) { l->src = blend_of(r(0x344), 0); l->dst = blend_of(r(0x348), 1); if (l->src != B_ONE || l->dst != B_ZERO) l->list = L_BLEND; if (r(0x350) == 0x800B || r(0x350) == 0x800A) { l->src = B_ZERO; l->dst = B_NOT_OTHER; } }
	if (!(r(0x358) & 0x010101)) { l->list = L_BLEND; l->src = B_ZERO; l->dst = B_ONE; }
	if (l->list != L_BLEND && !ztest && blended) { l->list = L_BLEND; if (at) { l->src = B_ALPHA; l->dst = B_REST; } }
	if (l->list == L_BLEND && l->dst != B_ZERO) blended = 1;
	passes = 1; if (bound[1] && second) { Look *m = &look[1]; *m = *l; m->tex = bound[1]->id; m->list = L_BLEND; m->depth = ztest ? F_NEAR_OR_SAME : F_ALWAYS; m->write = 0; m->texalpha = 0; m->offset = 0; wrap(m, r(0x1B48), uv_linear[1]); m->smooth = (r(0x1B54) >> 24 & 15) != 1; if (second == 1) { m->src = B_OTHER; m->dst = B_ZERO; } else m->src = m->dst = B_ONE; passes = 2; blended = 1; }
	int cull = 0; if (r(0x308)) { int back = r(0x39C) != 0x404, ccw = r(0x3A0) == 0x901; cull = back ^ ccw ? 2 : 3; if (r(0x39C) == 0x408) cull = 4; } for (int i = 0; i < passes; i++) look[i].cull = cull;
	/* the area that may be drawn into, in squares of 32 points */
	u32 ch = r(0x2C0), cv = r(0x2E0); if (ch | cv) { int x0 = (ch & 0xFFFF) * sx / 32 + .5f, x1 = ((ch >> 16) + 1) * sx / 32 + .5f, y0 = (cv & 0xFFFF) * sy / 32 + .5f, y1 = ((cv >> 16) + 1) * sy / 32 + .5f; if (x1 > 20) x1 = 20; if (y1 > 15) y1 = 15; if ((x0 || y0 || x1 < 20 || y1 < 15) && x1 > x0 && y1 > y0) for (int i = 0; i < passes; i++) { look[i].tile[0] = x0; look[i].tile[1] = y0; look[i].tile[2] = x1; look[i].tile[3] = y1; } }
	arr_on = 0; for (int i = 0; i < 16; i++) { u32 f = r(0x1760 + i * 4); arr_fm[i] = f; if (f >> 4 & 15) { arr_on |= 1 << i; u32 o = r(0x1720 + i * 4); arr_at[i] = (base_vert[o >> 31] + (o & 0x7FFFFFFF)) & 0x0FFFFFFF; } }
	dirty_state = 0; (void)look_sum; (void)flat_z;
}
static void place(Vert *v, int same_w) {            /* the depth: 1/w, so that textures are right. Where w says nothing the depth of the Xbox counts */
	float max = F(0x398); if (!(max > 0)) max = 16777215.f;
	float d = v->z / max; float z = same_w ? z_known ? za + zb * d : 1.0001f - d : 1 / v->w; if (!(z > 1e-7f)) z = 1e-7f; v->pz = z * layer;
}
static inline void emit(Corner *c, const Vert *v, int s, int end) { c->flags = end ? END : VERTEX; c->x = v->x * sx; c->y = v->y * sy; c->z = v->pz; c->u = v->uv[s][0]; c->v = v->uv[s][1]; c->argb = s ? 0xFFFFFFFF : v->argb; c->oargb = s ? 0 : v->oargb; }
static void mix(Vert *o, const Vert *a, const Vert *b, float t) {     /* between a and b, in front of the perspective */
	float w = a->w + (b->w - a->w) * t, iw = w > 1e-9f ? 1 / w : 1e9f;
#define MX(f) o->f = (a->f * a->w + (b->f * b->w - a->f * a->w) * t) * iw
	MX(x); MX(y); MX(z); o->w = w > 1e-9f ? w : 1e-9f; for (int s = 0; s < 2; s++) for (int k = 0; k < 2; k++) o->uv[s][k] = a->uv[s][k] + (b->uv[s][k] - a->uv[s][k]) * t;
#define LC(f) { u32 q = 0; for (int s_ = 0; s_ < 32; s_ += 8) { float x = a->f >> s_ & 255, y = b->f >> s_ & 255; q |= (u32)(x + (y - x) * t) << s_; } o->f = q; }
	LC(argb) LC(oargb) o->out = 0;
}
static float near_of(const Vert *v) { float d = v->z * v->w - F(0x394) * v->w, e = v->w - 1e-3f; return d < e || v->w < 0 ? d < e ? d : e : d; }
static int lapped;                                  /* a picture of this draw lies in rows, see texture() */
static void polygon(Vert *const *v, int n, int same) { /* a fan */
	Vert tmp[12]; Vert *p[12]; int m = 0, some = 0; for (int i = 0; i < n; i++) some |= v[i]->out;
	if (some) {
		for (int i = 0; i < n; i++) { Vert *a = v[i], *b = v[(i + 1) % n]; float da = near_of(a), db = near_of(b); if (da >= 0) p[m++] = a; if ((da >= 0) != (db >= 0) && m < 11) { mix(&tmp[m], a, b, da / (da - db)); place(&tmp[m], same); p[m] = &tmp[m]; m++; } }
		if (m < 3) return;
	} else { m = n; for (int i = 0; i < n; i++) p[i] = v[i]; }
	float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f; for (int i = 0; i < m; i++) { if (!(fabsf(p[i]->x) < 1e6f && fabsf(p[i]->y) < 1e6f)) return; x0 = fminf(x0, p[i]->x); x1 = fmaxf(x1, p[i]->x); y0 = fminf(y0, p[i]->y); y1 = fmaxf(y1, p[i]->y); } if (x1 < 0 || y1 < 0 || x0 > tw || y0 > th) return;
	Vert moved[12]; if (lapped) for (int i = 0; i < m; i++) { moved[i] = *p[i]; p[i] = &moved[i]; }
	for (int s = 0; lapped && s < 2; s++) if (bound[s] && bound[s]->laps) {       /* which row of the strip has it all? */
		float lo = 1e9f, w = bound[s]->w, h = bound[s]->h; int rows = bound[s]->laps, high = 8; while (high < rows * (int)h) high <<= 1; for (int i = 0; i < m; i++) lo = fminf(lo, moved[i].uv[s][0]); if (!(fabsf(lo) < 1e4f)) continue;
		float whole = floorf(lo); int l = (int)((lo - whole) * w / 512); if (l >= rows) l = rows - 1;
		for (int i = 0; i < m; i++) { float *q = moved[i].uv[s], y = q[1] * h; y = y < .5f ? .5f : y > h - .5f ? h - .5f : y; q[0] = ((q[0] - whole) * w - l * 512) / 1024; q[1] = (y + l * h) / high; }
	}
	for (int s = 0; s < passes; s++) { draw_look(&look[s]); Corner *c = draw_room(m); int a = 0, b = m - 1, k = 0; /* zigzag: the strip turns like the polygon when it begins with 0, 1 */
		emit(c + k++, p[0], s, m == 1); a = 1; while (a <= b) { emit(c + k, p[a++], s, k == m - 1); k++; if (a <= b) { emit(c + k, p[b--], s, k == m - 1); k++; } } draw_done(m); }
	nv_stats.tris += m - 2;
}
static int same_depth(Vert *const *v, int n) { float w = v[0]->w; for (int i = 1; i < n; i++) if (v[i]->w != w) return 0; return w == 1 || !z_known; }
static void learn(const Vert *a, const Vert *b) {   /* how depth and distance belong together */
	float max = F(0x398), da, db; if (!(max > 0)) return; if (a->out || b->out) return; da = a->z / max; db = b->z / max; if (fabsf(da - db) < 1e-5f || a->w == b->w) return; float s = (1 / a->w - 1 / b->w) / (da - db); if (s < 0) { zb = s; za = 1 / a->w - s * da; z_known = 1; }
}
static void piece(Vert *const *v, int n) { int same = same_depth(v, n); if (!same && v[0]->w != v[1]->w) learn(v[0], v[1]); for (int i = 0; i < n; i++) place(v[i], same); polygon(v, n, same); }
static void line(Vert *a, Vert *b) { if (a->out || b->out) return; float dx = b->x - a->x, dy = b->y - a->y, l = sqrtf(dx * dx + dy * dy); if (l < .01f) { dx = 1; l = 1; } float q = (r(0x380) ? r(0x380) / 8.f : 1) * .5f; dx *= q / l; dy *= q / l; Vert t[4] = { *a, *b, *b, *a }; t[0].x += dy; t[0].y -= dx; t[1].x += dy; t[1].y -= dx; t[2].x -= dy; t[2].y += dx; t[3].x -= dy; t[3].y += dx; Vert *p[4] = { t, t + 1, t + 2, t + 3 }; int c = look[0].cull; look[0].cull = look[1].cull = 0; piece(p, 4); look[0].cull = look[1].cull = c; }
static void spot(Vert *a) { if (a->out) return; float s = r(0x43C) ? r(0x43C) / 16.f : .5f; if (r(0x31C) && r(0x318)) s = F(0xA3C) > 0 ? F(0xA3C) * .5f : s; Vert t[4] = { *a, *a, *a, *a }; for (int i = 0; i < 4; i++) { int x = i == 1 || i == 2, y = i >> 1; t[i].x += x ? s : -s; t[i].y += y ? s : -s; if (r(0x31C)) { t[i].uv[0][0] = x; t[i].uv[0][1] = y; } } Vert *p[4] = { t, t + 1, t + 2, t + 3 }; int c = look[0].cull; look[0].cull = look[1].cull = 0; piece(p, 4); look[0].cull = look[1].cull = c; }
static int prim;
static void strip(Vert *const *v, int n) {          /* all of it in front of the eye: as it is */
	int i = 0;
	while (i + 2 < n) {
		int k = i, some = 0; if (lapped) k = n + 1; while (k < n && k - i < 120) { some |= v[k]->out; if (some) break; k++; }
		if (!lapped && k - i >= 3) {
			int same = 1; for (int j = i + 1; j < k; j++) if (v[j]->w != v[i]->w) { same = 0; break; } same = same && (v[i]->w == 1 || !z_known); if (!same) learn(v[i], v[i + 1]); for (int j = i; j < k; j++) place(v[j], same);
			/* it must begin with an even triangle, or it turns the other way */
			for (int s = 0; s < passes; s++) { draw_look(&look[s]); Corner *c = draw_room(k - i + 1), *q = c; if (i & 1) emit(q++, v[i], s, 0); for (int j = i; j < k; j++) emit(q++, v[j], s, j == k - 1); draw_done(q - c); }
			nv_stats.tris += k - i - 2; i = k - 2; if (k == n) return; if (!v[k]->out) continue;
		}
		Vert *t[3] = { v[i + (i & 1)], v[i + 1 - (i & 1)], v[i + 2] }; piece(t, 3); i++;
	}
}
/* A list of triangles with numbered corners. Each corner is calculated once and stays where it is, triangles that show their back or lie outside are left out here, and those that
 * follow each other with a common side become a strip. What needs more care goes to piece() */
static Vert *row[124]; static int row_n;
static void row_end(void) {
	int n = row_n; if (!n) return; row_n = 0;
	for (int s = 0; s < passes; s++) { draw_look(&look[s]); Corner *c = draw_room(n); for (int k = 0; k < n; k++) { __builtin_prefetch(row[k + 1]); emit(c + k, row[k], s, k == n - 1); } draw_done(n); }
}
/* Does a small triangle have the middle of a point of the screen in it? If not, nobody would see it. When in doubt: yes */
static int seen_at_all(const Vert *a, const Vert *b, const Vert *c) {
	int l = a->px, h = l, t = a->py, u = t; if (b->px < l) l = b->px; else h = b->px; if (c->px < l) l = c->px; else if (c->px > h) h = c->px; if (b->py < t) t = b->py; else u = b->py; if (c->py < t) t = c->py; else if (c->py > u) u = c->py;
	h -= l; u -= t; if (!h || !u) return 0; if (h > 3 || u > 3) return 1;
	float x = l - 1022.5f, y = t - 1022.5f, ax = a->x * sx - x, ay = a->y * sy - y, bx = b->x * sx - x, by = b->y * sy - y, cx = c->x * sx - x, cy = c->y * sy - y;     /* from the first middle on */
	float abx = bx - ax, aby = by - ay, bcx = cx - bx, bcy = cy - by, cax = ax - cx, cay = ay - cy; if (abx * bcy - aby * bcx < 0) { abx = -abx; aby = -aby; bcx = -bcx; bcy = -bcy; cax = -cax; cay = -cay; }
	float e0 = aby * ax - abx * ay + .02f, e1 = bcy * bx - bcx * by + .02f, e2 = cay * cx - cax * cy + .02f;       /* >= 0: on the inner side */
	for (int j = 0; j < u; j++) { float p = e0 + abx * j, q = e1 + bcx * j, o = e2 + cax * j; for (int i = 0; i < h; i++) { if (p >= 0 && q >= 0 && o >= 0) return 1; p -= aby; q -= bcy; o -= cay; } }
	return 0;
}
static void paint(Vert *v) {
	u32 i = unpainted[v - vert]; if (!i) return; unpainted[v - vert] = 0; i--;
	for (u32 on = arr_on, q = 0; on; on >>= 1, q++) if (on & 1) fetch_attr(q, arr_fm[q], arr_at[q] + i * (arr_fm[q] >> 8), in_[q]);
	fixed(in_, out_); paint_vert(v, out_);
}
static void triangles(const u32 *at, int n) {
	int cull = look[0].cull, learnt = 0; Vert *next[3] = { NULL };
	for (int i = 0; i + 2 < n; i += 3, at += 3) {
		if (vert_n > VERTS - 6) { row_end(); corners_new(); next[0] = NULL; }
		Vert *a, *b, *c; if (next[0]) { a = next[0]; b = next[1]; c = next[2]; next[0] = NULL; } else { a = corner(at[0]); b = corner(at[1]); c = corner(at[2]); }
		if (a->side & b->side & c->side & 15) continue;
		if ((a->out | b->out | c->out) || (a->side | b->side | c->side) & 16 || (a->w == b->w && b->w == c->w && (a->side & 32 || !z_known))) { row_end(); paint(a); paint(b); paint(c); Vert t[3] = { *a, *b, *c }, *p[3] = { t, t + 1, t + 2 }; piece(p, 3); continue; }
		if (cull > 1) { float s = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y); if (cull == 2 ? s < 0 : s > 0) continue; }
		if (!seen_at_all(a, b, c)) continue;
		if (!learnt && a->w != b->w) { learn(a, b); learnt = 1; }
		nv_stats.tris++; paint(a); paint(b); paint(c);
		if (row_n) {
			Vert *x = row[row_n - 2], *y = row[row_n - 1]; if (row_n & 1) { Vert *t = x; x = y; y = t; }
			Vert *d = a == x && b == y ? c : b == x && c == y ? a : c == x && a == y ? b : NULL; if (d && row_n < 120) { row[row_n++] = d; continue; } row_end();
		}
		/* which side will the next one want? It follows the second and the third corner, the other way round */
		if (i + 5 < n) {
			Vert *p = next[0] = corner(at[3]), *q = next[1] = corner(at[4]), *o = next[2] = corner(at[5]);
#define HAS(u, v) ((p == (v) && q == (u)) || (q == (v) && o == (u)) || (o == (v) && p == (u)))
			if (!HAS(b, c)) { if (HAS(c, a)) { Vert *t = a; a = b; b = c; c = t; } else if (HAS(a, b)) { Vert *t = c; c = b; b = a; a = t; } }
		}
		row[0] = a; row[1] = b; row[2] = c; row_n = 3;
	}
	row_end();
}
static Vert *by_index(int i);
static void draw(int n, Vert *(*at)(int)) {
	if (!screenlike || copying || n < 1 || look[0].cull == 4) return;
	nv_stats.draws++; scene_used = 1; prepare(); remember(target); Vert *v[8]; lapped = (bound[0] && bound[0]->laps) || (bound[1] && bound[1]->laps);
	switch (prim) {
	case 1: for (int i = 0; i < n; i++) spot(at(i)); break; case 2: for (int i = 0; i + 1 < n; i += 2) { Vert a = *at(i); line(&a, at(i + 1)); } break; case 3: case 4: { Vert f = *at(0), a = f; for (int i = 1; i < n; i++) { Vert b = *at(i); line(&a, &b); a = b; } if (prim == 3) line(&a, &f); break; }
	case 5: if (at == by_index && !lapped) { shape_find(indices, n); lazy = !vprog && arr_on & 1; triangles(indices, n); lazy = 0; now_shape = NULL; break; } for (int i = 0; i + 2 < n; i += 3) { static Vert c[3]; for (int k = 0; k < 3; k++) { c[k] = *at(i + k); v[k] = &c[k]; } piece(v, 3); } break;
	case 6: case 9: { static Vert c[122]; static Vert *p[122]; for (int i = 0; i < n; i += 118) { int k = n - i < 120 ? n - i : 120; if (k < 3) break; for (int j = 0; j < k; j++) { c[j] = *at(i + j); p[j] = &c[j]; } strip(p, k); } break; }
	case 7: case 10: { static Vert c[3]; c[0] = *at(0); if (n > 1) c[1] = *at(1); for (int i = 2; i < n; i++) { c[2] = *at(i); v[0] = &c[0]; v[1] = &c[1]; v[2] = &c[2]; piece(v, 3); c[1] = c[2]; } break; }
	case 8: for (int i = 0; i + 3 < n; i += 4) { static Vert c[4]; for (int k = 0; k < 4; k++) { c[k] = *at(i + k); v[k] = &c[k]; } piece(v, 4); } break;
	}
}
static Vert *by_index(int i) { return corner(indices[i]); }
static u32 inl_size; static Vert inl;
static Vert *by_inline(int i) { u32 p = i * inl_size; for (int k = 0; k < 16; k++) if (arr_on >> k & 1) {
	/* the corner is in the list itself: put where fetch_attr() can read it */
	static const u8 by[8] = { 4, 2, 4, 0, 1, 2, 4, 0 }; u32 f = arr_fm[k], n = (f & 15) == 0 || (f & 15) == 6 ? 4 : (by[f & 7] * ((f >> 4 & 15) == 7 ? 3 : f >> 4 & 15) + 3) & ~3u; memcpy(GP(0xF000), (u8 *)inline_at + p, n); fetch_attr(k, f, 0xF000, in_[k]); p += n; }
	shade(&inl); return &inl; }
static float (*imm)[16][4]; static int imm_n, imm_room;
static Vert *by_immediate(int i) { memcpy(in_, imm[i], sizeof attr); shade(&inl); return &inl; }
static void flush(void) {
	if (index_n) { corners_begin(); fin.points = prim == 5; draw(index_n, by_index); }
	if (inline_n) { inl_size = 0; for (int k = 0; k < 16; k++) if (arr_on >> k & 1) { static const u8 by[8] = { 4, 2, 4, 0, 1, 2, 4, 0 }; u32 f = arr_fm[k]; inl_size += (f & 15) == 0 || (f & 15) == 6 ? 4 : (by[f & 7] * ((f >> 4 & 15) == 7 ? 3 : f >> 4 & 15) + 3) & ~3u; } if (inl_size) draw(inline_n * 4 / inl_size, by_inline); }
	if (imm_n) draw(imm_n, by_immediate);
	index_n = inline_n = imm_n = 0;
}
static void emit_immediate(void) { if (!prim) return; if (imm_n == imm_room) { void *p = realloc(imm, (imm_room = imm_room * 2 + 256) * sizeof *imm); if (!p) { imm_n = imm_room = 0; return; } imm = p; } memcpy(imm[imm_n++], attr, sizeof attr); }
static inline void add_index(u32 i) { if (index_n < 32768) indices[index_n++] = i; }

/* ---- a rectangle of one colour, and a new depth */
static void clear_(u32 what) {
	surface(0); int x0 = r(0x1D98) & 0xFFFF, x1 = (r(0x1D98) >> 16) + 1, y0 = r(0x1D9C) & 0xFFFF, y1 = (r(0x1D9C) >> 16) + 1, full = !x0 && !y0 && x1 >= tw && y1 >= th; if (!screenlike) return;
	if (full && what & 0xF0) finish();
	if (what & 1 && scene_used) { epoch++; layer = epoch < 6 ? layer * 262144.f : layer; blended = epoch ? 1 : blended; }   /* all that comes now is in front of what was */
	remember(target); if (!(what & 0x70)) { dirty_state = 1; return; }
	u32 c = r(0x1D90), f = r(0x208) & 15; if (f == 3) c = from565(c & 0xFFFF); else if (f < 3) { u32 v = c; c = (v >> 10 & 31) << 19 | (v >> 5 & 31) << 11 | (v & 31) << 3; }
	c |= 0xFF000000; clear_colour = c; scene_used = 1;
	Look l = { .tex = -1, .list = full || !blended ? L_OPAQUE : L_BLEND, .depth = F_ALWAYS, .write = full, .src = B_ONE, .dst = B_ZERO }; draw_look(&l); Corner *q = draw_room(4);
	for (int i = 0; i < 4; i++) q[i] = (Corner){ i == 3 ? END : VERTEX, (i & 1 ? x1 : x0) * sx, (i >> 1 ? y1 : y0) * sy, full ? 1e-10f : layer, 0, 0, c, 0 }; draw_done(4);
}

void gpu_reset(void) { memset(R, 0, sizeof R); for (int i = 0; i < 16; i++) { attr[i][0] = attr[i][1] = attr[i][2] = 0; attr[i][3] = 1; } for (int i = 0; i < 136; i++) vsh_changed(i); for (int i = 0; i < 4; i++) attr[3][i] = 1; F(0x398) = 16777215.f; memset(drew, 0, sizeof drew); for (int i = 0; i < tex_n; i++) if (tex[i].id >= 0) draw_free(tex[i].id); tex_n = 0; z_known = 0; target = 0; shown_ = ~0u; screenlike = 0; base_colour = 0; draw_show(0); begin(); index_n = inline_n = imm_n = prim = 0; }
void gpu_tick(void) { if (!scene_used) tick++; }
/* n commands at once. What only changes a register is most of it */
void gpu_methods(u32 m, u32 step, const u32 *v, u32 n) {
	if (!step) switch (m) {
		case 0x1800: if (index_n + n * 2 > 32768) n = (32768 - index_n) / 2; for (u32 *o = indices + index_n; n--; ) { u32 w = *v++; *o++ = w & 0xFFFF; *o++ = w >> 16; index_n += 2; } return;
		case 0x1818: if (inline_n + n > 16384) n = 16384 - inline_n; memcpy(inline_at + inline_n, v, n * 4); inline_n += n; return;
	}
	else if (m >= 0xB80 && m + n * 4 <= 0xC00) { if (const_at + n > 768) n = const_at < 768 ? 768 - const_at : 0; memcpy((u32 *)vsh_c + const_at, v, n * 4); const_at += n; return; }
	for (; n--; m += step) { u32 w = *v++; if (m < 0xB00 && m >= 0x21C) R[m >> 2] = w; else gpu_method(m, w); }
}
static void set_f(int a, int k, u32 v) { memcpy(&attr[a][k], &v, 4); }
void gpu_method(u32 m, u32 v) {
	R[m >> 2] = v;
	if (m >= 0x1800 && m < 0x1820) {                /* the most frequent ones */
		if (m == 0x1800) { add_index(v & 0xFFFF); add_index(v >> 16); } else if (m == 0x1808) add_index(v); else if (m == 0x1810) { u32 a = v & 0xFFFFFF, n = (v >> 24) + 1; while (n--) add_index(a++); } else if (m == 0x1818 && inline_n < 16384) inline_at[inline_n++] = v; return;
	}
	if (m >= 0xB00 && m < 0xB80) { if (load_slot < 136) { vsh_code[load_slot][load_part] = v; if (++load_part == 4) { vsh_changed(load_slot++); load_part = 0; } } return; }
	if (m >= 0xB80 && m < 0xC00) { if (const_at < 768) memcpy((u32 *)vsh_c + const_at, &v, 4); const_at++; return; }
	if (m >= 0x1500 && m < 0x1B00) {                /* corners one by one */
		static const float n[2] = { 1 / 255.f, 1 / 32767.f };
		if (m >= 0x1A00) { int a = (m - 0x1A00) >> 4, k = m >> 2 & 3; set_f(a, k, v); if (!a && k == 3) emit_immediate(); return; }
		if (m >= 0x1880 && m < 0x1900) { int a = (m - 0x1880) >> 3, k = m >> 2 & 1; set_f(a, k, v); if (k) { attr[a][2] = 0; attr[a][3] = 1; if (!a) emit_immediate(); } return; }
		if (m >= 0x1900 && m < 0x1940) { int a = (m - 0x1900) >> 2; attr[a][0] = (s16)v; attr[a][1] = (s16)(v >> 16); attr[a][2] = 0; attr[a][3] = 1; if (!a) emit_immediate(); return; }
		if (m >= 0x1940 && m < 0x1980) { int a = (m - 0x1940) >> 2; for (int k = 0; k < 4; k++) attr[a][k] = (v >> k * 8 & 255) * n[0]; if (!a) emit_immediate(); return; }
		if (m >= 0x1980 && m < 0x1A00) { int a = (m - 0x1980) >> 3, k = m >> 1 & 2; attr[a][k] = half((s16)v); attr[a][k + 1] = half((s16)(v >> 16)); if (!a && k) emit_immediate(); return; }
		if (m < 0x1510) { set_f(0, (m - 0x1500) >> 2, v); if (m == 0x1508) { attr[0][3] = 1; emit_immediate(); } return; }
		if (m >= 0x1518 && m < 0x1528) { set_f(0, (m - 0x1518) >> 2, v); if (m == 0x1524) emit_immediate(); return; }
		if (m >= 0x1530 && m < 0x153C) { set_f(2, (m - 0x1530) >> 2, v); return; } if (m == 0x1540) { attr[2][0] = half((s16)v); attr[2][1] = half((s16)(v >> 16)); return; } if (m == 0x1544) { attr[2][2] = half((s16)v); return; }
		for (int c = 0; c < 2; c++) { u32 b = 0x1550 + c * 0x20; if (m >= b && m < b + 16) { set_f(3 + c, (m - b) >> 2, v); return; } if (m >= b + 16 && m < b + 28) { set_f(3 + c, (m - b - 16) >> 2, v); attr[3 + c][3] = 1; return; } if (m == b + 28) { for (int k = 0; k < 4; k++) attr[3 + c][k] = (v >> k * 8 & 255) * n[0]; return; } }
		static const u16 tc[4] = { 0x1590, 0x15B8, 0x15E0, 0x1608 }, tc4[4] = { 0x15A0, 0x15C8, 0x15F0, 0x1620 };
		for (int s = 0; s < 4; s++) { if (m - tc[s] < 8) { set_f(9 + s, (m - tc[s]) >> 2, v); attr[9 + s][2] = 0; attr[9 + s][3] = 1; return; } if (m == tc[s] + 8u) { attr[9 + s][0] = (s16)v; attr[9 + s][1] = (s16)(v >> 16); attr[9 + s][2] = 0; attr[9 + s][3] = 1; return; } if (m - tc4[s] < 16) { set_f(9 + s, (m - tc4[s]) >> 2, v); return; } }
		if (m == 0x1698) { set_f(5, 0, v); return; }
	}
	switch (m) {
	case 0x184: base_tex[0] = base_pal[0] = dma_base(v); break; case 0x188: base_tex[1] = base_pal[1] = dma_base(v); break; case 0x194: base_colour = dma_base(v); break; case 0x19C: base_vert[0] = dma_base(v); break; case 0x1A0: base_vert[1] = dma_base(v); break;
	case 0x17FC: if (v) { if (v > 10) v = 0; prim = v; index_n = inline_n = imm_n = 0; state(); } else { flush(); prim = 0; } break;
	case 0x1D94: clear_(v); break;
	case 0x1E9C: load_slot = v; load_part = 0; break; case 0x1EA4: const_at = v * 4; break;
	case 0x210: dirty_state = 1; break;
	}
}
