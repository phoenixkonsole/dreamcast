/* Models that are small on the screen, part of ge.c. Only for programs whose models are known to stay as they are (own.c turns it on).
 * A PSP draws karts and trees far away with all their triangles; more than half of all corners can be in things smaller than 40 points. What is
 * drawn in one go gets a ball around it at first sight. Out of the picture: nothing is drawn. Small: a version with fewer corners is made
 * once, all corners in a cell of a grid become one, and is drawn from then on.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define MODELS 512
#define LEVELS 3
typedef struct { u32 vaddr, iaddr, check; u16 corners, words; s16 x, y, z; u16 r, low[LEVELS], grid; u32 when; } Model;      /* low: where in the pool, in 16 bytes; 0: not made yet, 0xFFFF: not worth it */
typedef struct { s16 u, v; u32 c; s16 x, y, z, w; } Mv;
typedef struct { u16 words, corners, verts, pad; } Low;     /* then the words, the indices and, at 16 bytes, the corners */
static Model *model; static u8 *low_pool; static u32 low_end;
static const u8 grids[LEVELS] = { 2, 4, 7 }; static const float sizes[LEVELS] = { 11, 26, 52 };
#define LOW_TRIS 400
#define LOW_VERTS 250
#define SIDE 8                                      /* cells in each direction at most */
/* what low_make() works with. It is behind the pool: only a program with such models needs room for it */
static struct Work { Mv vert[LOW_VERTS]; s32 away[LOW_VERTS]; u32 tkey[LOW_TRIS]; s16 edge_first[LOW_VERTS], edge_next[LOW_TRIS * 3], cell_no[SIDE * SIDE * SIDE], chain[LOW_VERTS], first[LOW_VERTS];
	u16 list[124], seen[256], seen_q[256], from[LOW_VERTS], uvkey[LOW_VERTS], out[LOW_TRIS * 3], word[LOW_TRIS]; u8 tri[LOW_TRIS][3], used[LOW_TRIS], strip[124], best[124], vcell[LOW_VERTS]; } *low_work;
static u32 pool_size, pool_since; static int pool_full;
static int models_start(void) {                     /* as much as there is, up to 224 KB */
	u8 *p = NULL; for (pool_size = 224 * 1024; pool_size >= 64 * 1024; pool_size -= 16 * 1024) {
#ifdef DREAMCAST
		p = memalign(32, MODELS * sizeof(Model) + sizeof(struct Work) + 64 + pool_size + 80 * 1024); if (p) { free(p); p = memalign(32, MODELS * sizeof(Model) + sizeof(struct Work) + 64 + pool_size); }      /* and something is left for others */
#else
		p = mmap(NULL, MODELS * sizeof(Model) + sizeof(struct Work) + 64 + pool_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0); if (p == MAP_FAILED) p = NULL;
#endif
		if (p) break;
	}
	say("%u KB for models that are far away", (unsigned)(p ? pool_size >> 10 : 0)); if (!p) { ge_models = 0; return 0; } memset(p, 0, MODELS * sizeof(Model)); model = (Model *)p; low_work = (struct Work *)(p + MODELS * sizeof(Model)); low_pool = p + ((MODELS * sizeof(Model) + sizeof(struct Work) + 31) & ~31u); low_end = 16; return 1;
}
static int edge_of(int a, int b, int *x) {          /* a triangle that is not used yet and goes from a to b; x: its third corner */
	for (int i = low_work->edge_first[a]; i >= 0; i = low_work->edge_next[i]) { const u8 *t = low_work->tri[i / 3]; int j = i % 3; if (t[j == 2 ? 0 : j + 1] == b && !low_work->used[i / 3]) { *x = t[j ? j - 1 : 2]; return i / 3; } } return -1;
}
static int low_make(Model *e, const u32 *w, int kind, int level) {
	struct Work *g = low_work; Mv *vert = g->vert; s32 *away = g->away; u32 *tkey = g->tkey; s16 *edge_first = g->edge_first, *edge_next = g->edge_next, *cell_no = g->cell_no, *chain = g->chain, *first = g->first;
	u16 *list_ = g->list, *seen = g->seen, *seen_q = g->seen_q, *from = g->from, *uvkey = g->uvkey, *out = g->out, *word = g->word; u8 (*tri)[3] = g->tri, *used = g->used, *strip = g->strip, *best = g->best, *vcell = g->vcell;
	int cells = 0, verts = 0, tris = 0, step = e->grid / grids[level] + 1, half = e->grid / 2 + 2; const Mv *v = (const Mv *)AT(e->vaddr); const u16 *ix = (const u16 *)AT(e->iaddr); float per = 1.0f / step;
	memset(cell_no, -1, sizeof g->cell_no); memset(seen, 255, sizeof g->seen);
	for (int k = 0; k < e->words; k++) {
		int n = w[k] & 0xFFFF, a0 = 0, a1 = 0; for (int i = 0; i < n; i++) {
			int q, id = ix[i], h = id & 255; if (seen[h] == id && id != 65535) q = seen_q[h]; else {
				const Mv *p = &v[id]; int x = p->x - e->x, y = p->y - e->y, z = p->z - e->z, cx = (int)((x + half) * per), cy = (int)((y + half) * per), cz = (int)((z + half) * per); if (cx >= SIDE) cx = SIDE - 1; if (cy >= SIDE) cy = SIDE - 1; if (cz >= SIDE) cz = SIDE - 1;
				s16 *no = &cell_no[(cx * SIDE + cy) * SIDE + cz]; int c = *no; if (c < 0) { if (cells == LOW_VERTS) return 0; *no = c = cells++; away[c] = -1; first[c] = -1; } x >>= 1; y >>= 1; z >>= 1; s32 d = (x * x >> 2) + (y * y >> 2) + (z * z >> 2); if (d > away[c]) { away[c] = d; from[c] = id; }
				int uk = ((u16)p->u >> 12) << 4 | (u16)p->v >> 12; for (q = first[c]; q >= 0 && uvkey[q] != uk; q = chain[q]); if (q < 0) { if (verts == LOW_VERTS) return 0; q = verts++; uvkey[q] = uk; chain[q] = first[c]; first[c] = q; vcell[q] = c; vert[q] = *p; } seen[h] = id; seen_q[h] = q;
			}
			int s = kind == 3 ? i % 3 : i < 2 ? i : 2, a = a0, b = a1; if (s == 0) { a0 = q; continue; } if (s == 1) { a1 = q; continue; } if (kind != 3) { a0 = a1; a1 = q; if (i & 1) { int t = a; a = b; b = t; } }
			u32 ca = vcell[a], cb = vcell[b], cq = vcell[q]; if (ca == cb || cb == cq || ca == cq) continue; u32 key = ca < cb && ca < cq ? ca << 16 | cb << 8 | cq : cb < cq ? cb << 16 | cq << 8 | ca : cq << 16 | ca << 8 | cb; int j = 0; while (j < tris && tkey[j] != key) j++; if (j < tris) continue;
			if (tris == LOW_TRIS) return 0; tkey[tris] = key; tri[tris][0] = a; tri[tris][1] = b; tri[tris][2] = q; tris++;
		}
		ix += n;
	}
	for (int i = 0; i < verts; i++) { const Mv *p = &v[from[vcell[i]]]; vert[i].x = p->x; vert[i].y = p->y; vert[i].z = p->z; }
	memset(edge_first, -1, verts * 2); for (int i = tris * 3 - 1; i >= 0; i--) { int a = tri[i / 3][i % 3]; edge_next[i] = edge_first[a]; edge_first[a] = i; }
	memset(used, 0, tris); int words = 0, m = 0; for (int t = 0; t < tris; t++) {
		if (used[t]) continue; int most = 0; used[t] = 1; for (int o = 0; o < 3; o++) {
			int l = 3, k = 0, x, i; strip[0] = tri[t][o]; strip[1] = tri[t][(o + 1) % 3]; strip[2] = tri[t][(o + 2) % 3];
			while (l < 120 && (i = l & 1 ? edge_of(strip[l - 1], strip[l - 2], &x) : edge_of(strip[l - 2], strip[l - 1], &x)) >= 0) { used[i] = 1; list_[++k] = i; strip[l++] = x; }
			for (int j = 1; j <= k; j++) used[list_[j]] = 0; if (l > most) { most = l; memcpy(best, strip, l); }
		}
		for (int l = 3, x; l < most; l++) used[l & 1 ? edge_of(best[l - 1], best[l - 2], &x) : edge_of(best[l - 2], best[l - 1], &x)] = 1;
		for (int l = 0; l < most; l++) out[m++] = best[l]; word[words++] = most;
	}
	if (m * 4 > e->corners * 3) return 0;
	u32 head = sizeof(Low) + words * 4 + m * 2, size = ((head + 15) & ~15u) + verts * 16; if (size > 32768) return 0; if (low_end + size > pool_size) { if (vcount - pool_since < 900) { pool_full = 1; return 0; } pool_since = vcount; for (int i = 0; i < MODELS; i++) for (int j = 0; j < LEVELS; j++) if (model[i].low[j] != 0xFFFF) model[i].low[j] = 0; low_end = 16; ready_none(); }
	Low *l = (Low *)(low_pool + low_end); l->words = words; l->corners = m; l->verts = verts; u32 *lw = (u32 *)(l + 1); for (int i = 0; i < words; i++) lw[i] = 0x04040000 | word[i]; memcpy(lw + words, out, m * 2); memcpy((u8 *)l + ((head + 15) & ~15u), vert, verts * 16);
	e->low[level] = low_end >> 4; low_end += size; return 1;
}
static void run_of(const u32 *w, u32 k) { for (u32 i = 0; i < k; ) { u32 d = fast_strips(w + i, k - i); if (!d) { u32 n = w[i] & 0xFFFF; if (n >= 3) fast_strip(n); st.iaddr += n * 2; d = 1; } i += d; } }
/* w: this command and what follows it, n: how many there may be. How many were done; st.iaddr stands behind them then */
static u32 model_draw(const u32 *w, u32 n) {
	if (vf.t != 2 || vf.p != 2 || vf.c != 7 || vf.n || vf.i != 2 || soft.on || fast_post || fast.lift || (!model && !models_start())) return 0;
	int kind = *w >> 16 & 7; u32 k = 0, m = 0; if (kind == 3) { m = *w & 0xFFFF; k = 1; } else for (; k < n && w[k] >> 16 == 0x0404; k++) m += w[k] & 0xFFFF; if (m < 24 || m > 6000 || k > 2000) return 0;
	u32 ia = st.iaddr, va = st.vaddr; const u16 *ix = (const u16 *)AT(ia); if (!good(ia + m * 2)) return 0; const Mv *v = (const Mv *)AT(va); const u32 *p = (const u32 *)&v[ix[0]], *q = (const u32 *)&v[ix[m >> 1]], *o = (const u32 *)&v[ix[m - 1]];
	u32 check = (p[2] ^ p[0]) * 3 + (p[3] ^ q[2]) * 5 + (q[0] ^ q[3]) * 7 + (o[2] ^ o[0]) * 11 + o[3] + ix[2] * 77777; Model *e = NULL, *old = NULL; u32 at = (ia >> 1) ^ (ia >> 11) ^ (va >> 5) ^ m * 37;
	for (int i = 0; i < 6; i++) { Model *t = &model[(at + i) & (MODELS - 1)]; if (t->iaddr == ia && t->vaddr == va && t->corners == m && t->check == check && t->words == k) { e = t; break; } if (!old || t->when < old->when) old = t; }
	if (!e) {
		e = old;
		int a[3] = { 32767, 32767, 32767 }, b[3] = { -32768, -32768, -32768 }; for (u32 i = 0; i < m; i++) { const s16 *s = &v[ix[i]].x; for (int j = 0; j < 3; j++) { int x = s[j]; if (x < a[j]) a[j] = x; if (x > b[j]) b[j] = x; } }
		memset(e, 0, sizeof *e); e->iaddr = ia; e->vaddr = va; e->corners = m; e->words = k; e->check = check; e->x = (a[0] + b[0]) >> 1; e->y = (a[1] + b[1]) >> 1; e->z = (a[2] + b[2]) >> 1;
		float r = 0; for (u32 i = 0; i < m; i++) { const Mv *s = &v[ix[i]]; float x = s->x - e->x, y = s->y - e->y, z = s->z - e->z, d = x * x + y * y + z * z; if (d > r) r = d; } r = sqrtf(r) + 2; e->r = r; int g = b[0] - a[0]; if (b[1] - a[1] > g) g = b[1] - a[1]; if (b[2] - a[2] > g) g = b[2] - a[2]; e->grid = g;
	}
	e->when = frame_no; {
		float (*c)[4] = fast.m, x = e->x, y = e->y, z = e->z, r = e->r, W = c[0][3] * x + c[1][3] * y + c[2][3] * z + c[3][3], X = c[0][0] * x + c[1][0] * y + c[2][0] * z + c[3][0], Y = c[0][1] * x + c[1][1] * y + c[2][1] * z + c[3][1];
#define EDGE(P, row, at, sign) { float i = sign * (c[0][row] - at * c[0][3]), j = sign * (c[1][row] - at * c[1][3]), l = sign * (c[2][row] - at * c[2][3]), d = sign * (P - at * W); if (d < 0 && d * d > r * r * (i * i + j * j + l * l)) goto done; }
		EDGE(X, 0, out_x0, 1) EDGE(X, 0, out_x1, -1) EDGE(Y, 1, out_y0, 1) EDGE(Y, 1, out_y1, -1)
#undef EDGE
		if (W > 0) {
			float i = c[0][0] - vx * c[0][3], j = c[1][0] - vx * c[1][3], l = c[2][0] - vx * c[2][3], size = (float)e->grid * e->grid * (i * i + j * j + l * l), to = W * W;      /* both squared */
			for (int q = 0; q < LEVELS; q++) if (size < sizes[q] * sizes[q] * to) {
				if (!e->low[q]) { if (made >= 16 || (pool_full && vcount - pool_since < 900)) break; made++; pool_full = 0; if (!low_make(e, w, kind, q)) { if (pool_full) break; e->low[q] = 0xFFFF; } } if (e->low[q] == 0xFFFF) continue;
				const Low *h = (const Low *)(low_pool + e->low[q] * 16); const u32 *lw = (const u32 *)(h + 1); st.vaddr = (u32)(uintptr_t)low_pool + e->low[q] * 16 + ((sizeof(Low) + h->words * 4 + h->corners * 2 + 15) & ~15u); st.iaddr = (u32)(uintptr_t)(lw + h->words); run_of(lw, h->words); st.vaddr = va; goto done;
			}
		}
	}
	if (kind == 3) fast_triangles(m); else run_of(w, k);
done:
	st.iaddr = ia + m * 2; return k;
}
