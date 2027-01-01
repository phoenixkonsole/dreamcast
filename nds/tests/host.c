/* The emulator on a PC: the reference for the recompiler, with a painter that does what the PowerVR does.
 *
 *   host GAME.nds [-n pictures] [-s n,n,..: save these pictures] [-o folder] [-k "60:start 90-95:a+up 120:t128/96"] [-w sound.wav] [-d card.img] [-c: checksums]
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include "../sys/draw.h"

/* ---- the painter */
#define W 640
#define H 480
static u32 screen[W * H], *target = screen; static float depth[W * H]; static u16 pal[1024]; static u32 fogc; struct Place place[2] = { { 160, 0, 1.25f, 1 }, { 160, 240, 1.25f, 1 } }; int smooth_all;
static struct { int w, h, used, f; u32 *p; } texs[2048];
typedef struct { Look l; int first, n; } Run;
static struct { Corner *c; int n, room; Run *r; int runs, rroom; } list[LISTS]; static int now_list, paint = 1; int scenes;
void draw_look(const Look *l) {
	now_list = l->list; __typeof__(&list[0]) q = &list[now_list]; if (q->runs && !memcmp(&q->r[q->runs - 1].l, l, sizeof *l)) return;
	if (q->runs == q->rroom) q->r = realloc(q->r, (q->rroom = q->rroom * 2 + 64) * sizeof(Run)); q->r[q->runs].l = *l; q->r[q->runs].first = q->n; q->r[q->runs++].n = 0;
}
Corner *draw_room(int n) { __typeof__(&list[0]) q = &list[now_list]; if (q->n + n > q->room) q->c = realloc(q->c, (q->room = q->room * 2 + 1024) * sizeof(Corner)); return q->c + q->n; }
void draw_done(int n) { __typeof__(&list[0]) q = &list[now_list]; q->n += n; q->r[q->runs - 1].n += n; }
static u32 wide(u32 v, int f) { return f == T_1555 ? (v >> 15) * 0xFF000000u | (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31 : (v >> 12) * 17u << 24 | (v >> 8 & 15) * 17 << 16 | (v >> 4 & 15) * 17 << 8 | (v & 15) * 17; }
int tex_new(int w, int h, int f) { int i; for (i = 0; i < 2048 && texs[i].used; i++) ; if (i == 2048) return -1; free(texs[i].p); texs[i].p = calloc(w * h, 4); texs[i].w = w; texs[i].h = h; texs[i].used = 1; texs[i].f = f; return i; }
void tex_free(int t) { if (t >= 0) texs[t].used = 0; }
void tex_tile8(int t, int tx, int ty, const u8 *p) { for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) texs[t].p[(ty * 8 + y) * texs[t].w + tx * 8 + x] = p[TW(x, y)]; }
void tex_tile16(int t, int tx, int ty, const u16 *p) { for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) texs[t].p[(ty * 8 + y) * texs[t].w + tx * 8 + x] = wide(p[TW(x, y)], texs[t].f); }
void tex_done(void) { }
void draw_palette(int from, int n, const u16 *p) { memcpy(pal + from, p, n * 2); }
void draw_fog(const u8 *d, u32 c, float a, float b) { (void)d; (void)a; (void)b; fogc = c; }
static int late, skips; int draw_late(void) { return skips ? skips > 1 : late && rand() & 1; }      /* LATE4=1: three of four pictures are left out, as on a slow machine */
static u32 texel(const Look *l, int x, int y) {
	int w = texs[l->tex].w, h = texs[l->tex].h;
	if (l->clamp_u) x = x < 0 ? 0 : x >= w ? w - 1 : x; else { int k = x & (2 * w - 1); x = l->flip_u && k >= w ? 2 * w - 1 - k : k & (w - 1); }
	if (l->clamp_v) y = y < 0 ? 0 : y >= h ? h - 1 : y; else { int k = y & (2 * h - 1); y = l->flip_v && k >= h ? 2 * h - 1 - k : k & (h - 1); }
	u32 v = texs[l->tex].p[y * w + x]; return texs[l->tex].f == T_PAL8 ? wide(pal[l->bank * 256 + v], T_1555) : v;
}
static int tw_ = W, th_ = H;
static void tri(const Look *l, const Corner *a, const Corner *b, const Corner *c) {
	double area = (b->x - a->x) * (double)(c->y - a->y) - (c->x - a->x) * (double)(b->y - a->y); if (!(fabs(area) > 1e-9)) return;
	double x0 = fmin(a->x, fmin(b->x, c->x)), x1 = fmax(a->x, fmax(b->x, c->x)), y0 = fmin(a->y, fmin(b->y, c->y)), y1 = fmax(a->y, fmax(b->y, c->y));
	int ix0 = x0 < 0 ? 0 : x0, ix1 = x1 > tw_ ? tw_ : ceil(x1), iy0 = y0 < 0 ? 0 : y0, iy1 = y1 > th_ ? th_ : ceil(y1);
	for (int y = iy0; y < iy1; y++) for (int x = ix0; x < ix1; x++) {
		double px = x + .5, py = y + .5, w0 = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / area, w1 = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / area, w2 = 1 - w0 - w1; if (w0 < 0 || w1 < 0 || w2 < 0) continue;
		float z = w0 * a->z + w1 * b->z + w2 * c->z; float *d = &depth[y * W + x]; if (l->depth == F_NEARER ? z <= *d : l->depth == F_NEAR_OR_SAME ? z < *d * .9999999f : l->depth == F_BEHIND ? z >= *d : 0) continue;
		double iz = 1 / z; float col[4], off[4], t[4];
		for (int i = 0; i < 4; i++) { int s = 24 - i * 8; col[i] = (w0 * (a->argb >> s & 255) * a->z + w1 * (b->argb >> s & 255) * b->z + w2 * (c->argb >> s & 255) * c->z) * iz; off[i] = (w0 * (a->oargb >> s & 255) * a->z + w1 * (b->oargb >> s & 255) * b->z + w2 * (c->oargb >> s & 255) * c->z) * iz; }
		if (l->tex >= 0) {
			double u = (w0 * a->u * a->z + w1 * b->u * b->z + w2 * c->u * c->z) * iz * texs[l->tex].w, v = (w0 * a->v * a->z + w1 * b->v * b->z + w2 * c->v * c->z) * iz * texs[l->tex].h;
			if (l->smooth) { u -= .5; v -= .5; int xx = floor(u), yy = floor(v); float fu = u - xx, fv = v - yy; u32 q[4] = { texel(l, xx, yy), texel(l, xx + 1, yy), texel(l, xx, yy + 1), texel(l, xx + 1, yy + 1) }; for (int i = 0; i < 4; i++) { int s = 24 - i * 8; t[i] = ((q[0] >> s & 255) * (1 - fu) + (q[1] >> s & 255) * fu) * (1 - fv) + ((q[2] >> s & 255) * (1 - fu) + (q[3] >> s & 255) * fu) * fv; } }
			else { u32 q = texel(l, floor(u + 1e-6), floor(v + 1e-6)); for (int i = 0; i < 4; i++) t[i] = q >> (24 - i * 8) & 255; }
			if (!l->texalpha) t[0] = 255;
			if (l->decal) for (int i = 1; i < 4; i++) col[i] = (t[i] * t[0] + col[i] * (255 - t[0])) / 255; else for (int i = 0; i < 4; i++) col[i] = col[i] * t[i] / 255; }
		if (l->offset) for (int i = 1; i < 4; i++) { col[i] += off[i]; if (col[i] > 255) col[i] = 255; } if (l->fog) for (int i = 1; i < 4; i++) col[i] += ((fogc >> (24 - i * 8) & 255) - col[i]) * off[0] / 255;
		if (l->list == L_CUT && col[0] < 128) continue; u32 *o = &target[y * W + x], r = 0xFF000000; float sa = col[0] / 255;
		for (int i = 1; i < 4; i++) { float dst = *o >> (24 - i * 8) & 255, f = l->src == B_ONE ? 1 : l->src == B_ALPHA ? sa : 0, g = l->dst == B_ONE ? 1 : l->dst == B_ALPHA ? sa : l->dst == B_ZERO ? 0 : 1 - sa, v = col[i] * f + dst * g; r |= (u32)(v > 255 ? 255 : v) << (24 - i * 8); }
		*o = r; if (l->write) *d = z; }
}
static void render(void) { for (int i = 0; i < W * H; i++) target[i] = 0, depth[i] = 0; for (int q = 0; q < LISTS; q++) for (int r = 0; r < list[q].runs; r++) { Run *u = &list[q].r[r]; const Corner *c = list[q].c + u->first; int from = 0; for (int i = 0; i < u->n; i++) { if (i - from >= 2) tri(&u->l, &c[i - 2], &c[i - 1], &c[i]); if (c[i].flags == END) from = i + 1; } } }
static void forget(void) { for (int q = 0; q < LISTS; q++) list[q].n = list[q].runs = 0; }
static u32 corners; void draw_show(int yes) { if (yes) { scenes++; for (int q = 0; q < LISTS; q++) corners += list[q].n; if (paint) render(); } forget(); }
int tex_target(int old) { return old >= 0 ? old : tex_new(256, 256, T_1555); }
int draw_capture(int t) { static int into; static u32 other[W * H]; if (t >= 0) { into = t; return 0; } target = other; tw_ = 256; th_ = 192; render(); target = screen; tw_ = W; th_ = H; for (int y = 0; y < 192; y++) memcpy(texs[into].p + y * 256, other + y * W, 1024); forget(); return 0; }
static void save(const char *name) { FILE *f = fopen(name, "wb"); if (!f) return; fprintf(f, "P6 320 480 255\n"); for (int y = 0; y < H; y++) for (int x = 160; x < 480; x++) { u32 v = screen[y * W + x]; u8 c[3] = { v >> 16, v >> 8, v }; fwrite(c, 3, 1, f); } fclose(f); }

/* ---- the rest of the platform */
static FILE *wav, *rom, *card; static u32 sound_sum; static int peak, talk = 1; u32 rom_size;
void sound_out(const s16 *p, int n) { for (int i = 0; i < n * 2; i++) { if (abs(p[i]) > peak) peak = abs(p[i]); sound_sum = (sound_sum ^ (u16)p[i]) * 0x01000193u; } if (wav) fwrite(p, 4, n, wav); }
void fatal(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); exit(3); }
void say(const char *f, ...) { if (!talk) return; va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); }
int rom_read(u32 at, void *to, u32 n) { memset(to, 0xFF, n); if (at < rom_size) { fseek(rom, at, SEEK_SET); if (!fread(to, 1, n, rom)) return -1; } return 0; }
int disk_read(u32 s, void *to, int n) { if (!card) return -1; fseek(card, s * 512L, SEEK_SET); return fread(to, 512, n, card) != (size_t)n; }
int disk_write(u32 s, const void *p, int n) { (void)s; (void)p; (void)n; return -1; }
void clock_get(int t[7]) { static const int d[7] = { 26, 1, 2, 5, 10, 20, 30 }; memcpy(t, d, sizeof d); }
#ifndef JIT
void mem_init(void) { if (main_ram) return; main_ram = calloc(1, MAIN_SIZE); itcm = calloc(1, 0x8000); dtcm = calloc(1, 0x4000); wram = calloc(1, 0x8000); wram7 = calloc(1, 0x10000); }
void map_changed(void) { } void icache_void(void) { } void code_written(Cpu *c, u32 a, u32 n) { (void)c; (void)a; (void)n; }
static int trace_from = -1, trace_n; static u32 watch_pc;
void cpu_run(Cpu *c) {
	while (c->left > 0) { if (c->ie & c->iff && c->ime && !c->irq_off) cpu_irq(c); if (c->halted) return;
		if (trace_from >= 0 && (int)frame_no >= trace_from && trace_n > 0) { trace_n--; printf("%c %08x %c %08x |", c->nine ? '9' : '7', c->r[15], c->thumb ? 't' : 'a', c->thumb ? rd16(c, c->r[15]) : rd32(c, c->r[15])); for (int i = 0; i < 15; i++) printf(" %x", c->r[i]); printf("\n"); }
		if (watch_pc && c->r[15] == watch_pc) printf("at %08x in %u: %x %x %x %x lr %x\n", watch_pc, frame_no, c->r[0], c->r[1], c->r[2], c->r[3], c->r[14]);
		arm_step(c); }
}
#else
#include "jitmem.h"
#endif
static void keys(const char *k) {
	memset(&pad, 0, sizeof pad); static const struct { const char *n; int b; } key[] = { { "a", 0 }, { "b", 1 }, { "select", 2 }, { "start", 3 }, { "right", 4 }, { "left", 5 }, { "up", 6 }, { "down", 7 }, { "r", 8 }, { "l", 9 }, { "x", 10 }, { "y", 11 } };
	while (*k) { char *e; int from = strtol(k, &e, 10), to = from + 6, x, y, m; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e; int in = (int)frame_no >= from && (int)frame_no < to;
		while (*k && *k != ' ') { m = strcspn(k, "+ "); if (in && sscanf(k, "t%d/%d", &x, &y) == 2) { pad.touch = 1; pad.x = x; pad.y = y; } else if (in) for (unsigned j = 0; j < 12; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) pad.keys |= 1u << key[j].b; k += m; if (*k == '+') k++; } while (*k == ' ') k++; }
}
#ifndef NO_MAIN
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IOLBF, 0); const char *name = NULL, *shots = "", *out = ".", *k = ""; int n = 300, sums = 0;
	for (int i = 1; i < argc; i++) { char *a = argv[i]; if (!strcmp(a, "-n")) n = atoi(argv[++i]); else if (!strcmp(a, "-s")) shots = argv[++i]; else if (!strcmp(a, "-o")) out = argv[++i]; else if (!strcmp(a, "-k")) k = argv[++i]; else if (!strcmp(a, "-w")) wav = fopen(argv[++i], "wb"); else if (!strcmp(a, "-d")) { card = fopen(argv[++i], "rb"); disk_there = card != NULL; } else if (!strcmp(a, "-c")) sums = 1; else if (!strcmp(a, "-q")) talk = 0; else if (!strcmp(a, "-l")) late = 1; else if (!strcmp(a, "-f")) smooth_all = 1;
#ifndef JIT
		else if (!strcmp(a, "-t")) { trace_from = atoi(argv[++i]); trace_n = atoi(argv[++i]); } else if (!strcmp(a, "-b")) watch_pc = strtoul(argv[++i], NULL, 16);
#endif
		else name = a; }
	rom = name ? fopen(name, "rb") : NULL; if (!rom) fatal("no game"); fseek(rom, 0, SEEK_END); rom_size = ftell(rom); if (wav) { u32 h[11] = { 0x46464952, 0x7FFFFFFF, 0x45564157, 0x20746D66, 16, 1 | 2 << 16, 32768, 131072, 4 | 16 << 16, 0x61746164, 0x7FFFFFFF }; fwrite(h, 4, 11, wav); }
	if (nds_load()) fatal("this is no game for the DS"); paint = 0; char want[16];
	for (int i = 1; i <= n; i++) { extern int gx_ahead; if (getenv("LATE4")) { extern int gpu_captures(void); const int c = gpu_captures(), of = c ? 5 : 4; skips = 1 + i % of; int gpu_captured(void); gx_ahead = gpu_captured() ? 0 : 4 - i % 4; } keys(k); const char *s = shots; int hit = 0; sprintf(want, "%d", i); while (*s) { int m = strcspn(s, ","); if ((int)strlen(want) == m && !memcmp(s, want, m)) hit = 1; s += m; if (*s) s++; } paint = hit || (sums && i % 30 == 0); nds_frame();
		if (hit) { char f[300]; sprintf(f, "%s/%05d.ppm", out, i); save(f); } if (sums && i % 30 == 0) { u32 h = 0; for (int q = 0; q < W * H; q++) h = h * 31 + screen[q]; printf("%d %08x %08x\n", i, h, sound_sum); } }
	printf("%d pictures, pc9 %08x%s pc7 %08x%s, ops %u + %u, scenes %d, corners %u, 3D polygons %u, commands %u, tiles %u, textures %u, io %u, swi %u, naps %u steps %u, sound peak %d\n", n, arm9.r[15], arm9.halted ? "h" : "", arm7.r[15], arm7.halted ? "h" : "", arm9.ops, arm7.ops, scenes, corners, stats.polys, stats.gxcmds, stats.tiles, stats.texs, stats.io, stats.swis, stats.naps, stats.steps, peak);
#ifdef JIT
	printf("jit: %u blocks, %u bytes, %u flushes, %u faults, %u in C, %u looked at again, %u void, %u killed\n", jit_stats.blocks, jit_stats.bytes, jit_stats.flushes, jit_stats.faults, jit_stats.interp, jit_stats.again, jit_stats.voids, jit_stats.kills);
#endif
	return 0;
}
#endif
