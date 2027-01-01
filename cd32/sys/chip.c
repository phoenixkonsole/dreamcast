/* Agnus and Lisa: interrupts, copper, blitter, and when what is fetched. The picture itself: lisa.c. */
#include "cd32.h"
#include "chip.h"
#ifdef CD32_TRACE
#include <stdio.h>
#include <stdlib.h>
#endif
uint16_t dmacon, intena, intreq, adkcon;
int vpos, lines = 313, lof = 1;
uint32_t line_at;
chip_regs C;
line_log L;
static uint16_t serper;
static uint8_t blt_busy;
static uint32_t blt_end, busy_loop;      /* busy_loop: where the program waits for it */
static uint8_t blt_lazy;               /* nobody waits for the interrupt: what its end does is done when somebody looks */
static inline void blit_settle(uint32_t t) { if (blt_lazy && (int32_t)(t - blt_end) >= 0) { blt_lazy = 0; blt_busy = 0; intreq |= 1u << INT_BLIT; } }
static int hpos(void) { int h = (int)(now() - line_at); return h < 0 ? 0 : h > LINE_CCK - 1 ? LINE_CCK - 1 : h; }

/* ---------------------------------------------------------------- interrupts */
void irq_update(void)
{
    static const uint8_t lev[14] = { 1, 1, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6 };
    unsigned p = intreq & intena & 0x3FFF;
    int l = 0;
    if (p && (intena & 0x4000)) l = lev[31 - __builtin_clz(p)];
    cpu_ipl(l);
}
void intreq_set(int bit) { intreq |= (uint16_t)(1u << bit); irq_update(); }

static inline void log_add(int h, unsigned r, unsigned v)
{
    int i = L.n;
    if (fb_skip) { lisa_now(h, r, v); return; }                 /* nobody sees this picture: no need to know when */
    if (i >= LOG_MAX) { lisa_catch_up(h); i = L.n; }
    for (; i && L.e[i - 1].h > h; i--) L.e[i] = L.e[i - 1];
    L.e[i].h = (int16_t)h; L.e[i].r = (uint16_t)r; L.e[i].v = (uint16_t)v; L.n++;
}
/* ---------------------------------------------------------------- the copper */
static struct { uint32_t pc, at; uint8_t on, skip, danger; } cop;
static void cop_next(uint32_t at) { cop.at = at; ev_set(EV_COP, at); }
static void cop_start(int which) { cop.pc = which ? C.cop2lc : C.cop1lc; cop.on = 1; cop.skip = 0; cop_next(now() + 4); }
/* when does the beam reach this? from line v, position h; 0: not in this frame */
static int cop_reach(int v, int h, unsigned w1, unsigned w2, uint32_t *at)
{
    int vp = w1 >> 8, hp = w1 & 0xFE, vm = (w2 >> 8 & 0x7F) | 0x80, hm = w2 & 0xFE, first = v;
    for (; v < lines; v++, h = 0) {
        int bv = v & 255 & vm, wv = vp & vm;
        if (bv > wv) { *at = line_at + (uint32_t)((v - first) * LINE_CCK + h); return 1; }
        if (bv < wv) {
            if (vm == 0xFF) { int to = v - (v & 255) + wv; if (to > v) v = to - 1; }
            continue;
        }
        if (hm == 0xFE) { h = (h + 1) & ~1; if (h < hp) h = hp; if (h < 0xE4) { *at = line_at + (uint32_t)((v - first) * LINE_CCK + h); return 1; } }
        else for (h = (h + 1) & ~1; h < 0xE4; h += 2) if ((h & hm) >= (hp & hm)) { *at = line_at + (uint32_t)((v - first) * LINE_CCK + h); return 1; }
    }
    return 0;
}
/* All the copper does up to the end of this line happens at once; the writes carry their times. */
void copper_event(void)
{
    uint32_t end = line_at + LINE_CCK, t = cop.at;
    if ((int32_t)(t - clk) < 0) t = clk;
    while (cop.on) {
        unsigned w1, w2;
        if ((dmacon & 0x280) != 0x280) { cop.at = t; return; }  /* goes on when the DMA does */
        if ((int32_t)(t - end) >= 0) { cop_next(t); return; }
        w1 = rd16(ram + CHIPA(cop.pc)); w2 = rd16(ram + CHIPA(cop.pc + 2)); cop.pc += 4;
        if (ONLY_SEEN(w1) && !cop.skip) {                       /* a colour or so: most of all, and often many of them */
            int n = (int)(end - t + 3) >> 2, h = (int)(t - line_at), i = L.n;
            if (fb_skip) {                                      /* nobody sees when they come */
                const uint16_t *p = (const uint16_t *)(const void *)(ram + CHIPA(cop.pc - 4)), *e = p + n * 2;
                if (e > (const uint16_t *)(const void *)(ram + CHIP_SIZE)) e = p + 2;
                n = lisa_colours(p, e); cop.pc += (uint32_t)(n - 1) * 4; t += (uint32_t)n * 4;
                continue;
            }
            if (i + n > LOG_MAX || (i && L.e[i - 1].h > h + 4)) { t += 4; log_add(h + 4, w1 & 0x1FE, w2); continue; }
            {
                const uint16_t *p = (const uint16_t *)(const void *)(ram + CHIPA(cop.pc)), *const stop = (const uint16_t *)(const void *)(ram + CHIP_SIZE - 4), *p0 = p;
                const int late = (L.bpl ? L.ddf : C.ddfstrt) + 8;
                for (;;) {
                    h += 4; w1 &= 0x1FE;
                    /* of many BPLCON1 behind the one that counts for the line only the last means anything */
                    if (w1 == 0x102 && i && L.e[i - 1].r == 0x102 && L.e[i - 1].h >= late) { L.e[i - 1].v = (uint16_t)w2; L.e[i - 1].h = (int16_t)h; }
                    else if (w1 != 0x1FE && !(i && L.e[i - 1].r == w1 && L.e[i - 1].v == w2)) {        /* and the same again is nothing */ L.e[i].h = (int16_t)h; L.e[i].r = (uint16_t)w1; L.e[i++].v = (uint16_t)w2; }
                    if (!--n || p >= stop) break;
                    w1 = BE16(p[0]); if (!ONLY_SEEN(w1)) break;
                    w2 = BE16(p[1]); p += 2;
                }
                cop.pc += (uint32_t)(p - p0) * 2; L.n = i; t = line_at + (uint32_t)h;
            }
            continue;
        }
        if (!(w1 & 1)) {                                        /* MOVE */
            unsigned r = w1 & 0x1FE;
            t += 4;
            if (cop.skip) { cop.skip = 0; continue; }
            if (r < 0x80 && !(cop.danger && r >= 0x40)) { cop.on = 0; return; }
            if (r == 0x88 || r == 0x8A) { cop.pc = r == 0x88 ? C.cop1lc : C.cop2lc; t += 2; continue; }
#ifdef CD32_TRACE
            { static uint32_t n[256]; static int at = -1; if (at < 0) at = getenv("HOT") ? atoi(getenv("HOT")) : 0; if (at && (int)frames >= at) { if ((int)frames < at + 50) n[r >> 1]++; else { int k; fprintf(stderr, "COPPER"); for (k = 0; k < 256; k++) if (n[k] >= 50) fprintf(stderr, " %03x:%u", k * 2, n[k] / 50); fprintf(stderr, "\n"); at = 0; } } }
#endif
            chip_write(r, w2, (int)(t - line_at));
            continue;
        }
        {
            uint32_t at;
            int h = (int)(t - line_at);
            if (!(w2 & 0x8000) && blt_busy && (int32_t)(blt_end - t) > 0) {     /* also waits for the blitter */
                if (w2 & 1) { t += 4; continue; }               /* SKIP: not yet */
                cop.pc -= 4; cop_next(blt_end + 1); return;
            }
            if (w2 & 1) {                                       /* SKIP */
                t += 4;
                cop.skip = cop_reach(vpos, h, w1, w2, &at) && (int32_t)(at - t) <= 0;
                continue;
            }
            cop.skip = 0;
            if (!cop_reach(vpos, h, w1, w2, &at)) { cop.on = 0; return; }
            t = at + 2;
            if ((int32_t)(t - line_at - 4) < h) t = line_at + (uint32_t)h + 4;
        }
    }
}

/* ---------------------------------------------------------------- the blitter */
static inline uint32_t minterm(unsigned mt, uint32_t a, uint32_t b, uint32_t c)
{
    switch (mt) {
    case 0x00: return 0;
    case 0xF0: return a;
    case 0xCC: return b;
    case 0xAA: return c;
    case 0xCA: return (a & b) | (~a & c);
    case 0xE2: return (c & ~b) | (a & b);
    case 0xFC: return a | b;
    case 0xFA: return a | c;
    case 0xC0: return a & b;
    case 0xA0: return a & c;
    case 0x0A: return ~a & c;
    case 0x0C: return ~a & b;
    case 0x5A: return a ^ c;
    case 0x3C: return a ^ b;
    case 0xEA: return (a & b) | c;
    case 0xFE: return a | b | c;
    case 0x0F: return ~a;
    case 0xFF: return ~0u;
    }
    {
        uint32_t r = 0;
        if (mt & 1) r |= ~a & ~b & ~c; if (mt & 2) r |= ~a & ~b & c; if (mt & 4) r |= ~a & b & ~c; if (mt & 8) r |= ~a & b & c;
        if (mt & 16) r |= a & ~b & ~c; if (mt & 32) r |= a & ~b & c; if (mt & 64) r |= a & b & ~c; if (mt & 128) r |= a & b & c;
        return r;
    }
}
static uint32_t blit_line(int h)
{
    unsigned c0 = C.bltcon0, c1 = C.bltcon1, sh = c0 >> 12, bsh = c1 >> 12, mt = c0 & 255, n = (unsigned)h;
    uint32_t ap = C.bltpt[0], cp = C.bltpt[2], dp = C.bltpt[3], bdat = C.bltdat[1], z = 0;
    int sign = c1 >> 6 & 1, one = 0;
    int16_t acc = (int16_t)ap;
    bdat = (bdat >> bsh | bdat << (16 - bsh)) & 0xFFFF;
    while (h--) {
        uint32_t c = c0 & 0x200 ? rd16(ram + CHIPA(cp)) : C.bltdat[2], a = (C.bltdat[0] & C.bltafwm) >> sh, b = bdat & 1 ? 0xFFFF : 0, d;
        if (c1 & 2) { if (one) a = 0; }                         /* one dot a line: for filling */
        d = minterm(mt, a, b, c) & 0xFFFF;
        one = 1;
        if (c0 & 0x100) { uint32_t q = CHIPA(dp); wr16(ram + q, d); mem_dirty(q, 2); }
        z |= d;
        bdat = (bdat << 1 | bdat >> 15) & 0xFFFF;
        /* the next dot */
#define X_RIGHT do { if (++sh > 15) { sh = 0; cp += 2; } } while (0)
#define X_LEFT do { if (sh-- == 0) { sh = 15; cp -= 2; } } while (0)
#define Y_DOWN do { cp += (uint32_t)(int32_t)C.bltmod[2]; one = 0; } while (0)
#define Y_UP do { cp -= (uint32_t)(int32_t)C.bltmod[2]; one = 0; } while (0)
        if (!sign) { if (c0 & 0x800) acc = (int16_t)(acc + C.bltmod[0]); if (c1 & 16) { if (c1 & 8) Y_UP; else Y_DOWN; } else { if (c1 & 8) X_LEFT; else X_RIGHT; } }
        else if (c0 & 0x800) acc = (int16_t)(acc + C.bltmod[1]);
        if (c1 & 16) { if (c1 & 4) X_LEFT; else X_RIGHT; } else { if (c1 & 4) Y_UP; else Y_DOWN; }
        sign = acc < 0;
        dp = cp;
    }
    C.bltpt[0] = (ap & ~0xFFFFu) | (uint16_t)acc; C.bltpt[2] = cp; C.bltpt[3] = dp;
    C.bltcon0 = (uint16_t)((c0 & 0x0FFF) | sh << 12);
    C.bltcon1 = (uint16_t)((c1 & ~0x40u) | (sign ? 0x40 : 0));
    C.bltzero = !z;
    return n * 4 + 2;
}
/* what a blit works with; the rows are done by loops that exist once for each common use of the channels */
typedef struct { uint32_t p[4], oa, ob; int32_t m[4]; int w, desc, fill, fc; unsigned use, mt, ash, bsh; } blit_job;
/* every combination of A, B and C by itself: which of them is chosen, not eight products */
#define PICK(s, y, n) (((y) ^ (n)) & (s) ^ (n))
static uint32_t __attribute__((noinline)) blit_any(unsigned mt, uint32_t a, uint32_t b, uint32_t c)
{
#define BOTH(i) (mt >> (i) & 1 ? (mt >> (i) & 2 ? ~0u : ~c) : mt >> (i) & 2 ? c : 0)
    return PICK(a, PICK(b, BOTH(6), BOTH(4)), PICK(b, BOTH(2), BOTH(0)));
}
static inline __attribute__((always_inline)) uint32_t blit_rows(blit_job *j, int h, const unsigned use, const unsigned mt, const int desc, const int fill)
{
    const int w = j->w, step = desc ? -2 : 2, ash = (int)j->ash, bsh = (int)j->bsh, x = fill > 1;
    uint32_t a = j->p[0], b = j->p[1], c = j->p[2], d = j->p[3], ao = j->oa, bo = j->ob, z = 0;
    uint32_t adat = C.bltdat[0], bdat = C.bltdat[1], cdat = C.bltdat[2], bh = C.bltbhold;
    const uint32_t fwm = C.bltafwm, lwm = C.bltalwm;
    uint8_t *const m = ram;
    uint32_t k0 = 0, k1 = 0, k2 = 0, k3 = 0, x0 = 0, x1 = 0, x2 = 0, x3 = 0;     /* what A and B choose from: k, and where C turns it over */
    if (mt == 1) {
        const unsigned t = j->mt; const uint32_t c0 = use & 2 ? 0 : cdat;
#define KX(k, x, i) k = 0u - (t >> (i) & 1); x = k ^ (0u - (t >> ((i) + 1) & 1)); k ^= c0 & x
        KX(k0, x0, 0); KX(k1, x1, 2); KX(k2, x2, 4); KX(k3, x3, 6);
#undef KX
    }
    for (; h--; ) {
        uint32_t d0 = d; int i = w, fc = j->fc; uint32_t first = fwm;
        do {
            uint32_t av, r;
            if (use & 8) { adat = rd16(m + CHIPA(a)); a += (uint32_t)step; }
            av = adat & first; first = 0xFFFF;
            if (i == 1) av &= lwm;
            { uint32_t t = av; av = desc ? (av << 16 | ao) >> (16 - ash) : (ao << 16 | av) >> ash; ao = t; }
            if (use & 4) { bdat = rd16(m + CHIPA(b)); b += (uint32_t)step; bh = desc ? (bdat << 16 | bo) >> (16 - bsh) : (bo << 16 | bdat) >> bsh; bo = bdat; }
            if (use & 2) { cdat = rd16(m + CHIPA(c)); c += (uint32_t)step; }
            r = (mt == 0xCA ? PICK(av, bh, cdat) : mt == 0xF0 ? av : mt == 0xFC ? av | bh : mt == 0xFA ? av | cdat : mt == 0x0A ? cdat & ~av : mt == 0xF2 ? av | (cdat & ~bh) : mt == 0xE2 ? PICK(bh, av, cdat)
                : use & 2 ? PICK(av, PICK(bh, k3 ^ (cdat & x3), k2 ^ (cdat & x2)), PICK(bh, k1 ^ (cdat & x1), k0 ^ (cdat & x0))) : PICK(av, PICK(bh, k3, k2), PICK(bh, k1, k0))) & 0xFFFF;
            if (fill) { if (!r) r = fc ? 0xFFFF : 0; else { uint32_t f = r; f ^= f << 1; f ^= f << 2; f ^= f << 4; f ^= f << 8; if (fc) f = ~f; f &= 0xFFFF; fc = (int)(f >> 15); r = x ? f : f | r; } }
            z |= r;
            if (use & 1) { wr16(m + CHIPA(d), r); d += (uint32_t)step; }
        } while (--i);
        if (use & 1) { uint32_t q = CHIPA(d0), n = (uint32_t)w * 2; if (desc) q -= n - 2; if (q + n <= CHIP_SIZE) mem_dirty(q, n); }
        if (use & 8) a += (uint32_t)j->m[0];
        if (use & 4) b += (uint32_t)j->m[1];
        if (use & 2) c += (uint32_t)j->m[2];
        if (use & 1) d += (uint32_t)j->m[3];
    }
    C.bltdat[0] = (uint16_t)adat; C.bltdat[1] = (uint16_t)bdat; C.bltdat[2] = (uint16_t)cdat; C.bltbhold = (uint16_t)bh;
    j->p[0] = a; j->p[1] = b; j->p[2] = c; j->p[3] = d; j->oa = ao; j->ob = bo;
    return z;
}
#define ROWS(n, u, t) static uint32_t __attribute__((noinline)) n(blit_job *j, int h) { return blit_rows(j, h, u, t, 0, 0); }
ROWS(rows_fca, 15, 0xCA) ROWS(rows_ff2, 15, 0xF2) ROWS(rows_fe2, 15, 0xE2) ROWS(rows_9f0, 9, 0xF0) ROWS(rows_dfc, 13, 0xFC) ROWS(rows_bfa, 11, 0xFA) ROWS(rows_b0a, 11, 0x0A) ROWS(rows_7ca, 7, 0xCA)
ROWS(rows_f, 15, 1) ROWS(rows_b, 11, 1) ROWS(rows_d, 13, 1)
#undef ROWS
static uint32_t __attribute__((noinline)) rows_up(blit_job *j, int h) { return blit_rows(j, h, j->use, 1, 0, 0); }
static uint32_t __attribute__((noinline)) rows_down(blit_job *j, int h) { return blit_rows(j, h, j->use, 1, 1, 0); }
static uint32_t __attribute__((noinline)) down_d(blit_job *j, int h) { return blit_rows(j, h, 13, 1, 1, 0); }
static uint32_t __attribute__((noinline)) down_f(blit_job *j, int h) { return blit_rows(j, h, 15, 1, 1, 0); }
static uint32_t __attribute__((noinline)) rows_f9f0(blit_job *j, int h) { return blit_rows(j, h, 9, 0xF0, 1, j->fill); }
static uint32_t __attribute__((noinline)) rows_fill(blit_job *j, int h) { return blit_rows(j, h, j->use, 1, j->desc, j->fill); }
/* blits of one word a row: a column, which sine scrollers are made of */
static inline __attribute__((always_inline)) uint32_t column(blit_job *j, int h, const int useb, const int usec, const unsigned mt, const int desc)
{
    const uint8_t *a = ram + CHIPA(j->p[0]), *b = ram + CHIPA(j->p[1]), *c = ram + CHIPA(j->p[2]); uint8_t *d = ram + CHIPA(j->p[3]);
    const int s = desc ? -2 : 2, sa = s + j->m[0], sb = s + j->m[1], sc = s + j->m[2], sd = s + j->m[3], ash = (int)j->ash, bsh = (int)j->bsh;
    const uint32_t mask = C.bltafwm & C.bltalwm; uint32_t z = 0, ao = j->oa, bo = j->ob, raw = 0, bh = C.bltbhold, cv = C.bltdat[2], page = ~0u, code = 0;
    uint32_t k[4]; int i;
    if (mt == 1 && !usec) for (i = 0; i < 4; i++) k[i] = blit_any(j->mt, i & 2 ? ~0u : 0, i & 1 ? ~0u : 0, cv);
    do {
        uint32_t v, r;
        raw = rd16(a); a += sa; v = raw & mask;
        r = desc ? (v << 16 | ao) >> (16 - ash) : (ao << 16 | v) >> ash; ao = v;
        if (useb) { v = rd16(b); b += sb; bh = desc ? (v << 16 | bo) >> (16 - bsh) : (bo << 16 | v) >> bsh; bo = v; }
        if (usec) { cv = rd16(c); c += sc; }
        r = (mt == 0xF0 ? r : mt == 0xFC ? r | bh : mt == 0xCA ? PICK(r, bh, cv) : usec ? blit_any(j->mt, r, bh, cv) : PICK(r, PICK(bh, k[3], k[2]), PICK(bh, k[1], k[0]))) & 0xFFFF;
        z |= r; wr16(d, r);
        { const uint32_t at = (uint32_t)(d - ram); cd32_wrote(at, 2); if (at >> 8 != page) { page = at >> 8; code = code_map && code_map[page]; } if (code) code_written(at, 2); }
        d += sd;
    } while (--h);
    C.bltdat[0] = (uint16_t)raw; if (useb) { C.bltdat[1] = (uint16_t)bo; C.bltbhold = (uint16_t)bh; } if (usec) C.bltdat[2] = (uint16_t)cv;
    return z;
}
static uint32_t __attribute__((noinline)) col_9f0(blit_job *j, int h) { return column(j, h, 0, 0, 0xF0, 0); }
static uint32_t __attribute__((noinline)) col_dfc(blit_job *j, int h) { return column(j, h, 1, 0, 0xFC, 0); }
static uint32_t __attribute__((noinline)) col_dfc_down(blit_job *j, int h) { return column(j, h, 1, 0, 0xFC, 1); }
static uint32_t __attribute__((noinline)) col_fca(blit_job *j, int h) { return column(j, h, 1, 1, 0xCA, 0); }
static uint32_t __attribute__((noinline)) col_d(blit_job *j, int h) { return column(j, h, 1, 0, 1, 0); }
static uint32_t __attribute__((noinline)) col_d_down(blit_job *j, int h) { return column(j, h, 1, 0, 1, 1); }
static int blit_column(blit_job *j, int h, uint32_t *zero)
{
    uint32_t (*f)(blit_job *, int) = NULL; int i; const int s = j->desc ? -2 : 2;
    if (j->use == 9) { if (j->mt == 0xF0 && !j->desc) f = col_9f0; }
    else if (j->use == 13) f = j->mt == 0xFC ? j->desc ? col_dfc_down : col_dfc : j->desc ? col_d_down : col_d;
    else if (j->use == 15 && j->mt == 0xCA && !j->desc) f = col_fca;
    if (!f) return 0;
    for (i = 0; i < 4; i++) if (j->use & 8u >> i) {             /* all of it in the memory, without going round? */
        const int32_t p = (int32_t)CHIPA(j->p[i]), e = p + (h - 1) * (s + j->m[i]);
        if (e < 0 || e >= (int32_t)CHIP_SIZE) return 0;
    }
    *zero |= f(j, h);
    for (i = 0; i < 4; i++) if (j->use & 8u >> i) j->p[i] += (uint32_t)(h * (s + j->m[i]));
    return h;
}
/* A to D, moved by bits: what scrolls. The bits that come in from the row before, too. How many rows it did */
static int __attribute__((noinline)) blit_moved(blit_job *j, int h, uint32_t *zero)
{
    const int w = j->w, sh = (int)j->ash, up = 31 - sh, desc = j->desc; const uint32_t n = (uint32_t)w * 2; const int32_t whole = desc ? -(int32_t)n : (int32_t)n;
    const uint32_t lwm = C.bltalwm, fwm = C.bltafwm & (w == 1 ? lwm : 0xFFFF); const int last = lwm != 0xFFFF;
    uint32_t z = 0, was = j->oa; int y;
    for (y = 0; y < h; y++) {
        const uint32_t a = CHIPA(j->p[0]), d = CHIPA(j->p[3]), a0 = desc ? a - n + 2 : a, d0 = desc ? d - n + 2 : d; int k = w - 1; uint32_t v, o;
        if (a0 + n > CHIP_SIZE || d0 + n > CHIP_SIZE || (d0 < a0 + n && a0 < d0 + n && (desc ? d0 < a0 : d0 > a0))) break;
        C.bltdat[0] = (uint16_t)rd16(ram + (desc ? a0 : a0 + n - 2));
        if (!desc) {
            const uint16_t *p = (const uint16_t *)(const void *)(ram + a); uint16_t *q = (uint16_t *)(void *)(ram + d);
#define ONE(mask) do { v = BE16(*p++) & (mask); o = (was << 16 | v) >> sh & 0xFFFF; z |= o; *q++ = BE16(o); was = v; } while (0)
            ONE(fwm);
            if ((uintptr_t)q & 2 && k > 1) { ONE(0xFFFF); k--; }
            if ((uintptr_t)q & 2) ;
            else if (!((uintptr_t)p & 2)) for (; k >= 2 + last; k -= 2, p += 2, q += 2) { v = BE32(*(const uint32_t *)(const void *)p); o = was << 1 << up | v >> sh; z |= o; *(uint32_t *)(void *)q = BE32(o); was = v; }
            else for (; k >= 2 + last; k -= 2, p += 2, q += 2) { v = (uint32_t)BE16(p[0]) << 16 | BE16(p[1]); o = was << 1 << up | v >> sh; z |= o; *(uint32_t *)(void *)q = BE32(o); was = v; }
            for (; k; k--) ONE(k == 1 ? lwm : 0xFFFF);
#undef ONE
        } else {
            const uint16_t *p = (const uint16_t *)(const void *)(ram + a) + 1; uint16_t *q = (uint16_t *)(void *)(ram + d) + 1;
            was <<= 16;                                         /* here its upper bits come in from below */
#define ONE(mask) do { v = BE16(*--p) & (mask); o = (v << sh | was >> 1 >> up) & 0xFFFF; z |= o; *--q = BE16(o); was = v << 16; } while (0)
            ONE(fwm);
            if ((uintptr_t)q & 2 && k > 1) { ONE(0xFFFF); k--; }
            if ((uintptr_t)q & 2) ;
            else if (!((uintptr_t)p & 2)) for (; k >= 2 + last; k -= 2) { p -= 2; q -= 2; v = BE32(*(const uint32_t *)(const void *)p); o = v << sh | was >> 1 >> up; z |= o; *(uint32_t *)(void *)q = BE32(o); was = v; }
            else for (; k >= 2 + last; k -= 2) { p -= 2; q -= 2; v = (uint32_t)BE16(p[0]) << 16 | BE16(p[1]); o = v << sh | was >> 1 >> up; z |= o; *(uint32_t *)(void *)q = BE32(o); was = v; }
            for (; k; k--) ONE(k == 1 ? lwm : 0xFFFF);
#undef ONE
            was >>= 16;
        }
        was &= 0xFFFF;
        mem_dirty(d0, n); j->p[0] += (uint32_t)(whole + j->m[0]); j->p[3] += (uint32_t)(whole + j->m[3]);
    }
    if (y) j->oa = was;
    *zero |= z; return y;
}
static int __attribute__((noinline)) blit_wide(blit_job *j, int h, uint32_t *zero)
{
    const unsigned use = j->use, mt = j->mt; const int w = j->w; const uint32_t n = (uint32_t)w * 2, back = j->desc ? n - 2 : 0; const int32_t whole = j->desc ? -(int32_t)n : (int32_t)n;
    uint32_t z = *zero, k[3]; int y, i;
    k[0] = C.bltdat[0] * 0x10001u; k[1] = C.bltbhold * 0x10001u; k[2] = C.bltdat[2] * 0x10001u;
    for (i = 0; i < 3; i++) k[i] = (uint32_t)BE16(k[i] & 0xFFFF) * 0x10001u;
    for (y = 0; y < h; y++) {
        uint32_t at[4], bad = 0, odd; int c = w; const uint8_t *p[3]; uint8_t *d; int s[3];
        for (i = 0; i < 4; i++) if (use & 8u >> i) { at[i] = CHIPA(j->p[i]) - back; if (at[i] + n > CHIP_SIZE) bad = 1; }
        odd = at[3] & 2;
        for (i = 0; i < 3; i++) if (use & 8u >> i) {
            if (at[i] != at[3] && at[i] < at[3] + n && at[3] < at[i] + n) bad = 1;
            if ((at[i] & 2) != odd) bad = 1;
            p[i] = ram + at[i]; s[i] = -1;
        } else { p[i] = (const uint8_t *)&k[i]; s[i] = 0; }
        if (bad) break;
        for (i = 0; i < 3; i++) if (use & 8u >> i) C.bltdat[i] = (uint16_t)rd16(ram + (j->desc ? at[i] : at[i] + n - 2));
        d = ram + at[3];
        if (odd) {
            uint32_t v = blit_any(mt, *(const uint16_t *)(const void *)p[0], *(const uint16_t *)(const void *)p[1], *(const uint16_t *)(const void *)p[2]) & 0xFFFF;
            z |= v; *(uint16_t *)(void *)d = (uint16_t)v; d += 2; p[0] += 2 & s[0]; p[1] += 2 & s[1]; p[2] += 2 & s[2]; c--;
        }
        {
            const uint32_t *a = (const uint32_t *)(const void *)p[0], *b = (const uint32_t *)(const void *)p[1], *e = (const uint32_t *)(const void *)p[2]; uint32_t *o = (uint32_t *)(void *)d, v;
            const int sa = s[0] & 1, sb = s[1] & 1, se = s[2] & 1; int q = c >> 1;
#define LOOP(x) do { v = (x); a += sa; b += sb; e += se; z |= v; *o++ = v; } while (--q)
            if (q) switch (mt) {
            case 0xF0: LOOP(*a); break;
            case 0xFC: LOOP(*a | *b); break;
            case 0xFA: LOOP(*a | *e); break;
            case 0xFE: LOOP(*a | *b | *e); break;
            case 0xCA: LOOP(PICK(*a, *b, *e)); break;
            case 0xC0: LOOP(*a & *b); break;
            case 0x0A: LOOP(~*a & *e); break;
            case 0x0C: LOOP(~*a & *b); break;
            case 0x3C: LOOP(*a ^ *b); break;
            case 0x5A: LOOP(*a ^ *e); break;
            case 0xCC: LOOP(*b); break;
            case 0xAA: LOOP(*e); break;
            default: LOOP(blit_any(mt, *a, *b, *e));
            }
#undef LOOP
            if (c & 1) { v = blit_any(mt, *(const uint16_t *)(const void *)a, *(const uint16_t *)(const void *)b, *(const uint16_t *)(const void *)e) & 0xFFFF; z |= v; *(uint16_t *)(void *)o = (uint16_t)v; }
        }
        mem_dirty(at[3], n);
        for (i = 0; i < 4; i++) if (use & 8u >> i) j->p[i] += (uint32_t)(whole + j->m[i]);
    }
    if (y) { j->oa = C.bltdat[0]; if (use & 4) { j->ob = C.bltdat[1]; C.bltbhold = C.bltdat[1]; } }
    *zero = z; return y;
}
static uint32_t blit_area(int w, int h)
{
    static const uint8_t cost[16] = { 2, 2, 2, 3, 3, 3, 3, 4, 2, 2, 2, 3, 3, 3, 3, 4 };
    static const struct { uint16_t k; uint32_t (*f)(blit_job *, int); } known[] = { { 0xFCA, rows_fca }, { 0xFF2, rows_ff2 }, { 0xFE2, rows_fe2 }, { 0x9F0, rows_9f0 }, { 0xDFC, rows_dfc }, { 0xBFA, rows_bfa }, { 0xB0A, rows_b0a }, { 0x7CA, rows_7ca } };
    unsigned c0 = C.bltcon0, c1 = C.bltcon1, use = c0 >> 8 & 15, mt = c0 & 255;
    int desc = c1 >> 1 & 1, fill = c1 & 0x18 ? (c1 & 0x10 ? 2 : 1) : 0, y = 0;
    uint32_t z = 0;
    const uint32_t n = (uint32_t)w * 2;
    blit_job j;
    j.w = w; j.desc = desc; j.fill = fill; j.fc = c1 >> 2 & 1; j.use = use; j.mt = mt; j.ash = c0 >> 12; j.bsh = c1 >> 12; j.oa = j.ob = 0;
    { int i; for (i = 0; i < 4; i++) { j.p[i] = C.bltpt[i]; j.m[i] = desc ? -C.bltmod[i] : C.bltmod[i]; } }
    /* plain clearing and copying of whole words */
    if (!fill && !desc && use == 1 && (mt == 0 || (mt == 0xFF))) {
        for (; y < h; y++) {
            uint32_t d = CHIPA(j.p[3]);
            if (d + n > CHIP_SIZE) break;
            if (n > 64) memset(ram + d, (int)mt, n); else { uint16_t *q = (uint16_t *)(void *)(ram + d); int k = w; const uint16_t v = (uint16_t)(mt | mt << 8); do *q++ = v; while (--k); }
            mem_dirty(d, n); j.p[3] += n + (uint32_t)j.m[3]; if (mt) z = 1;
        }
    } else if (!fill && use == 1 && mt == 0xF0 && !j.ash) {     /* a word, again and again */
        const uint32_t v = C.bltdat[0], v0 = v & C.bltafwm & (w == 1 ? C.bltalwm : 0xFFFF), v1 = v & C.bltalwm; const int s = desc ? -1 : 1;
        for (; y < h; y++) {
            uint32_t d = CHIPA(j.p[3]), lo = desc ? d - n + 2 : d; uint16_t *q = (uint16_t *)(void *)(ram + d); int k = w - 2;
            if (lo + n > CHIP_SIZE) break;
            *q = BE16(v0); if (k >= 0) { for (; k; k--) *(q += s) = BE16(v); *(q += s) = BE16(v1); }
            mem_dirty(lo, n); j.p[3] += (uint32_t)((desc ? -(int)n : (int)n) + j.m[3]);
        }
        z = v0 | (w > 1 ? v1 : 0) | (w > 2 ? v : 0); j.oa = w > 1 ? v1 : v0;
    } else if (!fill && use == 9 && mt == 0xF0 && !j.ash && C.bltafwm == 0xFFFF && C.bltalwm == 0xFFFF) {
        for (; y < h; y++) {
            uint32_t a = CHIPA(j.p[0]), d = CHIPA(j.p[3]);
            if (desc) { a -= n - 2; d -= n - 2; }
            if (a + n > CHIP_SIZE || d + n > CHIP_SIZE || (d < a + n && a < d + n && (desc ? d < a : d > a))) break;
            if (!z) { uint32_t i; for (i = 0; i < n; i += 2) if (*(uint16_t *)(void *)(ram + a + i)) { z = 1; break; } }
            memmove(ram + d, ram + a, n); mem_dirty(d, n);
            C.bltdat[0] = (uint16_t)rd16(ram + (desc ? a : a + n - 2));
            j.p[0] += (uint32_t)((desc ? -(int)n : (int)n) + j.m[0]); j.p[3] += (uint32_t)((desc ? -(int)n : (int)n) + j.m[3]);
        }
    }
    else if (w == 1 && !fill && (y = blit_column(&j, h, &z))) ;
    else if (!fill && use == 9 && mt == 0xF0) y = blit_moved(&j, h, &z);
    /* nothing to shift, nothing to mask: whatever it makes, it makes it bit by bit, and 32 of them at once */
    else if (!fill && w > 2 && (use & 1) && (use & 14) && !j.ash && C.bltafwm == 0xFFFF && C.bltalwm == 0xFFFF && !((use & 4) && j.bsh))
        y = blit_wide(&j, h, &z);
    if (y < h) {
        uint32_t (*f)(blit_job *, int) = fill ? j.desc && use == 9 && mt == 0xF0 ? rows_f9f0 : rows_fill : desc ? use == 13 ? down_d : use == 15 ? down_f : rows_down : use == 15 ? rows_f : use == 11 ? rows_b : use == 13 ? rows_d : rows_up; unsigned i;
        if (!fill && !desc) for (i = 0; i < sizeof known / sizeof *known; i++) if (known[i].k == (c0 & 0xFFF)) { f = known[i].f; break; }
        z |= f(&j, h - y);
    }
    { int i; for (i = 0; i < 4; i++) C.bltpt[i] = j.p[i]; }
    C.bltzero = !z;
    return (uint32_t)w * (uint32_t)h * cost[use] + 4;
}
static void blit_start(int w, int h, int hp)
{
    uint32_t n, t = line_at + (uint32_t)hp;
    asleep = 0;
    blit_settle(t);
    if (blt_busy && (int32_t)(blt_end - t) > 0) t = blt_end;    /* a program that did not wait */
    if (w == 1 && (C.bltcon0 & 0xFFFF) == 0x01F0 && !(C.bltcon1 & 0x1B)) {      /* a column of the same word: a dot, for some demos all they draw */
        const uint32_t v = C.bltdat[0] & C.bltafwm & C.bltalwm; const uint16_t q = BE16(v); uint32_t d = C.bltpt[3]; int k = h; const uint32_t step = (uint32_t)(C.bltmod[3] + 2);
        uint32_t page = ~0u, code = 0;
        do { const uint32_t a = CHIPA(d); *(uint16_t *)(void *)(ram + a) = q; if (a >> 8 != page) { page = a >> 8; code = code_map && code_map[page]; } cd32_wrote(a, 2); if (code) code_written(a, 2); d += step; } while (--k);
        C.bltpt[3] = d; C.bltzero = !v; n = (uint32_t)h * 2 + 4;
    } else n = C.bltcon1 & 1 ? blit_line(h) : blit_area(w, h);
    /* the picture takes its share of the memory */
    if (vpos > 40) n += n >> 3;
#ifdef CD32_TRACE
    { static int on = -1; if (on < 0) on = getenv("BLT") != NULL; if (on) fprintf(stderr, "blit f%u pc %06x %dx%d con %04x %04x fwm %04x lwm %04x A %06x B %06x C %06x D %06x mod %d %d %d %d dat %04x %04x\n", frames, cpu_pc(), w, h, C.bltcon0, C.bltcon1, C.bltafwm, C.bltalwm, C.bltpt[0], C.bltpt[1], C.bltpt[2], C.bltpt[3], C.bltmod[0], C.bltmod[1], C.bltmod[2], C.bltmod[3], C.bltdat[0], C.bltdat[1]); }
#endif
    blt_busy = 1; blt_end = t + n;
    if ((intena & 0x4000) && (intena & 1u << INT_BLIT)) { blt_lazy = 0; ev_set(EV_BLT, blt_end); } else { blt_lazy = 1; ev_on &= ~(1u << EV_BLT); }
    if (dmacon & 0x400) cpu_left -= (int)(n * 3);               /* BLTPRI: the CPU has to wait, unless it runs from its cache */
}
uint32_t blt_info(void) { return (uint32_t)C.bltcon0 << 16 | C.bltcon1; }
void blit_event(void) { blt_busy = 0; intreq_set(INT_BLIT); }

/* ---------------------------------------------------------------- what the picture fetches */
static int is_pal(void) { return !ntsc; }
/* sprites: a line's data comes in at its start */
static void sprites_fetch(void)
{
    static const uint8_t wide[4] = { 2, 4, 4, 8 };
    int i, n = wide[C.fmode >> 2 & 3], first = is_pal() ? 25 : 20;
    L.spr_done = 1;
    if ((dmacon & 0x220) != 0x220 || vpos < first) return;
    for (i = 0; i < 8; i++) {
        sprite *s = &C.spr[i];
        const uint8_t *p = ram + CHIPA(s->pt);
        if (vpos == first || vpos == s->vstop) {
            s->dma = 0;
            s->pt += (uint32_t)n * 2;
            sprite_pos(s, rd16(p)); sprite_ctl(s, rd16(p + n));
            if (vpos == s->vstart && vpos != s->vstop) s->dma = 1;
            continue;
        }
        if (vpos == s->vstart) s->dma = 1;
        if (!s->dma) continue;
        if ((C.fmode & 0x8000) && (s->pos & 0x80) && ((vpos ^ s->vstart) & 1) && s->w) { s->armed = 1; continue; }     /* SSCAN2: every line twice */
        memcpy(s->a, p, (size_t)n); memcpy(s->b, p + n, (size_t)n);
        s->w = (uint8_t)n; s->armed = 1;
        s->pt += (uint32_t)n * 2;
    }
}
static int window_open(void)
{
    int vs = C.diwstrt >> 8, ve = C.diwstop >> 8, h = C.diwhigh;
    if (C.diwhigh_set) { vs |= (h & 7) << 8; ve |= (h >> 8 & 7) << 8; } else if (!(ve & 128)) ve |= 256;
    if (vpos == vs) L.window = 1;
    if (vpos == ve) L.window = 0;
    return L.window;
}
static int bpl_unit(void)
{
    static const uint8_t mult[4] = { 1, 2, 2, 4 };
    int f = mult[C.fmode & 3], u = C.bplcon0 & 0x40 ? 2 * f : C.bplcon0 & 0x8000 ? 4 * f : 8 * f;
    return u < 8 ? 8 : u;
}
static void bpl_begin(void)
{
    int i, n = (C.bplcon0 >> 12 & 7) | (C.bplcon0 >> 1 & 8), res = C.bplcon0 & 0x40 ? 2 : C.bplcon0 & 0x8000 ? 1 : 0, u, stop, words;
    L.bpl = 1; L.planes = 0;
    if (!window_open() || (dmacon & 0x300) != 0x300 || !n) return;
    if (n > 8) n = 0;
    if (!(C.fmode & 3)) { if (res == 1 && n > 4) n = 4; else if (res == 2 && n > 2) n = 2; }    /* there is no more time */
    u = bpl_unit();
    stop = C.ddfstop & 0xFE; if (stop > 0xD8) stop = 0xD8;
    if (stop < C.ddfstrt) return;
    words = (((stop - C.ddfstrt + u - 1) / u + 1) * u) >> (3 - res);
    L.planes = (uint8_t)n; L.bytes = words * 2; L.res = (uint8_t)res; L.unit = u;
    L.ddf = C.ddfstrt; L.end = C.ddfstrt + ((stop - C.ddfstrt + u - 1) / u + 1) * u;
    for (i = 0; i < 8; i++) L.pt[i] = CHIPA(C.bplpt[i]);
}
static void bpl_end(void)
{
    int i, m[2] = { C.bpl1mod, C.bpl2mod };
    if (!L.bpl) bpl_begin();
    L.bpl = 2;
    if (C.fmode & 0x4000) m[0] = m[1] = m[(C.diwstrt >> 8 ^ vpos) & 1];      /* BSCAN2: one for this line, the other for the next: every line twice */
    for (i = 0; i < L.planes; i++) C.bplpt[i] = L.pt[i] + (uint32_t)L.bytes + (uint32_t)m[i & 1];
}
/* before something at h changes that a fetch depends on */
static void fetches(int h)
{
    if (!L.spr_done && h > 0x14) sprites_fetch();
    if (!L.bpl && h >= C.ddfstrt) bpl_begin();
    if (L.bpl == 1 && h >= L.end) bpl_end();
}

/* ---------------------------------------------------------------- the lines */
void chip_line(void)
{
    fetches(LINE_CCK);
    if (L.bpl != 2) bpl_end();
    lisa_line();
    cia_tod(1);
    line_at += LINE_CCK;
    if (++vpos >= lines) {
        vpos = 0;
        if (C.bplcon0 & 4) lof ^= 1; else lof = 1;
        lines = ntsc ? 262 + lof : 312 + lof;
        lisa_frame();
        cia_tod(0);
        cop.on = 1; cop.pc = C.cop1lc; cop.skip = 0; cop_next(line_at + 2);
        intreq_set(INT_VERTB);
    }
    if (!vpos) busy_loop = 1;
    L.bpl = L.spr_done = 0; L.n = 0; L.planes = 0; L.end = 0;
    if (!vpos) L.window = 0;
    ev_set(EV_LINE, line_at + LINE_CCK);
}

/* ---------------------------------------------------------------- registers */
#define HI(p, v) ((p) = ((p) & 0xFFFF) | (uint32_t)((v) & 0x1F) << 16)
#define LO(p, v) ((p) = ((p) & 0xFFFF0000) | ((v) & 0xFFFE))
void chip_write(unsigned r, unsigned v, int h)
{
    if (r >= 0x180 && r < 0x1C0) { log_add(h, r, v); return; }
    if (r >= 0x0E0 && r < 0x100) { fetches(h); { uint32_t *p = &C.bplpt[(r - 0xE0) >> 2]; if (r & 2) LO(*p, v); else HI(*p, v); } return; }
    if (r >= 0x120 && r < 0x140) { fetches(h); { uint32_t *p = &C.spr[(r - 0x120) >> 2].pt; if (r & 2) LO(*p, v); else HI(*p, v); } return; }
    if (r >= 0x140 && r < 0x180) { fetches(h); log_add(h, r, v); if ((r & 7) == 0) sprite_pos(&C.spr[(r - 0x140) >> 3], v); else if ((r & 7) == 2) sprite_ctl(&C.spr[(r - 0x140) >> 3], v); return; }
    if (r >= 0x0A0 && r < 0x0E0) { paula_w(r, v); return; }
    switch (r) {
    case 0x020: HI(dskpt, v); return;
    case 0x022: LO(dskpt, v); return;
    case 0x024: floppy_dsklen(v); return;
    case 0x02E: cop.danger = v >> 1 & 1; return;
    case 0x030: serial_out((int)v & 255); intreq_set(INT_TBE); return;
    case 0x032: serper = (uint16_t)v; return;
    case 0x034: potgo_w(v); return;
    case 0x036: return;
    case 0x040: C.bltcon0 = (uint16_t)v; return;
    case 0x042: C.bltcon1 = (uint16_t)v; return;
    case 0x044: C.bltafwm = (uint16_t)v; return;
    case 0x046: C.bltalwm = (uint16_t)v; return;
    case 0x048: HI(C.bltpt[2], v); return;
    case 0x04A: LO(C.bltpt[2], v); return;
    case 0x04C: HI(C.bltpt[1], v); return;
    case 0x04E: LO(C.bltpt[1], v); return;
    case 0x050: HI(C.bltpt[0], v); return;
    case 0x052: LO(C.bltpt[0], v); return;
    case 0x054: HI(C.bltpt[3], v); return;
    case 0x056: LO(C.bltpt[3], v); return;
    case 0x058: { int bh = v >> 6, bw = v & 63; blit_start(bw ? bw : 64, bh ? bh : 1024, h); return; }
    case 0x05A: C.bltcon0 = (uint16_t)((C.bltcon0 & 0xFF00) | (v & 255)); return;
    case 0x05C: C.bltsizv = v & 0x7FFF; return;
    case 0x05E: { int bh = C.bltsizv, bw = v & 0x7FF; blit_start(bw ? bw : 0x800, bh ? bh : 0x8000, h); return; }
    case 0x060: C.bltmod[2] = (int16_t)(v & ~1u); return;
    case 0x062: C.bltmod[1] = (int16_t)(v & ~1u); return;
    case 0x064: C.bltmod[0] = (int16_t)(v & ~1u); return;
    case 0x066: C.bltmod[3] = (int16_t)(v & ~1u); return;
    case 0x070: C.bltdat[2] = (uint16_t)v; return;
    case 0x072: C.bltdat[1] = (uint16_t)v; C.bltbhold = (uint16_t)(C.bltcon1 & 2 ? v << (C.bltcon1 >> 12) : v >> (C.bltcon1 >> 12)); return;
    case 0x074: C.bltdat[0] = (uint16_t)v; return;
    case 0x07E: dsksync = v; return;
    case 0x080: HI(C.cop1lc, v); return;
    case 0x082: LO(C.cop1lc, v); return;
    case 0x084: HI(C.cop2lc, v); return;
    case 0x086: LO(C.cop2lc, v); return;
    case 0x088: cop_start(0); return;
    case 0x08A: cop_start(1); return;
    case 0x08E: fetches(h); C.diwstrt = (uint16_t)v; C.diwhigh_set = 0; return;
    case 0x090: fetches(h); C.diwstop = (uint16_t)v; C.diwhigh_set = 0; return;
    case 0x1E4: fetches(h); C.diwhigh = (uint16_t)v; C.diwhigh_set = 1; return;
    case 0x092: fetches(h); C.ddfstrt = v & 0xFE; if (C.ddfstrt < 0x18) C.ddfstrt = 0x18; return;
    case 0x094: fetches(h); C.ddfstop = v & 0xFC; return;
    case 0x096: {
        uint16_t was = dmacon;
        fetches(h);
        if (v & 0x8000) dmacon |= v & 0x7FF; else dmacon &= (uint16_t)~(v & 0x7FF);
        if ((was ^ dmacon) & 0x20F) paula_dma(was);
        if ((dmacon & 0x280) == 0x280 && (was & 0x280) != 0x280 && cop.on) cop_next(line_at + (uint32_t)h + 2);
        if (!(dmacon & 0x20) && (was & 0x20)) { int i; for (i = 0; i < 8; i++) C.spr[i].dma = 0; }
        return; }
    case 0x098: log_add(h, r, v); return;
    case 0x09A: blit_settle(now()); if (v & 0x8000) intena |= v & 0x7FFF; else intena &= (uint16_t)~(v & 0x7FFF); if (blt_lazy && (intena & 0x4000) && (intena & 1u << INT_BLIT)) { blt_lazy = 0; ev_set(EV_BLT, blt_end); } irq_update(); cpu_cut(); return;
    case 0x09C: blit_settle(now()); if (v & 0x8000) intreq |= v & 0x7FFF; else intreq &= (uint16_t)~(v & 0x7FFF);
        if (akiko_irq() || cia_line(0)) intreq |= 1u << INT_PORTS;     /* a wire that is still held keeps asking */
        if (cia_line(1)) intreq |= 1u << INT_EXTER;
        irq_update(); if (v & 0x8000) cpu_cut(); return;
    case 0x09E: if (v & 0x8000) adkcon |= v & 0x7FFF; else adkcon &= (uint16_t)~(v & 0x7FFF); return;
    case 0x100: fetches(h); C.bplcon0 = (uint16_t)v; log_add(h, r, v); return;
    case 0x102: case 0x104: case 0x106: case 0x10C: case 0x10E: log_add(h, r, v); return;
    case 0x108: fetches(h); C.bpl1mod = (int16_t)(v & ~1u); return;
    case 0x10A: fetches(h); C.bpl2mod = (int16_t)(v & ~1u); return;
    case 0x1FC: fetches(h); C.fmode = (uint16_t)v; return;
    case 0x1DC: ntsc = !(v & 0x20); return;                     /* BEAMCON0 */
    }
}
void custom_w(uint32_t r, uint32_t v)
{
    if (r == 0x58) { const int bh = v >> 6, bw = v & 63; blit_start(bw ? bw : 64, bh ? bh : 1024, hpos()); return; }
    chip_write(r, v, hpos());
    if (ev_on >> EV_COP & 1 && (int32_t)(ev_at[EV_COP] - now()) <= 0) cpu_cut();
}
/* a byte from DMACONR, the one with the blitter: most often a loop that waits for it, btst #6 / bne, and then it waits here */
uint32_t custom_busy(void)
{
    uint32_t v = ((dmacon & 0x7FFu) | (C.bltzero ? 0x2000u : 0)) >> 8; int32_t n;
    cpu_left -= 8;
    if (!blt_busy || (n = (int32_t)(blt_end - now())) <= 0) return v;
    cpu_left -= 8;
    if (cpu_left > 0) { const uint32_t pc = cpu_at(); if (pc == busy_loop || (poll_busy(pc) && (busy_loop = pc, 1))) { n = (n << 2) + 20; if (n < cpu_left) { cpu_left -= n; return v; } cpu_left = 0; } else if ((n = (int32_t)poll_wait(pc, 0xDFF002))) cpu_left = cpu_left > n << 2 ? cpu_left - (n << 2) : 0; }
    return v | 0x40;
}
/* how long the blitter is still busy */
uint32_t blit_left(void) { int32_t n = (int32_t)(blt_end - now()); return blt_busy && n > 0 ? (uint32_t)n : 0; }
/* the registers that programs wait by */
uint32_t custom_look(uint32_t r)
{
    if (r == 2) return (dmacon & 0x7FFu) | (blit_left() ? 0x4000u : 0) | (C.bltzero ? 0x2000u : 0);
    if (r >= 0x1C) { if (r == 0x1C) return intena; blit_settle(now()); return intreq; }
    return r == 4 ? (uint32_t)lof << 15 | (ntsc ? 0x3300u : 0x2300u) | (uint32_t)vpos >> 8 : (uint32_t)(vpos & 255) << 8 | (uint32_t)hpos();
}
uint32_t custom_r(uint32_t r)
{
    switch (r) {
    case 0x000: return C.bltdat[0];
    case 0x002: if (blit_left()) cpu_left -= 8; /* fall through */
    case 0x004: case 0x006: return custom_look(r);
    case 0x008: return 0;
    case 0x00A: return joydat_r(0);
    case 0x00C: return joydat_r(1);
    case 0x00E: return lisa_clxdat();
    case 0x010: return adkcon;
    case 0x012: case 0x014: return 0;
    case 0x016: return potgor_r();
    case 0x018: return 0x3800 | (intreq & 0x800 ? 0x4000 : 0);
    case 0x01A: return floppy_dskbytr();
    case 0x01C: return intena;
    case 0x01E: blit_settle(now()); return intreq;
    case 0x07C: return 0x00F8;                                  /* Lisa */
    }
    /* what can only be written: a read writes what lies on the bus */
    if (r >= 0x180 && r < 0x1C0) return lisa_color(r);
    return 0xFFFF;
}
void chip_reset(void)
{
    memset(&C, 0, sizeof C); memset(&L, 0, sizeof L); memset(&cop, 0, sizeof cop);
    C.diwstrt = 0x2C81; C.diwstop = 0x2CC1; C.ddfstrt = 0x38; C.ddfstop = 0xD0; C.bltzero = 1;
    dmacon = intena = intreq = adkcon = 0; vpos = 0; lof = 1; lines = ntsc ? 263 : 313; line_at = 0; blt_busy = blt_lazy = 0; busy_loop = 1; serper = 0;
    lisa_reset(); asleep = 0;
    ev_set(EV_LINE, LINE_CCK);
}
void chip_state(state_fn *f)
{
    S_(dmacon); S_(intena); S_(intreq); S_(adkcon); S_(vpos); S_(lines); S_(lof); S_(line_at); S_(C); S_(L); S_(serper); S_(blt_busy); S_(blt_lazy); S_(blt_end); S_(cop);
}
