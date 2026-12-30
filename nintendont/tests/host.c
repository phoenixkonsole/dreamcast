/* The emulator on a PC: the reference for the recompiler, with a painter that does what the PowerVR does.
 *
 *   host GAME.z64 [-n pictures] [-s n,n,..: save these pictures] [-o folder] [-k "60:start 90:a+up"] [-c: checksums]
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#ifndef PLAIN
#include <sys/mman.h>
#endif
#include "../sys/draw.h"
#include "../sys/rsp.h"
int jit_start(void);
#ifndef PLAIN
/* what the Dreamcast has the MMU for */
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
extern u32 jit_fault_pc; int jit_is_code(u32 pc); extern u8 jit_fault_entry[];
extern struct { u32 blocks, bytes, flushes, faults, wide, interp, again; } jit_stats;
void jit_flush_icache(void *at, u32 n) { __builtin___clear_cache((char *)at, (char *)at + n); }
void *jit_code_space(u32 n) { void *p = mmap(NULL, n, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
/* qemu forgets the T bit when a signal comes, but it is still there at the start of the handler */
u32 jit_fault_t; void segv_first(int, siginfo_t *, void *);
asm(".text; .align 2; segv_first: movt r1; mov.l 1f,r2; mov.l r1,@r2; mov.l 2f,r2; jmp @r2; nop; .align 2; 1: .long jit_fault_t; 2: .long segv");
__attribute__((used)) void segv(int s, siginfo_t *i, void *c) {
	u32 *pc = (u32 *)c + 24;                       /* where qemu has it, which is not where the header says */
	if (!jit_is_code(*pc)) { fprintf(stderr, "crash at %08x, address %p, n64 %08x\n", *pc, i->si_addr, cpu.pc); _exit(4); }
	jit_fault_pc = *pc; *pc = (u32)jit_fault_entry;
}
static int ram_file;
static void map_more(u32 a, u32 to) {
	void *w = (void *)(a + 0x90000000); if (to == ~0u) munmap(w, 1 << 20); else if (mmap(w, 1 << 20, 3, MAP_SHARED | MAP_FIXED, ram_file, to) != w) fprintf(stderr, "no place for %08x\n", a);
}
int jit_map(void) {
	int f = ram_file = memfd_create("rdram", 0); if (ftruncate(f, 8 << 20)) return 0;
	for (int i = 0; i < 2; i++) { void *w = (void *)(0x10000000 + i * 0x20000000), *p = mmap(w, rdram_size, 3, MAP_SHARED | MAP_FIXED, f, 0); if (p != w) return 0; }
	rdram = mmap(NULL, 8 << 20, 3, MAP_SHARED, f, 0);
	struct sigaction a = {   .sa_sigaction = segv_first, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &a, NULL); sigaction(SIGBUS, &a, NULL);
	mem_map = map_more; return rdram != MAP_FAILED;
}
#endif

/* ---- the painter */
#define W 640
#define H 480
static u32 screen[W * H]; static float depth[W * H];
static struct { int w, h, used; u32 *p; } texs[2048];
typedef struct { Look l; int first, n; } Run;
static struct { Corner *c; int n, room; Run *r; int runs, rroom; } list[LISTS]; static int now_list;
static int paint = 1; int scenes;
u32 draw_looks;
void draw_look(const Look *l) {
	draw_looks++;
	now_list = l->list; __typeof__(&list[0]) q = &list[now_list];
	if (q->runs && !memcmp(&q->r[q->runs - 1].l, l, sizeof *l)) return;
	if (q->runs == q->rroom) q->r = realloc(q->r, (q->rroom = q->rroom * 2 + 64) * sizeof(Run));
	q->r[q->runs].l = *l; q->r[q->runs].first = q->n; q->r[q->runs++].n = 0;
}
Corner *draw_room(int n) { __typeof__(&list[0]) q = &list[now_list]; if (q->n + n > q->room) q->c = realloc(q->c, (q->room = q->room * 2 + 1024) * sizeof(Corner)); return q->c + q->n; }
void draw_done(int n) { __typeof__(&list[0]) q = &list[now_list]; q->n += n; q->r[q->runs - 1].n += n; }
int draw_texture(int old, int w, int h, int f, const u16 *s) {
	int i = old; if (i < 0) for (i = 0; i < 2048 && texs[i].used; i++) ; if (i == 2048) return -1;
	free(texs[i].p); texs[i].p = malloc(w * h * 4); texs[i].w = w; texs[i].h = h; texs[i].used = 1;
	for (int k = 0; k < w * h; k++) { u32 v = s[k];
		texs[i].p[k] = f == T_1555 ? (v >> 15) * 0xFF000000u | (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31 : f == T_4444 ? (v >> 12) * 17u << 24 | (v >> 8 & 15) * 17 << 16 | (v >> 4 & 15) * 17 << 8 | (v & 15) * 17 : 0xFF000000 | (v >> 11) * 255 / 31 << 16 | (v >> 5 & 63) * 255 / 63 << 8 | (v & 31) * 255 / 31; }
	return i;
}
void draw_free(int t) { if (t >= 0) { texs[t].used = 0; } }
static int late; int draw_late(void) { static u32 seed = 1; if (!late) return 0; seed = seed * 1103515245 + 12345; return seed >> 20 & 1; }     /* -d: never knows, as on a console that is too slow */
int draw_busy(void) { return 0; }
static u32 texel(const Look *l, int x, int y) {
	int w = texs[l->tex].w, h = texs[l->tex].h;
	if (l->clamp_u) x = x < 0 ? 0 : x >= w ? w - 1 : x; else { int k = x & (2 * w - 1); x = l->flip_u && k >= w ? 2 * w - 1 - k : k & (w - 1); }
	if (l->clamp_v) y = y < 0 ? 0 : y >= h ? h - 1 : y; else { int k = y & (2 * h - 1); y = l->flip_v && k >= h ? 2 * h - 1 - k : k & (h - 1); }
	return texs[l->tex].p[y * w + x];
}
static void tri(const Look *l, const Corner *a, const Corner *b, const Corner *c) {
	double area = (b->x - a->x) * (double)(c->y - a->y) - (c->x - a->x) * (double)(b->y - a->y);
	if (!(fabs(area) > 1e-9)) return;
	double x0 = fmin(a->x, fmin(b->x, c->x)), x1 = fmax(a->x, fmax(b->x, c->x)), y0 = fmin(a->y, fmin(b->y, c->y)), y1 = fmax(a->y, fmax(b->y, c->y));
	int ix0 = x0 < 0 ? 0 : x0, ix1 = x1 > W ? W : ceil(x1), iy0 = y0 < 0 ? 0 : y0, iy1 = y1 > H ? H : ceil(y1);
	if (l->tile[2]) { if (ix0 < l->tile[0] * 32) ix0 = l->tile[0] * 32; if (iy0 < l->tile[1] * 32) iy0 = l->tile[1] * 32; if (ix1 > l->tile[2] * 32) ix1 = l->tile[2] * 32; if (iy1 > l->tile[3] * 32) iy1 = l->tile[3] * 32; }
	for (int y = iy0; y < iy1; y++) for (int x = ix0; x < ix1; x++) {
		double px = x + .5, py = y + .5;
		double w0 = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / area, w1 = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / area, w2 = 1 - w0 - w1;
		if (w0 < 0 || w1 < 0 || w2 < 0 || (w0 == 0 && area < 0) ) continue;
		float z = w0 * a->z + w1 * b->z + w2 * c->z; float *d = &depth[y * W + x];
		if (l->depth == F_NEARER ? z <= *d : l->depth == F_NEAR_OR_SAME ? z < *d : 0) continue;
		double iz = 1 / z; float col[4], off[4];
		for (int i = 0; i < 4; i++) { int s = 24 - i * 8; col[i] = (w0 * (a->argb >> s & 255) * a->z + w1 * (b->argb >> s & 255) * b->z + w2 * (c->argb >> s & 255) * c->z) * iz; off[i] = (w0 * (a->oargb >> s & 255) * a->z + w1 * (b->oargb >> s & 255) * b->z + w2 * (c->oargb >> s & 255) * c->z) * iz; }
		if (l->tex >= 0 && texs[l->tex].p) {
			double u = (w0 * a->u * a->z + w1 * b->u * b->z + w2 * c->u * c->z) * iz * texs[l->tex].w, v = (w0 * a->v * a->z + w1 * b->v * b->z + w2 * c->v * c->z) * iz * texs[l->tex].h; float t[4];
			if (l->smooth) {
				u -= .5; v -= .5; int xx = floor(u), yy = floor(v); float fu = u - xx, fv = v - yy; u32 q[4] = { texel(l, xx, yy), texel(l, xx + 1, yy), texel(l, xx, yy + 1), texel(l, xx + 1, yy + 1) };
				for (int i = 0; i < 4; i++) { int s = 24 - i * 8; t[i] = ((q[0] >> s & 255) * (1 - fu) + (q[1] >> s & 255) * fu) * (1 - fv) + ((q[2] >> s & 255) * (1 - fu) + (q[3] >> s & 255) * fu) * fv; }
			} else { u32 q = texel(l, floor(u), floor(v)); for (int i = 0; i < 4; i++) t[i] = q >> (24 - i * 8) & 255; }
			if (!l->texalpha) t[0] = 255;
			if (l->plain) memcpy(col, t, sizeof t); else for (int i = 0; i < 4; i++) col[i] = col[i] * t[i] / 255;
			if (l->offset) for (int i = 1; i < 4; i++) { col[i] += off[i]; if (col[i] > 255) col[i] = 255; }
		}
		if (l->list == L_CUT && col[0] < 96) continue;
		u32 *o = &screen[y * W + x], r = 0; float sa = col[0] / 255;
		for (int i = 1; i < 4; i++) {
			float dst = *o >> (24 - i * 8) & 255, f = l->src == B_ONE ? 1 : l->src == B_ALPHA ? sa : l->src == B_ZERO ? 0 : 1 - sa, g = l->dst == B_ONE ? 1 : l->dst == B_ALPHA ? sa : l->dst == B_ZERO ? 0 : 1 - sa, v = col[i] * f + dst * g;
			r |= (u32)(v > 255 ? 255 : v) << (24 - i * 8);
		}
		*o = r; if (l->write) *d = z;
	}
}
static void render(void) {
		for (int i = 0; i < W * H; i++) screen[i] = 0, depth[i] = 0;
		for (int q = 0; q < LISTS; q++) for (int r = 0; r < list[q].runs; r++) {
			Run *u = &list[q].r[r]; const Corner *c = list[q].c + u->first; int from = 0;
			for (int i = 0; i < u->n; i++) { if (i - from >= 2) tri(&u->l, &c[i - 2], &c[i - 1], &c[i]); if (c[i].flags == END) from = i + 1; }
		}
}
void draw_show(int yes) {
	if (yes && paint) render();
	if (yes) scenes++;
	for (int q = 0; q < LISTS; q++) list[q].n = list[q].runs = 0, draw_looks++;
}
int draw_grab(int old) {
	static u16 t[512 * 256];
	for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++) { u32 v = screen[y * 2 * W + x * 2]; t[y * 512 + x] = (v >> 19 & 31) << 11 | (v >> 10 & 63) << 5 | (v >> 3 & 31); }
	return draw_texture(old, 512, 256, T_565, t);
}
int draw_shot(int old) { static u32 keep[W * H]; memcpy(keep, screen, sizeof keep); render(); old = draw_grab(old); memcpy(screen, keep, sizeof keep); return old; }
static void save(const char *name) { FILE *f = fopen(name, "wb"); fprintf(f, "P6 %d %d 255\n", W, H); for (int i = 0; i < W * H; i++) { u8 c[3] = { screen[i] >> 16, screen[i] >> 8, screen[i] }; fwrite(c, 3, 1, f); } fclose(f); }

/* ---- the rest of the platform */
static FILE *wav; static u32 sounds, sound_sum; static int peak;
void ai_play(u32 a, u32 n, u32 rate) {
	sounds += n >> 2;
	for (u32 i = 0; i + 1 < n && a + i < rdram_size; i += 2) { s16 v = RAM16(a + i); if (abs(v) > peak) peak = abs(v); sound_sum = (sound_sum ^ (u16)v) * 0x01000193u; if (wav) fwrite(&v, 2, 1, wav); }
	(void)rate;
}
void fatal(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); exit(3); }
static int talk = 1;
void say(const char *f, ...) { if (!talk) return; va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); }
void viewer_text(const char *s, int n) { fwrite(s, 1, n, stdout); fflush(stdout); }
static u8 *file; static u32 file_size;
static int source(u32 at, void *to, u32 n) { memset(to, 0, n); if (at < file_size) memcpy(to, file + at, at + n > file_size ? file_size - at : n); return 0; }
/* -a: lists of sound commands natively, and compared with what rsp.c does */
extern void (*hle_check)(u32, u32, u32); void alist_task(u32, u32, u32); void rsp_run(void); int alist_kind(u32);
#ifdef __sh__
void alistf_task(u32, u32, u32);
#define alist_task alistf_task
#endif
static u32 a_tasks, a_wrong; static u32 a_sp[2048]; static Rsp a_rsp;
static void check_sound(u32 list, u32 size, u32 data) {
	static u8 *was, *mine; if (!was) { was = malloc(rdram_size); mine = malloc(rdram_size); }
	memcpy(a_sp, spmem, 8192); a_rsp = rsp; memcpy(was, rdram, rdram_size); alist_task(list, size, data);
#ifdef __sh__
	extern void alistf_out(void); alistf_out();
#endif
	memcpy(mine, rdram, rdram_size); memcpy(rdram, was, rdram_size);
	void (*f)(u32, u32, u32) = hle_check; for (int k = 0; k < 50 && !(k && sp.status & SPS_HALT); k++) rsp_run(); a_tasks++; (void)f; if (!(sp.status & SPS_HALT)) printf("not at its end\n");
	extern u32 alist_loose[256], alist_n; for (u32 i = 0; i < 256 && i < alist_n; i++) { u32 p = alist_loose[i]; *(u16 *)(mine + p + 8) = RAM32(p + 8); memcpy(mine + p + 12, rdram + p + 12, 20); } alist_n = 0;
	u32 bad = 0, first = 0; for (u32 i = 0; i < rdram_size; i += 4) if (*(u32 *)(mine + i) != RAM32(i) && !bad++) first = i;
	static FILE *out; if (!out && getenv("SOUND")) out = fopen(getenv("SOUND"), "wb");
	static int from = -1; if (from < 0) from = getenv("SOUND_FROM") ? atoi(getenv("SOUND_FROM")) : 0;
	if (out && !bad && a_tasks % 20 == 0 && a_tasks >= (u32)from) { u32 h[4] = { list, size, data, rdram_size }; fwrite(h, 4, 4, out); fwrite(was, 1, rdram_size, out); fwrite(mine, 1, rdram_size, out); }
	if (bad && a_wrong++ < 5) { printf("sound task %u: %u words differ, first at %06x: %08x and not %08x\n", a_tasks, bad, first, *(u32 *)(mine + first), RAM32(first)); if (a_wrong == 1) for (u32 i = 0; i < size; i += 8) printf("%08x %08x%s", *(u32 *)(was + (list & 0x7FFFFF) + i), *(u32 *)(was + (list & 0x7FFFFF) + i + 4), i % 48 == 40 ? "\n" : " | "); }
	if (bad && a_wrong == 1) {                      /* the list grows until a command does something else */
		extern s16 *alist_memory(void); static u8 keep[8192]; Rsp r = rsp; u32 st = sp.status; const u32 *w = (u32 *)(was + (list & 0x7FFFFF));
		for (u32 n = 8; n <= size; n += 8) {
			memcpy(rdram, was, rdram_size); memset(alist_memory(), 0, 0x1000); alist_task(list, n, data); memcpy(rdram, was, rdram_size);
			memcpy(spmem, a_sp, 8192); memset((u8 *)spmem + 0x3C0, 0, 0xC00); spmem[0xFF4 / 4] = n; rsp = a_rsp; sp.status &= ~3u; sp.pc = 0; rsp_run();
			int d = 0; for (int i = alist_kind(data) == 3 ? 0x4F0 : 0x3C0; i < (alist_kind(data) == 3 ? 0xF90 : 0xFC0); i += 2) if (((u16 *)spmem)[i / 2 ^ 1] != (u16)alist_memory()[i / 2] && !d++) printf("after command %u, %08x %08x: at %03x %04x and not %04x\n", n / 8, w[n / 4 - 2], w[n / 4 - 1], i, (u16)alist_memory()[i / 2], ((u16 *)spmem)[i / 2 ^ 1]);
			if (d) break;
		}
		rsp = r; sp.status = st; (void)keep;
	}
	memcpy(rdram, mine, rdram_size);
}
static double clock_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

#ifndef NO_MAIN
#ifdef HIST
extern u32 polls[4096][3];
#endif
int main(int argc, char **argv) { setvbuf(stdout, NULL, _IOLBF, 0);
	const char *name = NULL, *shots = "", *out = ".", *keys = "", *memory = NULL; int n = 300, sums = 0, made = 0, eight = 0, pads = 1;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-n")) n = atoi(argv[++i]); else if (!strcmp(argv[i], "-s")) shots = argv[++i]; else if (!strcmp(argv[i], "-o")) out = argv[++i]; else if (!strcmp(argv[i], "-k")) keys = argv[++i];
		else if (!strcmp(argv[i], "-i") && i + 1 < argc) pace = (atoi(argv[++i]) - 2) * 2; else if (!strcmp(argv[i], "-c")) sums = 1; else if (!strcmp(argv[i], "-g")) made = 1; else if (!strcmp(argv[i], "-x")) { extern int rsp_known_off; rsp_known_off = 1; } else if (!strcmp(argv[i], "-X")) { extern int rsp_exact; rsp_exact = 1; }
		else if (!strcmp(argv[i], "-p") && i + 1 < argc) pads = atoi(argv[++i]); else if (!strcmp(argv[i], "-q")) talk = 0; else if (!strcmp(argv[i], "-8")) eight = 1;
#ifdef RSP_JIT
		else if (!strcmp(argv[i], "-r")) { extern int rsp_jit_off; rsp_jit_off = 1; }      /* the signal processor without recompiler */
#endif
		else if (!strcmp(argv[i], "-l")) { extern int hle_off; hle_off = 1; } else if (!strcmp(argv[i], "-d")) late = 1; else if (!strcmp(argv[i], "-a")) hle_check = check_sound; else if (!strcmp(argv[i], "-w")) wav = fopen(argv[++i], "wb"); else if (!strcmp(argv[i], "-m")) memory = argv[++i]; else name = argv[i];
	}
	FILE *f = name ? fopen(name, "rb") : NULL; if (!f) fatal("no game");
	fseek(f, 0, SEEK_END); file_size = ftell(f); rewind(f); file = calloc(1, (file_size + 4095) & ~4095u); if (fread(file, 1, file_size, f) != file_size) fatal("cannot read"); fclose(f);
	if (file[0] == 0x37) for (u32 i = 0; i + 1 < file_size; i += 2) { u8 t = file[i]; file[i] = file[i + 1]; file[i + 1] = t; }
	if (file[0] == 0x40) for (u32 i = 0; i + 3 < file_size; i += 4) { u32 *p = (u32 *)(file + i); *p = __builtin_bswap32(*p); }
	if (eight) rdram_size = 8 << 20;
#ifndef PLAIN
	rdram = jit_start() ? rdram : NULL;
#endif
	if (!rdram) rdram = aligned_alloc(1 << 20, 8 << 20);
	rom_source = source; rom.size = file_size; if (rom_open(file)) fatal("not a game of the N64");
	for (int i = 0; i < pads; i++) pad[i].there = 1;
	pak_format(); rsp_init(); n64_boot();
	double t0 = clock_now(); int last = -1;
	for (int i = 0; i < n; i++) {
		int who = 0; for (int p = 0; p < 4; p++) pad[p].buttons = 0, pad[p].x = pad[p].y = 0;
		for (const char *k = keys; *k; ) {              /* "60:start" holds the button for 6 pictures, "60-90:a" from .. to */
			char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e; who = 0; if (*k >= '1' && *k <= '4') who = *k++ - '1';     /* "60:2a": the second player */
			static const struct { const char *n; int b, x, y; } key[] = { { "start", 0x1000 }, { "a", 0x8000 }, { "b", 0x4000 }, { "z", 0x2000 }, { "up", 0x800 }, { "down", 0x400 }, { "left", 0x200 }, { "right", 0x100 }, { "l", 0x20 }, { "r", 0x10 }, { "cu", 8 }, { "cd", 4 }, { "cl", 2 }, { "cr", 1 }, { "sl", 0, -80, 0 }, { "sr", 0, 80, 0 }, { "su", 0, 0, 80 }, { "sd", 0, 0, -80 } };
			while (*k && *k != ' ') { int m = strcspn(k, "+ "); if (i >= from && i < to) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { pad[who].buttons |= key[j].b; pad[who].x += key[j].x; pad[who].y += key[j].y; } k += m; if (*k == '+') k++; }
			while (*k == ' ') k++;
		}
		char want[16]; snprintf(want, sizeof want, ",%d,", i); char all[512]; snprintf(all, sizeof all, ",%s,", shots); int shot = strstr(all, want) != NULL;
		paint = 0; for (int k = 0; k < 4; k++) { snprintf(want, sizeof want, ",%d,", i + k); if (strstr(all, want)) paint = 1; }
		n64_frame(); if (made && (i + 1) % 60 == 0) { static u32 was; printf("made %d %u\n", i + 1, stats.shown - was); was = stats.shown; }      /* how many pictures the game makes: main.c prints the same */
		if (sums) { u32 h = 0; for (u32 k = 0; k < rdram_size; k += 4) h = (h ^ RAM32(k)) * 0x01000193u; for (int k = 1; k < 32; k++) h = (h ^ cpu.lo[k]) * 0x01000193u; for (int k = 0; k < 32; k++) h = (h ^ FPR(cpu, k).w[0] ^ FPR(cpu, k).w[1] * 3) * 0x01000193u; printf("%d %08x pc %08x\n", i, h, cpu.pc); }
		if (shot) { char p[600]; snprintf(p, sizeof p, "%s/%04d.ppm", out, i); save(p); }
		last = i;
	}
	double t = clock_now() - t0;
#ifndef PLAIN
#ifdef HIST
	for (int n = 0; n < 8; n++) { int m = 0; for (int i = 0; i < 4096; i++) if (polls[i][0] > polls[m][0]) m = i; printf("poll %08x at %08x: %u\n", polls[m][1], polls[m][2], polls[m][0]); polls[m][0] = 0; }
	extern u32 fhist[2048]; for (int n = 0; n < 12; n++) { int m = 0; for (int i = 0; i < 2048; i++) if (fhist[i] > fhist[m]) m = i; if (fhist[m]) printf("fpu fmt %d fn %d: %u\n", m >> 6, m & 63, fhist[m]); fhist[m] = 0; }
	extern u32 hist[3][4096]; for (int k = 0; k < 2; k++) for (int n = 0; n < 12; n++) { int m = 0; for (int i = 0; i < 4096; i++) if (hist[k][i] > hist[k][m]) m = i; if (hist[k][m]) printf("hist %d: %03x %u\n", k, m, hist[k][m]); hist[k][m] = 0; }
#endif
	say("%u blocks and %u again, %u KB of code, %u times thrown away, %u faults, %u times 64 bits, %u interpreted", jit_stats.blocks, jit_stats.again, jit_stats.bytes >> 10, jit_stats.flushes, jit_stats.faults, jit_stats.wide, jit_stats.interp);
#endif
	say("%s (%s): %d pictures in %.1f s, %d shown, pc %08x, %.1f M instructions, %u rsp tasks, %.1f M rsp instructions, %u triangles, %u rectangles, %u textures, sound %u samples peak %d",
		rom.title, rom.id, last + 1, t, stats.shown, cpu.pc, stats.instr / 1e6, stats.tasks, stats.rsp_ops / 1e6, stats.tris, stats.rects, stats.tex, sounds, peak);
	if (memory) { FILE *o = fopen(memory, "wb"); fwrite(rdram, 1, rdram_size, o); fclose(o); }
	if (a_tasks) printf("%u sound tasks compared, %u wrong\n", a_tasks, a_wrong);
	return 0;
}
#endif
