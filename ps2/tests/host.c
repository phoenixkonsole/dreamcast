/* The PS2 on a PC: runs a program without a window, draws like the PowerVR would, and writes pictures.
 *   host PROGRAM.elf [-n pictures] [-e every] [-o folder] [-k "60:start 90:x"] [-t] [-q]
 * -e: a picture file each so many pictures (the last one always); -t: say what is missing; -q: no output of the program
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <math.h>
#include <dirent.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include "../sys/film.h"
#include "../sys/draw.h"
#ifndef JIT
u8 *mem_base;
#endif
u32 mem_taken, mem_most; static char folder[512], outdir[512] = "."; static int silent, show_all, shows, last_show, corners_sent;
void say(const char *f, ...) { va_list a; va_start(a, f); fprintf(stderr, "- "); vfprintf(stderr, f, a); fprintf(stderr, "\n"); va_end(a); }
static void picture(const char *name);
void fatal(const char *f, ...) { va_list a; va_start(a, f); fprintf(stderr, "STOP: "); vfprintf(stderr, f, a); fprintf(stderr, " (pc %08X, picture %u)\n", cpu.pc, frames); va_end(a); char n[600]; snprintf(n, sizeof n, "%s/last.ppm", outdir); picture(n); exit(2); }
void tty(const char *s, int n) { if (!silent) { fwrite(s, 1, n, stdout); fflush(stdout); } }

/* ---- memory */
static const struct { u32 at, n; } parts[] = { { 0, RAM_SIZE }, { VUMEM_AT, 0x10000 }, { IOP_AT, 0x200000 }, { GSMEM_AT, 0x400000 }, { SPR_AT, 0x10000 } };
int mem_init(void) {
#ifdef JIT
	int fd = memfd_create("ram", 0); if (fd < 0 || ftruncate(fd, RAM_SIZE)) return -1;
	int low = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED ? 0x10000 : 0;      /* the lowest 64 KB need qemu-sh4 -B 0x100000000 */
	for (int i = 0; i < 7; i++) { u32 a = i < 5 ? parts[i].at : (i - 3) << 28, off = i && i < 5 ? 0 : low; int ram = !i || i > 4;      /* the last two: the mirrors without cache */
		if (mmap((void *)(uintptr_t)(a + off), (ram ? RAM_SIZE : parts[i].n) - off, PROT_READ | PROT_WRITE, (ram ? MAP_SHARED : MAP_PRIVATE | MAP_ANONYMOUS) | MAP_FIXED, ram ? fd : -1, ram ? off : 0) == MAP_FAILED) { perror("mmap"); return -1; } }
	return 0;
#else
	mem_base = mmap(NULL, 0x80000000u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); return mem_base == MAP_FAILED ? -1 : 0;
#endif
}
u32 mem_state(const void *p, u32 n, int arm) { u32 h = n; (void)arm; for (const u8 *b = p; n; n--) h = (h ^ *b++) * 16777619u; return h | 1; }      /* looks at all of it */
void mem_clear(void) { for (int i = 0; i < 5; i++) { u32 a = parts[i].at, n = parts[i].n;
#ifdef JIT
	if (!i) { a = 0x10000; n -= 0x10000; }
#endif
	memset(mem_base + a, 0, n); } }

/* ---- files: names do not care about capital letters */
static void find(const char *name, char *o) {
	strcpy(o, folder); char part[256]; const char *s = name;
	while (*s) {
		int n = 0; while (*s == '/') s++; while (*s && *s != '/' && n < 255) part[n++] = *s++; part[n] = 0; if (!n) break; char best[300] = ""; DIR *d = opendir(o); struct dirent *e;
		if (d) { while ((e = readdir(d))) if (!strcasecmp(e->d_name, part)) strcpy(best, e->d_name); closedir(d); } strcat(o, "/"); strcat(o, *best ? best : part);
	}
}
static FILE *files[64]; static FILE *image; static u32 long_[64], went[64];      /* long_: a file that is only in the image, and its bytes; went: how far it was read */
static int image_part(u32 sector, u32 byte, void *to, u32 n) {
	u8 *o = to; u32 got = 0; static u8 s[2048];
	while (n) { u32 one = 1, g = 2048 - byte; const u32 a = image_at(sector, &one); if (!one) break; if (g > n) g = n; if (a == ~0u) memset(s, 0, 2048); else { fseek(image, a * 2048L, SEEK_SET); if (fread(s, 1, 2048, image) != 2048) break; } memcpy(o, s + byte, g); o += g; got += g; n -= g; byte = 0; sector++; } return got;
}
static u32 lies[64];                                /* the sector of the file in the image */
int find_on_disc(const char *name, u32 *o);
int fs_open(const char *name, int flags) {
	char p[1024]; if (name[0] == '@' && name[1] == 'n') return -1; if (flags & FS_WRITE && name[0] != '@') { if (!(flags & FS_READ)) return -1; flags = FS_READ; } find(name, p); int i = 1; while (i < 64 && files[i]) i++; if (i == 64) return -1;
	size_t l = strlen(p); if (flags & FS_CREATE && p[l - 1] == '/') { mkdir(p, 0755); return -1; } struct stat st; if (!stat(p, &st) && S_ISDIR(st.st_mode)) return -1;
	if (flags & FS_WRITE) { char q[1024]; strcpy(q, p); char *c = strrchr(q, '/'); if (c) { *c = 0; mkdir(q, 0755); } }
	files[i] = fopen(p, flags & FS_TRUNC ? "w+b" : flags & FS_WRITE ? "r+b" : "rb"); if (!files[i] && flags & FS_CREATE) files[i] = fopen(p, "w+b"); long_[i] = 0; if (!files[i]) { u32 o[9]; if (!image || name[0] == '@' || !find_on_disc(name, o)) return -1; i = 1; while (i < 64 && files[i]) i++; if (i == 64) return -1; files[i] = image; lies[i] = o[0]; long_[i] = o[1]; went[i] = 0; if (!o[1]) { files[i] = NULL; return -1; } return i; } { u32 o[9]; lies[i] = image && !(flags & FS_WRITE) && name[0] != '@' && find_on_disc(name, o) ? o[0] : 0; } if (flags & FS_APPEND) fseek(files[i], 0, SEEK_END); return i;
}
int fs_read(int f, void *to, u32 n) {
	if (long_[f]) { const u32 from = went[f]; if (from >= long_[f]) return 0; if (n > long_[f] - from) n = long_[f] - from; origin_before(to, n); const int r = image_part(lies[f] + from / 2048, from % 2048, to, n); if (r > 0) { origin_read(to, r, lies[f] + from / 2048, from % 2048); went[f] += r; if (!(from % 2048)) film_look(lies[f] + from / 2048, r); } return r; }
	 const u32 from = ftell(files[f]); origin_before(to, n); const int r = fread(to, 1, n, files[f]); if (lies[f] && r > 0) { origin_read(to, r, lies[f] + from / 2048, from % 2048); if (!(from % 2048)) film_look(lies[f] + from / 2048, r); } return r; }
int fs_write(int f, const void *s, u32 n) { return fwrite(s, 1, n, files[f]); }
int fs_seek(int f, s32 to, int how) { if (long_[f]) { const s32 a = to + (how == 1 ? (s32)went[f] : how == 2 ? (s32)long_[f] : 0); return went[f] = a < 0 ? 0 : a; } fseek(files[f], to, how); return ftell(files[f]); }
void fs_close(int f) { if (f > 0 && f < 64 && files[f]) { if (!long_[f]) fclose(files[f]); long_[f] = 0; files[f] = NULL; } }
int fs_list(const char *name, int i, FsEntry *e) {
	char p[1024]; if (name[0] == '@' && name[1] == 'n') return -1; find(name, p); DIR *d = opendir(p); struct dirent *x; if (!d) return -1; int r = 0;
	while ((x = readdir(d))) { if (x->d_name[0] == '.' || strlen(x->d_name) > 63) continue; if (i--) continue; strcpy(e->name, x->d_name); strcat(p, "/"); strcat(p, x->d_name); struct stat s; stat(p, &s); e->size = s.st_size; e->folder = S_ISDIR(s.st_mode); r = 1; break; } closedir(d); return r;
}
/* ---- films: each picture that is shown goes into the folder, every FILM_EVERYth */
static u32 film_at, film_n; static u8 film_mem[FILM_ROOM]; static u64 film_t; static Plane film_p; static int film_w, film_h, film_line, film_k, film_on;
u8 *film_begin(u32 a, u32 n) { film_at = a * 2048; film_n = n; film_k = 0; film_on = 1; return film_mem; } void film_end(void) { film_on = 0; }
int film_more(u8 *to, u32 n) { if (!film_n) return -1; if (n > film_n) n = film_n; fseek(image, film_at, SEEK_SET); n = fread(to, 1, n, image); film_at += n; film_n -= n; return n ? (int)n : -1; }
void film_picture(const Plane *p, int w, int h, int line) { film_p = *p; film_w = w; film_h = h; film_line = line; }
void film_show(void) {
	if (film_k++ % 50) return; char p[600]; snprintf(p, sizeof p, "%s/film%04d.ppm", outdir, film_k - 1); FILE *f = fopen(p, "wb"); if (!f) return; fprintf(f, "P6\n%d %d\n255\n", film_w, film_h);
	for (int y = 0; y < film_h; y++) for (int x = 0; x < film_w; x++) { const int l = 298 * (film_p.y[y * film_line + x] - 16), b = film_p.c[0][(y / 2) * (film_line / 2) + x / 2] - 128, r = film_p.c[1][(y / 2) * (film_line / 2) + x / 2] - 128, c[3] = { l + 409 * r, l - 100 * b - 208 * r, l + 516 * b }; for (int k = 0; k < 3; k++) fputc(c[k] < 0 ? 0 : c[k] >> 8 > 255 ? 255 : c[k] >> 8, f); } fclose(f);
}
u64 film_us(void) { return film_t; } int film_wait(void) { film_t += 2000; return 0; }
int fs_sector(u32 sector, int n, void *to) { if (!image) return 0; origin_before(to, n * 2048); if (image_part(sector, 0, to, n * 2048) != n * 2048) return 0; origin_read(to, n * 2048, sector, 0); film_look(sector, n * 2048); return 1; }

/* ---- sound goes into a file */
static u8 *spu; static FILE *wav; static int s_hz, s_bits, s_ch, s_bytes; static u64 s_from; static s64 s_queued;
u8 *spu_mem(void) { if (!spu) spu = calloc(1, 0x200000); return spu; }
void spu_written(u32 f, u32 n) { (void)f; (void)n; }
static void s_play(void) { if (!s_hz) return; u64 n = (now() - s_from) * s_hz / EE_HZ; if (!n) return; s_from += n * EE_HZ / s_hz; s_queued -= n * s_bits / 8 * s_ch; if (s_queued < 0) s_queued = 0; }
int snd_stream(int hz, int bits, int ch) { s_hz = hz; s_bits = bits; s_ch = ch; s_from = now(); s_queued = 0; say("sound: %d Hz, %d bits, %d channels", hz, bits, ch); return 0; }
int snd_queued(void) { s_play(); return s_queued; } int snd_room(void) { if (film_on) return 20480; s_play(); return s_hz ? 20480 - s_queued : 20480; }
int snd_write(const void *s, int n) { int r = snd_room(); if (n > r) n = r; if (!wav) { char p[600]; snprintf(p, sizeof p, "%s/sound.raw", outdir); wav = fopen(p, "wb"); } if (wav) fwrite(s, 1, n, wav); s_queued += n; s_bytes += n; return n; }
void snd_stop(void) { s_hz = 0; } void snd_volume(int p) { (void)p; }
static struct { Voice v; u64 from, end; } voice[48]; static int v_count;       /* as sys/sound.c does it, but silent */
int voice_busy(int v) { return now() < voice[v].end; } void voice_off(int v) { voice[v].end = 0; }
void voice_play(int v, const Voice *p) {
	v_count++; voice[v].v = *p; voice[v].from = now(); voice[v].end = !p->hz || p->loop != ~0u ? ~0ull : now() + (u64)(p->size / 16 * 28) * EE_HZ / p->hz;
	if (talk) say("voice %d: %05X, %d bytes, %d Hz", v, p->addr, p->size, p->hz);
}
void voice_set(int v, const Voice *p) { if (!voice_busy(v) || p->hz <= 0) return; if (!voice[v].v.hz) { Voice n = voice[v].v; n.hz = p->hz; voice_play(v, &n); } else voice[v].v.hz = p->hz; }
u32 voice_at(int v) { const Voice *p = &voice[v].v; if (!voice_busy(v)) return p->addr + p->size; return p->addr + (u32)((now() - voice[v].from) * p->hz / EE_HZ / 28 * 16 % p->size); }

/* ---- the picture: the rules of the PowerVR, point by point */
#define TEX_MAX 2048
static struct { u16 *p; int w, h, format; } tx[TEX_MAX];
typedef struct { int look, first, n; } Part; static struct { Part *p; int n, room; } lists[LISTS]; static Corner *pool; static int pool_n, pool_room; static Look *looks; static int nlooks, looks_room; static u32 screen[480][640]; static float depth[480][640];
int draw_texture(int old, int w, int h, int format) { int i = old; if (i < 0) { i = 0; while (i < TEX_MAX && tx[i].p) i++; if (i == TEX_MAX) return -1; } free(tx[i].p); tx[i].p = calloc(w * h, 2); tx[i].w = w; tx[i].h = h; tx[i].format = format; return i; }
void draw_rows(int t, int y, int n, const u16 *s) { if (y + n > tx[t].h) fatal("rows %d + %d of %d", y, n, tx[t].h); memcpy(tx[t].p + y * tx[t].w, s, tx[t].w * n * 2); }
static u16 *dead[TEX_MAX * 4]; static int ndead;
void draw_gives(void) { }
void draw_free(int t) { if (t >= 0 && tx[t].p) { free(tx[t].p); tx[t].p = NULL; } (void)dead; (void)ndead; }
void draw_clear(void) { for (int i = 0; i < LISTS; i++) lists[i].n = 0; pool_n = nlooks = 0; }
void draw_look(const Look *l) { if (nlooks == looks_room) looks = realloc(looks, (looks_room = looks_room * 2 + 256) * sizeof *looks); looks[nlooks++] = *l; }
Corner *draw_room(int n) { if (pool_n + n > pool_room) pool = realloc(pool, (pool_room = pool_room * 2 + 4096) * sizeof *pool); return pool + pool_n; }
void draw_done(int n) { int l = looks[nlooks - 1].list; if (lists[l].n == lists[l].room) lists[l].p = realloc(lists[l].p, (lists[l].room = lists[l].room * 2 + 256) * sizeof(Part)); lists[l].p[lists[l].n++] = (Part){ nlooks - 1, pool_n, n }; if (pool[pool_n + n - 1].flags != END) fatal("a strip without an end"); pool_n += n; corners_sent += n; }
int draw_full(void) { return 0; } int draw_busy(void) { return 0; } int draw_target(int o, float *w, float *h) { (void)o; (void)w; (void)h; return -1; }
static u32 texel(const Look *l, float u, float v) {
	int w = tx[l->tex].w, h = tx[l->tex].h, x = floorf(u * w), y = floorf(v * h); if (l->clamp_u) x = x < 0 ? 0 : x >= w ? w - 1 : x; else x &= w - 1; if (l->clamp_v) y = y < 0 ? 0 : y >= h ? h - 1 : y; else y &= h - 1;
	u32 c = tx[l->tex].p[y * w + x]; switch (tx[l->tex].format) { case T_565: return 0xFF000000 | (c >> 11) * 255 / 31 << 16 | (c >> 5 & 63) * 255 / 63 << 8 | (c & 31) * 255 / 31; case T_1555: return (c >> 15 ? 0xFF000000 : 0) | (c >> 10 & 31) * 255 / 31 << 16 | (c >> 5 & 31) * 255 / 31 << 8 | (c & 31) * 255 / 31; } return (c >> 12) * 17 << 24 | (c >> 8 & 15) * 17 << 16 | (c >> 4 & 15) * 17 << 8 | (c & 15) * 17;
}
static void tri(const Look *l, const Corner *a, const Corner *b, const Corner *c) {
	float d = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y); if (d == 0 || !isfinite(d)) return;
	float fx0 = fminf(fminf(a->x, b->x), c->x), fx1 = fmaxf(fmaxf(a->x, b->x), c->x), fy0 = fminf(fminf(a->y, b->y), c->y), fy1 = fmaxf(fmaxf(a->y, b->y), c->y); int x0 = fx0 < 0 ? 0 : fx0 > 640 ? 640 : fx0, x1 = fx1 < 0 ? 0 : fx1 >= 640 ? 639 : fx1, y0 = fy0 < 0 ? 0 : fy0 > 480 ? 480 : fy0, y1 = fy1 < 0 ? 0 : fy1 >= 480 ? 479 : fy1;
	for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
		float px = x + .5f, py = y + .5f, wb = ((px - a->x) * (c->y - a->y) - (c->x - a->x) * (py - a->y)) / d, wc = ((b->x - a->x) * (py - a->y) - (px - a->x) * (b->y - a->y)) / d, wa = 1 - wb - wc; if (wa < 0 || wb < 0 || wc < 0) continue;
		if (wa == 0 || wb == 0 || wc == 0) { const Corner *p = wa == 0 ? b : wb == 0 ? c : a, *q = wa == 0 ? c : wb == 0 ? a : b; float ex = q->x - p->x, ey = q->y - p->y; if (d < 0) { ex = -ex; ey = -ey; } if (!(ey < 0 || (ey == 0 && ex > 0))) continue; }
		float z = wa * a->z + wb * b->z + wc * c->z, *dz = &depth[y][x]; int dd = l->list == L_CUT ? F_NEAR_OR_SAME : l->depth; if (dd == F_NEARER ? !(z > *dz) : dd == F_NEAR_OR_SAME ? !(z >= *dz) : 0) continue;
		u32 col[4]; for (int i = 0; i < 4; i++) { float v = wa * (a->argb >> i * 8 & 255) + wb * (b->argb >> i * 8 & 255) + wc * (c->argb >> i * 8 & 255); col[i] = v < 0 ? 0 : v > 255 ? 255 : v; }
		if (l->tex >= 0) {
			float k = 1 / z, u = (wa * a->u * a->z + wb * b->u * b->z + wc * c->u * c->z) * k, v = (wa * a->v * a->z + wb * b->v * b->z + wc * c->v * c->z) * k; u32 t = tx[l->tex].p ? texel(l, u, v) : 0xFFFF00FF; if (!l->texalpha) t |= 0xFF000000;
			for (int i = 0; i < 4; i++) { u32 q = t >> i * 8 & 255; col[i] = l->plain ? q : col[i] * q / 255; if (l->offset && i < 3) { col[i] += a->oargb >> i * 8 & 255; if (col[i] > 255) col[i] = 255; } }
		}
		if (l->list == L_CUT) { if (col[3] < 96) continue; col[3] = 255; }
		if (l->write) *dz = z;
		u32 *o = &screen[y][x]; if (l->list == L_BLEND) { u32 r = 0; for (int i = 0; i < 4; i++) { u32 s = col[i], t = *o >> i * 8 & 255, al = col[3]; u32 f[2]; const u8 w[2] = { l->src, l->dst }; for (int k = 0; k < 2; k++) { u32 other = k ? s : t; f[k] = w[k] == B_ZERO ? 0 : w[k] == B_ONE ? 255 : w[k] == B_ALPHA ? al : w[k] == B_REST ? 255 - al : w[k] == B_DARK ? 255 - other : other; } u32 v = (s * f[0] + t * f[1]) / 255; r |= (v > 255 ? 255 : v) << i * 8; } *o = r | 0xFF000000; }
		else *o = 0xFF000000 | col[2] << 16 | col[1] << 8 | col[0];
	}
}
static void picture(const char *name) { FILE *f = fopen(name, "wb"); if (!f) return; fprintf(f, "P6 640 480 255\n"); for (int y = 0; y < 480; y++) { u8 r[1920]; for (int x = 0; x < 640; x++) { r[x * 3] = screen[y][x] >> 16; r[x * 3 + 1] = screen[y][x] >> 8; r[x * 3 + 2] = screen[y][x]; } fwrite(r, 1, 1920, f); } fclose(f); }
static int paint = 1;
void draw_show(void) {
#ifdef TRACE
	if (getenv("GST")) fprintf(stderr, "GS %u: shown, %d corners\n", frames, pool_n);
#endif
	shows++; if (!paint) return; for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) { screen[y][x] = 0xFF000000; depth[y][x] = 0; }
	for (int q = 0; q < LISTS; q++) for (int i = 0; i < lists[q].n; i++) { const Part *p = &lists[q].p[i]; const Corner *c = pool + p->first; for (int k = 2; k < p->n; k++) { if (k & 1) tri(&looks[p->look], c + k - 1, c + k - 2, c + k); else tri(&looks[p->look], c + k - 2, c + k - 1, c + k); } }
}

static const struct { const char *n; u16 b; } keys[] = { { "select", P_SELECT }, { "l3", P_L3 }, { "r3", P_R3 }, { "start", P_START }, { "up", P_UP }, { "right", P_RIGHT }, { "down", P_DOWN }, { "left", P_LEFT }, { "l2", P_L2 }, { "r2", P_R2 }, { "l1", P_L1 }, { "r1", P_R1 }, { "tri", P_TRIANGLE }, { "o", P_CIRCLE }, { "x", P_CROSS }, { "sq", P_SQUARE } };
static void press(const char *k) { int at_; char n[16]; pads[0].buttons = 0; while (k && sscanf(k, " %d:%15s", &at_, n) == 2) { if ((int)frames >= at_ && (int)frames < at_ + 8) for (int i = 0; i < 16; i++) if (!strcasecmp(n, keys[i].n)) pads[0].buttons |= keys[i].b; k = strchr(k + 1, ' '); } }
#ifdef JIT
int jit_start(void); int vujit_start(void); extern struct { u32 blocks, bytes, flushes, faults, wide, interp, again, native; } jit_stats;
static void jit_report(void) { say("recompiler: %u blocks, %u KB, %u times empty, %u accesses without memory, %u times 64 bits, %u interpreted, %u too long", jit_stats.blocks, jit_stats.bytes >> 10, jit_stats.flushes - 1, jit_stats.faults, jit_stats.wide, jit_stats.interp, jit_stats.again); }
#endif
#ifdef TRACE
static int read_again(u32 sector, u32 byte, u8 *to, u32 n) { return image_part(sector + byte / 2048, byte % 2048, to, n) == (int)n; }
#endif
int main(int c, char **v) {
	const char *game = NULL, *k = NULL, *root = NULL;      /* root: the disc lies here, the program is named from there */
	int n = 300, every = 0, interp = 0; u32 look = 0;
	for (int i = 1; i < c; i++) { if (v[i][0] != '-') game = v[i]; else switch (v[i][1]) { case 'n': n = atoi(v[++i]); break; case 'e': every = atoi(v[++i]); break; case 'o': strcpy(outdir, v[++i]); break; case 'k': k = v[++i]; break; case 'r': root = v[++i]; break; case 't': talk = 1; break; case 'q': silent = 1; break; case 'i': interp = 1; break; case 'c': { extern int cycles_each; cycles_each = atoi(v[++i]); } break; case 'd': image = fopen(v[++i], "rb"); break; case 'm': { static u32 m[1 << 16]; FILE *f = fopen(v[++i], "rb"); if (f) { image_map(m, fread(m, 1, sizeof m, f)); fclose(f); } } break; case 'g': paint = 0; break; case 'p': look = strtoul(v[++i], NULL, 16); break; } }
	if (!game) { puts("host PROGRAM.elf [-n pictures] [-e every] [-o folder] [-k keys] [-t] [-q] [-r root of the disc] [-d image] [-m its DISC.MAP] [-p address of memory to print at the end]"); return 1; }
	char name[256]; strcpy(folder, game); char *s = strrchr(folder, '/'); if (s) { strcpy(name, s + 1); *s = 0; } else { strcpy(name, game); strcpy(folder, "."); } if (root) { strcpy(folder, root); strcpy(name, game); }
	mkdir(outdir, 0755); if (mem_init()) return 1;
#ifdef JIT
	if (!interp) { jit_start(); if (!getenv("NOVU")) vujit_start(); }
#endif
	(void)interp; if (machine_boot(name)) { say("this is no program for the PS2"); return 1; }
	struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
	while ((int)frames < n && !machine_over) { press(k); machine_frame();
#ifdef TRACE
		if (getenv("DUMP") && getenv("DUMPAT")) for (const char *q = getenv("DUMPAT"); q; q = strchr(q, ','), q = q ? q + 1 : q) if (atoi(q) == (int)frames) {      /* memory as it is, for statistics */
			char o[600]; snprintf(o, sizeof o, "%s.%u", getenv("DUMP"), frames); FILE *f = fopen(o, "wb"); if (f) { fwrite(mem_base, 1, RAM_SIZE, f); fwrite(mem_base + IOP_AT, 1, 0x200000, f); fwrite(mem_base + GSMEM_AT, 1, 0x400000, f); fclose(f); }
			int whole = 0, same = 0, bad = 0; static u8 t[65536]; for (int p = 0; p < 512; p++) { const u8 *m = mem_base + p * 65536; whole += origin_whole(p); if (!origin_same(p, (const u32 *)m)) continue; same++; memset(t, 1, 65536); if (!origin_again(p, t, read_again) || memcmp(t, m, 65536)) bad++; }
			say("picture %u: %d pages were read from the disc, %d are still the same, %d of them wrong", frames, whole, same, bad); }
#endif
 if (every && frames % every == 0) { char p[600]; snprintf(p, sizeof p, "%s/p%05u.ppm", outdir, frames); picture(p); } }
	char p[600]; snprintf(p, sizeof p, "%s/last.ppm", outdir); picture(p); clock_gettime(CLOCK_MONOTONIC, &t1); (void)show_all; (void)last_show;
	u32 kb = 0; for (u32 a = 0; a < RAM_SIZE; a += 65536) { const u32 *q = (u32 *)(mem_base + a); if (!mem_base && a == 0) continue; int any = 0; for (int i = 0; i < 16384 && !any; i++) any = q[i] != 0; kb += any * 64; } u32 gk = 0; for (u32 a = 0; a < 0x400000; a += 65536) { const u32 *q = (u32 *)(mem_base + GSMEM_AT + a); int any = 0; for (int i = 0; i < 16384 && !any; i++) any = q[i] != 0; gk += any * 64; }
#ifdef TRACE
	void kernel_stacks(void), iopk_stacks(void); kernel_stacks(); iopk_stacks();
#endif
	say("%u pictures, %d shown, %.2f s; %u polygons, %d corners, %u textures (%u points), %u system calls, VU %u runs %u ops, sound %d bytes %d voices, memory %u + %u KB, pc %08X", frames, shows, t1.tv_sec - t0.tv_sec + (t1.tv_nsec - t0.tv_nsec) * 1e-9, stats.prims, corners_sent, stats.tex, stats.texels, stats.sys, stats.vu_runs, stats.vu_ops, s_bytes, v_count, kb, gk, cpu.pc);
	if (look) for (int i = 0; i < 64; i += 4) { const u32 *q = (u32 *)(mem_base + look) + i; say("%08X: %08X %08X %08X %08X", look + i * 4, q[0], q[1], q[2], q[3]); }
#ifdef JIT
	if (!interp) jit_report();
#endif
	return 0;
}
