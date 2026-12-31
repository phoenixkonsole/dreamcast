/* Lisa: makes a line of the picture out of bitplanes, sprites and colours, once the line is over.
 * R is what Lisa knows at the place in the line that is being drawn; the log of the line brings it up to date. */
#include "cd32.h"
#include "chip.h"
uint16_t *fb;
uint8_t fb_wide[FB_H];
int fb_lines, fb_x0, fb_x1, fb_y0, fb_y1, fb_skip, fb_changed;
#define X0 105                          /* the first pixel of a line of fb, counted as DIWSTRT does */
#define XN 368
#define EDGE 64                         /* room before and behind the line for pixels nobody sees */
typedef struct { uint16_t pos, ctl; uint8_t a[8], b[8], w, armed, shown; } rsprite;
static struct {
    uint16_t con0, con1, con2, con3, con4, clxcon;
    uint32_t rgb[256];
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

static inline uint16_t to565(uint32_t c) { return (uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 31)); }
void lisa_reset(void)
{
    int i, b;
    for (i = 0; i < 256; i++) for (b = 0; b < 8; b++) ((uint8_t *)spread[i])[b] = (uint8_t)(i >> (7 - b) & 1);
    memset(&R, 0, sizeof R);
    R.con3 = 0x0C00; R.con4 = 0x0011;
    fb_y0 = FB_H; fb_y1 = 0; fb_x0 = XN; fb_x1 = 0;
}
uint32_t lisa_color(unsigned r)
{
    if (!(R.con2 & 0x100)) return 0xFFFF;
    { uint32_t c = R.rgb[(r - 0x180) / 2 + (R.con3 >> 13) * 32]; if (R.con3 & 0x200) return (c >> 8 & 0xF00) | (c >> 4 & 0xF0) | (c & 15); return (c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 15); }
}
static void apply(unsigned r, unsigned v)
{
    if (r >= 0x180 && r < 0x1C0) {
        unsigned i = (r - 0x180) / 2 + (R.con3 >> 13) * 32;
        uint32_t c = (v & 0xF00) << 8 | (v & 0xF0) << 4 | (v & 15);
        if (R.con3 & 0x200) c |= R.rgb[i] & 0xF0F0F0; else c |= c << 4;
        if (R.rgb[i] != c) { R.rgb[i] = c; R.c565[i] = to565(c); fb_changed = 1; }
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
static void show(int n, int x)
{
    rsprite *s = &R.s[n];
    int at = (s->pos & 255) << 1 | (s->ctl & 1);
    if (!s->armed || at >= x || at < s->shown * 2 || nvis >= 32) return;
    {
        shown *o = &vis[nvis++];
        o->n = (uint8_t)n; o->pos = s->pos; o->ctl = s->ctl; o->w = s->w; o->x0 = (int16_t)(at + 1); memcpy(o->a, s->a, 8); memcpy(o->b, s->b, 8);
    }
}
static uint16_t shown_to[8];
static void sprite_write(unsigned r, unsigned v, int x)
{
    int n = (r - 0x140) >> 3;
    rsprite *s = &R.s[n];
    s->shown = 0;
    { int at = (s->pos & 255) << 1 | (s->ctl & 1); if (at >= shown_to[n]) show(n, x); }
    shown_to[n] = (uint16_t)x;
    switch (r & 7) {
    case 0: s->pos = (uint16_t)v; break;
    case 2: s->ctl = (uint16_t)v; s->armed = 0; break;
    case 4: { int i; for (i = 0; i < 8; i += 2) { s->a[i] = (uint8_t)(v >> 8); s->a[i + 1] = (uint8_t)v; } s->armed = 1; if (!s->w) s->w = 2; break; }
    case 6: { int i; for (i = 0; i < 8; i += 2) { s->b[i] = (uint8_t)(v >> 8); s->b[i + 1] = (uint8_t)v; } break; }
    }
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
static void chunky(uint8_t *out, unsigned set, int bytes)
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
/* the delay of a playfield in pixels of the output */
static int delay(unsigned c, int z, int r)
{
    int d = (int)(c & 15) | (int)(c >> 10 & 3) << 4, m = (L.res == 2 ? 4 : L.res ? 8 : 16) * ((C.fmode & 3) == 3 ? 4 : (C.fmode & 3) ? 2 : 1) - 1;
    (void)z;
    return ((d & m) << (r - 1)) | (r == 2 ? (int)(c >> 9 & 1) : 0);
}
static void sprites_draw(uint16_t *out, int r, int raw0, int from, int to);

static int row_of(void) { return vpos - (ntsc ? 18 : 28); }
void lisa_line(void)
{
    int y = row_of(), r, i, x, blank = 0, wx0, wx1, have = 0;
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
    if (y < 0 || y >= FB_H || y >= (ntsc ? 240 : FB_H) || fb_skip || !fb) {
        for (i = 0; i < L.n; i++) { unsigned g = L.e[i].r; if (g >= 0x140 && g < 0x180) sprite_write(g, L.e[i].v, 2000); else apply(g, L.e[i].v); }
        return;
    }
    r = 1;
    if (L.planes && L.res) r = 2;
    out = fb + y * FB_W;
    if (fb_wide[y] != r) fb_wide[y] = (uint8_t)r;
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
        int u = L.unit, start = ((L.ddf - 0x18 + u - 1) / u * u + 0x18) * 2 + 17 - X0, d1 = delay(0, 0, r), d2, bytes = L.bytes, at, most;
        unsigned c1 = R.con1;
        for (i = 0; i < L.n && L.e[i].h * 2 < L.ddf * 2 + 16; i++) if (L.e[i].r == 0x102) c1 = L.e[i].v;
        d1 = delay((c1 & 0x0F) | (c1 & 0x0C00) | (c1 & 0x300), 0, r); d2 = delay((c1 >> 4 & 0x0F) | (c1 >> 4 & 0x0C00) | (c1 >> 4 & 0x300), 0, r);
        if (L.res == 1 && u == 8) start -= 8;                   /* its first pixels are there earlier */
        if (L.res == 2 && u == 8) start -= 12;
        start *= r;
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
            if (start < -EDGE) start = -EDGE;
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
        if (y < fb_y0) fb_y0 = y; if (y + 1 > fb_y1) fb_y1 = y + 1;
        if (wx0 / r < fb_x0) fb_x0 = wx0 / r; if (wx1 / r > fb_x1) fb_x1 = wx1 / r;
    }
    /* the line in pieces: from one write to the next */
    {
        int e = 0, from = 0, w = XN * r, hy = 0;
        uint32_t ham = R.rgb[0];
        while (from < w || e < L.n) {
            int to = w, a, b, bpu, ehb, dpf, xor;
            while (e < L.n) {
                int at = (L.e[e].h * 2 + 1 - X0) * r;
                if (at > from && from < w) { to = at < w ? at : w; break; }
                { unsigned g = L.e[e].r; if (g >= 0x140 && g < 0x180) sprite_write(g, L.e[e].v, L.e[e].h * 2); else apply(g, L.e[e].v); }
                e++;
            }
            if (from >= w) { if (e >= L.n) break; continue; }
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
            dpf = R.con0 >> 10 & 1; xor = R.con4 >> 8;
            ehb = bpu == 6 && !(R.con0 & 0xC00) && !(R.con2 & 0x200) && L.planes == 6;
            if (R.con0 & 0x800) {
                int six = bpu <= 6;
                if (!hy) { for (x = wx0; x < a; x++) ; ham = R.rgb[0]; }
                hy = 1;
                for (x = a; x < b; x++) {
                    unsigned v = px[x], k, d;
                    if (six) { k = v >> 4 & 3; d = v & 15; d |= d << 4; if (k == 0) { ham = R.rgb[v & 15]; out[x] = to565(ham); continue; } }
                    else { k = v & 3; d = v >> 2; if (k == 0) { ham = R.rgb[d ^ (unsigned)(xor & 0x3F)]; out[x] = to565(ham); continue; } d = v & 0xFC; }
                    if (six) { if (k == 1) ham = (ham & 0xFFFF00) | d; else if (k == 2) ham = (ham & 0x00FFFF) | d << 16; else ham = (ham & 0xFF00FF) | d << 8; }
                    else { if (k == 1) ham = (ham & 0xFFFF03) | d; else if (k == 2) ham = (ham & 0x03FFFF) | d << 16; else ham = (ham & 0xFF03FF) | d << 8; }
                    out[x] = to565(ham);
                }
            } else if (dpf) {
                static uint8_t map1[256], map2[256]; static uint16_t col[256]; static int made;
                static const uint8_t ofs[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
                int o2 = ofs[R.con3 >> 10 & 7];
                if (!made) { for (x = 0; x < 256; x++) { map1[x] = (uint8_t)((x & 1) | (x >> 1 & 2) | (x >> 2 & 4) | (x >> 3 & 8)); map2[x] = (uint8_t)((x >> 1 & 1) | (x >> 2 & 2) | (x >> 3 & 4) | (x >> 4 & 8)); } made = 1; }
                (void)col;
                if (R.con2 & 0x40) for (x = a; x < b; x++) { unsigned v = px[x], p = map2[v]; out[x] = R.c565[p ? p + (unsigned)o2 : map1[v]]; }
                else for (x = a; x < b; x++) { unsigned v = px[x], p = map1[v]; out[x] = R.c565[p ? p : map2[v] ? map2[v] + (unsigned)o2 : 0]; }
            } else if (ehb) for (x = a; x < b; x++) { unsigned v = px[x]; out[x] = v & 32 ? (uint16_t)(R.c565[v & 31] >> 1 & 0x7BEF) : R.c565[v]; }
            else if (xor) for (x = a; x < b; x++) out[x] = R.c565[px[x] ^ xor];
            else {
                const uint16_t *c = R.c565; const uint8_t *q = px + a; uint16_t *o = out + a, *oe = out + b - 3;
                for (; o < oe; o += 4, q += 4) { o[0] = c[q[0]]; o[1] = c[q[1]]; o[2] = c[q[2]]; o[3] = c[q[3]]; }
                for (oe += 3; o < oe; ) *o++ = c[*q++];
            }
            from = to;
        }
    }
    for (i = 0; i < 8; i++) { int at = (R.s[i].pos & 255) << 1 | (R.s[i].ctl & 1); if (R.s[i].armed && at >= shown_to[i]) show(i, 2000); }
    if (nvis) sprites_draw(out, r, have, L.window ? wx0 : 0, L.window ? wx1 : 0);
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
        int n = s->n, bits = s->w * 8, x = (s->x0 - X0) * r, pair = n >> 1;
        int front1 = pair < p1, front2 = pair < p2;
        if (n & 1) {
            if (s->ctl & 0x80) {                                /* attached: drawn with its even one, or alone */
                for (i = 0; i < nvis; i++) if (vis[i].n == n - 1 && vis[i].x0 == s->x0) { o = &vis[i]; break; }
                if (o) continue;
            }
        } else for (i = 0; i < nvis; i++) if (vis[i].n == n + 1 && (vis[i].ctl & 0x80) && vis[i].x0 == s->x0) { o = &vis[i]; break; }
        if (r == 2 && res >= 2) x += s->ctl >> 4 & 1;
        for (i = 0; i < bits; i++) {
            int b = 7 - (i & 7), j = i >> 3;
            unsigned v = (unsigned)(s->a[j] >> b & 1) | (unsigned)(s->b[j] >> b & 1) << 1, c;
            int at, w;
            if (o) v |= (unsigned)(o->a[j] >> b & 1) << 2 | (unsigned)(o->b[j] >> b & 1) << 3;
            else if ((n & 1) && (s->ctl & 0x80)) v <<= 2;
            if (!v) continue;
            c = o || ((n & 1) && (s->ctl & 0x80)) ? ob + v : ((n & 1) ? ob : eb) + (unsigned)pair * 4 + v;
            at = res == 9 ? x + (i >> 1) : x + i * px_w;
            for (w = res == 9 ? 1 : px_w; w--; at++) {
                if (at < from || at >= to) continue;
                if (have) {
                    unsigned q = px[at];
                    if (q) {
                        if (!dpf) { if (!front2) continue; }
                        else {
                            int in1 = (q & 0x55) != 0, in2 = (q & 0xAA) != 0;
                            if (R.con2 & 0x40) { if (in2 ? !front2 : !front1) continue; } else if (in1 ? !front1 : !front2) continue;
                        }
                    }
                }
                out[at] = R.c565[c & 255];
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
