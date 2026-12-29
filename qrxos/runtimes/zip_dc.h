/* Compressed memory. Windows wrote what a game did not look at for a while to the hard disk; here it is
 * packed into less memory instead. Included by qrx86core.c, for programs that run with page tables only.
 *
 * Every access that does not know its page yet goes through pg(), which unpacks a packed page and marks it
 * as seen. When memory runs low, pages that nobody has seen since the last look (then: any) are packed. The
 * TLB, the fetch window and the translator's sites forget such a page. Host code may keep a pointer into a
 * page for a moment, so the pages in the TLB and the last ones that pg() gave out stay. */
#define X86_PG_ZIP   32u                 /* mem holds the packed page */
#define X86_PG_SEEN  64u                 /* used since the last look, */
#define X86_PG_OLD   256u                /* or between that and the one before: a slow program needs more than a second for a picture */
#define X86_PG_NOZIP 128u                /* packing it is not worth it, for now */
#define ZIP_KEEP 256u                     /* the flags' upper bits say when pg() gave the page out: the last 128 pages at least stay */
#define ZIP_SINCE(p) ((zip_at - ((p)->flags >> 9)) & 0x7FFFFFu)
#define ZIP_STAMP(p) ((p)->flags = ((p)->flags & 0x1FFu) | ++zip_at << 9)
static x86cpu *x86_zip;                  /* the cpu whose memory may be packed */
static unsigned zip_at = ZIP_KEEP, zip_pages, zip_in, zip_out;
static uint32_t zip_hand;
static uint32_t zip_tight;               /* since when even packing does not help much: the translated code gets less room */
static int zip_shrink;
static int zip_age, zip_busy, zip_main;  /* zip_main: pages in texture memory do not help */
static uint8_t *zip_buf;                 /* a page and a little; behind it zip_pack's table */
#define ZIP_TAB 1024u
static uint8_t *new_page(void);
extern uint32_t qrx_ms(void);
static void PG_FREE(x86page *p);
/* ---- LZ77 in bytes: a token (literals << 4 | length - 4; 15: 255s and a rest follow), the literals, 2 bytes distance */
static uint8_t *zip_len(uint8_t *o, unsigned n) { while (n >= 255) { *o++ = 255; n -= 255; } *o++ = (uint8_t)n; return o; }
static unsigned zip_pack(const uint8_t *s, uint8_t *to, unsigned most)      /* 0: more than most bytes */
{
    static uint16_t *tab;
    const uint32_t *w = (const uint32_t *)(const void *)s;
    unsigned i = 0, lit = 0, miss = 0, l, n;
    uint8_t *o = to;
    if (!tab && !(tab = (uint16_t *)malloc(ZIP_TAB * 2))) return 0;
    memset(tab, 0, ZIP_TAB * 2);
    while (i + 8 <= X86_PAGE_SIZE) {
        uint32_t v = i & 3 ? w[i >> 2] >> (i & 3) * 8 | w[(i >> 2) + 1] << (32 - (i & 3) * 8) : w[i >> 2];
        unsigned h = (v * 2654435761u) >> 22, m = tab[h];
        tab[h] = (uint16_t)(i + 1);
        if (!m-- || s[m] != s[i] || s[m + 1] != s[i + 1] || s[m + 2] != s[i + 2] || s[m + 3] != s[i + 3]) { i += 1 + (miss++ >> 4); continue; }
        n = 4;
        if (!((i - m) & 3) || (i - m < 4 && v == (v << 8 | v >> 24))) {        /* by words; what repeats one byte compares with that */
            unsigned at = (i + n) & ~3u, far = (i - m) & 3 ? 0 : (i - m) >> 2;
            if (at >= i) {
                while (i + n < at + 4 && s[m + n] == s[i + n]) n++;
                if (i + n == at + 4) {
                    const uint32_t *q = w + (at >> 2) + 1, *end = w + X86_PAGE_SIZE / 4;
                    if (far) while (q < end && *q == q[-(int)far]) q++; else while (q < end && *q == v) q++;
                    n = (unsigned)((q - w) << 2) - i;
                }
            }
        }
        while (i + n < X86_PAGE_SIZE && s[m + n] == s[i + n]) n++;
        l = i - lit; miss = 0;
        if ((unsigned)(o - to) + l + 24 + (n + l) / 255 > most) return 0;
        *o++ = (uint8_t)((l < 15 ? l : 15) << 4 | (n - 4 < 15 ? n - 4 : 15));
        if (l >= 15) o = zip_len(o, l - 15);
        memcpy(o, s + lit, l); o += l;
        *o++ = (uint8_t)(i - m); *o++ = (uint8_t)((i - m) >> 8);
        if (n - 4 >= 15) o = zip_len(o, n - 19);
        i += n; lit = i;
    }
    l = X86_PAGE_SIZE - lit;
    if ((unsigned)(o - to) + l + 24 > most) return 0;
    *o++ = (uint8_t)((l < 15 ? l : 15) << 4);
    if (l >= 15) o = zip_len(o, l - 15);
    memcpy(o, s + lit, l);
    return (unsigned)(o + l - to);
}
static void zip_unpack(const uint8_t *s, uint8_t *to)
{
    uint8_t *o = to, *end = to + X86_PAGE_SIZE;
    for (;;) {
        unsigned t = *s++, l = t >> 4, n = (t & 15) + 4, d;
        if (l == 15) { do l += d = *s++; while (d == 255); }
        if (l < 16) while (l--) *o++ = *s++; else { memcpy(o, s, l); o += l; s += l; }
        if (o >= end) return;
        d = s[0] | (unsigned)s[1] << 8; s += 2;
        if (n == 19) { unsigned k; do n += k = *s++; while (k == 255); }
        if (d >= n && n >= 16) { memcpy(o, o - d, n); o += n; } else if (d == 1 && n >= 16) { memset(o, o[-1], n); o += n; } else while (n--) { *o = o[-(int)d]; o++; }
        if (o >= end) return;                                   /* (a match may end the page: then there are no literals) */
    }
}
/* ---- pages */
static void zip_forget(x86cpu *c, uint32_t a)
{
    unsigned i = a >> 12 & 63u;
    if (c->tlb_rtag[i] == (a | 1u)) c->tlb_rtag[i] = 0;
    if (c->tlb_wtag[i] == (a | 1u)) c->tlb_wtag[i] = 0;
    if (c->f_lo == a) c->f_lim = 0;
}
static int zip_one(x86cpu *c, uint32_t a, x86page *p)           /* 1: a page is free now */
{
    const uint32_t *w = (const uint32_t *)(const void *)p->mem;
    uint8_t *b;
    unsigned i, n;
    for (i = 0; i < X86_PAGE_SIZE / 4 && !w[i]; i++) {}
    if (i == X86_PAGE_SIZE / 4) { zip_forget(c, a); PG_FREE(p); p->mem = x86_nothing; return 1; }
    if (!(n = zip_pack(p->mem, zip_buf, X86_PAGE_SIZE * 3 / 4))) { p->flags |= X86_PG_NOZIP; return 0; }
    b = (uint8_t *)malloc(n);
    if (!b) {
        if (PG_SPARE(p->mem)) return 0;
        zip_forget(c, a); PG_FREE(p); p->mem = x86_nothing;     /* its own place is large enough */
        if (!(b = (uint8_t *)malloc(n))) { if ((p->mem = new_page())) { x86_pages++; zip_unpack(zip_buf, p->mem); } else p->mem = x86_nothing; return 0; }
    } else { zip_forget(c, a); PG_FREE(p); }
    memcpy(b, zip_buf, n);
    p->mem = b; p->flags |= X86_PG_ZIP;
    zip_pages++; zip_out++;
    return 1;
}
static int zip_held(x86cpu *c, uint32_t a, const x86page *p)     /* not there, or somebody may have a pointer to it */
{
    unsigned i = a >> 12 & 63u;
    if (!p->mem || p->mem == x86_nothing || (p->flags & (X86_PG_EXT | X86_PG_ZIP))) return 1;
    if (c->tlb_rtag[i] == (a | 1u) || c->tlb_wtag[i] == (a | 1u) || c->f_lo == a) return 1;
    return ZIP_SINCE(p) < ZIP_KEEP;
}
static int zip_keep(x86cpu *c, uint32_t a, const x86page *p)
{
    return (p->flags & X86_PG_NOZIP) || zip_held(c, a, p) || (zip_main && PG_SPARE(p->mem));
}
#ifdef QRX_DC
/* A page that does not get smaller and that nobody uses goes to texture memory. Is that full, then a page there which
 * nobody uses either gets packed. 1: there is a page more in main memory */
static uint8_t *x86_spare;
static unsigned zip_moved; static int zip_nomove;            /* nothing to be had there, until the next look */
static int zip_move(x86cpu *c, uint32_t a, x86page *p)
{
    static uint32_t hand;
    uint8_t *m;
    unsigned n;
    if (zip_nomove || PG_SPARE(p->mem) || (p->flags & (X86_PG_SEEN | X86_PG_OLD)) || zip_held(c, a, p)) return 0;
    for (n = 0; !x86_spare && n < 1024u * 1024u; ) {
        x86page *d = c->dir[hand >> 10];
        if (!d) { n += 1024u - (hand & 1023u); hand = ((hand | 1023u) + 1) & 0xFFFFFu; continue; }
        d += hand & 1023u;
        if (d->mem && PG_SPARE(d->mem) && !(d->flags & (X86_PG_SEEN | X86_PG_OLD | X86_PG_NOZIP)) && !zip_held(c, hand << 12, d)) zip_one(c, hand << 12, d);
        hand = (hand + 1) & 0xFFFFFu; n++;
    }
    if (!(m = x86_spare)) { zip_nomove = 1; return 0; }
    x86_spare = *(uint8_t **)(void *)m;
    memcpy(m, p->mem, X86_PAGE_SIZE);
    zip_forget(c, a); free(p->mem); p->mem = m;
    zip_moved++;
    return 1;
}
#else
static int zip_move(x86cpu *c, uint32_t a, x86page *p) { (void)c; (void)a; (void)p; return 0; }
static int zip_nomove;
#endif
/* packs up to want pages; hard: also some that were in use a moment ago */
static unsigned zip_some(unsigned want, int hard)
{
    x86cpu *c = x86_zip;
    unsigned got = 0, pass, n;
    static int said, vain; static uint32_t since;               /* when the last look for pages nobody uses found too few */
    if (!c || c->flat || zip_busy) return 0;
    zip_busy = 1;
    j86_forget_all(c);
    if (!said++) fprintf(stderr, "qrx: memory runs low: pages the program does not use get packed from here on\n");
    if (vain && qrx_ms() - since >= 500u) vain = 0;
    for (pass = vain && hard; pass <= (hard ? 3u : 0u) && got < want; pass++)       /* 0: what nobody uses, 1: not now, 2: any, 3: all */ {
        for (n = 0; n < 1024u * 1024u && got < want; ) {
            x86page *d = c->dir[zip_hand >> 10];
            if (!d) { n += 1024u - (zip_hand & 1023u); zip_hand = ((zip_hand | 1023u) + 1) & 0xFFFFFu; continue; }
            d += zip_hand & 1023u;
            if (!pass && zip_main && (d->flags & X86_PG_NOZIP)) got += (unsigned)zip_move(c, zip_hand << 12, d);
            else if ((pass > 1 || !(d->flags & (pass ? X86_PG_SEEN : X86_PG_SEEN | X86_PG_OLD))) && !zip_keep(c, zip_hand << 12, d)) {
                got += (unsigned)zip_one(c, zip_hand << 12, d);
                if (pass == 2) {                                   /* all are in use, maybe one after the other, again and again: whoever goes in turn is needed next. So: any */
                    static uint32_t any = 1;
                    unsigned k = (any = any * 1103515245u + 12345u) >> 27;
                    zip_hand = (zip_hand + k) & 0xFFFFFu; n += k;
                }
            }
            zip_hand = (zip_hand + 1) & 0xFFFFFu; n++;
        }
        if (got < want) { zip_age = 1; if (!pass) { vain = 1; since = qrx_ms(); } }
    }
    zip_busy = 0;
    return got;
}
/* before a page is taken: is there still room for it, and for what the runtime itself wants to have? */
#ifndef ZIP_LOW
#define ZIP_LOW (640u * 1024u)
#endif
#define ZIP_FINE (1280u * 1024u)       /* below, pages that nobody uses get packed: before texture memory is used, which is slow */
static unsigned zip_cold(unsigned want, int hard)
{
    static uint32_t none; static int no;
    unsigned got;
    if (!x86_zip || (!hard && no && qrx_ms() - none < 700u)) return 0;      /* (all in use: ask again later) */
    zip_main = 1; got = zip_some(want, hard); zip_main = 0;
    if ((no = got < want)) none = qrx_ms();
    if (hard) { zip_tight = qrx_ms() | 1; zip_shrink = zip_age = 1; }
    return got;
}
static void zip_room(void)
{
#ifdef QRX_DC
    static unsigned n;
    uint32_t f;
    if (!x86_zip || n++ & 7) return;
    qrx_meminfo(&f, NULL, NULL);
    if (f < ZIP_FINE) zip_cold(f < ZIP_LOW / 2 ? 48 : 24, f < ZIP_LOW / 2);
#endif
}
int x86_pack_give(size_t n) { unsigned k; zip_tight = qrx_ms() | 1; zip_shrink = zip_age = 1; zip_main = 1; k = zip_some((unsigned)(n / X86_PAGE_SIZE) + 8, 1); zip_main = 0; return k != 0; }
/* n bytes in one piece: the pages in the way go elsewhere, as the program cannot tell where they really are */
#ifdef QRX_DC
extern int qrx_heap_window(size_t n, void *from, int (*mine)(const void *u), uint8_t **lo, uint8_t **hi);
static uint16_t *zip_slot;
static int zip_mine(const void *u) { return zip_slot[(uintptr_t)u >> 12 & 8191u] == ((uintptr_t)u & 0xFFFu) + 1; }
int x86_pack_room(size_t n)
{
    x86cpu *c = x86_zip;
    void **held = NULL, **m;                                    /* free places within the window */
    uint8_t *lo, *hi, *from = NULL;
    unsigned i, j, ok = 0;
    uint32_t f;
    static size_t no; static uint32_t when;
    if (!c || zip_busy || (no && n >= no && qrx_ms() - when < 3000u)) return 0;
    qrx_meminfo(&f, NULL, NULL);
    if (f < n * 3 / 2 + 0x10000u) { zip_main = 1; zip_some((unsigned)((n * 3 / 2 + 0x10000u - f) / 2048) + 32, 1); zip_main = 0; qrx_meminfo(&f, NULL, NULL); if (f < n + 0x8000u) { no = n; when = qrx_ms(); return 0; } }
    if (!(zip_slot = (uint16_t *)calloc(8192, 2))) return 0;
    zip_busy = 1;
    for (i = 0; i < 1024; i++) if (c->dir[i]) for (j = 0; j < 1024; j++) {
        x86page *p = &c->dir[i][j];
        if (!p->mem || p->mem == x86_nothing || (p->flags & (X86_PG_EXT | X86_PG_ZIP)) || PG_SPARE(p->mem)) continue;
        zip_slot[(uintptr_t)p->mem >> 12 & 8191u] = (uint16_t)(((uintptr_t)p->mem & 0xFFFu) + 1);
        if (!from || p->mem < from) from = p->mem;
    }
    if (from && qrx_heap_window(n, from, zip_mine, &lo, &hi)) {
        j86_forget_all(c); tlb_flush(c);
        ok = 1;
        for (i = 0; i < 1024 && ok; i++) if (c->dir[i]) for (j = 0; j < 1024 && ok; j++) {
            x86page *p = &c->dir[i][j];
            if (!p->mem || p->mem < lo || p->mem >= hi || p->mem == x86_nothing || (p->flags & (X86_PG_EXT | X86_PG_ZIP))) continue;
            while ((m = (void **)malloc(X86_PAGE_SIZE)) && (uint8_t *)m >= lo && (uint8_t *)m < hi) { *m = held; held = m; }
            if (!m) m = (void **)spare_page();
            if (!m) { ok = 0; break; }
            memcpy(m, p->mem, X86_PAGE_SIZE);
            free(p->mem); p->mem = (uint8_t *)m;
        }
    }
    while (held) { m = (void **)*held; free(held); held = m; }
    free(zip_slot); zip_busy = 0;
    if (!ok) { no = n; when = qrx_ms(); }
    return (int)ok;
}
#else
int x86_pack_room(size_t n) { (void)n; return 0; }
#endif
static uint8_t *zip_page(void) { uint8_t *m = new_page(); if (!m && x86_zip && zip_some(8, 1)) m = new_page(); return m; }
static int zip_open(x86page *t)                                 /* unpacks it */
{
    uint8_t *b = t->mem, *m;
    ZIP_STAMP(t);
    zip_room();
    if (!(m = zip_page())) { x86_full(); return 0; }
    zip_unpack(b, m); free(b);
    t->mem = m; t->flags &= ~X86_PG_ZIP; x86_pages++; zip_pages--; zip_in++;
    return 1;
}
static void zip_lose(x86page *t) { if (t->flags & X86_PG_ZIP) { free(t->mem); t->mem = x86_nothing; t->flags &= ~X86_PG_ZIP; zip_pages--; } }
/* between two stretches of the program: from now on it shows again which pages it uses */
static void zip_look(x86cpu *c)
{
    extern uint32_t qrx_ms(void);
    static unsigned last, looks;
    unsigned t = qrx_ms(), i, j;
    zip_age = 0;
    if (t - last >= 1000u) zip_nomove = 0;
    if (zip_shrink) { zip_shrink = 0; j86_shrink(c); }
    if (c != x86_zip || t - last < 1000u) return;
    last = t;
    tlb_flush(c);
    j86_forget_all(c);
    for (i = 0; i < 1024; i++) if (c->dir[i]) for (j = 0; j < 1024; j++) {
        uint32_t *f = &c->dir[i][j].flags;
        *f = (*f & ~(X86_PG_SEEN | X86_PG_OLD | (looks ? 0 : X86_PG_NOZIP))) | (*f & X86_PG_SEEN) << 2;
    }
    looks = (looks + 1) & 15;
}
void x86_pack(x86cpu *c) { x86_zip = !c->flat && (zip_buf || (zip_buf = (uint8_t *)malloc(X86_PAGE_SIZE + 64))) ? c : NULL; }
/* For the runtime's own looks at memory, which do not make a page one that the program uses: reads n bytes, also
 * from packed pages, which stay packed. 0: there is no such memory. */
int x86_peek(x86cpu *c, uint32_t a, void *to, uint32_t n)
{
    static uint8_t *buf; static const x86page *of; static uint32_t stamp;
    uint8_t *o = (uint8_t *)to;
    if (c->flat || !x86_zip) return x86_read_mem(c, a, to, n);
    while (n) {
        const x86page *p = c->dir[a >> 22];
        uint32_t at = a & X86_PAGE_MASK, k = X86_PAGE_SIZE - at < n ? X86_PAGE_SIZE - at : n;
        const uint8_t *m;
        if (!p || !(m = (p += a >> 12 & 1023u)->mem)) return 0;
        if (p->flags & X86_PG_ZIP) {
            if (!buf && !(buf = (uint8_t *)malloc(X86_PAGE_SIZE))) return x86_read_mem(c, a, o, n);
            if (of != p || stamp != p->flags >> 9) { zip_unpack(m, buf); of = p; stamp = p->flags >> 9; }
            m = buf;
        }
        memcpy(o, m + at, k);
        o += k; a += k; n -= k;
    }
    return 1;
}
/* The same number as last time, and not 0: nobody touched these bytes in between, as their pages are packed */
uint32_t x86_asleep(x86cpu *c, uint32_t a, uint32_t n)
{
    uint32_t h = 1, e = a + n;
    if (c->flat || !x86_zip) return 0;
    for (a &= ~X86_PAGE_MASK; a < e; a += X86_PAGE_SIZE) {
        const x86page *p = c->dir[a >> 22];
        if (!p || !((p += a >> 12 & 1023u)->flags & X86_PG_ZIP)) return 0;
        h = (h << 7 | h >> 25) + (p->flags >> 9);
    }
    return h ? h : 1;
}
