/* The emulator on a PC: the reference for the recompiler, with a painter that does what the PowerVR does.
 *
 *   host GAME.xiso|PROGRAM.xbe [-t seconds] [-s ms,ms,..: save these pictures] [-o folder] [-k "500:start 900-2000:a+up"] [-v: talk, -vv: every function] [-w sound.wav]
 * Time passes with the instructions that were carried out (-m: so many in a microsecond), so that every run is the same.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <pthread.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "../sys/krnl.h"
#include "../sys/nv2a.h"
#include "../sys/draw.h"
#ifndef FLAT
#include "../tests/platform.h"
#include <sys/time.h>
#endif
u8 *mem; int verbose; void krnl_set_time(u64 t); void gpu_tick(void); int gpu_open(void); void gpu_finish(void); u32 nv_screen(void);

/* ---- the painter */
#define W 640
#define H 480
static u32 pic[W * H]; static float depth[W * H]; static struct { int w, h, used, format; u32 *p; } texs[2048];
typedef struct { Look l; int first, n; } Run;
static struct { Corner *c; int n, room; Run *r; int runs, rroom; } list[LISTS]; static int now_list; int scenes;
void draw_look(const Look *l) {
	now_list = l->list; __typeof__(&list[0]) q = &list[now_list]; if (q->runs && !memcmp(&q->r[q->runs - 1].l, l, sizeof *l)) return;
	if (q->runs == q->rroom) q->r = realloc(q->r, (q->rroom = q->rroom * 2 + 64) * sizeof(Run)); q->r[q->runs].l = *l; q->r[q->runs].first = q->n; q->r[q->runs++].n = 0;
}
Corner *draw_room(int n) { __typeof__(&list[0]) q = &list[now_list]; if (q->n + n > q->room) q->c = realloc(q->c, (q->room = q->room * 2 + 1024) * sizeof(Corner)); return q->c + q->n; }
void draw_done(int n) { __typeof__(&list[0]) q = &list[now_list]; q->n += n; q->r[q->runs - 1].n += n; }
int draw_any(void) { return list[0].n + list[1].n + list[2].n; }
static u32 colour(int f, u32 v) { return f == T_1555 ? (v >> 15) * 0xFF000000u | (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31 : f == T_4444 ? (v >> 12) * 17u << 24 | (v >> 8 & 15) * 17 << 16 | (v >> 4 & 15) * 17 << 8 | (v & 15) * 17 : 0xFF000000 | (v >> 11) * 255 / 31 << 16 | (v >> 5 & 63) * 255 / 63 << 8 | (v & 31) * 255 / 31; }
u32 draw_space(void) { return 4 << 20; }
void draw_rows(int t, int y, int n, const u16 *s) { u32 *o = texs[t].p + y * texs[t].w; for (int i = 0; i < n * texs[t].w; i++) o[i] = colour(texs[t].format, s[i]); }
int draw_texture(int old, int w, int h, int f, const u16 *s, int order) {
	int i = old; if (i < 0) for (i = 0; i < 2048 && texs[i].used; i++) ; if (i == 2048) return -1;
	free(texs[i].p); texs[i].p = malloc(w * h * 4); texs[i].w = w; texs[i].h = h; texs[i].used = 1; texs[i].format = f; if (!s) return i; int m = w < h ? w : h;
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 k = y * w + x; if (order) { k = 0; for (int b = 0; 1 << b < m; b++) k |= (x >> b & 1) << 2 * b | (y >> b & 1) << (2 * b + 1); k += (w > h ? x / m : y / m) * m * m; } u32 v = s[k];
		texs[i].p[y * w + x] = colour(f, v); }
	return i;
}
void draw_free(int t) { if (t >= 0) texs[t].used = 0; }
static u32 texel(const Look *l, int x, int y) {
	int w = texs[l->tex].w, h = texs[l->tex].h;
	if (l->clamp_u) x = x < 0 ? 0 : x >= w ? w - 1 : x; else { int k = x & (2 * w - 1); x = l->flip_u && k >= w ? 2 * w - 1 - k : k & (w - 1); }
	if (l->clamp_v) y = y < 0 ? 0 : y >= h ? h - 1 : y; else { int k = y & (2 * h - 1); y = l->flip_v && k >= h ? 2 * h - 1 - k : k & (h - 1); }
	return texs[l->tex].p[y * w + x];
}
static float factor(int f, float sa, float other) { switch (f) { case B_ZERO: return 0; case B_ONE: return 1; case B_OTHER: return other; case B_NOT_OTHER: return 1 - other; case B_ALPHA: return sa; case B_REST: return 1 - sa; case B_DST_ALPHA: return 1; } return 0; }
static void tri(const Look *l, const Corner *a, const Corner *b, const Corner *c, int odd) {
	double area = (b->x - a->x) * (double)(c->y - a->y) - (c->x - a->x) * (double)(b->y - a->y); if (!(fabs(area) > 1e-9)) return;
	if (l->cull > 1) { double s = odd ? -area : area; if (l->cull == 2 ? s < 0 : s > 0) return; }
	double x0 = fmin(a->x, fmin(b->x, c->x)), x1 = fmax(a->x, fmax(b->x, c->x)), y0 = fmin(a->y, fmin(b->y, c->y)), y1 = fmax(a->y, fmax(b->y, c->y));
	int ix0 = x0 < 0 ? 0 : x0, ix1 = x1 > W ? W : ceil(x1), iy0 = y0 < 0 ? 0 : y0, iy1 = y1 > H ? H : ceil(y1);
	if (l->tile[2]) { if (ix0 < l->tile[0] * 32) ix0 = l->tile[0] * 32; if (iy0 < l->tile[1] * 32) iy0 = l->tile[1] * 32; if (ix1 > l->tile[2] * 32) ix1 = l->tile[2] * 32; if (iy1 > l->tile[3] * 32) iy1 = l->tile[3] * 32; }
	for (int y = iy0; y < iy1; y++) for (int x = ix0; x < ix1; x++) {
		double px = x + .5, py = y + .5, w0 = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / area, w1 = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / area, w2 = 1 - w0 - w1; if (w0 < 0 || w1 < 0 || w2 < 0) continue;
		float z = w0 * a->z + w1 * b->z + w2 * c->z, *d = &depth[y * W + x]; int dd = l->list == L_CUT ? F_NEAR_OR_SAME : l->depth; if (!(z < *d ? dd & 1 : z == *d ? dd & 2 : dd & 4)) continue;
		double iz = 1 / z; float col[4], off[4];
		for (int i = 0; i < 4; i++) { int s = 24 - i * 8; col[i] = (w0 * (a->argb >> s & 255) * a->z + w1 * (b->argb >> s & 255) * b->z + w2 * (c->argb >> s & 255) * c->z) * iz; off[i] = (w0 * (a->oargb >> s & 255) * a->z + w1 * (b->oargb >> s & 255) * b->z + w2 * (c->oargb >> s & 255) * c->z) * iz; }
		if (l->tex >= 0 && texs[l->tex].p) {
			double u = (w0 * a->u * a->z + w1 * b->u * b->z + w2 * c->u * c->z) * iz * texs[l->tex].w, v = (w0 * a->v * a->z + w1 * b->v * b->z + w2 * c->v * c->z) * iz * texs[l->tex].h; float t[4]; if (!(fabs(u) < 1e8 && fabs(v) < 1e8)) continue;
			if (l->smooth) { u -= .5; v -= .5; int xx = floor(u), yy = floor(v); float fu = u - xx, fv = v - yy; u32 q[4] = { texel(l, xx, yy), texel(l, xx + 1, yy), texel(l, xx, yy + 1), texel(l, xx + 1, yy + 1) }; for (int i = 0; i < 4; i++) { int s = 24 - i * 8; t[i] = ((q[0] >> s & 255) * (1 - fu) + (q[1] >> s & 255) * fu) * (1 - fv) + ((q[2] >> s & 255) * (1 - fu) + (q[3] >> s & 255) * fu) * fv; } }
			else { u32 q = texel(l, floor(u), floor(v)); for (int i = 0; i < 4; i++) t[i] = q >> (24 - i * 8) & 255; }
			if (!l->texalpha) t[0] = 255; for (int i = 0; i < 4; i++) col[i] = col[i] * t[i] / 255;
			if (l->offset) for (int i = 1; i < 4; i++) { col[i] += off[i]; if (col[i] > 255) col[i] = 255; }
		}
		if (l->list == L_CUT && col[0] < 96) continue;
		u32 *o = &pic[y * W + x], v = 0; float sa = col[0] / 255; if (l->list == L_BLEND) { for (int i = 1; i < 4; i++) { float dst = *o >> (24 - i * 8) & 255, k = col[i] * factor(l->src, sa, dst / 255) + dst * factor(l->dst, sa, col[i] / 255); v |= (u32)(k > 255 ? 255 : k) << (24 - i * 8); } } else for (int i = 1; i < 4; i++) v |= (u32)col[i] << (24 - i * 8);
		*o = v; if (l->write) *d = z;
	}
}
static int paint; static u32 corners_shown;
static void render(void) {
	memset(pic, 0, sizeof pic); memset(depth, 0, sizeof depth); static const int order[3] = { L_OPAQUE, L_CUT, L_BLEND };
	for (int k = 0; k < 3; k++) { int q = order[k]; for (int r = 0; r < list[q].runs; r++) { Run *u = &list[q].r[r]; const Corner *c = list[q].c + u->first; int from = 0; for (int i = 0; i < u->n; i++) { if (i - from >= 2) tri(&u->l, &c[i - 2], &c[i - 1], &c[i], (i - from) & 1); if (c[i].flags == END) from = i + 1; } } }
}
void draw_show(int yes) { if (yes) { scenes++; corners_shown += draw_any(); if (paint) render(); } for (int q = 0; q < LISTS; q++) list[q].n = list[q].runs = 0; }
void draw_memory(u32 a, u32 pitch, int b, int w, int h, int fifteen) {
	scenes++; if (!paint) return; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { u32 p = a + y * h / H * pitch + x * w / W * b, v = b == 4 ? G32(p) : G16(p); if (b == 2) v = fifteen ? (v >> 10 & 31) << 19 | (v >> 5 & 31) << 11 | (v & 31) << 3 : (v >> 11) << 19 | (v >> 5 & 63) << 10 | (v & 31) << 3; pic[y * W + x] = v & 0xFFFFFF; }
}
static void save(const char *name) { FILE *f = fopen(name, "wb"); if (!f) return; fprintf(f, "P6 %d %d 255\n", W, H); for (int i = 0; i < W * H; i++) { u8 c[3] = { pic[i] >> 16, pic[i] >> 8, pic[i] }; fwrite(c, 3, 1, f); } fclose(f); }

/* ---- the rest of the platform */
void die(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); exit(3); }
void say(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); }
static u64 skipped;
u64 real_us(void) { return now_us(); } void clock_picture(void) { }
#ifdef FLAT
static int mips = 200;
u64 now_us(void) { return (x86_steps + skipped) / mips; } void idle_us(u32 us) { skipped += (u64)us * mips; }
#else
static int mips = 20;                               /* percent: qemu is slower than a console, so the time of the program goes slower, too */
u64 now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); static u64 first; u64 n = t.tv_sec * 1000000ull + t.tv_nsec / 1000; if (!first) first = n; return (n - first) * mips / 100 + skipped; } void idle_us(u32 us) { skipped += us; }
#endif
u32 mem_peek(u32 a) { return G32(a & MASK); } u32 mem_stamp(u32 a) { (void)a; return 0; } void mem_zero(u32 a, u32 n) { memset(GP(a), 0, n); } void mem_free(u32 a, u32 n) { (void)a; (void)n; } void mem_copied(u32 a, u32 b, u32 n) { (void)a; (void)b; (void)n; } void mem_came(u32 a, u32 n, u64 at) { (void)a; (void)n; (void)at; } int mem_rom(u32 a, u32 n, u64 at, int fixed) { (void)a; (void)n; (void)at; (void)fixed; return 1; } void mem_dirty(u32 a) { (void)a; }
static u8 *image; static u64 image_size; static FILE *image_file;
int disc_read(u64 at, void *to, u32 n) { if (image_file) { memset(to, 0, n); if (at >= image_size) return -1; return fseeko(image_file, at, SEEK_SET) || !fread(to, 1, n, image_file); } if (at + n > image_size) { memset(to, 0, n); if (at >= image_size) return -1; n = image_size - at; } memcpy(to, image + at, n); return 0; }
static FILE *wav; static u32 sounds; static int peak; static u64 sound_end;
void sound_out(u32 a, u32 n, u32 rate) { u64 t = now_us(); if (sound_end < t) sound_end = t; sound_end += (u64)n * 1000000 / rate; sounds += n; for (u32 i = 0; i < n * 2; i++) { s16 v = G16(a + i * 2); if (abs(v) > peak) peak = abs(v); if (wav) fwrite(&v, 2, 1, wav); } }
int sound_left(void) { u64 t = now_us(); return sound_end > t ? (sound_end - t) * 48 / 1000 : 0; }

/* ---- voices, mixed in software; the reference for what the AICA gets */
#include "../sys/voice.h"
static short ad_[VOICES][2][64]; static u32 ad_block[VOICES];
void voice_start(int v) { ad_block[v] = ~0u; } void voice_change(int v) { (void)v; } void voice_stop(int v) { (void)v; }
static int one_sample(int n, u32 i, int c) {
	Voice *v = &voice[n]; u32 k = i * v->channels + c;
	switch (v->format) { case V_U8: return (G8(voice_page(v->base + k)) - 128) << 8; case V_S16: return (s16)G16(voice_page(v->base + k * 2)); case V_S24: case V_S32: return (s16)G16(voice_page(v->base + k * 4 + 2)); }
	static const int step[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
	static const int add[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
	u32 b = i / 64; if (ad_block[n] != b) { ad_block[n] = b; u32 at = v->base + b * 36 * v->channels; for (int ch = 0; ch < v->channels; ch++) { u32 h = G32(voice_page(at + ch * 4)); int p = (s16)h, x = h >> 16 & 127; if (x > 88) x = 88;
		for (int s = 0; s < 64; s++) { u32 w = at + 4 * v->channels + (s / 8 * v->channels + ch) * 4 + s % 8 / 2; int q = G8(voice_page(w)) >> (s & 1) * 4 & 15, st = step[x], d = st >> 3; if (q & 4) d += st; if (q & 2) d += st >> 1; if (q & 1) d += st >> 2; p += q & 8 ? -d : d; p = p < -32768 ? -32768 : p > 32767 ? 32767 : p; x += add[q & 7]; x = x < 0 ? 0 : x > 88 ? 88 : x; ad_[n][ch][s] = p; } } }
	return ad_[n][c][i & 63];
}
void voice_mix(u32 n) {
	static int mix[4800][2]; if (n > 4800) n = 4800; memset(mix, 0, sizeof mix);
	for (int i = 0; i < VOICES; i++) { Voice *v = &voice[i]; if (!v->on || v->paused || (v->stream && v->at >= v->to)) continue; u64 p = (u64)v->at << 16 | v->rest;
		for (u32 k = 0; k < n; k++, p += v->step) { u32 at = p >> 16; if (at > v->to) { if (v->loop && !v->stream && v->to >= v->from) at = v->from + (at - v->to - 1) % (v->to - v->from + 1); else break; } int l = one_sample(i, at, 0), r = v->channels == 2 ? one_sample(i, at, 1) : l; mix[k][0] += l * v->left >> 8; mix[k][1] += r * v->right >> 8; } ad_block[i] = ~0u; }
	for (u32 k = 0; k < n; k++) for (int c = 0; c < 2; c++) { int x = mix[k][c]; s16 o = x < -32768 ? -32768 : x > 32767 ? 32767 : x; if (abs(o) > peak) peak = abs(o); if (wav) fwrite(&o, 2, 1, wav); } sounds += n;
}
static const char *shots = "", *out = ".", *keys = ""; static u64 until; static u64 next_pic; static int pics;
static void look_keys(u64 ms) {
	struct Pad *p = &pad[0]; p->buttons = 0; memset(p->analog, 0, 8); p->lx = p->ly = p->rx = p->ry = 0;
	static const struct { const char *n; u8 b; s8 a; s16 x, y; } key[] = { { "up", 1, -1, 0, 0 }, { "down", 2, -1, 0, 0 }, { "left", 4, -1, 0, 0 }, { "right", 8, -1, 0, 0 }, { "start", 16, -1, 0, 0 }, { "back", 32, -1, 0, 0 }, { "a", 0, 0, 0, 0 }, { "b", 0, 1, 0, 0 }, { "x", 0, 2, 0, 0 }, { "y", 0, 3, 0, 0 }, { "black", 0, 4, 0, 0 }, { "white", 0, 5, 0, 0 }, { "l", 0, 6, 0, 0 }, { "r", 0, 7, 0, 0 }, { "sl", 0, -1, -32000, 0 }, { "sr", 0, -1, 32000, 0 }, { "su", 0, -1, 0, 32000 }, { "sd", 0, -1, 0, -32000 } };
	for (const char *k = keys; *k; ) { char *e; u64 from = strtol(k, &e, 10), to = from + 150; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e;
		while (*k && *k != ' ') { int m = strcspn(k, "+ "); if (ms >= from && ms < to) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { p->buttons |= key[j].b; if (key[j].a >= 0) p->analog[key[j].a] = 255; p->lx += key[j].x; p->ly += key[j].y; } k += m; if (*k == '+') k++; } while (*k == ' ') k++; }
}
void video_frame(void) {
	u32 a = nv_screen() ? nv_screen() : screen.address & 0x03FFFFFF; u64 ms = now_us() / 1000; static u64 idle; if (gpu_open()) { if (!idle) idle = ms; if (ms - idle > 100) { gpu_finish(); idle = 0; } } else idle = 0; gpu_tick();
	char all[600], want[24]; snprintf(all, sizeof all, ",%s,", shots); paint = 0; for (int k = 0; k < 140; k++) { snprintf(want, sizeof want, ",%llu,", (unsigned long long)ms + k); if (strstr(all, want)) paint = 1; }
	if (a && !gpu_drew(a)) { int b = screen.pitch >= 2560 ? 4 : 2; draw_memory(a, screen.pitch ? screen.pitch : 2560, b, screen.w ? screen.w : 640, screen.h ? screen.h : 480, 0); }
	for (int k = 0; k < 17; k++) { snprintf(want, sizeof want, ",%llu,", (unsigned long long)ms - k); if (ms >= (u64)k && strstr(all, want)) { char p[600]; snprintf(p, sizeof p, "%s/%05llu.ppm", out, (unsigned long long)ms - k); save(p); } }
	look_keys(ms); pics++;
}
static void frame(void) { u64 t = now_us(); if (t < next_pic) return; next_pic += 16667; if (next_pic < t) next_pic = t + 16667; hw_vblank(); video_frame(); }
void cpu_idle(void) { extern int host_stop; frame(); if (now_us() >= until) host_stop = 1; }
#ifdef FLAT
void cpu_forget(u32 a, u32 n) { x86_forget(a, n); }
void cpu_go(void) { frame(); if (now_us() >= until) { extern int host_stop; host_stop = 1; } extern u32 krnl_calls_all; u32 was = krnl_calls_all; x86_run(20000); x86_steps += (krnl_calls_all - was) * 100; }
int host_stop;
#else
int host_stop;
void cpu_forget(u32 a, u32 n) { jit_forget(a, n); }
/* A thread, and no signal: qemu-sh4 does not always bring back the state of the processor behind a signal, and the program went astray at random */
static void *ticks(void *u) { (void)u; for (;;) { usleep(5000); cpu.look = 1; } return NULL; }
void cpu_go(void) { frame(); if (now_us() >= until) host_stop = 1; cpu.look = host_stop; jit_go(); }
#endif
/* a single program gets a disc around it */
static void put32(u8 *p, u32 v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void wrap(const u8 *x, u32 n) { image_size = (40 * 2048ull + n + 4095) & ~2047ull; image = calloc(1, image_size); memcpy(image + 0x10000, "MICROSOFT*XBOX*MEDIA", 20); put32(image + 0x10014, 33); put32(image + 0x10018, 2048); memcpy(image + 0x107EC, "MICROSOFT*XBOX*MEDIA", 20); u8 *d = image + 33 * 2048; memset(d, 255, 2048); put32(d, 0); put32(d + 4, 40); put32(d + 8, n); d[12] = 0x20; d[13] = 11; memcpy(d + 14, "default.xbe", 11); memcpy(image + 40 * 2048, x, n); }
int main(int argc, char **argv) {
	setvbuf(stderr, NULL, _IOLBF, 4096); const char *name = NULL, *memory = NULL; double secs = 5;
	for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-t")) secs = atof(argv[++i]); else if (!strcmp(argv[i], "-s")) shots = argv[++i]; else if (!strcmp(argv[i], "-o")) out = argv[++i]; else if (!strcmp(argv[i], "-k")) keys = argv[++i]; else if (!strcmp(argv[i], "-v")) verbose = 1; else if (!strcmp(argv[i], "-vv")) verbose = 2; else if (!strcmp(argv[i], "-vvv")) verbose = 3; else if (!strcmp(argv[i], "-m")) mips = atoi(argv[++i]); else if (!strcmp(argv[i], "-M")) memory = argv[++i]; else if (!strcmp(argv[i], "-w")) wav = fopen(argv[++i], "wb"); else name = argv[i]; }
	FILE *f = name ? fopen(name, "rb") : NULL; if (!f) die("no program"); u8 m[4] = { 0 }; if (fread(m, 1, 4, f) != 4) die("empty"); fseeko(f, 0, SEEK_END); image_size = ftello(f); rewind(f);
	if (!memcmp(m, "XBEH", 4)) { u8 *x = malloc(image_size); u32 n = image_size; if (fread(x, 1, n, f) != n) die("cannot read"); wrap(x, n); } else image_file = f;
#ifdef FLAT
	mem = calloc(1, MASK + 1 + 65536);
#else
	if (mmap((void *)0, REACH, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (void *)0 || !jit_start(4 << 20)) die("no memory"); catch_faults();
	{ pthread_t t; pthread_create(&t, NULL, ticks, NULL); }
#endif
	if (xfs_init()) die("no disc of the Xbox"); pad[0].there = 1; krnl_set_time(0x01C9A7C5A3D6E000ull); until = secs * 1e6;
	struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0); int r = 0; snprintf(krnl_next, sizeof krnl_next, "\\Device\\CdRom0\\default.xbe");
	do { char p[520]; strcpy(p, krnl_next); if (krnl_start(p)) die("%s does not start", p); next_pic = now_us() + 16667; r = krnl_run(); } while (r == 1);
	clock_gettime(CLOCK_MONOTONIC, &t1); double s = t1.tv_sec - t0.tv_sec + (t1.tv_nsec - t0.tv_nsec) * 1e-9;
	say("%s: %s after %.2f s of the Xbox (%.1f s here), %.1f M instructions, %d pictures, %u draws, %u corners, %u triangles, %u textures, %u samples of sound (peak %d), eip %08x\n", krnl_title, r < 0 ? "stopped" : host_stop ? "still running" : "ended", now_us() / 1e6, s, x86_steps / 1e6, scenes, nv_stats.draws, nv_stats.verts, nv_stats.tris, nv_stats.textures, sounds, peak, cpu.eip);
#ifndef FLAT
	say("recompiler: %u blocks, %u bytes, %u flushes, %u faults, %u odd, %u looked up, %u by the interpreter\n", jit_stats.blocks, jit_stats.bytes, jit_stats.flushes, jit_stats.faults, jit_stats.odd, jit_stats.found, jit_stats.steps);
	for (int k = 0; k < 24; k++) { int b = 0; for (int i = 0; i < 512; i++) if (jit_stats.by_op[i] > jit_stats.by_op[b]) b = i; if (!jit_stats.by_op[b]) break; say("%s%02x: %u%s", b > 255 ? "0f " : "", b & 255, jit_stats.by_op[b], k % 8 == 7 ? "\n" : ", "); jit_stats.by_op[b] = 0; } say("\n");
#endif
	if (memory) { FILE *o = fopen(memory, "wb"); fwrite(GP(0), 1, RAM_SIZE, o); fclose(o); } return r < 0 ? 4 : 0;
}
