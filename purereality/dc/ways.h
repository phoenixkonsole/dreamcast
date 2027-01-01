/* Ways through a level. The engine keeps a finished map of where one can walk; here the ground is felt out where somebody
   wants to go, square by square, and remembered. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
enum { STRIDE = 60, SPOTS = 14000, HEADS = 4096, NOWHERE = 0xffff, TURNS = 24, EDGE_OPEN = 1, EDGE_KNOWN = 16 };
typedef struct { int16_t x, y, z; int8_t dx, dy; uint8_t edge, open; uint16_t next[4], also, from, seen; float g; } Spot;      /* also: the next one in the same drawer; edge: which of the four sides are known, and lead on */
static Spot *spots; static int nspots; static uint16_t *drawer, search_; static struct { float f; uint16_t i; } *pile_; static int npile;
static Actor feeler; static Piece feet_;               /* somebody of the usual size who tries whether there is room */

static int fits_(float x, float y, float *z, float up, float down, float *dx, float *dy) {     /* the ground there, and whether one can stand on it */
    float a[3] = { x, y, *z + up }, b[3] = { x, y, *z - down }; Hit h; ray(a, b, feet_.type, feet_.block, &feeler, &h); if (!h.hit || h.n[2] < .69f) return 0;
    float at[3] = { x, y, h.at[2] + 88 }; Bumps bumps; bumps.n = 0; squeeze(&feeler, at, 45 - 88 + 36, 50, 36, 1, &bumps); *dx = at[0] - x; *dy = at[1] - y; if (*dx * *dx + *dy * *dy > 26 * 26) return 0;
    if (bumps.n) { float was[3] = { at[0], at[1], at[2] }; bumps.n = 0; squeeze(&feeler, at, 45 - 88 + 36, 50, 36, 1, &bumps); float e = at[0] - was[0], f = at[1] - was[1]; if (e * e + f * f > 9) return 0; float c[3] = { was[0], was[1], h.at[2] + 50 }, d[3] = { was[0], was[1], h.at[2] - 50 }; Hit g; ray(c, d, feet_.type, feet_.block, &feeler, &g); if (!g.hit || g.n[2] < .69f) return 0; h.at[2] = g.at[2]; }
    *z = h.at[2]; return 1;
}
static int spotat(int x, int y, float z, float up, float down) {      /* the number of the square near this height, felt out if need be */
    unsigned k = (unsigned)(x * 73 + y * 1021) & (HEADS - 1); int no = -1; for (int i = drawer[k]; i != NOWHERE; i = spots[i].also) if (spots[i].x == x && spots[i].y == y && spots[i].z <= z + up && spots[i].z >= z - down) { if (spots[i].open) return i; no = 1; } if (no >= 0) return -1;
    if (nspots == SPOTS) return -1; Spot *s = &spots[nspots]; memset(s, 0, sizeof *s); float dx = 0, dy = 0, h = z; s->open = fits_((x + .5f) * STRIDE, (y + .5f) * STRIDE, &h, up, down, &dx, &dy);
    s->x = x; s->y = y; s->z = h; s->dx = dx; s->dy = dy; for (int i = 0; i < 4; i++) s->next[i] = NOWHERE; s->also = drawer[k]; drawer[k] = nspots; return s->open ? nspots++ : (nspots++, -1);
}
static void spotpos(int i, float *o) { const Spot *s = &spots[i]; o[0] = (s->x + .5f) * STRIDE + s->dx; o[1] = (s->y + .5f) * STRIDE + s->dy; o[2] = s->z; }
static const int8_t sides_[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
static int beyond(int i, int k) {                       /* the neighbour on side k, or -1 */
    Spot *s = &spots[i]; if (s->edge >> k & 1) return s->next[k] == NOWHERE ? -1 : s->next[k]; s->edge |= 1 << k; int j = spotat(s->x + sides_[k][0], s->y + sides_[k][1], s->z, 48, 55); if (j < 0) return -1;
    float a[3], b[3]; spotpos(i, a); spotpos(j, b); float up = fmaxf(a[2], b[2]) + 55; a[2] = b[2] = up; Hit h; ray(a, b, feet_.type, feet_.block, &feeler, &h); if (!h.hit) { a[2] = b[2] = up + 70; ray(a, b, feet_.type, feet_.block, &feeler, &h); }
    int back = (k + 2) & 3; if (h.hit) { spots[j].edge |= 1 << back; return -1; } s->next[k] = j; spots[j].next[back] = i; spots[j].edge |= 1 << back; return j;
}
static int step8(int i, int k, float *cost) {           /* 0 to 3: the sides, 4 to 7: across the corners, if both ways around are free */
    if (k < 4) { int j = beyond(i, k); if (j < 0) return -1; float d = (float)(spots[j].z - spots[i].z); *cost = 1 + fabsf(d) * .01f; return j; }
    int a = k - 4, b = (a + 1) & 3, p = beyond(i, a), q = beyond(i, b); if (p < 0 || q < 0) return -1; int j = beyond(p, b); if (j < 0 || beyond(q, a) != j) return -1; *cost = 1.42f + fabsf((float)(spots[j].z - spots[i].z)) * .01f; return j;
}
static void pile(float f, int i) { if (npile >= SPOTS * 2) return; int k = npile++; while (k && pile_[(k - 1) / 2].f > f) { pile_[k] = pile_[(k - 1) / 2]; k = (k - 1) / 2; } pile_[k].f = f; pile_[k].i = i; }
static int unpile(void) { int r = pile_[0].i; float f = pile_[--npile].f; int i = pile_[npile].i, k = 0; for (;;) { int c = 2 * k + 1; if (c >= npile) break; if (c + 1 < npile && pile_[c + 1].f < pile_[c].f) c++; if (pile_[c].f >= f) break; pile_[k] = pile_[c]; k = c; } pile_[k].f = f; pile_[k].i = i; return r; }
static float rest_(int i, int to) { float x = abs(spots[i].x - spots[to].x), y = abs(spots[i].y - spots[to].y), z = fabsf((float)(spots[i].z - spots[to].z)); return (x > y ? x + .42f * y : y + .42f * x) + z * .012f; }
static int onfoot(const float *p, float deep) {         /* the square somebody stands on, or one beside it. p: at the ground */
    int x = (int)floorf(p[0] / STRIDE), y = (int)floorf(p[1] / STRIDE), best = spotat(x, y, p[2], 60, deep); if (best >= 0) return best; float least = 1e30f;
    for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) { if ((!i && !j) || (least < 1e29f && (abs(i) == 2 || abs(j) == 2))) continue; int k = spotat(x + i, y + j, p[2], 60, deep); if (k < 0) continue; float q[3]; spotpos(k, q); float d = (q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]); if (d < least) { least = d; best = k; } }
    return best;
}
static int smooth_(int i, int j) {                      /* can one go straight from one square to the other? */
    float a[3], b[3]; spotpos(i, a); spotpos(j, b); float dx = b[0] - a[0], dy = b[1] - a[1]; int n = (int)(fmaxf(fabsf(dx), fabsf(dy)) / (STRIDE * .5f)) + 1, at = i;
    for (int k = 1; k <= n; k++) { int x = (int)floorf((a[0] + dx * k / n) / STRIDE), y = (int)floorf((a[1] + dy * k / n) / STRIDE); for (int turn = 0; turn < 3 && (spots[at].x != x || spots[at].y != y); turn++) { int ex = x - spots[at].x, ey = y - spots[at].y, s = ex && ey ? (ex > 0 ? (ey > 0 ? 4 : 7) : ey > 0 ? 5 : 6) : ex > 0 ? 0 : ex < 0 ? 2 : ey > 0 ? 1 : 3; float c; at = step8(at, s, &c); if (at < 0 || (at != j && (abs(spots[at].dx) > 7 || abs(spots[at].dy) > 7))) return 0; } }
    return at == j || (spots[at].x == spots[j].x && spots[at].y == spots[j].y);
}
/* one search at a time, in small steps */
static struct { int from, to, best, on, count; float least; } quest;
static void ways_forget(void) { if (spots) memset(drawer, 255, HEADS * 2); nspots = 0; }
static int ways_init(void) {
    if (spots) return 1; spots = malloc(SPOTS * sizeof *spots); drawer = malloc(HEADS * 2); pile_ = malloc(SPOTS * 2 * sizeof *pile_); if (!spots || !drawer || !pile_) { free(spots); spots = NULL; return 0; }
    memset(drawer, 255, HEADS * 2); nspots = 0; feeler.root = &feet_; feet_.a = &feeler; feet_.type = 2; feet_.block = ~0u; return 1;
}
static void likethat(const Actor *a) { if (a && a->root) { feet_.type = a->root->type; feet_.block = a->root->block; } }
static int seek(const float *from, const float *to) {   /* 1: begun */
    if (!ways_init()) return 0; if (nspots > SPOTS - 1500) { memset(drawer, 255, HEADS * 2); nspots = 0; }      /* full: forget everything */
    fixed_ = 1; quest.from = onfoot(from, 160); quest.to = onfoot(to, 400); fixed_ = 0; quest.on = 0; if (quest.from < 0 || quest.to < 0) return 0;
    if (!++search_) { for (int i = 0; i < nspots; i++) spots[i].seen = 0; search_ = 1; } npile = 0; spots[quest.from].g = 0; spots[quest.from].from = NOWHERE; spots[quest.from].seen = search_; pile(rest_(quest.from, quest.to), quest.from); quest.best = quest.from; quest.least = rest_(quest.from, quest.to); quest.count = 0; quest.on = 1; return 1;
}
static int seekon(int most, int work) {                 /* 0: not done, 1: found, 2: only near it. most: squares, work: about millionths of a second */
    if (!quest.on) return 2; int until = effort + work, done = 0; fixed_ = 1;
    while (npile) {
        if (!most-- || effort > until) { fixed_ = 0; return 0; } int i = unpile(); if (i == quest.to) { quest.best = i; done = 1; break; } float r = rest_(i, quest.to), g = spots[i].g; if (r < quest.least) { quest.least = r; quest.best = i; } if (++quest.count > 5000) break;
        for (int k = 0; k < 8; k++) { float c; int j = step8(i, k, &c); if (j < 0) continue; Spot *s = &spots[j]; if (s->seen == search_ && s->g <= g + c + 1e-3f) continue; s->seen = search_; s->g = g + c; s->from = i; pile(s->g + rest_(j, quest.to) * 1.05f, j); }
        effort += 25;
    }
    fixed_ = 0; quest.on = 0; return done ? 1 : 2;
}
static int route(float (*o)[3], int most, int plain) {             /* the corners of what was found, without the first */
    static uint16_t all[2048]; int n = 0; for (int i = quest.best; i != NOWHERE && n < 2048; i = spots[i].from) all[n++] = i; int m = 0, at = n - 1; fixed_ = 1;
    while (at > 0 && m < most) { int k = at - 1, far = 1; if (plain) { spotpos(all[k], o[m++]); at = k; continue; } while (k - far >= 0 && far <= 32 && smooth_(all[at], all[k - far])) { k -= far; far *= 2; } while (k > 0 && smooth_(all[at], all[k - 1])) k--; spotpos(all[k], o[m++]); at = k; }
    fixed_ = 0; return m;
}
