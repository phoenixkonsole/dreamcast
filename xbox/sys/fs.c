/* Files: the disc of the Xbox (XDVDFS), and the partitions of its hard disk, which are kept in memory.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <strings.h>
#include "krnl.h"

/* ---- the disc. A folder is a tree: every entry has the places of a smaller and a larger name */
static u32 root_at, root_size;
static u8 sector[2048] __attribute__((aligned(32))); static u32 sector_no = ~0u;
static int bytes(u64 at, void *to, u32 n) {         /* a few, in one or two sectors */
	u8 *d = to;
	while (n) {
		u32 s = at >> 11, o = at & 2047, k = 2048 - o < n ? 2048 - o : n;
		if (s != sector_no) { sector_no = ~0u; if (disc_read((u64)s << 11, sector, 2048)) return -1; sector_no = s; }
		memcpy(d, sector + o, k); d += k; at += k; n -= k;
	}
	return 0;
}
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
typedef struct { u32 left, right, start, size; u8 attr, len; char name[256]; } Node;
static int node_at(u32 dir, u32 size, u32 at, Node *n) {
	u8 h[14]; if (at + 14 > size || bytes(((u64)dir << 11) + at, h, 14)) return 0;
	n->left = (h[0] | h[1] << 8) * 4; n->right = (h[2] | h[3] << 8) * 4; n->start = le32(h + 4); n->size = le32(h + 8); n->attr = h[12]; n->len = h[13];
	if (h[0] == 255 && h[1] == 255) return 0;
	if (bytes(((u64)dir << 11) + at + 14, n->name, n->len)) return 0;
	n->name[n->len] = 0; return 1;
}
static int disc_find(const char *p, File *f) {
	u32 dir = root_at, size = root_size; Node n; f->disc = 1; f->node = -1;
	while (*p == '\\') p++;
	if (!*p) { f->kind = AT_DIR; f->start = dir; f->size = size; return AT_DIR; }
	for (;;) {
		int l = strcspn(p, "\\"); u32 at = 0; int c = 1;
		if (!size) return AT_NONE;
		for (int guard = 0; guard < 4096; guard++) {
			if (!node_at(dir, size, at, &n)) return AT_NONE;
			c = strncasecmp(p, n.name, l); if (!c && n.len > l) c = -1;
			if (!c) break;
			at = c < 0 ? n.left : n.right; if (!at) return AT_NONE;
		}
		if (c) return AT_NONE;
		p += l; while (*p == '\\') p++;
		if (!*p) { f->kind = n.attr & 16 ? AT_DIR : AT_FILE; f->start = n.start; f->size = n.size; return f->kind; }
		if (!(n.attr & 16)) return AT_NONE;
		dir = n.start; size = n.size;
	}
}
static int disc_entry(u32 dir, u32 size, int want, Node *n) {     /* the n-th in alphabetical order */
	u32 stack[64]; int sp = 0; u32 at = 0; int go = size != 0;
	while (go || sp) {
		if (go) { if (!node_at(dir, size, at, n) || sp == 64) { go = 0; if (!sp) return 0; continue; } stack[sp++] = at; at = n->left; go = at != 0; continue; }
		if (!node_at(dir, size, stack[--sp], n)) return 0;
		if (!want--) return 1;
		at = n->right; go = at != 0;
	}
	return 0;
}

/* ---- the hard disk */
#define NODES 512
static struct { char *path; u8 *data; u32 size, room; u8 dir; } node[NODES];
static int mem_find(const char *p) { for (int i = 0; i < NODES; i++) if (node[i].path && !strcasecmp(node[i].path, p)) return i; return -1; }
static void clean(const char *p, char *to) { int n = 0; while (*p && n < 511) { if (*p == '\\' && n && to[n - 1] == '\\') { p++; continue; } to[n++] = *p++; } while (n && to[n - 1] == '\\') n--; to[n] = 0; }
static int add(const char *p, int dir) {
	for (int i = 0; i < NODES; i++) if (!node[i].path) { memset(&node[i], 0, sizeof node[i]); node[i].path = strdup(p); node[i].dir = dir; return node[i].path ? i : -1; }
	return -1;
}
#define HD "\\Device\\Harddisk0\\Partition"
int xfs_init(void) {
	u8 h[32]; root_at = root_size = 0; sector_no = ~0u;
	if (!node[0].path) for (int i = 0; i < 8; i++) { char p[40]; snprintf(p, sizeof p, HD "%d", i); int n = add(p, i != 0); if (!i && n >= 0) { File f = { .kind = AT_FILE, .node = n }; xfs_resize(&f, 16384); } }     /* 0 is the whole disk: programs keep a table of their caches at its start */
	add(HD "1\\TDATA", 1); add(HD "1\\UDATA", 1); add(HD "1\\CACHE", 1);
	if (bytes(0x10000, h, 28) || memcmp(h, "MICROSOFT*XBOX*MEDIA", 20)) return -1;
	root_at = le32(h + 20); root_size = le32(h + 24); return 0;
}
int xfs_find(const char *path, File *f) {
	char p[512]; clean(path, p); memset(f, 0, sizeof *f);
	if (!strncasecmp(p, "\\Device\\CdRom0", 14) && (!p[14] || p[14] == '\\')) return disc_find(p + 14, f);
	int i = mem_find(p); if (i < 0) return AT_NONE;
	f->node = i; f->kind = node[i].dir ? AT_DIR : AT_FILE; f->size = node[i].size; return f->kind;
}
int xfs_make(const char *path, File *f, int dir) {
	char p[512]; clean(path, p); memset(f, 0, sizeof *f);
	char *s = strrchr(p, '\\'); if (!s || strncasecmp(p, HD, sizeof HD - 1)) return -1;
	*s = 0; int up = mem_find(p); *s = '\\'; if (up < 0 || !node[up].dir) return -1;
	int i = mem_find(p); if (i < 0) i = add(p, dir); if (i < 0) return -1;
	f->node = i; f->kind = dir ? AT_DIR : AT_FILE; f->size = node[i].size; return 0;
}
int xfs_read(const File *f, u64 at, u32 to, u32 n) {
	u32 size = f->disc ? f->size : node[f->node].size; if (at >= size) return 0; if (n > size - at) n = size - at;
	if (!f->disc) { memcpy(GP(to), node[f->node].data + at, n); return n; }
	u64 from = ((u64)f->start << 11) + at; u32 left = n;
	static u8 big[32768] __attribute__((aligned(32)));
	while (left) {
		u32 o = from & 2047, k;
		if (!o && left >= 2048) { k = left & ~2047u; if (k > sizeof big) k = sizeof big; if (disc_read(from, big, k)) return -1; memcpy(GP(to), big, k); }
		else { k = 2048 - o < left ? 2048 - o : left; if (bytes(from, GP(to), k)) return -1; }
		to += k; from += k; left -= k;
	}
	if (n) mem_came(to - n, n, from - n);
	return n;
}
void xfs_resize(File *f, u32 n) {
	if (f->disc) return;
	__typeof__(&node[0]) d = &node[f->node];
	if (n > d->room) { u32 r = (n + n / 4 + 4095) & ~4095u; u8 *p = realloc(d->data, r); if (!p) return; d->data = p; d->room = r; }
	if (n > d->size) memset(d->data + d->size, 0, n - d->size);
	d->size = n; f->size = n;
}
int xfs_write(File *f, u64 at, u32 from, u32 n) {
	if (!f->disc && f->kind == AT_DIR) return n;     /* a program formats a cache partition itself; here it needs no format */
	if (f->disc || f->kind != AT_FILE || at + n > (8u << 20)) return -1;
	if (at + n > node[f->node].size) xfs_resize(f, at + n);
	if (at + n > node[f->node].size) return -1;
	memcpy(node[f->node].data + at, GP(from), n); return n;
}
void xfs_delete(File *f) { if (f->disc) return; free(node[f->node].path); free(node[f->node].data); memset(&node[f->node], 0, sizeof node[0]); }
int xfs_entry(const File *d, int n, Entry *e) {
	if (d->disc) { static Node x; if (!disc_entry(d->start, d->size, n, &x)) return 0; strcpy(e->name, x.name); e->size = x.size; e->dir = (x.attr & 16) != 0; return 1; }
	const char *p = node[d->node].path; int l = strlen(p);
	for (int i = 0; i < NODES; i++) if (node[i].path && !strncasecmp(node[i].path, p, l) && node[i].path[l] == '\\' && !strchr(node[i].path + l + 1, '\\') && !n--) { snprintf(e->name, sizeof e->name, "%s", node[i].path + l + 1); e->size = node[i].size; e->dir = node[i].dir; return 1; }
	return 0;
}
