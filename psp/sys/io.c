/* Files of the program. It reads from the disc; what it writes stays in memory, and the platform puts it on the memory card.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include "psp.h"
#include "file.h"
#define ENOENT_ 0x80010002
#define EBADF_ 0x80010009
#define EMFILE_ 0x80010018
#define ENOSPC_ 0x8001001C
#define EEXIST_ 0x80010011
#define KEEP (1536u << 10)                          /* bytes that may be written in all */
typedef struct Kept { struct Kept *next; char *path; u8 *data; u32 size, room; u8 folder, dead, open; } Kept;       /* dead: the one on the disc is hidden */
static Kept *kept; static u32 kept_bytes; int saves_dirty;
static char root[200], game[64], cwd[256];
typedef struct { int used; File *f; Kept *k; u32 at, size; int append, write; s64 async; int has_async; Dir *d; Kept *dk; char *dir; u32 cb, cb_arg; } Fd;
#define FDS 48
static Fd fd[FDS];

/* a path of the program as the path from the root of the memory stick or the disc, without ".." and doubled "/" */
static void clean(const char *p, char *to, int n) {
	char b[512]; const char *c = strchr(p, ':'); int disc = 0;
	if (!strncasecmp(p, "flash0:/font", 12)) snprintf(b, sizeof b, "/=font%s", p + 12);
	else if (c) { disc = !strncasecmp(p, "disc", 4) || !strncasecmp(p, "umd", 3); p = c + 1; if (!strncmp(p, "sce_", 4)) p = ""; snprintf(b, sizeof b, "%s/%s", disc ? "/=" : "", p); }
	else if (*p == '/') snprintf(b, sizeof b, "%s", p); else snprintf(b, sizeof b, "%s/%s", cwd, p);
	char *o = to; *o = 0;
	for (char *s = b; *s; ) {
		while (*s == '/' || *s == '\\') s++; int k = strcspn(s, "/\\"); if (!k) break;
		if (k == 2 && s[0] == '.' && s[1] == '.') { while (o > to && *--o != '/') ; *o = 0; } else if (!(k == 1 && *s == '.')) { if (o + k + 2 > to + n) break; *o++ = '/'; memcpy(o, s, k); o += k; *o = 0; }
		s += k;
	}
	/* wherever a program believes to be installed: it is this folder */
	if (!strncasecmp(to, "/PSP/GAME", 9)) { char *q = to + 9; while (*q >= '0' && *q <= '9') q++; if (*q == '/') { q += 1 + strcspn(q + 1, "/"); snprintf(b, sizeof b, "%s", q); snprintf(to, n, "/PSP/GAME/%s%s", game, b); } }
}
static int disc_path(const char *v, char *to, int n) {          /* 0: it can only be in memory */
	char mine[100]; int k = snprintf(mine, sizeof mine, "/PSP/GAME/%s", game);
	if (!strncmp(v, "/=font", 6)) {                 /* our own fonts, see font/pgf.py, or those of the player. Without his there are none for Japanese and Korean: better one with other letters than none */
		const char *q = v + 6; snprintf(to, n, "%s%s", plat_fonts, q); if (!strcasecmp(q, "/jpn0.pgf") || !strcasecmp(q, "/kr0.pgf")) {
			static s8 there[2]; s8 *t = &there[q[1] == 'k' || q[1] == 'K']; if (!*t) { File *f = file_open(to); *t = f ? 1 : -1; if (f) file_close(f); } if (*t < 0) snprintf(to, n, "%s/LTN0.PGF", plat_fonts);
		}
		return 1;
	}
	if (!strncmp(v, "/=", 2)) { snprintf(to, n, "%s%s", root, v + 2); return 1; }
	if (!strncasecmp(v, mine, k) && (!v[k] || v[k] == '/')) { snprintf(to, n, "%s%s", root, v + k); return 1; }
	if (!strncasecmp(v, "/PSP/", 5) || !strcasecmp(v, "/PSP")) return 0;
	snprintf(to, n, "%s%s", root, v); return 1;     /* some look for their data in the root of the memory stick */
}
static Kept *kept_find(const char *v) { for (Kept *k = kept; k; k = k->next) if (!strcasecmp(k->path, v)) return k; return NULL; }
static Kept *kept_new(const char *v) { Kept *k = kept_find(v); if (!k) { k = calloc(1, sizeof *k); k->path = strdup(v); k->next = kept; kept = k; } k->dead = 0; return k; }
static int kept_room(Kept *k, u32 n) { if (n <= k->room) return 1; u32 want = n + n / 2 + 256; if (kept_bytes - k->room + want > KEEP) want = n; if (kept_bytes - k->room + want > KEEP) return 0; u8 *d = realloc(k->data, want); if (!d) return 0; memset(d + k->room, 0, want - k->room); kept_bytes += want - k->room; k->data = d; k->room = want; return 1; }
void io_reset(const char *folder, const char *name) {
	for (int i = 3; i < FDS; i++) if (fd[i].used) { if (fd[i].f) file_close(fd[i].f); if (fd[i].d) dir_close(fd[i].d); free(fd[i].dir); } memset(fd, 0, sizeof fd); for (int i = 0; i < 3; i++) fd[i].used = 1;
	if (!folder) return; while (kept) { Kept *k = kept; kept = k->next; free(k->path); free(k->data); free(k); } kept_bytes = 0;
	snprintf(root, sizeof root, "%s", folder); snprintf(game, sizeof game, "%s", name); snprintf(cwd, sizeof cwd, "/PSP/GAME/%s", name);
}
/* everything that was written, in one piece: path, 0, size, kind, bytes */
u32 saves_size(void) { u32 n = 0; for (Kept *k = kept; k; k = k->next) n += strlen(k->path) + 1 + 5 + (k->dead ? 0 : k->size); return n; }
void saves_get(u8 *to) { for (Kept *k = kept; k; k = k->next) { u32 n = k->dead ? 0 : k->size; strcpy((char *)to, k->path); to += strlen(k->path) + 1; memcpy(to, &n, 4); to[4] = k->folder | k->dead << 1; memcpy(to + 5, k->data, n); to += 5 + n; } }
void saves_put(const u8 *p, u32 n) { for (const u8 *e = p + n; p < e; ) { const char *v = (const char *)p; u32 l = strnlen(v, e - p); p += l + 1; if (p + 5 > e) return; u32 k; memcpy(&k, p, 4); if (k > (u32)(e - p - 5)) return; Kept *q = kept_new(v); q->folder = p[4] & 1; q->dead = p[4] >> 1 & 1; if (kept_room(q, k)) { memcpy(q->data, p + 5, k); q->size = k; } p += 5 + k; } }

static int fd_new(void) { for (int i = 3; i < FDS; i++) if (!fd[i].used) { memset(&fd[i], 0, sizeof *fd); fd[i].used = 1; return i; } return -1; }
static Fd *fd_get(u32 i) { return i < FDS && fd[i].used ? &fd[i] : NULL; }
static u32 open_(const char *p, u32 flags) {
	char v[300], d[520]; clean(p, v, sizeof v); int i = fd_new(); if (i < 0) return EMFILE_; Fd *q = &fd[i]; Kept *k = kept_find(v); int there = disc_path(v, d, sizeof d);
	if (flags & 2) {
		if (k && k->folder) { q->used = 0; return ENOENT_; }
		if (flags & 0x800 && flags & 0x200 && ((k && !k->dead))) { q->used = 0; return EEXIST_; }
		if (!k || k->dead) {
			File *f = !k && there && !(flags & 0x400) ? file_open(d) : NULL; if (!f && !(flags & 0x200)) { q->used = 0; return ENOENT_; }
			k = kept_new(v); k->size = 0; if (f) { u32 n = file_size(f); if (!kept_room(k, n)) { file_close(f); k->dead = 1; q->used = 0; return ENOSPC_; } k->size = file_read(f, k->data, n); file_close(f); }
			saves_dirty = 1;
		}
		if (flags & 0x400) { k->size = 0; saves_dirty = 1; } q->k = k; q->write = 1; q->append = flags & 0x100; return i;
	}
	if (k) { if (k->dead || k->folder) { q->used = 0; return ENOENT_; } q->k = k; return i; }
	q->f = there ? file_open(d) : NULL; if (!q->f) { q->used = 0; return ENOENT_; } q->size = file_size(q->f); return i;
}
static u32 size_of(Fd *q) { return q->k ? q->k->size : q->size; }
static s32 read_(Fd *q, u32 to, u32 n) {
	u32 s = size_of(q); if (q->at >= s || !n) return 0; if (n > s - q->at) n = s - q->at;
	if (q->k) memcpy(AT(to), q->k->data + q->at, n); else { int r = file_read(q->f, AT(to), n); if (r < 0) return 0x80010005; n = r; } q->at += n; return n;
}
static s32 write_(Fd *q, u32 from, u32 n) {
	int i = q - fd; if (i == 1 || i == 2) { static char line[200]; static int l; for (u32 k = 0; k < n; k++) { char c = M8(from + k); if (c == '\n' || l == 199) { line[l] = 0; if (l) say("out: %s", line); l = 0; } else if (c != '\r') line[l++] = c; } return n; }
	if (!q->k || !q->write) return EBADF_; if (q->append) q->at = q->k->size; if (!kept_room(q->k, q->at + n)) return ENOSPC_;
	memcpy(q->k->data + q->at, AT(from), n); q->at += n; if (q->at > q->k->size) q->k->size = q->at; saves_dirty = 1; return n;
}
static s64 seek_(Fd *q, s64 o, int how) { s64 n = o + (how == 1 ? q->at : how == 2 ? size_of(q) : 0); if (n < 0) return (s32)0x80010016; q->at = n; if (q->f) file_seek(q->f, n); return n; }
static u32 close_(u32 i) { Fd *q = fd_get(i); if (!q || i < 3) return EBADF_; if (q->f) file_close(q->f); if (q->d) dir_close(q->d); free(q->dir); q->used = 0; return 0; }
#define FD Fd *q = fd_get(A0); if (!q) RET(EBADF_)
static void h_sceIoOpen(void) { u32 r = open_(str(A0), A1); if (r == ENOENT_) say("not there: %s", str(A0)); RET(r); }
static void h_sceIoClose(void) { RET(close_(A0)); }
static void h_sceIoRead(void) { FD; cpu.r[2] = read_(q, A1, A2); ge_written(A1, A2); }
static void h_sceIoWrite(void) { FD; RET(write_(q, A1, A2)); }
static void h_sceIoLseek(void) { FD; RET64(seek_(q, (s64)(A2 | (u64)A3 << 32), A4)); }
static void h_sceIoLseek32(void) { FD; RET(seek_(q, (s32)A1, A2)); }
/* the same without waiting: done at once, the result is asked for later */
static void later(Fd *q, s64 r) { q->async = r; q->has_async = 1; if (q->cb) callback_notify(q->cb, q->cb_arg); RET(0); }
static void h_sceIoOpenAsync(void) { u32 r = open_(str(A0), A1); if ((s32)r < 0) { int i = fd_new(); if (i < 0) RET(r); later(&fd[i], (s32)r); fd[i].at = ~0u; RET(i); } later(&fd[r], r); RET(r); }
static void h_sceIoReadAsync(void) { FD; later(q, read_(q, A1, A2)); ge_written(A1, A2); }
static void h_sceIoWriteAsync(void) { FD; later(q, write_(q, A1, A2)); }
static void h_sceIoLseekAsync(void) { FD; later(q, seek_(q, (s64)(A2 | (u64)A3 << 32), A4)); }
static void h_sceIoLseek32Async(void) { FD; later(q, seek_(q, (s32)A1, A2)); }
static void h_sceIoCloseAsync(void) { FD; if (q->f) { file_close(q->f); q->f = NULL; } q->at = ~0u; later(q, 0); }
static u32 async_result(Fd *q, u32 to) { if (!q->has_async) return 0x8002032A; M32(to) = q->async; M32(to + 4) = q->async >> 32; q->has_async = 0; if (q->at == ~0u && !q->f) close_(q - fd); return 0; }
static void h_sceIoWaitAsync(void) { FD; RET(async_result(q, A1)); }
static void h_sceIoWaitAsyncCB(void) { FD; RET(async_result(q, A1)); }
static void h_sceIoPollAsync(void) { FD; RET(async_result(q, A1)); }
static void h_sceIoGetAsyncStat(void) { FD; RET(async_result(q, A2)); }
static void h_sceIoSetAsyncCallback(void) { FD; q->cb = A1; q->cb_arg = A2; RET(0); }
static void h_sceIoChangeAsyncPriority(void) { RET(0); }
static void h_sceIoCancel(void) { RET(0); }
static void stat_(u32 at, int folder, u32 size) {
	u32 *p = AT(at); memset(p, 0, 88); p[0] = folder ? 0x11FF : 0x21FF; p[1] = folder ? 0x10 : 0x20; p[2] = size; static const u16 day[8] = { 2008, 1, 1, 12, 0, 0, 0, 0 }; for (int i = 0; i < 3; i++) memcpy(p + 4 + i * 4, day, 16);
}
static int is_there(const char *v, int *folder, u32 *size) {
	Kept *k = kept_find(v); if (k) { *folder = k->folder; *size = k->size; return !k->dead; }
	char d[520]; if (!*v) { *folder = 1; *size = 0; return 1; } if (!disc_path(v, d, sizeof d)) { *folder = 1; *size = 0; int n = strlen(v); static const char *const usual[] = { "/PSP", "/PSP/GAME", "/PSP/SAVEDATA", "/PSP/MUSIC", "/PSP/PHOTO", "/MUSIC", "/PICTURE", "/VIDEO" }; for (int i = 0; i < 8; i++) if (!strcasecmp(v, usual[i])) return 1;      /* every card has them */
	 for (k = kept; k; k = k->next) if (!strncasecmp(k->path, v, n) && k->path[n] == '/' && !k->dead) return 1; return 0; }
	Dir *e = dir_open(d); if (e) { dir_close(e); *folder = 1; *size = 0; return 1; }
	File *f = file_open(d); if (f) { *folder = 0; *size = file_size(f); file_close(f); return 1; } return 0;
}
static void h_sceIoGetstat(void) { char v[300]; int f; u32 s; clean(str(A0), v, sizeof v); if (!is_there(v, &f, &s)) RET(ENOENT_); stat_(A1, f, s); RET(0); }
static void h_sceIoChstat(void) { RET(0); }
static void h_sceIoRemove(void) { char v[300]; int f; u32 s; clean(str(A0), v, sizeof v); if (!is_there(v, &f, &s) || f) RET(ENOENT_); Kept *k = kept_new(v); k->size = 0; k->dead = 1; saves_dirty = 1; RET(0); }
static void h_sceIoMkdir(void) { char v[300]; int f; u32 s; clean(str(A0), v, sizeof v); if (is_there(v, &f, &s)) RET(EEXIST_); Kept *k = kept_new(v); k->folder = 1; k->size = 0; saves_dirty = 1; RET(0); }
static void h_sceIoRmdir(void) { char v[300]; clean(str(A0), v, sizeof v); Kept *k = kept_find(v); if (!k || !k->folder) RET(ENOENT_); k->dead = 1; saves_dirty = 1; RET(0); }
static void h_sceIoRename(void) {
	char a[300], b[300]; clean(str(A0), a, sizeof a); const char *n = str(A1); if (!strchr(n, '/')) { strcpy(b, a); char *s = strrchr(b, '/'); snprintf(s + 1, 280 - (s - b), "%s", n); } else clean(n, b, sizeof b);
	u32 i = open_(str(A0), 1 | 2); if ((s32)i < 0) RET(i); Kept *k = fd[i].k, *o = kept_find(b); close_(i); if (o == k) RET(0); Kept *t = kept_new(b); if (!kept_room(t, k->size)) RET(ENOSPC_); memcpy(t->data, k->data, k->size); t->size = k->size; t->folder = 0; k->size = 0; k->dead = 1; saves_dirty = 1; RET(0);
}
static void h_sceIoChdir(void) { char v[300]; clean(str(A0), v, sizeof v); snprintf(cwd, sizeof cwd, "%s", v); RET(0); }
static void h_sceIoDopen(void) {
	char v[300], d[520]; int f; u32 s; clean(str(A0), v, sizeof v); if (!is_there(v, &f, &s) || !f) RET(ENOENT_); int i = fd_new(); if (i < 0) RET(EMFILE_);
	fd[i].d = disc_path(v, d, sizeof d) ? dir_open(d) : NULL; fd[i].dir = strdup(v); fd[i].dk = kept; RET(i);
}
static void h_sceIoDread(void) {
	FD; if (!q->dir) RET(EBADF_); const char *n = NULL; int folder = 0; unsigned size = 0; char v[600];
	if (q->at < 2) { n = q->at++ ? ".." : "."; folder = 1; }
	while (!n && q->d) { n = dir_next(q->d, &folder, &size); if (!n) { dir_close(q->d); q->d = NULL; break; } if (*n == '.') { n = NULL; continue; } snprintf(v, sizeof v, "%s/%s", q->dir, n); if (kept_find(v)) n = NULL; }
	for (int l = strlen(q->dir); !n && q->dk; q->dk = q->dk->next) { Kept *k = q->dk; if (!k->dead && !strncasecmp(k->path, q->dir, l) && k->path[l] == '/' && !strchr(k->path + l + 1, '/')) { n = k->path + l + 1; folder = k->folder; size = k->size; q->dk = k->next; break; } }
	if (!n) RET(0); stat_(A1, folder, size); snprintf(AT(A1 + 88), 256, "%s", n); RET(1);
}
static void h_sceIoDclose(void) { RET(close_(A0)); }
static void h_sceIoDevctl(void) {
	u32 k = A1, in = A2, out = A4;
	if (k == 0x02425818 && in && good(M32(in))) { u32 *p = AT(M32(in)); p[0] = 60000; p[1] = (KEEP - kept_bytes) >> 15; p[2] = p[1]; p[3] = 512; p[4] = 64; RET(0); }
	if (k == 0x02025806 && out) { M32(out) = 1; RET(0); } if (k == 0x02425823 && out) { M32(out) = 1; RET(0); } if (k == 0x02415821 && in) { callback_notify(M32(in), 1); RET(0); }
	RET(0);
}
static void h_sceIoIoctl(void) { RET(0); }
static void h_sceIoAssign(void) { RET(0); }
static void h_sceIoUnassign(void) { RET(0); }
static void h_sceIoSync(void) { RET(0); }
static void h_sceIoGetDevType(void) { RET(0x10); }
static void h_sceKernelStdin(void) { RET(0); }
static void h_sceKernelStdout(void) { RET(1); }
static void h_sceKernelStderr(void) { RET(2); }

/* ---- saved games: the dialogue of the system, without a dialogue */
int save_file(const char *dir, const char *name, int write, u32 at, u32 *n, u32 most) {
	char p[200]; snprintf(p, sizeof p, "ms0:/PSP/SAVEDATA/%s/%s", dir, name); u32 i = open_(p, write ? 0x602 : 1); if ((s32)i < 0) return -1;
	s32 r = write ? write_(&fd[i], at, *n) : read_(&fd[i], at, most); close_(i); if (r < 0) return -1; *n = r; return 0;
}
int save_any(const char *dir) { char p[200]; int l = snprintf(p, sizeof p, "/PSP/SAVEDATA/%s/", dir); for (Kept *k = kept; k; k = k->next) if (!k->dead && !strncasecmp(k->path, p, l)) return 1; return 0; }
const Call io_calls[] = {
	CALL(sceIoOpen), CALL(sceIoClose), CALL(sceIoRead), CALL(sceIoWrite), CALL(sceIoLseek), CALL(sceIoLseek32), CALL(sceIoOpenAsync), CALL(sceIoReadAsync), CALL(sceIoWriteAsync), CALL(sceIoLseekAsync), CALL(sceIoLseek32Async), CALL(sceIoCloseAsync), CALL(sceIoWaitAsync), CALL(sceIoWaitAsyncCB), CALL(sceIoPollAsync), CALL(sceIoGetAsyncStat), CALL(sceIoSetAsyncCallback), CALL(sceIoChangeAsyncPriority), CALL(sceIoCancel),
	CALL(sceIoGetstat), CALL(sceIoChstat), CALL(sceIoRemove), CALL(sceIoMkdir), CALL(sceIoRmdir), CALL(sceIoRename), CALL(sceIoChdir), CALL(sceIoDopen), CALL(sceIoDread), CALL(sceIoDclose), CALL(sceIoDevctl), CALL(sceIoIoctl), CALL(sceIoAssign), CALL(sceIoUnassign), CALL(sceIoSync), CALL(sceIoGetDevType),
	CALL(sceKernelStdin), CALL(sceKernelStdout), CALL(sceKernelStderr), { NULL }
};
