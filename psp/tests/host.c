/* The emulator on a PC, and under qemu-sh4 with the recompiler: runs a program, presses buttons, writes pictures and the sound.
 *   host EBOOT.PBP [-n pictures] [-s 60,120] [-o folder] [-k "60:start 90-120:cross+up"] [-t] (each call) [-g] (what is drawn) [-w sound.wav]
 * The pictures are drawn here the way the PowerVR does it: three lists, depth, its ways to mix. Time is that of the program: a slice of
 * instructions takes as long as on the PSP. (c) 2026 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <dirent.h>
#include <malloc.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../sys/psp.h"
#include "../sys/draw.h"
#include "../sys/file.h"
#include "../sys/native.h"
#include <setjmp.h>
extern int hle_trace; extern char dialog_text[]; void pad_latch(void), sound_reset(void); int ask_exit(void);
struct Pad pad = { 0, 128, 128 };
static u64 vt = 1000000; static u64 next_v; static int pictures, last_pic = 300, graph; static const char *out = ".", *keys = "", *shots = ""; static u32 vb;
void say(const char *f, ...) { va_list a; va_start(a, f); printf("PSP "); vprintf(f, a); printf("\n"); va_end(a); }
void fatal(const char *f, ...) { va_list a; va_start(a, f); printf("PSP stop: "); vprintf(f, a); printf("\n"); va_end(a); exit(2); }
u64 now_us(void) { return vt++; }
void plat_date(u32 *s) { *s = 1234567890; }
int plat_language(void) { return 1; }
int plat_touched(u32 at) { (void)at; return 1; }
int plat_written(u32 at, u32 n) { (void)at; (void)n; return 1; }
void plat_clean(u32 at, u32 n) { (void)at; (void)n; }
u32 plat_version(u32 at) { static u32 n; static int on = -1; (void)at; if (on < 0) on = getenv("BOXES") != NULL; return on ? ++n : 0; }      /* BOXES=1: they are made anew each time, the pictures have to stay the same */

/* ---- files: names in any case */
struct File { FILE *f; unsigned size; }; struct Dir { DIR *d; char path[600], name[260]; };
static int real_path(const char *p, char *to) {
	struct stat s; strcpy(to, p); if (!stat(p, &s)) return 1; char b[1024] = "", part[300]; const char *q = p; if (*q == '/') strcpy(b, "/"); else strcpy(b, "./");
	while (*q) { while (*q == '/') q++; if (!*q) break; int n = strcspn(q, "/"); snprintf(part, sizeof part, "%.*s", n, q); q += n; DIR *d = opendir(b); struct dirent *e; int ok = 0; while (d && (e = readdir(d))) if (!strcasecmp(e->d_name, part)) { strcat(b, e->d_name); strcat(b, "/"); ok = 1; break; } if (d) closedir(d); if (!ok) return 0; }
	b[strlen(b) - 1] = 0; strcpy(to, b); return 1;
}
const char *plat_fonts = FONTS;
File *file_open(const char *p) { char r[1100]; struct stat s; if (!real_path(p, r) || stat(r, &s) || S_ISDIR(s.st_mode)) return NULL; FILE *f = fopen(r, "rb"); if (!f) return NULL; File *q = malloc(sizeof *q); q->f = f; q->size = s.st_size; return q; }
static int measure; static void pages_count(int second);
int file_read(File *f, void *to, int n) { char *b = malloc(n + 1); int r = fread(b, 1, n, f->f); memcpy(to, b, r); free(b); return r; }
void file_seek(File *f, unsigned at) { fseek(f->f, at, SEEK_SET); } unsigned file_size(File *f) { return f->size; } void file_close(File *f) { fclose(f->f); free(f); }
Dir *dir_open(const char *p) { char r[1100]; if (!real_path(p, r)) return NULL; DIR *d = opendir(r); if (!d) return NULL; Dir *q = malloc(sizeof *q); q->d = d; snprintf(q->path, sizeof q->path, "%s", r); return q; }
const char *dir_next(Dir *d, int *folder, unsigned *size) { struct dirent *e = readdir(d->d); if (!e) return NULL; snprintf(d->name, sizeof d->name, "%s", e->d_name); char p[900]; struct stat s; snprintf(p, sizeof p, "%s/%s", d->path, d->name); if (stat(p, &s)) memset(&s, 0, sizeof s); *folder = S_ISDIR(s.st_mode); *size = s.st_size; return d->name; }
void dir_close(Dir *d) { closedir(d->d); free(d); }

/* ---- drawing */
#define W 640
#define H 480
static struct Tx { int w, h, format, used, flat; u32 *px; u8 *ix; } tx[2048]; static u32 palette_[1024], fogc;
typedef struct { Look l; Corner c; int head; } Item; static struct { Item *i; int n, room; } ls[LISTS]; static Look now; static Corner room[512]; static float zb[H][W]; static u32 cb[H][W]; static u32 *const flat = cb[0];
int draw_begin(void) { for (int i = 0; i < LISTS; i++) ls[i].n = 0; return 1; }
void draw_look(const Look *l) { now = *l; if (graph) printf("look list %d tex %d pal %d depth %d write %d cull %d src %d dst %d env %d alpha %d offset %d fog %d tile %d %d %d %d\n", l->list, l->tex, l->pal, l->depth, l->write, l->cull, l->src, l->dst, l->env, l->texalpha, l->offset, l->fog, l->tile[0], l->tile[1], l->tile[2], l->tile[3]); }
Corner *draw_room(int n) { if (n > 512) fatal("too many corners"); return room; }
void draw_done(int n) { int k = now.list; for (int i = 0; i < n; i++) { if (ls[k].n == ls[k].room) { ls[k].room = ls[k].room * 2 + 1024; ls[k].i = realloc(ls[k].i, ls[k].room * sizeof(Item)); } ls[k].i[ls[k].n++] = (Item){ now, room[i], 0 }; if (graph) printf("  %.1f %.1f z %g uv %.3f %.3f %08x %08x%s\n", room[i].x, room[i].y, room[i].z, room[i].u, room[i].v, room[i].argb, room[i].more, room[i].flags == END ? " end" : ""); } if (n && room[n - 1].flags != END) fatal("strip without an end"); }
u32 draw_all;
int draw_texture(int old, int w, int h, int format, const void *s, int pw, int ph) {       /* what is not needed is pink */
	if (format & T_TURN) {
		static u16 b[1024 * 1024]; const u16 *p = s; u32 all = 0xFFFF; format &= 15; for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) { u32 c = p[y * w + x]; all &= c; b[y * w + x] = format == T_565 ? (c & 0x7E0) | c >> 11 | c << 11 : format == T_1555 ? (c & 0x83E0) | (c >> 10 & 31) | (c & 31) << 10 : (c & 0xF0F0) | (c >> 8 & 15) | (c & 15) << 8; }
		draw_all = all * 0x10001; s = b;
	}
	int i = old; if (i < 0) { for (i = 0; i < 2048 && tx[i].used; i++) ; if (i == 2048) return -1; } struct Tx *t = &tx[i]; if (graph) printf("texture %d: %d x %d, form %d\n", i, w, h, format); free(t->px); free(t->ix); t->px = NULL; t->ix = NULL; t->w = w; t->h = h; t->format = format; t->used = 1;
	if (format >= T_PAL4) { t->ix = calloc(w, h); if (s) for (int k = 0; k < w * h; k++) t->ix[k] = k % w >= pw || k / w >= ph ? 0 : format == T_PAL8 ? ((u8 *)s)[k] : ((u8 *)s)[k / 2] >> (k & 1) * 4 & 15; return i; }
	t->px = malloc(w * h * 4); const u16 *p = s;
	for (int k = 0; k < w * h; k++) { if (k % w >= pw || k / w >= ph) { t->px[k] = 0xFFFF00FF; continue; } u32 c = p[k], r, g, b, a = 255; if (format == T_565) r = (c >> 11) * 255 / 31, g = (c >> 5 & 63) * 255 / 63, b = (c & 31) * 255 / 31; else if (format == T_1555) a = c >> 15 ? 255 : 0, r = (c >> 10 & 31) * 255 / 31, g = (c >> 5 & 31) * 255 / 31, b = (c & 31) * 255 / 31; else a = (c >> 12) * 17, r = (c >> 8 & 15) * 17, g = (c >> 4 & 15) * 17, b = (c & 15) * 17; t->px[k] = a << 24 | r << 16 | g << 8 | b; }
	return i;
}
void draw_part(int t, int x, int y, int w, int h, const u8 *s) { for (int j = 0; j < h; j++) memcpy(tx[t].ix + (y + j) * tx[t].w + x, s + j * w, w); }
void draw_free(int t) { if (t >= 0) tx[t].used = 0; }
void draw_palette(int from, int n, const u32 *c) { memcpy(palette_ + from, c, n * 4); }
void draw_fog(u32 c) { fogc = c; }
static u32 texel(const struct Tx *t, int u, int v, const Look *l) {
	if (l->clamp_u) u = u < 0 ? 0 : u >= t->w ? t->w - 1 : u; if (l->clamp_v) v = v < 0 ? 0 : v >= t->h ? t->h - 1 : v; u &= t->w - 1; v &= t->h - 1; return t->ix ? palette_[(l->pal * 16 + t->ix[v * t->w + u]) & 1023] : t->px[v * t->w + u];
}
static void tri(const Corner *a, const Corner *b, const Corner *c, const Look *l, int list, int odd) {
	float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x); if (area == 0 || area != area) return; if (l->cull) { float s = odd ? -area : area; if (l->cull == 2 ? s < 0 : s > 0) return; }
	float x0 = fminf(a->x, fminf(b->x, c->x)), x1 = fmaxf(a->x, fmaxf(b->x, c->x)), y0 = fminf(a->y, fminf(b->y, c->y)), y1 = fmaxf(a->y, fmaxf(b->y, c->y)); x0 = fmaxf(x0, l->tile[0] * 32); y0 = fmaxf(y0, l->tile[1] * 32); x1 = fminf(x1, fminf(W, l->tile[2] * 32 + 32) - .01f); y1 = fminf(y1, fminf(H, l->tile[3] * 32 + 32) - .01f);
	const struct Tx *t = l->tex >= 0 ? &tx[l->tex] : NULL;
	for (int y = (int)ceilf(y0 - .5f); y <= (int)floorf(y1 - .5f); y++) for (int x = (int)ceilf(x0 - .5f); x <= (int)floorf(x1 - .5f); x++) {
		if (x < 0 || y < 0) continue; float px = x + .5f, py = y + .5f, wa = ((b->x - px) * (c->y - py) - (b->y - py) * (c->x - px)) / area, wb = ((c->x - px) * (a->y - py) - (c->y - py) * (a->x - px)) / area, wc = 1 - wa - wb;
#define EDGE(w, p, q) (w < 0 || (w == 0 && !(((q)->y - (p)->y) * area > 0 || ((q)->y == (p)->y && ((q)->x - (p)->x) * area < 0))))
		if (EDGE(wa, b, c) || EDGE(wb, c, a) || EDGE(wc, a, b)) continue;
		float z = wa * a->z + wb * b->z + wc * c->z; if (list == L_CUT || l->depth == F_NEARER ? z < zb[y][x] : l->depth == F_CLOSER ? z <= zb[y][x] : 0) continue;
		float ka = wa * a->z / z, kb = wb * b->z / z, kc = wc * c->z / z; float col[4], off[4]; for (int i = 0; i < 4; i++) { int s = i * 8; if (l->flat) ka = kb = 0, kc = 1; col[i] = ka * (a->argb >> s & 255) + kb * (b->argb >> s & 255) + kc * (c->argb >> s & 255); off[i] = ka * (a->more >> s & 255) + kb * (b->more >> s & 255) + kc * (c->more >> s & 255); ka = wa * a->z / z; kb = wb * b->z / z; kc = wc * c->z / z; }
		if (t) {
			float u = (ka * a->u + kb * b->u + kc * c->u) * t->w, v = (ka * a->v + kb * b->v + kc * c->v) * t->h, te[4] = { 0 };
			if (!l->smooth) { u32 p = texel(t, floorf(u), floorf(v), l); for (int i = 0; i < 4; i++) te[i] = p >> i * 8 & 255; } else { u -= .5f; v -= .5f; int iu = floorf(u), iv = floorf(v); float fu = u - iu, fv = v - iv; for (int k = 0; k < 4; k++) { u32 p = texel(t, iu + (k & 1), iv + (k >> 1), l); float w = (k & 1 ? fu : 1 - fu) * (k >> 1 ? fv : 1 - fv); for (int i = 0; i < 4; i++) te[i] += w * (p >> i * 8 & 255); } }
			if (!l->texalpha) te[3] = 255; float ta = te[3] / 255;
			for (int i = 0; i < 3; i++) col[i] = (l->env == E_REPLACE ? te[i] : l->env == E_DECAL ? te[i] * ta + col[i] * (1 - ta) : te[i] * col[i] / 255) + (l->offset ? off[i] : 0);
			if (l->env == E_REPLACE || l->env == E_MODULATE) col[3] = te[3]; else if (l->env == E_MODULATE_ALPHA) col[3] *= ta;
		}
		if (l->fog) for (int i = 0; i < 3; i++) col[i] += ((fogc >> i * 8 & 255) - col[i]) * off[3] / 255;
		for (int i = 0; i < 4; i++) col[i] = col[i] < 0 ? 0 : col[i] > 255 ? 255 : col[i];
		if (list == L_CUT && col[3] < 96) continue;
		if (l->write || list != L_BLEND) zb[y][x] = z; u32 d = cb[y][x], o = 0;
		for (int i = 0; i < 4; i++) { float q = d >> i * 8 & 255, sa = col[3] / 255, da = (d >> 24) / 255.f, r = col[i]; if (list == L_BLEND) { float fs[8] = { 0, 1, q / 255, 1 - q / 255, sa, 1 - sa, da, 1 - da }, fd[8] = { 0, 1, r / 255, 1 - r / 255, sa, 1 - sa, da, 1 - da }; r = r * fs[l->src] + q * fd[l->dst]; } if (r > 255) r = 255; o |= (u32)(r + .5f) << i * 8; } cb[y][x] = o;
	}
}
/* LAZY=1: draws for the last pictures before one that is kept only. What a program draws once and shows for long is then missing */
static int far_off(void) { static int lazy = -1; if (lazy < 0) lazy = getenv("LAZY") != NULL; return lazy && pictures < last_pic - 12 && !(*shots && atoi(shots) - pictures < 12); }
static void render(void) { if (far_off()) return; memset(zb, 0, sizeof zb); for (int i = 0; i < W * H; i++) flat[i] = 0xFF000000; for (int k = 0; k < LISTS; k++) { int s = 0; for (int i = 0; i < ls[k].n; i++) { if (i - s >= 2) tri(&ls[k].i[i - 2].c, &ls[k].i[i - 1].c, &ls[k].i[i].c, &ls[k].i[i].l, k, (i - s) & 1); if (ls[k].i[i].c.flags == END) s = i + 1; } } }
static u32 pic_hash;
static void picture(const char *name) { FILE *f = fopen(name, "wb"); if (!f) return; fprintf(f, "P6\n%d %d\n255\n", W, H); for (int i = 0; i < W * H; i++) { u32 c = flat[i]; fputc(c >> 16, f); fputc(c >> 8, f); fputc(c, f); } fclose(f); }
static int seen_pictures, wanted;
int draw_sent(void) { return 0; }
void draw_show(void) { if (graph) printf("show %d\n", pictures); seen_pictures++; wanted = 1; static int at, n; if (at != pictures) { at = pictures; n = 0; } if (pictures >= last_pic - 3 || *shots || (n++ < 2 && ls[0].n + ls[1].n + ls[2].n < 200)) render(); }
int draw_to_texture(int old, int w, int h) {
	if (graph) printf("to texture\n"); static u32 seen[W * H]; memcpy(seen, cb, sizeof cb); render(); u32 *p = malloc(w * h * 4); u32 was = old; struct Tx *t; if (old < 0) { static u16 none[64]; old = draw_texture(-1, 8, 8, T_565, none, 8, 8); } (void)was; t = &tx[old];
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int sx = view_ox + (x + .5f) * view_sx, sy = view_oy + (y + .5f) * view_sy; p[y * w + x] = sx < W && sy < H ? cb[sy][sx] : 0; }
	free(t->px); free(t->ix); t->ix = NULL; t->px = p; t->w = w; t->h = h; t->used = 1; t->format = T_DRAWN; memcpy(cb, seen, sizeof cb); return old;
}
static u16 to565(u32 c, int f) { if (f == 0) return (c & 0x7E0) | (c & 31) << 11 | (c >> 11 & 31); if (f == 1) return (c & 31) << 11 | (c & 0x3E0) << 1 | (c >> 10 & 31); if (f == 2) return (c & 15) << 12 | (c & 0xF0) << 3 | (c >> 7 & 30); return (c & 0xF8) << 8 | (c >> 5 & 0x7E0) | (c >> 19 & 31); }
int draw_frame(int old, const void *at, int width, int format) { static u16 b[512 * 512]; for (int y = 0; y < 272; y++) for (int x = 0; x < 480; x++) b[y * 512 + x] = to565(format == 3 ? ((u32 *)at)[y * width + x] : ((u16 *)at)[y * width + x], format); return draw_texture(old, 512, 512, T_565, b, 512, 512); }
int draw_overlay(int old, void *at, int width, int format, u32 key) {
	static u16 b[512 * 512]; int any = 0; u16 k16 = key; for (int y = 0; y < 272; y++) for (int x = 0; x < 480; x++) { u32 c; if (format == 3) { u32 *p = (u32 *)at + y * width + x; c = *p; *p = key; if (c == key || !c) { b[y * 512 + x] = 0; continue; } } else { u16 *p = (u16 *)at + y * width + x; c = *p; *p = k16; if (c == k16 || !c) { b[y * 512 + x] = 0; continue; } } any = 1; u16 q = to565(c, format); b[y * 512 + x] = 0x8000 | (q & 31) | (q >> 1 & 0x7FE0); }
	return any ? draw_texture(old, 512, 512, T_1555, b, 512, 512) : -1;
}

/* ---- sound: mixed in the time of the program */
static FILE *wav; static struct { s16 *q; int n, room; double at; u32 rate; } so[9]; static struct { s16 *s; int n, loop, on, l, r; double at; int pitch; } vo[32]; static u64 mixed; static double loud;
static void mix(void) {                             /* up to now */
	u64 want = vt * 441 / 10000; if (!mixed) mixed = want; for (; mixed < want; mixed++) {
		double l = 0, r = 0; for (int i = 0; i < 9; i++) if (so[i].at < so[i].n) { int k = so[i].at; l += so[i].q[k * 2]; r += so[i].q[k * 2 + 1]; so[i].at += so[i].rate / 44100.; }
		for (int i = 0; i < 32; i++) if (vo[i].on) { int k = vo[i].at; if (k >= vo[i].n) { if (vo[i].loop < 0 || vo[i].loop >= vo[i].n) { vo[i].on = 0; continue; } vo[i].at -= vo[i].n - vo[i].loop; k = vo[i].at; } l += vo[i].s[k] * vo[i].l / 32768.; r += vo[i].s[k] * vo[i].r / 32768.; vo[i].at += vo[i].pitch / 4096.; }
		loud += l * l; if (wav) { s16 o[2] = { fmax(-32768, fmin(32767, l)), fmax(-32768, fmin(32767, r)) }; fwrite(o, 4, 1, wav); }
	}
}
void snd_reset(void) { memset(so, 0, sizeof so); } void snd_open(int c) { mix(); so[c].n = so[c].at = 0; } void snd_close(int c) { mix(); so[c].n = so[c].at = 0; }
void snd_play(int c, const s16 *s, int n, int st, int l, int r, u32 rate) { mix(); int k = so[c].at; if (k > so[c].n) k = so[c].n; if (so[c].q) memmove(so[c].q, so[c].q + k * 2, (so[c].n - k) * 4); so[c].n -= k; so[c].at -= k; if (so[c].at < 0) so[c].at = 0; if (so[c].n + n > so[c].room) so[c].q = realloc(so[c].q, (so[c].room = so[c].n + n + 4096) * 4); for (int i = 0; i < n; i++) { so[c].q[(so[c].n + i) * 2] = (st ? s[i * 2] : s[i]) * l >> 15; so[c].q[(so[c].n + i) * 2 + 1] = (st ? s[i * 2 + 1] : s[i]) * r >> 15; } so[c].n += n; so[c].rate = rate; }
int snd_rest(int c) { mix(); int r = so[c].n - (int)so[c].at; return r > 0 ? r : 0; }
void voice_data(int v, const s16 *s, int n, int loop) { mix(); free(vo[v].s); vo[v].s = malloc(n * 2 + 2); memcpy(vo[v].s, s, n * 2); vo[v].n = n; vo[v].loop = loop; vo[v].on = 0; } void voice_set(int v, int p, int l, int r) { mix(); vo[v].pitch = p; vo[v].l = l; vo[v].r = r; }
void voice_start(int v) { mix(); vo[v].at = 0; vo[v].on = vo[v].n > 0; } void voice_stop(int v) { mix(); vo[v].on = 0; } int voice_at(int v) { return vo[v].at; }

void plat_copy(u32 to, u32 from, u32 n) { memcpy(AT(to), AT(from), n); }

/* ---- time and buttons */
static void press(void) {
	static const struct { const char *n; u32 b; int x, y; } key[] = { { "select", 1 }, { "start", 8 }, { "up", 16 }, { "right", 32 }, { "down", 64 }, { "left", 128 }, { "l", 256 }, { "r", 512 }, { "triangle", 4096 }, { "circle", 8192 }, { "cross", 16384 }, { "square", 32768 }, { "sl", 0, -127, 0 }, { "sr", 0, 127, 0 }, { "su", 0, 0, -127 }, { "sd", 0, 0, 127 } };
	pad.buttons = 0; int ax = 128, ay = 128; for (const char *k = keys; *k; ) { char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e; while (*k && *k != ' ') { int m = strcspn(k, "+ "); for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if (pictures >= from && pictures < to && (int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { pad.buttons |= key[j].b; ax += key[j].x; ay += key[j].y; } k += m; if (*k == '+') k++; } while (*k == ' ') k++; } pad.x = ax < 0 ? 0 : ax; pad.y = ay < 0 ? 0 : ay; pad_latch();
}
static void time_goes(u64 to) {
	while (next_v <= to) {
		vt = next_v; next_v += PICTURE_US + (vb++ % 3 == 0); pictures++; if (measure && pictures % 60 == 0) pages_count(pictures / 60); press(); ge_vblank(); kernel_vblank(); char n[600]; 
		for (const char *s = shots; *s; ) { int k = strtol(s, (char **)&s, 10); while (*s == ',') s++; if (k == pictures) { snprintf(n, sizeof n, "%s/%05d.ppm", out, pictures); picture(n); } }
		if (pictures >= last_pic) { snprintf(n, sizeof n, "%s/last.ppm", out); picture(n); if (wav) { long z = ftell(wav); u32 h[11] = { 0x46464952, z - 8, 0x45564157, 0x20746D66, 16, 0x20001, 44100, 176400, 0x100004, 0x61746164, z - 44 }; rewind(wav); fwrite(h, 44, 1, wav); fclose(wav); } for (int i = 0; i < W * H; i++) pic_hash = pic_hash * 31 + flat[i]; printf("PSP %d pictures, %d shown, picture %08x, %u triangles, %u textures, %u calls, loud %.0f, left %d KB\n", pictures, seen_pictures, pic_hash, stats.tris, stats.uploads, stats.calls, sqrt(loud / (mixed ? vt * .0441 : 1)), mem_total() >> 10); exit(0); }
	}
	if (vt < to) vt = to;
}
void plat_idle(u64 until) { time_goes(until < next_v ? until : next_v); }
static void map(u32 at, u32 n, int fd, u32 off) { if (mmap((void *)(uintptr_t)at, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, off) == MAP_FAILED) { perror("mmap"); exit(3); } }
/* -m: which pages of 64 KB the program uses, for each second: what a machine with less memory has to keep at hand */
static u8 used_now[RAM_SIZE >> 16], used_ever[RAM_SIZE >> 16], used_late[RAM_SIZE >> 16];
static void pages_off(void) { mprotect((void *)(uintptr_t)RAM_BASE, RAM_SIZE, PROT_NONE); mprotect((void *)(uintptr_t)(RAM_BASE | 0x40000000), RAM_SIZE, PROT_NONE); memset(used_now, 0, sizeof used_now); }
static void pages_count(int second) {
	int now = 0, ever = 0, late = 0, full = 0, none = 0; for (unsigned i = 0; i < sizeof used_now; i++) { u32 *p = AT(RAM_BASE + (i << 16)); now += used_now[i]; ever += used_ever[i]; if (second > 15) used_late[i] |= used_now[i]; late += used_late[i]; if (used_ever[i]) { mprotect(p, 65536, PROT_READ | PROT_WRITE); int z = 1; for (int k = 0; k < 16384 && z; k++) z = !p[k]; none += z; full += !z; } }
	printf("PSP second %d: %d KB in use, %d KB ever, of these %d KB empty; since second 15: %d KB\n", second, now * 64, ever * 64, none * 64, late * 64); pages_off();
}
static void wild(int s, siginfo_t *i, void *c) { (void)s; (void)c; if (measure) { u32 a = (u32)(uintptr_t)i->si_addr & 0x3FFFFFFF; if (a - RAM_BASE < RAM_SIZE) { u32 k = (a - RAM_BASE) >> 16; if (!used_now[k]) { used_now[k] = used_ever[k] = 1; mprotect((void *)(uintptr_t)(RAM_BASE + (k << 16)), 65536, PROT_READ | PROT_WRITE); mprotect((void *)(uintptr_t)((RAM_BASE | 0x40000000) + (k << 16)), 65536, PROT_READ | PROT_WRITE); return; } } }
	printf("PSP stop: the program reaches for %08lx, near %08x (ra %08x)\n", (long)i->si_addr, cpu.pc, cpu.r[31]); _exit(4); }
void host_memory(void) {
	struct sigaction sa = { 0 }; static char st[65536]; stack_t ss = { .ss_sp = st, .ss_size = sizeof st }; sigaltstack(&ss, NULL); sa.sa_sigaction = wild; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
	char n[] = "/tmp/pspXXXXXX"; int f = mkstemp(n); unlink(n); if (ftruncate(f, RAM_SIZE + VRAM_SIZE + 0x10000)) exit(3);
	map(RAM_BASE, RAM_SIZE, f, 0); map(RAM_BASE | 0x40000000, RAM_SIZE, f, 0); map(VRAM_BASE, VRAM_SIZE, f, RAM_SIZE); map(VRAM_BASE | 0x40000000, VRAM_SIZE, f, RAM_SIZE); map(PAD_BASE, 0x4000, f, RAM_SIZE + VRAM_SIZE);
}
#ifdef JIT
int jit_start(void); void jit_report(void);
#else
static void jit_report(void) { }
#endif
#ifndef PART
/* -f: what do the functions of a program do? Each one is called with numbers, and what comes out is compared */
static sigjmp_buf bad_; static void bad_address(int s) { (void)s; siglongjmp(bad_, 1); }
static int run_function(u32 at) {
	static u32 stop = 0x08803FF0; M32(stop) = 0x1000FFFF; M32(stop + 4) = 0; cpu.r[31] = stop; cpu.r[29] = 0x09F00000; cpu.pc = at; for (int i = 0; i < 40; i++) { cpu.left = 50; cpu_interpret(); if ((cpu.pc & ~4u) == stop) return 1; } return 0;
}
static u64 bits(double d) { u64 u; memcpy(&u, &d, 8); return u; }
static void find_functions(void) {
	static u8 seen[6 << 20]; static const double a[] = { 1.5, -2.25, 1e10, 3.0000000001, 0.1, 7, -7, 5 }, b[] = { 2.25, 1.5, 3, 3, -0.3, 7, 8, NAN }; enum { N = 8 };
	static const char *name[] = { "", "ADD", "SUB", "MUL", "DIV", "CMP", "CMPG", "EXTEND", "TRUNC", "FROMINT", "TOINT", "TOUINT", "COPY", "FILL", "MATRIX" };
	struct sigaction sa = { .sa_handler = bad_address, .sa_flags = SA_NODEFER }; sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
	for (u32 pc = module.base; pc < module.end; pc += 4) {
		u32 op = M32(pc); if (op >> 26 != 3) continue; u32 at = ((pc + 4) & 0xF0000000) | (op & 0x3FFFFFF) << 2; if (at < module.base || at >= module.end || seen[(at - RAM_BASE) / 4]) continue; seen[(at - RAM_BASE) / 4] = 1; int len = native_length(at); if (!len) continue;
		if (!sigsetjmp(bad_, 1)) {
			int ok = 1; u32 to = module.end + 0x1FFFF & ~0xFFFFu; for (int t = 0; t < 3 && ok; t++) { float x[2][16], *m = AT(to); for (int i = 0; i < 16; i++) { x[0][i] = (i * 7 + t) % 11 - 4.5f; x[1][i] = (i * 5 + t * 3) % 13 - 6.25f; m[i] = 77; } memcpy(AT(to + 256), x, 128); cpu_reset(); cpu.r[4] = to; cpu.r[5] = to + 256; cpu.r[6] = to + 320; ok = run_function(at);
				for (int i = 0; i < 16 && ok; i++) { float w = 0; for (int k = 0; k < 4; k++) w += x[0][k * 4 + (i & 3)] * x[1][(i & 12) + k]; ok = fabsf(w - m[i]) < 1e-3f; } } if (ok) { printf("{ 0x%08x, N_MATRIX },\n", native_sum(at, len)); continue; }
		}
		volatile int can = 3 << N_COPY; if (sigsetjmp(bad_, 1)) can = 0;
		for (int i = 1; i < 60 && can; i++) {
			static const u16 length[] = { 0, 1, 3, 4, 7, 16, 33, 64, 100, 257 }; u32 n_ = length[i % 10], to = (module.end + 0x1FFFF & ~0xFFFFu) + (i * 7 & 15), from = to + 0x8000 - (i * 7 & 15) + (i * 3 & 7), good_ = 3 << N_COPY;
			for (u32 j = 0; j < 400; j++) { M8(to - 8 + j) = 0xEE; M8(from - 8 + j) = j * 37 + i; } cpu_reset(); cpu.r[4] = to; cpu.r[5] = from; cpu.r[6] = n_; if (!run_function(at)) { can = 0; break; }
			if (cpu.r[2] != to) good_ = 0; for (u32 j = 0; j < 392; j++) if (M8(to - 8 + j) != (j >= 8 && j - 8 < n_ ? (u8)(j * 37 + i) : 0xEE)) good_ &= ~(1 << N_COPY);
			for (u32 j = 0; j < 392; j++) M8(to - 8 + j) = 0xEE; cpu_reset(); cpu.r[4] = to; cpu.r[5] = 0x1A5 + i; cpu.r[6] = n_; if (can & good_ & 1 << N_COPY) good_ &= ~(1 << N_FILL); else if (can & good_ & 1 << N_FILL) { if (!run_function(at)) { can = 0; break; } if (cpu.r[2] != to) good_ &= ~(1 << N_FILL); for (u32 j = 0; j < 392; j++) if (M8(to - 8 + j) != (j >= 8 && j - 8 < n_ ? (u8)(0x1A5 + i) : 0xEE)) good_ &= ~(1 << N_FILL); }
			can &= good_;
		}
		if (can) goto named; can = (1 << N_COPY) - 2; if (sigsetjmp(bad_, 1)) continue;
		for (int i = 0; i < N && can; i++) {
			u64 x = bits(a[i]), y = bits(b[i]); cpu_reset(); cpu.r[4] = x; cpu.r[5] = x >> 32; cpu.r[6] = y; cpu.r[7] = y >> 32; if (!run_function(at)) { can = 0; break; } u64 r = cpu.r[2] | (u64)cpu.r[3] << 32; float fr = cpu.f[0];
			double want[5] = { 0, a[i] + b[i], a[i] - b[i], a[i] * b[i], a[i] / b[i] }; for (int k = 1; k < 5; k++) if (want[k] == want[k] && bits(want[k]) != r) can &= ~(1 << k); int c = a[i] < b[i] ? -1 : a[i] > b[i], none = b[i] != b[i];
			if (cpu.r[2] != (u32)(none ? 1 : c)) can &= ~(1 << N_CMP); if (cpu.r[2] != (u32)(none ? -1 : c)) can &= ~(1 << N_CMPG); if (fr != (float)a[i]) can &= ~(1 << N_TRUNC); if (fabs(a[i]) < 1e9 && cpu.r[2] != (u32)(int)a[i]) can &= ~(1 << N_TOINT | 1 << N_TOUINT);
			cpu_reset(); cpu.f[12] = a[i]; if (!run_function(at)) { can = 0; break; } r = cpu.r[2] | (u64)cpu.r[3] << 32; if (r != bits((float)a[i])) can &= ~(1 << N_EXTEND);
			cpu_reset(); int in = (int)(i * 123456789u) * (i & 1 ? -1 : 1); cpu.r[4] = in; if (!run_function(at)) { can = 0; break; } r = cpu.r[2] | (u64)cpu.r[3] << 32; if (r != bits(in)) can &= ~(1 << N_FROMINT);
		}
		if (can == (1 << N_TOINT | 1 << N_TOUINT)) { u64 x = bits(3e9); cpu_reset(); cpu.r[4] = x; cpu.r[5] = x >> 32; can = run_function(at) && cpu.r[2] == 3000000000u ? 1 << N_TOUINT : 1 << N_TOINT; }
named:
		for (int k = 1; k < N_LAST; k++) if (can == 1 << k) printf("{ 0x%08x, N_%s },      /* %08x, %d long%s */\n", native_sum(at, len), name[k], at, len, native_at(at) ? ", known" : "");
	}
}
int main(int n, char **v) {
	const char *game = NULL; int find = 0; setvbuf(stdout, NULL, _IOLBF, 0); setenv("TZ", "UTC", 1);
	for (int i = 1; i < n; i++) if (v[i][0] != '-') game = v[i]; else switch (v[i][1]) { case 'n': last_pic = atoi(v[++i]); break; case 's': shots = v[++i]; break; case 'o': out = v[++i]; break; case 'k': keys = v[++i]; break; case 't': hle_trace = 1; break; case 'g': graph = 1; break; case 'f': find = 1; break; case 'm': measure = 1; break; case 'w': wav = fopen(v[++i], "wb"); if (wav) fseek(wav, 44, SEEK_SET); break; 
#ifdef JIT
	case 'i': break;
#endif
	}
	if (!game) { printf("host EBOOT.PBP [-n pictures] [-s 60,120] [-o folder] [-k keys] [-t] [-g] [-w file]\n"); return 1; }
	host_memory(); hle_init();
#ifdef JIT
	int inter = 0; for (int i = 1; i < n; i++) inter |= !strcmp(v[i], "-i"); if (!inter && !jit_start()) return 3;
#endif
	char folder[800]; snprintf(folder, sizeof folder, "%s", game); char *s = strrchr(folder, '/'); if (s) *s = 0; else strcpy(folder, "."); char *b = s ? strrchr(folder, '/') : NULL; if (strlen(folder) > 190) fatal("the path is too long");
	kernel_reset(); ge_reset(); sound_reset(); io_reset(folder, "GAME"); (void)b; if (load_program(game, &module)) fatal("%s", load_error);
	if (find) { find_functions(); return 0; }
	char arg[300]; int an = snprintf(arg, sizeof arg, "ms0:/PSP/GAME/GAME/%s", strrchr(game, '/') ? strrchr(game, '/') + 1 : game) + 1; kernel_start(module.entry, module.gp, an, arg); next_v = vt + PICTURE_US;
	while (kernel_run()) { s32 k = 20000 - (cpu.left > 0 ? cpu.left : 0); u64 t = vt + k / 200; if (t >= next_v) time_goes(t); else vt = t; }
	printf("PSP the program is over after %d pictures\n", pictures); jit_report(); last_pic = pictures + 1; time_goes(next_v); return 0;
}
#endif
