/* Tiles of a Neo Geo cartridge for creator/neogeo.py: from the order of the C ROMs to that of the PowerVR, packed in blocks of 32 tiles
 * in the format of LZ4 blocks. Large cartridges: in rows, with lengths and distances in Huffman codes that are the same for all blocks
 * (neogeo/sys/small.c unpacks them), which needs about half the room but more time. Built without any library:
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

/* ---- the small form */
enum { LENS = 26, FAR = 24, SIGNS = 256 + LENS, CODES = SIGNS + FAR, TRIES = 48, KEPT = 16 };
u8 codes[CODES];                                    /* bits of each code: bytes, lengths, distances */
static int count[CODES]; static u16 code[CODES];
static u16 steps[BLOCK], way[BLOCK];                /* length, distance */
static int top(unsigned v) { return 31 - __builtin_clz(v); }
static int len_class(int n, int *more) { int v = n - 2; if (v < 8) { *more = 0; return v; } int b = top(v); *more = b - 1; return 8 + (b - 3) * 2 + (v >> (b - 1) & 1); }
static int far_class(int d, int *more) { int v = d - 1; if (v < 4) { *more = 0; return v; } int b = top(v); *more = b - 1; return 4 + (b - 2) * 2 + (v >> (b - 1) & 1); }
/* the points of a tile in rows, two in a byte, the left one in the lower half */
static int rows(const u8 *p, u8 *to) {
	int any = 0;
	for (int y = 0; y < 16; y++) for (int h = 0; h < 2; h++) {
		const u8 *q = p + (h ? 0 : 64) + y * 4;
		for (int x = 0; x < 8; x += 2) { int v = 0; for (int k = 0; k < 2; k++) v |= ((q[0] >> (x + k) & 1) | (q[2] >> (x + k) & 1) << 1 | (q[1] >> (x + k) & 1) << 2 | (q[3] >> (x + k) & 1) << 3) << k * 4; *to++ = v; any |= v; }
	}
	return !any;
}
/* codes for one alphabet out of count, none longer than most bits */
static void lengths(int from, int n, int most) {
	static int f[2 * SIGNS], g[2 * SIGNS], up[2 * SIGNS]; static u8 open[2 * SIGNS];
	for (int i = 0; i < n; i++) f[i] = count[from + i] + 1;
	for (;;) {
		int k = n, longest = 0; for (int i = 0; i < n; i++) { g[i] = f[i]; open[i] = 1; }
		for (int left = n; left > 1; left--) {
			int a = -1, b = -1; for (int i = 0; i < k; i++) if (open[i]) { if (a < 0 || g[i] < g[a]) { b = a; a = i; } else if (b < 0 || g[i] < g[b]) b = i; }
			open[a] = open[b] = 0; open[k] = 1; g[k] = g[a] + g[b]; up[a] = up[b] = k++;
		}
		for (int i = 0; i < n; i++) { int d = 0; for (int j = i; j != k - 1; j = up[j]) d++; codes[from + i] = d < 255 ? d : 255; if (d > longest) longest = d; }
		if (longest <= most) break;
		for (int i = 0; i < n; i++) f[i] = f[i] / 2 + 1;
	}
	unsigned c = 0; for (int k = 1; k <= most; k++, c <<= 1) for (int i = 0; i < n; i++) if (codes[from + i] == k) { unsigned r = 0; for (int b = 0; b < k; b++) r |= (c >> b & 1) << (k - 1 - b); code[from + i] = r; c++; }
}
/* first: nothing is known yet; otherwise codes for what learn() has seen */
void plan(int first) {
	if (first) { for (int i = 0; i < CODES; i++) count[i] = i < 256 ? 1 : i < SIGNS ? 4 : 1; }
	lengths(0, SIGNS, 11); lengths(SIGNS, FAR, 8); for (int i = 0; i < CODES; i++) count[i] = 0;
}
/* the cheapest way through a block with these codes */
static int parse(const u8 *s) {
	static int first[65536], cost[BLOCK + 1], far_cost[BLOCK]; static u16 len_cost[BLOCK + 1], before[BLOCK], n_found[BLOCK], f_len[BLOCK][KEPT], f_far[BLOCK][KEPT];
	for (int i = 2, m; i <= BLOCK; i++) { int c = len_class(i, &m); len_cost[i] = codes[256 + c] + m; }
	for (int i = 1, m; i < BLOCK; i++) { int c = far_class(i, &m); far_cost[i] = codes[SIGNS + c] + m; }
	for (int i = 0; i < BLOCK - 1; i++) first[s[i] | s[i + 1] << 8] = -1;
	for (int i = 0; i < BLOCK; i++) {
		n_found[i] = 0; if (i == BLOCK - 1) break;
		int h = s[i] | s[i + 1] << 8, best = 1, m = first[h];
		for (int n = 0; m >= 0 && n < TRIES; m = before[m] == 0xFFFF ? -1 : before[m], n++) {
			if (i + best < BLOCK && s[m + best] != s[i + best]) continue;
			int k = 2; while (i + k < BLOCK && s[m + k] == s[i + k]) k++;
			if (k > best && n_found[i] < KEPT) { best = k; f_far[i][n_found[i]] = i - m; f_len[i][n_found[i]++] = k; }
			if (i + k == BLOCK) break;
		}
		before[i] = first[h] < 0 ? 0xFFFF : first[h]; first[h] = i;
	}
	cost[BLOCK] = 0;
	for (int i = BLOCK - 1; i >= 0; i--) {
		int c = cost[i + 1] + codes[s[i]], l = 0, d = 0, k = 2;
		for (int q = 0; q < n_found[i]; q++) {
			int most = f_len[i][q], f = far_cost[f_far[i][q]];
			for (; k <= most; k++) { if (k > 40) k = most; int x = cost[i + k] + len_cost[k] + f; if (x < c) { c = x; l = k; d = f_far[i][q]; } }
		}
		cost[i] = c; steps[i] = l; way[i] = d;
	}
	return (cost[0] + 7) / 8;
}
static u8 flat[BLOCK];
static int block_rows(const u8 *p) { int none = 1; for (int t = 0; t < 32; t++) none &= rows(p + t * 128, flat + t * 128); return none; }
void learn(int n) {
	for (int b = 0, m; b < n; b++) {
		if (block_rows(in + b * BLOCK)) continue; parse(flat);
		for (int i = 0; i < BLOCK; ) if (steps[i]) { count[256 + len_class(steps[i], &m)]++; count[SIGNS + far_class(way[i], &m)]++; i += steps[i]; } else count[flat[i++]]++;
	}
}
static u8 *put_at; static unsigned put_bits; static int put_have;
static void put(unsigned v, int n) { put_bits |= v << put_have; put_have += n; while (put_have >= 8) { *put_at++ = put_bits; put_bits >>= 8; put_have -= 8; } }
/* like blocks() */
void small_blocks(int n) {
	for (int b = 0, m; b < n; b++) {
		u8 *to = out + b * BLOCK; for (int i = 0; i < 4; i++) empty[b * 4 + i] = 0;
		for (int t = 0; t < 32; t++) if (rows(in + b * BLOCK + t * 128, flat + t * 128)) empty[b * 4 + t / 8] |= 1 << (t & 7);
		if ((empty[b * 4] & empty[b * 4 + 1] & empty[b * 4 + 2] & empty[b * 4 + 3]) == 255) { size[b] = 0; continue; }
		if (parse(flat) > BLOCK - 256) { for (int t = 0; t < 32; t++) tile(in + b * BLOCK + t * 128, to + t * 128); size[b] = BLOCK; continue; }
		put_at = to; put_bits = 0; put_have = 0;
		for (int i = 0; i < BLOCK; ) {
			if (!steps[i]) { put(code[flat[i]], codes[flat[i]]); i++; continue; }
			int c = len_class(steps[i], &m); put(code[256 + c], codes[256 + c]); put((steps[i] - 2) & ((1 << m) - 1), m);
			c = far_class(way[i], &m); put(code[SIGNS + c], codes[SIGNS + c]); put((way[i] - 1) & ((1 << m) - 1), m); i += steps[i];
		}
		if (put_have) *put_at++ = put_bits; size[b] = put_at - to;
	}
}
