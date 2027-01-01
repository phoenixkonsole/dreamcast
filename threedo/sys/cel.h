/* The cel engine of the 3DO, made fast. Part of opera_madam.c, takes the place of DrawPackedCel, DrawLiteralCel and DrawLRCel.
 *
 * What the pixel processor does is the same for each of the three colours and depends on little: so its results stand in tables
 * (struct prog, one for each half of PIXC), and a source pixel becomes a finished "ent" once per row:
 *     bit 31        transparent
 *     bit 30 = 0    the 16 bits for the frame buffer
 *     bit 30 = 1    has to be mixed with what is there, by the program of half bit 29; bit 28 and 27: bits 15 and 0 of the result.
 *                   Below that the part of this pixel, spread so that sums fit: blue 0-5, green 10-15, red 21-26
 * Then short loops put the row where it belongs. host/cel_test.c compares it with Opera's own way of drawing. */
#include "cel_loops.h"
#include <stdlib.h>
#include <stddef.h>
#define ENT_SKIP 0x80000000u
#define ENT_UNSET 0xC0000001u
#define ENT_MIX 0x40000000u
#define SPREAD 0x03E07C1Fu
#define OVER5 0x04008020u                                     /* the bit above each spread colour */
#define ROOM 4096
enum { P_PLAIN, P_ADD, P_SUB, P_BUS, P_FRAME, P_SLOW };       /* no frame; cel + frame; cel - frame; frame - cel; frame alone; anything */
struct prog { uint32_t key, used; uint8_t kind, mul, sh, half; uint32_t mask; uint8_t tab[8][32]; };
static struct prog g_progs[16]; static uint32_t g_prog_clock;
struct mixer { uint32_t key[6], used; uint32_t r[64], g[64], b[128]; };
static struct {
    struct prog *p[2];
    uint32_t key[6];
    uint32_t vand, vor; uint8_t vh, black, pixc_h, swap, bgnd, lsb_shift, lsb_mask, identity, low;     /* low: identity for pixels without bit 15 */
    uint32_t keep, set;                                       /* for identity: which bits stay, which are added */
    uint32_t lut[256], dark[4];
    int lut_ready, lut_full, quick; const struct mixer *mixer;   /* for 16 bits without a palette: quick if they mostly stay as they are */
    struct copy two;                                          /* the same for a word with two of them */
} cel;
/* For pixels of 16 bits without a palette: what red (with half 0 or 1), green, and blue with one bit of green add to the ent.
 * With a palette: what each colour adds, by the index and the multiplier */
static struct mixer g_mixer[6];
static uint32_t g_coded[3][256]; static int g_coded_ready;
static uint32_t g_raw[34];                                     /* a run of 16 bit pixels, moved to whole words */
static uint32_t g_ent[ROOM + 64] __attribute__((aligned(32))), g_wide[1100] __attribute__((aligned(32)));
static int g_plut_changed = 1;

/* PPROC for one colour (the bit XTEND changes nothing there, so not here either). in: 5 bits of the cel, f: of the frame, m: of the pixel's own multiplier */
static int channel(uint32_t x, uint32_t flags, int in, int f, int m) {
    int av = x >> 1 & 31, use = !!(flags & CCB_USEAV), neg = use && av & 1, noclip = use && av & 4, dv3 = use ? av >> 3 : 0;
    int s2 = x >> 6 & 3, dv1 = x >> 8 & 3, mxf = x >> 10 & 7, ms = x >> 13 & 3, i1 = x >> 15 & 1 ? f : in; int8_t c1, c2, a, b;
    c2 = s2 == 0 ? 0 : s2 == 1 ? av >> dv3 : s2 == 2 ? f >> dv3 : in >> dv3;
    c1 = PSCALAR[ms == 0 ? mxf : ms == 1 ? m : in >> 2][ms == 2 ? in & 3 : dv1][i1];
    a = c1 & (int8_t)PXOR1; c1 &= (int8_t)PXOR2;
    b = neg ? c2 ^ 0xFF : c2 ^ c1;
    c2 = (a + b + neg) >> (x & 1);
    if(!noclip) c2 = c2 < 0 ? 0 : c2 > 31 ? 31 : c2;
    return c2 & 31;
}
static struct prog *program(uint32_t x) {
    uint32_t key = x | (CCBFLAGS & (CCB_USEAV | CCB_PXOR)) << 8 | 0x80000000; struct prog *p = g_progs; int i, m, v;
    for(i = 0; i < 16; i++) { if(g_progs[i].key == key) { g_progs[i].used = ++g_prog_clock; return g_progs + i; } if(g_progs[i].used < p->used) p = g_progs + i; }
    p->key = key; p->used = ++g_prog_clock; cel.lut_ready = 0;
    int s1 = x >> 15 & 1, s2 = x >> 6 & 3, ms = x >> 13 & 3, dv1 = x >> 8 & 3, mxf = x >> 10 & 7, av = x >> 1 & 31, use = !!(CCBFLAGS & CCB_USEAV);
    int neg = use && av & 1, odd = (CCBFLAGS & CCB_PXOR) || (use && av & 4), dv3 = use ? av >> 3 : 0, most = 0;
    p->half = x & 1; p->mul = 1; p->sh = 0;
    if(!s1 && s2 != 2) p->kind = P_PLAIN;
    else if(s1 && ms == 0 && (s2 == 0 || s2 == 2)) p->kind = P_FRAME;          /* also with clipping off, exclusive or and the like */
    else if(odd) p->kind = P_SLOW;
    else if(!s1) { p->kind = neg ? P_SUB : P_ADD; p->sh = dv3; }
    else if(ms == 0) { p->kind = neg ? P_BUS : P_ADD; p->mul = mxf + 1; p->sh = PDV(dv1); }
    else p->kind = P_SLOW;
    if(p->kind == P_ADD || p->kind == P_SUB || p->kind == P_BUS) {
        if((31 * p->mul) >> p->sh > 62) p->kind = P_SLOW;
        for(m = 0; m < 8; m++) for(v = 0; v < 32; v++) {
            int a = !s1 ? PSCALAR[ms == 0 ? mxf : ms == 1 ? m : v >> 2][ms == 2 ? v & 3 : dv1][v] : s2 == 0 ? 0 : s2 == 1 ? av >> dv3 : v >> dv3;
            if(a > most) most = a;
            p->tab[m][v] = a;
        }
        if(most > 62) p->kind = P_SLOW;
        if(p->half && most < 32) p->half = 2;                  /* never too much */
        m = (31 * p->mul) >> p->sh; m |= m >> 1; m |= m >> 2; m |= m >> 4; p->mask = m | m << 10 | m << 21;
    }
    if(p->kind == P_PLAIN) for(m = 0; m < 8; m++) for(v = 0; v < 32; v++) p->tab[m][v] = channel(x, CCBFLAGS, v, 0, m);
    if(p->kind == P_FRAME) for(v = 0; v < 32; v++) p->tab[0][v] = channel(x, CCBFLAGS, 0, v, 0);
    return p;
}
static uint32_t ent_of(uint32_t pres, uint32_t amv) {
    uint32_t vh, p, v, h, half; const struct prog *g;
    if(!(pres & 0x7FFF) && !cel.bgnd) return ENT_SKIP;
    vh = cel.vh ? pres & 0x8001 : CEL_ORIGIN_VH_VALUE;
    if(cel.swap) vh = vh >> 15 | (vh & 1) << 15;
    vh = (vh & cel.vand) | cel.vor;
    p = (pres & ~1u) | (pres >> cel.lsb_shift & cel.lsb_mask);
    p = (p | pproj.pmodeORmask) & pproj.pmodeANDmask;
    half = p >> 15 & 1; g = cel.p[half];
    if(g->kind == P_SLOW) return ENT_MIX | half << 29 | (vh & 0x8000) << 13 | (vh & 1) << 27 | amv << 16 | (p & 0xFFFF);
    if(g->kind == P_PLAIN) {
        uint32_t c = g->tab[amv >> 6 & 7][p >> 10 & 31] << 10 | g->tab[amv >> 3 & 7][p >> 5 & 31] << 5 | g->tab[amv & 7][p & 31];
        if(!c && !cel.black) c = RGB15_NEAR_BLACK;
        return (c & 0x7FFE) | vh | (cel.pixc_h ? c & 1 : 0);
    }
    if(g->kind == P_FRAME) return ENT_MIX | half << 29 | (vh & 0x8000) << 13 | (vh & 1) << 27;
    return ENT_MIX | half << 29 | (vh & 0x8000) << 13 | (vh & 1) << 27
        | g->tab[amv >> 3 & 7][p >> 5 & 31] << 21 | g->tab[amv >> 6 & 7][p >> 10 & 31] << 10 | g->tab[amv & 7][p & 31];
}
static uint32_t ent_code(uint32_t code) {                     /* of a pixel with up to 8 bits */
    uint32_t t = PRE0 & PRE0_BPP_MASK, e;
    if(t == PRE0_BPP_8) e = PRE0 & PRE0_LINEAR ? ent_of(MAPu8b[code], 0x49) : ent_of(MADAM.PLUT[code & 31], MAPc8bAMV[code]);
    else if(t == PRE0_BPP_6) e = ent_of((MADAM.PLUT[code & 31] & 0x7FFF) | (code & 32) << 10, 0x49);
    else e = ent_of(MADAM.PLUT[(pdec.plutaCCBbits >> 1) + code], 0x49);
    return cel.lut[code] = e;
}
static inline uint32_t ent_16(uint32_t c) {
    if(PRE0 & PRE0_LINEAR) return ent_of(c, 0x49);
    return ent_of((MADAM.PLUT[c & 31] & 0x7FFF) | (c & 0x8000), c >> 5 & 0x1FF);
}
static uint32_t vh_fixed(int mix);
static void cel_setup(bool packed) {
    uint32_t t = PRE0 & PRE0_BPP_MASK, k[6]; int i, lsb = packed ? (CECONTROL & PDCLSB_MASK) >> PDCLSB_SHIFT : (PRE1 & PRE1_TLLSB_MASK) >> PRE1_TLLSB_SHIFT;
    k[0] = CCBFLAGS & 0xFFF & ~CCB_PACKED; k[1] = (PRE0 & (PRE0_LINEAR | PRE0_BPP_MASK)) | lsb << 8 | (PRE1 & PRE1_NOSWAP); k[2] = PIXC; k[3] = CECONTROL; k[4] = CEL_ORIGIN_VH_VALUE;
    k[5] = 1;
    if(memcmp(k, cel.key, sizeof k)) {
        memcpy(cel.key, k, sizeof k); cel.lut_ready = 0;
        cel.p[0] = program(PIXC & 0xFFFF); cel.p[1] = program(PIXC >> 16);
        cel.vh = !!(CCBFLAGS & CCB_PLUTPOS); cel.black = !!(CCBFLAGS & CCB_NOBLK); cel.bgnd = !!(CCBFLAGS & CCB_BGND);
        cel.swap = (CECONTROL & SWAPHV) && !(PRE1 & PRE1_NOSWAP);
        cel.vand = 0x8001; cel.vor = 0; cel.pixc_h = 0;
        if((CECONTROL & B15POS_MASK) == B15POS_0) cel.vand &= 1; else if((CECONTROL & B15POS_MASK) == B15POS_1) cel.vor |= 0x8000;
        switch(CECONTROL & B0POS_MASK) { case B0POS_PIXC: cel.vand &= 0x8000; cel.pixc_h = 1; break; case B0POS_0: cel.vand &= 0x8000; break; case B0POS_1: cel.vor |= 1; }
        cel.lsb_mask = !!lsb; cel.lsb_shift = lsb == 2 ? 4 : lsb == 3 ? 5 : 0;
        /* plain copy of 16 bit pixels? */
        cel.identity = cel.low = 0;
        if((!cel.vh || !cel.swap) && !(cel.pixc_h && lsb > 1)) {
            int same[2], h;
            for(h = 0; h < 2; h++) {
                const struct prog *q = cel.p[((h << 15 | pproj.pmodeORmask) & pproj.pmodeANDmask) >> 15];
                for(i = 0; i < 32 && q->kind == P_PLAIN && q->tab[1][i] == i; i++);
                same[h] = i == 32;
            }
            cel.low = same[0]; cel.identity = same[0] && same[1];
            cel.keep = 0x7FFE | (cel.vh ? cel.vand : 0) | (cel.pixc_h && lsb == 1); cel.set = vh_fixed(0);
            cel.two.keep = cel.keep << 16 | cel.keep; cel.two.set = cel.set << 16 | cel.set; cel.two.high = cel.identity ? 0 : 0x80008000;
        }
    }
    if(t < PRE0_BPP_16 && (!cel.lut_ready || g_plut_changed)) {
        int n = t == PRE0_BPP_8 ? 256 : t == PRE0_BPP_6 ? 64 : pdec.pixelBitsMask + 1;
        cel.lut_full = n <= 16 || SPRHI * (packed ? 32 : SPRWI) > n * 4;
        if(cel.lut_full) for(i = 0; i < n; i++) ent_code(i); else for(i = 0; i < n; i++) cel.lut[i] = ENT_UNSET;
        if(g_plut_changed) g_coded_ready = 0;
        cel.lut_ready = 1; g_plut_changed = 0;
    }
}

static uint32_t vh_part(uint32_t vh, int mix) {               /* what bits 15 and 0 of the pixel become; one at a time */
    if(!cel.vh) return 0;
    if(cel.swap) vh = vh >> 15 | (vh & 1) << 15;
    vh &= cel.vand & 0x8001;
    return mix ? (vh & 0x8000) << 13 | (vh & 1) << 27 : vh;
}
static uint32_t vh_fixed(int mix) {
    uint32_t vh = cel.vh ? 0 : CEL_ORIGIN_VH_VALUE;
    if(cel.swap) vh = vh >> 15 | (vh & 1) << 15;
    vh = (vh & cel.vand) | cel.vor;
    return mix ? (vh & 0x8000) << 13 | (vh & 1) << 27 : vh;
}
static const struct mixer *mixer(void) {
    struct mixer *m = g_mixer; int i, h;
    for(i = 0; i < 6; i++) { if(!memcmp(g_mixer[i].key, cel.key, sizeof cel.key)) { g_mixer[i].used = ++g_prog_clock; return g_mixer + i; } if(g_mixer[i].used < m->used) m = g_mixer + i; }
    memcpy(m->key, cel.key, sizeof m->key); m->used = ++g_prog_clock;
    for(h = 0; h < 2; h++) {
        uint32_t p = ((h << 15 | pproj.pmodeORmask) & pproj.pmodeANDmask) >> 15; const struct prog *q = cel.p[p]; int k = q->kind, mix = k != P_PLAIN;
        uint32_t all = vh_fixed(mix) | (mix ? ENT_MIX | p << 29 : 0);
        for(i = 0; i < 64; i++) {
            uint32_t pix = (i & ~1) | (i >> cel.lsb_shift & cel.lsb_mask), b = pix & 31, v = i & 31;
            if(i < 32) {
                m->r[h << 5 | i] = all | vh_part(h << 15, mix) | (k == P_PLAIN ? q->tab[1][v] << 10 : k == P_FRAME ? 0 : k == P_SLOW ? p << 15 | v << 10 | 0x49 << 16 : (uint32_t)q->tab[1][v] << 10);
                m->g[h << 5 | i] = k == P_PLAIN ? q->tab[1][v] << 5 : k == P_FRAME ? 0 : k == P_SLOW ? v << 5 : (uint32_t)q->tab[1][v] << 21;
            }
            m->b[h << 6 | i] = vh_part(i & 1, mix) | (k == P_PLAIN ? (q->tab[1][b] & 0x1E) | (cel.pixc_h ? q->tab[1][b] & 1 : 0) : k == P_FRAME ? 0 : k == P_SLOW ? b : q->tab[1][b]);
        }
    }
    return m;
}
static int coded(void) {                                       /* 0: not worth it, or the halves differ */
    static uint32_t key[6]; int i, m;
    if(cel.p[0] != cel.p[1] || cel.p[0]->kind == P_SLOW) return 0;
    if(!g_plut_changed && g_coded_ready && !memcmp(key, cel.key, sizeof key)) return 1;
    if(SPRWI * SPRHI < 1200) return 0;
    memcpy(key, cel.key, sizeof key); g_coded_ready = 1; g_plut_changed = 0; cel.lut_ready = 0;
    const struct prog *q = cel.p[0]; int k = q->kind, mix = k != P_PLAIN; uint32_t all = vh_fixed(mix) | (mix ? ENT_MIX : 0);
    for(i = 0; i < 32; i++) {
        uint32_t c = MADAM.PLUT[i] & 0x7FFF, p = (c & ~1u) | (c >> cel.lsb_shift & cel.lsb_mask), base = all | vh_part(c & 1, mix);
        for(m = 0; m < 8; m++) {
            uint32_t r = q->tab[m][p >> 10 & 31], g = q->tab[m][p >> 5 & 31], b = q->tab[m][p & 31];
            if(k == P_FRAME) r = g = b = 0;
            if(!mix) b = (b & 0x1E) | (cel.pixc_h ? b & 1 : 0);
            g_coded[0][i << 3 | m] = base | r << 10; g_coded[1][i << 3 | m] = mix ? g << 21 : g << 5; g_coded[2][i << 3 | m] = b;
        }
    }
    return 1;
}

/* ---- source rows. bits: how far into the row */
#define WORD_AT(a) ((const uint32_t *)(DRAM + ((a) & (PORT_RAM_BLOCK - 4))))
static inline uint32_t look(uint32_t code) { uint32_t e = cel.lut[code]; return e == ENT_UNSET ? ent_code(code) : e; }
static void row_16(uint32_t *e, const uint32_t *w, int odd, int step, int n) {     /* step 1: halves follow each other, 2: every word's half (odd) */
    #define EACH(EXPR) \
        if(step == 2) { int sh = odd ? 0 : 16; for(; n > 0; n--) { uint32_t c = *w++ >> sh & 0xFFFF; *e++ = EXPR; } } \
        else { if(odd && n > 0) { uint32_t c = *w++ & 0xFFFF; *e++ = EXPR; n--; } \
            for(; n > 1; n -= 2) { uint32_t two = *w++, c = two >> 16; __builtin_prefetch(w + 8); *e++ = EXPR; c = two & 0xFFFF; *e++ = EXPR; } \
            if(n > 0) { uint32_t c = *w >> 16; *e++ = EXPR; } }
    if(step == 1 && n > 8 && cel.quick) {
        if(odd) { row_16(e, w, 1, 1, 1); e++; w++; n--; }
        while(n > 3) {
            int k = cel_copy16(e, w, n >> 2, &cel.two); e += k * 4; w += k * 2; n -= k * 4;
            if(n > 3) { row_16(e, w, 0, 1, 4); e += 4; w += 2; n -= 4; }
        }
        odd = 0;
    }
    if(cel.quick && cel.identity) {
        const uint32_t keep = cel.keep, set = cel.set;
        EACH((c & 0x7FFE) ? (c & keep) | set : cel.dark[(c >> 14 & 2) | (c & 1)])
    } else if(PRE0 & PRE0_LINEAR) {
        const struct mixer *m = cel.mixer; const uint32_t *r = m->r, *g = m->g, *b = m->b; uint32_t v;
        #define MIXED (!(c & 0x7FFF) || !((v = r[c >> 10] | g[(c >> 5 & 31) | (c >> 10 & 32)] | b[(c & 63) | (c >> 9 & 64)]) & 0x40007FFE) ? ent_of(c, 0x49) : v)
        if(cel.quick) {
            const uint32_t keep = cel.keep, set = cel.set;
            EACH(!(c & 0x8000) ? (c & 0x7FFE) ? (c & keep) | set : cel.dark[c & 1] : MIXED)
        } else if(cel.p[0] == cel.p[1]) EACH(!(c & 0x7FFF) || !((v = r[c >> 10] | g[c >> 5 & 31] | b[c & 63]) & 0x40007FFE) ? ent_of(c, 0x49) : v)
        else EACH(MIXED)
        #undef MIXED
    } else if(coded()) {
        uint32_t v, top = vh_part(0x8000, cel.p[0]->kind != P_PLAIN);
        EACH(!((v = g_coded[0][(c & 31) << 3 | (c >> 11 & 7)] | g_coded[1][(c & 31) << 3 | (c >> 8 & 7)] | g_coded[2][(c & 31) << 3 | (c >> 5 & 7)]) & 0x7FFE) || (!cel.bgnd && !(MADAM.PLUT[c & 31] & 0x7FFF)) ? ent_16(c) : v | (c & 0x8000 ? top : 0))
    } else EACH(ent_16(c))
    #undef EACH
}
static inline uint32_t one_16(uint32_t c) {
    if(PRE0 & PRE0_LINEAR) {
        if(cel.quick && !(c & cel.two.high & 0x8000)) return (c & 0x7FFE) ? (c & cel.keep) | cel.set : cel.dark[(c >> 14 & 2) | (c & 1)];
        const struct mixer *m = cel.mixer; uint32_t v = m->r[c >> 10] | m->g[(c >> 5 & 31) | (c >> 10 & 32)] | m->b[(c & 63) | (c >> 9 & 64)];
        if((c & 0x7FFF) && v & 0x40007FFE) return v;
    }
    return ent_16(c);
}
/* a stream of bits: a holds the next (left) bits at its top */
#define STREAM_START(base, bits) const uint32_t *w = (base) + ((bits) >> 5); uint32_t a = *w++ << ((bits) & 31); int left = 32 - ((bits) & 31)
#define TAKE(v, n) do { if(left > (n)) { v = a >> (32 - (n)); a <<= (n); left -= (n); } \
    else { uint32_t n_ = *w++; int need_ = (n) - left; v = left ? a >> (32 - left) << need_ : 0; if(need_) { v |= n_ >> (32 - need_); a = n_ << need_; } else a = n_; left = 32 - need_; } } while(0)
static void row_bits(uint32_t *e, const uint32_t *base, uint32_t bits, int bpp, int n) {
    if(bpp == 8) {
        const uint32_t *w = base + (bits >> 5); int k = bits >> 3 & 3; uint32_t v;
        if(k) { v = *w++; for(; k < 4 && n > 0; k++, n--) *e++ = look(v >> (24 - k * 8) & 255); }
        if(cel.lut_full && n > 3) { k = n >> 2; cel_lut8(e, w, k, cel.lut); e += k * 4; w += k; n -= k * 4; }
        for(; n > 3; n -= 4) { v = *w++; __builtin_prefetch(w + 8); *e++ = look(v >> 24); *e++ = look(v >> 16 & 255); *e++ = look(v >> 8 & 255); *e++ = look(v & 255); }
        if(n > 0) { v = *w; do { *e++ = look(v >> 24); v <<= 8; } while(--n); }
        return;
    }
    STREAM_START(base, bits);
    if(bpp == 4 && !(bits & 3)) {
        for(; n > 0 && left < 32; n--, left -= 4) { if(!left) { a = *w++; left = 32; break; } *e++ = cel.lut[a >> 28]; a <<= 4; }
        if(n > 0 && !left) { a = *w++; left = 32; }
        if(n >= 8) { int k = n >> 3; cel_lut4(e, w - 1, k, cel.lut); e += k * 8; w += k; a = w[-1]; n -= k * 8; }
        for(; n > 0; n--, a <<= 4) *e++ = cel.lut[a >> 28];
        return;
    }
    for(; n > 0; n--) { uint32_t c; TAKE(c, bpp); *e++ = look(c); }
}
static void row_lr(uint32_t *e, const uint32_t *w, int low, uint32_t bits, int bpp, int n) {        /* two rows side by side, as in the frame buffer */
    int at = bits & 15, sh = low ? 0 : 16; w += bits >> 4;
    for(; n > 0; n--) {
        uint32_t v = (w[0] >> sh) << 16 | (w[1] >> sh & 0xFFFF);
        *e++ = look(v << at >> (32 - bpp)); at += bpp; if(at >= 16) { at -= 16; w++; }
    }
}
/* one row of a packed cel; the first ent is that of pixel start. Returns how many there are (at most room), *next: the next row */
static int row_packed(uint32_t *e, uint32_t from, int bpp, int start, int room, uint32_t *next) {
    const uint32_t *base = WORD_AT(from); uint32_t offset, end, skip = PRE0_SKIPX(PRE0) + start; int n = 0;
    STREAM_START(base, 0);
    TAKE(offset, bpp < 8 ? 8 : 16);
    end = (offset + 2) * 32; if(next) *next = from + end / 8;
    if(!e) return 0;
    for(;;) {
        uint32_t type, count, c; if((uint32_t)((w - base) * 32 - left) + 2 >= end) break;
        TAKE(c, 8); type = c >> 6; count = (c & 63) + 1;
        if(type == PACK_EOL) break;
        if(skip) {
            uint32_t k = skip < count ? skip : count, b; skip -= k; count -= k;
            if(type == PACK_LITERAL) b = k * bpp; else b = type == PACK_PACKED && !count ? bpp : 0;
            if(b) { b += (w - base) * 32 - left; w = base + (b >> 5); a = *w++ << (b & 31); left = 32 - (b & 31); }
            if(!count) continue;
        }
        if((int)count > room - n) count = room - n;
        if(type == PACK_TRANSPARENT) { do e[n++] = ENT_SKIP; while(--count); }
        else if(type == PACK_PACKED) {
            uint32_t v; TAKE(c, bpp); v = bpp == 16 ? one_16(c) : look(c); do e[n++] = v; while(--count);
        } else if(bpp == 16 && count < 12) { do { TAKE(c, 16); e[n++] = one_16(c); } while(--count); }
        else if(bpp == 16) {
            uint32_t *r = g_raw; int k;
            for(k = count; k > 1; k -= 2) { if(left == 32) { *r++ = a; a = *w++; } else { uint32_t two = *w++; *r++ = a | two >> left; a = two << (32 - left); } }
            if(k) { TAKE(c, 16); *r = c << 16; }
            row_16(e + n, g_raw, 0, 1, count); n += count;
        }
        else if(count > 7) {
            uint32_t b = (w - base) * 32 - left; row_bits(e + n, base, b, bpp, count); n += count; b += count * bpp;
            w = base + (b >> 5); a = *w++ << (b & 31); left = 32 - (b & 31);
        } else if(bpp == 8) do { TAKE(c, 8); e[n++] = look(c); } while(--count);
        else do { TAKE(c, bpp); e[n++] = look(c); } while(--count);
        if(n >= room) break;
    }
    return n;
}

/* ---- frame buffer */
static uint8_t *g_from, *g_to; static int32_t g_rmod, g_wmod; static uint32_t g_drawn;
static inline int32_t place(int x, int y, int mod) { return (y >> 1) * mod + ((y & 1) ? 0 : 2) + (x << 2); }
static uint32_t mix_slow(uint32_t e, uint32_t f) {
    uint32_t c = PPROC(e & 0xFFFF, f, e >> 16 & 0x1FF);
    return (c & 0x7FFE) | (e >> 13 & 0x8000) | (cel.pixc_h ? c & 1 : e >> 27 & 1);
}
static inline uint32_t mix_end(uint32_t s, uint32_t e) {       /* spread colours to 15 bits, with the two bits of the cel */
    uint32_t c = (s & 0x7C1F) | (s >> 16 & 0x3E0);
    if(!c && !cel.black) c = RGB15_NEAR_BLACK;
    return (c & 0x7FFE) | (e >> 13 & 0x8000) | (cel.pixc_h ? c & 1 : e >> 27 & 1);
}
static inline uint32_t mix(uint32_t e, uint32_t f, const struct prog *g, int kind) {
    uint32_t s, o;
    if(kind == P_SLOW) return mix_slow(e, f);
    if(kind == P_FRAME) { s = g->tab[0][f >> 5 & 31] << 21 | g->tab[0][f >> 10 & 31] << 10 | g->tab[0][f & 31]; return mix_end(s, e); }
    f = (f | f << 16) & SPREAD; f = (f * g->mul) >> g->sh & g->mask; e &= 0x07E0FC3F | ENT_MIX | 0x18000000;
    if(kind == P_ADD) {
        s = (e & 0x07E0FC3F) + f; if(g->half) s = s >> 1 & 0x07E0FC3F;
        o = (s | s >> 1) & OVER5; s |= o - (o >> 5); return mix_end(s & SPREAD, e);
    }
    /* fields of 6 bits: borrow from a bit above them */
    { uint32_t h = OVER5 << 1, x = e & 0x07E0FC3F, r = kind == P_SUB ? (x | h) - f : (f | h) - x, k = r & h; s = r & (k - (k >> 6)); }
    if(g->half) s = s >> 1 & 0x03E07C1F; else { o = s & OVER5; s |= o - (o >> 5); }
    return mix_end(s & SPREAD, e);
}
#define F16(p) (*(uint16_t *)(p))
/* a row to the right (step 4) or left (-4) */
static __attribute__((noinline)) int run_half(const uint32_t *e, int n, uint8_t *d, intptr_t delta, int step, uint32_t same) {      /* (cel + frame) / 2, the most usual */
    const uint32_t m1 = 0x07E0FC3F, m2 = SPREAD; int k = 0; uint32_t v = *e;
    do {
        uint32_t f = F16(d + delta), s; f = (f | f << 16) & m2; s = ((v & m1) + f) >> 1 & m2; k++; F16(d) = mix_end(s, v); d += step; if(k == n) break; v = *++e;
    } while((v & 0xE0000000) == same);
    return k;
}
#define RUN(KIND) static __attribute__((noinline)) int run_##KIND(const uint32_t *e, int n, uint8_t *d, intptr_t delta, int step, const struct prog *g) { \
    int k = 0; uint32_t v = *e, same = v & 0xE0000000; \
    do { F16(d) = mix(v, F16(d + delta), g, KIND); d += step; if(++k == n) break; v = *++e; } while((v & 0xE0000000) == same); return k; }
RUN(P_ADD) RUN(P_SUB) RUN(P_BUS) RUN(P_FRAME) RUN(P_SLOW)
static void across(const uint32_t *e, int n, int x, int y, int step) {
    uint8_t *d = g_to + place(x, y, g_wmod); const intptr_t delta = g_from + place(x, y, g_rmod) - d; int k;
    while(n > 0) {
        uint32_t v = *e;
        if(v < ENT_MIX) {
            if(n > 3 && (k = cel_plain4(e, d, n >> 2, step))) k *= 4;
            else { k = 0; do { F16(d + k * step) = v; k++; } while(k < n && k < 4 && (v = e[k]) < ENT_MIX); }
            g_drawn += k;
        } else if((int32_t)v < 0) { for(k = 1; k < n && (int32_t)e[k] < 0; k++); }
        else {
            const struct prog *g = cel.p[v >> 29 & 1];
            if(g->kind == P_ADD && g->half == 2 && g->mul == 1 && !g->sh) k = run_half(e, n, d, delta, step, v & 0xE0000000);
            else switch(g->kind) {
                case P_ADD: k = run_P_ADD(e, n, d, delta, step, g); break;
                case P_SUB: k = run_P_SUB(e, n, d, delta, step, g); break;
                case P_BUS: k = run_P_BUS(e, n, d, delta, step, g); break;
                case P_FRAME: k = run_P_FRAME(e, n, d, delta, step, g); break;
                default: k = run_P_SLOW(e, n, d, delta, step, g);
            }
            g_drawn += k;
        }
        e += k; n -= k; d += k * step;
    }
}
static inline void dot(uint32_t v, int x, int y) {
    if((int32_t)v < 0) return;
    if(v < ENT_MIX) F16(g_to + place(x, y, g_wmod)) = v;
    else { const struct prog *g = cel.p[v >> 29 & 1]; F16(g_to + place(x, y, g_wmod)) = mix(v, F16(g_from + place(x, y, g_rmod)), g, g->kind); }
    g_drawn++;
}
static void down(const uint32_t *e, int n, int x, int y, int step) { for(; n > 0; n--, y += step) dot(*e++, x, y); }

/* A row of texels with h between them as one texel for each place on the screen, in the order of the way and only what is within 0 and
 * "last": how many, where the first is and where they stand. */
static int spread(const uint32_t *e, int n, int32_t f, const int32_t h, int inc, int last, int *at, const uint32_t **out) {
    const uint32_t *in = e, *done = e + n, *from; int first, count;
    if(inc > 0) { while(in < done && (f + h) >> 16 <= 0) in++, f += h; } else while(in < done && (f + h) >> 16 >= last) in++, f += h;
    if(in == done) return 0;
    first = f >> 16; if(inc > 0) { if(first < 0) first = 0; if(first > last) return 0; } else { if(first > last) first = last; if(first < 0) return 0; }
    const int room = inc > 0 ? last - first + 1 : first + 1; from = in;
    if((h == 0x10000 || h == -0x10000) && first == f >> 16) { count = done - in; if(count > room) count = room; }
    else {
        uint32_t *w = g_wide, *stop = g_wide + room; int32_t g = inc > 0 ? f - (first << 16) : (first << 16) + 0xFFFF - f; const int32_t k = abs(h);     /* g: the way so far */
        if(k <= 0x10000) {                              /* each writes one place, the last one there stays */
            while(in < done && w < stop) { *w = *in++; g += k; w = g_wide + (g >> 16); }
        } else if(k <= 0x20000) while(in < done && w < stop) { const uint32_t v = *in++; w[0] = v; w[1] = v; g += k; w = g_wide + (g >> 16); }
        else while(in < done && w < stop) {
            uint32_t v = *in++, *to; g += k; to = g_wide + (g >> 16); if(to > stop) to = stop;
            while(w < to) *w++ = v;
        }
        if(w > stop) w = stop;
        count = w - g_wide; from = g_wide;
    }
    *at = first; *out = from; return count;
}
/* a row whose pixels are upright rectangles */
static void scaled(const uint32_t *e, int n, int32_t x, int32_t y) {
    int cx = MADAM.clipx, cy = MADAM.clipy, maria = !!(CCBFLAGS & CCB_MARIA), j, k;
    if(!HDY1616) {
        int y0 = y >> 16, y1 = (y + VDY1616) >> 16, lo = 1 << 30, hi = -1, inc = TEXEL_INCX, iy = TEXEL_INCY;
        if(y0 == y1 || cx > 1023) return;
        /* what is no longer on the screen */
        if(iy > 0 ? y0 > cy || y1 <= 0 : y0 < 0 || y1 >= cy) { if(iy > 0 ? y0 > cy || y1 <= 0 : y0 < 0 || y1 > cy - 0) return; }
        if(!maria || (HDX1616 >= -0x10000 && HDX1616 <= 0x10000)) {        /* the usual case; g_wide in the order of the way */
            int first; const uint32_t *from; const int count = spread(e, n, x, HDX1616, inc, cx, &first, &from);
            if(count <= 0) return;
            for(; y0 != y1; y0 += iy) {
                if((unsigned)y0 > (unsigned)cy) { if(iy > 0 ? y0 > cy : y0 < 0) return; continue; }
                across(from, count, first, y0, inc > 0 ? 4 : -4);
                if(maria) return;
            }
            return;
        }
        for(j = 0; j < n; j++) {
            int x0 = x >> 16, x1 = (x + HDX1616) >> 16; uint32_t v = e[j]; x += HDX1616;
            if(x0 == x1) continue;
            if(inc > 0) {
                if(x0 > cx) break;
                if(x0 < 0) x0 = 0;
                if(x1 > cx + 1) x1 = cx + 1;
                if(x0 >= x1) continue;
                if(lo > x0) lo = x0; 
                if(hi < x1 - 1) hi = x1 - 1;
                g_wide[x0] = v; for(k = x0 + 1; k < x1; k++) g_wide[k] = maria ? ENT_SKIP : v;
            } else {
                if(x0 < 0) break;
                if(x0 > cx) x0 = cx;
                if(x1 < -1) x1 = -1;
                if(x0 <= x1) continue;
                if(hi < x0) hi = x0; 
                if(lo > x1 + 1) lo = x1 + 1;
                g_wide[x0] = v; for(k = x0 - 1; k > x1; k--) g_wide[k] = maria ? ENT_SKIP : v;
            }
        }
        if(hi < lo) return;
        for(; y0 != y1; y0 += iy) {
            if((unsigned)y0 > (unsigned)cy) { if(iy > 0 ? y0 > cy : y0 < 0) return; continue; }
            across(g_wide + lo, hi - lo + 1, lo, y0, 4);
            if(maria) return;
        }
    } else {
        int x0 = x >> 16, x1 = (x + VDX1616) >> 16, ix = TEXEL_INCX, iy = TEXEL_INCY, a, b;
        if(x0 == x1) return;
        const int one = maria && HDY1616 >= -0x10000 && HDY1616 <= 0x10000;       /* then CCB_MARIA leaves the first column of the others */
        if(!maria || one) {
            int first, wide, p = ix > 0 ? x0 : x1 + 1, q = ix > 0 ? x1 : x0 + 1; const uint32_t *from; const int count = spread(e, n, y, HDY1616, iy, cy, &first, &from);
            if(p < 0) p = 0; if(q > cx + 1) q = cx + 1; wide = q - p; if(wide <= 0) return;
            const intptr_t delta = g_from - g_to; const int same = g_rmod == g_wmod;
            if(one) { if(ix < 0) p = q - 1; q = p + 1; wide = 1; }
            if(wide == 1) for(j = 0; j < count;) {
                const int at = first + j * iy, turn = iy * g_wmod, s = at & 1 ? iy > 0 ? g_wmod + 2 : 2 : iy > 0 ? -2 : -g_wmod - 2, pairs = (count - j) >> 1; uint32_t v = from[j];
                if((int32_t)v < 0) { j++; continue; }
                uint8_t *to = g_to + place(p, at, g_wmod);
                if(v < ENT_MIX) {
                    uint32_t skipped = 0;
                    if(!pairs) { F16(to) = v; g_drawn++; break; }
                    k = cel_column(from + j, to, pairs, s, turn - s, &skipped) - (from + j); g_drawn += k - skipped; j += k;
                } else if(!same) { dot(v, p, at); j++; }
                else {
                    const struct prog *g = cel.p[v >> 29 & 1]; int st = s;
                    do { F16(to) = mix(v, F16(to + delta), g, g->kind); g_drawn++; to += st; st = turn - st; if(++j == count) break; } while((from[j] ^ v) >> 29 == 0 && (v = from[j], 1));
                }
            }
            else
            for(j = 0; j < count; j++, first += iy) {
                const uint32_t v = from[j]; if((int32_t)v < 0) continue;
                if(v >= ENT_MIX && !same) { for(a = p; a < q; a++) dot(v, a, first); continue; }
                uint8_t *to = g_to + place(p, first, g_wmod); k = wide; g_drawn += k;
                if(v < ENT_MIX) do { F16(to) = v; to += 4; } while(--k);
                else { const struct prog *g = cel.p[v >> 29 & 1]; do { F16(to) = mix(v, F16(to + delta), g, g->kind); to += 4; } while(--k); }
            }
            return;
        }
        /* with CCB_MARIA a texel is its first pixel on the screen only: all are in one column */
        a = x0; if(ix > 0) { if(a < 0) a = 0; if(a > cx || a >= x1) return; } else { if(a > cx) a = cx; if(a < 0 || a <= x1) return; }
        uint8_t *const at = g_to + (a << 2); const intptr_t delta = g_from - g_to; const int same = g_rmod == g_wmod;
        for(j = 0; j < n; j++, y += HDY1616) {
            int y0 = y >> 16, y1 = (y + HDY1616) >> 16; const uint32_t v = e[j];
            if(iy > 0 ? y0 > cy : y0 < 0) break;
            if((int32_t)v < 0 || y0 == y1) continue;
            if(iy > 0) { if(y0 < 0) y0 = 0; if(y0 >= y1) continue; } else { if(y0 > cy) y0 = cy; if(y0 <= y1) continue; }
            if(v >= ENT_MIX && !same) { dot(v, a, y0); continue; }
            uint8_t *to = at + place(0, y0, g_wmod); g_drawn++;
            if(v < ENT_MIX) F16(to) = v; else { const struct prog *g = cel.p[v >> 29 & 1]; F16(to) = mix(v, F16(to + delta), g, g->kind); }
        }
    }
}

/* a pixel that is any quadrangle; the corners as whole numbers. The rules are Opera's */
static inline int cross_at(int x0, int y0, int x1, int y1, int y) {
    int k = y - y0, dx = x1 - x0; if(!k || !dx) return x0;
    if((unsigned)(dx + 4096) < 8192 && (unsigned)(y1 - y0) < 4096) return (int)((float)(dx * k) / (float)(y1 - y0)) + x0;
    return dx * k / (y1 - y0) + x0;
}
static void quad(uint32_t v, int xA, int yA, int xB, int yB, int xC, int yC, int xD, int yD) {
    int lo = yA, hi = yA, end = MADAM.clipy + 1, right = MADAM.clipx + 1, y, x, m, p[4], u[4]; const int acw = !!(CCBFLAGS & CCB_ACW), accw = !!(CCBFLAGS & CCB_ACCW), maria = !!(CCBFLAGS & CCB_MARIA);
    if(yB < lo) lo = yB; else if(yB > hi) hi = yB;
    if(yC < lo) lo = yC; else if(yC > hi) hi = yC;
    if(yD < lo) lo = yD; else if(yD > hi) hi = yD;
    if(lo == hi) return;
    if(xA == xB && xB == xC && xC == xD) return;
    if(lo < 0) lo = 0;
    if(hi < end) end = hi;
    for(y = lo; y < end; y++) {
        int n = 0;
        if(y < yB) { if(y >= yA) p[n] = cross_at(xA, yA, xB, yB, y), u[n++] = 1; } else if(y < yA) p[n] = cross_at(xB, yB, xA, yA, y), u[n++] = 0;
        if(y < yC) { if(y >= yB) p[n] = cross_at(xB, yB, xC, yC, y), u[n++] = 1; } else if(y < yB) p[n] = cross_at(xC, yC, xB, yB, y), u[n++] = 0;
        if(y < yD) { if(y >= yC) p[n] = cross_at(xC, yC, xD, yD, y), u[n++] = 1; } else if(y < yC) p[n] = cross_at(xD, yD, xC, yC, y), u[n++] = 0;
        if(n & 1) { if(y < yA) { if(y >= yD) p[n] = cross_at(xD, yD, xA, yA, y), u[n] = 1; } else if(y < yD) p[n] = cross_at(xA, yA, xD, yD, y), u[n] = 0; }
        if(!n) continue;
        if(p[0] > p[1]) { x = p[0]; p[0] = p[1]; p[1] = x; x = u[0]; u[0] = u[1]; u[1] = x; }
        if(n > 2 && (u[2] ? accw : acw)) {
            x = p[2] < 0 ? 0 : p[2]; m = p[3] + 1 > right ? right : p[3] + 1;
            for(; x < m; x++) { dot(v, x, y); if(maria) return; }
        }
        if(u[0] ? accw : acw) {
            x = p[0] < 0 ? 0 : p[0]; m = p[1] + 1 > right ? right : p[1] + 1;
            for(; x < m; x++) { dot(v, x, y); if(maria) return; }
        }
    }
}
/* Which pixels a quadrangle covers depends on where its corners lie to each other only, and the pixels of a cel have few such shapes. So
 * these are remembered: spans of pixels relative to corner A, in the order quad() draws them. */
struct span { int8_t x, y; uint8_t len, pad; };
struct shape { uint32_t k1, k2, k3; int8_t n, x0, x1, y0, y1; struct span s[12]; };
#define SHAPE_BITS 9
#define SHAPES (1 << SHAPE_BITS)
#define IN(a, b) ((unsigned)((a) >> 16) <= (unsigned)cx && (unsigned)((b) >> 16) <= (unsigned)cy)
static int32_t g_tab_key[4];
static struct shape g_shape[SHAPES]; static uint32_t g_shape_flags = 1;
static void shape_make(struct shape *q, int xB, int yB, int xC, int yC, int xD, int yD) {
    int lo = 0, hi = 0, y, x, m, p[4], u[4]; const int xA = 0, yA = 0, acw = !!(CCBFLAGS & CCB_ACW), accw = !!(CCBFLAGS & CCB_ACCW), maria = !!(CCBFLAGS & CCB_MARIA);
    q->n = 0; q->x0 = q->y0 = 127; q->x1 = q->y1 = -128;
    if(yB < lo) lo = yB; else if(yB > hi) hi = yB;
    if(yC < lo) lo = yC; else if(yC > hi) hi = yC;
    if(yD < lo) lo = yD; else if(yD > hi) hi = yD;
    if(lo == hi || (!xB && !xC && !xD)) return;
    if(hi - lo > 6) { q->n = -1; return; }
    for(y = lo; y < hi; y++) {
        int n = 0, i;
        if(y < yB) { if(y >= yA) p[n] = cross_at(xA, yA, xB, yB, y), u[n++] = 1; } else if(y < yA) p[n] = cross_at(xB, yB, xA, yA, y), u[n++] = 0;
        if(y < yC) { if(y >= yB) p[n] = cross_at(xB, yB, xC, yC, y), u[n++] = 1; } else if(y < yB) p[n] = cross_at(xC, yC, xB, yB, y), u[n++] = 0;
        if(y < yD) { if(y >= yC) p[n] = cross_at(xC, yC, xD, yD, y), u[n++] = 1; } else if(y < yC) p[n] = cross_at(xD, yD, xC, yC, y), u[n++] = 0;
        if(n & 1) { if(y < yA) { if(y >= yD) p[n] = cross_at(xD, yD, xA, yA, y), u[n] = 1; } else if(y < yD) p[n] = cross_at(xA, yA, xD, yD, y), u[n] = 0; }
        if(!n) continue;
        if(p[0] > p[1]) { x = p[0]; p[0] = p[1]; p[1] = x; x = u[0]; u[0] = u[1]; u[1] = x; }
        for(i = n > 2 ? 2 : 0; i >= 0; i -= 2) if(u[i] ? accw : acw) {
            x = p[i]; m = p[i + 1]; if(x > m) continue;
            if(maria) m = x;
            q->s[q->n].x = x; q->s[q->n].y = y; q->s[q->n++].len = m - x + 1;
            if(x < q->x0) q->x0 = x;
            if(m > q->x1) q->x1 = m;
            if(y < q->y0) q->y0 = y;
            if(y > q->y1) q->y1 = y;
            if(maria) return;
        }
    }
}
/* Which way does it face? As TexelFacing(), for pixels that are not huge. */
static inline uint32_t facing(int32_t ax, int32_t ay, int32_t bx, int32_t by) { return (int64_t)ax * by - (int64_t)ay * bx > 0 ? CCB_ACW : CCB_ACCW; }
static __attribute__((noinline)) void any_shape(const uint32_t *e, int n, int32_t x, int32_t y, int32_t hx, int32_t hy, int32_t x2, int32_t y2, int32_t hx2, int32_t hy2, int check) {
    const int cx = MADAM.clipx, cy = MADAM.clipy, ends = (CCBFLAGS & CCB_PACKED) || !(PRE1 & PRE1_LRFORM) || (PRE0 & PRE0_BPP_MASK) != PRE0_BPP_16;    /* Opera does not stop a row there */
    const uint32_t flags = CCBFLAGS & (CCB_ACW | CCB_ACCW | CCB_MARIA), *const end = e + n; struct shape *q = g_shape; uint32_t drawn = 0, A, D; int j, inside;
    if(flags != g_shape_flags) { g_shape_flags = flags; for(j = 0; j < SHAPES; j++) g_shape[j].k3 = 0x7FFFFFFF; g_tab_key[0] = 0x7FFFFFFF; }
    /* The texels from in0 to in1 lie on the screen as a whole. */
    const uint32_t *in0 = e, *in1 = e;
    if(abs(hx) < 1 << 20 && abs(hx2) < 1 << 20 && abs(hy) < 1 << 20 && abs(hy2) < 1 << 20) {
        const int32_t at[4] = { x, x2, y, y2 }, by[4] = { hx, hx2, hy, hy2 }; float lo = 0, hi = n;
        for(j = 0; j < 4; j++) {
            const float a = at[j], last = (float)(((j < 2 ? cx : cy) + 1) * 65536 - 1);
            if(!by[j]) { if(a < 0 || a > last) hi = -1; continue; }
            const float r = 1.0f / (float)by[j]; float p = -a * r, q = (last - a) * r; if(p > q) { const float s = p; p = q; q = s; }
            if(p + 1 > lo && p > 0) lo = p + 1;
            if(q - 1 < hi && q < n) hi = q - 1;
        }
        if(hi - lo >= 2) {
            const int a = (int)lo + (lo > 0), b = (int)hi;
            if(b > a && IN(x + a * hx, y + a * hy) && IN(x2 + a * hx2, y2 + a * hy2) && IN(x + b * hx, y + b * hy) && IN(x2 + b * hx2, y2 + b * hy2)) in0 = e + a, in1 = e + b;
        }
    }
#ifdef __sh__
    struct walk w = { .hx = hx, .hy = hy, .hx2 = hx2, .hy2 = hy2, .end = in1, .to = g_to, .wmod = g_wmod, .face = check ? (flags >> 17 & 3 ? flags >> 17 & 3 : 4) : 0, .shapes = g_shape };
    _Static_assert(sizeof(struct shape) == 68 && offsetof(struct shape, n) == 12 && offsetof(struct shape, s) == 17, "cel_walk() knows these");
#endif
    /* Seen from the side most pixels lie between two lines and show nothing: go on to where the next line begins. */
    const int flat = hy > -0x2800 && hy < 0x2800 && hy2 > -0x2800 && hy2 < 0x2800; const float f1 = hy ? 1.0f / (float)abs(hy) : 0, f2 = hy2 ? 1.0f / (float)abs(hy2) : 0;
    /* a corner in one word, x above y, and y never below 0: so differences are those of both */
    #define CORNER(a, b) (((uint32_t)(a) & 0xFFFF0000) | (uint32_t)(b) >> 16)
    #define Y_BIAS 0x40000000
    y += Y_BIAS; y2 += Y_BIAS; A = CORNER(x, y); D = CORNER(x2, y2);
    for(; e < end; e++) {
        inside = e >= in0 && e < in1;
#ifdef __sh__
        if(inside) {
            w.x = x; w.y = y; w.x2 = x2; w.y2 = y2; w.e = e; w.A = A; w.D = D; w.q = q;
            cel_walk(&w);
            x = w.x; y = w.y; x2 = w.x2; y2 = w.y2; e = w.e; A = w.A; D = w.D; q = w.q;
            if(e >= end) break;
            inside = e < in1;
        }
#endif
        if(!inside && flat && !((A ^ D) & 0xFFFF) && IN(x, y - Y_BIAS)) {
            int k = end - e, a;
            if(hy) { a = (int)((float)(hy > 0 ? 0xFFFF - (y & 0xFFFF) : y & 0xFFFF) * f1) - 1; if(a < k) k = a; }
            if(hy2) { a = (int)((float)(hy2 > 0 ? 0xFFFF - (y2 & 0xFFFF) : y2 & 0xFFFF) * f2) - 1; if(a < k) k = a; }
            if(k > 1 && (unsigned)(x + k * hx) >> 16 <= (unsigned)cx) {
                x += k * hx; y += k * hy; x2 += k * hx2; y2 += k * hy2; A = CORNER(x, y); D = CORNER(x2, y2); e += k; if(e >= end) break;
                inside = e >= in0 && e < in1;
            }
        }
        const uint32_t v = *e; const int32_t bx = x + hx, by = y + hy, ex = x2 + hx2, ey = y2 + hy2; const uint32_t B = CORNER(bx, by), C = CORNER(ex, ey);
        if((int32_t)v >= 0) {
            const uint32_t k1 = B - A, k2 = C - A, k3 = D - A;
            if(q->k1 != k1 || q->k2 != k2 || q->k3 != k3) {
                q = g_shape + ((k1 * 0x9E3779B1u ^ k2 * 0x85EBCA6Bu ^ k3 * 0xC2B2AE3Du) >> (32 - SHAPE_BITS));
                if(q->k1 != k1 || q->k2 != k2 || q->k3 != k3) {
                    const int X = x >> 16, Y = y >> 16, b = (bx >> 16) - X, c = (ex >> 16) - X, d = (x2 >> 16) - X, f = (by >> 16) - Y, g = (ey >> 16) - Y, h = (y2 >> 16) - Y;
                    q->k1 = k1; q->k2 = k2; q->k3 = k3;
                    if((uint32_t)((b + 64) | (c + 64) | (d + 64) | (f + 64) | (g + 64) | (h + 64)) & ~127u) q->n = -1; else shape_make(q, b, f, c, g, d, h);
                }
            }
            int s = q->n;
            if(!s && inside) goto next;
            const int X = x >> 16, Y = (y >> 16) - (Y_BIAS >> 16);
            if(!s && (unsigned)X <= (unsigned)cx && (unsigned)Y <= (unsigned)cy) goto next;
            if(s >= 0 && check) { if(!(flags & facing((ex - x) >> 1, (ey - y) >> 1, (x2 - bx) >> 1, (y2 - by) >> 1))) goto next; }
            if(s > 0 && (inside || ((unsigned)(X + q->x0) <= (unsigned)cx && (unsigned)(X + q->x1) <= (unsigned)cx && (unsigned)(Y + q->y0) <= (unsigned)cy && (unsigned)(Y + q->y1) <= (unsigned)cy))) {
                const struct span *p = q->s; int k;
                if(v < ENT_MIX) do {
                    uint8_t *to = g_to + place(X + p->x, Y + p->y, g_wmod); k = p->len; p++; drawn += k;
                    do { F16(to) = v; to += 4; } while(--k);
                } while(--s);
                else if(g_rmod != g_wmod) do { for(k = 0; k < p->len; k++) dot(v, X + p->x + k, Y + p->y); p++; } while(--s);
                else {
                    const struct prog *g = cel.p[v >> 29 & 1]; const intptr_t delta = g_from - g_to;
                    do { uint8_t *to = g_to + place(X + p->x, Y + p->y, g_wmod); k = p->len; p++; drawn += k; do { F16(to) = mix(v, F16(to + delta), g, g->kind); to += 4; } while(--k); } while(--s);
                }
                goto next;
            }
            {
                const int32_t ay = y - Y_BIAS, dy = y2 - Y_BIAS, by_ = by - Y_BIAS, ey_ = ey - Y_BIAS; const int xB = bx >> 16, yB = by_ >> 16, xC = ex >> 16, yC = ey_ >> 16, xD = x2 >> 16, yD = dy >> 16;
                if(s < 0 && check && !(flags & TexelFacing(x, ay, bx, by_, ex, ey_, x2, dy))) goto next;
                if((X & xB & xC & xD) < 0) { if(ends && hx2 < 0 && HDDX1616 < 0) break; }
                else if(X > cx && xB > cx && xC > cx && xD > cx) { if(ends && hx2 > 0 && HDDX1616 > 0) break; }
                else if((Y & yB & yC & yD) < 0) { if(ends && hy2 < 0 && HDDY1616 < 0) break; }
                else if(Y > cy && yB > cy && yC > cy && yD > cy) { if(ends && hy2 > 0 && HDDY1616 > 0) break; }
                else quad(v, X, Y, xB, yB, xC, yC, xD, yD);
            }
        }
        next:
        x = bx; y = by; x2 = ex; y2 = ey; A = B; D = C;
    }
    
#ifdef __sh__
    drawn += w.drawn;
#endif
    g_drawn += drawn;
}

/* A row that lies level, as those of a floor do: between two lines of the screen, y0 and y1, with (x, hx) on the upper and (x2, hx2) on the
 * lower one. Every pixel covers from one border to the next, both included. For cels that show both sides. */
static __attribute__((noinline)) void level(const uint32_t *e, int n, int32_t x, int32_t hx, int32_t x2, int32_t hx2, int y0, int y1) {
    const int cx = MADAM.clipx, cy = MADAM.clipy, high = y1 - y0; uint32_t drawn = 0; const uint32_t *const end = e + n; static int8_t part[128];
    for(int m = 0; m < high; m++) {
        const int Y = y0 + m; if(Y < 0) continue; if(Y > cy) break;
        uint8_t *const line = g_to + place(0, Y, g_wmod); int32_t p = x, q = x2; int A = p >> 16, D = q >> 16, last;
        if(m) for(int k = -64; k < 64; k++) part[k + 64] = (int)((float)(k * m) / (float)high);
        /* where the border from (a, y0) to (d, y1) crosses this line */
        #define AT(a, d) (!m ? (a) : (a) + ((unsigned)((d) - (a) + 64) < 128 ? part[(d) - (a) + 64] : cross_at(0, 0, (d) - (a), high, m)))
        last = AT(A, D);
        for(const uint32_t *in = e; in < end;) {
            const uint32_t v = *in++; p += hx; q += hx2; const int B = p >> 16, C = q >> 16, next = AT(B, C); int lo = last < next ? last : next, hi = last < next ? next : last;
            const int none = A == B && B == C && C == D; last = next; A = B; D = C;
            if((int32_t)v < 0 || none) continue;
            if((unsigned)lo > (unsigned)cx || (unsigned)hi > (unsigned)cx) { if(hi < 0 || lo > cx) continue; if(lo < 0) lo = 0; if(hi > cx) hi = cx; }
            if(v < ENT_MIX) { uint8_t *to = line + (lo << 2); drawn += hi - lo + 1; do { F16(to) = v; to += 4; } while(++lo <= hi); }
            else do dot(v, lo, Y); while(++lo <= hi);
        }
        #undef AT
    }
    g_drawn += drawn;
}

/* The usual case: all pixels of the cel are the same parallelogram, and which of its few shapes a pixel has is told by the fractions of
 * its first corner: 4 bits for x, 4 for y. */
static struct shape *g_tab[256]; static struct shape g_tab_shape[48]; static int g_tab_used;
static struct shape *tab_make(uint32_t fx, uint32_t fy, int idx, int32_t hx, int32_t hy, int32_t vx, int32_t vy) {
    int32_t x = fx, y = fy; int b = (x + hx) >> 16, c = (x + hx + vx) >> 16, d = (x + vx) >> 16, f = (y + hy) >> 16, g = (y + hy + vy) >> 16, h = (y + vy) >> 16; struct shape *q;
    if(g_tab_used == 48) { memset(g_tab, 0, sizeof g_tab); g_tab_used = 0; }
    q = g_tab_shape + g_tab_used++; g_tab[idx] = q;
    if((uint32_t)((b + 64) | (c + 64) | (d + 64) | (f + 64) | (g + 64) | (h + 64)) & ~127u) q->n = -1; else shape_make(q, b, f, c, g, d, h);
    return q;
}
static __attribute__((noinline)) void parallel(const uint32_t *e, int n, int32_t x, int32_t y, int32_t hx, int32_t hy, int32_t vx, int32_t vy) {
    const int cx = MADAM.clipx, cy = MADAM.clipy; const uint32_t hxf = hx & 0xFFFF, hyf = hy & 0xFFFF, vxf = vx & 0xFFFF, vyf = vy & 0xFFFF; const uint32_t *end = e + n; uint32_t drawn = 0; int inside;
    { int32_t ex = x + n * hx, ey = y + n * hy;
      inside = IN(x, y) && IN(ex, ey) && IN(x + vx, y + vy) && IN(ex + vx, ey + vy); }
    for(; e < end; e++, x += hx, y += hy) {
        uint32_t v = *e, f, a, i; struct shape *q; int X, Y, k, s;
        if((int32_t)v < 0) continue;
        f = x & 0xFFFF; a = f + hxf; i = (a + vxf) >> 16 << 2 | a >> 16 | (f + vxf) >> 16 << 1;
        f = y & 0xFFFF; a = f + hyf; i |= ((a + vyf) >> 16 << 2 | a >> 16 | (f + vyf) >> 16 << 1) << 4;
        q = g_tab[i]; if(!q) q = tab_make(x & 0xFFFF, y & 0xFFFF, i, hx, hy, vx, vy);
        if(!(s = q->n)) continue;
        X = x >> 16; Y = y >> 16;
        if(s < 0) { quad(v, X, Y, (x + hx) >> 16, (y + hy) >> 16, (x + hx + vx) >> 16, (y + hy + vy) >> 16, (x + vx) >> 16, (y + vy) >> 16); continue; }
        if(!inside && ((unsigned)(X + q->x0) > (unsigned)cx || (unsigned)(X + q->x1) > (unsigned)cx || (unsigned)(Y + q->y0) > (unsigned)cy || (unsigned)(Y + q->y1) > (unsigned)cy)) {
            if(!(CCBFLAGS & CCB_MARIA) && (X + q->x1 < 0 || X + q->x0 > cx || Y + q->y1 < 0 || Y + q->y0 > cy)) continue;
            quad(v, X, Y, (x + hx) >> 16, (y + hy) >> 16, (x + hx + vx) >> 16, (y + hy + vy) >> 16, (x + vx) >> 16, (y + vy) >> 16); continue;
        }
        const struct span *p = q->s;
        if(v < ENT_MIX) do {
            uint8_t *to = g_to + place(X + p->x, Y + p->y, g_wmod); k = p->len; p++; drawn += k;
            do { F16(to) = v; to += 4; } while(--k);
        } while(--s);
        else do { for(k = 0; k < p->len; k++) dot(v, X + p->x + k, Y + p->y); p++; } while(--s);
    }
    g_drawn += drawn;
}

/* Which texels of a row can touch the screen? The row lies between the lines (x, y) and (x2, y2), each with its own step. *a, *b: from, to.
 * A little too many rather than one too few: the edges are for those who draw. */
struct reach { int32_t hx, hy, hx2, hy2; float r[4]; };          /* the steps, and 1 / them */
static void reach_steps(struct reach *q, int32_t hx, int32_t hy, int32_t hx2, int32_t hy2) {
    if(hx != q->hx) q->hx = hx, q->r[0] = hx ? 1.0f / (float)hx : 0;
    if(hx2 != q->hx2) q->hx2 = hx2, q->r[1] = hx2 ? 1.0f / (float)hx2 : 0;
    if(hy != q->hy) q->hy = hy, q->r[2] = hy ? 1.0f / (float)hy : 0;
    if(hy2 != q->hy2) q->hy2 = hy2, q->r[3] = hy2 ? 1.0f / (float)hy2 : 0;
}
static int in_reach(const struct reach *q, int32_t x, int32_t y, int32_t x2, int32_t y2, int n, int *a, int *b) {
    const float edge[2] = { (MADAM.clipx + 2) * 65536.0f, (MADAM.clipy + 2) * 65536.0f }, at[4] = { x, x2, y, y2 }; const int32_t step[4] = { q->hx, q->hx2, q->hy, q->hy2 };
    float lo = 0, hi = n;
    /* far out the numbers wrap around: such a cel is drawn as a whole */
    for(int j = 0; j < 4; j++) { const float e = at[j] + (float)step[j] * n; if(e > 2.0e9f || e < -2.0e9f) { *a = 0; *b = n; return n > 0; } }
    for(int j = 0; j < 4; j += 2) for(int s = 0; s < 2; s++) {   /* not left of (above) the screen; not right of (below) it: true for one of the two lines at least */
        float from = n, to = 0;
        for(int k = j; k < j + 2; k++) {
            const float d = s ? edge[j >> 1] - at[k] : at[k] + 65536.0f; const int up = s ? step[k] < 0 : step[k] > 0;     /* how far inside at texel 0 */
            if(!step[k]) { if(d >= 0) { from = 0; to = n; } continue; }
            const float c = s ? d * q->r[k] : -d * q->r[k];      /* where it crosses */
            if(up) { if(c < from) from = c; to = n; } else { if(c > to) to = c; from = 0; }
        }
        if(from > lo) lo = from;
        if(to < hi) hi = to;
    }
    if(hi + 3 < lo) return 0;
    *a = lo > 2 ? (int)lo - 2 : 0; *b = hi + 3 < n ? (int)hi + 3 : n;
    return *a < *b;
}

/* A picture in the layout of the frame buffer, straight onto it and not changed: two rows at once where they lie alike. Returns how many
 * rows are done */
static int copy_lr(uint32_t src, int32_t row_bytes, int start, int i, int rows, int n, int px, int py) {
    const uint32_t keep = cel.keep, set = cel.set, keep2 = keep << 16 | (keep & 0xFFFF), set2 = set << 16 | set; const uint32_t high = cel.identity ? 0 : 0x80008000, high1 = high & 0x8000; int first = i;
    while(i < rows) {
        uint32_t at = src + (uint32_t)XY2OFF(0, i, row_bytes); const uint32_t *s = WORD_AT(at) + start, *end = s + n; uint8_t *d = g_to + place(px, py, g_wmod);
        #define DARK(c) cel.dark[((c) >> 14 & 2) | ((c) & 1)]
        if(!(i & 1) && !(py & 1) && i + 1 < rows) {
            uint32_t *q = (uint32_t *)(d - 2);
            for(; s < end; s++, q++) {
                if(end - s > 3) { int k = cel_copy4(s, q, (end - s) >> 2, &cel.two); s += k * 4; q += k * 4; if(s == end) break; }
                uint32_t v = *s, h = v >> 16, l = v & 0xFFFF;
                if(!((uintptr_t)s & 28)) { __builtin_prefetch(s + 16); __builtin_prefetch(q + 16); }
                if(v & high) { uint32_t e[2]; int x = px + (q - (uint32_t *)(d - 2)); row_16(e, s, 0, 1, 2); g_drawn -= 2; dot(e[0], x, py); dot(e[1], x, py + 1); continue; }
                if((h & 0x7FFE) && (l & 0x7FFE)) { *q = (v & keep2) | set2; continue; }
                h = (h & 0x7FFE) ? (h & keep) | set : DARK(h); l = (l & 0x7FFE) ? (l & keep) | set : DARK(l);
                if((int32_t)(h | l) >= 0) *q = h << 16 | l;
                else { if((int32_t)h >= 0) F16((uint8_t *)q + 2) = h; else g_drawn--; if((int32_t)l >= 0) F16(q) = l; else g_drawn--; }
            }
            g_drawn += n * 2; i += 2; py += 2;
        } else {
            int sh = at >> 1 & 1 ? 0 : 16;
            for(int x = px; s < end; d += 4, x++) {
                uint32_t c = *s++ >> sh & 0xFFFF;
                if(c & high1) { uint32_t e; g_raw[0] = c; row_16(&e, g_raw, 1, 1, 1); g_drawn--; dot(e, x, py); continue; }
                c = (c & 0x7FFE) ? (c & keep) | set : DARK(c); if((int32_t)c >= 0) F16(d) = c; else g_drawn--; }
            g_drawn += n; i++; py++;
        }
    }
    return i - first;
}

#ifdef _arch_dreamcast
#include "cel_gpu.h"
#endif
static inline uint32_t work_now(void) { return g_CEL_TEXELS_WALKED > g_CEL_PIXELS_DRAWN ? g_CEL_TEXELS_WALKED : g_CEL_PIXELS_DRAWN; }
static void cel_draw(void) {
    bool packed = CCBFLAGS & CCB_PACKED, lr = !packed && (PRE1 & PRE1_LRFORM); int bpp = BPP[PRE0 & PRE0_BPP_MASK], i, n, start = 0, rows;
    int32_t x0 = XPOS1616, y0 = YPOS1616, vx = VDX1616, vy = VDY1616, x, y; uint32_t row_bytes = 0, skipx = PRE0_SKIPX(PRE0), src = PDATA, width = 0;
    SPRHI = ((PRE0 & PRE0_VCNT_MASK) >> PRE0_VCNT_SHIFT) + 1;
    if(!packed) {
        if(lr) SPRHI <<= 1;
        if(lr && bpp == 16) skipx = 0;                          /* as Opera has it */
        row_bytes = ((bpp < 8 ? (PRE1 & PRE1_WOFFSET8_MASK) >> PRE1_WOFFSET8_SHIFT : (PRE1 & PRE1_WOFFSET10_MASK) >> PRE1_WOFFSET10_SHIFT) + 2) << 2;
        width = 1 + (PRE1 & PRE1_TLHPCNT_MASK);
        if(skipx >= width) { SPRWI = 0; HDX1616 += HDDX1616 * SPRHI; HDY1616 += HDDY1616 * SPRHI; goto end; }
        SPRWI = width - skipx;
    }
    if(TestInitVisual(packed)) goto end;
    g_rmod = MADAM.rmod; g_wmod = MADAM.wmod;
    { uint32_t reach = (MADAM.clipy + 2) / 2 * (g_wmod > g_rmod ? g_wmod : g_rmod) + MADAM.clipx * 4 + 4, r = REGCTL2 & ~3u, t = REGCTL3 & ~3u;
      if(r + reach > PORT_RAM_BLOCK || t + reach > PORT_RAM_BLOCK || r >= PORT_RAM_BLOCK || t >= PORT_RAM_BLOCK) goto end;     /* would leave the memory */
      g_from = DRAM + r; g_to = DRAM + t; }
#ifdef _arch_dreamcast
    { const struct source s = { src & (PORT_RAM_BLOCK - 4), row_bytes, skipx, 0, lr, bpp, packed, SPRWI, SPRHI };
      const int done = cel_gpu(&s);
      if(done && GPU_ALONE) { if(TEXEL_DRAW_FUNC == TEXEL_DRAW_FUNC_ARBITRARY) { HDX1616 += HDDX1616 * SPRHI; HDY1616 += HDDY1616 * SPRHI; } goto end; }
    }
#endif
    int w = packed ? 1 : SPRWI, l = XPOS1616 >> 16, r = l, a = YPOS1616 >> 16, b = a;        /* about where it is; how wide a packed one is only its rows know */
    if(picture_late > 0) for(int k = 1; k < 4; k++) {
        const int x = (XPOS1616 + (int64_t)(k & 1) * w * HDX1616 + (int64_t)(k >> 1) * SPRHI * VDX1616) >> 16, y = (YPOS1616 + (int64_t)(k & 1) * w * HDY1616 + (int64_t)(k >> 1) * SPRHI * VDY1616) >> 16;
        if(x < l) l = x; if(x > r) r = x; if(y < a) a = y; if(y > b) b = y;
    }
    if(picture_left_out(REGCTL3 & ~3u, l, a, r - 1, b - 1)) {
        if(TEXEL_DRAW_FUNC == TEXEL_DRAW_FUNC_ARBITRARY) { HDX1616 += HDDX1616 * SPRHI; HDY1616 += HDDY1616 * SPRHI; }
        g_CEL_TEXELS_WALKED += g_CEL_LAST_WORK; g_CEL_PIXELS_DRAWN += g_CEL_LAST_WORK;
        goto end;
    }
    const uint32_t before = work_now();
    cel_setup(packed); g_drawn = 0; x = XPOS1616; y = YPOS1616; rows = SPRHI; i = 0; n = 0;
    int line = TEXEL_DRAW_FUNC == TEXEL_DRAW_FUNC_LINE, any = TEXEL_DRAW_FUNC == TEXEL_DRAW_FUNC_ARBITRARY, check = 0, room = ROOM;
    if(line) {
        start = TEXTURE_WI_START; rows = TEXTURE_HI_LIM; room = TEXTURE_WI_LIM - start; if(room <= 0) goto end;
        if(!packed) { i = TEXTURE_HI_START; if(room > SPRWI - start) room = SPRWI - start; }
        if(room <= 0) goto end;
        if(room > ROOM) room = ROOM;
    } else if(!packed) room = SPRWI;
    if(any && (CCBFLAGS & (CCB_ACW | CCB_ACCW)) != (CCB_ACW | CCB_ACCW)) check = 1;
    int same = any && !HDDX1616 && !HDDY1616;
    if(same) {
        int32_t key[4] = { HDX1616, HDY1616, VDX1616, VDY1616 }; const uint32_t flags = CCBFLAGS & (CCB_ACW | CCB_ACCW | CCB_MARIA);
        if(check && !(CCBFLAGS & TexelFacing(x, y, x + HDX1616, y + HDY1616, x + HDX1616 + VDX1616, y + HDY1616 + VDY1616, x + VDX1616, y + VDY1616))) goto end;      /* all show their back */
        if(memcmp(key, g_tab_key, sizeof key) || flags != g_shape_flags) {
            memcpy(g_tab_key, key, sizeof key); memset(g_tab, 0, sizeof g_tab); g_tab_used = 0;
            if(flags != g_shape_flags) { g_shape_flags = flags; for(int j = 0; j < SHAPES; j++) g_shape[j].k3 = 0x7FFFFFFF; }
        }
    }
    if(!packed && i) { x += i * VDX1616; y += i * VDY1616; }
    cel.quick = bpp == 16 && cel.low && (PRE0 & PRE0_LINEAR) && !(cel.lsb_mask && cel.lsb_shift);
    if(bpp == 16 && (PRE0 & PRE0_LINEAR) && !(cel.quick && cel.identity)) cel.mixer = mixer();
    if(cel.quick || (bpp == 16 && cel.low && (PRE0 & PRE0_LINEAR))) for(int k = 0; k < 4; k++) cel.dark[k] = ent_of((k & 2) << 14 | (k & 1), 0x49);
    if(line && lr && cel.quick && HDX1616 > 0 && !VDX1616 && VDY1616 == 0x10000 && i < rows) {
        uint32_t a = (src & (PORT_RAM_BLOCK - 4)), len = (rows / 2 + 1) * row_bytes + (start + n + room) * 4 + 8, b = g_to - DRAM, reach = (MADAM.clipy + 2) / 2 * g_wmod + MADAM.clipx * 4 + 8;
        if(a + len <= PORT_RAM_BLOCK && (a + len <= b || b + reach <= a)) { copy_lr(src, row_bytes, start + skipx, i, rows, room, (x + start * HDX1616) >> 16, y >> 16); i = rows; }
    }
    struct reach reach = { 0 }; const int whole = room;
    for(; i < rows; i++, x += VDX1616, y += VDY1616) {
        int show = !line || i >= TEXTURE_HI_START, to = whole; const int32_t hx = HDX1616, hy = HDY1616; int flat = 0;
        if(any) { HDX1616 += HDDX1616; HDY1616 += HDDY1616; }
        if(!line) {
            flat = any && !hy && !HDY1616; reach_steps(&reach, hx, hy, HDX1616, HDY1616); show = in_reach(&reach, x, y, x + VDX1616, y + VDY1616, whole, &start, &to); room = to - start;
            if(flat) { const int a = y >> 16, b = (y + VDY1616) >> 16; if(a == b) show = 0; }              /* between two lines */
            if(any) g_CEL_TEXELS_WALKED += packed ? (show ? room : 0) : whole;
        }
        if(packed) { uint32_t at = src; n = row_packed(show ? g_ent : NULL, at, bpp, start, room, &src); if(!show) continue; }
        else {
            if(!show) continue;
            uint32_t at = src + (lr ? (uint32_t)XY2OFF(0, i, row_bytes) : row_bytes * i), bits = (skipx + start) * bpp; n = room;
            if(bpp == 16) { if(lr) row_16(g_ent, WORD_AT(at) + start + skipx, at >> 1 & 1, 2, n); else row_16(g_ent, WORD_AT(at) + (bits >> 5), bits >> 4 & 1, 1, n); }
            else if(lr) row_lr(g_ent, WORD_AT(at), at >> 1 & 1, bits, bpp, n);
            else row_bits(g_ent, WORD_AT(at), bits, bpp, n);
        }
        if(line) {
            int px = (x + start * HDX1616) >> 16, py = (y + start * HDY1616) >> 16;
            if(HDX1616) across(g_ent, n, px, py, HDX1616 > 0 ? 4 : -4); else down(g_ent, n, px, py, HDY1616 > 0 ? 1 : -1);
        } else if(!any) scaled(g_ent, n, x + start * hx, y + start * hy);
        else if(flat && !check && !(CCBFLAGS & CCB_MARIA)) {
            const int a = y >> 16, b = (y + VDY1616) >> 16; const int32_t xa = x + start * hx, xb = x + VDX1616 + start * HDX1616;
            if(a < b) level(g_ent, n, xa, hx, xb, HDX1616, a, b); else level(g_ent, n, xb, HDX1616, xa, hx, b, a);
        } else if(same) parallel(g_ent, n, x + start * hx, y + start * hy, hx, hy, VDX1616, VDY1616);
        else any_shape(g_ent, n, x + start * hx, y + start * hy, hx, hy, x + VDX1616 + start * HDX1616, y + VDY1616 + start * HDY1616, HDX1616, HDY1616, check);
    }
    g_CEL_PIXELS_DRAWN += g_drawn;
    g_CEL_LAST_WORK += ((int32_t)(work_now() - before) - (int32_t)g_CEL_LAST_WORK) / 32;
end:
    if(packed) SPRWI++;
    StoreXYPosFromDrawHeight(x0, y0, vx, vy, SPRHI);
}
