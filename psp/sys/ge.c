/* The graphics processor of the PSP: reads its lists and makes polygons of them for the PowerVR.
 * (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * The PSP paints in the order of its list. The PowerVR sorts by three lists and by depth: first everything opaque, then what has holes, then
 * what is translucent. So the order is turned into depth here. What is drawn without a depth test gets a place nearer than all before
 * ("top"); what is drawn with one lies in a layer of its own that begins at the top of the moment, with the true 1/w times a factor, so
 * that textures keep their perspective. */
#include <math.h>
#include <string.h>
#include <stdlib.h>
#ifdef DREAMCAST
#include <malloc.h>
#else
#include <sys/mman.h>
#ifndef MAP_32BIT
#define MAP_32BIT 0                                 /* only 64-bit machines have it, others need none */
#endif
#endif
#include "psp.h"
#include "draw.h"
#include "native.h"
#ifdef DREAMCAST
#include <dc/matrix.h>
#include <dc/fmath.h>
#endif

#define CMD(n) (st.c[n])
#define VAL(n) (st.c[n] & 0xFFFFFF)
static struct State {
	u32 c[256]; float world[12], view[12], proj[16], tmat[12], bone[96]; u32 iw, iv, ip, it, ib; u32 offset, vaddr, iaddr;
} st;
static u8 clut[1024] __attribute__((aligned(16))); static u32 clut_no = 1;
static float f24(u32 v) { union { u32 u; float f; } b = { v << 8 }; return b.f; }
float view_sx = 4 / 3.f, view_sy = 352 / 272.f, view_ox = 0, view_oy = 64;
static u32 frame_no; static int changed, moved;      /* since the last look_set(): anything that decides how it looks; a matrix */

/* ---- the picture that is being made */
#define TOP_FIRST 0.015625f
#define TOP_LAST 1e10f
#define STEP 1.000015f
static struct { u32 addr; int any, shown, live, own; u32 when, width; } scene;
static float top, layer_s, layer_lo, layer_hi; static int layer;       /* layer: 1: 3D with depth since the depths were cleared; 2: flat ones, see below */
static struct { float n, top; } heap[32]; static int heaps;        /* flat ones with depth: nearness and where they were put, both rising */
static u32 fog_colour;
static void depth_new(void) { layer = 0; heaps = 0; }
int ge_models; static int made;
static void picture_new(void) { changed = 1; scene.live = draw_begin(); scene.any = scene.own = 0; top = TOP_FIRST; depth_new(); }
static float top_next(void) { top *= STEP; if (top > TOP_LAST) top = TOP_LAST; return top; }

/* ---- pictures that were drawn and may be used as textures */
#define TARGETS 12
static struct Target { u32 addr, width, when; int slot, w, h, fresh; } target[TARGETS];
static u32 shown_addr, shown_width, shown_format, shown_when, drawn_when; static int cpu_slot = -1, over_slot = -1, ge_used;
int draw_early; static u32 recent[4];                               /* buffers that were on the screen */
static struct Target *target_at(u32 a) { for (int i = 0; i < TARGETS; i++) if (target[i].slot >= 0 && target[i].addr == a) return &target[i]; return NULL; }
static void plain(Look *l) { memset(l, 0, sizeof *l); l->tex = -1; l->depth = F_ALWAYS; l->write = 1; l->src = B_ONE; l->env = E_MODULATE_ALPHA; l->tile[2] = 19; l->tile[3] = 14; }
static void quad(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, u32 c) {
	Corner *p = draw_room(4); for (int i = 0; i < 4; i++) p[i] = (Corner){ i == 3 ? END : VERTEX, i & 1 ? x1 : x0, i & 2 ? y1 : y0, z, i & 1 ? u1 : u0, i & 2 ? v1 : v0, c, 0 }; draw_done(4);
}
static void full(int slot, int w, int h, int list) { Look l; changed = 1; plain(&l); l.tex = slot; l.smooth = 1; l.env = E_REPLACE; l.clamp_u = l.clamp_v = 1; if (list == L_CUT) { l.list = L_CUT; l.texalpha = 1; l.depth = F_NEARER; l.smooth = 0; } draw_look(&l); quad(view_ox, view_oy, view_ox + 480 * view_sx, view_oy + 272 * view_sy, top_next(), 0, 0, 480.f / w, 272.f / h, ~0u); }
static void scene_to_texture(void) {
	if (!scene.any) return; struct Target *t = target_at(scene.addr);
	if (!t) { t = target; for (int i = 0; i < TARGETS; i++) { if (target[i].slot < 0) { t = &target[i]; break; } if (target[i].when < t->when) t = &target[i]; } t->addr = scene.addr; }
	t->width = scene.width; int w = 64, h = 64, sw = (VAL(0xD5) & 1023) + 1, sh = (VAL(0xD5) >> 10 & 1023) + 1; (void)sw; (void)sh; w = 512; h = 512; if (scene.any) { int bw = t->width ? t->width : 512; w = 64; while (w < bw && w < 512) w *= 2; h = w >= 512 ? 512 : w; }
	t->slot = draw_to_texture(t->slot, w, h); t->w = w; t->h = h; t->when = frame_no; t->fresh = 1; scene.any = 0; scene.addr = 0;
}
static void borders(void) { }
static u32 key_of(int format) { return format == 3 ? 0x5A13A55Au : 0x1A5B1A5Bu; }
static int keyed;                                   /* the colour of key_of() lies in a picture of the program */
static void show(void) {
	scene.shown = 1; drawn_when = vcount; borders();
	u32 size = 272 * shown_width * (shown_format == 3 ? 4 : 2); if (plat_written(scene.addr, size)) { keyed = 1; int s = draw_overlay(over_slot, AT(scene.addr), shown_width, shown_format, key_of(shown_format)); if (s >= 0) { over_slot = s; full(s, 512, 512, L_CUT); } plat_clean(scene.addr, size); }
	draw_show(); stats.shown++; frame_no++; made = 0; scene.any = 0; scene.addr = 0; ge_used = 1;
}
static u32 frame_hash(u32 a, int width, int format) { u32 h = a, step = format == 3 ? 4 : 2; for (int y = 0; y < 272; y += 1) for (u32 p = a + y * width * step + (y & 7) * 4, e = p + 480 * step - 32; p < e; p += 32) h = (h << 7 | h >> 25) + M32(p); return h; }
/* our own colour goes out of it again. 0: the program has painted nothing there */
static int unkey(void) {
	int some = 0; u32 key = key_of(shown_format); for (int y = 0; y < 272; y++) if (shown_format == 3) { u32 *p = (u32 *)AT(shown_addr) + y * shown_width; for (int x = 0; x < 480; x++) if (p[x] == key) p[x] = 0; else some |= p[x] != 0; } else { u16 *p = (u16 *)AT(shown_addr) + y * shown_width, k = key; for (int x = 0; x < 480; x++) if (p[x] == k) p[x] = 0; else some |= p[x] != 0; }
	return some;
}
static u32 cpu_hash; static int show_memory(int force) {        /* what the program has painted itself */
	if (!shown_addr || !plat_touched(shown_addr)) return 0; u32 h = frame_hash(shown_addr, shown_width, shown_format); if (!force && h == cpu_hash) return 0; cpu_hash = h; if (keyed) { int some = unkey(); cpu_hash = frame_hash(shown_addr, shown_width, shown_format); if (!some) return 0; }
	picture_new(); cpu_slot = draw_frame(cpu_slot, AT(shown_addr), shown_width, shown_format); if (cpu_slot >= 0) full(cpu_slot, 512, 512, L_OPAQUE); draw_show(); stats.shown++; frame_no++; drawn_when = vcount; return 1;
}
void ge_display(u32 a, u32 width, u32 format) {
	a = a ? VRAM_BASE | (a & 0x1FFFFF) | (a & 0x08000000 ? a & 0x0FFFFFFF : 0) : 0; if (a & 0x08000000) a &= 0x0BFFFFFF; int same = a == shown_addr; shown_addr = a; shown_width = width ? width : 512; shown_format = format; shown_when = vcount; if (!a) return;
	memmove(recent + 1, recent, 12); recent[0] = a;
	if (scene.any && scene.addr == a) { show(); return; }
	struct Target *t = target_at(a);
	if (t && t->fresh) { if (scene.any) scene_to_texture(); t = target_at(a); picture_new(); scene.addr = a; scene.width = shown_width; full(t->slot, t->w, t->h, L_OPAQUE); t->fresh = 0; show(); return; }
	if (!same && !ge_used && !scene.any) show_memory(0);
}
static int lists_busy(void);
void ge_vblank(void) {
	if (ge_used && vcount - drawn_when > 30) ge_used = 0;
	if (scene.any && scene.addr == shown_addr && !lists_busy() && vcount - shown_when > 1) { show(); return; }
	if (!scene.any && !ge_used) show_memory(0);
}
static void target_ready(void) {
	u32 a = VRAM_BASE | (VAL(0x9C) & 0x1FFFF0), width = VAL(0x9D) & 0x7FC;
	if (scene.addr == a) { scene.width = width; return; } if (scene.own && !scene.addr) { scene.addr = a; scene.width = width; scene.when = vcount; return; }
	if (scene.any) scene_to_texture();
	picture_new(); scene.addr = a; scene.width = width; scene.when = vcount; struct Target *t = target_at(a);
	if (t && t->fresh && a != shown_addr) { full(t->slot, t->w, t->h, L_OPAQUE); }
}

/* what comes before it is nearer than .125 to 1e3, see quake.c */
void ge_own_begin(void) { if (scene.any) show(); picture_new(); scene.any = scene.own = 1; scene.addr = 0; top = 1e3f; draw_early = 1; }

/* ---- textures */
#define TEXTURES 512
typedef struct Tex { u32 addr, form, size, sum, quick, clut, seen, pal_seen; s16 slot, pw, ph, ew, eh; u16 next; u8 kind, doubt, opaque, pal, binary, calm, moves; } Tex;      /* form: format, swizzled, width of its rows. pw, ph: only so much of it is there, see part_of() */
static Tex tex[TEXTURES]; static u16 tex_head[256]; static int texs = 1;
static u32 tex_bits(int f) { static const u8 b[] = { 16, 16, 16, 32, 4, 8, 16, 32, 4, 8, 8 }; return f < 11 ? b[f] : 32; }
void ge_written(u32 from, u32 n) { from &= 0x0FFFFFFF; u32 end = n == ~0u ? ~0u : from + n; for (int i = 1; i < texs; i++) if (tex[i].addr < end && tex[i].addr + tex[i].size > from) { tex[i].doubt = 1; if (n > 16 && n < 8u << 20) tex[i].calm = 0; } }
static u32 sum_of(u32 a, u32 n, int all) { const u32 *p = AT(a & ~3u), *e = p + n / 4; u32 h = n, k = all ? 1 : n > 2048 ? (n / 1024) | 1 : 4; if (!all) { for (; p < e; p += k) h = (h << 5 | h >> 27) + *p; return h; } for (; p + 4 <= e; p += 4) h = ((h << 5 | h >> 27) ^ p[0]) * 0x9E3779B1 + (p[1] ^ (p[2] << 7 | p[2] >> 25)) + (p[3] << 13 | p[3] >> 19); return h; }
static u32 c32(u32 c) { return (c & 0xFF00FF00) | (c & 255) << 16 | (c >> 16 & 255); }
static u32 c565(u32 c) { u32 r = c & 31, g = c >> 5 & 63, b = c >> 11; return 0xFF000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }
static u32 c1555(u32 c) { u32 r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31; return (c & 0x8000 ? 0xFF000000 : 0) | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); }
static u32 c4444(u32 c) { return ((c & 15) << 16 | (c & 0xF0) << 4 | (c >> 8 & 15) | (c >> 12) << 24) * 17; }
/* A program whose models stay as they are has its palettes at fixed places. They are only looked at, and copied when a texture is made with them */
static u32 clut_from, clut_n, clut_now, clut_look; static struct { u32 from, form, look, sum; } clut_known[128];
static void clut_real(void) { memcpy(clut, AT(clut_from), clut_n); clut_from = 0; }
static void clut_load(u32 a, u32 n) {
	if (!n || !good(a) || !good(a + n - 1)) return;
	if (ge_models) { const u32 *p = (const u32 *)AT(a); u32 look = n, step = n / 64; for (int i = 0; i < 16; i++) look = (look << 5 | look >> 27) + p[i * step]; if (clut_now == a && clut_look == look) return; if (clut_from && n < clut_n) clut_real(); clut_from = a; clut_n = n; clut_now = a; clut_look = look; clut_no++; changed = 1; return; }
	if (clut_from) clut_real(); clut_now = 0; if (memcmp(clut, AT(a), n)) { memcpy(clut, AT(a), n); clut_no++; changed = 1; }
}
static u32 clut_at(u32 i) { if (clut_from) clut_real(); u32 f = VAL(0xC5), k; k = ((i >> (f >> 2 & 31)) & (f >> 8 & 255)) | (f >> 16 & 31) << 4; if ((f & 3) == 3) return c32(((u32 *)clut)[k & 255]); u16 c = ((u16 *)clut)[k & 511]; return (f & 3) == 0 ? c565(c) : (f & 3) == 1 ? c1555(c) : c4444(c); }
static u32 clut_sum(int n) { static u32 no, form, sum[2]; u32 f = VAL(0xC5); int k = n > 16; if (no != clut_no || form != f) { no = clut_no; form = f; sum[0] = sum[1] = 0; } if (!sum[k]) { int q = (clut_now >> 6 ^ clut_now >> 13 ^ f >> 16 ^ k) & 127; u32 form = f * 2 + k; if (clut_now && clut_known[q].from == clut_now && clut_known[q].form == form && clut_known[q].look == clut_look) return sum[k] = clut_known[q].sum; if (clut_from) clut_real(); u32 h = f ^ 0x1234567; u32 from = (f >> 16 & 31) << 4, w = (f & 3) == 3 ? 4 : 2; u32 b = from * w, e = b + (f >> 2 & 31 ? 256u : (u32)n) * w; if (e > 1024) { e = 1024; if (b >= e) b = 0; } for (; b < e; b += 4) h = (h << 5 | h >> 27) * 33 + *(u32 *)(clut + b); sum[k] = h | 1; if (clut_now) { clut_known[q].from = clut_now; clut_known[q].form = form; clut_known[q].look = clut_look; clut_known[q].sum = h | 1; } } return sum[k]; }
void ge_colours(u32 *c) { for (int i = 0; i < 256; i++) c[i] = clut_at(i); }
/* palettes: 64 places for 16 colours, four of these rows together make 256 */
static struct { u32 sum, when; u8 opaque; } pal[64];
/* The picture before this one may not be drawn yet when the colours go to the chip: its places stay as they are */
static int palette(int n, int *opaque) {            /* the first of its 16 colours / 16, or -1: all are in use */
	u32 h = clut_sum(n); int w = n / 16, best = -1; if (scene.own) for (int i = 0; i < 48; i++) { pal[i].sum = 0; pal[i].when = frame_no + 1; }
	for (int i = 0; i < 64; i += w) if (pal[i].sum == h + w) { for (int k = 0; k < w; k++) pal[i + k].when = frame_no + 1; *opaque = pal[i].opaque; return i; }
	for (int i = 0; i < 64; i += w) { u32 m = 0; for (int k = 0; k < w; k++) if (pal[i + k].when > m) m = pal[i + k].when; if (m && m + 2 > frame_no) continue; if (n == 16 ? best < 0 || m < pal[best].when || (m == pal[best].when && i > best) : best < 0) best = i; }
	if (best < 0) return -1; static u32 c[256]; u32 all = 0xFF000000; for (int i = 0; i < n; i++) { c[i] = clut_at(i); all &= c[i]; }
	for (int k = 0; k < w; k++) { pal[best + k].sum = k ? 0 : h + w; pal[best + k].when = frame_no + 1; } pal[best].opaque = *opaque = all == 0xFF000000; draw_palette(best * 16, n, c); return best;
}
static u32 *work; static int work_size; static void *need(int n) { if (n > work_size) { free(work); work = malloc(n); work_size = work ? n : 0; } return work; }
static void dxt(const u8 *s, int f, int w, int h, int bw, u32 *o) {
	int bs = f == 8 ? 8 : 16; for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 4) {
		const u8 *b = s + ((by / 4) * (bw / 4) + bx / 4) * bs; u32 bits; memcpy(&bits, b, 4); u16 c0 = b[4] | b[5] << 8, c1 = b[6] | b[7] << 8; u32 c[4];
#define SW(c) (((c) >> 11) | ((c) & 0x7E0) | ((c) & 31) << 11)
		c[0] = c565(SW(c0)); c[1] = c565(SW(c1));
		for (int k = 0; k < 2; k++) { u32 r = 0xFF000000; for (int i = 0; i < 24; i += 8) { u32 x = c[0] >> i & 255, y = c[1] >> i & 255; r |= (c0 > c1 || f > 8 ? (k ? x + 2 * y : 2 * x + y) / 3 : k ? 0 : (x + y) / 2) << i; } c[2 + k] = r; } if (f == 8 && c0 <= c1) c[3] = 0;
		for (int y = 0; y < 4 && by + y < h; y++) for (int x = 0; x < 4 && bx + x < w; x++) {
			u32 p = c[bits >> (y * 8 + x * 2) & 3]; if (f == 9) { int a = b[8 + y * 2 + x / 2] >> (x & 1) * 4 & 15; p = (p & 0xFFFFFF) | a * 17u << 24; }
			else if (f == 10) { u64 ab = 0; for (int i = 0; i < 6; i++) ab |= (u64)b[8 + i] << i * 8; int a0 = b[14], a1 = b[15], k = ab >> ((y * 4 + x) * 3) & 7, a = k == 0 ? a0 : k == 1 ? a1 : a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1) / 7 : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5; p = (p & 0xFFFFFF) | (u32)a << 24; }
			o[(by + y) * w + bx + x] = p;
		}
	}
}
/* eight rows at a time, as pixels in rows: the original, or what was put in pieces of 16 bytes x 8 rows brought in order */
static u32 band_room[8 * 1024 + 8] __attribute__((aligned(32)));      /* also plains, which are never wanted at the same time */
static const u8 *band(const u8 *s, int y, int row, int swz, int need_bytes) {
	s += y * row; if (!swz || row < 16) return s; u8 *to = (u8 *)band_room;
	for (int x = 0; x < need_bytes; x += 16, s += 128) { const u32 *q = (const u32 *)s; u32 *d = (u32 *)(to + x); for (int k = 0; k < 8; k++, q += 4, d = (u32 *)((u8 *)d + row)) { d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; d[3] = q[3]; } } return to;
}
static inline u16 to_565(u32 c) { return (c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 31); }
static inline u16 to_1555(u32 c) { return (c >> 16 & 0x8000) | (c >> 9 & 0x7C00) | (c >> 6 & 0x3E0) | (c >> 3 & 31); }
static inline u16 to_4444(u32 c) { return (c >> 16 & 0xF000) | (c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 15); }
#define WORK (512 * 512 * 2 + 64)                   /* the largest texture with 16 bits, and no more: memory is short */
/* There is no room for it even when all others that are not needed are gone: every second point of every second row */
static int half_ok;
static int tex_put(int old, int w, int h, int format, const void *s, int pw, int ph) {
	if (!half_ok || w < 64 || h < 64 || (format & 15) == T_PAL4) return draw_texture(old, w, h, format, s, pw, ph);
	if ((format & 15) == T_PAL8) { const u8 *q = s; u8 *d = (u8 *)work; for (int y = 0; y < h; y += 2, q += w * 2) for (int x = 0; x < w; x += 2) *d++ = q[x]; }
	else { const u16 *q = s; u16 *d = (u16 *)work; for (int y = 0; y < h; y += 2, q += w * 2) for (int x = 0; x < w; x += 2) *d++ = q[x]; }
	return draw_texture(old, w / 2, h / 2, format, work, (pw + 1) / 2, (ph + 1) / 2);
}
static int tex_make(Tex *t, int f, int w, int h, int bw, int swz, int pal_ok) {       /* only its first pw x ph points, the rest is anything */
	int bits = tex_bits(f), row = bw * bits / 8, line = w * bits / 8, pw = t->pw, ph = t->ph, pl = pw * bits / 8; const u8 *s = AT(t->addr); int n = w * h; if (!need(WORK)) return -1; u16 *d = (u16 *)work; stats.uploads++;
	if (pal_ok) { u8 *o = (u8 *)work; if (!swz && row == line) return tex_put(t->slot, w, h, f == 4 ? T_PAL4 : T_PAL8, s, pw, ph); for (int y = 0; y < ph; y += 8) { const u8 *b = band(s, y, row, swz, pl); for (int k = 0; k < 8; k++, o += line) memcpy(o, b + k * row, pl); } return tex_put(t->slot, w, h, f == 4 ? T_PAL4 : T_PAL8, work, pw, ph); }
	t->opaque = 1; t->binary = 1;
	if (f < 3) {
		u32 all = ~0u; t->binary = f == 1;
		if (!swz && row == line && w >= 8) { int s_ = tex_put(t->slot, w, h, (f == 0 ? T_565 : f == 1 ? T_1555 : T_4444) | T_TURN, s, pw, ph); u32 m = f == 1 ? 0x80008000 : f == 2 ? 0xF000F000 : 0; t->opaque = (draw_all & m) == m; return s_; }
		for (int y = 0; y < ph; y += 8) { const u8 *b = band(s, y, row, swz, pl); for (int k = 0; k < 8; k++, b += row) { const u32 *p = (const u32 *)b; u32 *o = (u32 *)d; d += w;
			if (f == 0) for (int x = 0; x < pw; x += 2) { u32 c = *p++; *o++ = (c & 0x07E007E0) | (c & 0x001F001F) << 11 | (c >> 11 & 0x001F001F); }
			else if (f == 1) for (int x = 0; x < pw; x += 2) { u32 c = *p++; all &= c; *o++ = (c & 0x83E083E0) | (c >> 10 & 0x001F001F) | (c & 0x001F001F) << 10; }
			else for (int x = 0; x < pw; x += 2) { u32 c = *p++; all &= c; *o++ = (c & 0xF0F0F0F0) | (c >> 8 & 0x000F000F) | (c & 0x000F000F) << 8; } } }
		if (f == 1) t->opaque = (all & 0x80008000) == 0x80008000; else if (f == 2) t->opaque = (all & 0xF000F000) == 0xF000F000; return tex_put(t->slot, w, h, f == 0 ? T_565 : f == 1 ? T_1555 : T_4444, work, pw, ph);
	}
	u32 any = 0, all = ~0u; static u16 lut[256]; static u32 dx[8 * 512]; int form;      /* first the alpha: it decides about the format */
#define SEE(c) do { u32 a_ = (c) >> 24; all &= a_; any |= a_ != 0 && a_ < 240; } while (0)
	if (f == 3) for (int y = 0; y < ph; y += 8) { const u8 *b = band(s, y, row, swz, pl); for (int k = 0; k < 8; k++, b += row) { const u32 *p = (const u32 *)b; for (int x = 0; x < pw; x++) SEE(p[x]); if (!(all & 255) && any) goto seen; } }
	else if (f < 8) { int m = f == 4 ? 16 : 256; if (f > 5) { u32 c = clut_at(0); all = any = 0; if ((VAL(0xC5) & 3) == 0) all = 255; else if ((VAL(0xC5) & 3) > 1) any = 1; (void)c; } else for (int i = 0; i < m; i++) { u32 c = clut_at(i); SEE(c); } }
	else if (f == 8) { all = 255; for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) { const u16 *b = (const u16 *)(s + ((y / 4) * (bw / 4) + x / 4) * 8); if (b[2] <= b[3]) { u32 m; memcpy(&m, b, 4); if (m & m >> 1 & 0x55555555) { all = 0; goto seen; } } } }
	else for (int y = 0; y < h; y += 4) { dxt(s + y / 4 * (bw / 4) * 16, f, w, 4, bw, dx); for (int i = 0; i < w * 4; i++) SEE(dx[i]); if (!(all & 255) && any) goto seen; }
seen:
	t->opaque = (all & 255) == 255; t->binary = !any; form = t->opaque ? T_565 : !any ? T_1555 : T_4444;
#define AS(c) (form == T_565 ? to_565(c) : form == T_1555 ? to_1555(c) : to_4444(c))
	if (f == 4 || f == 5) for (int i = 0; i < (f == 4 ? 16 : 256); i++) { u32 c = clut_at(i); lut[i] = AS(c); }
	for (int y = 0; y < ph; y += 8) {
		if (f >= 8) { dxt(s + y / 4 * (bw / 4) * (f == 8 ? 8 : 16), f, w, 8, bw, dx); for (int i = 0; i < w * 8; i++) { u32 c = dx[i]; *d++ = AS(c); } continue; }
		const u8 *b = band(s, y, row, swz, pl);
		for (int k = 0; k < 8; k++, b += row, d += w - pw) {
			if (f == 3) { const u32 *p = (const u32 *)b; if (form == T_565) for (int x = 0; x < pw; x++) { u32 c = p[x]; *d++ = (c & 0xF8) << 8 | (c >> 5 & 0x7E0) | (c >> 19 & 31); } else if (form == T_1555) for (int x = 0; x < pw; x++) { u32 c = p[x]; *d++ = (c >> 16 & 0x8000) | (c & 0xF8) << 7 | (c >> 6 & 0x3E0) | (c >> 19 & 31); } else for (int x = 0; x < pw; x++) { u32 c = p[x]; *d++ = (c >> 16 & 0xF000) | (c & 0xF0) << 4 | (c >> 8 & 0xF0) | (c >> 20 & 15); } }
			else if (f == 5) for (int x = 0; x < pw; x++) *d++ = lut[b[x]]; else if (f == 4) for (int x = 0; x < pw; x += 2) { u32 c = b[x >> 1]; *d++ = lut[c & 15]; *d++ = lut[c >> 4]; }
			else for (int x = 0; x < pw; x++) { u32 c = clut_at(f == 7 ? ((const u32 *)b)[x] : ((const u16 *)b)[x]); *d++ = AS(c); }
		}
	}
	(void)n; return tex_put(t->slot, w, h, form, work, pw, ph);
}
static struct { int slot, pal, opaque, binary; float u0, v0, su, sv; } now_tex;       /* of this primitive; u0..: for pieces of a drawn picture */
static void tex_drop(Tex *t) { if (t->slot >= 0) draw_free(t->slot); t->slot = -1; }
/* Pages of the program need the video memory: textures that no picture showed for a while give theirs, they can be made again. It comes in the
 * middle of an exception, also while a texture is being made: not that one */
static Tex *tex_now;
int ge_less(void) { int n = 0; for (int i = 1; i < texs; i++) if (&tex[i] != tex_now && tex[i].slot >= 0 && tex[i].seen <= frame_no) { tex_drop(&tex[i]); n++; }
	for (int i = 0; i < TARGETS; i++) if (target[i].slot >= 0 && target[i].addr && target[i].addr != scene.addr && target[i].when + 60 < frame_no) { draw_free(target[i].slot); target[i].slot = -1; target[i].addr = 0; n++; } return n; }
/* A picture that changes all the time (a film, or what the program paints itself) lies in a texture that is often much larger. What is drawn of it
 * says how much of it is needed; only so much is looked through and brought over. 0: all of it */
static int want_w, want_h, now_w, now_h; static Tex *now_part;
static int tex_ready(void) {
	u32 a = (VAL(0xA0) & 0xFFFFF0) | (VAL(0xA8) & 0x0F0000) << 8, size = VAL(0xB8); int bw = VAL(0xA8) & 0x7FF, w = 1 << (size & 15), h = 1 << (size >> 8 & 15), f = VAL(0xC3) & 15, swz = VAL(0xC2) & 1;
	now_part = NULL; now_tex.slot = -1; now_tex.pal = 0; now_tex.opaque = 1; now_tex.binary = 0; now_tex.u0 = now_tex.v0 = 0; now_tex.su = now_tex.sv = 1;
	if (w > 512) w = 512; if (h > 512) h = 512; if (bw > 1024) bw = 1024; if (f > 10) return 0; if (bw < w && f < 8 && !swz) { if (!bw) bw = w; }
	if ((a & 0x0F000000) == 0x04000000) a = VRAM_BASE | (a & 0x1FFFFF);
	if (f < 4) for (int i = 0; i < TARGETS; i++) {  /* a picture that was drawn before */
		struct Target *t = &target[i]; if (t->slot < 0 || a < t->addr || !t->width) continue; u32 o = (a - t->addr) / (tex_bits(f) / 8); int x = o % t->width, y = o / t->width; if (y >= 272 || y >= t->h || (a != t->addr && bw != (int)t->width)) continue;
		now_tex.slot = t->slot; now_tex.u0 = (float)x / t->w; now_tex.v0 = (float)y / t->h; now_tex.su = (float)w / t->w; now_tex.sv = (float)h / t->h; t->when = frame_no; return 1;
	}
	int bits = tex_bits(f); u32 bytes = f >= 8 ? (u32)((bw > w ? bw : w) * ((h + 3) & ~3) * bits / 8) : (u32)(bw * h * bits / 8); if (!good(a) || !good(a + bytes - 1)) return 0;
	if (w < 8 || h < 8) { if (w < 8) w = 8; if (h < 8) h = 8; now_tex.su = (float)(1 << (size & 15)) / w; now_tex.sv = (float)(1 << (size >> 8 & 15)) / h; }
	int p = -1, opaque = 0, lut = f >= 4 && f < 8; if (f == 4) p = palette(16, &opaque); else if (f == 5) p = palette(256, &opaque);
	u32 form = f | swz << 4 | bw << 5 | (u32)__builtin_ctz(w) << 16 | (u32)__builtin_ctz(h) << 20 | (u32)(p >= 0) << 24, cs = lut && p < 0 ? clut_sum(f == 4 ? 16 : 256) : 0;
	u32 k = (a >> 4 ^ a >> 12 ^ form ^ cs) & 255; Tex *t = NULL; for (int i = tex_head[k]; i; i = tex[i].next) if (tex[i].addr == a && tex[i].form == form && tex[i].clut == cs) { t = &tex[i]; break; }
	tex_now = t; if (!t) {
		int i; if (texs < TEXTURES) i = texs++; else { i = 1; for (int j = 2; j < TEXTURES; j++) if (tex[j].seen < tex[i].seen) i = j; Tex *o = &tex[i]; tex_drop(o); u32 q = (o->addr >> 4 ^ o->addr >> 12 ^ o->form ^ o->clut) & 255; u16 *l = &tex_head[q]; while (*l != i) l = &tex[*l].next; *l = o->next; }
		t = &tex[i]; memset(t, 0, sizeof *t); t->addr = a; t->form = form; t->clut = cs; t->size = bytes; t->slot = -1; t->next = tex_head[k]; tex_head[k] = i; t->doubt = 2; t->pw = w; t->ph = h; tex_now = t;
	}
	if (t->moves > 2 && f < 8 && w >= 64 && h >= 64) {          /* never less than it was once */
		int pw = want_w && want_w < w ? (want_w + 15) & ~15 : w, ph = want_h && want_h < h ? (want_h + 7) & ~7 : h; if (pw < t->ew) pw = t->ew; if (ph < t->eh) ph = t->eh; t->ew = pw; t->eh = ph;
		if (pw != t->pw || ph != t->ph) { t->pw = pw; t->ph = ph; t->doubt = 3; } now_part = t; now_w = w; now_h = h; bytes = bw * ph * bits / 8;
	}
	if (t->seen != frame_no + 1 || t->doubt >= 2) {  /* once a picture: is it still the same? */
		u32 q = sum_of(a, bytes, 0); int same = q == t->quick && t->slot >= 0 && t->doubt != 3;
		/* a program that says "everything may have changed" for each picture: a large texture that never did is then looked through in full
		 * every 32nd time only; the quick look is for every picture */
		if (same && (t->doubt ? t->doubt == 2 || t->calm < 8 || bytes < 8192 || (frame_no + (t - tex)) % 32 == 0 : (frame_no + (t - tex)) % 32 == 0)) { same = sum_of(a, bytes, 1) == t->sum; if (same && t->calm < 255) t->calm++; }
		if (!same) t->calm = 0;
		if (!same) {
			if (t->slot >= 0 && t->moves < 255) t->moves++; t->sum = t->moves > 8 && q != t->quick ? 0 : sum_of(a, bytes, 1); t->quick = q; int s = tex_make(t, f, w, h, bw, swz, p >= 0);
			for (int i = 1; s < 0 && i < texs; i++) if (&tex[i] != t && tex[i].slot >= 0 && tex[i].seen + 3 < frame_no) { tex_drop(&tex[i]); if (i % 16 == 15 || i == texs - 1) s = tex_make(t, f, w, h, bw, swz, p >= 0); }
			if (s < 0) { half_ok = 1; s = tex_make(t, f, w, h, bw, swz, p >= 0); half_ok = 0; }
			t->slot = s; stats.tex++;
		}
		t->doubt = 0; t->seen = frame_no + 1;
	}
	if (t->slot < 0) return 0; now_tex.slot = t->slot; now_tex.pal = p < 0 ? 0 : p; now_tex.opaque = p >= 0 ? opaque : t->opaque; now_tex.binary = t->binary; return 1;
}

/* ---- corners of the program */
typedef struct { float x, y, z, w, u, v; u32 argb, more; } Vtx;       /* x y z w: before the division; fog in the upper byte of more */
typedef struct { float p[3], n[3], t[2], w[8]; u32 c; } Raw;      /* c: ABGR as the PSP has it */
static struct { int t, c, n, p, w, i, nw, nm, through, ot, oc, on, op, size; u32 form; float st, sp, sn, sw; } vf;
static void form_set(u32 f) {
	if (vf.form == f + 1) return; vf.form = f + 1; static const u8 sz[4] = { 0, 1, 2, 4 }; vf.t = f & 3; vf.c = f >> 2 & 7; vf.n = f >> 5 & 3; vf.p = f >> 7 & 3; vf.w = f >> 9 & 3; vf.i = f >> 11 & 3; vf.nw = (f >> 14 & 7) + 1; vf.nm = (f >> 18 & 7) + 1; vf.through = f >> 23 & 1;
	int o = 0, al = 1;
#define PUT(s, n, to) if (s) { o = (o + (s) - 1) & ~((s) - 1); to = o; o += (s) * (n); if ((s) > al) al = (s); }
	int dummy = 0; PUT(sz[vf.w], vf.nw, dummy); PUT(sz[vf.t], 2, vf.ot); int cs = vf.c < 4 ? 0 : vf.c == 7 ? 4 : 2; PUT(cs, 1, vf.oc); PUT(sz[vf.n], 3, vf.on); PUT(sz[vf.p], 3, vf.op); (void)dummy; vf.size = (o + al - 1) & ~(al - 1);
	vf.st = vf.t == 1 ? 1 / 128.f : vf.t == 2 && !vf.through ? 1 / 32768.f : 1; if (vf.t == 1 && vf.through) vf.st = 1; vf.sp = vf.through ? 1 : vf.p == 1 ? 1 / 128.f : vf.p == 2 ? 1 / 32768.f : 1; vf.sn = vf.n == 1 ? 1 / 128.f : vf.n == 2 ? 1 / 32768.f : 1; vf.sw = vf.w == 1 ? 1 / 128.f : vf.w == 2 ? 1 / 32768.f : 1;
}
static u32 material;                                /* ABGR */
static u32 col_of(const u8 *p) { switch (vf.c) { case 4: return c32(c565(*(u16 *)p)); case 5: return c32(c1555(*(u16 *)p)); case 6: return c32(c4444(*(u16 *)p)); case 7: return *(u32 *)p; } return material; }
static void three(float *d, const u8 *p, int kind, float s) { if (kind == 3) memcpy(d, p, 12); else if (kind == 2) { const s16 *q = (const s16 *)p; d[0] = q[0] * s; d[1] = q[1] * s; d[2] = q[2] * s; } else if (kind == 1) { const s8 *q = (const s8 *)p; d[0] = q[0] * s; d[1] = q[1] * s; d[2] = q[2] * s; } }
static void raw_one(Raw *r, const u8 *p) {
	if (vf.t == 3) memcpy(r->t, p + vf.ot, 8); else if (vf.t == 2) { const u16 *q = (const u16 *)(p + vf.ot); if (vf.through) { r->t[0] = (s16)q[0]; r->t[1] = (s16)q[1]; } else { r->t[0] = q[0] * vf.st; r->t[1] = q[1] * vf.st; } } else if (vf.t == 1) { r->t[0] = p[vf.ot] * vf.st; r->t[1] = p[vf.ot + 1] * vf.st; } else r->t[0] = r->t[1] = 0;
	r->c = vf.c ? col_of(p + vf.oc) : material; if (vf.n) three(r->n, p + vf.on, vf.n, vf.sn); else r->n[0] = r->n[1] = 0, r->n[2] = 1; three(r->p, p + vf.op, vf.p, vf.sp); if (vf.through && vf.p == 2) r->p[2] = *(const u16 *)(p + vf.op + 4);
	if (vf.w) for (int i = 0; i < vf.nw; i++) r->w[i] = vf.w == 3 ? ((const float *)p)[i] : vf.w == 2 ? ((const u16 *)p)[i] * vf.sw : p[i] * vf.sw;
}
static void raw_get(Raw *r, u32 i) {
	const u8 *p = (const u8 *)AT(st.vaddr) + i * vf.size * vf.nm; raw_one(r, p); if (vf.nm == 1 && !vf.w) return;
	if (vf.nm > 1) {
		Raw s; memset(&s, 0, sizeof s); float c[4] = { 0 }; for (int k = 0; k < vf.nm; k++) { float m = f24(VAL(0x2C + k)); raw_one(r, p + k * vf.size); for (int j = 0; j < 3; j++) { s.p[j] += r->p[j] * m; s.n[j] += r->n[j] * m; } s.t[0] += r->t[0] * m; s.t[1] += r->t[1] * m; for (int j = 0; j < 4; j++) c[j] += (r->c >> j * 8 & 255) * m; for (int j = 0; j < vf.nw; j++) s.w[j] += vf.w ? r->w[j] * m : 0; }
		*r = s; r->c = 0; for (int j = 0; j < 4; j++) r->c |= (u32)(c[j] < 0 ? 0 : c[j] > 255 ? 255 : c[j]) << j * 8;
	}
	if (vf.w) { float q[3] = { 0 }, n[3] = { 0 }; for (int k = 0; k < vf.nw; k++) { const float *b = st.bone + k * 12, w = r->w[k]; if (w == 0) continue; for (int j = 0; j < 3; j++) { q[j] += w * (b[j] * r->p[0] + b[3 + j] * r->p[1] + b[6 + j] * r->p[2] + b[9 + j]); n[j] += w * (b[j] * r->n[0] + b[3 + j] * r->n[1] + b[6 + j] * r->n[2]); } } memcpy(r->p, q, 12); memcpy(r->n, n, 12); }
}
static struct { int lte, tme, map, src, fog, need_world, twice; float us, vs, uo, vo, fe, fk; } how;
static float clip_m[4][4] __attribute__((aligned(32)));    /* columns: from the model to the cut space */
static void matrices(void) {
	float a[4][4]; for (int c = 0; c < 4; c++) { const float *w = st.world + c * 3; for (int r = 0; r < 3; r++) a[c][r] = st.view[r] * w[0] + st.view[3 + r] * w[1] + st.view[6 + r] * w[2] + (c == 3 ? st.view[9 + r] : 0); a[c][3] = c == 3; }
	for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) clip_m[c][r] = st.proj[r] * a[c][0] + st.proj[4 + r] * a[c][1] + st.proj[8 + r] * a[c][2] + st.proj[12 + r] * a[c][3];
}
/* PSPGL always sends the places in the texture through a matrix, which mostly only moves and stretches them: then it is as without one */
static void map_set(void) {
	how.map = VAL(0xC0) & 3; how.us = f24(VAL(0x48)); how.vs = f24(VAL(0x49)); how.uo = f24(VAL(0x4A)); how.vo = f24(VAL(0x4B)); const float *m = st.tmat;
	if (how.map == 1 && how.src == 1 && m[1] == 0 && m[2] == 0 && m[3] == 0 && m[5] == 0 && m[11] != 0) { float q = 1 / m[11]; how.map = 0; how.us = m[0] * q; how.vs = m[4] * q; how.uo = m[9] * q; how.vo = m[10] * q; }
}
static float inv_sqrt(float x) { 
#ifdef DREAMCAST
	return frsqrt(x);
#else
	return 1 / sqrtf(x);
#endif
}
static void unit(float *v) { float l = v[0] * v[0] + v[1] * v[1] + v[2] * v[2]; if (l > 1e-20f) { l = inv_sqrt(l); v[0] *= l; v[1] *= l; v[2] *= l; } }
static u32 clampc(float x) { return x <= 0 ? 0 : x >= 1 ? 255 : (u32)(x * 255 + .5f); }
static struct { int type, comp; float p[3], d[3], k[3], exp, cut, amb[3], dif[3], spec[3]; } light[4]; static int lights; static float m_em[3], m_amb[4], m_dif[3], m_spec[3], m_coef, g_amb[4]; static int shade_ls[2];
static void rgb(float *d, u32 c) { for (int i = 0; i < 3; i++) d[i] = (c >> i * 8 & 255) / 255.f; }
/* x to the power of m_coef for 0 to 1, from a table with straight lines between */
static float shine[130], shine_of = -1;
static void shine_set(void) { if (shine_of == m_coef) return; shine_of = m_coef; for (int i = 0; i < 130; i++) shine[i] = i ? powf(i / 128.f, m_coef) : m_coef == 0; }
static inline float shiny(float x) { if (x >= 1) return 1; x *= 128; int i = x; return shine[i] + (shine[i + 1] - shine[i]) * (x - i); }
static void lights_set(void) {
	rgb(m_em, VAL(0x54)); rgb(m_amb, VAL(0x55)); m_amb[3] = (VAL(0x58) & 255) / 255.f; rgb(m_dif, VAL(0x56)); rgb(m_spec, VAL(0x57)); m_coef = f24(VAL(0x5B)); rgb(g_amb, VAL(0x5C)); g_amb[3] = (VAL(0x5D) & 255) / 255.f; lights = 0; shine_set();
	for (int i = 0; i < 4; i++) { if (!(VAL(0x18 + i) & 1)) { light[i].type = -1; continue; } lights = 1; light[i].type = VAL(0x5F + i) >> 8 & 3; light[i].comp = VAL(0x5F + i) & 3; for (int k = 0; k < 3; k++) { light[i].p[k] = f24(VAL(0x63 + i * 3 + k)); light[i].d[k] = f24(VAL(0x6F + i * 3 + k)); light[i].k[k] = f24(VAL(0x7B + i * 3 + k)); } light[i].exp = f24(VAL(0x87 + i)); light[i].cut = f24(VAL(0x8B + i)); rgb(light[i].amb, VAL(0x8F + i * 3)); rgb(light[i].dif, VAL(0x90 + i * 3)); rgb(light[i].spec, VAL(0x91 + i * 3)); if (light[i].type == 0) unit(light[i].p); unit(light[i].d); }
}
static u32 lit(const Raw *r, const float *wp, const float *n, u32 *spec) {
	float a[4], d[3], s[3], o[3], so[3] = { 0 }; int cm = vf.c ? VAL(0x53) & 7 : 0; memcpy(a, m_amb, 16); memcpy(d, m_dif, 12); memcpy(s, m_spec, 12); if (cm & 1) { rgb(a, r->c); a[3] = (r->c >> 24) / 255.f; } if (cm & 2) rgb(d, r->c); if (cm & 4) rgb(s, r->c);
	for (int k = 0; k < 3; k++) o[k] = m_em[k] + g_amb[k] * a[k];
	for (int i = 0; i < 4; i++) {
		if (light[i].type < 0) continue; float l[3], att = 1; if (light[i].type == 0) memcpy(l, light[i].p, 12); else { for (int k = 0; k < 3; k++) l[k] = light[i].p[k] - wp[k]; float q = l[0] * l[0] + l[1] * l[1] + l[2] * l[2], e = q > 0 ? q * inv_sqrt(q) : 0; att = 1 / (light[i].k[0] + light[i].k[1] * e + light[i].k[2] * q); att = att != att || att > 1 ? 1 : att < 0 ? 0 : att; if (e > 0) { e = 1 / e; for (int k = 0; k < 3; k++) l[k] *= e; } }
		if (light[i].type == 2) { float c = -(l[0] * light[i].d[0] + l[1] * light[i].d[1] + l[2] * light[i].d[2]); if (c < 0) c = -c; att *= c >= light[i].cut ? powf(c, light[i].exp) : 0; }
		float nl = n[0] * l[0] + n[1] * l[1] + n[2] * l[2]; if (light[i].comp == 2 && nl > 0) nl = shiny(nl); if (nl < 0) nl = 0;
		for (int k = 0; k < 3; k++) o[k] += att * (light[i].amb[k] * a[k] + light[i].dif[k] * d[k] * nl);
		if (light[i].comp == 1 && nl > 0) { float h[3] = { l[0], l[1], l[2] + 1 }; unit(h); float nh = n[0] * h[0] + n[1] * h[1] + n[2] * h[2]; if (nh > 0) { nh = shiny(nh) * att; for (int k = 0; k < 3; k++) so[k] += light[i].spec[k] * s[k] * nh; } }
	}
	if (VAL(0x5E) & 1) *spec = clampc(so[0]) << 16 | clampc(so[1]) << 8 | clampc(so[2]); else for (int k = 0; k < 3; k++) o[k] += so[k];
	return clampc(a[3] * g_amb[3]) << 24 | clampc(o[0]) << 16 | clampc(o[1]) << 8 | clampc(o[2]);
}
static void transform(Vtx *o, const Raw *r) {
	float x = r->p[0], y = r->p[1], z = r->p[2]; 
	{
#ifdef DREAMCAST
		float a = x, b = y, c = z, d = 1; mat_trans_nodiv(a, b, c, d); o->x = a; o->y = b; o->z = c; o->w = d;
#else
		o->x = clip_m[0][0] * x + clip_m[1][0] * y + clip_m[2][0] * z + clip_m[3][0]; o->y = clip_m[0][1] * x + clip_m[1][1] * y + clip_m[2][1] * z + clip_m[3][1]; o->z = clip_m[0][2] * x + clip_m[1][2] * y + clip_m[2][2] * z + clip_m[3][2]; o->w = clip_m[0][3] * x + clip_m[1][3] * y + clip_m[2][3] * z + clip_m[3][3];
#endif
	}
	o->more = 0; float wp[3], n[3];
	if (how.need_world) { const float *w = st.world; for (int k = 0; k < 3; k++) { wp[k] = w[k] * x + w[3 + k] * y + w[6 + k] * z + w[9 + k]; n[k] = w[k] * r->n[0] + w[3 + k] * r->n[1] + w[6 + k] * r->n[2]; } if (VAL(0x51) & 1) for (int k = 0; k < 3; k++) n[k] = -n[k]; unit(n); }
	if (how.lte) o->argb = lit(r, wp, n, &o->more); else o->argb = c32(r->c);
	if (how.tme) {
		if (how.map == 0) { o->u = r->t[0] * how.us + how.uo; o->v = r->t[1] * how.vs + how.vo; }
		else if (how.map == 1) { float s[3]; if (how.src == 0) memcpy(s, r->p, 12); else if (how.src == 1) { s[0] = r->t[0]; s[1] = r->t[1]; s[2] = 0; } else { memcpy(s, r->n, 12); if (how.src == 2) unit(s); } const float *m = st.tmat; float a = m[0] * s[0] + m[3] * s[1] + m[6] * s[2] + m[9], b = m[1] * s[0] + m[4] * s[1] + m[7] * s[2] + m[10], q = m[2] * s[0] + m[5] * s[1] + m[8] * s[2] + m[11]; if (q != 0) { a /= q; b /= q; } o->u = a; o->v = b; }
		else { float *l0 = light[shade_ls[0]].p, *l1 = light[shade_ls[1]].p; float a[3], b[3]; memcpy(a, l0, 12); memcpy(b, l1, 12); unit(a); unit(b); o->u = .5f + .5f * (a[0] * n[0] + a[1] * n[1] + a[2] * n[2]); o->v = .5f + .5f * (b[0] * n[0] + b[1] * n[1] + b[2] * n[2]); }
		o->u = now_tex.u0 + o->u * now_tex.su; o->v = now_tex.v0 + o->v * now_tex.sv;
	} else o->u = o->v = 0;
	if (how.twice & 4) o->argb |= 0xFFFFFF; if (how.twice & 1) { u32 c = o->argb; for (int k = 0; k < 24; k += 8) { u32 q = (c >> k & 255) * 2; c = (c & ~(255u << k)) | (q > 255 ? 255 : q) << k; } o->argb = c; }
	if (how.fog) { const float *v = st.view; const float *w = st.world; float wx = w[0] * x + w[3] * y + w[6] * z + w[9], wy = w[1] * x + w[4] * y + w[7] * z + w[10], wz = w[2] * x + w[5] * y + w[8] * z + w[11]; float vz = v[2] * wx + v[5] * wy + v[8] * wz + v[11]; float f = (vz + how.fe) * how.fk; o->more |= clampc(1 - f) << 24; }
}

/* ---- how the next ones are drawn */
static Look look; static int looked, flat_z, eased; static float vx, vy, vz, sx, sy, sz_; static int clip_x0, clip_y0, clip_x1, clip_y1, cut; static u32 const_alpha;
static float out_x0, out_y0, out_x1, out_y1;        /* the part of the screen that may be drawn on */
static void fast_set(void);
static int look_new(int prim) {                     /* 0: nothing of it can be seen */
	u32 zt = VAL(0xDE) & 7, blend = VAL(0xDF); int through = vf.through; Look l; memset(&l, 0, sizeof l); l.tex = -1; l.src = B_ONE;
	int ze = VAL(0x23) & 1, ate = VAL(0x22) & 1, abe = VAL(0x21) & 1, zw = !(VAL(0xE7) & 1);
	material = (VAL(0x55) & 0xFFFFFF) | (VAL(0x58) & 255) << 24; how.tme = VAL(0x1E) & 1; how.lte = !through && VAL(0x17) & 1; how.map = VAL(0xC0) & 3; how.src = VAL(0xC0) >> 8 & 3; how.twice = 0;
	if (VAL(0xE8) == 0xFFFFFF && (!zw || !ze)) return 0;
	if (ze && !zt) return 0;
	if (ate && (VAL(0xDB) & 7) == 0) return 0;
	if (how.tme && !tex_ready()) how.tme = 0;
	l.env = E_MODULATE_ALPHA; int opaque = 1;
	if (how.tme) {
		u32 tf = VAL(0xC9); l.tex = now_tex.slot; l.pal = now_tex.pal; l.texalpha = (tf >> 8 & 1) && !now_tex.opaque; l.smooth = VAL(0xC6) >> 8 & 1; l.clamp_u = VAL(0xC7) & 1; l.clamp_v = VAL(0xC7) >> 8 & 1; how.twice = tf >> 16 & 1; opaque = !l.texalpha;
		if (now_part && now_part->pw < now_w) l.clamp_u = 1; if (now_part && now_part->ph < now_h) l.clamp_v = 1;       /* the other side is not there */
		if (now_tex.su != 1) l.clamp_u = 1; if (now_tex.sv != 1) l.clamp_v = 1;
		switch (tf & 7) { case 1: l.env = tf >> 8 & 1 ? E_DECAL : E_MODULATE_ALPHA; break; case 3: if (tf >> 8 & 1 || !abe) l.env = E_REPLACE; else { l.env = E_MODULATE_ALPHA; how.twice |= 4; } break; case 4: l.offset = 1; break; }
		if (l.env == E_REPLACE && now_tex.opaque) l.texalpha = 0;
	}
	const_alpha = vf.c ? 0 : how.lte ? 0 : 1; int va = how.tme && l.env == E_REPLACE ? 255 : vf.c ? (vf.c == 4 ? 255 : 0) : (VAL(0x58) & 255); if (how.lte && !(vf.c && VAL(0x53) & 1)) va = (VAL(0x58) & 255) * (VAL(0x5D) & 255) / 255;
	l.list = L_OPAQUE; if (ate && (VAL(0xDB) & 7) != 1 && !opaque) l.list = L_CUT;
	if (abe) {
		int s = blend & 15, d = blend >> 4 & 15, e = blend >> 8 & 7; u32 fa = VAL(0xE0), fb = VAL(0xE1); static const u8 src[11] = { B_OTHER, B_NOT_OTHER, B_ALPHA, B_NOT_ALPHA, B_DST, B_NOT_DST, B_ALPHA, B_NOT_ALPHA, B_DST, B_NOT_DST, B_ONE }, dst[11] = { B_OTHER, B_NOT_OTHER, B_ALPHA, B_NOT_ALPHA, B_DST, B_NOT_DST, B_ALPHA, B_NOT_ALPHA, B_DST, B_NOT_DST, B_ONE };
		l.src = src[s > 10 ? 10 : s]; l.dst = dst[d > 10 ? 10 : d]; if (s >= 10) l.src = fa == 0 ? B_ZERO : B_ONE; if (d >= 10) l.dst = (fb & 255) < 64 ? B_ZERO : B_ONE;
		if (s >= 10 && d >= 10 && fa && fa != 0xFFFFFF && ((fa + fb) & 0xFF) >= 250) { l.src = B_ALPHA; l.dst = B_NOT_ALPHA; how.twice |= 2 | (fa & 255) << 8; }
		if (e == 2) { l.src = B_ZERO; l.dst = B_NOT_OTHER; } else if (e == 1) { l.src = B_ZERO; l.dst = B_OTHER; }
		if (!(l.src == B_ALPHA && l.dst == B_NOT_ALPHA && opaque && va == 255) && !(l.src == B_ONE && l.dst == B_ZERO)) l.list = L_BLEND; else { l.src = B_ONE; l.dst = B_ZERO; }
	}
	l.write = ze && zw; l.cull = 0; if (!through && VAL(0x1D) & 1 && prim >= 3 && prim < 6) l.cull = VAL(0x9B) & 1 ? 2 : 3; if (!through && prim >= 3 && prim < 6 && l.cull && ((view_sx * f24(VAL(0x42)) < 0) != (f24(VAL(0x43)) > 0))) l.cull ^= 1;
	l.flat = !(VAL(0x50) & 1) && prim != 6; how.fog = !through && VAL(0x1F) & 1; if (how.fog) { how.fe = f24(VAL(0xCD)); how.fk = f24(VAL(0xCE)); l.fog = 1; u32 fc = c32(VAL(0xCF)) | 0xFF000000; if (fc != fog_colour) { fog_colour = fc; draw_fog(fc); } }
	if (!through) {
		how.need_world = how.lte || how.map == 2; if (how.lte || how.map == 2) lights_set(); if (how.lte && VAL(0x5E) & 1) l.offset = 1; shade_ls[0] = VAL(0xC1) & 3; shade_ls[1] = VAL(0xC1) >> 8 & 3; if (how.map == 2) { for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) light[i].p[k] = f24(VAL(0x63 + i * 3 + k)); }
		map_set(); matrices();
		sx = f24(VAL(0x42)) * view_sx; sy = f24(VAL(0x43)) * view_sy; sz_ = f24(VAL(0x44)); vx = (f24(VAL(0x45)) - (VAL(0x4C) & 0xFFFF) / 16.f) * view_sx + view_ox; vy = (f24(VAL(0x46)) - (VAL(0x4D) & 0xFFFF) / 16.f) * view_sy + view_oy; vz = f24(VAL(0x47));
	}
	/* the part that may be drawn on */
	u32 a = VAL(0xD4), b = VAL(0xD5); clip_x0 = a & 1023; clip_y0 = a >> 10 & 1023; clip_x1 = (b & 1023) + 1; clip_y1 = (b >> 10 & 1023) + 1; if (clip_x1 > 480) clip_x1 = scene.addr == shown_addr || clip_x1 > 512 ? 480 : clip_x1; if (clip_y1 > 272) clip_y1 = 272; if (clip_x0 >= clip_x1 || clip_y0 >= clip_y1) return 0;
	cut = clip_x0 > 0 || clip_y0 > 0 || clip_x1 < 480 || clip_y1 < 272; float e0 = view_oy + clip_y0 * view_sy, e1 = view_oy + clip_y1 * view_sy, d0 = view_ox + clip_x0 * view_sx, d1 = view_ox + clip_x1 * view_sx; if (d1 > 640) d1 = 640;
	out_x0 = d0; out_x1 = d1; out_y0 = e0; out_y1 = e1; l.tile[0] = (int)d0 / 32; l.tile[1] = (int)(e0 + .01f) / 32; l.tile[2] = ((int)(d1 - .01f)) / 32; l.tile[3] = ((int)(e1 - .01f)) / 32;
	/* depth */
	int turned = zt == 2 ? 0 : zt == 4 || zt == 5; if (zt < 4 && !through && sz_ > 0 && (VAL(0xD6) & 0xFFFF) == 0 && zt != 1) turned = 0;
	l.depth = F_ALWAYS; flat_z = 1;
	if (ze) {
		l.depth = zt == 1 ? F_ALWAYS : zt == 5 || zt == 7 ? F_NEARER : zt == 4 || zt == 6 ? F_CLOSER : F_NEARER; if (l.depth == F_CLOSER && zt != 4 && zt != 6) l.depth = F_NEARER; (void)turned;
		if (!through && fabsf(st.proj[11]) > 1e-6f) {
			flat_z = 0; if (layer != 1) {
				float A = st.proj[10] / st.proj[11], B = st.proj[14], i1 = fabsf((1 - A) / B), i2 = fabsf((-1 - A) / B), lo = i1 < i2 ? i1 : i2, hi = i1 < i2 ? i2 : i1; if (!(hi > 0) || hi > 1e6f) hi = 10; if (!(lo > hi / 16384)) lo = hi / 16384;
				layer_s = top / lo; layer = 1;
			}
		} else flat_z = 2;
	}
	/* A picture with holes behind a scene: the PowerVR draws it after all that is opaque, so also after what the program draws later. It lies
	 * on top of all before it and below all that comes: tested as well it is the same, and the later ones stay */
	eased = l.list == L_BLEND && l.depth == F_ALWAYS && layer != 1 && (flat_z == 1 ? through || fabsf(st.proj[11]) <= 1e-6f : through && !heaps); if (eased) l.depth = F_NEARER;
	look = l; looked = 1; draw_look(&l); return 1;
}
/* Nearly always it is as it was for the one before; then only the matrices may be others */
static int sure;                                    /* the next strip may take the shortest way, if nothing was changed */
static int look_set(int prim) {
	sure = 0;
	static int was, kind; int k = (prim >= 3 && prim < 6) | (prim == 6) << 1;
	if (changed || k != kind) { changed = moved = 0; kind = k; was = look_new(prim); fast_set(); } else if (moved) { moved = 0; if (was && !vf.through) { map_set(); matrices(); fast_set(); } }
	return was;
}
static float nearness(float z) { int zt = VAL(0xDE) & 7; return zt == 4 || zt == 5 ? 65535 - z : z; }
/* Flat ones with a depth test. If it is as near as all before, it is as if there was no test. If not, it goes above the last one that is not nearer */
static float flat_depth(float n) {
	if (layer == 1) return layer_s * 1e-3f * (1 + n * 1e-5f);
	if (eased && heaps && n < heap[heaps - 1].n) { changed = 1; return top_next(); }      /* the ones after it without that */
	layer = 2; if (!heaps || n >= heap[heaps - 1].n) { float t = top_next(); if (heaps && n == heap[heaps - 1].n) heap[heaps - 1].top = t; else { if (heaps == 32) { memmove(heap, heap + 1, sizeof heap - sizeof *heap); heaps--; } heap[heaps].n = n; heap[heaps++].top = t; } return t; }
	for (int i = heaps - 1; i >= 0; i--) if (heap[i].n <= n) return heap[i].top * 1.000005f; return heap[0].top * .9999f;
}

/* ---- out */
static void corner(Corner *c, const Vtx *v, float iw, float s, float fz) {
	c->flags = VERTEX; c->x = vx + v->x * iw * sx; c->y = vy + v->y * iw * sy; c->z = flat_z ? fz : iw * s; c->u = v->u; c->v = v->v; c->argb = v->argb; c->more = v->more;
}
#define MOST 192
static Vtx tv[MOST + 4];
static float cut_near(const Vtx *v) { return VAL(0x1C) & 1 ? v->z + v->w : v->w - 1e-3f; }
static void mix(Vtx *o, const Vtx *a, const Vtx *b, float t) {
	o->x = a->x + (b->x - a->x) * t; o->y = a->y + (b->y - a->y) * t; o->z = a->z + (b->z - a->z) * t; o->w = a->w + (b->w - a->w) * t; o->u = a->u + (b->u - a->u) * t; o->v = a->v + (b->v - a->v) * t;
	int k = t * 256; u32 c = 0, m = 0; for (int i = 0; i < 32; i += 8) { int p = a->argb >> i & 255, q = b->argb >> i & 255; c |= (u32)(p + ((q - p) * k >> 8)) << i; p = a->more >> i & 255; q = b->more >> i & 255; m |= (u32)(p + ((q - p) * k >> 8)) << i; } o->argb = c; o->more = m;
}
static float batch_s, batch_z;                      /* without a test: this factor puts all of them on top */
static void tri_cut(const Vtx *a, const Vtx *b, const Vtx *c) {
	const Vtx *in[3] = { a, b, c }; Vtx o[4]; int n = 0; for (int i = 0; i < 3; i++) { const Vtx *p = in[i], *q = in[(i + 1) % 3]; float dp = cut_near(p), dq = cut_near(q); if (dp >= 0) o[n++] = *p; if ((dp >= 0) != (dq >= 0)) mix(&o[n++], p, q, dp / (dp - dq)); }
	if (n < 3) return; Corner *k = draw_room(n); static const u8 order[2][4] = { { 0, 1, 2 }, { 0, 1, 3, 2 } }; for (int i = 0; i < n; i++) { const Vtx *v = &o[order[n - 3][i]]; float w = v->w > 1e-6f ? v->w : 1e-6f; corner(&k[i], v, 1 / w, batch_s, batch_z); } k[n - 1].flags = END; draw_done(n); stats.tris += n - 2;
}
static u8 behind[MOST + 4]; static float iw_[MOST + 4];
static u32 index_at(u32 i) { return vf.i == 1 ? M8(st.iaddr + i) : vf.i == 2 ? M16(st.iaddr + i * 2) : vf.i == 3 ? M32(st.iaddr + i * 4) : i; }
static void alpha_fixed(Vtx *v) { if (how.twice & 2) v->argb = (v->argb & 0xFFFFFF) | (how.twice >> 8 & 255) << 24; }
static void batch(int n, float *near, float *far, int *bad) {     /* tv[0..n) is there: divides, looks for those behind the eye */
	float lo = 1e30f, hi = 0; int b = 0; for (int i = 0; i < n; i++) { behind[i] = cut_near(&tv[i]) < 0; b |= behind[i]; if (behind[i]) continue; float q = 1 / (tv[i].w > 1e-6f ? tv[i].w : 1e-6f); iw_[i] = q; if (q < lo) lo = q; if (q > hi) hi = q; } *near = hi; *far = lo; *bad = b;
}
static void place(float near, float far, float z) {  /* where this batch lies */
	batch_s = layer_s; batch_z = 1;
	if (flat_z == 1) { float t = top_next(); if (fabsf(st.proj[11]) > 1e-6f && far < 1e29f && near > far * 1.0001f) { flat_z = 0; if (far < near / 4096) far = near / 4096; batch_s = t / far; top = batch_s * near; if (top > TOP_LAST) { batch_s *= TOP_LAST / top; top = TOP_LAST; } } else batch_z = t; }
	else if (flat_z == 2) batch_z = flat_depth(nearness(vz + z * sz_)); else if (batch_s * near > top && near > 0) { top = batch_s * near; if (top > TOP_LAST) top = TOP_LAST; }
}
static void emit(int prim, int n) {
	float near, far; int bad, was = flat_z; batch(n, &near, &far, &bad); place(near, far, n ? tv[0].z * (behind[0] ? 1 : iw_[0]) : 0); int per = was == 2 && prim >= 3;      /* flat with depth: each triangle may lie elsewhere */
	float z0 = batch_z; static Corner c[MOST + 4]; if (!bad || prim == 4) for (int i = 0; i < n; i++) if (!behind[i]) { corner(&c[i], &tv[i], iw_[i], batch_s, z0); if (per) c[i].z = z0 * (1 + (nearness(vz + tv[i].z * iw_[i] * sz_) - nearness(vz + tv[0].z * (behind[0] ? 1 : iw_[0]) * sz_)) * 1e-6f); }
	stats.verts += n;
	if (prim == 4 && !bad) { if (n < 3) goto end; Corner *k = draw_room(n); memcpy(k, c, n * sizeof *k); k[n - 1].flags = END; draw_done(n); stats.tris += n - 2; goto end; }
	if (prim == 3 && !bad) {
		for (int i = 0; i + 2 < n; ) {              /* two that share an edge become a strip */
			Corner *k = draw_room(8); int m = 3; k[0] = c[i]; k[1] = c[i + 1]; k[2] = c[i + 2]; i += 3; stats.tris++;
			while (m < 8 && i + 2 < n) { Corner *a = &k[m - 2], *b = &k[m - 1]; int p = m & 1; Corner *e0 = p ? b : a, *e1 = p ? a : b, *x = NULL;
#define SAME(p, q) ((p)->x == (q)->x && (p)->y == (q)->y && (p)->u == (q)->u && (p)->v == (q)->v && (p)->argb == (q)->argb && (p)->z == (q)->z)
				for (int j = 0; j < 3 && !x; j++) if (SAME(&c[i + j], e0) && SAME(&c[i + (j + 1) % 3], e1)) x = &c[i + (j + 2) % 3]; if (!x) break; k[m++] = *x; i += 3; stats.tris++; }
			k[m - 1].flags = END; draw_done(m);
		}
		goto end;
	}
	for (int i = 0; i + 2 < n; i += prim == 3 ? 3 : 1) {
		int a = prim == 5 ? 0 : i, b = i + 1, d = i + 2; if (prim == 4 && i & 1) { a = i + 1; b = i; } if (behind[a] + behind[b] + behind[d] == 3) continue;
		if (behind[a] | behind[b] | behind[d]) { tri_cut(&tv[a], &tv[b], &tv[d]); continue; }
		Corner *k = draw_room(3); corner(&k[0], &tv[a], iw_[a], batch_s, z0); corner(&k[1], &tv[b], iw_[b], batch_s, z0); corner(&k[2], &tv[d], iw_[d], batch_s, z0); k[2].flags = END; draw_done(3); stats.tris++;
	}
end:
	flat_z = was;
}
static void line(const Corner *a, const Corner *b) { float dx = b->x - a->x, dy = b->y - a->y, l = dx * dx + dy * dy; if (l < 1e-6f) { dx = 1; dy = 0; } else { l = inv_sqrt(l) * .7f; dx *= l; dy *= l; } Corner *k = draw_room(4); k[0] = k[1] = *a; k[2] = k[3] = *b; k[0].x -= dy; k[0].y += dx; k[1].x += dy; k[1].y -= dx; k[2].x -= dy; k[2].y += dx; k[3].x += dy; k[3].y -= dx; for (int i = 0; i < 4; i++) k[i].flags = VERTEX; k[3].flags = END; draw_done(4); }
static void lines(const Corner *c, int n) {
	Corner *k = draw_room(n * 2); for (int i = 0; i < n; i += 2, c += 2, k += 4) {
		float dx = c[1].x - c[0].x, dy = c[1].y - c[0].y, l = dx * dx + dy * dy; if (l < 1e-6f) { dx = .7f; dy = 0; } else { l = inv_sqrt(l) * .7f; dx *= l; dy *= l; }
		for (int j = 0; j < 4; j += 2) { const Corner *s = &c[j >> 1]; Corner *a = &k[j]; float x = s->x, y = s->y, z = s->z, u = s->u, v = s->v; u32 p = s->argb, q = s->more; a[0].flags = VERTEX; a[0].x = x - dy; a[0].y = y + dx; a[0].z = z; a[0].u = u; a[0].v = v; a[0].argb = p; a[0].more = q; a[1].flags = j ? END : VERTEX; a[1].x = x + dy; a[1].y = y - dx; a[1].z = z; a[1].u = u; a[1].v = v; a[1].argb = p; a[1].more = q; }
	}
	draw_done(n * 2);
}
static void dot(const Corner *a) { Corner *k = draw_room(4); for (int i = 0; i < 4; i++) { k[i] = *a; k[i].x += i & 1 ? .7f : -.7f; k[i].y += i & 2 ? .7f : -.7f; k[i].flags = i == 3 ? END : VERTEX; } draw_done(4); }
static int sprite_to(Corner *k, const Corner *a, const Corner *b) {    /* both already in the places of the screen. 0: nothing of it can be seen */
	float x0 = a->x, y0 = a->y, x1 = b->x, y1 = b->y, u0 = a->u, v0 = a->v, u1 = b->u, v1 = b->v, z = b->z; int turn = (x0 < x1) != (y0 < y1);
	if (x0 == x1 || y0 == y1) return 0; float cx0 = view_ox + clip_x0 * view_sx, cy0 = view_oy + clip_y0 * view_sy, cx1 = view_ox + clip_x1 * view_sx, cy1 = view_oy + clip_y1 * view_sy;
	float ux = 0, uy = 0, vx_ = 0, vy_ = 0; if (turn) { uy = (u1 - u0) / (y1 - y0); vx_ = (v1 - v0) / (x1 - x0); } else { ux = (u1 - u0) / (x1 - x0); vy_ = (v1 - v0) / (y1 - y0); }
	float X0 = x0 < x1 ? x0 : x1, X1 = x0 < x1 ? x1 : x0, Y0 = y0 < y1 ? y0 : y1, Y1 = y0 < y1 ? y1 : y0; if (X0 < cx0) X0 = cx0; if (X1 > cx1) X1 = cx1; if (Y0 < cy0) Y0 = cy0; if (Y1 > cy1) Y1 = cy1; if (X0 >= X1 || Y0 >= Y1) return 0;
	for (int i = 0; i < 4; i++) { float x = i & 1 ? X1 : X0, y = i & 2 ? Y1 : Y0; k[i] = (Corner){ i == 3 ? END : VERTEX, x, y, z, u0 + ux * (x - x0) + uy * (y - y0), v0 + vx_ * (x - x0) + vy_ * (y - y0), b->argb, b->more }; } return 1;
}
static void sprite(const Corner *a, const Corner *b) { if (sprite_to(draw_room(4), a, b)) { draw_done(4); stats.tris += 2; } }
static u32 sides[2];                                /* cut off at the edges of the part that may be drawn on, when it is not the whole screen */
static void clear_picture(int prim, u32 n) {        /* clear mode: colours and depths are set */
	changed = 1; if (scene.own) return;
	u32 m = VAL(0xD3); Raw a, b; raw_get(&a, index_at(0)); raw_get(&b, index_at(n - 1)); float x0 = a.p[0], y0 = a.p[1], x1 = b.p[0], y1 = b.p[1]; for (u32 i = 0; i < n && i < 128; i++) { Raw r; raw_get(&r, index_at(i)); if (r.p[0] < x0) x0 = r.p[0]; if (r.p[0] > x1) x1 = r.p[0]; if (r.p[1] < y0) y0 = r.p[1]; if (r.p[1] > y1) y1 = r.p[1]; }
	int all = x0 <= 0 && y0 <= 0 && x1 >= 479 && y1 >= 271 && !cut; (void)prim;
	if (m & 0x100) {
		if (all) { if (scene.any && !draw_sent()) { int k = scene.live; picture_new(); scene.live &= k | 1; } }
		Look l; plain(&l); l.tile[0] = look.tile[0]; l.tile[1] = look.tile[1]; l.tile[2] = look.tile[2]; l.tile[3] = look.tile[3]; draw_look(&l);
		if (x0 < clip_x0) x0 = clip_x0; if (y0 < clip_y0) y0 = clip_y0; if (x1 > clip_x1) x1 = clip_x1; if (y1 > clip_y1) y1 = clip_y1; u32 c = c32(b.c) | 0xFF000000;
		if (x0 < x1 && y0 < y1) { quad(view_ox + x0 * view_sx, view_oy + y0 * view_sy, view_ox + x1 * view_sx, view_oy + y1 * view_sy, top_next(), 0, 0, 0, 0, c); scene.any = 1; }
	}
	if (m & 0x400) depth_new();
}
/* ---- the quick way, for what most of it is: strips and triangles with depth, without light. One matrix leads from the numbers of the program to
 * the places of the screen, and corners that are used again by a neighbour are not calculated again */
#define READY 64
static Corner ready[READY] __attribute__((aligned(32))); static u32 ready_at[READY]; static u8 ready_out[READY];
static struct Fast { float us, vs, uo, vo, fa, fb, scale, near, x0, x1, y0, y1; u32 vaddr; Corner *ready; int on, kind; float m[4][4] __attribute__((aligned(32))); int lift, row; Corner *end; int plain; } fast;   /* as corner.S knows it. lift: without a test, all of them go on top, see lift() */
#ifdef DREAMCAST
static Corner quick[READY] __attribute__((aligned(32))); int corners_short(Corner *to, const void *index, int n, struct Fast *f), corners_float(Corner *to, const void *index, int n, struct Fast *f);
#endif
static int ready_old; static void ready_none(void) { ready_old = 1; }      /* most of what follows does not ask for them */
static void ready_clear(void) {
	ready_old = 0; memset(ready_at, 0, sizeof ready_at);
#ifdef DREAMCAST
	for (int i = 0; i < READY; i++) quick[i].flags = 0;
#endif
}
/* Light from far away (and pictures that lie on a thing as its surface is turned): the directions are brought into the model, once for each thing.
 * Then a corner costs no more than one product of two directions for each light */
static struct { int on, lit, map, n, full, cm, apart; int skew; float way[6], base[3], a[3], z[3], sign, far, mu[4], mv[4]; u32 alpha; struct { int comp, near; float l[3], h[3], k[3], amb[3], dif[3], spec[3]; } q[4]; } soft;       /* full: one is near, or the colours of the corners count: see full_light() */
static void into_model(float *o, const float *l, float s) { const float *w = st.world; for (int k = 0; k < 3; k++) o[k] = (w[k * 3] * l[0] + w[k * 3 + 1] * l[1] + w[k * 3 + 2] * l[2]) * s; }
static int soft_set(void) {                         /* 1: it can be done so, or is not needed */
	int map = how.tme ? how.map : 0; soft.on = soft.lit = soft.map = 0; if (!how.lte && !map) return 1; if (map == 1 && (how.src != 2 || st.tmat[2] != 0 || st.tmat[5] != 0 || st.tmat[8] != 0)) return 0; if (map == 3) return 0;
	const float *w = st.world; float a = w[0] * w[0] + w[1] * w[1] + w[2] * w[2], b = w[3] * w[3] + w[4] * w[4] + w[5] * w[5], c = w[6] * w[6] + w[7] * w[7] + w[8] * w[8], e = a * .02f, ab = w[0] * w[3] + w[1] * w[4] + w[2] * w[5], ac = w[0] * w[6] + w[1] * w[7] + w[2] * w[8], bc = w[3] * w[6] + w[4] * w[7] + w[5] * w[8]; if (!(a + b + c > 1e-12f)) return 0;
	/* not the same size in all directions: then the length of each direction is another one, see length_one() */
	soft.skew = fabsf(a - b) > e || fabsf(a - c) > e || fabsf(ab) > e || fabsf(ac) > e || fabsf(bc) > e; if (soft.skew) { if (map == 1) return 0; if (how.lte) for (int i = 0; i < 4; i++) if (light[i].type > 0) return 0; soft.way[0] = a; soft.way[1] = b; soft.way[2] = c; soft.way[3] = 2 * ab; soft.way[4] = 2 * ac; soft.way[5] = 2 * bc; a = 1; }
	float s = inv_sqrt(a); if (VAL(0x51) & 1) s = -s;
	if (how.lte) {
		soft.cm = vf.c ? VAL(0x53) & 7 : 0; soft.apart = VAL(0x5E) & 1; soft.full = soft.cm || soft.apart; soft.far = a * inv_sqrt(a); for (int i = 0; i < 4; i++) if (light[i].type > 0) { if (light[i].type == 2 && !(light[i].exp == 0 && light[i].cut <= 0)) return 0; soft.full = 1; }
		float ka[3], kd[3], ks[3]; for (int k = 0; k < 3; k++) { ka[k] = soft.cm & 1 ? 1 : m_amb[k] * 255; kd[k] = soft.cm & 2 ? 1 : m_dif[k] * 255; ks[k] = soft.cm & 4 ? 1 : m_spec[k] * 255; soft.base[k] = m_em[k] * 255 + .5f; soft.a[k] = g_amb[k] * ka[k]; }
		soft.n = 0; soft.alpha = clampc(m_amb[3] * g_amb[3]) << 24; if (soft.full) { float z[3] = { 0, 0, 1 }; into_model(soft.z, z, inv_sqrt(a)); }
		for (int i = 0; i < 4; i++) {
			if (light[i].type < 0) continue; int j = soft.n, any = 0, shines = 0; for (int k = 0; k < 3; k++) { shines |= light[i].spec[k] * ks[k] != 0; any |= light[i].amb[k] * ka[k] != 0 || light[i].dif[k] * kd[k] != 0; } if (!any && !(light[i].comp == 1 && shines)) continue; soft.n++; soft.q[j].comp = light[i].comp == 1 && !shines ? 0 : light[i].comp; soft.q[j].near = light[i].type > 0; for (int k = 0; k < 3; k++) { soft.q[j].amb[k] = light[i].amb[k] * ka[k]; soft.q[j].dif[k] = light[i].dif[k] * kd[k]; soft.q[j].spec[k] = light[i].spec[k] * ks[k]; soft.q[j].k[k] = light[i].k[k]; }
			if (light[i].type > 0) { float d[3] = { light[i].p[0] - w[9], light[i].p[1] - w[10], light[i].p[2] - w[11] }; into_model(soft.q[j].l, d, 1 / a); soft.q[j].k[2] *= a; continue; }
			float h[3] = { light[i].p[0], light[i].p[1], light[i].p[2] + 1 }; unit(h); into_model(soft.q[j].l, light[i].p, s); into_model(soft.q[j].h, h, s); for (int k = 0; k < 3; k++) soft.a[k] += soft.q[j].amb[k];
		}
		if (!soft.full) for (int k = 0; k < 3; k++) soft.base[k] += soft.a[k]; soft.sign = s < 0 ? -1 : 1;
		soft.lit = 1;
	}
	if (map == 1) { const float *m = st.tmat; float q = m[11] != 0 ? 1 / m[11] : 1; for (int k = 0; k < 4; k++) { soft.mu[k] = m[k * 3] * q; soft.mv[k] = m[k * 3 + 1] * q; } soft.map = 1; }
	else if (map) { float l[3]; for (int k = 0; k < 2; k++) { float *m = k ? soft.mv : soft.mu; memcpy(l, light[shade_ls[k]].p, 12); unit(l); into_model(m, l, s * .5f); m[3] = .5f; } soft.map = 1; }
	if (soft.map) { for (int k = 0; k < 4; k++) soft.mu[k] *= now_tex.su, soft.mv[k] *= now_tex.sv; soft.mu[3] += now_tex.u0; soft.mv[3] += now_tex.v0; }
	return soft.on = 1;
}
static inline void length_one(float *n) {
	if (!soft.skew) { unit(n); return; } const float *q = soft.way; float x = n[0], y = n[1], z = n[2], l = x * (x * q[0] + y * q[3] + z * q[4]) + y * (y * q[1] + z * q[5]) + z * z * q[2]; if (l > 1e-20f) { l = inv_sqrt(l); n[0] = x * l; n[1] = y * l; n[2] = z * l; }
}
static inline u32 byte_of(float x) { int i = (int)x; return i < 0 ? 0 : i > 255 ? 255 : i; }
/* p: its place in the model, c: its own colour */
static void full_light(Corner *o, const float *n, const float *p, u32 c) {
	float x = n[0], y = n[1], z = n[2], a0 = soft.a[0], a1 = soft.a[1], a2 = soft.a[2], d0 = 0, d1 = 0, d2 = 0, s0 = 0, s1 = 0, s2 = 0;
	for (int i = 0; i < soft.n; i++) {
		float lx = soft.q[i].l[0], ly = soft.q[i].l[1], lz = soft.q[i].l[2], att = 1, g = 1;
		if (soft.q[i].near) {
			lx -= p[0]; ly -= p[1]; lz -= p[2]; float q = lx * lx + ly * ly + lz * lz, e = q > 0 ? inv_sqrt(q) : 0; lx *= e; ly *= e; lz *= e; att = soft.q[i].k[0] + soft.q[i].k[2] * q; if (soft.q[i].k[1] != 0) att += soft.q[i].k[1] * soft.far * q * e;
			if (att != 1) { att = att > 1 ? 1 / att : att >= 0 || att != att ? 1 : 0; } g = soft.sign; a0 += att * soft.q[i].amb[0]; a1 += att * soft.q[i].amb[1]; a2 += att * soft.q[i].amb[2];
		}
		float d = (x * lx + y * ly + z * lz) * g; if (!(d > 0)) continue; int k = soft.q[i].comp; if (k == 2) d = shiny(d);
		if (k == 1) { float h; if (soft.q[i].near) { float hx = lx + soft.z[0], hy = ly + soft.z[1], hz = lz + soft.z[2], e = hx * hx + hy * hy + hz * hz; h = e > 1e-20f ? (x * hx + y * hy + z * hz) * g * inv_sqrt(e) : 0; } else h = x * soft.q[i].h[0] + y * soft.q[i].h[1] + z * soft.q[i].h[2]; if (h > 0) { h = shiny(h) * att; s0 += h * soft.q[i].spec[0]; s1 += h * soft.q[i].spec[1]; s2 += h * soft.q[i].spec[2]; } }
		d *= att; d0 += d * soft.q[i].dif[0]; d1 += d * soft.q[i].dif[1]; d2 += d * soft.q[i].dif[2];
	}
	u32 alpha = soft.alpha; if (soft.cm) { float r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255; if (soft.cm & 1) { a0 *= r; a1 *= g; a2 *= b; alpha = byte_of((c >> 24) * g_amb[3] + .5f) << 24; } if (soft.cm & 2) { d0 *= r; d1 *= g; d2 *= b; } if (soft.cm & 4) { s0 *= r; s1 *= g; s2 *= b; } }
	a0 += d0 + soft.base[0]; a1 += d1 + soft.base[1]; a2 += d2 + soft.base[2]; if (soft.apart) o->more |= byte_of(s0 + .5f) << 16 | byte_of(s1 + .5f) << 8 | byte_of(s2 + .5f); else { a0 += s0; a1 += s1; a2 += s2; }
	o->argb = alpha | byte_of(a0) << 16 | byte_of(a1) << 8 | byte_of(a2);
}
static void soft_one(Corner *o, const float *n) {   /* n: of length 1 */
	float x = n[0], y = n[1], z = n[2];
	if (soft.lit && !soft.full) {
		float r = soft.base[0], g = soft.base[1], b = soft.base[2];
		for (int i = 0; i < soft.n; i++) { float d = x * soft.q[i].l[0] + y * soft.q[i].l[1] + z * soft.q[i].l[2]; if (!(d > 0)) continue; int c = soft.q[i].comp; if (c) { if (c == 2) d = shiny(d); else { float h = x * soft.q[i].h[0] + y * soft.q[i].h[1] + z * soft.q[i].h[2]; if (h > 0) { h = shiny(h); r += h * soft.q[i].spec[0]; g += h * soft.q[i].spec[1]; b += h * soft.q[i].spec[2]; } } } r += d * soft.q[i].dif[0]; g += d * soft.q[i].dif[1]; b += d * soft.q[i].dif[2]; }
		o->argb = soft.alpha | byte_of(r) << 16 | byte_of(g) << 8 | byte_of(b);
	}
	if (soft.map) { o->u = x * soft.mu[0] + y * soft.mu[1] + z * soft.mu[2] + soft.mu[3]; o->v = x * soft.mv[0] + y * soft.mv[1] + z * soft.mv[2] + soft.mv[3]; }
}
static int planes_known; static float plane[5][4];    /* the edges of the picture, for unseen() */
static int fast_post;                               /* 1: the colour is added to the texture, 2: see how.twice */
static void post_one(Corner *o) {
	u32 c = o->argb; if (how.twice & 4) c |= 0xFFFFFF; if (how.twice & 1) { u32 m = c & 0x808080; c = (c & 0xFF000000) | (c & 0x7F7F7F) << 1 | (m << 1) - (m >> 7); } if (how.twice & 2) c = (c & 0xFFFFFF) | (how.twice >> 8 & 255) << 24;
	if (fast_post & 1) { o->more |= c & 0xFFFFFF; c |= 0xFFFFFF; } o->argb = c;
}
static void fast_set(void) {
	fast_post = (look.offset && how.tme && (VAL(0xC9) & 7) == 4) | (how.twice != 0) << 1; planes_known = 0; ready_none(); fast.on = 0; if (vf.through || flat_z == 2 || vf.w || vf.nm > 1 || !soft_set()) return;
	float w = st.proj[11]; if (how.fog) { if (st.proj[3] != 0 || st.proj[7] != 0 || st.proj[15] != 0 || w == 0) return; fast.fa = -how.fk / w * 255; fast.fb = 255.5f - how.fe * how.fk * 255; }
	int near = VAL(0x1C) & 1; for (int c = 0; c < 4; c++) { float *a = clip_m[c], k = c < 3 ? vf.sp : 1, *m = fast.m[c]; m[0] = (a[0] * sx + a[3] * vx) * k; m[1] = (a[1] * sy + a[3] * vy) * k; m[2] = (near ? a[2] + a[3] : a[3]) * k; m[3] = a[3] * k; } if (!near) fast.m[3][2] -= 1e-3f;
	if (how.tme) { fast.us = vf.st * how.us * now_tex.su; fast.vs = vf.st * how.vs * now_tex.sv; fast.uo = now_tex.u0 + how.uo * now_tex.su; fast.vo = now_tex.v0 + how.vo * now_tex.sv; } else fast.us = fast.vs = fast.uo = fast.vo = 0;
	fast.on = 1; fast.lift = flat_z == 1; fast.scale = fast.lift ? 1 : layer_s; fast.x0 = out_x0; fast.x1 = out_x1; fast.y0 = out_y0; fast.y1 = out_y1; if (!how.fog) fast.fa = fast.fb = 0;
#ifdef DREAMCAST
	fast.ready = quick; fast.kind = soft.on || fast_post || vf.i != 2 || vf.c != 7 || vf.n ? 0 : vf.t == 2 && vf.p == 2 ? 1 : vf.t == 3 && vf.p == 3 ? 2 : 0; fast.row = !soft.on && !fast_post && vf.c == 7 && vf.p == 3 && (vf.t == 3 || !vf.t);
#endif
	fast.plain = !fast.kind && !fast.row && !fast_post && !soft.map && !(soft.on && soft.full && soft.apart) && vf.i != 3;
}
static inline int fast_float(Corner *o, float x, float y, float z, float u, float v, u32 c) {       /* beyond which edges it is: 1 2 4 8, 16: behind the eye */
	float w = 1;
#ifdef DREAMCAST
	mat_trans_nodiv(x, y, z, w);
#else
	{ float a[4]; for (int i = 0; i < 4; i++) a[i] = fast.m[0][i] * x + fast.m[1][i] * y + fast.m[2][i] * z + fast.m[3][i]; x = a[0]; y = a[1]; z = a[2]; w = a[3]; }
#endif
	if (z < 0) return 16; float i = 1 / (w > 1e-6f ? w : 1e-6f);
	x *= i; y *= i; o->flags = VERTEX; o->x = x; o->y = y; o->z = i * fast.scale; o->u = u * fast.us + fast.uo; o->v = v * fast.vs + fast.vo; o->argb = (c & 0xFF00FF00) | (c & 255) << 16 | (c >> 16 & 255);
	if (how.fog) { float f = w * fast.fa + fast.fb; o->more = f < 1 ? 0 : f >= 255 ? 255u << 24 : (u32)(int)f << 24; } else o->more = 0;
	return (x < out_x0) | (x > out_x1) << 1 | (y < out_y0) << 2 | (y > out_y1) << 3;
}
static int fast_one(Corner *o, const u8 *p) {
	float x, y, z, u, v; const u8 *q = p + vf.op;
	if (vf.p == 2) { x = ((const s16 *)q)[0]; y = ((const s16 *)q)[1]; z = ((const s16 *)q)[2]; } else if (vf.p == 3) { x = ((const float *)q)[0]; y = ((const float *)q)[1]; z = ((const float *)q)[2]; } else { x = ((const s8 *)q)[0]; y = ((const s8 *)q)[1]; z = ((const s8 *)q)[2]; }
	q = p + vf.ot; if (vf.t == 2) { u = ((const u16 *)q)[0]; v = ((const u16 *)q)[1]; } else if (vf.t == 3) { u = ((const float *)q)[0]; v = ((const float *)q)[1]; } else if (vf.t) { u = q[0]; v = q[1]; } else u = v = 0;
	u32 c = vf.c == 7 ? *(const u32 *)(p + vf.oc) : vf.c ? col_of(p + vf.oc) : material; int e = fast_float(o, x, y, z, u, v, c); if (!(soft.on | fast_post) || e & 16) return e;
	if (soft.on) { float n[3] = { 0, 0, 1 }; if (vf.n) three(n, p + vf.on, vf.n, 1); if (vf.n || soft.skew) length_one(n); if (soft.lit && soft.full) { float at[3] = { x * vf.sp, y * vf.sp, z * vf.sp }; full_light(o, n, at, c); } if (soft.map || !soft.full) soft_one(o, n); } if (fast_post) post_one(o); return e;
}
static inline void copy8(Corner *o, const Corner *s) { u32 *d = (u32 *)o; const u32 *q = (const u32 *)s; u32 a = q[0], b = q[1], c = q[2], e = q[3]; d[0] = a; d[1] = b; d[2] = c; d[3] = e; a = q[4]; b = q[5]; c = q[6]; e = q[7]; d[4] = a; d[5] = b; d[6] = c; d[7] = e; }
static inline u32 index_of(u32 i) { return vf.i == 2 ? M16(st.iaddr + i * 2) : vf.i == 1 ? M8(st.iaddr + i) : vf.i ? M32(st.iaddr + i * 4) : i; }
static inline int fast_get(Corner *o, u32 i) {
	const u8 *p = (const u8 *)AT(st.vaddr) + i * vf.size; if (!vf.i) return fast_one(o, p);
	u32 k = i % READY, a = (u32)(uintptr_t)p; if (ready_at[k] != a) { ready_at[k] = a; ready_out[k] = fast_one(&ready[k], p); } copy8(o, &ready[k]); return ready_out[k];
}
static void slow(int kind, u32 from, u32 n);
/* A landscape is often drawn whole, and most of it is beside the picture. Each piece of it gets a box around it at first sight; as long as nobody
 * has written to these pages, one look at the box is enough to leave it out */
typedef struct { u32 vaddr, iaddr, check; u16 lo, hi, version, form; float c[3], e[3]; } Box;
static Box *box; static u32 boxes, box_made, box_used; static int box_off, box_poor;
static int boxes_more(void) {
	u32 n = boxes ? boxes * 2 : 256; if (n > 2048) return 0;
#ifdef DREAMCAST
	void *p = malloc(n * sizeof(Box) + 80 * 1024); if (!p) return 0; free(p);      /* and something is left for others */
#endif
	Box *b = calloc(n, sizeof(Box)); if (!b) return 0; free(box); box = b; boxes = n; box_made = box_used = 0; return 1;
}
static inline void corner_at(float *d, const u8 *p) { if (vf.p == 3) { const float *q = (const float *)(p + vf.op); d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; } else { const s16 *q = (const s16 *)(p + vf.op); d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; } }
static int unseen(u32 from, int m) {                /* 1: nothing of these corners is in the picture */
	if (m < 30 || vf.p < 2 || (vf.i && vf.i != 2) || box_off) return 0; if (!box && !boxes_more()) { box_off = 1; return 0; }
	u32 ia = vf.i ? st.iaddr + from * 2 : 0, va = st.vaddr + (vf.i ? 0 : from * vf.size); u16 form = vf.form ^ m << 9; const u16 *ix = vf.i ? (const u16 *)AT(ia) : NULL; const u8 *v = (const u8 *)AT(va);
	u32 a = ix ? ix[0] : 0, b = ix ? ix[m >> 1] : m >> 1, c = ix ? ix[m - 1] : m - 1; u32 ver = plat_version(va + a * vf.size); if (!ver) return 0; if (ix) { u32 q = plat_version(ia), r = plat_version(ia + m * 2 - 1); if (!q || !r) return 0; ver += q + r; }
	const u32 *pa = (const u32 *)(uintptr_t)((uintptr_t)(v + a * vf.size + vf.op) & ~(uintptr_t)3), *pb = (const u32 *)(uintptr_t)((uintptr_t)(v + b * vf.size + vf.op) & ~(uintptr_t)3), *pc = (const u32 *)(uintptr_t)((uintptr_t)(v + c * vf.size + vf.op) & ~(uintptr_t)3); u32 check = (pa[0] ^ pa[1]) * 3 + (pb[0] ^ pb[1]) * 5 + (pc[0] ^ pc[1]) * 7 + b;
	u32 h = (ia >> 2) * 0x9E3779B1u ^ (va >> 2) * 0x85EBCA6Bu; h ^= h >> 15; Box *x = NULL;
	for (u32 k = 0; k < 4; k++) { Box *t = &box[(h + k) & (boxes - 1)]; if (t->vaddr == va && t->iaddr == ia && t->form == form) { x = t; break; } if (!x && !t->vaddr) x = t; } if (!x) x = &box[(h + (box_made & 3)) & (boxes - 1)];
	if (x->vaddr == va && x->iaddr == ia && x->form == form && x->check == check) { u32 q = plat_version((u32)x->lo << 16), r = plat_version((u32)x->hi << 16); if (!q || !r) return 0; if ((u16)(ver + q + r) == x->version) { box_used++; goto known; } }
	if (box_made > boxes) {                       /* most are not found again: a larger table, or none */
		int poor = box_used < box_made * 8; if (poor && boxes_more()) return 0; if (box_used < box_made) { if (++box_poor > 3) { box_off = 1; say("too many pieces for boxes"); return 0; } } else box_poor = 0; box_made = box_used = 0; }
	{
		box_made++; float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; u32 i0 = ~0u, i1 = 0;
		for (int i = 0; i < m; i++) { u32 j = ix ? ix[i] : i; float d[3]; if (j < i0) i0 = j; if (j > i1) i1 = j; corner_at(d, v + j * vf.size); for (int k = 0; k < 3; k++) { if (d[k] < lo[k]) lo[k] = d[k]; if (d[k] > hi[k]) hi[k] = d[k]; } }
		x->vaddr = 0; u32 p0 = (va + i0 * vf.size) >> 16, p1 = (va + (i1 + 1) * vf.size - 1) >> 16; if (p1 - p0 > 1) return 0; u32 q = plat_version(p0 << 16), r = plat_version(p1 << 16); if (!q || !r) return 0;
		x->vaddr = va; x->iaddr = ia; x->check = check; x->form = form; x->lo = p0; x->hi = p1; x->version = ver + q + r; for (int k = 0; k < 3; k++) { x->c[k] = (lo[k] + hi[k]) * .5f; x->e[k] = (hi[k] - lo[k]) * .5001f; }
	}
known:;
	if (!planes_known) { planes_known = 1; for (int s = 0; s < 5; s++) { float *d = plane[s]; const float e = s == 1 ? out_x0 : s == 2 ? out_x1 : s == 3 ? out_y0 : out_y1; int o = s < 3 ? 0 : 1; for (int k = 0; k < 4; k++) { const float *q = fast.m[k]; d[k] = !s ? q[2] : s & 1 ? q[o] - e * q[3] : e * q[3] - q[o]; } } }
	for (const float *d = plane[0]; d < plane[5]; d += 4) if (d[0] * x->c[0] + d[1] * x->c[1] + d[2] * x->c[2] + d[3] + fabsf(d[0]) * x->e[0] + fabsf(d[1]) * x->e[1] + fabsf(d[2]) * x->e[2] < 0) return 1;
	return 0;
}
static void lift(Corner *c, int n) {                /* their places in the depth are kept to each other, for the textures */
	float lo = 1e30f, hi = 0; for (int i = 0; i < n; i++) { float z = c[i].z; if (z < lo) lo = z; if (z > hi) hi = z; } float t = top_next(); if (!(hi > lo * 1.0001f)) { for (int i = 0; i < n; i++) c[i].z = t; return; }
	if (lo < hi / 4096) lo = hi / 4096; t /= lo; top = t * hi; if (top > TOP_LAST) { t *= TOP_LAST / top; top = TOP_LAST; } for (int i = 0; i < n; i++) c[i].z *= t;
}
/* What is written in another way than corner.S reads it, or has light on it, is put into that form first, many at a time: one kind of number after
 * the other, so that nothing has to be asked for each corner */
typedef struct { float u, v; u32 c; float x, y, z; } Plain;
#define PLAIN 512
_Static_assert(PLAIN * sizeof(Plain) <= sizeof band_room, ""); static Plain *const plains = (Plain *)band_room; static u32 plain_n; static u16 plain_ix[132]; static const u8 *plain_at[132];
#ifndef DREAMCAST
static int corners_float(Corner *to, const void *index, int n, struct Fast *f) {
	int all = 31, any = 0; f->near = 0; for (int i = 0; i < n; i++) { const Plain *q = &plains[((const u16 *)index)[i]]; int e = fast_float(&to[i], q->x, q->y, q->z, q->u, q->v, q->c); if (e & 16) return -1; all &= e; any |= e; if (to[i].z > f->near) f->near = to[i].z; } return any | all << 8;
}
#endif
static void plain_make(Plain *o, int n) {
	int k = vf.op; const u8 *const *at = plain_at;
	if (vf.p == 3) for (int i = 0; i < n; i++) { const u32 *q = (const u32 *)(at[i] + k); u32 *d = (u32 *)&o[i].x, a = q[0], b = q[1], c = q[2]; d[0] = a; d[1] = b; d[2] = c; }
	else if (vf.p == 2) for (int i = 0; i < n; i++) { const s16 *q = (const s16 *)(at[i] + k); o[i].x = q[0]; o[i].y = q[1]; o[i].z = q[2]; } else for (int i = 0; i < n; i++) { const s8 *q = (const s8 *)(at[i] + k); o[i].x = q[0]; o[i].y = q[1]; o[i].z = q[2]; }
	k = vf.ot; if (vf.t == 3) for (int i = 0; i < n; i++) { const u32 *q = (const u32 *)(at[i] + k); u32 *d = (u32 *)&o[i].u, a = q[0], b = q[1]; d[0] = a; d[1] = b; }
	else if (vf.t == 2) for (int i = 0; i < n; i++) { const u16 *q = (const u16 *)(at[i] + k); o[i].u = q[0]; o[i].v = q[1]; } else if (vf.t) for (int i = 0; i < n; i++) { const u8 *q = at[i] + k; o[i].u = q[0]; o[i].v = q[1]; } else for (int i = 0; i < n; i++) o[i].u = o[i].v = 0;
	k = vf.oc; if (vf.c == 7) for (int i = 0; i < n; i++) o[i].c = *(const u32 *)(at[i] + k); else if (vf.c) { u32 was = 0, c = 0; for (int i = 0; i < n; i++) { u32 w = *(const u16 *)(at[i] + k); if (w != was || !i) { c = col_of(at[i] + k); was = w; } o[i].c = c; } } else for (int i = 0; i < n; i++) o[i].c = material;
	if (!soft.on) return; Corner t; t.more = 0; k = vf.on; float d[3] = { 0, 0, 1 }; u32 old[3] = { 0 }, c = 0;
	for (int i = 0; i < n; i++) {                /* flat things have the same direction at all corners */
		int same = i > 0; if (vf.n == 3) { const u32 *q = (const u32 *)(at[i] + k); u32 a = q[0], b = q[1], e = q[2]; if (!i || a != old[0] || b != old[1] || e != old[2]) { same = 0; old[0] = a; old[1] = b; old[2] = e; memcpy(d, old, 12); length_one(d); } }
		else if (vf.n) { same = 0; three(d, at[i] + k, vf.n, 1); length_one(d); } else if (!i && soft.skew) length_one(d);
		if (soft.full) { float w[3] = { o[i].x * vf.sp, o[i].y * vf.sp, o[i].z * vf.sp }; full_light(&t, d, w, o[i].c); } else if (!same) soft_one(&t, d); if (soft.full || !same) { u32 q = t.argb; c = (q & 0xFF00FF00) | (q & 255) << 16 | (q >> 16 & 255); } o[i].c = c;
	}
}
static void plain_room(u32 n) {                     /* corner.S keeps corners that it knows by their address: each is only used once before they are forgotten */
	if (plain_n + n <= PLAIN) return; plain_n = 0;
#ifdef DREAMCAST
	for (int i = 0; i < READY; i++) quick[i].flags = 0;
#endif
}
static const u16 *plain_list(u32 from, int m) {     /* the corners of a strip or of triangles: new numbers for them */
	static u32 seen[64]; static u16 slot[64]; static u32 turn; const u8 *v = (const u8 *)AT(st.vaddr); plain_room(m); u32 n = plain_n; turn += 0x10000; int w = 0;
	if (!vf.i) for (v += from * vf.size; w < m; w++, v += vf.size) { plain_at[w] = v; plain_ix[w] = n + w; } else if (vf.i == 2) { const u16 *ix = (const u16 *)AT(st.iaddr) + from; for (int i = 0; i < m; i++) { u32 j = ix[i], h = j & 63; if (seen[h] != (turn | j)) { seen[h] = turn | j; slot[h] = n + w; plain_at[w++] = v + j * vf.size; } plain_ix[i] = slot[h]; } }
	else { const u8 *ix = (const u8 *)AT(st.iaddr) + from; for (int i = 0; i < m; i++) { u32 j = ix[i], h = j & 63; if (seen[h] != (turn | j)) { seen[h] = turn | j; slot[h] = n + w; plain_at[w++] = v + j * vf.size; } plain_ix[i] = slot[h]; } }
	plain_make(plains + n, w); plain_n = n + w; fast.vaddr = (u32)(uintptr_t)plains; return plain_ix;
}
/* lines and triangles without numbers for their corners */
struct Row { const void *t; int ts; const u8 *c; int skip, rest, group; Corner *end; };
#ifdef DREAMCAST
int corners_row(Corner *to, struct Row *r, int groups, struct Fast *f);
#endif
static int row(Corner *to, u32 from, int groups, int group, Corner **end) {      /* how many are left, when one is behind the eye */
	const u8 *p = (const u8 *)AT(st.vaddr) + from * vf.size;
#ifdef DREAMCAST
	if (fast.row) { static const float none[2]; struct Row r = { vf.t ? p + vf.ot : (const u8 *)none, vf.t ? vf.size - 8 : -8, p + vf.oc, vf.op - vf.oc - 4, vf.size + vf.oc - vf.op - 12, group }; int k = corners_row(to, &r, groups, &fast); *end = r.end; return k; }
#endif
	if (fast.plain) {
		static Plain o[120] __attribute__((aligned(32))); int n = groups * group; for (int i = 0; i < n; i++, p += vf.size) plain_at[i] = p; plain_make(o, n);
#ifdef DREAMCAST
		struct Row r = { o, 16, (const u8 *)&o[0].c, 0, 8, group }; int k = corners_row(to, &r, groups, &fast); *end = r.end; return k;
#else
		for (Plain *q = o; groups; groups--) { int all = 15; for (int k = 0; k < group; k++, q++) { int e = fast_float(&to[k], q->x, q->y, q->z, q->u, q->v, q->c); if (e & 16) goto out; all &= e; if (to[k].z > fast.near) fast.near = to[k].z; } if (all) continue; to[group - 1].flags = END; to += group; } goto out;
#endif
	}
	for (; groups; groups--) { int all = 15; for (int k = 0; k < group; k++, p += vf.size) { int e = fast_one(&to[k], p); if (e & 16) goto out; all &= e; if (to[k].z > fast.near) fast.near = to[k].z; } if (all) continue; to[group - 1].flags = END; to += group; } 
out: *end = to; return groups;
}
/* Near the eye: what is behind it costs next to nothing, lines that lead there are cut. How many of them were done, 0: this is for slow() */
static u32 near_rows(u32 i, u32 n, int group) {
	if (vf.p != 3 || (group == 2 && (vf.c != 7 || (vf.t && vf.t != 3) || soft.on || fast_post))) return 0; if (n > 40) n = 40; static Corner c[80] __attribute__((aligned(32))); int w = 0; u32 j = 0; const u8 *p = (const u8 *)AT(st.vaddr) + i * group * vf.size; float a = fast.m[0][2], b = fast.m[1][2], g = fast.m[2][2], e = fast.m[3][2];
	for (; j < n; j++, p += group * vf.size) {
		float d[3]; int ahead = 0; for (int k = 0; k < group; k++) { const float *q = (const float *)(p + k * vf.size + vf.op); d[k] = a * q[0] + b * q[1] + g * q[2] + e; ahead += d[k] > 0; } if (!ahead) continue; if (group == 3) { if (ahead == 3) break; slow(3, (i + j) * 3, 3); stats.verts -= 3; continue; }
		const float *q0 = (const float *)(p + vf.op), *q1 = (const float *)(p + vf.size + vf.op); u32 k0 = *(const u32 *)(p + vf.oc), k1 = *(const u32 *)(p + vf.size + vf.oc); const float *t0 = vf.t ? (const float *)(p + vf.ot) : NULL, *t1 = vf.t ? (const float *)(p + vf.size + vf.ot) : NULL; int all = 15;
		for (int k = 0; k < 2; k++) {
			float t = k; if (ahead == 1 && d[k] <= 0) { t = d[0] / (d[0] - d[1]); t += k ? -1e-4f : 1e-4f; if (t < 0) t = 0; if (t > 1) t = 1; } const float *q = k ? q1 : q0, *uv = k ? t1 : t0; float x = q[0], y = q[1], z = q[2], u = uv ? uv[0] : 0, v = uv ? uv[1] : 0; u32 col = k ? k1 : k0;
			if (t != k) { x = q0[0] + (q1[0] - q0[0]) * t; y = q0[1] + (q1[1] - q0[1]) * t; z = q0[2] + (q1[2] - q0[2]) * t; if (uv) { u = t0[0] + (t1[0] - t0[0]) * t; v = t0[1] + (t1[1] - t0[1]) * t; } if (k0 != k1) { int f = t * 256; col = 0; for (int h = 0; h < 32; h += 8) { int r0 = k0 >> h & 255, r1 = k1 >> h & 255; col |= (u32)(r0 + ((r1 - r0) * f >> 8)) << h; } } }
			all &= fast_float(&c[w + k], x, y, z, u, v, col);
		}
		if (all) continue; if (c[w].z > fast.near) fast.near = c[w].z; if (c[w + 1].z > fast.near) fast.near = c[w + 1].z; w += 2;
	}
	if (w) { if (fast.lift) lift(c, w); lines(c, w); } return j;
}
#ifdef DREAMCAST
int strips_short(Corner *to, const void *index, const u32 *words, struct Fast *f, int strips), strips_float(Corner *to, const void *index, const u32 *words, struct Fast *f, int strips);
/* Programs that send a model in strips draw hundreds of them with nothing between: w, the first of these commands, n: how many words there may be. How many were done */
static u32 fast_strips(const u32 *w, u32 n) { if (ready_old) ready_clear();
	u32 k = 0, m = 0, most = draw_left(); if (most < 48) most = 250; for (; k < n && w[k] >> 16 == 0x0404; k++) { u32 c = w[k] & 0xFFFF; if (c < 3 || m + c > most) break; m += c; } if (k < 2) return 0;
	Corner *to = draw_room(m); fast.vaddr = st.vaddr; fast.near = 0; int left = (fast.kind == 1 ? strips_short : strips_float)(to, (const void *)st.iaddr, w, &fast, k); if (left) { k -= left; m = 0; for (u32 i = 0; i < k; i++) m += w[i] & 0xFFFF; }
	if (fast.end != to) draw_done(fast.end - to); if (fast.near > top) top = fast.near > TOP_LAST ? TOP_LAST : fast.near; st.iaddr += m * 2; stats.verts += m; stats.tris += m - k * 2; return k;
}
#else
static u32 fast_strips(const u32 *w, u32 n) { return 0; }
#endif
static void fast_rows(int kind, u32 n) {
	static Corner c[96] __attribute__((aligned(32))); n /= kind == 1 ? 2 : 3; int group = kind == 1 ? 2 : 3; fast.near = 0; stats.verts += n * group;
	for (u32 i = 0; i < n; ) {
		int m = n - i > 40 ? 40 : n - i; if (i % 40 == 0 && unseen(i * group, m * group)) { i += m; continue; } Corner *k = group == 3 ? draw_room(m * 3) : c, *e; int left = row(k, i * group, m, group, &e), w = e - k; i += m - left;
		if (w) { if (fast.lift) lift(k, w); if (group == 3) { draw_done(w); stats.tris += w / 3; } else lines(k, w); } if (left) { u32 j = near_rows(i, n - i, group); if (j) { i += j; continue; } int k = left < 8 ? left : 8; slow(kind, i * group, k * group); i += k; stats.verts -= k * group; }
	}
	if (!fast.lift && fast.near > top) top = fast.near > TOP_LAST ? TOP_LAST : fast.near;
}
static void fast_strip(u32 n) { if (ready_old) ready_clear();
	float near = 0; fast.vaddr = st.vaddr; fast.near = 0; for (u32 from = 0; from + 2 < n; ) {
		u32 m = n - from > 128 ? 128 : n - from; if (unseen(from, m)) { stats.verts += m; from += m - 2; continue; } Corner *k = draw_room(m);
#ifndef DREAMCAST
#define corners_short corners_float
#endif
		if (fast.kind || fast.plain) {
			int r = (fast.kind == 1 ? corners_short : corners_float)(k, fast.plain ? plain_list(from, m) : (const u16 *)st.iaddr + from, m, &fast);
			if (r >= 0) { if (!(r >> 8)) { if (fast.lift) lift(k, m); else if (fast.near > near) near = fast.near; k[m - 1].flags = END; draw_done(m); stats.tris += m - 2; } stats.verts += m; from += m - 2; continue; }
		}
		int all = 31, any = 0; for (u32 i = 0; i < m; i++) { int o = fast_get(&k[i], index_of(from + i)); all &= o; any |= o; }
		if (any & 16) { if (!all) slow(4, from, m); } else if (!all) { if (fast.lift) lift(k, m); else for (u32 i = 0; i < m; i++) if (k[i].z > near) near = k[i].z; k[m - 1].flags = END; draw_done(m); stats.tris += m - 2; }
		stats.verts += m; from += m - 2; if (from + 2 >= n) break;
	}
	if (near > top) top = near > TOP_LAST ? TOP_LAST : near;
}
/* those that share an edge become a strip; to[]: all corners are ready */
static void joined(const u16 *ix, const Corner *c, int n) {
	for (int i = 0; i < n; ) {
		Corner *k = draw_room(8); u32 p = ix[i + 1], q = ix[i + 2]; copy8(k, &c[i]); copy8(k + 1, &c[i + 1]); copy8(k + 2, &c[i + 2]); i += 3; int m = 3;
		while (m < 8 && i < n) {
			u32 b0 = ix[i], b1 = ix[i + 1], b2 = ix[i + 2], e0 = p, e1 = q; int x; if (m & 1) { e0 = q; e1 = p; }
			if (b0 == e0 && b1 == e1) x = 2; else if (b1 == e0 && b2 == e1) x = 0; else if (b2 == e0 && b0 == e1) x = 1; else break; copy8(&k[m++], &c[i + x]); p = q; q = ix[i + x]; i += 3;
		}
		k[m - 1].flags = END; draw_done(m); stats.tris += m - 2;
	}
}
/* one corner after the other: for a piece that is partly behind the eye */
static float some_triangles(u32 i, u32 n, float near) {
	while (i < n) {
		Corner *k = draw_room(8); u32 a[8]; for (int j = 0; j < 3; j++) a[j] = index_of(i + j); int o[3]; for (int j = 0; j < 3; j++) o[j] = fast_get(&k[j], a[j]); i += 3; stats.tris++;
		if (o[0] & o[1] & o[2]) continue; if ((o[0] | o[1] | o[2]) & 16) { slow(3, i - 3, 3); continue; }
		int m = 3; while (m < 8 && i < n) {         /* those that share an edge become a strip */
			u32 p = a[m - 2 + (m & 1)], q = a[m - 1 - (m & 1)], b0 = index_of(i), b1 = index_of(i + 1), b2 = index_of(i + 2), x; if (b0 == p && b1 == q) x = b2; else if (b1 == p && b2 == q) x = b0; else if (b2 == p && b0 == q) x = b1; else break;
			if (fast_get(&k[m], x) & 16) break; a[m++] = x; i += 3; stats.tris++; }
		for (int j = 0; j < m; j++) if (k[j].z > near) near = k[j].z; k[m - 1].flags = END; draw_done(m);
	}
	return near;
}
static void fast_triangles(u32 n) {
	if (!vf.i) { fast_rows(3, n); return; }
	static Corner c[126] __attribute__((aligned(32))); const u16 *ix = (const u16 *)AT(st.iaddr); float near = 0; n -= n % 3; stats.verts += n; if (ready_old) ready_clear(); fast.near = 0;
	for (u32 i = 0; i < n; i += 126) {
		int m = n - i > 126 ? 126 : n - i; if (unseen(i, m)) continue;
		if (fast.kind || fast.plain) { const u16 *x = fast.plain ? plain_list(i, m) : ix + i; fast.vaddr = fast.plain ? fast.vaddr : st.vaddr; int r = (fast.kind == 1 ? corners_short : corners_float)(c, x, m, &fast); if (r >= 0) { if (!(r >> 8)) { if (fast.lift) lift(c, m); else if (fast.near > near) near = fast.near; joined(x, c, m); } continue; } }
		if (fast.lift) { stats.verts -= m; slow(3, i, m); } else near = some_triangles(i, i + m, near);
	}
	if (near > top) top = near > TOP_LAST ? TOP_LAST : near;
}
#define KNOWN 128                                   /* corners that were calculated already: with indices most are used several times */
static Vtx known[KNOWN]; static u32 known_ix[KNOWN];
static void slow(int kind, u32 from, u32 n) {         /* everything else with a third dimension, and what is partly behind the eye */
#ifdef DREAMCAST
	mat_load((matrix_t *)clip_m);
#endif
	{
		if (vf.i) for (int i = 0; i < KNOWN; i++) known_ix[i] = ~0u;
		int keep = 0, group = kind == 6 || kind == 1 ? 2 : kind == 3 ? 3 : 1, step = MOST / group * group; if (kind == 4) step &= ~1; u32 done = from; n += from;
		while (done < n) {
			int k = 0; for (; k < step - (keep && kind != 4 ? 0 : 0) && done < n; k++, done++) {
				u32 ix = index_at(done); Vtx *t = &tv[keep + k]; int slot = ix & (KNOWN - 1); if (vf.i && known_ix[slot] == ix) { *t = known[slot]; continue; }
				Raw r; raw_get(&r, ix); transform(t, &r); if (how.twice & 2) alpha_fixed(t); if (look.offset && how.tme && (VAL(0xC9) & 7) == 4) { t->more |= t->argb & 0xFFFFFF; t->argb |= 0xFFFFFF; }
				if (vf.i) { known[slot] = *t; known_ix[slot] = ix; }
			}
			int m = keep + k; keep = 0;
			if (kind >= 3 && kind < 6) { emit(kind, m); if (kind == 4 && done < n) { tv[0] = tv[m - 2]; tv[1] = tv[m - 1]; keep = 2; } else if (kind == 5) { tv[1] = tv[m - 1]; keep = 2; } }
			else {
				float near, far; int bad, was = flat_z; batch(m, &near, &far, &bad); place(near, far, tv[0].z * iw_[0]); static Corner c[MOST + 4]; for (int i = 0; i < m; i++) if (!behind[i]) corner(&c[i], &tv[i], iw_[i], batch_s, batch_z); stats.verts += m;
				if (kind == 0) { for (int i = 0; i < m; i++) if (!behind[i]) dot(&c[i]); } else if (kind == 6) { for (int i = 0; i + 1 < m; i += 2) if (!behind[i] && !behind[i + 1]) sprite(&c[i], &c[i + 1]); }
				else for (int i = 0; i + 1 < m; i += kind == 1 ? 2 : 1) {
					if (behind[i] && behind[i + 1]) continue; if (behind[i] | behind[i + 1]) { Vtx o; float p = cut_near(&tv[i]), q = cut_near(&tv[i + 1]); mix(&o, &tv[i], &tv[i + 1], p / (p - q)); corner(&c[i + behind[i + 1]], &o, 1 / (o.w > 1e-3f ? o.w : 1e-3f), batch_s, batch_z); if (kind == 2 && behind[i + 1]) { line(&c[i], &c[i + 1]); continue; } }
					line(&c[i], &c[i + 1]); }
				if (kind == 2) { tv[0] = tv[m - 1]; keep = 1; } flat_z = was;
			}
		}
	}
#ifdef DREAMCAST
	if (fast.on) mat_load((matrix_t *)fast.m);
#endif
}
static void part_of(u32 n) {                        /* sprites in the places of the screen: how far do they reach? */
	want_w = want_h = 0; if (n > 64 || !vf.t || (VAL(0xB8) & 15) > 9 || (VAL(0xB8) >> 8 & 15) > 9) return; float u = 0, v = 0; for (u32 i = 0; i < n; i++) { const u8 *p = AT(st.vaddr + index_at(i) * vf.size) + vf.ot; float a, b; if (vf.t == 1) { a = p[0]; b = p[1]; } else if (vf.t == 2) { a = ((const u16 *)p)[0]; b = ((const u16 *)p)[1]; } else { a = ((const float *)p)[0]; b = ((const float *)p)[1]; } if (!(a >= 0 && b >= 0)) return; if (a > u) u = a; if (b > v) v = b; }
	if (u > 1020 || v > 1020) return; want_w = (int)(u + 1.99f); want_h = (int)(v + 1.99f);
}
/* Sprites in the places of the screen: what programs with two dimensions consist of */
static inline void place_of(const u8 *p, float *x, float *y, float *u, float *v) {
	const u8 *q = p + vf.op; if (vf.p == 2) { *x = ((const s16 *)q)[0]; *y = ((const s16 *)q)[1]; } else if (vf.p == 3) { *x = ((const float *)q)[0]; *y = ((const float *)q)[1]; } else { *x = ((const s8 *)q)[0]; *y = ((const s8 *)q)[1]; }
	q = p + vf.ot; if (vf.t == 2) { *u = ((const s16 *)q)[0]; *v = ((const s16 *)q)[1]; } else if (vf.t == 3) { *u = ((const float *)q)[0]; *v = ((const float *)q)[1]; } else if (vf.t) { *u = q[0]; *v = q[1]; } else *u = *v = 0;
}
static void fast_sprites(u32 n, float iu, float iv) {
	const u8 *p = (const u8 *)AT(st.vaddr); u32 size = vf.size, one = material; float near = -1, z = 0, X0 = out_x0, Y0 = out_y0, X1 = out_x1, Y1 = out_y1, sx_ = view_sx, sy_ = view_sy, ox = view_ox, oy = view_oy, u_ = now_tex.u0, v_ = now_tex.v0; n &= ~1u; stats.verts += n; if (flat_z != 2) z = top_next();
	for (u32 i = 0; i < n; ) {
		int m = n - i > 48 ? 24 : (n - i) / 2; Corner *k = draw_room(m * 4), *o = k;
		for (; m; m--, i += 2) {
			const u8 *a, *b; if (vf.i) { a = p + index_of(i) * size; b = p + index_of(i + 1) * size; } else { a = p; b = p + size; p = b + size; } float x0, y0, x1, y1, u0, v0, u1, v1; place_of(a, &x0, &y0, &u0, &v0); place_of(b, &x1, &y1, &u1, &v1); u32 c = c32(vf.c == 7 ? *(const u32 *)(b + vf.oc) : vf.c ? col_of(b + vf.oc) : one);
			if (flat_z == 2) { float q = nearness(vf.p == 2 ? *(const u16 *)(b + vf.op + 4) : vf.p == 3 ? *(const float *)(b + vf.op + 8) : *(const s8 *)(b + vf.op + 2)); if (q != near) { z = flat_depth(q); near = q; } }
			x0 = x0 * sx_ + ox; x1 = x1 * sx_ + ox; y0 = y0 * sy_ + oy; y1 = y1 * sy_ + oy; u0 = u_ + u0 * iu; u1 = u_ + u1 * iu; v0 = v_ + v0 * iv; v1 = v_ + v1 * iv;
			if (!(x0 < x1 && y0 < y1 && x0 >= X0 && y0 >= Y0 && x1 <= X1 && y1 <= Y1)) { Corner f = { VERTEX, x0, y0, z, u0, v0, c, 0 }, g = { VERTEX, x1, y1, z, u1, v1, c, 0 }; if (sprite_to(o, &f, &g)) o += 4; continue; }
#define OUT4(e, X, Y, U, V) { o->flags = e; o->x = X; o->y = Y; o->z = z; o->u = U; o->v = V; o->argb = c; o->more = 0; o++; }
			OUT4(VERTEX, x0, y0, u0, v0) OUT4(VERTEX, x1, y0, u1, v0) OUT4(VERTEX, x0, y1, u0, v1) OUT4(END, x1, y1, u1, v1)
		}
		if (o != k) { draw_done(o - k); stats.tris += (o - k) / 2; }
	}
}
#include "model.h"
static const u32 *here; static u32 here_n, here_more;     /* the command that is done, and how many of those behind it were done with it */
static void prim(u32 v) {
	sure = 0;
	int kind = v >> 16 & 7; u32 n = v & 0xFFFF; if (!n || kind == 7) return; form_set(VAL(0x12)); if (!vf.p || !good(st.vaddr) || (vf.i && !good(st.iaddr))) return;
	target_ready(); draw_early = scene.addr == recent[0] || scene.addr == recent[1] || scene.addr == recent[2] || scene.addr == recent[3]; if (!scene.live && scene.any && !(VAL(0xD3) & 1)) goto skip;
	if (scene.own && kind == 6 && VAL(0x1E) & 1 && quake_over(VRAM_BASE | (VAL(0xA0) & 0x1FFFF0), top_next())) { show(); goto skip; }
	if (VAL(0xD3) & 1) { static const u8 off[5] = { 0x1E, 0x21, 0x22, 0x23, 0xE8 }; u32 was[5]; for (int i = 0; i < 5; i++) { was[i] = CMD(off[i]); st.c[off[i]] = 0; }      /* no tests while it is cleared */
		int ok = look_set(kind); for (int i = 0; i < 5; i++) st.c[off[i]] = was[i]; if (ok) clear_picture(kind, n); goto skip; }
	want_w = want_h = 0; if (kind == 6 && vf.through && VAL(0x1E) & 1) { part_of(n); if (now_part && ((want_w && want_w < now_w ? want_w : now_w) > now_part->pw || (want_h && want_h < now_h ? want_h : now_h) > now_part->ph)) changed = 1; } else if (now_part && (now_part->pw < now_w || now_part->ph < now_h)) changed = 1;
	if (!look_set(kind)) goto skip; scene.any = 1;
	if (vf.through) {
		float iu = 1, iv = 1; if (how.tme) { iu = now_tex.su / (1 << (VAL(0xB8) & 15)); iv = now_tex.sv / (1 << (VAL(0xB8) >> 8 & 15)); }
		if (kind == 6 && !how.twice && !look.offset && vf.nm == 1 && !vf.w) { fast_sprites(n, iu, iv); goto skip; }
		static Corner c[MOST + 4]; int keep = 0, group = kind == 6 || kind == 1 ? 2 : kind == 3 ? 3 : 1; Corner first; u32 done = 0; int step = MOST / group * group; float z = 0, near = -1;
		while (done < n) {
			int k = 0; for (; k < step && done < n; k++, done++) {
				Raw r; raw_get(&r, index_at(done)); Corner *q = &c[keep + k]; q->flags = VERTEX; q->x = r.p[0] * view_sx + view_ox; q->y = r.p[1] * view_sy + view_oy; q->u = now_tex.u0 + r.t[0] * iu; q->v = now_tex.v0 + r.t[1] * iv; q->argb = c32(r.c); q->more = 0; z = r.p[2];
				if (how.twice) { Vtx t = { .argb = how.twice & 4 ? q->argb | 0xFFFFFF : q->argb }; if (how.twice & 1) { u32 a = t.argb; for (int j = 0; j < 24; j += 8) { u32 x = (a >> j & 255) * 2; a = (a & ~(255u << j)) | (x > 255 ? 255 : x) << j; } t.argb = a; } alpha_fixed(&t); q->argb = t.argb; }
				if (look.offset) { q->more = q->argb & 0xFFFFFF; q->argb |= 0xFFFFFF; }
				if (flat_z == 2) { float nn = nearness(z); if (kind == 6 ? (k & 1) : 1) { if (nn != near) { batch_z = flat_depth(nn); near = nn; } } q->z = batch_z; }
				else { if (near < 0) { batch_z = top_next(); near = 0; } q->z = batch_z; }
				if (kind == 5 && done == 0) first = *q;
			}
			int m = keep + k; stats.verts += k; keep = 0;
			switch (kind) {
			case 0: for (int i = 0; i < m; i++) dot(&c[i]); break;
			case 1: for (int i = 0; i + 1 < m; i += 2) line(&c[i], &c[i + 1]); break;
			case 2: for (int i = 0; i + 1 < m; i++) line(&c[i], &c[i + 1]); c[0] = c[m - 1]; keep = 1; break;
			case 3: for (int i = 0; i + 2 < m; i += 3) { Corner *q = draw_room(3); memcpy(q, &c[i], 96); q[2].flags = END; draw_done(3); stats.tris++; } break;
			case 4: if (m >= 3) { Corner *q = draw_room(m); memcpy(q, c, m * 32); q[m - 1].flags = END; draw_done(m); stats.tris += m - 2; } c[0] = c[m - 2 > 0 ? m - 2 : 0]; c[1] = c[m - 1]; keep = m > 1 ? 2 : 1; break;
			case 5: for (int i = done == (u32)m ? 1 : 0; i + 1 < m; i++) { Corner *q = draw_room(3); q[0] = first; q[1] = c[i]; q[2] = c[i + 1]; q[2].flags = END; draw_done(3); stats.tris++; } c[0] = c[m - 1]; keep = 1; break;
			case 6: for (int i = 0; i + 1 < m; i += 2) sprite(&c[i], &c[i + 1]); break;
			}
		}
		goto skip;
	}
	if (fast.on && (kind == 3 || kind == 4 || (kind == 1 && !vf.i))) {
#ifdef DREAMCAST
		mat_load((matrix_t *)fast.m);
#endif
		if (ge_models && kind >= 3) { u32 k = model_draw(here, here_n); if (k) { here_more = k - 1; sure = kind == 4; return; } }
		if (kind == 4) { fast_strip(n); sure = vf.i == 2; } else if (kind == 1) fast_rows(1, n); else { fast_triangles(n); sure = 0; }
	} else { slow(kind, 0, n); sure = 0; }
skip:
	(void)sides; if (vf.i) st.iaddr += n << (vf.i - 1); else st.vaddr += n * vf.size * vf.nm;
}

/* ---- curved surfaces: points between the given ones are calculated, then it is a net of triangles */
static void weights(float t, float *w, float *d, int spline, int seg, int segs, int edge) {
	if (!spline) { float s = 1 - t; w[0] = s * s * s; w[1] = 3 * s * s * t; w[2] = 3 * s * t * t; w[3] = t * t * t; d[0] = -3 * s * s; d[1] = 3 * s * s - 6 * s * t; d[2] = 6 * s * t - 3 * t * t; d[3] = 3 * t * t; return; }
	float k[8]; for (int i = 0; i < 8; i++) k[i] = seg + i - 3; if (edge & 1) for (int i = 0; i < 8; i++) if (k[i] < 0) k[i] = 0; if (edge & 2) for (int i = 0; i < 8; i++) if (k[i] > segs) k[i] = segs; float x = seg + t, n[4][4] = { { 1 } };        /* de Boor */
	for (int p = 1; p < 4; p++) for (int i = 0; i <= p; i++) { float v = 0; if (i > 0) { float a = k[3 - p + i], b = k[3 + i]; if (b > a) v += (x - a) / (b - a) * n[p - 1][i - 1]; } if (i < p) { float a = k[4 - p + i], b = k[4 + i]; if (b > a) v += (b - x) / (b - a) * n[p - 1][i]; } n[p][i] = v; }
	for (int i = 0; i < 4; i++) { w[i] = n[3][i]; float a = i > 0 ? n[2][i - 1] : 0, b = i < 3 ? n[2][i] : 0, ka = k[3 + i] - k[i], kb = k[4 + i] - k[1 + i]; d[i] = 3 * ((ka > 0 ? a / ka : 0) - (kb > 0 ? b / kb : 0)); }
}
#ifdef DREAMCAST
#define FINEST 8
#else
#define FINEST 32
#endif
typedef struct { float p[3], d[3], n[3], t[2], c[4]; } Sum;  /* d: the way it goes in the direction of v */
typedef struct { float w[4], d[4]; } Wt;
static int outside(Raw *r) {                        /* beyond which edges of the picture. w[]: its place on the screen, and if it has one */
	const float *p = r->p;
	float x = clip_m[0][0] * p[0] + clip_m[1][0] * p[1] + clip_m[2][0] * p[2] + clip_m[3][0], y = clip_m[0][1] * p[0] + clip_m[1][1] * p[1] + clip_m[2][1] * p[2] + clip_m[3][1], z = clip_m[0][2] * p[0] + clip_m[1][2] * p[1] + clip_m[2][2] * p[2] + clip_m[3][2], w = clip_m[0][3] * p[0] + clip_m[1][3] * p[1] + clip_m[2][3] * p[2] + clip_m[3][3];
	r->w[2] = w > 1e-4f; if (r->w[2] > 0) { r->w[0] = x / w * sx; r->w[1] = y / w * sy; }
	return (x < -w) | (x > w) << 1 | (y < -w) << 2 | (y > w) << 3 | (w < 0 || (VAL(0x1C) & 1 ? z + w : w - 1e-3f) < 0) << 4;
}
/* Into how many parts is a piece to be divided, so that nobody sees the corners? An arc of this length is off by less than half a point then */
static int parts_of(const Raw *c, int lines, int next, int line, int step, int pieces, int most) {
	float l = 0; for (int i = 0; i < lines; i++) for (int k = 0; k < pieces; k++) {
		const Raw *a = &c[i * line + k * step * next]; float s = 0; for (int j = 0; j < 3; j++) { const Raw *b = a + next; if (a->w[2] <= 0 || b->w[2] <= 0) return most; float x = b->w[0] - a->w[0], y = b->w[1] - a->w[1]; s += sqrtf(x * x + y * y); a = b; } if (step == 1) s /= 3; if (s > l) l = s; }
	int q = (int)sqrtf(l * .6f) + 1; if (q < 2) q = 2; return q < most ? q : most;
}
static void surface(u32 v, int spline) {
	int nu = v & 255, nv = v >> 8 & 255, du = VAL(0x36) & 127, dv = VAL(0x36) >> 8 & 127; if (!du) du = 1; if (!dv) dv = 1; if (du > FINEST) du = FINEST; if (dv > FINEST) dv = FINEST; form_set(VAL(0x12)); if (!vf.p || nu < 4 || nv < 4 || nu * nv > 4096 || !good(st.vaddr)) return;
	if (vf.i && !good(st.iaddr)) return; target_ready(); int su = spline ? nu - 3 : (nu - 1) / 3, sv = spline ? nv - 3 : (nv - 1) / 3, w = su * du + 1, all = nu * nv, step = spline ? 1 : 3; if (!look_set(4)) return;
	u8 *room = malloc(all * (sizeof(Raw) + 1) + w * (2 * sizeof(Vtx) + sizeof(Wt)) + nu * sizeof(Sum) + su + 64); if (!room) return; scene.any = 1;
	Raw *c = (Raw *)room; Vtx *o = (Vtx *)(c + all); Wt *wu = (Wt *)(o + 2 * w); Sum *sum = (Sum *)(wu + w); u8 *out = (u8 *)(sum + nu), *seen = out + all; int normal = !vf.n && (how.lte || (how.tme && (how.map == 2 || (how.map == 1 && how.src >= 2)))), colour = vf.c;
	int behind_ = 0; for (int i = 0; i < all; i++) { raw_get(&c[i], index_at(i)); out[i] = outside(&c[i]); behind_ |= out[i] & 16; }
	/* all of it lies between its points. When they are before the eye, so is the rest */
	int quick_ = fast.on && !behind_ && !fast_post && !(soft.on && soft.full); Corner *co = (Corner *)o; float near = 0, ip = 1 / vf.sp, it = vf.t ? 1 / vf.st : 1; _Static_assert(sizeof(Vtx) == sizeof(Corner), "room");
	du = parts_of(c, nv, 1, nu, step, su, du); dv = parts_of(c, nu, nu, 1, step, sv, dv); w = su * du + 1;
	for (int x = 0; x < w; x++) { int px = x / du; if (px >= su) px = su - 1; weights((float)(x - px * du) / du, wu[x].w, wu[x].d, spline, px, su, v >> 16 & 3); }
#ifdef DREAMCAST
	mat_load(quick_ ? (matrix_t *)fast.m : (matrix_t *)clip_m);
#endif
	for (int py = 0; py < sv; py++) {
		int by = py * step, any = 0; for (int px = 0; px < su; px++) { int a = 31; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) a &= out[(by + j) * nu + px * step + i]; seen[px] = !a; any |= !a; }
		if (any) for (int k = 0; k <= dv; k++) {
			float wv[4], dw[4]; weights((float)k / dv, wv, dw, spline, py, sv, v >> 18 & 3); int y = py * dv + k;
			for (int i = 0; i < nu; i++) { Sum *t = &sum[i]; memset(t, 0, sizeof *t); for (int j = 0; j < 4; j++) { const Raw *q = &c[(by + j) * nu + i]; float f = wv[j], g = dw[j]; for (int m = 0; m < 3; m++) { t->p[m] += q->p[m] * f; t->d[m] += q->p[m] * g; t->n[m] += q->n[m] * f; } t->t[0] += q->t[0] * f; t->t[1] += q->t[1] * f; if (colour) for (int m = 0; m < 4; m++) t->c[m] += (q->c >> m * 8 & 255) * f; } }
			for (int x = 0; x < w; x++) {
				int px = x / du; if (px >= su) px = su - 1; if (!seen[px] && !(px && x == px * du && seen[px - 1])) continue;
				const Sum *t = &sum[px * step]; const float *a = wu[x].w, *b = wu[x].d; Raw r;
#define MIX(f) (a[0] * t[0].f + a[1] * t[1].f + a[2] * t[2].f + a[3] * t[3].f)
#define WAY(f) (b[0] * t[0].f + b[1] * t[1].f + b[2] * t[2].f + b[3] * t[3].f)
				r.p[0] = MIX(p[0]); r.p[1] = MIX(p[1]); r.p[2] = MIX(p[2]);
				if (colour) { float q[4] = { MIX(c[0]), MIX(c[1]), MIX(c[2]), MIX(c[3]) }; r.c = 0; for (int m = 0; m < 4; m++) r.c |= (u32)(q[m] < 0 ? 0 : q[m] > 255 ? 255 : q[m]) << m * 8; } else r.c = c[0].c;
				if (vf.t) { r.t[0] = MIX(t[0]); r.t[1] = MIX(t[1]); } else { r.t[0] = (float)x / du; r.t[1] = (float)y / dv; }
				if (quick_ && !soft.on) { Corner *k_ = &co[(k & 1) * w + x]; k_->flags = fast_float(k_, r.p[0] * ip, r.p[1] * ip, r.p[2] * ip, r.t[0] * it, r.t[1] * it, r.c); continue; }
				if (normal) { float e[3] = { WAY(p[0]), WAY(p[1]), WAY(p[2]) }, f[3] = { MIX(d[0]), MIX(d[1]), MIX(d[2]) }; r.n[0] = e[1] * f[2] - e[2] * f[1]; r.n[1] = e[2] * f[0] - e[0] * f[2]; r.n[2] = e[0] * f[1] - e[1] * f[0]; unit(r.n); } else { r.n[0] = MIX(n[0]); r.n[1] = MIX(n[1]); r.n[2] = MIX(n[2]); }
				if (quick_) { Corner *k_ = &co[(k & 1) * w + x]; int e = fast_float(k_, r.p[0] * ip, r.p[1] * ip, r.p[2] * ip, r.t[0] * it, r.t[1] * it, r.c); if (!normal || soft.skew) length_one(r.n); soft_one(k_, r.n); k_->flags = e; } else transform(&o[(k & 1) * w + x], &r);
			}
			if (k) for (int px = 0; px < su; ) {
				if (!seen[px]) { px++; continue; } int e = px; while (e < su && seen[e]) e++;
				for (int x = px * du; x < e * du; ) {
					int n = 0; if (quick_) {
						n = e * du - x + 1; if (n > 60) n = 60; Corner *t = draw_room(n * 2); const Corner *p0 = &co[(~k & 1) * w + x], *p1 = &co[(k & 1) * w + x]; int all_ = 15; for (int i = 0; i < n; i++, t += 2, p0++, p1++) { all_ &= p0->flags & p1->flags; copy8(t, p0); copy8(t + 1, p1); t[0].flags = t[1].flags = VERTEX; if (t->z > near) near = t->z; if (t[1].z > near) near = t[1].z; }
						if (!all_) { t[-1].flags = END; if (fast.lift) lift(t - n * 2, n * 2); draw_done(n * 2); stats.tris += n * 2 - 2; } stats.verts += n * 2; x += n - 1; continue;
					}
					for (; x + n <= e * du && n < MOST / 2; n++) { tv[n * 2] = o[(~k & 1) * w + x + n]; tv[n * 2 + 1] = o[(k & 1) * w + x + n]; } emit(4, n * 2); x += n - 1; }
				px = e;
			}
		}
	}
	if (quick_ && !fast.lift && near > top) top = near > TOP_LAST ? TOP_LAST : near;
	free(room);
}
/* copies pictures. Onto the one that is being made it is a polygon with the other as its texture */
static void transfer(int wide) {
	u32 s = (VAL(0xB2) & 0xFFFFF0) | (VAL(0xB3) & 0xFF0000) << 8, d = (VAL(0xB4) & 0xFFFFF0) | (VAL(0xB5) & 0xFF0000) << 8; int sw = VAL(0xB3) & 0x7F8, dw = VAL(0xB5) & 0x7F8, x0 = VAL(0xEB) & 1023, y0 = VAL(0xEB) >> 10 & 1023, x1 = VAL(0xEC) & 1023, y1 = VAL(0xEC) >> 10 & 1023, w = (VAL(0xEE) & 1023) + 1, h = (VAL(0xEE) >> 10 & 1023) + 1, b = wide ? 4 : 2;
	if ((d & 0x0F000000) == 0x04000000) d = VRAM_BASE | (d & 0x1FFFFF); u32 fb = VRAM_BASE | (VAL(0x9C) & 0x1FFFF0), fw = VAL(0x9D) & 0x7FC, off = d - fb; int known = 0; for (int i = 0; i < 4; i++) known |= recent[i] == fb;
	if (d >= fb && fw && off < fw * 272 * b && (int)fw == dw && known && !target_at(fb)) {
		changed = 1;
		struct State was = st; int rows = off / b / fw, cols = off / b % fw; x1 += cols; y1 += rows; target_ready();
		for (int y = 0; y < h; y += 256) for (int x = 0; x < w; x += 256) {
			int pw = w - x > 256 ? 256 : w - x, ph = h - y > 256 ? 256 : h - y; u32 a = s + ((y0 + y) * sw + x0 + x) * b; int skip = (a & 15) / b; a &= ~15u; int tw = pw + skip > 256 ? 9 : 8;
			st.c[0xA0] = a & 0xFFFFFF; st.c[0xA8] = sw | (a >> 8 & 0x0F0000); st.c[0xB8] = tw | 8 << 8; st.c[0xC3] = wide ? 3 : VAL(0xD2) & 3; st.c[0xC2] = 0; st.c[0x1E] = 1; st.c[0xC9] = 3; st.c[0xC6] = 0; st.c[0x21] = st.c[0x22] = st.c[0x23] = st.c[0xD3] = 0; st.c[0xE8] = 0; form_set(0x800000 | 2 << 7); st.c[0x12] = 0x800000 | 2 << 7;
			changed = 1; if (!look_set(6)) continue; scene.any = 1; Corner p = { 0 }, q = { 0 }; float k = 1.f / (1 << tw); p.x = view_ox + (x1 + x) * view_sx; p.y = view_oy + (y1 + y) * view_sy; q.x = p.x + pw * view_sx; q.y = p.y + ph * view_sy; p.u = now_tex.u0 + skip * k * now_tex.su; q.u = now_tex.u0 + (skip + pw) * k * now_tex.su; p.v = now_tex.v0; q.v = now_tex.v0 + ph / 256.f * now_tex.sv; q.argb = ~0u; q.z = p.z = top_next(); sprite(&p, &q);
		}
		st = was; vf.form = 0; changed = 1; return;
	}
	for (int y = 0; y < h; y++) { u32 a = s + ((y0 + y) * sw + x0) * b, c = d + ((y1 + y) * dw + x1) * b; if (good(a) && good(c) && good(a + w * b - 1) && good(c + w * b - 1)) memmove(AT(c), AT(a), w * b); } ge_written(d + y1 * dw * b, (h + 1) * dw * b);
}

/* ---- lists */
#define QUEUE 64
static struct List { int id, used, busy; u32 pc, stall, cb; u32 stack[8][2]; int depth; u32 fin; int paused; } list[QUEUE]; static int list_no, first, count; static struct { u32 f[4]; int on; } cbs[16]; static int working;
static int lists_busy(void) { return count > 0; }
#define ADDRESS(v) ((((VAL(0x10) & 0x0F0000) << 8 | (v)) + st.offset) & 0x0FFFFFFF)
static const u8 quiet[32] = { 0x77, 0xDD, 0x19, 0, 0, 0xFC, 0x0F, 0xFC, 0x03 };      /* commands that change nothing of the look: a bit each; matrices are looked at on their own */
static inline void matrix(float *to, u32 v, int *tell) { float f = f24(v); if (*to != f) { *to = f; *tell = 1; } }
static int run(struct List *l) {                    /* 1: the end was reached, 0: it waits for more */
	ready_none(); sure = 0;
	for (;;) {
		if (l->stall && l->pc == l->stall) return 0; if (unlikely(!good(l->pc))) { say("the list at %08x leads nowhere", l->pc); return 1; }
		u32 w = M32(l->pc), c = w >> 24, v = w & 0xFFFFFF; l->pc += 4; if (st.c[c] != w) { st.c[c] = w; if (!(quiet[c >> 3] >> (c & 7) & 1)) changed = 1; }
		switch (c) {
		case 0x01: st.vaddr = ADDRESS(v); break; case 0x02: st.iaddr = ADDRESS(v); break; case 0x04:
			if (sure && !(changed | moved) && (v >> 16 & 7) == 4 && good(st.vaddr) && good(st.iaddr)) {
				const u32 *w = (const u32 *)AT(l->pc - 4); u32 most = l->stall > l->pc ? (l->stall - l->pc) / 4 + 1 : 4096, k = ge_models ? model_draw(w, most) : 0; if (!k && fast.kind && !fast.lift) k = fast_strips(w, most); if (k) { l->pc += (k - 1) * 4; break; }
				u32 n = v & 0xFFFF; fast_strip(n); st.iaddr += n * 2; break; }
			here = (const u32 *)AT(l->pc - 4); here_n = l->stall > l->pc ? (l->stall - l->pc) / 4 + 1 : 4096; here_more = 0; prim(v); l->pc += here_more * 4; break; case 0x05: surface(v, 0); break; case 0x06: surface(v, 1); break;
		case 0x08: l->pc = ADDRESS(v) & ~3u; break; case 0x0A: if (l->depth < 8) { l->stack[l->depth][0] = l->pc; l->stack[l->depth++][1] = st.offset; l->pc = ADDRESS(v) & ~3u; } break;
		case 0x0B: if (l->depth) { l->pc = l->stack[--l->depth][0]; st.offset = l->stack[l->depth][1]; } break;
		case 0x0C: {
			u32 before = M32(l->pc - 8), k = before >> 24, b = before >> 16 & 255;
			if (k == 0x0F) { int i = l->cb; if (i >= 0 && i < 16 && cbs[i].on && cbs[i].f[2]) guest_call(cbs[i].f[2], before & 0xFFFF, cbs[i].f[3], l->pc, 0); return 1; }
			if (k == 0x0E) {
				u32 to = (before & 0xFFFF) << 16 | (v & 0xFFFF); int i = l->cb;
				if (b >= 1 && b <= 3) { if (i >= 0 && i < 16 && cbs[i].on && cbs[i].f[0]) guest_call(cbs[i].f[0], before & 0xFFFF, cbs[i].f[1], l->pc, 0); } else if (b == 0x10 || b == 0x13) l->pc = (b == 0x13 ? l->pc - 8 + to : to) & 0x0FFFFFFC; else if ((b == 0x11 || b == 0x14) && l->depth < 8) { l->stack[l->depth][0] = l->pc; l->stack[l->depth++][1] = st.offset; l->pc = (b == 0x14 ? l->pc - 8 + to : to) & 0x0FFFFFFC; } else if (b == 0x12 && l->depth) { l->pc = l->stack[--l->depth][0]; st.offset = l->stack[l->depth][1]; }
				break;
			}
			return 1; }
		case 0x13: st.offset = v << 8; break; case 0x14: st.offset = l->pc - 4; break;
		case 0x2A: st.ib = v & 127; break; case 0x2B: if (st.ib < 96) st.bone[st.ib++] = f24(v); break; case 0x3A: st.iw = v & 15; break; case 0x3B: if (st.iw < 12) matrix(&st.world[st.iw++], v, &moved); break; case 0x3C: st.iv = v & 15; break; case 0x3D: if (st.iv < 12) matrix(&st.view[st.iv++], v, &moved); break;
		case 0x3E: st.ip = v & 15; break; case 0x3F: if (st.ip < 16) matrix(&st.proj[st.ip++], v, &changed); break; case 0x40: st.it = v & 15; break; case 0x41: if (st.it < 12) matrix(&st.tmat[st.it++], v, &moved); break;
		case 0xC4: { u32 a = (VAL(0xB0) & 0xFFFFF0) | (VAL(0xB1) & 0x0F0000) << 8, n = (v & 63) * 32; clut_load(a, n > 1024 ? 1024 : n); break; }
		case 0xCB: ge_written((VAL(0xA0) & 0xFFFFF0) | (VAL(0xA8) & 0x0F0000) << 8, 16); break;
		case 0xEA: transfer(v & 1); break;
		default: break;
		}
	}
}
u32 ge_turn;                                        /* goes on whenever all that the program has given is drawn */
int ge_work(void) {
	if (working) return 0; working = 1;
	while (count) { struct List *l = &list[first]; if (l->paused || !run(l)) break; l->busy = 0; l->used = 0; stats.lists++; first = (first + 1) % QUEUE; count--; ge_done(l->id); }
	working = 0; if (!count || (count == 1 && !list[first].paused && list[first].stall)) ge_turn++; if (!count) ge_done(-1); return 1;
}
static void queue(int front) {
	if (count == QUEUE) RET(0x80000022); int i = front ? (first + QUEUE - 1) % QUEUE : (first + count) % QUEUE; if (front) first = i; count++; struct List *l = &list[i]; memset(l, 0, sizeof *l); l->id = 0x35000000 | (++list_no & 0xFFFFFF); l->used = l->busy = 1; l->pc = A0 & 0x0FFFFFFC; l->stall = A1 & 0x0FFFFFFC; l->cb = A2;
	int id = l->id; ge_work(); RET(id);
}
static struct List *list_of(u32 id) { for (int i = 0; i < count; i++) if ((u32)list[(first + i) % QUEUE].id == id) return &list[(first + i) % QUEUE]; return NULL; }
static void h_sceGeListEnQueue(void) { queue(0); }
static void h_sceGeListEnQueueHead(void) { queue(1); }
static void h_sceGeListUpdateStallAddr(void) { struct List *l = list_of(A0); if (!l) RET(0x80000100); l->stall = A1 & 0x0FFFFFFC; ge_work(); RET(0); }
static void h_sceGeListDeQueue(void) { struct List *l = list_of(A0); if (!l) RET(0x80000100); while (&list[first] != l) { first = (first + 1) % QUEUE; count--; } first = (first + 1) % QUEUE; count--; RET(0); }
static void h_sceGeListSync(void) { struct List *l = list_of(A0); if (!l) RET(0); if (A1) RET(l->stall && l->pc == l->stall ? 3 : 2); wait_ge(l->id); }
static void h_sceGeDrawSync(void) { if (!count) RET(0); if (A0) RET(list[first].stall && list[first].pc == list[first].stall ? 3 : 2); if (working) RET(0); wait_ge(-1); }
static void h_sceGeContinue(void) { if (count) list[first].paused = 0; ge_work(); RET(0); }
static void h_sceGeBreak(void) { if (count) list[first].paused = 1; if (A0) count = 0; RET(0); }
static void h_sceGeSetCallback(void) { for (int i = 0; i < 16; i++) if (!cbs[i].on) { cbs[i].on = 1; memcpy(cbs[i].f, AT(A0), 16); RET(i); } RET(-1); }
static void h_sceGeUnsetCallback(void) { if (A0 < 16) cbs[A0].on = 0; RET(0); }
static void h_sceGeEdramGetAddr(void) { RET(VRAM_BASE); }
static void h_sceGeEdramGetSize(void) { RET(VRAM_SIZE); }
static void h_sceGeEdramSetAddrTranslation(void) { RET(1024); }
static void h_sceGeGetCmd(void) { RET(A0 < 256 ? st.c[A0] : 0); }
static void h_sceGeGetMtx(void) { u32 k = A0; if (k > 11) RET(-1); const float *m = k < 8 ? st.bone + k * 12 : k == 8 ? st.world : k == 9 ? st.view : k == 10 ? st.proj : st.tmat; for (int i = 0; i < (k == 10 ? 16 : 12); i++) { union { float f; u32 u; } b = { m[i] }; M32(A1 + i * 4) = b.u >> 8; } RET(0); }
static void h_sceGeSaveContext(void) { memcpy(AT(A0), st.c, 1024); RET(0); }
static void h_sceGeRestoreContext(void) { memcpy(st.c, AT(A0), 1024); changed = 1; RET(0); }
void ge_reset(void) {  need(WORK);
	for (int i = 1; i < texs; i++) tex_drop(&tex[i]); texs = 1; memset(tex_head, 0, sizeof tex_head); for (int i = 0; i < TARGETS; i++) { if (target[i].slot > 0 || (target[i].slot == 0 && target[i].addr)) draw_free(target[i].slot); target[i].slot = -1; target[i].addr = 0; }
	changed = 1; memset(&st, 0, sizeof st); for (int i = 0; i < 256; i++) st.c[i] = i << 24; memset(cbs, 0, sizeof cbs); memset(pal, 0, sizeof pal); count = first = working = 0; shown_addr = 0; memset(recent, 0, sizeof recent); ge_used = 0; memset(&scene, 0, sizeof scene); vf.form = 0; frame_no = 1; cpu_hash = 0; picture_new();
}
const Call ge_calls[] = {
	CALL(sceGeListEnQueue), CALL(sceGeListEnQueueHead), CALL(sceGeListUpdateStallAddr), CALL(sceGeListDeQueue), CALL(sceGeListSync), CALL(sceGeDrawSync), CALL(sceGeContinue), CALL(sceGeBreak), CALL(sceGeSetCallback), CALL(sceGeUnsetCallback), CALL(sceGeEdramGetAddr), CALL(sceGeEdramGetSize), CALL(sceGeEdramSetAddrTranslation), CALL(sceGeGetCmd), CALL(sceGeGetMtx), CALL(sceGeSaveContext), CALL(sceGeRestoreContext), { NULL }
};
