/* The second processor of the PS2, seen from the first one. The programs of Sony for it (files, pads, memory cards, sound) are native
 * here, and answer the packets in which the main processor calls their functions. Those that games bring along run in iopk.c.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdio.h>
#include <strings.h>
#include <stdlib.h>
#include "iopk.h"
#define ALL_FLAGS 0x70000u
struct Pad pads[2] = { { 0, 128, 128, 128, 128, 1 }, { 0, 128, 128, 128, 128, 0 } };
static u32 regs[5], sysreg[4], ee_buf; static int ready;
static struct { u32 w[MAIL]; u8 words; } out[64]; static int nout;
static u32 *iop(u32 a) { return (u32 *)(mem_base + IOP_AT + (a & 0x1FFFFC)); }
static void ee_copy(u32 to, const void *s, u32 n) { u8 *p = at(to); if (p && n && (to & 0x1FFFFFFF) + n <= RAM_SIZE) { origin_before(p, n); memcpy(p, s, n); origin_copy(p, s, n); } }

/* ---- packets to the main processor: the next one when it has asked for it */
static void send_next(u32 x) {
	(void)x; if (!ready || !nout || !ee_buf) return;
	ready = 0; ee_copy(ee_buf, out[0].w, out[0].words * 4); nout--; memmove(out, out + 1, nout * sizeof out[0]); dmac_raise(DMAC_SIF0);
}
static u32 *packet(u32 cmd, int words) { static u32 waste[MAIL]; if (nout == 64) { if (talk) say("a packet is lost"); return waste; } u32 *w = out[nout].w; memset(w, 0, sizeof out[0].w); w[0] = words * 4; w[2] = cmd; out[nout++].words = words; return w; }
static void soon(u32 cycles) { kernel_after(cycles, send_next, 0); }
static void restore_flags(u32 x) { (void)x; regs[4] |= ALL_FLAGS; }
u32 iop_reg(int r) { if (r >= 0 && r < 5) { if (r == 4) { extern int polled; polled++; } return regs[r]; } u32 k = (u32)r - 0x80000000u; return k < 4 ? sysreg[k] : 0; }
void iop_reg_set(int r, u32 v) {
	if (r == -1) { ready = 1; if (nout) soon(200); return; }
	if (r == 4) { regs[4] &= ~v; kernel_after(EE_HZ / 500, restore_flags, 0); return; }
	if (r >= 0 && r < 5) { regs[r] = v; return; }
	u32 k = (u32)r - 0x80000000u; if (k < 4) sysreg[k] = v;
}

/* ---- names of files. The devices are all the same place: the folder of the game */
void path_of(const char *s, char *o) {       /* o: 256 bytes */
	const char *c = strchr(s, ':'), *e; char *p = o; *o = 0; int cd = 0;
	if (c) { if (!strncasecmp(s, "mc", 2)) { memcpy(o, "@mc0/", 6); if (s[2] == '1') o[3] = '1'; p = o + 5; } if (!strncasecmp(s, "rom", 3)) { strcpy(o, "@none"); return; } cd = !strncasecmp(s, "cd", 2); s = c + 1; }
	while (*s == '/' || *s == '\\') s++;
	e = s + strlen(s); if (cd || 1) { const char *q = strrchr(s, ';'); if (q) e = q; }
	while (s < e && p < o + 250) { char k = *s++; if (k == '\\') k = '/'; if (k == '/' && p > o && p[-1] == '/') continue; if (k == '.' && (p == o || p[-1] == '/') && (s == e || *s == '/' || *s == '\\')) { if (s < e) s++; continue; } *p++ = k; }
	while (p > o && p[-1] == '/' && o[0] != '@') p--; *p = 0;
}
static int flags_of(u32 f) { int r = 0; if (f & 1) r |= FS_READ; if (f & 2) r |= FS_WRITE; if (f & 0x100) r |= FS_APPEND; if (f & 0x200) r |= FS_CREATE; if (f & 0x400) r |= FS_TRUNC; return r ? r : FS_READ; }
#define FILES 32
static struct { u8 kind; int f, i; char name[128]; } file[FILES];       /* kind 1: file, 2: folder */
static int file_new(void) { for (int i = 2; i < FILES; i++) if (!file[i].kind) return i; return -1; }
static int f_open(const char *name, u32 flags) {
	char p[256]; path_of(name, p); int i = file_new(); if (i < 0) return -24; if (talk) say("open %s (%x)", name, flags);
	int f = fs_open(p, flags_of(flags)); if (f < 0) return -2;
	file[i].kind = 1; file[i].f = f; return i;
}
static int f_close(int i) { if (i >= 2 && i < FILES && file[i].kind) { if (file[i].kind == 1) fs_close(file[i].f); file[i].kind = 0; return 0; } return -9; }
static int is_file(int i) { return i >= 2 && i < FILES && file[i].kind == 1; }
static int f_read(int i, u32 to, u32 n) { if (!is_file(i)) return -9; u8 *p = at(to); if (!p) return -14; if ((to & 0x1FFFFFFF) + n > RAM_SIZE) n = RAM_SIZE - (to & 0x1FFFFFFF); return fs_read(file[i].f, p, n); }
static int f_write(int i, const u8 *head, u32 nh, u32 from, u32 n) {
	if (i == 0 || i == 1 || i == 2) { if (!is_file(i)) { if (nh) tty((const char *)head, nh); if (n > nh) tty((const char *)at(from + nh), n - nh); return n; } }
	if (!is_file(i)) return -9;
	int r = nh ? fs_write(file[i].f, head, nh) : 0; if (n > nh) { int k = fs_write(file[i].f, at(from + nh), n - nh); r = k < 0 ? k : r + k; } return r;
}
static int f_folder(const char *name) { char p[256]; path_of(name, p); int i = file_new(); FsEntry e; if (i < 0) return -24; if (strlen(p) > 126 || fs_list(p, 0, &e) < 0) return -2; file[i].kind = 2; file[i].i = 0; strcpy(file[i].name, p); return i; }
static void stat_of(u32 *q, const FsEntry *e, int old) { memset(q, 0, 64); q[0] = old ? (e->folder ? 0x27 : 0x17) : (e->folder ? 0x11FF : 0x21FF); q[2] = e->size; u8 *t = (u8 *)q + 12; for (int k = 0; k < 3; k++) { t[k * 8 + 4] = 1; t[k * 8 + 5] = 1; t[k * 8 + 6] = 2000 & 255; t[k * 8 + 7] = 2000 >> 8; } }
static int f_next(int i, u32 to, int old) {
	if (i < 2 || i >= FILES || file[i].kind != 2) return -9;
	FsEntry e; if (fs_list(file[i].name, file[i].i, &e) != 1) return 0;
	file[i].i++; u32 b[84]; memset(b, 0, sizeof b); stat_of(b, &e, old); const int at_ = old ? 10 : 16; memcpy(b + at_, e.name, strlen(e.name)); ee_copy(to, b, at_ * 4 + (old ? 260 : 256)); return strlen(e.name);
}
static int f_stat(const char *name, u32 to, int old) {
	char p[256]; path_of(name, p); FsEntry e; memset(&e, 0, sizeof e); int f = fs_open(p, FS_READ);
	if (f >= 0) { e.size = fs_seek(f, 0, 2); fs_close(f); } else if (fs_list(p, 0, &e) >= 0) { e.folder = 1; e.size = 0; } else return -2;
	u32 b[16]; stat_of(b, &e, old); ee_copy(to, b, old ? 40 : 64); return 0;
}
/* the version of the modules. Libraries of Sony only go on when it is their own, and that is written in the program */
static u32 version(void) {
	static const char mark[] = "PsIIlibkernl";
	for (u32 a = 0x100000; a < RAM_SIZE / 2; a += 4) if (M32(a) == *(const u32 *)mark && !memcmp(at(a), mark, 12)) return M32(a + 12);
	return 0x30303032;
}
/* Libraries from 2.4 on: the answer of a call says only that it has arrived. What came of it is put in a place of
   the program later (its address comes with the question for the version), and a packet says so. A packet of a call:
   0 semaphore  1 where the result goes  2 its size  3... as before */
static struct { u32 at, n, in; struct { u32 w[9]; } q[16]; } later;
static void file_done(u32 x) {
	(void)x; if (!later.n) return; const u32 i = (later.in + 16 - later.n) & 15; ee_copy(later.at, later.q[i].w, 36); later.n--; packet(0x80000011, 4); soon(200);
}
static void srv_files(u32 fn, u32 *d) {
	static const u32 zero[4]; const u32 *a = d + 3; int r = 0; u32 cost = 20000;
	switch (fn) {
	case 0: r = f_open((char *)(d + 5), a[0]); cost = 300000; break;
	case 1: case 10: r = f_close(a[0]); break;
	case 2: r = f_read(a[0], a[1], a[2]); if (r > 0) cost += (u32)r * 4; break;
	case 3: r = f_write(a[0], (u8 *)(d + 7), a[3] < 17 ? a[3] : 16, a[1], a[2]); break;
	case 4: r = is_file(a[0]) ? fs_seek(file[a[0]].f, a[1], a[2]) : -9; break;
	case 5: case 6: case 7: case 8: case 13: case 14: case 15: case 17: break;
	case 9: r = f_folder((char *)(d + 3)); break;
	case 11: r = f_next(a[0], a[1], 0); break;
	case 12: r = f_stat((char *)(d + 4), a[0], 0); break;
	default: if (talk) say("file call %d", fn); r = -1;
	}
	if (later.n == 16) file_done(0);
	u32 *q = later.q[later.in++ & 15].w; later.in &= 15; later.n++; q[0] = d[0]; q[1] = fn == 2 ? 2 : 0; q[2] = d[1]; q[3] = 4; q[4] = r; memcpy(q + 5, zero, 16);      /* no ends that the program would have to copy */
	kernel_after(cost, file_done, 0); d[0] = 1;
}
static void srv_fileio(u32 fn, u32 *d, u32 size) {
	if (fn == 0xFF) { later.at = (size == 4 || size == 8) && d[0] >= 0x100000 && (d[0] & 0x1FFFFFFF) < RAM_SIZE - 400 ? d[0] : 0; later.n = 0; d[0] = version(); return; }
	if (later.at) { srv_files(fn, d); return; }
	switch (fn) {
	case 0: d[0] = f_open((char *)(d + 1), d[0]); break;
	case 1: d[0] = f_close(d[0]); break;
	case 2: { int r = f_read(d[0], d[1], d[2]); u32 z[4] = { 0, 0, 0, 0 }; ee_copy(d[3], z, 16); d[0] = r; } break;
	case 3: d[0] = f_write(d[0], (u8 *)(d + 4), d[3], d[1], d[2]); break;
	case 4: d[0] = is_file(d[0]) ? fs_seek(file[d[0]].f, d[1], d[2]) : -9; break;
	case 6: case 7: case 8: d[0] = 0; break;
	case 9: d[0] = f_folder((char *)d); break;
	case 10: d[0] = f_close(d[0]); break;
	case 11: d[0] = f_next(d[0], d[1], 1); break;
	case 12: d[0] = f_stat((char *)(d + 1), d[0], 1); break;
	default: if (talk) say("fileio %d", fn); d[0] = -1;
	}
}
static void srv_filexio(u32 fn, u32 *d, u32 size) {
	(void)size;
	switch (fn) {
	case 1: d[0] = f_folder((char *)d); break;
	case 2: d[0] = f_next(d[0], d[1], 0); break;
	case 3: case 10: d[0] = f_close(d[0]); break;
	case 6: { u32 to = d[128], most = d[129], n = 0; char p[256]; FsEntry e; path_of((char *)d, p); while (n < most && fs_list(p, n, &e) == 1) { struct { u32 size; u8 kind; char name[255]; } o; memset(&o, 0, sizeof o); o.size = e.size; o.kind = e.folder ? 2 : 1; strncpy(o.name, e.name, 254); ee_copy(to + n * 264, &o, 260); n++; } d[0] = n; } break;
	case 9: d[0] = f_open((char *)d, d[128]); break;
	case 11: { int r = f_read(d[0], d[1], d[2]); u32 z[4] = { 0, 0, 0, 0 }; ee_copy(d[3], z, 16); d[0] = r; } break;
	case 12: d[0] = f_write(d[0], (u8 *)(d + 4), d[3], d[1], d[2]); break;
	case 13: d[0] = is_file(d[0]) ? fs_seek(file[d[0]].f, d[1], d[2]) : -9; break;
	case 16: d[0] = f_stat((char *)d, d[128], 0); break;
	case 28: { int f = d[0]; s32 r = is_file(f) ? fs_seek(file[f].f, d[1], d[3]) : -9; d[0] = r; d[1] = r >> 31; } break;
	case 31: d[0] = 0; break;
	case 4: case 5: case 7: case 15: case 17: case 29: case 30: d[0] = 0; break;
	default: if (talk) say("fileXio %d", fn); d[0] = -1;
	}
}

/* ---- memory and modules of the second processor */
static char modname[64][24]; static int nmod;
static int module(const char *p) {                  /* whatever it is: it is here already */
	char n[24]; const char *s = p; for (const char *q = p; *q; q++) if (*q == '/' || *q == '\\' || *q == ':') s = q + 1;
	int i = 0; while (i < 23 && s[i] && s[i] != '.') { n[i] = s[i]; i++; } n[i] = 0; if (talk) say("module %s", p);
	if (nmod < 64) strcpy(modname[nmod++], n); return nmod + 20;
}
static u32 alloc(u32 n) { u32 r = iop_alloc(0, n, 0); if (!r && !iopk_any()) { iopk_reset(); r = iop_alloc(0, n, 0); } return iopk_any() ? r : r & 0x1FFFFF; }       /* homebrew forgets to give it back */
static void srv_heap(u32 fn, u32 *d, u32 size) { (void)size; if (fn == 1) d[0] = alloc(d[0]); else if (fn == 2 || fn == 5) d[0] = iop_free(d[0]); else if (fn == 4) d[0] = iop_alloc(d[1] & 3, d[0], d[2]); else if (fn == 3) { char p[256]; path_of((char *)(d + 1), p); int f = fs_open(p, FS_READ); if (f < 0) d[0] = -1; else { fs_read(f, iop(d[0]), 0x100000); fs_close(f); d[0] = 0; } } else d[0] = 0; }
static const u32 *called; static int deferred;      /* the packet of this call; it is answered later */
static int emulate(const char *name, u32 from, const char *args, u32 nargs) {
	module(name); char p[256], a[256]; int r = 0; memcpy(a, args, 252); a[252] = 0; if (from) r = iopk_load(name, (u8 *)iop(from), 0x200000 - (from & 0x1FFFFF), a, nargs, nmod + 19, called);
	else { path_of(name, p); const int f = fs_open(p, FS_READ); if (f < 0) { if (talk) say("%s is not there", p); return 0; } const int n = fs_seek(f, 0, 2); const u32 m = n > 0 && n < 0x100000 ? iop_alloc(1, n, 0) : 0; fs_seek(f, 0, 0);
		/* in the memory of the second processor: the Dreamcast has no other place for 250 KB. Full of zeros again it costs nothing */
		if (m) { u8 *d = (u8 *)iop(m); if (fs_read(f, d, n) == n) r = iopk_load(name, d, n, a, nargs, nmod + 19, called); memset(d, 0, n); iop_free(m); } else if (talk) say("no room for %s", p);
		fs_close(f); }
	deferred = r; return r;
}
static void srv_load(u32 fn, u32 *d, u32 size) {
	(void)size;
	switch (fn) {
	case 0: { const u32 nargs = d[1]; if (!emulate((char *)(d + 2), 0, (char *)d + 260, nargs)) d[0] = nmod + 19; d[1] = 0; } break;
	case 1: case 4: { char p[256]; u32 e, g; path_of((char *)(d + 2), p); if (elf_load(p, &e, &g)) { d[0] = -1; d[1] = 0; } else { d[0] = e; d[1] = g; cpu_forget(); } } break;
	case 2: d[0] = 0; break;
	case 3: d[0] = *iop(d[0]); break;
	case 6: { const u32 nargs = d[1]; if (!emulate("memory", d[0], (char *)d + 260, nargs)) d[0] = nmod + 19; d[1] = 0; } break;
	case 9: { const char *n = (char *)(d + 2); int r = -400; for (int i = 0; i < nmod; i++) if (!strncasecmp(modname[i], n, 23)) r = i + 21; d[0] = r; } break;
	case 0xFF: d[0] = version(); break;
	default: d[0] = d[1] = 0;
	}
}

/* ---- pads */
static struct { u32 area; u32 frame; u8 old, mode, lock, press; } pad[2]; static u32 pad_stat;
static void pad_write(int i) {
	if (!pad[i].area) return;
	const struct Pad *p = &pads[i]; u8 b[128]; memset(b, 0, sizeof b); u8 *d = pad[i].old ? b + 8 : b; u32 f = ++pad[i].frame; const int there = p->there, analog = pad[i].mode == 7;
	memset(d, 0xFF, 32); int len = analog ? 8 : 4; if (there) { d[0] = 0; d[1] = analog ? 0x73 : 0x41; u16 k = ~p->buttons; d[2] = k; d[3] = k >> 8; d[4] = p->rx; d[5] = p->ry; d[6] = p->lx; d[7] = p->ly; if (!analog) memset(d + 4, 0xFF, 4); } else len = 0;
	if (there && analog && pad[i].press) {          /* how hard: all or nothing */
		static const u8 bit[12] = { 5, 7, 4, 6, 12, 13, 14, 15, 10, 11, 8, 9 }; for (int j = 0; j < 12; j++) d[8 + j] = p->buttons >> bit[j] & 1 ? 255 : 0; d[1] = 0x79; len = 20; }
	if (pad[i].old) { *(u32 *)b = f; b[4] = there ? 6 : 0; b[6] = 1; *(u32 *)(b + 40) = len; b[45] = 2; b[46] = 3; b[47] = 1; ee_copy(pad[i].area + (f & 1) * 64, b, 64); return; }
	*(u32 *)(b + 32) = 0; memset(b + 42, 0xFF, 4); *(u16 *)(b + 80) = 4; *(u16 *)(b + 82) = 7; *(u32 *)(b + 88) = f; *(u32 *)(b + 96) = len; b[100] = there ? 2 : 0; b[101] = analog ? 7 : 4; b[102] = 3; b[103] = 1; b[104] = 2; b[105] = analog; b[106] = 2; b[107] = 1;
	b[48] = 1; b[49] = 2; b[50] = 0; b[51] = 10; b[52] = 1; b[53] = 1; b[54] = 1; b[55] = 20; b[109] = d[1]; b[110] = pad[i].lock; b[112] = there ? 6 : 0; b[114] = there; b[116] = 1;
	ee_copy(pad[i].area + (f & 1) * 128, b, 128);
}
static void srv_pad(u32 fn, u32 *d, u32 size) {
	(void)fn; (void)size; u32 c = d[0], i = d[1]; const u32 want = d[3]; static const u8 to_new[15] = { 1, 1, 0x80, 0x81, 0x82, 6, 7, 8, 9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF }; int old = c >= 0x80000100; if (old) c = c < 0x8000010F ? to_new[c - 0x80000100] : 0xFF; d[3] = 0; if (c == 0x10) i = 0;
	if (i > 1 && c != 0xC) return;
	switch (c) {
	case 1: if (d[2]) { d[3] = 0; break; } pad[i].area = d[4]; pad[i].old = old; pad[i].mode = 4; pad[i].press = 0; pad[i].frame = 1; pad_write(i); pad_write(i); d[3] = 1; d[5] = DATA_BUF - 0x200; break;
	case 6: if (!d[2]) { pad[i].mode = want ? 7 : 4; pad[i].lock = d[4]; pad_write(i); } d[5] = 1; d[3] = 1; break;
	case 7: case 8: d[3] = d[5] = 1; break;
	case 9: d[3] = 0x3FFFF; break; case 0xA: pad[i].press = (want & 0xFFF) == 0xFFF; pad_write(i); d[3] = d[4] = 1; break; case 0xB: d[3] = 1; break;
	case 0xC: d[3] = 2; break; case 0xD: d[3] = 1; break;
	case 0xE: pad[i].area = 0; d[3] = 1; break; case 0xF: pad[0].area = pad[1].area = 0; d[3] = 1; break;
	case 0x10: pad_stat = d[4]; if (pad_stat) { u32 o[32] = { 1, 1, 1 }; ee_copy(pad_stat, o, 128); ee_copy(pad_stat + 128, o, 128); } d[3] = 1; break;
	case 0x12: d[3] = 0x400; break;
	case 0x80: case 0x81: d[5] = 0; break;
	case 0x82: { static const u16 table[2] = { 4, 7 }; u32 what = want, k = d[4]; d[5] = !pads[i].there ? 0 : what == 1 ? pad[i].mode : what == 2 ? pad[i].mode : what == 3 ? (pad[i].mode == 7) : k == ~0u ? 2 : k < 2 ? table[k] : 0; } break;
	}
}

/* ---- memory cards: files of the platform under @mc0 and @mc1 */
static char mc_dir[2][128];
static void mc_path(int port, const char *n, char *o) { char t[300]; snprintf(t, sizeof t, "mc%d:%s%s%s", port & 1, *n == '/' ? "" : mc_dir[port & 1], *n == '/' ? "" : "/", n); path_of(t, o); }
static int like(const char *p, const char *s) { for (;; p++, s++) { if (*p == '*') { do if (like(p + 1, s)) return 1; while (*s++); return 0; } if (!*p) return !*s; if (*p != '?' && (*p | 32) != (*s | 32)) return 0; if (!*s) return 0; } }
static void srv_mc(u32 fn, u32 *d, u32 size) {
	(void)size; static const u8 to_new[17] = { 0xFE, 2, 3, 5, 6, 4, 0xD, 0x10, 1, 0xF, 0xA, 0xC, 0xE, 0, 0, 0, 0x11 }; int old = fn >= 0x70 && fn <= 0x80; u32 f = old ? to_new[fn - 0x70] : fn; char p[300]; s32 r = 0;
	if (old && fn == 0x70) { d[0] = 0; return; }
	switch (f) {
	case 0xFE: d[0] = 0; d[1] = 0x20E; d[2] = 0x20E; return;
	case 1: { int port = d[1]; u32 e[48]; memset(e, 0, sizeof e); if (port == 0) { e[0] = 2; e[1] = 7900; e[36] = 1; } else r = -11; if (old) { e[0] = port ? 0 : 2; e[1] = 7900; } ee_copy(d[7], e, old ? 64 : 192); } break;
	case 2: {
		const char *n = (char *)(d + 5); mc_path(d[0], n, p); u32 m = d[2]; if (d[0] & 1) { r = -11; break; }
		if (m == 0x40) { strcat(p, "/"); int h = fs_open(p, FS_WRITE | FS_CREATE); if (h >= 0) fs_close(h); r = 0; break; }
		int i = file_new(); int h = i < 0 ? -1 : fs_open(p, flags_of(m)); if (h < 0) { r = -4; break; } file[i].kind = 1; file[i].f = h; r = i; } break;
	case 3: r = f_close(d[0]) ? -5 : 0; break;
	case 4: r = is_file(d[0]) ? fs_seek(file[d[0]].f, d[4], d[5]) : -5; break;
	case 5: { u32 e[16] = { 0 }; r = f_read(d[0], d[6], d[3]); ee_copy(d[7], e, old ? 64 : 64); if (r == -9) r = -5; } break;
	case 6: { int i = d[0]; if (!is_file(i)) { r = -5; break; } u32 k = d[5]; r = k ? fs_write(file[i].f, d + 8, k) : 0; if (d[3] && r >= 0) { int q = fs_write(file[i].f, at(d[6]), d[3]); r = q < 0 ? q : r + q; } } break;
	case 0xA: r = is_file(d[0]) ? 0 : -5; break;
	case 0xC: { int port = d[0] & 1; const char *n = (char *)(d + 5); char was[128]; strcpy(was, *mc_dir[port] ? mc_dir[port] : "/"); if (*n) { if (*n == '/') snprintf(mc_dir[port], 128, "%.120s", n); else if (!strcmp(n, "..")) { char *s = strrchr(mc_dir[port], '/'); if (s) *s = 0; } else { u32 l = strlen(mc_dir[port]); snprintf(mc_dir[port] + l, 128 - l, "/%.60s", n); } } ee_copy(d[4], was, strlen(was) + 1); } break;
	case 0xD: {
		const char *n = (char *)(d + 5); char dir[300]; const char *s = strrchr(n, '/'); static int cont, skip; if (d[0] & 1) { r = -11; break; } if (!d[2]) cont = 0; (void)skip;
		if (s) { memcpy(dir, n, s - n + 1); dir[s - n + 1] = 0; s++; } else { dir[0] = 0; s = n; }
		mc_path(d[0], *dir ? dir : ".", p); FsEntry e; u32 got = 0, most = d[3];
		if (fs_list(p, 0, &e) < 0) { r = -4; break; }
		while (got < most && fs_list(p, cont, &e) == 1) { cont++; if (!like(*s ? s : "*", e.name)) continue; u8 o[64]; memset(o, 0, 64); for (int k = 0; k < 16; k += 8) { o[k + 4] = 1; o[k + 5] = 1; *(u16 *)(o + k + 6) = 2020; } *(u32 *)(o + 16) = e.size; *(u16 *)(o + 20) = e.folder ? 0x8427 : 0x8497; memcpy(o + 32, e.name, strnlen(e.name, 31)); ee_copy(d[4] + got * 64, o, 64); got++; }
		r = got; } break;
	case 0xE: case 0x10: case 0x11: r = 0; break;
	case 0xF: r = 0; break;
	case 0x12: r = 1000; break;
	default: r = -5;
	}
	d[0] = r;
}

/* ---- the drive: reads the sectors of an image, if the game has one */
/* joliet: discs made on a PC keep the real names in a second list, in letters of 16 bits; those of the first are mangled */
static int find_in(const char *name, u32 *o, u32 lba, u32 len, int joliet) {
	u8 s[2048]; char p[256], *q = p; path_of(name, p);
	for (;;) {
		char part[64]; int n = 0; while (*q == '/') q++; while (*q && *q != '/' && n < 63) part[n++] = *q++; part[n] = 0; while (*q == '/') q++; int hit = 0;
		for (u32 k = 0; k < len && !hit; k += 2048, lba++) {
			if (!fs_sector(lba, 1, s)) return 0;
			for (u32 i = 0; i < 2048 && s[i]; i += s[i]) {
				int l = s[i + 32]; char w[112]; const char *is = (char *)s + i + 33; if (joliet) { if (l > 220) continue; l /= 2; for (int j = 0; j < l; j++) w[j] = s[i + 34 + j * 2]; is = w; }
				if (l > 2 && is[l - 2] == ';') l -= 2; if (l == n && !strncasecmp(is, part, n)) { lba = *(u32 *)(s + i + 2); len = *(u32 *)(s + i + 10); hit = 1; break; }
			}
			if (hit) break;
		}
		if (!hit) return 0;
		if (!*q) { o[0] = lba; o[1] = len; memset(o + 2, 0, 24); snprintf((char *)(o + 2), 16, "%.12s;1", part); return 1; }
	}
}
int find_on_disc(const char *name, u32 *o) {     /* o: sector, size, name[16] */
	for (u32 k = 16; k < 20; k++) {
		u8 s[2048]; if (!fs_sector(k, 1, s) || memcmp(s + 1, "CD001", 5) || (s[0] != 1 && s[0] != 2)) return 0;
		if (find_in(name, o, *(u32 *)(s + 158), *(u32 *)(s + 166), s[0] == 2)) return 1;
	}
	return 0;
}
static void srv_cd(u32 sid, u32 fn, u32 *d, u32 size) {
	switch (sid) {
	case 0x80000592: d[0] = 1; d[1] = 0x225; d[2] = 0x225; d[3] = 0; return;
	case 0x80000593: { u32 a = d[0]; memset(d, 0, 64); u8 *b = (u8 *)d; d[0] = 1;
		switch (fn) { case 1: b[4] = 0; b[5] = 0; b[6] = 0; b[7] = 0x12; b[9] = 1; b[10] = 1; b[11] = 0x24; break; case 3: d[0] = 0x14; break; case 4: d[0] = 0; break; case 5: if (a == 2) d[1] = 0; break; case 12: d[0] = 0xA; break; } return; }
	case 0x80000597: { u32 o[9] = { 0 }; u8 *b = (u8 *)d; const int k = size >= 296 ? 36 : 32; if (find_on_disc((char *)b + k, o)) { ee_copy(*(u32 *)(b + k + 256), o, k); d[0] = 1; } else d[0] = 0; return; }      /* libraries from 2.4 on have one word more */
	case 0x8000059A: d[0] = 2; return;
	case 0x80000595:
		switch (fn) {
		case 1: case 3: { u8 *p = at(d[2]); u32 z[4] = { 0 }; if (p) fs_sector(d[0], d[1], p); ee_copy(d[4], z, 16); if (d[5]) ee_copy(d[5], z, 4); d[0] = 0; } return;
		case 9: {                                   /* a film or music that is read along: sector, number, to, what, mode */
			static u32 next; const u32 n = d[1], to = d[2]; switch (d[3]) { case 1: case 4: next = d[0]; d[0] = 1; break; case 2: { u8 *p = at(to & 0x1FFFFFFF); d[0] = p && fs_sector(next, n, p) ? n : 0; next += d[0]; cpu_forget(); } break; case 6: d[0] = 64; break; default: d[0] = 1; } } return;
		case 0xE: d[0] = 2; return;
		} d[0] = 0; return;
	}
	d[0] = 0;
}

/* ---- sound. The sample memory of the sound processor is a part of this machine, see sound.c */
static int ad_rate, ad_fill, ad_called; static struct { u32 cl, call, sd, buf, cbuf; int bound; } cb;
static struct { u32 addr, loop, size; int pitch, rate; } samp[128]; static u32 samp_id[128]; static int nsamp; static u32 spu_at;
static Voice av[24]; static int vol_of(int v) { return v * 100 / 0x3FFF; }
static struct { int bytes; u32 w[16]; u64 end; } waiting;       /* a call that is answered when there is room */
static void wait_room(u32 x) { (void)x; if (snd_room() < waiting.bytes && now() < waiting.end) { kernel_after(EE_HZ / 1000, wait_room, 0); return; } waiting.bytes = 0; memcpy(packet(0x80000008, 16), waiting.w, 64); soon(200); }
static int late;
static void srv_audsrv(u32 fn, u32 *d, u32 size) {
	(void)size;
	switch (fn) {
	case 0: ad_rate = 0; spu_at = 0x5010; nsamp = 0; if (!cb.bound) { cb.bound = 1; u32 *w = packet(0x80000009, 16); w[4] = 1; w[5] = CMD_BUF + 0x200; w[6] = 1; w[7] = 0x1000; w[8] = 0x870884E; } d[0] = 0; break;
	case 1: snd_stop(); d[0] = 0; break;
	case 2: d[0] = 1; break;
	case 3: d[0] = snd_stream(d[0], d[1], d[2]) ? 3 : 0; ad_rate = 1; ad_called = 0; break;
	case 4: d[0] = snd_write(d + 1, d[0]); ad_called = 0; break;
	case 5: if (snd_room() < (s32)d[0]) { late = d[0]; } d[0] = 0; break;
	case 6: snd_stop(); d[0] = 0; break;
	case 7: snd_volume(vol_of(d[0])); d[0] = 0; break;
	case 8: ad_fill = d[0]; d[0] = 0; break;
	case 0xB: case 0xC: case 0xD: case 0xE: case 0x14: case 0x15: d[0] = 0; break;
	case 0x16: for (int i = 0; i < 24; i++) voice_off(i); spu_at = 0x5010; nsamp = 0; d[0] = 0; break;
	case 0x17: {
		const u32 *h = iop(d[0]); u32 n = d[1] - 16, id = d[2]; int k = 0; while (k < nsamp && samp_id[k] != id) k++;
		if (k == nsamp) { if (nsamp == 128 || spu_at + n > 0x200000) { d[0] = 0x10; break; } nsamp++; samp_id[k] = id; samp[k].addr = spu_at; samp[k].size = n; spu_at += (n + 63) & ~63u; memcpy(spu_mem() + samp[k].addr, h + 4, n); spu_written(samp[k].addr, n); }
		samp[k].loop = h[1] >> 16 & 255 ? samp[k].addr : ~0u; samp[k].pitch = h[2]; d[0] = 0; d[1] = h[2]; d[2] = h[1] >> 16 & 255; d[3] = h[1] >> 8 & 255; } break;
	case 0x18: {
		int ch = d[0], k = 0; while (k < nsamp && samp_id[k] != d[1]) k++;
		if (k == nsamp) { d[0] = -5; break; } if (ch < 0 || ch > 23) { ch = 0; while (ch < 24 && voice_busy(ch)) ch++; if (ch == 24) { d[0] = -7; break; } }
		av[ch].addr = samp[k].addr; av[ch].size = samp[k].size; av[ch].loop = samp[k].loop; av[ch].hz = (s32)((s64)samp[k].pitch * 48000 / 4096); if (!av[ch].left && !av[ch].right) av[ch].left = av[ch].right = 0x3FFF; voice_play(ch, &av[ch]); d[0] = ch; } break;
	case 0x19: if (d[0] < 24) { av[d[0]].left = d[1]; av[d[0]].right = size > 8 ? d[2] : d[1]; if (voice_busy(d[0])) voice_set(d[0], &av[d[0]]); } d[0] = 0; break;
	case 0x1A: d[0] = snd_room(); break;
	case 0x1B: d[0] = snd_queued(); break;
	case 0x1C: d[0] = 0; break;
	case 0x1D: d[0] = d[0] < 24 && voice_busy(d[0]); break;
	default: if (talk) say("audsrv %d", fn); d[0] = 0;
	}
}
static void fill_call(void) {                       /* the program wants to be told when the stream runs dry */
	if (!ad_fill || !cb.sd || ad_called || !ad_rate || snd_queued() > ad_fill) return;
	ad_called = 1; u32 *w = packet(0x8000000A, 16); w[4] = 1; w[5] = CMD_BUF + 0x200; w[6] = 1; w[7] = 0x1000; w[8] = 1; w[9] = 0; w[10] = 0; w[11] = 0; w[12] = 1; w[13] = cb.sd; soon(200);
}

/* libsd and ps2snd: registers of the sound processor itself */
static struct { u16 v[24][6]; u32 start[24], loop[24]; u32 endx; u32 mvol; u32 trans; } core[2];
static void key_on(int c, int v) {
	Voice p; p.addr = core[c].start[v]; const u8 *m = spu_mem(); u32 a = p.addr & ~15u; p.loop = ~0u; u32 mark = ~0u;
	while (a < 0x200000) { u8 f = m[a + 1]; if (f & 4) mark = a; a += 16; if (f & 1) { if (f & 2) p.loop = core[c].loop[v] ? core[c].loop[v] : mark == ~0u ? p.addr : mark; break; } }
	p.size = a - p.addr; p.hz = core[c].v[v][2] * 48000 / 4096; p.left = core[c].v[v][0] & 0x3FFF; p.right = core[c].v[v][1] & 0x3FFF; voice_play(v + c * 24, &p); core[c].endx &= ~(1u << v);
}
static void sd_param(u32 e, u32 v) { int c = e & 1, n = e >> 1 & 31, k = e >> 8 & 255; if (n < 24 && k < 6) { core[c].v[n][k] = v; if (k < 3) { Voice p = { .hz = core[c].v[n][2] * 48000 / 4096, .left = (s16)(core[c].v[n][0] & 0x3FFF), .right = (s16)(core[c].v[n][1] & 0x3FFF) }; voice_set(n + c * 24, &p); } } }
static void sd_switch(u32 e, u32 v) { int c = e & 1; if (e >> 8 == 0x15) { for (int i = 0; i < 24; i++) if (v >> i & 1) key_on(c, i); } else if (e >> 8 == 0x16) { for (int i = 0; i < 24; i++) if (v >> i & 1) voice_off(i + c * 24); } }
static u32 sd_getswitch(u32 e) { int c = e & 1; if (e >> 8 == 0x17) { u32 r = 0; for (int i = 0; i < 24; i++) if (!voice_busy(i + c * 24)) r |= 1u << i; return r; } return 0; }
static void sd_addr(u32 e, u32 v) { int c = e & 1, n = e >> 1 & 31; if (n >= 24) return; if (e >> 8 == 0x20) { core[c].start[n] = v & 0x1FFFF0; core[c].loop[n] = 0; } else if (e >> 8 == 0x21) core[c].loop[n] = v & 0x1FFFF0; }
static void spu_send(u32 from, u32 to, u32 n) { to &= 0x1FFFFF; if (to + n > 0x200000) n = 0x200000 - to; memcpy(spu_mem() + to, iop(from), n); spu_written(to, n); }
/* Sound that the sound processor takes by itself from a ring in the memory of the second processor: 256 samples left, 256 right, and so on, 48000 in a second.
 * Films follow the place it has reached */
static struct { u32 from, size, done; u64 since; int on, again; } ring_;
static void ring_feed(u32 turn) {
	static s16 o[512]; if (!ring_.on || turn != (u32)ring_.on) return; u32 at_ = (u32)((now() - ring_.since) * 48000 / EE_HZ) * 4;
	if (at_ - ring_.done > 16384) ring_.done = (at_ - 4096) & ~1023u;      /* a pause: what was missed is not heard */
	while (ring_.done <= at_ + (ring_.size > 4096 ? 1024 : 0)) {             /* a short one is still being written */
		if (!ring_.again && ring_.done >= ring_.size) { if (at_ >= ring_.size) ring_.on = 0; break; }
		const s16 *s = (const s16 *)iop(ring_.from + ring_.done % ring_.size); for (int i = 0; i < 256; i++) { o[i * 2] = s[i]; o[i * 2 + 1] = s[i + 256]; } if (snd_room() >= 2048) snd_write(o, 2048 / 2); ring_.done += 1024;
	}
	if (ring_.on) kernel_after(EE_HZ / 200, ring_feed, turn);
}
static void ring_start(u32 mode, u32 from, u32 size, u32 first) {
	static int turns; const int k = mode & 3; if (k == 2 || size < 1024) { if (ring_.on) snd_stop(); ring_.on = 0; return; }
	ring_.from = from & 0x1FFFFF; ring_.size = size & ~1023u; ring_.again = mode >> 4 & 1; ring_.done = 0; ring_.since = now(); if (k == 3 && first > from && first < from + size) { ring_.done = (first - from) & ~1023u; ring_.since -= (u64)(ring_.done / 4) * EE_HZ / 48000; }
	snd_stream(48000, 16, 2); ring_.on = ++turns; ring_feed(ring_.on);
}
static u32 ring_at_(void) { if (!ring_.on) return 0; const u32 k = (u32)((now() - ring_.since) * 48000 / EE_HZ) * 4 % ring_.size; return (ring_.from + (k & ~63u)) | (k >= ring_.size / 2) << 24; }
/* SDRDRV calls a server of the main processor when a transfer or half of a ring is through: that one mixes the next piece then */
static struct { u32 f[2], sd, buf; u64 since, halves; int bound, busy, ring, turn; } back;
static void back_call(int c) {
	static const u32 none[16]; u32 to[16]; if (!back.f[c] || back.busy) return; memcpy(to, none, 64); to[0] = c + 1; back.busy = 1;
	u32 *w = packet(back.bound ? 0x8000000A : 0x80000009, 16); w[4] = 1; w[5] = BACK_BUF; w[6] = 1; w[7] = BACK_BUF + 64;
	if (!back.bound) w[8] = 0x80000704; else { ee_copy(back.buf, to, 64); w[9] = 64; w[12] = 1; w[13] = back.sd; } soon(600);
}
static void back_end(const u32 *w) {            /* the main processor has done it */
	back.busy = 0; if (w[8] == 0x80000009) { if (w[9]) { back.bound = 1; back.sd = w[9]; back.buf = w[10]; } }
}
static void back_sent(u32 c) { back_call(c); }
static void back_ring(u32 turn) {
	if ((int)turn != back.turn || !ring_.on) return; const u32 half = ring_.size / 8; const u64 n = (now() - back.since) * 48000 / EE_HZ / half;
	if (n != back.halves) { back.halves = n; back_call(back.ring); } const u64 next = back.since + (back.halves + 1) * half * EE_HZ / 48000 + 200; kernel_after(next > now() ? (u32)(next - now()) : 200, back_ring, turn);
}
static void srv_sdr(u32 fn, u32 *d, u32 size) {
	(void)size;
	switch (fn & 0xFFF0) {
	case 0x8000: d[0] = 0; break;
	case 0x8010: sd_param(d[1], d[2]); d[0] = 0; break;
	case 0x8020: { u32 e = d[1]; int n = e >> 1 & 31, k = e >> 8 & 255; d[0] = k == 5 ? (voice_busy(n + (e & 1) * 24) ? 0x7FFF : 0) : n < 24 && k < 6 ? core[e & 1].v[n][k] : 0; } break;
	case 0x8030: sd_switch(d[1], d[2]); d[0] = 0; break;
	case 0x8040: d[0] = sd_getswitch(d[1]); break;
	case 0x8050: sd_addr(d[1], d[2]); d[0] = 0; break;
	case 0x8060: { u32 e = d[1]; int n = e >> 1 & 31; d[0] = e >> 8 == 0x22 ? voice_at(n + (e & 1) * 24) : e >> 8 == 0x20 ? core[e & 1].start[n % 24] : core[e & 1].loop[n % 24]; } break;
	case 0x80D0: if (!(d[2] & 1)) spu_send(d[3], d[4], d[5]); kernel_after(d[5] * 30 + 2000, back_sent, d[1] & 1); d[0] = d[5]; break;
	case 0x80E0: ring_start(d[2], d[3], d[4], d[5]); back.ring = d[1] & 1; back.turn++; back.since = now(); back.halves = 0; if (ring_.on) back_ring(back.turn); d[0] = 0; break;
	case 0x80F0: d[0] = 1; break; case 0x8100: d[0] = ring_at_(); break; case 0x8110: { const u32 c = d[1] & 1, was = back.f[c]; back.f[c] = d[2]; d[0] = was; } break; case 0xE620: d[0] = 0; break;
	default: if (talk) say("libsd %x", fn); d[0] = 0;
	}
}
static void srv_ps2snd(u32 fn, u32 *d, u32 size) {
	(void)size;
	u32 e = d[0], v = d[1], o[6] = { 0, e, v };
	switch (fn) {                                   /* the same functions as libsd, with other numbers */
	case 1: d[0] = 0; return;
	case 5: sd_param(e, v); return; case 6: o[1] = e; srv_sdr(0x8020, o, 0); d[0] = o[0]; return;
	case 7: sd_switch(e, v); return; case 8: d[0] = sd_getswitch(e); return;
	case 9: sd_addr(e, v); return; case 10: srv_sdr(0x8060, o, 0); d[0] = o[0]; return;
	case 11: case 12: d[0] = 0; return;
	case 17: if (!(d[1] & 1)) spu_send(d[2], d[3], d[4]); d[0] = d[4]; return;
	case 19: case 20: d[0] = 1; return;
	case 99: d[0] = 0x100000; return;
	}
	if (talk) say("ps2snd %d", fn); d[0] = 0;
}
/* SjPCM: 48000 Hz in two buffers, which the program fills itself */
static void srv_sjpcm(u32 fn, u32 *d, u32 size) {
	(void)size; static u32 left, right, pos; enum { RING = 960 * 2 * 20 };
	switch (fn) {                                   /* 1 text, 2 begin, 3 play, 4 pause, 5 volume, 6 more samples, 7 empty, 8 end, 9 room, 10 waiting */
	case 2: if (!left) { left = alloc(RING + 4096); right = alloc(RING + 4096); } pos = 0; snd_stream(48000, 16, 2); d[1] = left; d[2] = right; d[3] = 0; break;
	case 6: { static s16 b[2048]; u32 n = d[0]; const s16 *l = (s16 *)iop(left + pos), *r = (s16 *)iop(right + pos); if (!left || n > RING / 2) break; for (u32 i = 0; i < n;) { int k = 0; for (; k < 1024 && i < n; k++, i++) { b[k * 2] = l[i]; b[k * 2 + 1] = r[i]; } snd_write(b, k * 4); } pos += n * 2; if (pos >= RING) pos = 0; d[3] = pos; } break;
	case 5: snd_volume(vol_of(d[0])); break;
	case 7: d[3] = pos; break; case 8: snd_stop(); break;
	case 9: d[3] = snd_room() / 4; break; case 10: d[3] = snd_queued() / 4; break;
	}
}

/* ---- calls */
static void call(u32 sid, u32 fn, u32 *d, u32 size) {
	switch (sid) {
	case 0x80000001: srv_fileio(fn, d, size); return; case 0xB0B0B00: srv_filexio(fn, d, size); return;
	case 0x80000003: srv_heap(fn, d, size); return; case 0x80000006: srv_load(fn, d, size); return;
	case 0x80000100: case 0x80000101: case 0x8000010F: case 0x8000011F: srv_pad(fn, d, size); return;
	case 0x80000400: srv_mc(fn, d, size); return;
	case 0x80000592: case 0x80000593: case 0x80000595: case 0x80000596: case 0x80000597: case 0x8000059A: srv_cd(sid, fn, d, size); return;
	case 0x870884D: case 0x870884E: srv_audsrv(fn, d, size); return;
	case 0x80000701: srv_sdr(fn, d, size); return; case 0x80068000: srv_ps2snd(fn, d, size); return;
	case 0xB0110C5: srv_sjpcm(fn, d, size); return;
	case 0x80000900: if (fn == 5) d[0] = d[1] = 0x310; else d[1] = fn != 3; return;      /* all of them in one; 5: the version */
	case 0x80000901: case 0x80000902: d[1] = 1; return; case 0x80000903: d[1] = 0; return;
	}
	if (talk) say("call %d of server %08X: %08X %08X %08X", fn, sid, d[0], d[1], d[2]);
	memset(d, 0, 1024);
}
static int ours(u32 sid) { return (sid >= 0x80000001 && sid < 0x80001000) || sid == 0xB0B0B00 || sid == 0x870884D || sid == 0x870884E || sid == 0x80068000 || sid == 0xB0110C5; }
static u32 server[64]; static int nserver;          /* what the program calls a server is its number here */
static void answer(const u32 *w, int kind, u32 sd, u32 buf, u32 cbuf) {
	u32 o[16] = { 64, 0, 0x80000008, 0, w[4], w[5], w[6], w[7], kind, sd, buf, cbuf };
	if (late) { waiting.bytes = late; memcpy(waiting.w, o, 64); waiting.end = now() + EE_HZ / 2; late = 0; kernel_after(EE_HZ / 1000, wait_room, 0); return; }
	memcpy(packet(0x80000008, 16), o, 64);
}
static void command(const u32 *w) {
#ifdef TRACE
	if (getenv("SIFT")) fprintf(stderr, "SIF %08X: cl %x %08X size %x to %x,%x sd %x (server %08X)\n", w[2], w[7], w[8], w[9], w[10], w[11], w[13], w[2] == 0x8000000A && w[13] >= 0x1000 && w[13] < 0x2000 ? server[(w[13] - 0x1000) / 64] : 0);
#endif
	switch (w[2] >> 24 == 8 ? 0x80000000 | (w[2] & 0xFFFFFF) : w[2]) {       /* some have lost a 0 */
	case 0x80000000: ee_buf = w[4]; break;
	case 0x80000001: iopk_command(w, 16); break;
	case 0x80000002: if (!w[3]) ee_buf = w[4]; else { u32 *p = packet(0x80000001, 6); p[4] = 0; p[5] = 1; } break;
	case 0x80000003: if (talk) say("the second processor starts again: %.80s", (const char *)(w + 6)); nserver = 0; nout = 0; later.at = later.n = 0; ee_buf = 0; ready = 1; iopk_reset(); ring_start(2, 0, 0, 0); memset(&back, 0, sizeof back); pad[0].area = pad[1].area = 0; cb.bound = 0; cb.sd = 0; regs[4] &= ~0; kernel_after(EE_HZ / 400, restore_flags, 0); return;
	case 0x80000008: if (iopk_answered(w)) break; if (w[7] == BACK_BUF + 64) back_end(w); else if (w[8] == 0x80000009) { cb.sd = w[9]; cb.buf = w[10]; cb.cbuf = w[11]; } break;
	case 0x80000009: { u32 sid = w[8], sd, b1, b2; int k = 0; if (iopk_bind(sid, &sd, &b1, &b2)) { answer(w, 0x80000009, sd, b1, b2); break; } static u32 asked; static int often; if (sid != asked) { asked = sid; often = 0; } if (iopk_any() && !ours(sid) && ++often < 20) { answer(w, 0x80000009, 0, 0, 0); break; }      /* perhaps its module only starts */ while (k < nserver && server[k] != sid) k++; if (k == nserver && nserver < 64) { server[nserver++] = sid; if (talk) say("server %08X", sid); } if (k < 64) answer(w, 0x80000009, 0x1000 + k * 64, DATA_BUF, DATA_BUF + 0x10000); else answer(w, 0x80000009, 0, 0, 0); } break;
	case 0x8000000A: {
		if (iopk_call(w)) break; called = w; deferred = 0; /* only used in here */
		u32 k = (w[13] - 0x1000) / 64, *d = iop(DATA_BUF); u32 sid = k < (u32)nserver ? server[k] : 0; 
#ifdef TRACE
		if (getenv("SIFT")) fprintf(stderr, "   %08X %08X %08X %08X %08X %08X\n", d[0], d[1], d[2], d[3], d[4], d[5]);
#endif
		call(sid, w[8], d, w[9]); called = NULL; if (deferred) break;
		if (w[11] && w[10]) ee_copy(w[10], d, w[11] < 0x10000 ? w[11] : 0x10000);
		answer(w, 0x8000000A, 0, 0, 0); } break;
	case 0x8000000C: { const u32 *s = iop(w[8]); ee_copy(w[9], s, w[10]); answer(w, 0x8000000C, 0, 0, 0); } break;
	default: if (iopk_command(w, 32)) break; if (talk) say("packet %08X: %08X %08X %08X %08X %08X", w[2], w[0], w[1], w[3], w[4], w[5]);
	}
	if (nout) soon(2000);
}
/* ---- for iopk.c */
u32 *iop_packet(u32 cmd, int words) { return packet(cmd, words); } void iop_soon(u32 cycles) { soon(cycles); }
/* In the PS2 both processors run at the same time: a program that asks without waiting for the answer has gone on for some
   time when it comes, and counts on that (Need for Speed asks once more when it is not busy). So: when it waits, or has done
   about 40000 instructions. Not by the clock: on the Dreamcast that goes on while the second processor has its turn */
static int for_idle;
void iop_when_idle(void) { for_idle = 10; }
int iop_idle(void) { if (!for_idle || !ready || !nout || !ee_buf) return 0; for_idle = 0; send_next(0); return 1; }
void iop_slice(void) { if (for_idle > 1) for_idle--; else if (for_idle) iop_idle(); }
 void iop_answer(const u32 *w, int kind, u32 sd, u32 buf, u32 cbuf) { answer(w, kind, sd, buf, cbuf); }
void iop_to_ee(u32 to, const void *s, u32 n) { ee_copy(to, s, n); }
int iop_open(const char *name, u32 flags) { return f_open(name, flags); } int iop_close(int i) { return f_close(i); } int iop_read(int i, void *to, u32 n) { return is_file(i) ? fs_read(file[i].f, to, n) : -9; }
int iop_write(int i, const void *s, u32 n) { if (is_file(i)) return fs_write(file[i].f, s, n); if (i < 0 || i > 2) return -9; tty(s, n); return n; } int iop_seek(int i, s32 to, int how) { return is_file(i) ? fs_seek(file[i].f, to, how) : -9; }
u32 iop_sd(int fn, u32 a, u32 b) {
	u32 o[6] = { 0, a, b }; switch (fn) { case 5: sd_param(a, b); return 0; case 6: srv_sdr(0x8020, o, 0); return o[0]; case 7: sd_switch(a, b); return 0; case 8: return sd_getswitch(a); case 9: sd_addr(a, b); return 0; case 10: srv_sdr(0x8060, o, 0); return o[0]; } return 0;
}
void iop_spu_send(u32 from, u32 to, u32 n) { spu_send(from, to, n); } void iop_ring(u32 mode, u32 from, u32 size, u32 first) { ring_start(mode, from, size, first); }
u32 iop_dma(u32 list, int n) {
	static u32 id;
	for (int i = 0; i < n; i++) {
		const u32 *e = &M32(list + i * 16); u32 to = e[1] & 0x1FFFFF, size = e[2]; const u8 *s = at(e[0]); if (!s) continue;
		if (to >= CMD_BUF && to < CMD_BUF + 0x200) { u32 w[64]; memcpy(w, s, size < 256 ? (size + 3) & ~3u : 256); command(w); }
		else if (to + size <= 0x200000) memcpy(iop(to), s, size);
	}
	return ++id & 0xFFFF ? id & 0xFFFF : 1;
}
void iop_frame(void) { pad_write(0); pad_write(1); fill_call(); iopk_vblank(); }
void iop_reset(void) {
	for (int i = 0; i < FILES; i++) f_close(i);
	memset(regs, 0, sizeof regs); regs[1] = CMD_BUF; regs[2] = CMD_BUF; regs[4] = ALL_FLAGS; memset(sysreg, 0, sizeof sysreg); nout = nserver = nmod = 0; ready = 1; ee_buf = 0; iopk_reset(); deferred = for_idle = 0; memset(&back, 0, sizeof back); memset(pad, 0, sizeof pad); memset(core, 0, sizeof core); memset(av, 0, sizeof av); memset(&cb, 0, sizeof cb); ad_fill = ad_rate = 0; waiting.bytes = late = 0; spu_at = 0x5010; nsamp = 0;
	mc_dir[0][0] = mc_dir[1][0] = 0; snd_stop(); for (int i = 0; i < 48; i++) voice_off(i);
}
