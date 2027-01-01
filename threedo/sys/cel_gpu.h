/* Cels as polygons of the PowerVR. Part of cel.h; 1 from cel_gpu() means that nothing is left to draw.
 *
 * A cel becomes a texture once, with what the pixel processor makes of it, and is used as long as its data, palette and program stay the same.
 * What is mixed with the frame (A(cel) + k * frame) is blended with the alpha of the polygon, 1 - k. How bright the cel is, which programs
 * change all the time, is the colour of the polygon. */
#include "gpu.h"
struct way { uint32_t x, full; float s, k, o; int many; };              /* the program the texture is made with; brightness; how much of the frame stays; what is added, in levels; many: that depends on the pixel */
static uint32_t g_plut_hash;
/* For those where it depends: A in 0 to 31 and K in 0 to 62 (31: all of the frame), by the cel's colour and its multiplier. */
struct parts { uint32_t key; uint8_t ok, twice, adds; uint8_t a[8][32], k[8][32]; };
static struct parts g_parts[32]; static int g_parts_at;
static struct parts *parts_of(uint32_t x) {
    const uint32_t key = x | (CCBFLAGS & (CCB_USEAV | CCB_PXOR)) << 8 | 0x80000000; struct parts *p; int i, m, v, f, c;
    for(i = 0; i < 32; i++) if(g_parts[i].key == key) return g_parts + i;
    p = g_parts + g_parts_at++ % 32; memset(p, 0, sizeof *p); p->key = key; p->ok = 1;
    for(m = 0; m < 8; m++) for(v = 0; v < 32; v++) {
        if(m && (x >> 13 & 3) != 1) { p->a[m][v] = p->a[0][v]; p->k[m][v] = p->k[0][v]; continue; }
        const int a = channel(x, CCBFLAGS, v, 0, m), up = channel(x, CCBFLAGS, v, 3, m) >= a; float k = 1; static const uint8_t at[5] = { 31, 20, 12, 6, 3 };
        for(i = 0; i < 5; i++) if((c = channel(x, CCBFLAGS, v, at[i], m)) < 31 && !(up && c < a)) { k = (c - a + (i < 2 ? .4f : .2f)) / at[i]; break; }
        if(i == 5) { const int mxf = (x >> 13 & 3) == 0 ? x >> 10 & 7 : (x >> 13 & 3) == 1 ? m : v >> 2, d = (x >> 13 & 3) == 2 ? v & 3 : x >> 8 & 3; if(x >> 15 & 1) k = (mxf + 1) / (float)(1 << PDV(d)) * (x & 1 ? .5f : 1); }     /* too bright to be seen: from what it is made of */
        if(k < 0) { p->ok = 0; k = 0; }
        const int bright = k > 2; if(bright) k = 2;             /* more than twice as bright: so be it */
        for(f = 0; f < 32 && !bright; f += 5) { c = a + (int)(k * f); if(c > 31) c = 31; if(abs(c - channel(x, CCBFLAGS, v, f, m)) > 3) { p->ok = 0; } }
        p->a[m][v] = a; p->k[m][v] = (int)(k * 31 + .5f); if(p->k[m][v] > 32) p->twice = 1; if(a) p->adds = 1;
    }
    return p;
}
static int way_of(uint32_t x, struct way *w) {                  /* 0: cannot be done so */
    const struct prog *p = program(x); const int s1 = x >> 15 & 1, s2 = x >> 6 & 3, ms = x >> 13 & 3, dv1 = x >> 8 & 3, mxf = x >> 10 & 7, av = x >> 1 & 31, use = !!(CCBFLAGS & CCB_USEAV), odd = (CCBFLAGS & CCB_PXOR) || (use && av & 5);
    const float half = x & 1 ? .5f : 1; w->x = w->full = x; w->s = 1; w->k = w->o = 0; w->many = 0;
    if(p->kind == P_PLAIN) { const float s = (mxf + 1) / (float)(1 << PDV(dv1)) * half; if(!odd && !ms && !s2 && (gpu_low ? s == 1 : s <= 1)) w->x = 0x1F00, w->s = s; else if(!odd && !use && !ms && !s1 && s2 == 1 && !gpu_low && s <= 1) w->x = 0x1F00, w->s = s, w->o = av * half; return 1; }
    if(p->kind == P_ADD) {
        w->k = p->mul / (float)(1 << p->sh) * half; if(w->k > 1) { w->many = 1; return parts_of(x)->ok; }
        if(!s1 && !ms && !odd) { const float s = (mxf + 1) / (float)(1 << PDV(dv1)) * half; if(s <= 1) w->x = 0x1F00, w->s = s; }
        if(s1 && s2 == 3 && !odd) w->x = 0x1F00, w->s = half / (1 << (use ? av >> 3 : 0));
        return 1;
    }
    if(p->kind == P_FRAME) { int v; w->k = p->tab[0][31] / 31.0f; w->x = 0; w->s = 0; for(v = 0; v < 32; v++) if(abs(p->tab[0][v] - (int)(w->k * v)) > 1) { w->many = 1; return parts_of(x)->ok; } return 1; }
    if(p->kind == P_SLOW) { w->many = 1; return parts_of(x)->ok; }
    return 0;
}
static uint32_t tint(const struct way *w) { int c = (int)(w->s * gpu_even + .5f), a = (int)((1 - w->k) * 255 + .5f); return (uint32_t)a << 24 | c * 0x10101; }
/* What a texture holds: the finished cel, or one of the parts: how much of the frame stays, halved if "twice"; where it is doubled; what is added */
enum { T_ALL, T_TIMES, T_HALVED, T_TWICE, T_ADD };
static const struct parts *g_part[2];
static uint16_t texel(uint32_t e, int what) {
    if((int32_t)e < 0) return what == T_TIMES || what == T_HALVED ? 0x7FFF : 0;
    const int h = e >> 29 & 1, mixed = e >= ENT_MIX; const struct prog *p = cel.p[h]; int r, g, b;
    if(what == T_TIMES || what == T_HALVED || what == T_TWICE) {
        if(what == T_TWICE) { if(!mixed) return 0; return 0xFFFF; }
        if(!mixed) return 0x8000;
        if(p->kind == P_SLOW) { const int m = e >> 16 & 511; const struct parts *q = g_part[h]; r = q->k[m >> 6][e >> 10 & 31]; g = q->k[m >> 3 & 7][e >> 5 & 31]; b = q->k[m & 7][e & 31]; }
        else { float k = p->kind == P_FRAME ? p->tab[0][31] / 31.0f : p->mul / (float)(1 << p->sh) * (p->half ? .5f : 1); if(k > 2) k = 2; r = g = b = (int)(k * 31 + .5f); }
        if(what == T_HALVED) r = (r + 1) >> 1, g = (g + 1) >> 1, b = (b + 1) >> 1;
        if(r > 31) r = 31; if(g > 31) g = 31; if(b > 31) b = 31;
        return 0x8000 | r << 10 | g << 5 | b;
    }
    if(!mixed) {
        if(gpu_low && !(e & 0x8000)) { const int x = e >> 10 & 31, y = e >> 5 & 31, z = e & 31; gpu_low_used |= (x < 9 ? 1u << x : 0) | (y < 9 ? 512u << y : 0) | (z < 9 ? 1u << 18 << z : 0); }
        return gpu_color(e) | 0x8000;
    }
    if(p->kind == P_FRAME) return what == T_ADD ? 0 : 0x8000;
    if(p->kind == P_SLOW) { const int m = e >> 16 & 511; const struct parts *q = g_part[h]; r = q->a[m >> 6][e >> 10 & 31]; g = q->a[m >> 3 & 7][e >> 5 & 31]; b = q->a[m & 7][e & 31]; }
    else { r = e >> 10 & 63; g = e >> 21 & 63; b = e & 63; if(p->half) r >>= 1, g >>= 1, b >>= 1; if(r > 31) r = 31; if(g > 31) g = 31; if(b > 31) b = 31; }
    return (what == T_ADD && !(r | g | b) ? 0 : 0x8000) | r << 10 | g << 5 | b;
}
static uint32_t hash_words(const uint32_t *p, uint32_t n, uint32_t h) {
    for(; n >= 8; n -= 8, p += 8) { __builtin_prefetch(p + 16); h = (h << 1 | h >> 31) + p[0] + (p[1] << 3 | p[1] >> 29); h = (h << 1 | h >> 31) + p[2] + (p[3] << 3 | p[3] >> 29); h = (h << 1 | h >> 31) + p[4] + (p[5] << 3 | p[5] >> 29); h = (h << 1 | h >> 31) + p[6] + (p[7] << 3 | p[7] >> 29); }
    while(n--) h = (h << 1 | h >> 31) + *p++;
    return h;
}
struct source { uint32_t at, row, skip, bytes; int lr, bpp, packed, w, h; };
static uint32_t hash_of(const struct source *s) {
    uint32_t used = ((s->skip + s->w) * s->bpp + 31) >> 5, off = (s->skip * s->bpp) >> 5; int i;
    if(s->packed) return hash_words(WORD_AT(s->at), s->bytes / 4, 1);
    if(s->lr) { uint32_t h = 1; const uint32_t a = s->bpp == 16 ? s->skip : s->skip * s->bpp >> 4, b = s->bpp == 16 ? s->skip + s->w : ((s->skip + s->w) * s->bpp >> 4) + 1; for(i = 0; i < s->h; i += 2) h = hash_words(WORD_AT(s->at + (i >> 1) * s->row) + a, b - a, h); return h; }
    if(used * 4 + 16 >= s->row && !off) return hash_words(WORD_AT(s->at), s->row / 4 * s->h, 1);
    uint32_t h = 1; for(i = 0; i < s->h; i++) h = hash_words(WORD_AT(s->at + i * s->row) + off, used - off, h);
    return h;
}
static int decode_row(const struct source *s, int i, uint32_t *at) {
    if(s->packed) return row_packed(g_ent, *at, s->bpp, 0, 1024, at);
    const uint32_t a = s->at + (s->lr ? (uint32_t)XY2OFF(0, i, s->row) : s->row * i), bits = s->skip * s->bpp;
    if(s->bpp == 16) { if(s->lr) row_16(g_ent, WORD_AT(a) + s->skip, a >> 1 & 1, 2, s->w); else row_16(g_ent, WORD_AT(a) + (bits >> 5), bits >> 4 & 1, 1, s->w); }
    else if(s->lr) row_lr(g_ent, WORD_AT(a), a >> 1 & 1, bits, s->bpp, s->w);
    else row_bits(g_ent, WORD_AT(a), bits, s->bpp, s->w);
    return s->w;
}
static void ready(const struct source *s) {
    cel_setup(s->packed); cel.quick = s->bpp == 16 && cel.low && (PRE0 & PRE0_LINEAR) && !(cel.lsb_mask && cel.lsb_shift);
    if(s->bpp == 16 && (PRE0 & PRE0_LINEAR) && !(cel.quick && cel.identity)) cel.mixer = mixer();
    if(cel.quick || (s->bpp == 16 && cel.low && (PRE0 & PRE0_LINEAR))) for(int k = 0; k < 4; k++) cel.dark[k] = ent_of((k & 2) << 14 | (k & 1), 0x49);
}
/* The texture, in columns next to each other: the PowerVR wants widths of 16, 32 and so on, and 320 pixels need not be 512. */
#define COLUMNS 4
struct set { struct gpu_tex *t[COLUMNS]; int n, opaque; };
static int column(int left) { int c = 16; while(c < left) c <<= 1; return c > 1024 || (c > 32 && c - left > c / 8) ? c >> 1 : c; }
/* A picture of 16 bits that stays as it is: two pixels at a time. How many are there. */
static int row_direct(const struct source *s, int i, uint16_t *out) {
    const uint32_t a = s->at + (s->lr ? (uint32_t)XY2OFF(0, i, s->row) : s->row * i), keep = (cel.keep & 0x7FFF) * 0x10001, set = (cel.set & 0x7FFF) * 0x10001 | 0x80008000; const uint32_t *w; int n = s->w, none = 0;
    const uint32_t high = cel.two.high;                          /* pixels with bit 15 have another program? */
    #define ONE(C) do { const uint32_t c = C; uint32_t v = c & high & 0x8000 ? 0x80000000 | texel(one_16(c), T_ALL) : c & 0x7FFE ? (c & keep) | set : cel.dark[(c >> 14 & 2) | (c & 1)]; if(v >> 31) none += !(v & 0x8000), *out++ = v; else *out++ = v | 0x8000; } while(0)
    #define TWO(V) do { const uint32_t v = V; if(v & 0x7FFE0000 && v & 0x7FFE && !(v & high)) *(uint32_t *)out = (v & keep) | set, out += 2; else { ONE(v & 0xFFFF); ONE(v >> 16); } } while(0)
    if(s->lr) {
        w = WORD_AT(a) + s->skip;
        if(a >> 1 & 1) { for(; n > 1; n -= 2, w += 2) TWO((w[0] & 0xFFFF) | w[1] << 16); if(n) ONE(*w & 0xFFFF); }
        else { for(; n > 1; n -= 2, w += 2) TWO(w[0] >> 16 | (w[1] & 0xFFFF0000)); if(n) ONE(*w >> 16); }
    } else {
        w = WORD_AT(a) + (s->skip >> 1);
        if(s->skip & 1) { for(; n > 1; n -= 2, w++) TWO((w[0] & 0xFFFF) | (w[1] & 0xFFFF0000)); if(n) ONE(*w & 0xFFFF); }
        else { for(; n > 1; n -= 2) { const uint32_t both = *w++; if(!((uintptr_t)w & 31)) __builtin_prefetch(w + 8); TWO(both >> 16 | both << 16); } if(n) ONE(*w >> 16); }
    }
    #undef ONE
    #undef TWO
    return s->w - none;
}
/* 8 bits a pixel: each value once, and then two pixels at a time. The same is returned. */
static uint16_t g_eight[256]; static int g_eight_full;
static void eight_ready(void) { g_eight_full = 1; for(int i = 0; i < 256; i++) { g_eight[i] = texel(look(i), T_ALL); if(!(g_eight[i] >> 15)) g_eight_full = 0; } }
static int row_eight(const struct source *s, int i, uint16_t *out) {
    const uint32_t *w = WORD_AT(s->at + s->row * i) + (s->skip >> 2); int k = s->skip & 3, n = s->w, seen = 0; uint32_t v; uint16_t *const from = out;
    if(k) { v = *w++; for(; k < 4 && n > 0; k++, n--) *out++ = g_eight[v >> (24 - k * 8) & 255]; }
    if(!((uintptr_t)out & 3)) for(; n > 3; n -= 4, out += 4) { v = *w++; if(!((uintptr_t)w & 31)) __builtin_prefetch(w + 8); const uint32_t a = g_eight[v >> 24] | g_eight[v >> 16 & 255] << 16; v &= 0xFFFF; ((uint32_t *)out)[1] = g_eight[v >> 8] | g_eight[v & 255] << 16; *(uint32_t *)out = a; }
    for(; n > 3; n -= 4, out += 4) { v = *w++; out[0] = g_eight[v >> 24]; out[1] = g_eight[v >> 16 & 255]; out[2] = g_eight[v >> 8 & 255]; out[3] = g_eight[v & 255]; }
    if(n > 0) { v = *w; for(k = 24; n > 0; n--, k -= 8) *out++ = g_eight[v >> k & 255]; }
    if(g_eight_full) return s->w;
    for(n = 0; n < s->w; n++) seen += from[n] >> 15;
    return seen;
}
static int texture(struct source *s, uint32_t x0, uint32_t x1, int what, struct set *o) {       /* 0: no */
    static uint16_t row[1100] __attribute__((aligned(32))); uint32_t k[6], h = 0, at; struct gpu_tex *t; int i, j, c, opaque = 0; const uint32_t pixc = PIXC;
    k[0] = s->at; k[1] = PRE0; k[2] = s->packed ? 0 : PRE1; k[3] = x1 << 16 | x0; k[4] = (CCBFLAGS & (0xFFF | CCB_PACKED)) | what << 24 | (uint32_t)gpu_low << 27 | (CECONTROL & 0xFF) << 12; k[5] = 0;
    if(!(s->bpp == 16 && PRE0 & PRE0_LINEAR) && !(s->bpp == 8 && PRE0 & PRE0_LINEAR)) { if(!g_plut_hashed) g_plut_hash = hash_words((const uint32_t *)MADAM.PLUT, 16, 7), g_plut_hashed = 1; k[5] = g_plut_hash; }
    memset(o, 0, sizeof *o); t = gpu_tex_find(k);
    if(t) {
        s->bytes = t->bytes; s->w = t->all; h = t->checked == g_lists ? t->hash : t->restless > 3 && (++t->restless & 15) > 1 ? t->hash + 1 : hash_of(s);          /* a film: another picture each time, no need to look */
        if(h == t->hash && !gpu_low_stale(t->lows, t->turn)) {
            if(t->checked != g_lists) t->restless = 0;
            t->checked = g_lists; o->t[0] = t; o->n = t->parts; o->opaque = t->opaque;
            for(i = 1; i < o->n; i++) { k[4] = (k[4] & ~0xF00000u) | i << 20; if(!(o->t[i] = gpu_tex_find(k)) || o->t[i]->hash != h) break; o->opaque += o->t[i]->opaque; }
            if(i == o->n) return 1;
            k[4] &= ~0xF00000u;
        }
    }
    PIXC = x1 << 16 | x0; ready(s);
    if(s->packed) { at = s->at; s->w = 0; for(i = 0; i < s->h; i++) { const int n = decode_row(s, i, &at); if(n > s->w) s->w = n; } s->bytes = at - s->at; }
    o->n = 0; if(!s->w || s->w > 1024 || s->h > 1024 || (s->packed && s->bytes > 0x100000)) goto no;
    if(!(t && t->restless > 3 && (t->restless & 15) > 1)) h = hash_of(s);
    const uint32_t restless = t ? t->restless + (t->restless < 4) : 0; int from[COLUMNS + 1] = { 0 };
    while(from[o->n] < s->w) {
        const int left = s->w - from[o->n], wide = o->n == COLUMNS - 1 ? left : column(left), w = wide < left ? wide : left; k[4] = (k[4] & ~0xF00000u) | o->n << 20;
        if(!(o->t[o->n] = gpu_tex_make(k, w, s->h, what == T_TIMES || what == T_HALVED ? TIMES : what == T_TWICE ? TWICE : OVER))) goto no;
        o->t[o->n]->hash = 0; o->t[o->n]->opaque = 0; from[o->n + 1] = from[o->n] + w; o->n++;
    }
    for(c = 0; c < o->n; c++) for(i = 0; i < c; i++) if(o->t[c] == o->t[i]) goto no;            /* no room for all of them */
    at = s->at; gpu_row_start();
    const int direct = what == T_ALL && !gpu_low && s->bpp == 16 && !s->packed && PRE0 & PRE0_LINEAR && cel.quick;
    const int eight = what == T_ALL && s->bpp == 8 && !s->packed && !s->lr && s->w * s->h > 2000 && !gpu_low; if(eight) eight_ready(); gpu_low_used = 0;
    for(i = 0; i < s->h; i++) {
        if(direct || eight) {
            static uint16_t all[1100] __attribute__((aligned(32))); opaque = eight ? row_eight(s, i, all) : row_direct(s, i, all); if(!i) o->t[0]->opaque = 0; o->t[0]->opaque += opaque;
            for(c = 0; c < o->n; c++) {
                const int w = o->t[c]->w, wide = gpu_tex_wide(o->t[c]); const uint16_t *e = all + from[c];
                if(w < wide || (uintptr_t)e & 31) { memcpy(row, e, w * 2); for(j = w; j < wide; j++) row[j] = j == w ? row[w - 1] : 0; e = row; }
                gpu_row(o->t[c], i, e); if(c) o->t[c]->opaque = 1;
                if(i == s->h - 1 && o->t[c]->iv * s->h < 1) gpu_row(o->t[c], s->h, e);
            }
            continue;
        }
        const int n = decode_row(s, i, &at); const uint16_t none = what == T_TIMES || what == T_HALVED ? 0x7FFF : 0;
        for(c = 0; c < o->n; c++) {
            const int w = o->t[c]->w, wide = gpu_tex_wide(o->t[c]); const uint32_t *e = g_ent + from[c]; int m = n - from[c]; opaque = 0; if(m > w) m = w;
            for(j = 0; j < m; j++) { const uint32_t v = e[j]; const uint16_t p = v < ENT_MIX && what == T_ALL && !gpu_low ? (uint16_t)((v & 0x7FFF) | 0x8000) : texel(v, what); row[j] = p; opaque += p >> 15; }
            for(; j < wide; j++) row[j] = j == m && m == w ? row[m - 1] : none;
            gpu_row(o->t[c], i, row); o->t[c]->opaque += opaque;
            if(i == s->h - 1 && o->t[c]->iv * s->h < 1) gpu_row(o->t[c], s->h, row);               /* the filter of the PowerVR may look one row too far */
        }
    }
    gpu_row_done();
    for(c = 0; c < o->n; c++) { t = o->t[c]; t->hash = h; t->lows = gpu_low_used; t->turn = gpu_low_turn; t->restless = restless; t->bytes = s->bytes; t->checked = g_lists; t->all = s->w; t->parts = o->n; o->opaque += t->opaque; if(!t->opaque) gpu_tex_empty(t); }
    PIXC = pixc; return 1;
no: PIXC = pixc; return 0;
}
/* ---- where it goes */
static struct { int x0, y0, x1, y1, cut; } g_area;              /* of the picture; cut: the edges of the PowerVR are not the same */
static float cut_area;                                           /* how many pixels were covered, about */
static int edge(const struct gpu_v *in, int n, struct gpu_v *out, int y, float at, float sign) {
    int i, m = 0; for(i = 0; i < n; i++) {
        const struct gpu_v *a = in + i, *b = in + (i + 1) % n; const float d = ((y ? a->y : a->x) - at) * sign, e = ((y ? b->y : b->x) - at) * sign;
        if(d >= 0) out[m++] = *a;
        if((d >= 0) != (e >= 0)) { const float t = d / (d - e); out[m++] = (struct gpu_v){ a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t, a->u + (b->u - a->u) * t, a->v + (b->v - a->v) * t }; }
    }
    return m;
}
static void give(struct gpu_tex *const *t, const uint32_t *argb, int passes, const struct gpu_v *v, int n, int flat) { for(int i = 0; i < passes; i++) if(flat) gpu_flat(v, n, argb[i], flat >> i * 4 & 7); else if(t[i]) gpu_strip(t[i], v, n, argb[i]); }
/* four corners: A (0, 0), B (1, 0), D (0, 1), C (1, 1) */
static void four(struct gpu_tex *const *t, const uint32_t *argb, int passes, const struct gpu_v *A, const struct gpu_v *B, const struct gpu_v *C, const struct gpu_v *D, int flat) {
    const float l = A->x < B->x ? A->x : B->x, l2 = C->x < D->x ? C->x : D->x, r = A->x > B->x ? A->x : B->x, r2 = C->x > D->x ? C->x : D->x, o = A->y < B->y ? A->y : B->y, o2 = C->y < D->y ? C->y : D->y, u = A->y > B->y ? A->y : B->y, u2 = C->y > D->y ? C->y : D->y;
    float x0 = l < l2 ? l : l2, x1 = r > r2 ? r : r2, y0 = o < o2 ? o : o2, y1 = u > u2 ? u : u2, area = (C->x - A->x) * (D->y - B->y) - (C->y - A->y) * (D->x - B->x); area = (area < 0 ? -area : area) * .5f;
    if(x1 <= g_area.x0 || y1 <= g_area.y0 || x0 >= g_area.x1 || y0 >= g_area.y1) return;
    const float whole = (x1 - x0) * (y1 - y0); int cut = 0;
    if(x0 < g_area.x0) x0 = g_area.x0, cut = 1; if(y0 < g_area.y0) y0 = g_area.y0, cut = 1; if(x1 > g_area.x1) x1 = g_area.x1, cut = 1; if(y1 > g_area.y1) y1 = g_area.y1, cut = 1;
    cut_area += cut && whole > 0 ? area * (x1 - x0) * (y1 - y0) / whole : area;
    if(cut && g_area.cut) {
        struct gpu_v p[12] = { *A, *B, *C, *D }, q[12]; int n = 4, i, a, b;
        n = edge(p, n, q, 0, g_area.x0, 1); n = edge(q, n, p, 0, g_area.x1, -1); n = edge(p, n, q, 1, g_area.y0, 1); n = edge(q, n, p, 1, g_area.y1, -1);
        if(n < 3) return;
        for(i = 0, a = 1, b = n - 1, q[i++] = p[0]; a <= b;) { q[i++] = p[a++]; if(a <= b) q[i++] = p[b--]; }
        give(t, argb, passes, q, n, flat); return;
    }
    const struct gpu_v v[4] = { *D, *A, *C, *B }; give(t, argb, passes, v, 4, flat);
}
#define CANNOT(W) do { gpu_why[WHY_##W]++; gpu_what = PIXC; goto cannot; } while(0)
/* Each pixel chooses one of two programs. Which are in use: 1 the first, 2 the second, 3 both, or not known. */
static int halves(const struct source *s) {
    int i, used = 0;
    if(s->bpp == 16 && PRE0 & PRE0_LINEAR && !s->packed) {
        uint32_t some = 0, all = ~0u; const int a = s->lr ? s->skip : s->skip >> 1, b = s->lr ? s->skip + s->w : (s->skip + s->w + 1) >> 1, rows = s->lr ? s->h >> 1 : s->h;
        for(i = 0; i < rows; i++) {
            const uint32_t *p = WORD_AT(s->at + i * s->row) + a, *e = p + (b - a);
            while(p < e) { __builtin_prefetch(p + 16); some |= p[0]; all &= p[0]; if(p + 3 < e) { some |= p[1] | p[2] | p[3]; all &= p[1] & p[2] & p[3]; p += 3; } p++; }
            if(some & 0x80008000 && ~all & 0x80008000) return 3;
        }
        return some & 0x80008000 ? 2 : 1;
    }
    if(s->bpp == 16 || s->bpp == 6 || (s->bpp == 8 && PRE0 & PRE0_LINEAR)) return 3;
    const int from = s->bpp == 8 ? 0 : pdec.plutaCCBbits >> 1, n = s->bpp == 8 ? 32 : 1 << s->bpp;
    for(i = 0; i < n; i++) { const uint32_t c = MADAM.PLUT[(from + i) & 31]; if(c & 0x7FFF || CCBFLAGS & CCB_BGND) used |= c & 0x8000 ? 2 : 1; }
    return used ? used : 1;
}
static int cel_gpu(const struct source *from) {
    struct source s = *from; struct way w[2]; int dx, dy, one, passes, i, j, n, m, flat = 0; struct set set[3]; struct gpu_tex *t[3] = { NULL, NULL, NULL }; uint32_t argb[3]; int columns = 1, covers = 0; const int any = TEXEL_DRAW_FUNC == TEXEL_DRAW_FUNC_ARBITRARY; const uint32_t to = REGCTL3 & ~3u;
    if(!gpu_mode) return 0;
    const uint32_t size = s.packed ? 4 : s.lr ? s.row * s.h / 2 : s.row * s.h;
    if(!(one = gpu_begin(to, MADAM.wmod >> 2, MADAM.clipx, MADAM.clipy, &dx, &dy))) { gpu_reads(s.at, size); gpu_cannot(to); if((REGCTL2 & ~3u) != to) gpu_reads(REGCTL2 & ~3u, 4); g_lists++; return 0; }
    if(pproj.pmodeORmask >> 15 & 1) { if(!way_of(PIXC >> 16, w + 1)) CANNOT(WAY); w[0] = w[1]; } else { if(!way_of(PIXC & 0xFFFF, w)) CANNOT(WAY); if(!(pproj.pmodeANDmask >> 15 & 1)) w[1] = w[0]; else if(PIXC >> 16 == (PIXC & 0xFFFF)) w[1] = w[0]; else { const int used = halves(&s); if(used == 1) w[1] = w[0]; else if(!way_of(PIXC >> 16, w + 1)) CANNOT(WAY); else if(used == 2) w[0] = w[1]; } }
    if((w[0].k > 0 || w[1].k > 0) && ((REGCTL2 & ~3u) != to || MADAM.rmod != MADAM.wmod)) CANNOT(FRAME);
    if((CCBFLAGS & CCB_MARIA) && (abs(HDX1616) > 0x18000 || abs(VDY1616) > 0x18000 || abs(HDY1616) > 0x18000 || abs(VDX1616) > 0x18000)) CANNOT(MARIA);
    const int parts = w[0].many || w[1].many || w[0].k != w[1].k; uint8_t what[3] = { T_ALL };
    if(w[0].s != w[1].s || w[0].o != w[1].o || parts) w[0].o = w[1].o = 0, w[0].x = w[0].full, w[1].x = w[1].full, w[0].s = w[1].s = 1;
    if(parts) {
        int twice = 0; for(i = 0; i < 2; i++) { const struct prog *p = program(w[i].x); g_part[i] = p->kind == P_SLOW ? parts_of(w[i].x) : NULL; twice |= g_part[i] ? g_part[i]->twice : w[i].k > 1; }
        passes = 0; what[passes++] = twice ? T_HALVED : T_TIMES; if(twice) what[passes++] = T_TWICE;
        what[passes++] = T_ADD;
    } else passes = 1;
    struct gpu_tex *const seen = s.lr && s.bpp == 16 && PRE0 & PRE0_LINEAR && !parts && w[0].x == 0x1F00 && w[1].x == 0x1F00 ? gpu_tex_picture(s.at + s.skip * 4, s.row >> 2, s.w, s.h) : NULL;
    if(!seen && gpu_reads(s.at, size) && !gpu_begin(to, MADAM.wmod >> 2, MADAM.clipx, MADAM.clipy, &dx, &dy)) return 0;
    if(seen) t[0] = seen, argb[0] = tint(w), covers = s.w * s.h;                     /* another picture, or this one as it is now */
    else if(!s.packed && s.w == 1 && s.h == 1) {                      /* one colour */
        uint32_t at = s.at, e; const uint32_t pixc = PIXC; PIXC = w[1].x << 16 | w[0].x; ready(&s); decode_row(&s, 0, &at); e = g_ent[0]; PIXC = pixc; if((int32_t)e < 0) return 1;
        const int f = (int)(w[0].s * 256), o = (int)(w[0].o * 8); int got = 0; flat = 8 << 16;
#define LEVEL(C) ({ int n = ((C) * f >> 5) + o + 1; (uint32_t)(n > 255 ? 255 : n); })
        for(i = 0; i < passes; i++) {
            const uint16_t c = texel(e, what[i]); const int r = c >> 10 & 31, g = c >> 5 & 31, b = c & 31; if(!(c & 0x8000)) continue;
            argb[got] = what[i] == T_ALL || what[i] == T_ADD ? (what[i] == T_ALL ? tint(w) & 0xFF000000 : 0) | LEVEL(r) << 16 | LEVEL(g) << 8 | LEVEL(b) : 0xFF000000 | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
            flat |= (what[i] == T_TWICE ? TWICE : what[i] == T_ALL || what[i] == T_ADD ? OVER : TIMES) << got * 4; got++;
        }
        passes = got;
    } else {
        for(i = 0; i < passes; i++) {
            if(!texture(&s, w[0].x, w[1].x, what[i], set + i)) { if(s.packed && !s.w) return 1; CANNOT(TEXTURE); }
            argb[i] = what[i] == T_ALL ? tint(w) : what[i] == T_ADD ? gpu_white & 0xFFFFFF : 0xFFFFFFFF; if(set[i].opaque > covers) covers = set[i].opaque;
            for(j = 0; j < i; j++) if(set[j].t[0] == set[i].t[0] || !set[j].t[0]->mem) CANNOT(TEXTURE);
        }
        columns = set[0].n;
        if(!covers) { if(any) g_CEL_TEXELS_WALKED += s.w * s.h; return 1; }
    }
    g_area.x0 = dx; g_area.y0 = dy; g_area.x1 = dx + MADAM.clipx + 1; g_area.y1 = dy + MADAM.clipy + 1;
    { const int wide = MADAM.wmod >> 2, high = gpu_height(); g_area.cut = dx || dy || g_area.x1 < wide || g_area.y1 < high; if(g_area.x1 > wide) g_area.x1 = wide; if(g_area.y1 > high) g_area.y1 = high; }
    cut_area = 0; gpu_add = flat ? 0 : (uint32_t)(w[0].o * 8 * gpu_even / 255) * 0x10101;
    const float f = 1 / 65536.0f, W = s.w, H = s.h; float X = XPOS1616 * f + dx, Y = YPOS1616 * f + dy, hx = HDX1616 * f, hy = HDY1616 * f, vx = VDX1616 * f, vy = VDY1616 * f;
    if(!any) {                                                   /* upright: each texel from one whole number to the next */
        const float ax = hx ? hx : vx, ay = hy ? hy : vy;
        if(TEXEL_DRAW_FUNC == TEXEL_DRAW_FUNC_LINE) { X = (XPOS1616 >> 16) + dx + (ax < 0); Y = (YPOS1616 >> 16) + dy + (ay < 0); }
        else { X += ax < 0 ? .55f : -.45f; Y += ay < 0 ? .55f : -.45f; }
    } else {
        Y -= .45f;
        { const float q = vx * H < 0 ? -vx * H : vx * H, r = hx * W < 0 ? -hx * W : hx * W; if(!flat && (q < 2 || r < 2) && vy * H > 2) { /* so narrow that it might fall between two pixels */ if(r < 1) X -= .5f, hx += (hx < 0 ? -1 : 1) / W; } }
        g_CEL_TEXELS_WALKED += s.w * s.h;
    }
    const float ddx = any ? HDDX1616 * f : 0, ddy = any ? HDDY1616 * f : 0; const int both = CCB_ACW | CCB_ACCW, side = any ? CCBFLAGS & both : both; int left = 0; static struct gpu_v g[17 * 17];
    for(int c = 0; c < columns; c++) {
        int wide = s.w; if(!flat && !seen) for(i = 0; i < passes; i++) { t[i] = set[i].t[c]; wide = t[i]->w; if(!t[i]->opaque) t[i] = NULL; }
        const float tx = ddx * wide * H, ty = ddy * wide * H, twist = (tx < 0 ? -tx : tx) + (ty < 0 ? -ty : ty);
        n = 1; while(n * n * 2.5f < twist && n < 16) n++; m = n;
        for(j = 0; j <= m; j++) for(i = 0; i <= n; i++) {
            const float u = (float)wide * i / n, a = left + u, b = H * j / m; g[j * (n + 1) + i] = (struct gpu_v){ X + a * (hx + b * ddx) + b * vx, Y + a * (hy + b * ddy) + b * vy, u, b };
        }
        for(j = 0; j < m; j++) for(i = 0; i < n; i++) {
            const struct gpu_v *A = g + j * (n + 1) + i, *B = A + 1, *D = A + n + 1, *C = D + 1;
            if(side != both && !(side & ((C->x - A->x) * (D->y - B->y) - (C->y - A->y) * (D->x - B->x) > 0 ? CCB_ACW : CCB_ACCW))) continue;
            four(t, argb, passes, A, B, C, D, flat);
        }
        left += wide;
    }
    gpu_add = 0; if(!flat) cut_area *= (float)covers / (float)(s.w * s.h);
    g_CEL_PIXELS_DRAWN += (uint32_t)cut_area; gpu_stats.pixels += (uint32_t)cut_area;
    return 1;
cannot:
    gpu_cannot(to); if((REGCTL2 & ~3u) != to) gpu_reads(REGCTL2 & ~3u, 4); return 0;
}
