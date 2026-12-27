/* Games that draw their 3D pictures in software: known programs whose routine for a textured quad is
 * handed to the PowerVR2 (kernel/qflat.c). The program's code file is recognised by its own bytes; a
 * jump at the start of the routine leads here. Quads are gathered while the program goes through its
 * list, drawn when it is done with it, and put into its own picture, where it goes on drawing the
 * instruments. Whatever does not fit goes to the program's own routine, which is still there.
 *
 * Daytona USA (1996), DAYTONAD.EXE and its like:
 *   458490 opaque, 458C60 with holes (texel 0x0020): (picture, pitch, corners[4] = y << 16 | x, texture)
 *   texture: turn 0..3, -, height << 16 | width, address of RGB565 texels in rows of width
 *   44FEF0 goes through the sorted list and calls 44F4B0 for each, 44F3F0 for the shadows; done at 44FFA0
 *
 * Sega Rally Championship (1996), RALLY.EXE:
 *   487200 opaque, 4CCCB0 with holes (texel 0xFFFF), 452B60 every other pixel: the same arguments;
 *   459290, 459440 and 459750 go through a list of commands as the Saturn's VDP1 has them */
#include "qrxwin.h"
#include <stdlib.h>
#include <string.h>
#include <qrx/qrx.h>

uint32_t qw_thunk_dyn(qwin *w, const qhle *e, const char *name);
void qw_api_jump(void);
int x86_peek(x86cpu *c, uint32_t a, void *to, uint32_t n);
uint32_t x86_asleep(x86cpu *c, uint32_t a, uint32_t n);
#define C (&w->cpu)
#define NQ 2048
#define NT 256
#define CLIP_W 0x4E61B4u
#define CLIP_H 0x4E61B8u
#define SCRATCH 0xBEE8F0u                       /* where the program puts together some textures */
typedef uint32_t __attribute__((may_alias)) pair;
typedef struct { uint32_t a, wh, sum, zip; int keyed, used, seen; short next; } Tex;
static struct { QFlatQuad q[NQ]; Tex t[NT]; short head[128]; uint8_t px[128 * 128 * 2]; } *g;
static int nq, batch = 1, frame = 1, off, gw, gh, gpitch;
static uint32_t gpic, scratch = SCRATCH, hole = 0x20;
static const char *title = "Daytona USA";
static uint32_t st_q, st_up, st_own, st_ms, st_run, st_scr;

static uint32_t sum_of(const uint8_t *p, uint32_t n)
{
    const uint32_t *d = (const uint32_t *)(const void *)p;
    uint32_t h = 0x9E3779B9u;
    for (n /= 4; n; n--) h = (h << 5 | h >> 27) + (h ^ *d++);
    return h;
}
/* has a texture changed? Some of its texels tell. One that is packed as a whole stays so; one that is packed in part
 * is in use, and unpacking the same page for every picture costs more than having it */
static uint32_t sum_some(qwin *w, uint32_t a, uint32_t n, int asleep)
{
    uint32_t h = n, i, step = (n / 12u + 4u) & ~3u;
    for (i = 0; i + 4u <= n; i += step) { uint32_t v = 0; if (asleep) x86_peek(C, a + i, &v, 4); else v = x86_rd32(C, a + i); h = (h << 5 | h >> 27) + (h ^ v); }
    return h;
}
static void flush(qwin *w)
{
    int y, y0, y1, n = nq;
    uint32_t t0;
    if (!n) return;
    nq = 0; batch++;
    t0 = qrx_ms();
    if (!qflat_run(g->q, n, &y0, &y1)) {
        qw_log(w, "the PowerVR2 did not draw the picture: the program draws again");
        off = 1; qflat_close();
        return;
    }
    for (y = y0; y < y1; y++) {
        const uint16_t *s = qflat_row(y);
        int x = 0, b;
        while (s) {
            if (!(x & 1)) while (x < gw && *(const pair *)(const void *)(s + x) == ((uint32_t)QFLAT_KEY << 16 | QFLAT_KEY)) x += 2;
            while (x < gw && s[x] == QFLAT_KEY) x++;
            if (x >= gw) break;
            b = x;
            if (x & 1 && s[x] != QFLAT_KEY) x++;
            if (!(x & 1)) for (; x < gw; x += 2) {      /* two at a time, a line of the cache ahead */
                uint32_t v = *(const pair *)(const void *)(s + x);
                if (!(x & 15)) __builtin_prefetch(s + x + 16);
                if ((v & 0xFFFFu) == QFLAT_KEY || v >> 16 == QFLAT_KEY) break;
            }
            while (x < gw && s[x] != QFLAT_KEY) x++;
            x86_write_mem(C, gpic + (uint32_t)(y * gpitch + b * 2), s + b, (uint32_t)(x - b) * 2u);
        }
    }
    st_ms += qrx_ms() - t0; st_run++; st_q += (uint32_t)n;
}
static int texture(qwin *w, uint32_t a, uint32_t wh, int keyed)
{
    uint32_t tw = wh & 0xFFFFu, th = wh >> 16, n = tw * th * 2u, sum = 0, k;
    int i, tries;
    Tex *t;
    if (!tw || !th || tw > 128 || th > 128) return -1;
    if (a == scratch) {                         /* its texels are its name */
        if (!x86_read_mem(C, a, g->px, n)) return -1;
        a = sum_of(g->px, n) | 1u;
        st_scr++;
    }
    k = (a >> 4 ^ a >> 11) & 127u;
    for (i = g->head[k]; i >= 0; i = t->next) {
        t = &g->t[i];
        if (t->a == a && t->wh == wh && t->keyed == keyed) {
            if (!(a & 1u) && t->seen != frame) {
                uint32_t z = x86_asleep(C, a, n);
                t->seen = frame; sum = z && z == t->zip ? t->sum : sum_some(w, a, n, z != 0);
                t->zip = z;
                if (sum != t->sum) {
                    if (t->used == batch) flush(w);
                    t->sum = sum;
                    if (!x86_peek(C, a, g->px, n) || !qflat_texture(i, g->px, (int)tw * 2, (int)tw, (int)th, keyed, hole)) { t->wh = 0; return -1; }
                    st_up++;
                }
            }
            t->used = batch;
            return i;
        }
    }
    if (!(a & 1u)) { if (!x86_peek(C, a, g->px, n)) return -1; sum = sum_some(w, a, n, x86_asleep(C, a, n) != 0); }
    for (tries = 0; tries < NT; tries++) {      /* the slot longest out of use; its memory too when there is no other */
        int best = 0, j;
        short *p;
        for (j = 1; j < NT; j++) if (g->t[j].used < g->t[best].used) best = j;
        t = &g->t[best];
        if (t->used == batch) { if (!nq) return -1; flush(w); if (off) return -1; }
        if (t->a || t->wh) {
            for (p = &g->head[(t->a >> 4 ^ t->a >> 11) & 127u]; *p >= 0 && *p != best; ) p = &g->t[*p].next;
            if (*p == best) *p = (short)t->next;
        }
        t->a = t->wh = 0;
        if (qflat_texture(best, g->px, (int)tw * 2, (int)tw, (int)th, keyed, hole)) {
            st_up++;
            t->a = a; t->wh = wh; t->keyed = keyed; t->sum = sum; t->used = batch; t->seen = frame; t->zip = a & 1u ? 0 : x86_asleep(C, a, n);
            t->next = g->head[k]; g->head[k] = (short)best;
            return best;
        }
        qflat_drop(best);
        t->used = -1;                           /* empty: next time, but not before the others gave their memory */
        for (j = 0; j < NT; j++) if (g->t[j].wh && g->t[j].used != batch) break;
        if (j == NT) { if (!nq) return -1; flush(w); if (off) return -1; continue; }
        for (best = j; j < NT; j++) if (g->t[j].wh && g->t[j].used < g->t[best].used) best = j;
        g->t[best].used = -2;
    }
    return -1;
}
/* A quad for the next run, with the program's arguments. keyed 2: every other pixel. 0: it does not fit, the program may draw. */
static int gather(qwin *w, uint32_t *a, int keyed, int cw, int ch)
{
    static const uint8_t turn[4][4] = { { 3, 2, 1, 0 }, { 2, 3, 0, 1 }, { 0, 1, 2, 3 }, { 1, 0, 3, 2 } };
    uint32_t kind, d[4], c[4];
    int i, t;
    QFlatQuad *q;
    if (nq && (a[0] != gpic || (int)a[1] != gpitch || cw != gw || ch != gh)) flush(w);
    if (!g) { off = 1; return 0; }
    if (cw != gw || ch != gh) {
        if (gw) qflat_close();
        memset(g->t, 0, sizeof g->t);
        for (i = 0; i < 128; i++) g->head[i] = -1;
        gw = gh = 0;
        if (!qflat_open((cw + 31) & ~31, ch)) { qw_log(w, "no texture memory for a picture of %d x %d: the program draws", cw, ch); off = 1; return 0; }
        gw = cw; gh = ch;
        qw_log(w, "%s: the PowerVR2 draws the quads, %d x %d", title, cw, ch);
    }
    if (!x86_read_mem(C, a[3], d, 16) || !x86_read_mem(C, a[2], c, 16)) return 0;
    kind = d[0] & 0xFFu;
    if (keyed == 2) {
        if (x86_rd32(C, d[3]) & 0xFFFFu) { flush(w); return 0; }        /* only black ones */
        t = -1;
    } else {
        t = texture(w, d[3], d[2], keyed);
        if (t < 0) { flush(w); return 0; }
    }
    if (nq == NQ) { flush(w); if (off) return 0; }
    gpic = a[0]; gpitch = (int)a[1];
    q = &g->q[nq++];
    q->tex = t;
    for (i = 0; i < 4; i++) {
        uint32_t v = c[turn[kind > 3u ? 3 : kind][i]];
        q->x[i] = (short)v; q->y[i] = (short)(v >> 16);
    }
    return 1;
}
static uint32_t quad(qwin *w, uint32_t *a, int keyed)
{
    uint32_t sp = C->r[X86_ESP], from = x86_rd32(C, sp + 128u);
    if (!off && (from == 0x44FF36u || from == 0x44FF91u) && gather(w, a, keyed, (int)x86_rd32(C, CLIP_W), (int)x86_rd32(C, CLIP_H)))
        return C->r[X86_EAX];                   /* the routine keeps all registers */
    /* its first instructions, which the jump replaced: push ebp; mov ebp, esp; push eax; push ebx */
    st_own++;
    x86_wr32(C, sp - 4u, C->r[X86_EBP]);
    C->r[X86_EBP] = sp - 4u;
    x86_wr32(C, sp - 8u, C->r[X86_EAX]);
    x86_wr32(C, sp - 12u, C->r[X86_EBX]);
    C->r[X86_ESP] = sp - 12u;
    C->eip = keyed ? 0x458C65u : 0x458495u;
    qw_api_jump();
    return 0;
}
static uint32_t g_opaque(qwin *w, uint32_t *a) { return quad(w, a, 0); }
static uint32_t g_keyed(qwin *w, uint32_t *a) { return quad(w, a, 1); }
static float rdf(qwin *w, uint32_t a) { union { uint32_t u; float f; } v; v.u = x86_rd32(C, a); return v.f; }
/* the shadows of the cars: corners as floats from the middle of a picture of 352 x 208, black in every other pixel */
static uint32_t g_shadow(qwin *w, uint32_t *a)
{
    int i;
    QFlatQuad *q;
    if (off || !gw || nq == NQ || gpic != x86_rd32(C, 0x4841B8u) + x86_rd32(C, 0xC69788u)) {
        flush(w);
        C->eip = 0x44F3F0u; qw_api_jump();
        return 0;
    }
    q = &g->q[nq++];
    q->tex = -1;
    for (i = 0; i < 4; i++) {
        float x = (float)(int)(rdf(w, a[0] + 8u + (uint32_t)i * 8u) + 176.0f) * gw / 352.0f, y = (float)(int)(rdf(w, a[0] + 12u + (uint32_t)i * 8u) + 127.0f) * gh / 208.0f;
        q->x[i] = (short)(x < 0 ? 0 : x > gw - 1 ? gw - 1 : x);
        q->y[i] = (short)(y < 0 ? 0 : y > gh - 1 ? gh - 1 : y);
    }
    return 0;
}
static uint32_t g_lines(qwin *w, uint32_t *a) { (void)a; flush(w); C->eip = 0x450270u; qw_api_jump(); return 0; }
/* The background, a stretched picture with holes, before the quads: 4283D0(ecx = rectangle, edx = width of the
 * source; -, texels, step in x and y, first x and y, all 16.16). Rows that come from one row are made once. */
static uint32_t g_sky(qwin *w, uint32_t *a)
{
    static uint16_t src[1024], row[640] __attribute__((aligned(32)));
    static short from[640], to[640];            /* the runs without holes */
    int x0 = (int)x86_rd32(C, C->r[X86_ECX]), y0 = (int)x86_rd32(C, C->r[X86_ECX] + 4u), n = (int)x86_rd32(C, C->r[X86_ECX] + 8u) - x0,
        h = (int)x86_rd32(C, C->r[X86_ECX] + 12u) - y0, dx = (int)a[2], u = (int)a[4], v = (int)a[5], sw = (int)C->r[X86_EDX], i, y, runs = 0, last = -1, lo, hi;
    uint32_t bit, inv;
    uint32_t pitch = x86_rd32(C, 0x4E61C4u) & 0xFFFEu, pic = x86_rd32(C, 0x4841B8u) + x86_rd32(C, 0xC69788u);
    if (n <= 0 || h <= 0) return C->r[X86_EAX];
    lo = u >> 16; hi = (int)(u + (int64_t)dx * (n - 1)) >> 16;
    if (lo > hi) { i = lo; lo = hi; hi = i; }
    if (n > 640 || hi - lo >= 1024) { C->eip = 0x4283D0u; qw_api_jump(); return 0; }
    bit = x86_rd32(C, 0x4841BCu) ? 0x8000 : 0x20;       /* a hole; on a display of 5-5-5 the top bit says that there is none */
    inv = bit == 0x8000 ? bit : 0;
    for (y = 0; y < h; y++, v += (int)a[3]) {
        uint32_t d = pic + (uint32_t)(y0 + y) * pitch + (uint32_t)x0 * 2u;
        if (v >> 16 != last || !y) {
            int t = u;
            last = v >> 16;
            x86_read_mem(C, a[1] + (uint32_t)(last * sw + lo) * 2u, src, (uint32_t)(hi - lo + 1) * 2u);
            for (i = 0, t -= lo << 16; i < n; i++, t += dx) row[i] = src[t >> 16];
            for (i = runs = 0; i < n; runs++) {
                while (i < n && ((row[i] ^ inv) & bit)) i++;
                if (i >= n) break;
                from[runs] = (short)i;
                if (i & 1) i++;                 /* two at a time */
                while (i + 1 < n && !((*(const pair *)(const void *)(row + i) ^ (inv << 16 | inv)) & (bit << 16 | bit))) i += 2;
                while (i < n && !((row[i] ^ inv) & bit)) i++;
                to[runs] = (short)(i < n ? i : n);
            }
        }
        for (i = 0; i < runs; i++) x86_write_mem(C, d + (uint32_t)from[i] * 2u, row + from[i], (uint32_t)(to[i] - from[i]) * 2u);
    }
    return C->r[X86_EAX];
}
static void tell(qwin *w)
{
    if (!(frame & 31)) {
        static int say = -1;
        if (say < 0) say = getenv("QRX_FPS") != NULL;
        if (say) qw_log(w, "PowerVR2: in 32 pictures %u quads in %u runs, %u ms; %u textures loaded, %u looked at, %u quads by the program", st_q, st_run, st_ms, st_up, st_scr, st_own);
        st_q = st_run = st_ms = st_up = st_scr = st_own = 0;
    }
}
static uint32_t g_done(qwin *w, uint32_t *a)    /* in place of mov eax, [11C8D28] */
{
    (void)a;
    flush(w);
    frame++;
    tell(w);
    return x86_rd32(C, 0x11C8D28u);
}

/* Sega Rally. The three routines begin with push ebp; mov ebp, esp; sub esp, n. */
static int inlist;
static uint32_t back;
static uint32_t rally(qwin *w, uint32_t *a, int keyed)
{
    static const uint32_t to[3] = { 0x487209u, 0x4CCCB9u, 0x452B69u };
    uint32_t sp = C->r[X86_ESP];
    if (inlist && !off && gather(w, a, keyed, (int)x86_rd32(C, 0x5954D8u), (int)x86_rd32(C, 0x5954DCu))) return 0;
    if (inlist) flush(w);
    st_own++;
    x86_wr32(C, sp - 4u, C->r[X86_EBP]);
    C->r[X86_EBP] = sp - 4u;
    C->r[X86_ESP] = sp - 4u - (keyed == 2 ? 0xE4u : 0xE0u);
    C->eip = to[keyed];
    qw_api_jump();
    return 0;
}
static uint32_t r_opaque(qwin *w, uint32_t *a) { return rally(w, a, 0); }
static uint32_t r_keyed(qwin *w, uint32_t *a) { return rally(w, a, 1); }
static uint32_t r_mesh(qwin *w, uint32_t *a) { return rally(w, a, 2); }
static uint32_t r_done(qwin *w, uint32_t *a)    /* where the list's routine returns to */
{
    (void)a;
    inlist = 0;
    flush(w);
    frame++;
    tell(w);
    C->eip = back;
    qw_api_jump();
    return 0;
}
static const qhle done_e = { "gpugame", "ListDone", -1, r_done };
static void begin(qwin *w)
{
    uint32_t sp = C->r[X86_ESP];
    back = x86_rd32(C, sp);
    x86_wr32(C, sp, qw_thunk_dyn(w, &done_e, done_e.name));
    inlist = 1;
}
static uint32_t r_list(qwin *w, uint32_t *a)    /* 459290: push esi; mov eax, [A43998] */
{
    (void)a;
    begin(w);
    C->r[X86_ESP] -= 4u;
    x86_wr32(C, C->r[X86_ESP], C->r[X86_ESI]);
    C->r[X86_EAX] = x86_rd32(C, 0xA43998u);
    C->eip = 0x459296u; qw_api_jump();
    return 0;
}
static uint32_t half(qwin *w, uint32_t to)      /* 459440, 459750: sub esp, 4; push ebx; push esi */
{
    begin(w);
    C->r[X86_ESP] -= 12u;
    x86_wr32(C, C->r[X86_ESP] + 4u, C->r[X86_EBX]);
    x86_wr32(C, C->r[X86_ESP], C->r[X86_ESI]);
    C->eip = to; qw_api_jump();
    return 0;
}
static uint32_t r_list2(qwin *w, uint32_t *a) { (void)a; return half(w, 0x459445u); }
static uint32_t r_list3(qwin *w, uint32_t *a) { (void)a; return half(w, 0x459755u); }

typedef struct { uint32_t va; uint8_t was[11]; } Know;
static uint8_t *at(uint8_t *b, uint32_t n, uint32_t va)         /* a place in the program's file */
{
    uint32_t pe = *(uint32_t *)(void *)(b + 60), i, k;
    uint8_t *s = b + pe + 24 + (b[pe + 20] | b[pe + 21] << 8);
#define L(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24)
    for (i = 0; i < b[pe + 6] && s + 40 <= b + n; i++, s += 40) {
        k = va - 0x400000u - L(s + 12);
        if (k < L(s + 16) && L(s + 20) + k + 16u <= n) return b + L(s + 20) + k;
    }
    return NULL;
}
static int hook(qwin *w, uint8_t *b, uint32_t n, const Know *k, const qhle *fn, int cnt, int jumps)
{
    int i;
    for (i = 0; i < cnt; i++) { uint8_t *p = at(b, n, k[i].va); if (!p || memcmp(p, k[i].was, 11)) return 0; }
    for (i = 0; i < cnt; i++) {                 /* the first ones become jumps, the others calls */
        uint8_t *p = at(b, n, k[i].va);
        uint32_t d = qw_thunk_dyn(w, &fn[i], fn[i].name) - (k[i].va + 5u);
        p[0] = i < jumps ? 0xE9 : 0xE8; p[1] = (uint8_t)d; p[2] = (uint8_t)(d >> 8); p[3] = (uint8_t)(d >> 16); p[4] = (uint8_t)(d >> 24);
    }
    return 1;
}
void qw_gpugame(qwin *w, uint8_t *b, uint32_t n)
{
    static const Know know[] = {
        { 0x458490, { 0x55, 0x8B, 0xEC, 0x50, 0x53, 0x51, 0x52, 0x56, 0x57, 0x8B, 0x45 } },
        { 0x458C60, { 0x55, 0x8B, 0xEC, 0x50, 0x53, 0x51, 0x52, 0x56, 0x57, 0x8B, 0x45 } },
        { 0x44FFA0, { 0xA1, 0x28, 0x8D, 0x1C, 0x01, 0xA9, 0x00, 0x80, 0x2A, 0x20, 0x74 } },
        { 0x44FF7C, { 0xE8, 0x6F, 0xF4, 0xFF, 0xFF, 0x83, 0xC4, 0x0C, 0xEB, 0x0E, 0x05 } },
        { 0x44F7D9, { 0xE8, 0x92, 0x0A, 0x00, 0x00, 0x83, 0xC4, 0x04, 0x5D, 0x5F, 0x5E } },
        { 0x428338, { 0xE8, 0x93, 0x00, 0x00, 0x00, 0xEB, 0x5C, 0x8B, 0x46, 0x30, 0x8B } } };
    static const qhle fn[] = { { "gpugame", "Opaque", -1, g_opaque }, { "gpugame", "Keyed", -1, g_keyed }, { "gpugame", "Done", -1, g_done },
                               { "gpugame", "Shadow", -1, g_shadow }, { "gpugame", "Lines", -1, g_lines }, { "gpugame", "Sky", 8, g_sky } };
    static const Know rknow[] = {
        { 0x487200, { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xE0, 0x00, 0x00, 0x00, 0x53, 0x56 } },
        { 0x4CCCB0, { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xE0, 0x00, 0x00, 0x00, 0x53, 0x56 } },
        { 0x452B60, { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xE4, 0x00, 0x00, 0x00, 0xC7, 0x45 } },
        { 0x459290, { 0x56, 0xA1, 0x98, 0x39, 0xA4, 0x00, 0x57, 0x33, 0xF6, 0xC7, 0x05 } },
        { 0x459440, { 0x83, 0xEC, 0x04, 0x53, 0x56, 0x57, 0x33, 0xDB, 0x55, 0x33, 0xFF } },
        { 0x459750, { 0x83, 0xEC, 0x04, 0x53, 0x56, 0x57, 0x33, 0xDB, 0x55, 0x33, 0xFF } } };
    static const qhle rfn[] = { { "gpugame", "Opaque", -1, r_opaque }, { "gpugame", "Keyed", -1, r_keyed }, { "gpugame", "Mesh", -1, r_mesh },
                                { "gpugame", "List", -1, r_list }, { "gpugame", "List2", -1, r_list2 }, { "gpugame", "List3", -1, r_list3 } };
    const char *e = getenv("QRX_GPUGAME");
    uint32_t pe;
    if ((e && *e == '0') || n < 0x200 || b[0] != 'M' || b[1] != 'Z') return;
    pe = L(b + 60);
    if (pe > n - 0x100u || memcmp(b + pe, "PE\0\0", 4) || L(b + pe + 24 + 28) != 0x400000u) return;
    if (hook(w, b, n, know, fn, 6, 2)) ;
    else if (hook(w, b, n, rknow, rfn, 6, 6)) { title = "Sega Rally"; scratch = 0xE362D0u; hole = 0xFFFF; }
    else return;
    g = calloc(1, sizeof *g);                   /* now: these programs leave no piece of this size */
    if (!g || !qflat_reserve()) { off = 1; return; }
    qw_log(w, "%s: its quads go to the PowerVR2", title);
}
