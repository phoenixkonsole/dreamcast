/* The GameCube on a PC, for tests: draws with the processor, writes pictures and the sound.
 *   host GAME.dol|DISC.iso [-n pictures] [-s 60,120] [-o folder] [-k "60:start 90-120:a"] [-w sound.raw] [-v]
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../sys/gc.h"
#include "../sys/gx.h"
#ifdef JIT
#include <signal.h>
#include <ucontext.h>
int jit_start(void), jit_in_code(u32 pc); extern u32 jit_fault_pc; extern u8 jit_fault_entry[]; extern struct JitStats { u32 blocks, bytes, flushes, faults, retags, steps, variants, natives; } jit_stats;
void jit_flush_icache(void *a, u32 n) { __builtin___clear_cache(a, (char *)a + n); }
void *jit_code_space(u32 n) { return mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
void *jit_more_space(u32 *n) { return jit_code_space(*n = 1024 << 10); }
void jit_more_back(void *p, u32 n) { munmap(p, n); }
static void segv(int s, siginfo_t *i, void *u) { u32 *c = (u32 *)u + 24, pc = *c; /* where qemu has it, which is not where the header says */  if (!jit_in_code(pc)) { printf("crash at %08x, address %p, cpu.pc %08x\n", pc, i->si_addr, cpu.pc); printf("pr %08x r0-15:", c[1]); for (int k = 0; k < 16; k++) printf(" %08x", c[k - 16]); printf("\n"); _exit(1); } jit_fault_pc = pc; *c = (u32)jit_fault_entry; (void)s; }
#endif
static int verbose; static FILE *sound; static u64 peak;
const u8 *font_glyph(int c) {                       /* FONT: a file with 36 bytes for each character from 32 to 255 */
	static u8 f[224][36]; static int got = -1; if (got < 0) { FILE *i = getenv("FONT") ? fopen(getenv("FONT"), "rb") : 0; got = i && fread(f, sizeof f, 1, i) == 1; if (i) fclose(i); } return got && c >= 32 && c < 256 ? f[c - 32] : 0;
}
void gc_text(const char *t, int n) { fwrite(t, 1, n, stdout); fflush(stdout); }
int voice_start(u32 a, u32 n, int k, int l, u32 h, int x, int y) { (void)a; (void)n; (void)k; (void)l; (void)h; (void)x; (void)y; return -1; } void voice_change(int v, u32 h, int l, int r) { (void)v; (void)h; (void)l; (void)r; } void voice_stop(int v) { (void)v; } void voice_on(int v) { (void)v; }
int ram_there(u32 a) { (void)a; return 1; }
void audio_out(u32 m, u32 bytes, u32 rate) { for (u32 i = 0; i < bytes; i += 4) { u32 v = RAM32(m + i); s16 l = v, r = v >> 16; peak += abs(l) + abs(r); if (sound) fwrite(&l, 2, 1, sound), fwrite(&r, 2, 1, sound); } (void)rate; }
/* ---- pictures */
static struct { int w, h, f, used; u16 *p; u32 *c; int uw, uh; } tex[2048];
typedef struct { int list; Look l; int first, n; } Part; static Part part[200000]; static int parts; static Corner pool[2000000]; static int corners, counts[LISTS], threshold = 128; static Look current;
static float depth[480][640]; static u32 screen[480][640]; static int fresh; static u32 drawn, of_mem;
void draw_look(const Look *l) { current = *l; }
int draw_count(int l) { return counts[l]; }
void draw_threshold(int a) { threshold = a; }
static int stale; void draw_drop(void);
static void renew(void) { if (stale) { stale = 0; draw_drop(); } }        /* the last picture stays until something new is drawn */
Corner *draw_room(int n) { renew(); if (corners + n > 1999000) corners = 0, parts = 0; return pool + corners; }
int draw_full(void) { return 0; }
void draw_done(int n) { if (parts < 199999) part[parts++] = (Part){ current.list, current, corners, n }; counts[current.list] += n; corners += n; }
static int newtex(int i, int w, int h) { if (i < 0) { for (i = 0; i < 2048 && tex[i].used; i++) {} if (i == 2048) return -1; } else free(tex[i].c); tex[i].used = 1; tex[i].w = w; tex[i].h = h; tex[i].c = malloc(w * h * 4); return i; }
int draw_texture(int o, int w, int h, int f) { int i = newtex(o, w, h); if (i >= 0) tex[i].f = f; return i; }
void draw_rows(int i, int y, int n, const u16 *s) {
	const int f = tex[i].f, w = tex[i].w; u32 *to = tex[i].c + y * w; if (y + n > tex[i].h) abort();
	for (int k = 0; k < w * n; k++) { u32 v = s[k], a, r, g, b; if (f == T_565) a = 255, r = (v >> 11) * 255 / 31, g = (v >> 5 & 63) * 255 / 63, b = (v & 31) * 255 / 31; else if (f == T_1555) a = v >> 15 ? 255 : 0, r = (v >> 10 & 31) * 255 / 31, g = (v >> 5 & 31) * 255 / 31, b = (v & 31) * 255 / 31; else a = (v >> 12) * 17, r = (v >> 8 & 15) * 17, g = (v >> 4 & 15) * 17, b = (v & 15) * 17; to[k] = a << 24 | r << 16 | g << 8 | b; }
}
void draw_free(int i) { if (i >= 0 && tex[i].used) { tex[i].used = 0; free(tex[i].c); tex[i].c = NULL; } }
static u32 fetch(const Look *l, float u, float v) {
	typeof(tex[0]) *t = &tex[l->tex]; if (!t->c) return 0xFFFF00FF; u *= t->w; v *= t->h; int x = (int)floorf(u), y = (int)floorf(v);
#define WRAP(x, n, c, f) (c ? (x < 0 ? 0 : x >= n ? n - 1 : x) : f && (x & n) ? n - 1 - (x & (n - 1)) : x & (n - 1))
	x = WRAP(x, t->w, l->clamp_u, l->flip_u); y = WRAP(y, t->h, l->clamp_v, l->flip_v); return t->c[y * t->w + x];
}
static float factor(int f, int c, const float *s, const float *d, int is_src) { const float *o = is_src ? d : s; switch (f) { case 0: return 0; case 1: return 1; case 2: return o[c]; case 3: return 1 - o[c]; case 4: return s[3]; case 5: return 1 - s[3]; case 6: return d[3]; default: return 1 - d[3]; } }
static void triangle(const Look *l, const Corner *a, const Corner *b, const Corner *c, int turn) {
	float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x); if (!(fabsf(area) > 1e-6f)) return; float side = turn ? -area : area; if ((l->cull == 2 && side < 0) || (l->cull == 3 && side > 0)) return;
	float x0 = fminf(a->x, fminf(b->x, c->x)), x1 = fmaxf(a->x, fmaxf(b->x, c->x)), y0 = fminf(a->y, fminf(b->y, c->y)), y1 = fmaxf(a->y, fmaxf(b->y, c->y)); int X0 = x0 < 0 ? 0 : (int)x0, X1 = x1 > 639 ? 639 : (int)x1, Y0 = y0 < 0 ? 0 : (int)y0, Y1 = y1 > 479 ? 479 : (int)y1;
	if (l->tile[2]) { if (X0 < l->tile[0] * 32) X0 = l->tile[0] * 32; if (Y0 < l->tile[1] * 32) Y0 = l->tile[1] * 32; if (X1 >= l->tile[2] * 32) X1 = l->tile[2] * 32 - 1; if (Y1 >= l->tile[3] * 32) Y1 = l->tile[3] * 32 - 1; }
	for (int y = Y0; y <= Y1; y++) for (int x = X0; x <= X1; x++) {
		float px = x + .5f, py = y + .5f, wb = ((px - a->x) * (c->y - a->y) - (py - a->y) * (c->x - a->x)) / area, wc = ((b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x)) / area, wa = 1 - wb - wc; if (wa < 0 || wb < 0 || wc < 0) continue;
		float z = wa * a->z + wb * b->z + wc * c->z, o = depth[y][x]; static const float e = 1e-7f; int ok; switch (l->depth) { case 0: ok = 0; break; case 1: ok = z < o; break; case 2: ok = fabsf(z - o) <= e; break; case 3: ok = z <= o; break; case 4: ok = z > o; break; case 5: ok = z != o; break; case 6: ok = z >= o - e; break; default: ok = 1; } if (!ok) continue;
		float s[4], off[3]; for (int i = 0; i < 4; i++) { int k = (16 - i * 8) & 31; float q[3] = { a->argb >> k & 255, b->argb >> k & 255, c->argb >> k & 255 }; s[i] = (wa * q[0] + wb * q[1] + wc * q[2]) / 255; if (i < 3) { float r[3] = { a->oargb >> k & 255, b->oargb >> k & 255, c->oargb >> k & 255 }; off[i] = (wa * r[0] + wb * r[1] + wc * r[2]) / 255; } }
		if (l->tex >= 0) {
			float u = (wa * a->u * a->z + wb * b->u * b->z + wc * c->u * c->z) / z, v = (wa * a->v * a->z + wb * b->v * b->z + wc * c->v * c->z) / z; u32 t = fetch(l, u, v); float q[4] = { (t >> 16 & 255) / 255.f, (t >> 8 & 255) / 255.f, (t & 255) / 255.f, (t >> 24) / 255.f }; if (!l->texalpha) q[3] = 1;
			if (l->shade == S_DECAL) for (int i = 0; i < 3; i++) s[i] = q[i] * q[3] + s[i] * (1 - q[3]); else { for (int i = 0; i < 3; i++) s[i] *= q[i]; s[3] = l->shade == S_BOTH ? s[3] * q[3] : l->texalpha ? q[3] : s[3]; }
			if (l->offset) for (int i = 0; i < 3; i++) s[i] += off[i];
		}
		if (l->list == L_CUT && s[3] * 255 < threshold) continue;
		u32 w = screen[y][x]; float d[4] = { (w >> 16 & 255) / 255.f, (w >> 8 & 255) / 255.f, (w & 255) / 255.f, (w >> 24) / 255.f }; u32 r = 0;
		for (int i = 0; i < 4; i++) { if (s[i] > 1) s[i] = 1; } for (int i = 0; i < 4; i++) { float v = l->list == L_BLEND ? s[i] * factor(l->src, i, s, d, 1) + d[i] * factor(l->dst, i, s, d, 0) : s[i]; r |= (u32)(v < 0 ? 0 : v > 1 ? 255 : v * 255 + .5f) << ((16 - i * 8) & 31); }
		screen[y][x] = r; if (l->write) depth[y][x] = z;
	}
}
static void render(void) {
	memset(depth, 0, sizeof depth); memset(screen, 0, sizeof screen); static const int order[3] = { L_OPAQUE, L_CUT, L_BLEND };
	for (int q = 0; q < 3; q++) for (int i = 0; i < parts; i++) if (part[i].list == order[q]) { const Corner *c = pool + part[i].first; int s = 0; for (int k = 0; k < part[i].n; k++) { if (k - s >= 2) triangle(&part[i].l, c + k - 2, c + k - 1, c + k, (k - s) & 1); if (c[k].flags == END) s = k + 1; } }
}
void draw_drop(void) { stale = 0; parts = corners = 0; memset(counts, 0, sizeof counts); }
static int want;
void draw_show(int s) { drawn++; fresh = want; if (want) render(); if (s == 1) stale = 1; }
int draw_shot(int o, int w, int h, float sx, float sy) { int W = 8, H = 8; while (W < w) W *= 2; while (H < h) H *= 2; renew(); render(); int i = newtex(o, W, H); tex[i].uw = W; tex[i].uh = H; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int X = x / sx, Y = y / sy; tex[i].c[y * W + x] = X < 640 && Y < 480 ? screen[Y][X] : 0; } return i; }
void draw_shot_size(int t, int *w, int *h) { *w = tex[t].uw; *h = tex[t].uh; }
void draw_memory(const u32 *m, int w, int h, int stride) {
	for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) { int X = x * w / 640, Y = y * h / 480; u32 v = m[Y * stride / 4 + X / 2]; int L = (X & 1 ? v >> 8 : v >> 24) & 255, cb = (int)(v >> 16 & 255) - 128, cr = (int)(v & 255) - 128; float l = (L - 16) * 1.164f; int r = l + 1.596f * cr, g = l - .813f * cr - .391f * cb, b = l + 2.018f * cb;
#define CL(v) (v < 0 ? 0 : v > 255 ? 255 : v)
		screen[y][x] = CL(r) << 16 | CL(g) << 8 | CL(b); }
}
/* ---- */
static FILE *sdf; static int from_sd(u32 b, u8 *to) { return fseek(sdf, b * 512l, SEEK_SET) || fread(to, 512, 1, sdf) != 1; }
static struct { u32 block; u8 b[512]; } over[256]; static int overs; static int sd_get(u32 b, u8 *to) { for (int i = 0; i < overs; i++) if (over[i].block == b) { memcpy(to, over[i].b, 512); return 0; } return from_sd(b, to); }
static int sd_put(u32 b, const u8 *f) { int i = 0; while (i < overs && over[i].block != b) i++; if (i == 256) return 1; over[i].block = b; memcpy(over[i].b, f, 512); if (i == overs) overs++; return 0; }
static FILE *disc; static int from_disc(u32 at, void *to, u32 n) { if (fseek(disc, at, SEEK_SET)) return -1; u32 k = fread(to, 1, n, disc); memset((u8 *)to + k, 0, n - k); return 0; }
static void keys(const char *k, int f) {
	static const struct { const char *n; int b; } name[] = { { "a", PAD_A }, { "b", PAD_B }, { "x", PAD_X }, { "y", PAD_Y }, { "z", PAD_Z }, { "l", PAD_L }, { "r", PAD_R }, { "start", PAD_START }, { "up", PAD_UP }, { "down", PAD_DOWN }, { "left", PAD_LEFT }, { "right", PAD_RIGHT } };
	pad[0].buttons = 0; pad[0].x = pad[0].y = 0; while (k && *k) { int a, b, n; char w[16]; if (sscanf(k, "%d-%d:%15[a-z]%n", &a, &b, w, &n) != 3) { if (sscanf(k, "%d:%15[a-z]%n", &a, w, &n) != 2) break; b = a + 5; } k += n; while (*k == ' ') k++; if (f >= a && f <= b) { for (int i = 0; i < 12; i++) if (!strcmp(w, name[i].n)) pad[0].buttons |= name[i].b; if (!strcmp(w, "sup")) pad[0].y = 90; if (!strcmp(w, "sdown")) pad[0].y = -90; if (!strcmp(w, "sleft")) pad[0].x = -90; if (!strcmp(w, "sright")) pad[0].x = 90; } }
}
int main(int n, char **v) {
	const char *shots = "", *out = ".", *k = NULL, *name = NULL; int most = 300; setvbuf(stdout, NULL, _IOLBF, 0);
	for (int i = 1; i < n; i++) if (!strcmp(v[i], "-n")) most = atoi(v[++i]); else if (!strcmp(v[i], "-s")) shots = v[++i]; else if (!strcmp(v[i], "-o")) out = v[++i]; else if (!strcmp(v[i], "-k")) k = v[++i]; else if (!strcmp(v[i], "-w")) sound = fopen(v[++i], "wb"); else if (!strcmp(v[i], "-c")) cpu_cost = atoi(v[++i]); else if (!strcmp(v[i], "-d")) { sdf = fopen(v[++i], "rb"); if (!sdf) return 1; fseek(sdf, 0, SEEK_END); sd_blocks = ftell(sdf) / 512; sd_read = sd_get; sd_write = sd_put; } else if (!strcmp(v[i], "-v")) verbose = 1; else name = v[i];
	if (!name) return 1;
#ifdef JIT
	int fd = memfd_create("ram", 0); if (fd < 0 || ftruncate(fd, RAM_SIZE)) return 1; ram = mmap((void *)0x10000000, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0); if (mmap((void *)0x50000000, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0) == MAP_FAILED) { perror("mmap"); return 1; } struct sigaction sa = { .sa_sigaction = segv, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL); if (jit_start()) { puts("no jit"); return 1; }
#else
	ram = calloc(RAM_SIZE + 64, 1);
#endif
	FILE *f = fopen(name, "rb"); if (!f) { perror(name); return 1; } u8 h[32]; if (fread(h, 1, 32, f) != 32) return 1; fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f); int r;
	if (h[28] == 0xC2 && h[29] == 0x33) { disc = f; disc_read = from_disc; disc_size = size; r = gc_boot_disc(); } else { disc = f; r = size < 256 ? -1 : gc_load(from_disc); }
	if (r) { puts("not a program"); return 1; }
	u32 was = 0, last_pic = 0;
	for (int i = 1; i <= most; i++) {
		char t[16]; snprintf(t, sizeof t, ",%d,", i); char all[512]; snprintf(all, sizeof all, ",%s,", shots); int shot = strstr(all, t) != NULL; static int next_shot; if (!next_shot || next_shot < i) { next_shot = 0; for (const char *p = shots; *p; p++) { int x = atoi(p); if (x >= i && (!next_shot || x < next_shot)) next_shot = x; while (*p && *p != ',') p++; if (!*p) break; } }
		want = next_shot && next_shot - i < 12; keys(k, i); gc_run_frame();
		if (verbose && i % 60 == 0) { printf("%d: pc %08x msr %x, pictures %u, tris %u, batches %u, textures %u, fifo %u, sound %llu, xfb %x %dx%d\n", i, cpu.pc, cpu.msr, gx_picture - last_pic, stats.tris, stats.batches, stats.textures, stats.fifo, (unsigned long long)peak, vi.xfb, vi.width, vi.lines); memset(&stats, 0, sizeof stats); last_pic = gx_picture; peak = 0; }
		if (shot) {
			int gx = 0; for (int q = 0; q < 4; q++) if (gx_picture && gx_xfb[q] && PHYS(gx_xfb[q]) <= PHYS(vi.xfb) && PHYS(vi.xfb) - PHYS(gx_xfb[q]) < 2048) gx = 1;
			if (!gx && vi.xfb && vi.width && vi.lines && PHYS(vi.xfb) + vi.stride * vi.lines <= RAM_SIZE) draw_memory(&RAM32(PHYS(vi.xfb) & ~3u), vi.width, vi.lines, vi.stride);
			if (gx && !fresh) render();
			char p[600]; snprintf(p, sizeof p, "%s/%05d.ppm", out, i); FILE *o = fopen(p, "wb"); fprintf(o, "P6 640 480 255\n"); for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) { u32 c = screen[y][x]; fputc(c >> 16, o); fputc(c >> 8, o); fputc(c, o); } fclose(o);
		}
		(void)was;
	}
#ifdef JIT
	printf("jit: %u blocks, %u flushes, %u faults, %u changes of kind, %u variants, %u steps\n", jit_stats.blocks, jit_stats.flushes, jit_stats.faults, jit_stats.retags, jit_stats.variants, jit_stats.steps);
#endif
	if (getenv("DUMP")) { printf("msr %08x srr0 %08x srr1 %08x lr %08x cause %x mask %x wait %x dec_set %x now %llx dec %llx\n", cpu.msr, cpu.srr0, cpu.srr1, cpu.lr, pi.cause, pi.mask, cpu.wait, cpu.dec_set, now, cpu.dec_at); for (int i = 0; i < 32; i++) printf("%08x%c", cpu.r[i], i % 8 == 7 ? 10 : 32); } printf("end: pc %08x, pictures %u\n", cpu.pc, gx_picture); return 0;
}
