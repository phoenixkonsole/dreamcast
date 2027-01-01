/* Lisa: makes a line of the picture out of bitplanes, sprites and colours, once the line is over.
 * R is what Lisa knows at the place in the line that is being drawn; the log of the line brings it up to date. */
#include "cd32.h"
#include "chip.h"
static uint16_t line_[FB_W + 512] __attribute__((aligned(32))); /* a line is made here, with room before and behind it */
#define LINE (line_ + 256)
int fb_lines, fb_x0, fb_x1, fb_y0, fb_y1, fb_skip;
#define X0 105                          /* the first pixel of a line of fb, counted as DIWSTRT does */
#define XN 368
#define EDGE 64                         /* room before and behind the line for pixels nobody sees */
typedef struct { uint8_t a[8] __attribute__((aligned(4))), b[8]; uint16_t pos, ctl; uint8_t w, armed, shown; } rsprite;
static struct {
    uint16_t con0, con1, con2, con3, con4, clxcon;
    uint32_t rgb[256], sum;             /* sum: changes with each colour, and is the same again when the colours are */
    uint16_t c565[256];                 /* rgb for the frame buffer */
    uint16_t loct[256];                 /* as written, for reading back */
    rsprite s[8];
} R;
static uint32_t spread[256][2];         /* a byte's bits, one in each byte */
static uint8_t pix[XN * 2 + EDGE * 8] __attribute__((aligned(32)));
static uint8_t odd[XN * 2 + EDGE * 8] __attribute__((aligned(32)));
static uint32_t clx; static uint32_t clx_read;
typedef struct { int16_t x0, x1; uint8_t n; uint8_t att, w; uint16_t pos, ctl; uint8_t a[8], b[8]; } shown;
static shown vis[32]; static int nvis;

static uint8_t ch[8]; static int nch = 9;                       /* the colours that changed since colours() made its table; 9: too many */
static inline uint16_t to565(uint32_t c) { return (uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 31)); }
void lisa_reset(void)
{
    int i, b;
    for (i = 0; i < 256; i++) for (b = 0; b < 8; b++) ((uint8_t *)spread[i])[b] = (uint8_t)(i >> (7 - b) & 1);
    memset(&R, 0, sizeof R);
    nch = 9; R.con3 = 0x0C00; R.con4 = 0x0011;
    fb_y0 = FB_H; fb_y1 = 0; fb_x0 = XN; fb_x1 = 0;
}
/* twelve bits of a colour come in: the high ones, which fill the low ones too, or the low ones */
static inline uint32_t mixed(uint32_t old, unsigned v, unsigned low)
{
    uint32_t c = (v & 0xF00) << 8 | (v & 0xF0) << 4 | (v & 15);
    return low ? c | (old & 0xF0F0F0) : c | c << 4;
}
/* a colour read back, with what the line at work has changed so far */
uint32_t lisa_color(unsigned r)
{
    unsigned con2 = R.con2, con3 = R.con3, at; uint32_t c; int i;
    for (i = 0; i < L.n; i++) if (L.e[i].r == 0x104) con2 = L.e[i].v; else if (L.e[i].r == 0x106) con3 = L.e[i].v;
    if (!(con2 & 0x100)) return 0xFFFF;
    at = (r - 0x180) / 2 + (con3 >> 13) * 32; c = R.rgb[at];
    { unsigned k = R.con3; for (i = 0; i < L.n; i++) if (L.e[i].r == 0x106) k = L.e[i].v; else if (L.e[i].r == r && k >> 13 == con3 >> 13) c = mixed(c, L.e[i].v, k & 0x200); }
    if (con3 & 0x200) return (c >> 8 & 0xF00) | (c >> 4 & 0xF0) | (c & 15);
    return (c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 15);
}
/* colours that change their places must give another sum */
static inline uint32_t SUM(unsigned i, uint32_t c) { uint32_t x = (c + 1 + (i << 24)) * 0x9E3779B1u; x ^= x >> 16; return x * 0x85EBCA6Bu; }
static int stale;                       /* the sum is not up to date */
static void sum_up(void) { unsigned i; stale = 0; nch = 9; R.sum = 0; for (i = 0; i < 256; i++) { R.sum += SUM(i, R.rgb[i]) - SUM(i, 0); R.c565[i] = to565(R.rgb[i]); } }
static void apply(unsigned r, unsigned v)
{
    if (r >= 0x180 && r < 0x1C0) {
        unsigned i = (r - 0x180) / 2 + (R.con3 >> 13) * 32;
        uint32_t c = mixed(R.rgb[i], v, R.con3 & 0x200);
        if (fb_skip) { stale = 1; R.rgb[i] = c; return; }
        if (R.rgb[i] != c) {
            R.sum += SUM(i, c) - SUM(i, R.rgb[i]);
            R.rgb[i] = c; R.c565[i] = to565(c);
            if (nch < 8) ch[nch] = (uint8_t)i; if (nch < 9) nch++;
        }
        return;
    }
    switch (r) {
    case 0x100: R.con0 = (uint16_t)v; return;
    case 0x102: R.con1 = (uint16_t)v; return;
    case 0x104: R.con2 = (uint16_t)v; return;
    case 0x106: R.con3 = (uint16_t)v; return;
    case 0x10C: R.con4 = (uint16_t)v; return;
    case 0x10E: return;
    case 0x098: R.clxcon = (uint16_t)v; return;
    }
}
/* a sprite register, at pixel x */
static void show_at(int n, int at, int x)
{
    rsprite *s = &R.s[n];
    if (!s->armed || at >= x || at < s->shown * 2 || nvis >= 32) return;
    {
        shown *o = &vis[nvis++];
        o->n = (uint8_t)n; o->pos = s->pos; o->ctl = s->ctl; o->w = s->w; o->x0 = (int16_t)(at + 1); memcpy(o->a, s->a, 8); memcpy(o->b, s->b, 8);
    }
}
static uint16_t shown_to[8];
/* the sprite as it stands, between the last change and x. With SSCAN2 the highest bit of its place is not compared:
 * it appears twice, 256 pixels apart */
static void show(int n, int x)
{
    int at = (R.s[n].pos & 255) << 1 | (R.s[n].ctl & 1);
    if (C.fmode & 0x8000) { at &= 255; if (at >= shown_to[n]) show_at(n, at, x); at += 256; }
    if (at >= shown_to[n]) show_at(n, at, x);
}
static void sprite_write(unsigned r, unsigned v, int x)
{
    int n = (r - 0x140) >> 3;
    rsprite *s = &R.s[n];
    s->shown = 0;
    if (!fb_skip) { show(n, x); shown_to[n] = (uint16_t)x; }
    switch (r & 7) {
    case 0: s->pos = (uint16_t)v; break;
    case 2: s->ctl = (uint16_t)v; s->armed = 0; break;
    case 4: { int i; for (i = 0; i < 8; i += 2) { s->a[i] = (uint8_t)(v >> 8); s->a[i + 1] = (uint8_t)v; } s->armed = 1; if (!s->w) s->w = 2; break; }
    case 6: { int i; for (i = 0; i < 8; i += 2) { s->b[i] = (uint8_t)(v >> 8); s->b[i + 1] = (uint8_t)v; } break; }
    }
}
/* a picture that is not drawn */
void lisa_now(int h, unsigned r, unsigned v) { if (r >= 0x140 && r < 0x180) sprite_write(r, v, h * 2); else apply(r, v); }
/* the same for what a copper list has of colours, BPLCON1 and BPLCON3 from p on; how many it were */
int lisa_colours(const uint16_t *p, const uint16_t *e)
{
    const uint16_t *p0 = p;
    stale = 1;
    do {
        const unsigned w = BE16(p[0]), v = BE16(p[1]);
        if ((w & 0x1C1) == 0x180 && p + 2 < e && p[2] == p[0]) ;       /* the next one counts */
        else if ((w & 0x1C1) == 0x180) { uint32_t *q = &R.rgb[((w & 0x3E) >> 1) + (R.con3 >> 13) * 32]; *q = mixed(*q, v, R.con3 & 0x200); }
        else if (!ONLY_SEEN(w)) break;
        else if ((w & 0x1FE) == 0x106) R.con3 = (uint16_t)v; else if ((w & 0x1FE) == 0x102) R.con1 = (uint16_t)v;
        p += 2;
    } while (p < e);
    return (int)(p - p0) >> 1;
}
/* too many writes in one line: the first ones count for all of it */
void lisa_catch_up(int h)
{
    int i, k = L.n / 2;
    (void)h;
    for (i = 0; i < k; i++) { unsigned r = L.e[i].r; if (r >= 0x140 && r < 0x180) sprite_write(r, L.e[i].v, L.e[i].h * 2); else apply(r, L.e[i].v); }
    memmove(&L.e[0], &L.e[k], sizeof L.e[0] * (size_t)(L.n - k));
    L.n -= k;
}

/* ---- planes to pixels. Those of `set` (a bit each) go to out, one byte a pixel */
static void __attribute__((noinline)) chunky(uint8_t *out, unsigned set, int bytes)
{
    const uint8_t *p[8];
    int i, k = 0, sh[8];
    uint32_t *o = (uint32_t *)(void *)out, *e = o + bytes * 2;
    for (i = 0; i < L.planes; i++) if (set >> i & 1) { sh[k] = i; p[k] = ram + L.pt[i]; if (L.pt[i] + (uint32_t)bytes > CHIP_SIZE) p[k] = ram; k++; }
    if (!k) { memset(out, 0, (size_t)bytes * 8); return; }
    if (k <= 4 && L.planes == k) {
        const uint8_t *a = p[0], *b = p[k > 1], *c = p[k > 2 ? 2 : 0], *d = p[k > 3 ? 3 : 0];
        for (; o < e; o += 2) {
            const uint32_t *s = spread[*a++];
            uint32_t x = s[0], y = s[1];
            if (k > 1) { s = spread[*b++]; x |= s[0] << 1; y |= s[1] << 1; }
            if (k > 2) { s = spread[*c++]; x |= s[0] << 2; y |= s[1] << 2; }
            if (k > 3) { s = spread[*d++]; x |= s[0] << 3; y |= s[1] << 3; }
            o[0] = x; o[1] = y;
        }
        return;
    }
    if (k > 4) {                                                /* a matrix of 8 x 8 bits, turned over */
        static const uint8_t none[1024];
        const uint8_t *q[8];
        for (i = 0; i < 8; i++) q[i] = none;
        for (i = 0; i < k; i++) q[sh[i]] = p[i];
        for (i = 0; i < bytes; i++, o += 2) {
            uint32_t x = (uint32_t)q[7][i] << 24 | (uint32_t)q[6][i] << 16 | (uint32_t)q[5][i] << 8 | q[4][i];
            uint32_t y = (uint32_t)q[3][i] << 24 | (uint32_t)q[2][i] << 16 | (uint32_t)q[1][i] << 8 | q[0][i], t;
            t = (x ^ x >> 7) & 0x00AA00AA; x ^= t ^ t << 7; t = (y ^ y >> 7) & 0x00AA00AA; y ^= t ^ t << 7;
            t = (x ^ x >> 14) & 0x0000CCCC; x ^= t ^ t << 14; t = (y ^ y >> 14) & 0x0000CCCC; y ^= t ^ t << 14;
            t = (x & 0xF0F0F0F0) | (y >> 4 & 0x0F0F0F0F); y = (x << 4 & 0xF0F0F0F0) | (y & 0x0F0F0F0F); x = t;
            /* now a byte is a pixel, the leftmost in the highest of x */
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            o[0] = BE32(x); o[1] = BE32(y);
#else
            o[0] = x; o[1] = y;
#endif
        }
        return;
    }
    for (i = 0; o < e; o += 2, i++) {
        uint32_t x = 0, y = 0; int j;
        for (j = 0; j < k; j++) { const uint32_t *s = spread[p[j][i]]; x |= s[0] << sh[j]; y |= s[1] << sh[j]; }
        o[0] = x; o[1] = y;
    }
}
/* ---- what a pixel's number looks like: the colours themselves, or a table for the modes that count otherwise */
static uint32_t tables;                 /* how many times it was made */
static const uint16_t *colours(int bpu, int ehb)
{
    static uint16_t t[256]; static uint8_t from[256], next[256], head[256]; static uint32_t sum_, key_ = 1;
    unsigned x, n = bpu > 6 ? 256 : 64, dpf = R.con0 >> 10 & 1, xor = R.con4 >> 8;       /* n: with six planes there are no more */
    uint32_t key;
    if (!dpf && !ehb && !xor) return R.c565;
    key = dpf << 1 | (unsigned)ehb << 2 | xor << 3 | (uint32_t)(R.con3 & 0x1C00) << 6 | (uint32_t)(R.con2 & 0x40) << 24 | (n >> 8) << 31;
    if (key == key_ && sum_ == R.sum) return t;
    if (key == key_ && nch < 9 && !(ehb && !dpf)) {             /* some colours are others: only what has them (next: a ring of those of one colour) */
        for (x = 0; x < (unsigned)nch; x++) {
            unsigned i = ch[x], k = head[i], k0 = k; uint16_t c = R.c565[i];
            if (from[k] == i) do { t[k] = c; k = next[k]; } while (k != k0);
        }
        nch = 0; sum_ = R.sum; tables++;
        return t;
    }
    nch = 0;
    if (key != key_) {                                          /* whose colour each number has */
        static const uint8_t ofs[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
        unsigned o2 = ofs[R.con3 >> 10 & 7];
        for (x = 0; x < 256; x++) {
            unsigned a = (x & 1) | (x >> 1 & 2) | (x >> 2 & 4) | (x >> 3 & 8), b = (x >> 1 & 1) | (x >> 2 & 2) | (x >> 3 & 4) | (x >> 4 & 8);
            from[x] = (uint8_t)(dpf ? R.con2 & 0x40 ? b ? b + o2 : a : a ? a : b ? b + o2 : 0 : ehb && x & 32 ? x & 31 : x ^ xor);
        }
        memset(head, 0, sizeof head);
        for (x = 0; x < 256; x++) next[x] = (uint8_t)x;
        for (x = n; x--; ) { unsigned i = from[x], k = head[i]; if (from[k] == i && k > x) { next[x] = next[k]; next[k] = (uint8_t)x; } head[i] = (uint8_t)x; }
    }
    key_ = key; sum_ = R.sum; tables++;
    if (ehb && !dpf && n == 64) for (x = 0; x < 32; x++) { unsigned c = R.c565[x]; t[x] = R.c565[x ^ xor]; t[x + 32] = (uint16_t)(c >> 1 & 0x7BEF); }
    else for (x = 0; x < n; x++) t[x] = ehb && !dpf && x & 32 ? (uint16_t)(R.c565[from[x]] >> 1 & 0x7BEF) : R.c565[from[x]];
    return t;
}
/* HAM: what each number keeps of the colour before (above), and what it puts there (below) */
static const uint32_t *hams(int six, unsigned xor)
{
    static uint32_t t[256]; static uint32_t sum_, key_ = ~0u; uint32_t key = (uint32_t)six << 8 | xor; unsigned v;
    if (key == key_ && sum_ == R.sum) return t;
    for (v = 0; v < 256; v++) {
        unsigned k = six ? v >> 4 & 3 : v & 3, d = six ? (v & 15) * 17 : v & 0xFC;
        if (!k) t[v] = R.c565[six ? v & 15 : v >> 2 ^ xor];
        else if (key != key_) t[v] = k == 1 ? 0xFFE00000u | d >> 3 : k == 2 ? 0x07FF0000u | (d >> 3) << 11 : 0xF81F0000u | (d >> 2) << 5;
    }
    sum_ = R.sum; key_ = key;
    return t;
}
#define SWAP(a, b, s, m) (t = ((a) ^ (b) >> (s)) & (m), (a) ^= t, (b) ^= t << (s))
/* 32 pixels of eight planes, or of the lower four: each byte of w[j] is one of the pixels j, j + 8, j + 16, j + 24 */
static inline void __attribute__((always_inline)) turn(uint32_t *a, uint32_t *b, uint32_t *e, uint32_t *f)
{
    const uint32_t m3 = 0x33333333, m5 = 0x55555555; uint32_t t;
    SWAP(*a, *e, 2, m3); SWAP(*b, *f, 2, m3); SWAP(*a, *b, 1, m5); SWAP(*e, *f, 1, m5);
}
static void __attribute__((noinline)) four_low(uint32_t *w, const uint32_t *const *p, int i)
{
    const uint32_t m = 0x0F0F0F0F; uint32_t a = p[3][i], b = p[2][i], e = p[1][i], f = p[0][i];
    turn(&a, &b, &e, &f);
    w[0] = a >> 4 & m; w[4] = a & m; w[1] = b >> 4 & m; w[5] = b & m; w[2] = e >> 4 & m; w[6] = e & m; w[3] = f >> 4 & m; w[7] = f & m;
}
static void __attribute__((noinline)) four(uint32_t *w, const uint32_t *const *p, int i)
{
    uint32_t a = p[7][i], b = p[6][i], e = p[5][i], f = p[4][i], h, m;
    if (!(a | b | e | f)) { four_low(w, p, i); return; }
    turn(&a, &b, &e, &f);
    w[0] = a; w[1] = b; w[2] = e; w[3] = f;
    a = p[3][i]; b = p[2][i]; e = p[1][i]; f = p[0][i];
    turn(&a, &b, &e, &f);
    m = 0x0F0F0F0F;
    h = w[0]; w[0] = (h & ~m) | (a >> 4 & m); w[4] = (h & m) << 4 | (a & m);
    h = w[1]; w[1] = (h & ~m) | (b >> 4 & m); w[5] = (h & m) << 4 | (b & m);
    h = w[2]; w[2] = (h & ~m) | (e >> 4 & m); w[6] = (h & m) << 4 | (e & m);
    h = w[3]; w[3] = (h & ~m) | (f >> 4 & m); w[7] = (h & m) << 4 | (f & m);
}
/* ---- a whole line at once: 32 pixels in each step, from the planes to their colours */
static const uint32_t *pl[8];           /* the planes of this line, each from a multiple of 4 on */
/* k: so many pixels the planes of `late` (a bit each) come after the others */
static void planes_ready(int bytes, int k, unsigned late)
{
    static const uint32_t none[80];
    static uint32_t even[8][80] __attribute__((aligned(32)));
    int i, n = (bytes + 3) >> 2;
    for (i = 0; i < 8; i++) {
        const uint8_t *q = ram + L.pt[i];
        if (i >= L.planes) { pl[i] = none; continue; }
        if (L.pt[i] + (uint32_t)bytes + 4 > CHIP_SIZE) q = ram;
        if (k) {                                                /* moved by bits; what is behind the line is 0 */
            uint32_t *d = even[i]; const uint16_t *a = (const uint16_t *)(const void *)q; int m = bytes >> 1, to = (bytes + (k + 7) / 8 + 3) >> 2, j;
            uint32_t was = 0; const int s = late >> i & 1 ? k : 0;
            for (j = 0; j < s >> 5; j++) *d++ = 0;
            for (; j < to; j++) {
                uint32_t v = 0; const int b = s & 31;
                if (m >= 2) { v = (uint32_t)BE16(a[0]) << 16 | BE16(a[1]); a += 2; m -= 2; } else if (m) { v = (uint32_t)BE16(a[0]) << 16; m = 0; }
                { uint32_t o = b ? was << (32 - b) | v >> b : v; *d++ = BE32(o); }
                was = v;
            }
            pl[i] = even[i];
        } else if ((uintptr_t)q & 3) {
            const uint16_t *a = (const uint16_t *)(const void *)q, *e = a + n * 2; uint16_t *d = (uint16_t *)(void *)even[i];
            while (a < e) { d[0] = a[0]; d[1] = a[1]; d += 2; a += 2; }
            pl[i] = even[i];
        } else pl[i] = (const uint32_t *)(const void *)q;
    }
}
/* n times 32 pixels from the i-th on */
static void __attribute__((noinline)) direct(uint16_t *o, int at, int n, const uint16_t *c)
{
    const uint32_t *p[8]; int i; const int k = L.planes;
    for (i = 0; i < 8; i++) p[i] = pl[i] + at;
    if (k <= 4 && !((uintptr_t)o & 2)) {
        /* two pixels are one of 256: a table of pairs, if the colours stay for a while */
        static uint32_t pair[256], sum_ = 1, of; static int calm; const uint32_t now_ = c == R.c565 ? 0 : tables;
        if (sum_ != R.sum || of != now_) { sum_ = R.sum; of = now_; calm = 0; }
        else if (++calm == 1) { uint32_t *d = pair; int j; for (i = 0; i < 16; i++) { uint32_t a = c[i]; for (j = 0; j < 16; j++) *d++ = a | (uint32_t)c[j] << 16; } }
        if (calm) {
            const uint32_t *p0 = p[0], *p1 = p[1], *p2 = p[2], *p3 = p[3], m = 0x0F0F0F0F; uint32_t *d = (uint32_t *)(void *)o;
            for (; n--; d += 16) {
                uint32_t a = *p3++, b = *p2++, e = *p1++, f = *p0++, t; int j;
                SWAP(a, e, 2, 0x33333333u); SWAP(b, f, 2, 0x33333333u); SWAP(a, b, 1, 0x55555555u); SWAP(e, f, 1, 0x55555555u);
                { uint32_t w[4] = { (a & ~m) | (b >> 4 & m), (e & ~m) | (f >> 4 & m), (a & m) << 4 | (b & m), (e & m) << 4 | (f & m) };
                  uint32_t *d0 = d + 4, *d1 = d + 8, *d2 = d + 12, *d3 = d + 16;
                  for (j = 4; j--; ) { uint32_t v = w[j]; *--d0 = pair[v & 255]; v >>= 8; *--d1 = pair[v & 255]; v >>= 8; *--d2 = pair[v & 255]; *--d3 = pair[v >> 8]; } }
            }
            return;
        }
    }
    for (i = 0; i < n; i++, o += 32) {
        uint32_t w[8]; int j;
        if (k > 4) four(w, p, i); else four_low(w, p, i);
        { uint16_t *d0 = o + 8, *d1 = o + 16, *d2 = o + 24, *d3 = o + 32; const uint32_t *q = w + 8;
          for (j = 8; j--; ) { uint32_t v = *--q; *--d0 = c[(uint8_t)v]; v >>= 8; *--d1 = c[(uint8_t)v]; v >>= 8; *--d2 = c[(uint8_t)v]; v >>= 8; *--d3 = c[v]; } }
    }
}
/* ---- what a line is made of, as a number: is it the one that this texture has already? */
static uint32_t sum_a, sum_b;
#define ADD(v) (a = (a ^ (v)) * 0x9E3779B1u, b = (b << 1 | b >> 31) + a)
static void __attribute__((noinline)) look_at_line(int bytes)
{
    uint32_t a = 1, b = 0; int i, k, n = (bytes + 3) >> 2;
    ADD(R.sum); ADD((uint32_t)R.con0 << 16 | R.con1); ADD((uint32_t)R.con2 << 16 | R.con3); ADD((uint32_t)R.con4 << 16 | C.fmode);
    ADD((uint32_t)C.diwstrt << 16 | C.diwstop); ADD((uint32_t)C.diwhigh << 16 | (uint32_t)L.window << 8 | C.diwhigh_set);
    ADD((uint32_t)L.planes << 24 | (uint32_t)L.res << 20 | (uint32_t)L.unit << 12 | (C.fmode & 3u) << 9 | (uint32_t)L.ddf); ADD((uint32_t)L.bytes);
    for (i = 0; i < L.n; i++) { ADD((uint32_t)L.e[i].h << 16 | L.e[i].r); ADD(L.e[i].v); }
    for (i = 0; i < 8; i++) if (R.s[i].armed) {
        const uint32_t *q = (const uint32_t *)(const void *)R.s[i].a;
        ADD((uint32_t)R.s[i].pos << 16 | R.s[i].ctl); ADD((uint32_t)i << 8 | R.s[i].w); ADD(q[0]); ADD(q[1]); ADD(q[2]); ADD(q[3]);
    }
    for (k = 0; k < L.planes; k++) {
        const uint8_t *q = ram + L.pt[k];
        if (L.pt[k] + (uint32_t)bytes + 4 > CHIP_SIZE) q = ram;
        if ((uintptr_t)q & 3) { const uint16_t *w = (const uint16_t *)(const void *)q; for (i = 0; i < n * 2; i++) ADD(w[i]); }
        else { const uint32_t *w = (const uint32_t *)(const void *)q; for (i = 0; i < n; i++) ADD(w[i]); }
    }
    sum_a = a; sum_b = b;
}
/* the delay of a playfield in pixels of the output */
static int delay(unsigned c, int z, int r)
{
    int d = (int)(c & 15) | (int)(c >> 10 & 3) << 4, m = (L.res == 2 ? 4 : L.res ? 8 : 16) * ((C.fmode & 3) == 3 ? 4 : (C.fmode & 3) ? 2 : 1) - 1;
    (void)z;
    return ((d & m) << (r - 1)) | (r == 2 ? (int)(c >> 9 & 1) : 0);
}
static void sprites_draw(uint16_t *out, int r, int raw0, int from, int to);

/* the numbers of the pixels, but only where sprites are, which have to know what is in front of them */
static void under_sprites(uint8_t *px, int x, int bytes, int r)
{
    uint32_t done = 0; int i, n = (bytes + 3) >> 2; const int end = x + bytes * 8;
    for (i = 0; i < nvis; i++) {
        int a = (vis[i].x0 - X0) * r, b = a + vis[i].w * 8 * r + 1;
        if (a < 0) a = 0; if (b > XN * r) b = XN * r;
        if (a < b) memset(px + a, 0, (size_t)(b - a));
    }
    for (i = 0; i < nvis; i++) {
        int a = (vis[i].x0 - X0) * r, b = a + vis[i].w * 8 * r + 1, g;
        if (a < 0) a = 0; if (b > XN * r) b = XN * r;
        if (b > end) b = end;
        if (a < x) a = x;
        if (a >= b) continue;
        for (g = (a - x) >> 5; g <= (b - 1 - x) >> 5 && g < n; g++) if (!(done >> g & 1)) {
            uint32_t w[8]; uint8_t *o = px + x + g * 32; int j, k;
            done |= 1u << g;
            if (L.planes > 4) four(w, pl, g); else four_low(w, pl, g);
            for (j = 0; j < 8; j++) { uint32_t v = w[j]; for (k = 0; k < 4; k++, v >>= 8) if (o + j + k * 8 < px + end) o[j + k * 8] = (uint8_t)v; }
        }
    }
}
static void used_area(int y)
{
    int hs = C.diwstrt & 255, he = (C.diwstop & 255) | 256;
    if (C.diwhigh_set) { hs |= C.diwhigh << 3 & 256; he = (C.diwstop & 255) | (C.diwhigh >> 5 & 256); }
    hs -= X0; he -= X0; if (hs < 0) hs = 0; if (he > XN) he = XN;
    if (y < fb_y0) fb_y0 = y; if (y + 1 > fb_y1) fb_y1 = y + 1;
    if (hs < fb_x0) fb_x0 = hs; if (he > fb_x1) fb_x1 = he;
}
static int row_of(void) { return vpos - (ntsc ? 18 : 28); }
void lisa_line(void)
{
    int y = row_of(), r, i, x, blank = 0, wx0, wx1, have = 0, touch;
    uint16_t *out;
    uint8_t *px = pix + EDGE * 2;
    nvis = 0; memset(shown_to, 0, sizeof shown_to);
    /* sprites that came by DMA */
    if (L.spr_done) for (i = 0; i < 8; i++) {
        sprite *s = &C.spr[i];
        R.s[i].pos = s->pos; R.s[i].ctl = s->ctl;
        if (s->armed) { memcpy(R.s[i].a, s->a, 8); memcpy(R.s[i].b, s->b, 8); R.s[i].w = s->w; R.s[i].armed = 1; s->armed = 0; }
        else if (dmacon & 0x20) R.s[i].armed = 0;
    }
    if (y < 0 || y >= FB_H || y >= (ntsc ? 240 : FB_H) || fb_skip) {
        for (i = 0; i < L.n; i++) { unsigned g = L.e[i].r; if (g >= 0x140 && g < 0x180) sprite_write(g, L.e[i].v, 2000); else apply(g, L.e[i].v); }
        return;
    }
    if (stale) sum_up();
    r = 1;
    if (L.planes && L.res) r = 2;
    touch = clx_read && frames - clx_read < 50;                 /* a program asks what touches what: that is worked out where a sprite is */
    if (touch) {
        for (i = 0; i < 8 && !R.s[i].armed; i++) ;
        if (i == 8) { for (i = 0; i < L.n && !(L.e[i].r >= 0x140 && L.e[i].r < 0x180); i++) ; if (i == L.n) touch = 0; }
    }
    if (!touch) {
        look_at_line(L.window ? L.bytes : 0);
        if (video_known(y, sum_a, sum_b)) {                     /* nothing to draw, but what was written counts for the next one */
            for (i = 0; i < L.n; i++) { unsigned g = L.e[i].r; if (g >= 0x140 && g < 0x180) sprite_write(g, L.e[i].v, 2000); else apply(g, L.e[i].v); }
            if (L.planes && L.window) used_area(y);
            return;
        }
    } else video_known(y, 0, 0);
    out = LINE;
    if (y + 1 > fb_lines) fb_lines = y + 1;
    /* where the window is open, in pixels of the output */
    {
        int hs = C.diwstrt & 255, he = (C.diwstop & 255) | 256;
        if (C.diwhigh_set) { hs |= C.diwhigh << 3 & 256; he = (C.diwstop & 255) | (C.diwhigh >> 5 & 256); }
        wx0 = (hs - X0) * r; wx1 = (he - X0) * r;
        if (wx0 < 0) wx0 = 0; if (wx1 > XN * r) wx1 = XN * r;
        if (!L.window || wx1 < wx0) wx0 = wx1 = 0;
    }
    if (L.planes && L.window) {
        /* the fetches of one round: they may begin at each multiple, and the pixels are there when the first round is over */
        int q = (L.res == 2 ? 2 : L.res ? 4 : 8) * ((C.fmode & 3) == 3 ? 4 : (C.fmode & 3) ? 2 : 1);
        int start = ((L.ddf - 0x18 + q - 1) / q * q + 0x18) * 2 + 1 + (q < 8 ? 2 * q : 16) - X0, d1 = delay(0, 0, r), d2, bytes = L.bytes, at, most, fast;
        unsigned c1 = R.con1;
        for (i = 0; i < L.n && L.e[i].h * 2 < L.ddf * 2 + 16; i++) if (L.e[i].r == 0x102) c1 = L.e[i].v;
        d1 = delay((c1 & 0x0F) | (c1 & 0x0C00) | (c1 & 0x300), 0, r); d2 = delay((c1 >> 4 & 0x0F) | (c1 >> 4 & 0x0C00) | (c1 >> 4 & 0x300), 0, r);
        start *= r;
        fast = !touch && L.res < 2 && !(R.con0 & 0x800) && start + (d1 < d2 ? d1 : d2) > -192;
        {                                                       /* how many pieces has it? */
            int k = 0, was = -1, most_ = L.planes > 4 ? 4 : 2; const int front = (int)(R.con2 & 7) < (int)(R.con2 >> 3 & 7) ? (int)(R.con2 & 7) : (int)(R.con2 >> 3 & 7);
            for (i = front * 2; i < 8; i++) if (R.s[i].armed) most_ = 0;        /* the numbers of the pixels are needed anyway */
            for (i = 0; fast && i < L.n; i++) {
                const unsigned g = L.e[i].r; int at;
                if ((g >= 0x140 && g < 0x180) || g == 0x102) continue;
                at = (L.e[i].h * 2 + 1 - X0) * r;
                if (at >= wx1) break;
                if (g == 0x100 && L.e[i].v & 0x800) fast = 0;
                if (at > wx0 && at != was && (was = at, ++k > most_)) fast = 0;
            }
        }
        if (fast) {
            const int late = L.planes > 1 ? d1 < d2 ? d2 - d1 : d1 - d2 : 0, w = XN * r;
            int e = 0, from = 0, n;
            x = start + (late && d2 < d1 ? d2 : d1); most = (w - x) / 8 + 1; if (bytes > most) bytes = most;
            if (bytes < 0) bytes = 0;
            planes_ready(bytes, late, d1 < d2 ? 0xAA : 0x55);
            if (late) { bytes += (late + 7) / 8; if (bytes > most) bytes = most; }
            n = (bytes + 3) >> 2;
            while (from < w || e < L.n) {
                int to = w, a, b; uint16_t bg;
                for (; e < L.n; e++) {
                    const unsigned g = L.e[e].r; const int at = (L.e[e].h * 2 + 1 - X0) * r;
                    if (g >= 0x140 && g < 0x180) { sprite_write(g, L.e[e].v, L.e[e].h * 2); continue; }
                    if (at > from && from < w && g != 0x102) { to = at < w ? at : w; break; }
                    apply(g, L.e[e].v);
                }
                if (from >= w) { if (e >= L.n) break; continue; }
                {
                    const int bpu = (R.con0 >> 12 & 7) | (R.con0 >> 1 & 8);
                    bg = (R.con3 & 0x20) && (R.con0 & 1) ? 0 : R.c565[0];
                    a = wx0 > from ? wx0 : from; b = wx1 < to ? wx1 : to;
                    if (!bpu || a >= b) a = b = to;
                    for (i = from; i < a; i++) out[i] = bg;
                    if (a < b) {
                        const uint16_t *t = colours(bpu, bpu == 6 && !(R.con0 & 0xC00) && !(R.con2 & 0x200) && L.planes == 6); const uint16_t none = t[0];
                        int g0 = a > x ? (a - x) >> 5 : 0, g1 = b > x ? (b - x + 31) >> 5 : 0, k;
                        if (g1 > n) g1 = n;
                        if (g0 < g1) {                          /* what the piece before has drawn stays */
                            uint16_t keep[32]; const int at = x + g0 * 32, m = a - at;
                            for (k = 0; k < m; k++) keep[k] = out[at + k];
                            direct(out + at, g0, g1 - g0, t);
                            for (k = 0; k < m; k++) out[at + k] = keep[k];
                        }
                        for (i = a; i < x && i < b; i++) out[i] = none;
                        for (i = x + bytes * 8 > a ? x + bytes * 8 : a; i < b; i++) out[i] = none;
                    }
                    for (i = b; i < to; i++) out[i] = bg;
                }
                from = to;
            }
            for (i = 0; i < 8; i++) show(i, 2000);
            if (nvis) {
                const int front = (int)(R.con2 & 7) < (int)(R.con2 >> 3 & 7) ? (int)(R.con2 & 7) : (int)(R.con2 >> 3 & 7); int need = R.con0 >> 10 & 1;
                for (i = 0; i < nvis; i++) if (vis[i].n >> 1 >= front) need = 1;
                if (need) under_sprites(px, x, bytes, r);
                sprites_draw(out, r, need, wx0, wx1);
            }
            used_area(y); video_line(y, r, LINE);
            return;
        }
        if (L.res == 2) {                                       /* 1280 pixels: every second one */
            static uint8_t big[1280 + 1024] __attribute__((aligned(32)));
            if (bytes > 240) bytes = 240;
            chunky(big, 0xFF, bytes);
            memset(pix, 0, sizeof pix);
            at = start + d1;
            for (i = 0; i < bytes * 4; i++) if (at + i > -EDGE && at + i < XN * 2 + EDGE) px[at + i] = big[i * 2] ? big[i * 2] : big[i * 2 + 1];
        } else {
            most = (XN * r + EDGE - start) / 8 + 1; if (bytes > most) bytes = most;
            if (bytes < 0) bytes = 0;
            if (start < -EDGE * r) start = -EDGE * r;
            /* the aligned place it is made at, then moved */
            {
                static uint8_t line[XN * 2 + EDGE * 8] __attribute__((aligned(32)));
                uint8_t *a = line;
                int two = d1 != d2 && L.planes > 1;
                chunky(a, two ? 0x55 : 0xFF, bytes);
                x = start + d1;
                memset(pix, 0, (size_t)(EDGE * 2 + (x > 0 ? x : 0)));
                { int e = x + bytes * 8; if (e < XN * r) memset(px + e, 0, (size_t)(XN * r - e)); }
                memcpy(px + x, a, (size_t)bytes * 8);
                if (two) {
                    chunky(odd, 0xAA, bytes);
                    x = start + d2;
                    if (d2 > d1) memset(px + start + d1 + bytes * 8, 0, (size_t)(d2 - d1));
                    for (i = 0; i < bytes * 8; i++) px[x + i] |= odd[i];
                }
            }
        }
        have = 1;
        used_area(y);
    }
    /* the line in pieces: from one write to the next */
    {
        int e = 0, from = 0, w = XN * r, hy = 0;
        uint32_t ham = 0;
        while (from < w || e < L.n) {
            int to = w, a, b, bpu, ehb, xor;
            while (e < L.n) {
                int at = (L.e[e].h * 2 + 1 - X0) * r;
                if (at > from && from < w) { to = at < w ? at : w; break; }
                { unsigned g = L.e[e].r; if (g >= 0x140 && g < 0x180) sprite_write(g, L.e[e].v, L.e[e].h * 2); else apply(g, L.e[e].v); }
                e++;
            }
            if (from >= w) { if (e >= L.n) break; continue; }
            if (have && from >= wx0 && to < wx1 && !(R.con0 & 0xC00) && !(R.con4 >> 8) && (R.con0 >> 12 & 7 || R.con0 & 16) && !((R.con0 >> 12 & 7) == 6 && L.planes == 6)) {
                const uint8_t *q = px + from; uint16_t *o = out + from, *oe = out + to; const uint16_t *c = R.c565;
                do {                                            /* only colours change, one after the other */
                    for (; o + 3 < oe; o += 4, q += 4) { o[0] = c[q[0]]; o[1] = c[q[1]]; o[2] = c[q[2]]; o[3] = c[q[3]]; }
                    while (o < oe) *o++ = c[*q++];
                    from = to;
                    do { if (e >= L.n || L.e[e].r < 0x180) break; apply(L.e[e].r, L.e[e].v); e++; to = e < L.n ? (L.e[e].h * 2 + 1 - X0) * r : w; } while (to <= from);
                    if (to <= from || to > wx1) break;
                    oe = out + to;
                } while (e < L.n);
                continue;
            }
            blank = (R.con3 & 0x20) && (R.con0 & 1);
            bpu = (R.con0 >> 12 & 7) | (R.con0 >> 1 & 8);
            {
                uint16_t bg = blank ? 0 : R.c565[0];
                a = wx0 > from ? wx0 : from; b = wx1 < to ? wx1 : to;
                if (!have || !bpu) { b = a; }
                if (a >= b) { for (x = from; x < to; x++) out[x] = bg; from = to; continue; }
                for (x = from; x < a; x++) out[x] = bg;
                for (x = b; x < to; x++) out[x] = bg;
            }
            xor = R.con4 >> 8;
            ehb = bpu == 6 && !(R.con0 & 0xC00) && !(R.con2 & 0x200) && L.planes == 6;
            if (R.con0 & 0x800) {
                const uint32_t *h = hams(bpu <= 6, (unsigned)xor & 0x3F); const uint8_t *q = px + a; uint16_t *o = out + a, *oe = out + b; uint32_t c;
                if (!hy) ham = to565(R.rgb[0]);
                hy = 1;
                for (c = ham; o < oe; ) { uint32_t k = h[*q++]; c = (c & k >> 16) | (uint16_t)k; *o++ = (uint16_t)c; }
                ham = c;
            } else {
                const uint16_t *c = colours(bpu, ehb); const uint8_t *q = px + a; uint16_t *o = out + a, *oe = out + b - 3;
                for (; o < oe; o += 4, q += 4) { o[0] = c[q[0]]; o[1] = c[q[1]]; o[2] = c[q[2]]; o[3] = c[q[3]]; }
                for (oe += 3; o < oe; ) *o++ = c[*q++];
            }
            from = to;
        }
    }
    for (i = 0; i < 8; i++) show(i, 2000);
    if (nvis) sprites_draw(out, r, have, L.window ? wx0 : 0, L.window ? wx1 : 0);
    video_line(y, r, LINE);
}
static void sprites_draw(uint16_t *out, int r, int have, int from, int to)
{
    static uint8_t val[8][FB_W + 160];                          /* only for collisions and pairs */
    const uint8_t *px = pix + EDGE * 2;
    int i, k, res = R.con3 >> 6 & 3, px_w = r == 2 ? (res >= 2 ? 1 : 2) : 1, dpf = R.con0 >> 10 & 1;
    int p1 = R.con2 & 7, p2 = R.con2 >> 3 & 7;
    unsigned eb = (R.con4 >> 4 & 15) << 4, ob = (R.con4 & 15) << 4;
    (void)val;
    if (R.con3 & 2 && R.con0 & 1) { from = 0; to = XN * r; }    /* sprites on the border */
    if (r == 1 && res >= 2) res = 9;                            /* small ones on a coarse line: every second pixel */
    for (k = nvis; k--; ) {
        shown *s = &vis[k];
        shown *o = NULL;
        int n = s->n, x = (s->x0 - X0) * r, pair = n >> 1;
        int front1 = pair < p1, front2 = pair < p2;
        if (n & 1) {
            if (s->ctl & 0x80) {                                /* attached: drawn with its even one, or alone */
                for (i = 0; i < nvis; i++) if (vis[i].n == n - 1 && vis[i].x0 == s->x0) { o = &vis[i]; break; }
                if (o) continue;
            }
        } else for (i = 0; i < nvis; i++) if (vis[i].n == n + 1 && (vis[i].ctl & 0x80) && vis[i].x0 == s->x0) { o = &vis[i]; break; }
        if (r == 2 && res >= 2) x += s->ctl >> 4 & 1;
        {
            int alone = !o && (n & 1) && (s->ctl & 0x80), look = have && (dpf || !front2), j;
            const uint16_t *cs = &R.c565[o || alone ? ob : ((n & 1 ? ob : eb) + (unsigned)pair * 4) & 255];
            for (j = 0; j < s->w; j++) {
                const uint32_t *a = spread[s->a[j]], *b = spread[s->b[j]]; uint32_t v[2]; const uint8_t *q = (const uint8_t *)v;
                if (!(s->a[j] | s->b[j] | (o ? o->a[j] | o->b[j] : 0))) continue;
                v[0] = a[0] | b[0] << 1; v[1] = a[1] | b[1] << 1;
                if (o) { a = spread[o->a[j]]; b = spread[o->b[j]]; v[0] |= a[0] << 2 | b[0] << 3; v[1] |= a[1] << 2 | b[1] << 3; }
                else if (alone) { v[0] <<= 2; v[1] <<= 2; }
                if (res != 9 && !dpf && x + j * 8 * px_w >= from && x + (j * 8 + 8) * px_w <= to) {
                    uint16_t *d = out + x + j * 8 * px_w; const uint8_t *g = px + x + j * 8 * px_w; int half;
                    for (half = 0; half < 2; half++, q += 4, d += 4 * px_w, g += 4 * px_w) {
                        if (!v[half]) continue;
                        if (px_w == 1) {
                            if (!look) { if (q[0]) d[0] = cs[q[0]]; if (q[1]) d[1] = cs[q[1]]; if (q[2]) d[2] = cs[q[2]]; if (q[3]) d[3] = cs[q[3]]; }
                            else for (i = 0; i < 4; i++) if (q[i] && !g[i]) d[i] = cs[q[i]];
                        } else for (i = 0; i < 4; i++) if (q[i]) { const uint16_t c = cs[q[i]]; if (!look || !g[i * 2]) d[i * 2] = c; if (!look || !g[i * 2 + 1]) d[i * 2 + 1] = c; }
                    }
                    continue;
                }
                for (i = j * 8; i < j * 8 + 8; i++) {
                    unsigned k = *q++; int at, w;
                    if (!k) continue;
                    at = res == 9 ? x + (i >> 1) : x + i * px_w;
                    for (w = res == 9 ? 1 : px_w; w--; at++) {
                        if (at < from || at >= to) continue;
                        if (look) {
                            unsigned g = px[at];
                            if (g) {
                                if (!dpf) continue;
                                { int in1 = (g & 0x55) != 0, in2 = (g & 0xAA) != 0;
                                  if (R.con2 & 0x40) { if (in2 ? !front2 : !front1) continue; } else if (in1 ? !front1 : !front2) continue; }
                            }
                        }
                        out[at] = cs[k];
                    }
                }
            }
        }
    }
    /* collisions, while somebody asks for them */
    if (clx_read && frames - clx_read < 50) {
        static uint8_t hit[FB_W];
        unsigned cc = R.clxcon;
        memset(hit, 0, sizeof hit);
        for (k = 0; k < nvis; k++) {
            shown *s = &vis[k];
            int bits = s->w * 8, x = (s->x0 - X0) * r, g = s->n >> 1;
            if ((s->n & 1) && !(cc >> (12 + g) & 1)) continue;
            for (i = 0; i < bits; i++) {
                int b = 7 - (i & 7), at = x + i * r;
                if (at < 0 || at >= XN * r || !((s->a[i >> 3] | s->b[i >> 3]) >> b & 1)) continue;
                hit[at] |= (uint8_t)(1 << g);
            }
        }
        for (i = 0; i < XN * r; i++) if (hit[i]) {
            unsigned h = hit[i], q = have ? px[i] : 0, en = cc >> 6 & 63, m = cc & 63;
            int o1 = !(((q ^ m) & en) & 0x15), o2 = !(((q ^ m) & en) & 0x2A);
            if (o1) clx |= h << 1; if (o2) clx |= h << 5;
            if ((h & 3) == 3) clx |= 1 << 9; if ((h & 5) == 5) clx |= 1 << 10; if ((h & 9) == 9) clx |= 1 << 11;
            if ((h & 6) == 6) clx |= 1 << 12; if ((h & 10) == 10) clx |= 1 << 13; if ((h & 12) == 12) clx |= 1 << 14;
        }
    }
}
uint32_t lisa_clxdat(void) { uint32_t v = clx | 0x8000; clx = 0; clx_read = frames ? frames : 1; return v; }
void lisa_frame(void) { video_frame(); fb_y0 = FB_H; fb_y1 = 0; fb_x0 = XN; fb_x1 = 0; }
void lisa_state(state_fn *f) { stale = 1; nch = 9; S_(R); S_(clx); S_(clx_read); S_(vis); S_(nvis); S_(shown_to); }
