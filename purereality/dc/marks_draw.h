/* What makes this city this one: towers and cables of its suspension bridges, and the statue in the harbour. Part of town_draw.h; newyork/marks.py writes them.
   (c) 2026 Pascal Papara, GPL v3 */
typedef struct { float a[2], b[2], deck[2], mid, top, half, side[2], leg[2], gap[2]; uint32_t kind, colour; } Bridge_;
typedef struct { int16_t p[3]; int8_t n[3]; uint8_t c[3]; } Spot_;
static const Bridge_ *bridge_; static int nbridges_, nstatue_; static float statue_at[3]; static struct { const Spot_ *v; const uint16_t *i; int nv, ni; } statue_[3]; static T *statue_p;

static const char *marks_open(const char *path) {       /* they may be missing */
    file_t f = fs_open(path, O_RDONLY); if (f == FILEHND_INVALID) return NULL; int n = fs_total(f); uint8_t *b = memalign(32, n + 32); if (!b) { fs_close(f); return "out of memory"; } int got = fs_read(f, b, n); fs_close(f); if (got != n || n < 24 || memcmp(b, "NYM1", 4)) return "the bridges on the disc are damaged";
    const int32_t *h = (const int32_t *)b; int nb = h[1], ns = h[2], most = 0; if (nb < 0 || nb > 64 || ns < 0 || ns > 3 || 24 + nb * (int)sizeof(Bridge_) > n) return "the bridges on the disc are damaged"; memcpy(statue_at, h + 3, 12); bridge_ = (const Bridge_ *)(b + 24); const uint8_t *p = b + 24 + nb * sizeof(Bridge_);
    for (int k = 0; k < ns; k++) { if (p + 8 > b + n) return "the statue on the disc is damaged"; const int32_t *c = (const int32_t *)p; int nv = c[0], ni = c[1]; if (nv < 0 || ni < 0 || nv > 20000 || ni > 60000 || p + 8 + nv * 12 + ni * 2 > b + n) return "the statue on the disc is damaged"; statue_[k].nv = nv; statue_[k].ni = ni; statue_[k].v = (const Spot_ *)(p + 8); statue_[k].i = (const uint16_t *)(p + 8 + nv * 12); p += (8 + nv * 12 + ni * 2 + 3) & ~3; if (nv > most) most = nv; }
    if (most && !(statue_p = memalign(32, most * sizeof *statue_p))) return "out of memory"; nstatue_ = ns; nbridges_ = nb; return NULL;
}
static void tint_of(uint32_t c, float k, float *t) { t[0] = (c >> 16 & 255) * k / 255; t[1] = (c >> 8 & 255) * k / 255; t[2] = (c & 255) * k / 255; }
/* All of it in units of 2 cm from a place: u is the way along, v across */
static struct { float x, y, u[2]; uint32_t face[4], top; } site;
static void site_at(float x, float y, const float *u, uint32_t colour) {
    site.x = x; site.y = y; site.u[0] = u[0]; site.u[1] = u[1]; square_matrix(x, y); float t[3]; tint_of(colour, night_ ? 1.5f : 1.05f, t); const float n[5][3] = { { u[0], u[1], 0 }, { -u[0], -u[1], 0 }, { -u[1], u[0], 0 }, { u[1], -u[0], 0 }, { 0, 0, 1 } }; for (int i = 0; i < 4; i++) site.face[i] = lit_(n[i], 1, t); site.top = lit_(n[4], 1, t);
}
static void spot_(T *o, float a, float b, float z) { turned(o, (a * site.u[0] - b * site.u[1]) / UNIT, (a * site.u[1] + b * site.u[0]) / UNIT, z / UNIT); }
static void block_(float a0, float a1, float b0, float b1, float z0, float z1) {
    float ex = eye[0] - site.x, ey = eye[1] - site.y, a = ex * site.u[0] + ey * site.u[1], b = -ex * site.u[1] + ey * site.u[0]; T q[4];
    #define SIDE(A, B, C, D, c) do { spot_(&q[0], A, B, z0); spot_(&q[1], A, B, z1); spot_(&q[2], C, D, z0); spot_(&q[3], C, D, z1); wall_(q, 0, 0, 0, 0, c, c); } while (0)
    if (a > a1) SIDE(a1, b0, a1, b1, site.face[0]); if (a < a0) SIDE(a0, b0, a0, b1, site.face[1]); if (b > b1) SIDE(a0, b1, a1, b1, site.face[2]); if (b < b0) SIDE(a0, b0, a1, b0, site.face[3]);
    if (eye[2] > z1 || eye[2] < z0) { float z = eye[2] > z1 ? z1 : z0; uint32_t c = eye[2] > z1 ? site.top : site.face[3]; spot_(&q[0], a0, b0, z); spot_(&q[1], a0, b1, z); spot_(&q[2], a1, b0, z); spot_(&q[3], a1, b1, z); wall_(q, 0, 0, 0, 0, c, c); }
}
static void tower__(const Bridge_ *q, int e, float d) {
    float la = q->leg[0], lb = q->leg[1], h = q->half, top = q->top, deck = q->deck[e];
    if (q->kind == 0) {                                 /* stone: three legs, between them two pointed arches, and one piece below the road and above */
        float in = h - lb, arch = top - 1700, spring = arch - 1100; block_(-la - 150, la + 150, -h - lb - 150, h + lb + 150, -400, deck - 350); for (int i = -1; i < 2; i++) block_(-la, la, i * h - lb * (i ? 1 : .8f), i * h + lb * (i ? 1 : .8f), deck - 350, arch); block_(-la, la, -h - lb, h + lb, arch, top - 250); block_(-la - 90, la + 90, -h - lb - 90, h + lb + 90, top - 250, top);
        if (d < 250000) for (int f = -1; f < 2; f += 2) { float ea = (eye[0] - site.x) * site.u[0] + (eye[1] - site.y) * site.u[1]; if (ea * f < la) continue; uint32_t c = site.face[f < 0]; for (int i = -1; i < 2; i += 2) for (int k = -1; k < 2; k += 2) { float m = i * (h * .5f - lb * .1f), w = (in - lb * .8f) * .5f, x[4] = { 1, .82f, .45f, 0 }, z[4] = { 0, .5f, .84f, 1 }; for (int j = 0; j < 3; j++) { T o[4]; spot_(&o[0], f * la, m + k * w * x[j], spring + (arch - spring) * z[j]); spot_(&o[1], f * la, m + k * w, spring + (arch - spring) * z[j]); spot_(&o[2], f * la, m + k * w * x[j + 1], spring + (arch - spring) * z[j + 1]); spot_(&o[3], f * la, m + k * w, spring + (arch - spring) * z[j + 1]); wall_(o, 0, 0, 0, 0, c, c); } } }
        return;
    }
    block_(-la - 300, la + 300, -h - lb - 300, h + lb + 300, -400, 500); for (int i = -1; i < 2; i += 2) block_(-la, la, i * h - lb, i * h + lb, 500, top); float bar = (top - deck) * .07f; if (bar < 300) bar = 300;
    block_(-la * .7f, la * .7f, -h, h, deck - 900, deck - 350); block_(-la * .7f, la * .7f, -h, h, top - bar * 1.6f, top - bar * .4f); if (top - deck > 4500) block_(-la * .7f, la * .7f, -h, h, deck + (top - deck) * .5f - bar * .5f, deck + (top - deck) * .5f + bar * .5f);
    if (d < 250000) for (int f = -1; f < 2; f += 2) for (int k = -1; k < 2; k += 2) {       /* crossed below the road */
        T o[4]; float t = 90, z0 = 500, z1 = deck - 900; spot_(&o[0], f * la * .5f, -k * h, z0 - t); spot_(&o[1], f * la * .5f, -k * h, z0 + t); spot_(&o[2], f * la * .5f, k * h, z1 - t); spot_(&o[3], f * la * .5f, k * h, z1 + t); wall_(o, 0, 0, 0, 0, site.face[2], site.face[2]);
    }
}
static float how_far(float a, float b, float z) { float x = site.x + a * site.u[0] - b * site.u[1] - eye[0], y = site.y + a * site.u[1] + b * site.u[0] - eye[1]; z -= eye[2]; return sqrtf(x * x + y * y + z * z); }
static void ropes(const Bridge_ *q, float d) {
    float span = sqrtf((q->b[0] - q->a[0]) * (q->b[0] - q->a[0]) + (q->b[1] - q->a[1]) * (q->b[1] - q->a[1])), low = q->mid + 350, top = q->top + 60; int n = d < 120000 ? 20 : d < 400000 ? 12 : 8, many = q->kind == 0 && d < 90000 ? 4 : 2, hung = d < 160000; float t[3]; tint_of(q->kind ? q->colour : 0x8C8478, night_ ? 1.3f : .8f, t); const float up[3] = { -site.u[1], site.u[0], .3f }; uint32_t c = lit_(up, 1, t);
    for (int r = 0; r < many; r++) {
        float b = many == 4 ? q->half * (r - 1.5f) * .667f : r ? q->half : -q->half;
        #define HANG(s, x, z) do { float s_ = s; if (s_ < 0) { x = s_ * q->side[0]; z = top + (q->deck[0] - top) * -s_ - 4 * q->side[0] * .028f * -s_ * (1 + s_); } else if (s_ > 1) { float k_ = s_ - 1; x = span + k_ * q->side[1]; z = top + (q->deck[1] - top) * k_ - 4 * q->side[1] * .028f * k_ * (1 - k_); } else { float k_ = 2 * s_ - 1; x = s_ * span; z = low + (top - low) * k_ * k_; } } while (0)
        for (int part = 0; part < 3; part++) {
            int m = part == 1 ? n : n / 4; T o[2], last[2]; float x0 = 0, z0 = 0;
            for (int i = 0; i <= m; i++) {
                float s = part - 1 + (float)i / m, x, z; HANG(s, x, z); float w = how_far(x, b, z) * .0011f; w = w < 28 ? 28 : w; spot_(&o[0], x, b, z - w); spot_(&o[1], x, b, z + w); if (i) { T v[4] = { last[0], last[1], o[0], o[1] }; wall_(v, 0, 0, 0, 0, c, c); }
                if (hung && i && (part == 1 || q->side[0] > 20000)) for (int j = 0; j < (n == 20 ? 3 : 2); j++) {       /* from the cable down to the road */
                    float k = (j + .5f) / (n == 20 ? 3 : 2), a = x0 + (x - x0) * k, h = z0 + (z - z0) * k, f = part == 1 ? fabsf(2 * a / span - 1) : 1, e = part == 1 ? q->mid + ((a < span / 2 ? q->deck[0] : q->deck[1]) - q->mid) * f * f : q->deck[part == 2], l = how_far(a, b, h); if (l > 150000 || h - e < 200) continue; float y = l * .0006f; y = y < 5 ? 5 : y; T v[4]; spot_(&v[0], a - y, b, e); spot_(&v[1], a - y, b, h); spot_(&v[2], a + y, b, e); spot_(&v[3], a + y, b, h); wall_(v, 0, 0, 0, 0, c, c);
                }
                last[0] = o[0]; last[1] = o[1]; x0 = x; z0 = z;
            }
            if (night_) for (int i = 0; i < m * 2; i++) { float s = part - 1 + (i + .5f) / (m * 2), x, z; HANG(s, x, z); T v; spot_(&v, x, b, z + 60); if (v.z < NEAR || v.x < -4 || v.x > 644 || v.y < -4 || v.y > 484) continue; float w = 60 * zoom * v.w; w = w < 1 ? 1 : w; uint32_t l = 0xffffe8c0; put(v.x - w, v.y + w, v.w * 1.002f, 0, 0, l, 0); put(v.x - w, v.y - w, v.w * 1.002f, 0, 0, l, 0); put(v.x + w, v.y + w, v.w * 1.002f, 0, 0, l, 0); put(v.x + w, v.y - w, v.w * 1.002f, 0, 0, l, 1); }
        }
    }
}
static void marks_draw(void) {
    header(&h_line); float z;
    for (int i = 0; i < nbridges_; i++) {
        const Bridge_ *q = &bridge_[i]; float c[3] = { (q->a[0] + q->b[0]) / 2, (q->a[1] + q->b[1]) / 2, q->top / 2 }, u[2] = { q->b[0] - q->a[0], q->b[1] - q->a[1] }, span = sqrtf(u[0] * u[0] + u[1] * u[1]), dx = c[0] - eye[0], dy = c[1] - eye[1], d = sqrtf(dx * dx + dy * dy) - span / 2; u[0] /= span; u[1] /= span; if (d < 0) d = 0;
        if (d > FAR || !visible(c, span / 2 + q->side[0] + 5000, &z) || (veiled && behind_(c[0], c[1], 0, q->top, span * .5f))) continue;
        for (int e = 0; e < 2; e++) { const float *p = e ? q->b : q->a; site_at(p[0], p[1], u, q->colour); tower__(q, e, d); } site_at(q->a[0], q->a[1], u, q->colour); ropes(q, d);
        if (q->gap[1] > q->gap[0]) { site_at(c[0], c[1], u, 0x66686A); for (int k = 0; k < 6; k++) block_(q->gap[0] + (q->gap[1] - q->gap[0]) * k / 6, q->gap[0] + (q->gap[1] - q->gap[0]) * (k + 1) / 6, -q->half * .9f, q->half * .9f, q->mid - 250, q->mid); }
    }
    if (!nstatue_) return; float c[3] = { statue_at[0], statue_at[1], statue_at[2] + 2300 }, x = c[0] - eye[0], y = c[1] - eye[1], h = c[2] - eye[2], d = sqrtf(x * x + y * y + h * h); if (d > 900000 || !visible(c, 2600, &z)) return;
    int k = d < 30000 ? 0 : d < 130000 ? 1 : 2; if (k >= nstatue_) k = nstatue_ - 1; square_matrix(statue_at[0], statue_at[1]); float base = statue_at[2] / UNIT, lamp = night_ ? .85f : 0;
    for (int i = 0; i < statue_[k].nv; i++) { const Spot_ *v = &statue_[k].v[i]; T *o = &statue_p[i]; turned(o, v->p[0], v->p[1], v->p[2] + base); const float n[3] = { v->n[0] / 127.f, v->n[1] / 127.f, v->n[2] / 127.f }, t[3] = { v->c[0] / 255.f, v->c[1] / 255.f, v->c[2] / 255.f }; if (lamp > 0) { float l = lamp * (.55f - .45f * n[2]); o->c = 0xff000000 | rgb(t[0] * l, t[1] * l, t[2] * l); } else o->c = lit_(n, 1.1f, t); }
    for (const uint16_t *w = statue_[k].i, *end = w + statue_[k].ni; w < end; w++) { const uint16_t *b = w; int whole = 1; for (; *w != 0xffff; w++) whole &= statue_p[*w].z >= NEAR; if (whole) for (const uint16_t *i = b; *i != 0xffff; i++) { const T *p = &statue_p[*i]; put(p->x, p->y, p->w, 0, 0, p->c, i[1] == 0xffff); } }
}
