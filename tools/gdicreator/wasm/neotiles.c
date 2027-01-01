/* Tiles of a Neo Geo cartridge for creator/neogeo.py: from the order of the C ROMs to that of the PowerVR, packed in blocks of 32 tiles
 * in the format of LZ4 blocks. Built without any library:
 *   clang --target=wasm32 -O3 -nostdlib -Wl,--no-entry -Wl,--export-all -o ../resources/neotiles.wasm neotiles.c
 *
 * (c) 2026 Pascal Papara. GPL v3 or later. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32;
enum { BLOCK = 4096, MOST = 256 };
u8 in[BLOCK * MOST], out[BLOCK * MOST]; int size[MOST]; u8 empty[MOST * 4];
void *memset(void *p, int c, unsigned long n) { u8 *q = p; while (n--) *q++ = c; return p; }
void *memcpy(void *p, const void *s, unsigned long n) { u8 *q = p; const u8 *r = s; while (n--) *q++ = *r++; return p; }

static int spread(int x) { return (x & 1) | (x & 2) << 1 | (x & 4) << 2 | (x & 8) << 3; }
/* a row of 8 points: planes 0, 2, 1, 3; the right half comes first; the lowest bit is on the left */
static int tile(const u8 *p, u8 *to) {
	int any = 0;
	for (int i = 0; i < 128; i++) to[i] = 0;
	for (int h = 0; h < 2; h++) for (int y = 0; y < 16; y++) {
		const u8 *q = p + (h ? 0 : 64) + y * 4;
		for (int x = 0; x < 8; x++) {
			int c = (q[0] >> x & 1) | (q[2] >> x & 1) << 1 | (q[1] >> x & 1) << 2 | (q[3] >> x & 1) << 3, at = spread(y) | spread(h * 8 + x) << 1;
			to[at >> 1] |= at & 1 ? c << 4 : c; any |= c;
		}
	}
	return !any;
}
/* the shortest way through a block, from its end to its beginning */
static u16 head[4096], prev[BLOCK]; static int cost[BLOCK + 1]; static u16 length[BLOCK], distance[BLOCK];
static u16 found[BLOCK][2];
static int pack(const u8 *s, u8 *to) {
	for (int i = 0; i < 4096; i++) head[i] = 0xFFFF;
	static u16 reach[BLOCK][20];                    /* the distance for each length up to 18, the longest one separately */
	for (int i = 0; i < BLOCK; i++) {
		length[i] = 0; for (int k = 0; k < 20; k++) reach[i][k] = 0; found[i][0] = 0;
		if (i > BLOCK - 13) continue;
		u32 h = ((u32)s[i] | s[i + 1] << 8 | s[i + 2] << 16 | (u32)s[i + 3] << 24) * 2654435761u >> 20; int best = 3;
		for (int m = head[h], n = 0; m != 0xFFFF && n < 256; m = prev[m], n++) {
			if (s[m + best] != s[i + best]) continue;
			int k = 0; while (i + k < BLOCK - 5 && s[m + k] == s[i + k]) k++;
			if (k > best) { for (int q = best + 1; q <= k && q < 20; q++) reach[i][q] = i - m; best = k; found[i][0] = k; found[i][1] = i - m; if (i + k >= BLOCK - 5) break; }
		}
		prev[i] = head[h]; head[h] = i;
	}
	cost[BLOCK] = 0;                                /* a literal counts 1 and a match 3, the few long lengths a little more */
	for (int i = BLOCK - 1; i >= 0; i--) {
		int c = cost[i + 1] + 8, l = 0, d = 0, m = found[i][0];
		for (int k = 4; k <= m && k < 19; k++) if (cost[i + k] + 25 < c) { c = cost[i + k] + 25; l = k; d = reach[i][k]; }
		if (m >= 19) { int e = cost[i + m] + 25 + 8 * (1 + (m - 19) / 255); if (e < c) { c = e; l = m; d = found[i][1]; } }
		cost[i] = c; length[i] = l; distance[i] = d;
	}
	u8 *o = to; int from = 0;
	for (int i = 0; ; ) {
		while (i < BLOCK && !length[i]) i++;
		int n = i - from, l = i < BLOCK ? length[i] : 0, k = l ? l - 4 : 0;
		if (o - to + n + 20 > BLOCK) return BLOCK + 1;
		*o++ = (n < 15 ? n : 15) << 4 | (k < 15 ? k : 15);
		if (n >= 15) { int r = n - 15; for (; r >= 255; r -= 255) *o++ = 255; *o++ = r; }
		for (int q = 0; q < n; q++) *o++ = s[from + q];
		if (i >= BLOCK) return o - to;
		*o++ = distance[i]; *o++ = distance[i] >> 8;
		if (k >= 15) { int r = k - 15; for (; r >= 255; r -= 255) *o++ = 255; *o++ = r; }
		i += l; from = i;
	}
}
/* n blocks of in; size[i] bytes at out + i * 4096: 0 for nothing, 4096 as it is */
void blocks(int n) {
	static u8 room[BLOCK];
	for (int b = 0; b < n; b++) {
		int none = 1; for (int i = 0; i < 4; i++) empty[b * 4 + i] = 0;
		for (int t = 0; t < 32; t++) if (tile(in + b * BLOCK + t * 128, room + t * 128)) empty[b * 4 + t / 8] |= 1 << (t & 7); else none = 0;
		if (none) { size[b] = 0; continue; }
		int k = pack(room, out + b * BLOCK); if (k > BLOCK - 256) { memcpy(out + b * BLOCK, room, BLOCK); k = BLOCK; }
		size[b] = k;
	}
}
