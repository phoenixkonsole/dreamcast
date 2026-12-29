/* A translator from 80386 user code to SH-4 code (included by qrx86core.c behind fast86.h).
 *
 * jit86() runs blocks from c->eip until the instruction count is used up or something comes that
 * it leaves to the interpreter: that instruction is then untouched, so faults, hooks and the
 * structured exception handling see the same state as without a translator.
 *
 * R8-R14 hold EAX ECX EDX EBX ESP EBP ESI, R7 EDI, R6 the CPU, R5 0xFFFFF003, R3 the instructions
 * left. R0-R2 and R4 are free. A memory access keeps the page it last met beside the code and
 * needs six instructions as long as it stays there and is aligned. Flags are stored only when
 * something may read them; a comparison and its jump become one.
 *
 * Flat memory (c->flat, x86_flat()): the program was loaded where its memory really is, a guest address
 * is the address. Then a read is one instruction. A write is compared with R5, the end of the
 * program's code (which it may change), and only addresses not known to be aligned are tested. ESP always
 * is aligned there; an instruction that could change that is left to the interpreter. When something
 * does not fit (memory elsewhere, code where data is), x86_unflat() returns to the tests of every access. */
#include "sh4emit.h"
#ifndef J86_LIMIT
#define J86_LIMIT (4096u * 1024)        /* code of one program at most, */
#endif
#ifndef J86_ENOUGH
#define J86_ENOUGH (768u * 1024)        /* and as long as others may need the memory */
#endif
#define J86_CHUNK (64u * 1024)
#define J86_HASH 1024u                  /* the table for indirect jumps */
#define J86_BLOCKS 2048u
#ifndef J86_SYNC
#ifdef __linux__
#include <sys/mman.h>
#define J86_SYNC(p, n) __builtin___clear_cache((char *)(p), (char *)(p) + (n))
#define J86_NEW(n) mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0)
#define J86_FREE(p) munmap(p, J86_CHUNK)
#else
extern void qrx_sync_code(void *p, size_t n);
#define J86_SYNC(p, n) qrx_sync_code(p, n)
#define J86_NEW(n) memalign(32, n)
#define J86_FREE(p) free(p)
#endif
#endif
#include <malloc.h>
#define J86_WARM 3                      /* runs in the interpreter before a block is translated */

typedef struct j86_site { uint32_t tag, delta, eip; struct j86_site *next; } j86_site;
typedef struct j86_exit { uint8_t *code, *stub; struct j86_exit *next; uint32_t eip; uint16_t *at; } j86_exit;  /* at: the jump through `code`, a BRA while that is near enough */
typedef struct j86_block {
    uint32_t eip, end;
    uint8_t *code;
    struct j86_block *hnext;
    j86_exit *in;                       /* links that lead here */
} j86_block;
typedef struct j86_pref { j86_block *b; struct j86_pref *next; } j86_pref;     /* a block on a page */
typedef struct { uint32_t eip; uint8_t *code; } j86_jump;
/* Inner loops of the 1990s (Doom, Quake) write their constants into their own instructions, for every
 * column and span. Once a program did that to a word of an instruction, translations keep it as a
 * literal of its own, and the next write changes the literals instead of throwing the blocks away. The same
 * for constants of one byte (Moto Racer). */
typedef struct j86_patch { j86_block *b; uint32_t *lit; struct j86_patch *next; int sx; } j86_patch;    /* sx: a byte with its sign */
typedef struct { uint32_t a; uint8_t no, n; j86_patch *l; } j86_softw;     /* n: 1 or 4 bytes */
#define J86_SOFT 512u
#ifndef J86_CHANGED
#define J86_CHANGED() ((void)0)
#endif
typedef struct j86_state {
    j86_jump jump[J86_HASH];            /* first: the code below looks here */
    j86_block *hash[J86_BLOCKS];
    j86_pref *page[256];
    j86_site *sites;
    uint32_t seen[128];                 /* pages that may be in a site, by the low 12 bits of their number */
    uint8_t warm[4096], churn[256], ftop[256];
    uint8_t *chunk, *all[J86_LIMIT / J86_CHUNK + 1];
    unsigned used, nall, have, warmth;            /* warmth: J86_WARM, more once not all of the program fits */
    unsigned old, need;                           /* the chunk that goes next, see j86_evict(); so many are needed at least */
    uint32_t odd[128];                            /* instructions whose operand is not at a multiple of its size, see j86_odd() */
    uint32_t gone[128]; unsigned back, made, zipin;      /* blocks that went with their chunk; how many of the last ones had */
    uint32_t blocks, bytes, flushes, evicts, killed;
    j86_softw soft[J86_SOFT];
    unsigned nsoft; int calm;
    se_t e;
} j86_state;
#define J86_HOST(a) ((uint32_t)(uintptr_t)(a))

_Static_assert(offsetof(x86cpu, eip) == 32 && offsetof(x86cpu, lf_op) == 40 && offsetof(x86cpu, lf_sz) == 42 && offsetof(x86cpu, lf_res) == 44
    && offsetof(x86cpu, lf_a) == 48 && offsetof(x86cpu, lf_b) == 52 && offsetof(x86cpu, lf_cf) == 56 && offsetof(x86cpu, j_left) == 60
    && offsetof(x86cpu, j_r5) == 84 && offsetof(x86cpu, j_tab) == 64 && offsetof(x86cpu, j_bail) == 68 && offsetof(x86cpu, j_link) == 72, "the code below knows these places");


/* empties the table of jumps: an address that belongs in the slot after never matches */
#define J86_EMPTY(j) do { unsigned i_; for (i_ = 0; i_ < J86_HASH; i_++) (j)->jump[i_].eip = i_ + 1; } while (0)
#define J86_DEAD 0xFFFFFFFFu
#define J86_NOPAGE 0x9A7C5001u           /* "no page yet": odd, and a page nobody has */
static uint32_t j86_flags_at(x86cpu *c, uint32_t eip, int depth);
/* ---------------------------------------------------------------- pages, and code that changes */
static void j86_forget_page(x86cpu *c, uint32_t a)              /* no access may take the page of a for known */
{
    j86_state *j = c->j_state;
    uint32_t pn = a >> 12, bit = 1u << (pn & 31), *seen;
    j86_site *s;
    if (!j || !(*(seen = &j->seen[pn >> 5 & 127]) & bit)) return;
    for (s = j->sites; s; s = s->next) if (s->tag == pn << 12) s->tag = J86_NOPAGE;
    if (!(pn >> 12)) *seen &= ~bit;                             /* (higher pages share the bit) */
}
static void j86_forget_all(x86cpu *c)                           /* the same for all pages */
{
    j86_state *j = c->j_state;
    j86_site *s;
    if (!j || c->flat) return;
    for (s = j->sites; s; s = s->next) s->tag = J86_NOPAGE;
    memset(j->seen, 0, sizeof j->seen);
}
/* MOV.L code,R0; JMP @R0; NOP takes several times as long as BRA; NOP */
static int j86_early;                   /* the block has not run yet. An emulator may take ages over code that changes later */
static void j86_aim(j86_exit *x, uint8_t *code)
{
    int32_t d = (int32_t)(code - (uint8_t *)x->at - 4) >> 1;
    uint16_t a, b = 0x402B;
    if (j86_early && code != x->stub && d >= -2048 && d < 2048) { a = (uint16_t)(0xA000 | (d & 0xFFF)); b = 9; }
    else a = (uint16_t)(0xD000 | ((uint8_t *)&x->code - (uint8_t *)((uintptr_t)x->at & ~(uintptr_t)3) - 4) >> 2);
    x->code = code;
    if (x->at[0] != a) { x->at[0] = a; x->at[1] = b; J86_SYNC(x->at, 4); }
}
static void j86_kill(j86_state *j, j86_block *b)
{
    j86_block **p = &j->hash[(b->eip ^ b->eip >> 11) & (J86_BLOCKS - 1)];
    j86_exit *x;
    j86_jump *t = &j->jump[b->eip & (J86_HASH - 1)];
    for (; *p; p = &(*p)->hnext) if (*p == b) { *p = b->hnext; break; }
    for (x = b->in; x; x = x->next) j86_aim(x, x->stub);
    b->in = NULL;
    if (t->eip == b->eip) t->eip = b->eip + 1;
    b->eip = J86_DEAD;
    j->killed++;
}
/* does a block hold one of the bytes [a, a + n) of one page? kill: and it goes */
static int j86_holds(x86cpu *c, uint32_t a, uint32_t n, int kill)
{
    j86_state *j = c->j_state;
    j86_pref **p, *r;
    int hit = 0;
    if (!j) return 0;
    for (p = &j->page[a >> 12 & 255]; (r = *p); ) {
        if (r->b->eip == J86_DEAD) { *p = r->next; continue; }
        if (r->b->eip < a + n && r->b->end > a) { hit = 1; if (!kill) return 1; j86_kill(j, r->b); }
        p = &r->next;
    }
    if (hit && !j->calm && j->churn[a >> 12 & 255] < 255) j->churn[a >> 12 & 255]++;
    if (hit) j->calm = 0;
    return hit;
}
/* is there still a block on the page of a? If not, it is an ordinary page again */
static int j86_code_left(x86cpu *c, uint32_t a, x86page *p)
{
    j86_pref *r = c->j_state ? c->j_state->page[a >> 12 & 255] : NULL;
    for (; r; r = r->next) if (r->b->eip != J86_DEAD && (r->b->eip >> 12 == a >> 12 || (r->b->end - 1) >> 12 == a >> 12)) return 1;
    p->flags &= ~X86_PG_CODE;
    return 0;
}
/* somebody writes n bytes at a (they may go on into the next pages) */
static void j86_written(x86cpu *c, uint32_t a, uint32_t n)
{
    while (n) {
        uint32_t k = X86_PAGE_SIZE - (a & X86_PAGE_MASK);
        x86page *p = pg(c, a);
        if (k > n) k = n;
        if (p && (p->flags & X86_PG_CODE)) j86_holds(c, a, k, 1);
        a += k; n -= k;
    }
}
/* the page of a goes away or is no longer writable */
static void j86_page_lost(x86cpu *c, uint32_t a, x86page *p)
{
    j86_forget_page(c, a);
    if (p->flags & X86_PG_CODE) j86_holds(c, a & ~X86_PAGE_MASK, X86_PAGE_SIZE, 1);
}
static void j86_drop(x86cpu *c, int keep)                       /* all translations; keep: not their memory */
{
    j86_state *j = c->j_state;
    unsigned i;
    J86_EMPTY(j);
    memset(j->hash, 0, sizeof j->hash); memset(j->page, 0, sizeof j->page); memset(j->seen, 0, sizeof j->seen);
    for (i = 0; i < J86_SOFT; i++) j->soft[i].l = NULL;
    j->sites = NULL; j->used = J86_CHUNK; j->chunk = NULL;
    if (!keep) { for (i = 0; i < j->have; i++) J86_FREE(j->all[i]); j->have = 0; }
    j->nall = 0; j->old = 0; j->bytes = 0; j->flushes++;
}
/* No room for more: the oldest chunk goes, with all that points into it, and is used again. What runs often is
 * translated again at once (its count in warm[] stays). Once everything went, and the program stood for seconds. */
static int j86_evict(j86_state *j)
{
    uint8_t *m;
    unsigned i;
    j86_site **s;
#define J86_IN(p) ((uint32_t)((uint8_t *)(p) - m) < J86_CHUNK)
    if (j->nall < 4) return 0;
    if (j->old >= j->nall) j->old = 0;
    if (j->all[j->old] == j->chunk) j->old = (j->old + 1) % j->nall;
    m = j->all[j->old]; j->old = (j->old + 1) % j->nall;
    for (i = 0; i < J86_BLOCKS; i++) {
        j86_block **p = &j->hash[i], *b;
        while ((b = *p)) {
            j86_exit **x = &b->in;
            int goes = J86_IN(b);
            for (; *x; ) {                                      /* the jumps here: those that go are forgotten, the others end here no more */
                if (J86_IN(*x)) { *x = (*x)->next; continue; }
                if (goes) j86_aim(*x, (*x)->stub);
                x = &(*x)->next;
            }
            if (goes) { unsigned h = (b->eip ^ b->eip >> 12) & 4095; j->gone[h >> 5] |= 1u << (h & 31); *p = b->hnext; } else p = &b->hnext;
        }
    }
    for (i = 0; i < 256; i++) { j86_pref **p = &j->page[i]; while (*p) if (J86_IN(*p) || (*p)->b->eip == J86_DEAD) *p = (*p)->next; else p = &(*p)->next; }
    for (s = &j->sites; *s; ) if (J86_IN(*s)) *s = (*s)->next; else s = &(*s)->next;
    for (i = 0; i < J86_SOFT; i++) { j86_patch **l = &j->soft[i].l; while (*l) if (J86_IN(*l)) *l = (*l)->next; else l = &(*l)->next; }
    for (i = 0; i < J86_HASH; i++) if (J86_IN(j->jump[i].code)) j->jump[i].eip = i + 1;
#undef J86_IN
    j->chunk = m; j->used = 0; j->evicts++;
    if (j->warmth < 6) j->warmth = 6;
    return 1;
}
/* From now on every mapped page is where the program sees it, and its code below `end` */
static void j86_shrink(x86cpu *c)
{
    j86_state *j = c->j_state;
    unsigned k, least = J86_ENOUGH / J86_CHUNK;
    if (!j) return;
    if (j->need > least) least = j->need;
    while (j->have > j->nall) J86_FREE(j->all[--j->have]);
    while (j->nall > least && j86_evict(j)) {                   /* the oldest ones */
        for (k = 0; j->all[k] != j->chunk; k++) {}
        J86_FREE(j->chunk); j->chunk = NULL;
        for (j->nall--, j->have--; k < j->nall; k++) j->all[k] = j->all[k + 1];
        if (j->old) j->old--;
    }
}
void x86_flat(x86cpu *c, uint32_t end) { if (c->j_state) j86_drop(c, 0); c->flat = 1; c->j_r5 = end; }
void x86_unflat(x86cpu *c, const char *why, uint32_t a)
{
    if (!c->flat) return;
    if (c->j_state) j86_drop(c, 0);
    c->flat = 0; c->j_r5 = 0xFFFFF003u;
    fprintf(stderr, "qrx: every memory access is tested from here on: %s (%08lx)\n", why, (unsigned long)a);
}
/* [a, a + n) is code the program does not change (0), or now wants to (1) */
void x86_text(x86cpu *c, uint32_t a, uint32_t n, int change)
{
    uint32_t p;
    for (p = a & ~X86_PAGE_MASK; p < a + n; p += X86_PAGE_SIZE) {
        x86page *q = pg(c, p);
        if (!q) continue;
        if (!change) { q->flags |= X86_PG_TEXT; continue; }
        if ((q->flags & X86_PG_TEXT) && (q->flags & X86_PG_CODE)) x86_unflat(c, "a library changes its code", p);
        q->flags &= ~X86_PG_TEXT;
    }
}
static void j86_free(x86cpu *c)
{
    if (!c->j_state) return;
    j86_drop(c, 0);
    free(c->j_state);
    c->j_state = NULL;
}

static j86_softw *j86_softslot(j86_state *j, uint32_t a)
{
    unsigned h = (a ^ a >> 9) & (J86_SOFT - 1), k;
    for (k = 0; k < 4; k++) if (j->soft[(h + k) & (J86_SOFT - 1)].a == a) return &j->soft[(h + k) & (J86_SOFT - 1)];
    return NULL;
}
static j86_softw *j86_soft(j86_state *j, uint32_t a) { j86_softw *w = j86_softslot(j, a); return w && !w->no ? w : NULL; }
/* a value in the lower word, 1 in the upper one; 0: the interpreter has to do it */
static int j86_soften(x86cpu *c, uint32_t a, unsigned n);
static int j86_softwrite(x86cpu *c, uint32_t a, uint32_t v, unsigned n)
{
    j86_softw *w = j86_soft(c->j_state, a);
    j86_patch **l;
    x86page *p;
    if (!w || w->n != n || (a & X86_PAGE_MASK) > X86_PAGE_SIZE - 4 || !(p = pg(c, a)) || !(p->flags & X86_PG_W)) return 0;
    if (n == 4) st32(p->mem + (a & X86_PAGE_MASK), v); else p->mem[a & X86_PAGE_MASK] = (uint8_t)v;
    for (l = &w->l; *l; ) { if ((*l)->b->eip == J86_DEAD) { *l = (*l)->next; continue; } *(*l)->lit = n == 4 ? v : (*l)->sx ? (uint32_t)(int32_t)(int8_t)v : v & 0xFF; l = &(*l)->next; J86_CHANGED(); }
    return 1;
}
#ifdef J86_STAT                         /* for developers: what the translator leaves to others, every 5 s */
static struct { uint32_t op[512], fp[2048], shift[64], cond[256], fn[64], n[64], again[4096], slow[9], trans, retrans, run, miss; } j86_n;
static void j86_stat_fn(void *f) { unsigned i; for (i = 0; i < 63 && j86_n.fn[i] && j86_n.fn[i] != (uint32_t)(uintptr_t)f; i++) {} j86_n.fn[i] = (uint32_t)(uintptr_t)f; j86_n.n[i]++; }
static void j86_stat_top(const char *what, const uint32_t *v, unsigned n, const uint32_t *name)
{
    unsigned k, i, b; uint32_t last = ~0u; static uint8_t done[2048];
    memset(done, 0, sizeof done);
    fprintf(stderr, "STAT %s:", what);
    for (k = 0; k < 14; k++) { for (b = n, i = 0; i < n; i++) if (!done[i] && v[i] && (b == n || v[i] > v[b])) b = i; if (b == n) break; done[b] = 1; fprintf(stderr, " %lx=%lu", (unsigned long)(name ? name[b] : b), (unsigned long)v[b]); }
    (void)last; fprintf(stderr, "\n");
}
#define J86_COUNT(x) (j86_n.x++)
#else
#define J86_COUNT(x) ((void)0)
#endif
#define J86_OK(v) ((uint64_t)1 << 32 | (uint32_t)(v))
static unsigned j86_unused;
static j86_state *j86_coldj;
static void j86_warm(void)
{
    j86_site *s;
    for (s = j86_coldj->sites; s; s = s->next) if (s->tag != J86_NOPAGE && s->delta + s->tag == J86_HOST(x86_nothing)) s->tag = J86_NOPAGE;
    j86_unused = 0; pg_warm = NULL;
}
static uint8_t *j86_known(x86cpu *c, uint32_t a, j86_site *s, unsigned n, int write)
{
    unsigned i = a >> 12 & 63u, o = a & X86_PAGE_MASK;
    uint8_t *m;
    if (o > X86_PAGE_SIZE - n) return NULL;
    if (!write && c->tlb_rtag[i] == ((a - o) | 1u)) m = c->tlb_rptr[i];
    else if (write && c->tlb_wtag[i] == ((a - o) | 1u)) m = c->tlb_wptr[i];
    else {
        x86page *p = pg(c, a);
        if (!p || (write && !(p->flags & X86_PG_W))) return NULL;
        if (p->mem == x86_nothing) {                            /* reading does not use a page up */
            if (!write) {                                       /* and is remembered only where a lot is read */
                if (c->flat || ++j86_unused < 256) return x86_nothing + o;
                j86_coldj = c->j_state; pg_warm = j86_warm;
                c->j_state->seen[a >> 17 & 127] |= 1u << (a >> 12 & 31);
                s->delta = J86_HOST(x86_nothing) - (a - o); s->tag = a - o;
                return x86_nothing + o;
            }
            if (!pg_own(p)) return NULL;
        }
        m = p->mem;
        if (write && (p->flags & X86_PG_CODE)) { if (j86_holds(c, a, n, 0)) return NULL; if (j86_code_left(c, a, p)) return m + o; }
        if (write) { c->tlb_wtag[i] = (a - o) | 1u; c->tlb_wptr[i] = m; } else { c->tlb_rtag[i] = (a - o) | 1u; c->tlb_rptr[i] = m; }
    }
    if (c->flat) return m + o;                                  /* its sites hold the instruction's address only */
    c->j_state->seen[a >> 17 & 127] |= 1u << (a >> 12 & 31);
    s->delta = J86_HOST(m) - (a - o); s->tag = a - o;
    return m + o;
}
/* the interpreter is going to write on code */
static void j86_softer(x86cpu *c, uint32_t a, unsigned n)
{
    x86page *q = pg(c, a);
    if (q && (q->flags & X86_PG_CODE) && j86_soften(c, a, n)) { c->j_state->calm = 1; j86_holds(c, a, n, 1); }
}
/* Flat memory: behind the test of an access the block goes on without one for the same register. Is the address no
 * multiple of 2 or 4 after all, the next access would stop the SH-4 (not Flycast). So: this instruction by the
 * interpreter, and the block again without that conclusion. `next` of such a site says that there was one. */
#define J86_SURE ((j86_site *)0x5A5A0DD1u)
#define J86_ODDBIT(eip) (((eip) ^ (eip) >> 12) & 4095)
static int j86_odd(x86cpu *c, uint32_t a, const j86_site *s, unsigned n)
{
    unsigned h = J86_ODDBIT(s->eip);
    if (!(a & (n - 1)) || !c->flat || s->next != J86_SURE) return 0;
    c->j_state->odd[h >> 5] |= 1u << (h & 31);
#ifdef QRX_ALIGN                        /* (kernel/align.c) */
    { static unsigned said; if (said++ < 20) fprintf(stderr, "[ALIGN] translated code: %08lx uses %08lx, needs %u: the block is made again\n", (unsigned long)s->eip, (unsigned long)a, n); }
#endif
    c->j_state->calm = 1;
    j86_holds(c, s->eip, 1, 1);
    return 1;
}
__attribute__((used)) uint64_t j86h_ld1(uint32_t a, j86_site *s, x86cpu *c) { J86_COUNT(slow[0]); uint8_t *p = j86_known(c, a, s, 1, 0); return p ? J86_OK(*p) : 0; }
__attribute__((used)) uint64_t j86h_ld2(uint32_t a, j86_site *s, x86cpu *c) { J86_COUNT(slow[1]); if (j86_odd(c, a, s, 2)) return 0; uint8_t *p = j86_known(c, a, s, 2, 0); return p ? J86_OK(ld16(p)) : 0; }
__attribute__((used)) uint64_t j86h_ld4(uint32_t a, j86_site *s, x86cpu *c) { J86_COUNT(slow[2]); if (j86_odd(c, a, s, 4)) return 0; uint8_t *p = j86_known(c, a, s, 4, 0); return p ? J86_OK(ld32(p)) : 0; }
__attribute__((used)) uint64_t j86h_st1(uint32_t a, j86_site *s, x86cpu *c, uint32_t v)
{
    uint8_t *p;
    J86_COUNT(slow[3]);
    if (c->j_state->nsoft && j86_softwrite(c, a, v, 1)) return J86_OK(0);
    if (!(p = j86_known(c, a, s, 1, 1))) { j86_softer(c, a, 1); return 0; }
    *p = (uint8_t)v;
    return J86_OK(0);
}
__attribute__((used)) uint64_t j86h_st2(uint32_t a, j86_site *s, x86cpu *c, uint32_t v) { uint8_t *p; J86_COUNT(slow[4]); if (j86_odd(c, a, s, 2)) return 0; p = j86_known(c, a, s, 2, 1); if (!p) return 0; st16(p, (uint16_t)v); return J86_OK(0); }
__attribute__((used)) uint64_t j86h_st4(uint32_t a, j86_site *s, x86cpu *c, uint32_t v)
{
    uint8_t *p;
    J86_COUNT(slow[5]);
    if (j86_odd(c, a, s, 4)) return 0;
    if (c->j_state->nsoft && j86_softwrite(c, a, v, 4)) return J86_OK(0);
    if (!(p = j86_known(c, a, s, 4, 1))) { j86_softer(c, a, 4); return 0; }
    st32(p, v);
    return J86_OK(0);
}
/* the host address for a read and a write; the size is in the site's eip entry of the caller: aligned only */
__attribute__((used)) uint64_t j86h_rw(uint32_t a, j86_site *s, x86cpu *c, uint32_t n) { uint8_t *p; J86_COUNT(slow[6]); p = a & (n - 1) ? NULL : j86_known(c, a, s, n, 1); return p ? J86_OK(J86_HOST(p)) : 0; }
/* one instruction by the interpreter; 1: go on behind it */
__attribute__((used)) uint32_t j86h_exec(x86cpu *c, uint32_t next)
{
    uint32_t k = c->j_state->killed;
#ifdef J86_STAT
    { uint8_t q_[4]; x86_read_mem(c, c->eip, q_, 4); { unsigned i_ = 0; while ((q_[i_] & 0xFE) == 0xF2 || q_[i_] == 0x66) i_++; J86_COUNT(op[q_[i_] == 0x0F ? 256 + q_[i_ + 1] : q_[i_]]); if ((q_[i_] & 0xF8) == 0xD8) J86_COUNT(fp[(q_[i_] & 7) << 8 | (q_[i_ + 1] < 0xC0 ? q_[i_ + 1] & 0x38 : q_[i_ + 1])]); } }
#endif
    if (c->flat && !(c->eflags & X86_DF)) {                     /* MOVS and STOS, which copy a few bytes each time */
        const uint8_t *p = (const uint8_t *)(uintptr_t)c->eip;
        unsigned rep = (*p & 0xFE) == 0xF2;
        p += rep;
        if (*p == 0xA4 || *p == 0xA5 || *p == 0xAA || *p == 0xAB) {
            uint32_t z = *p & 1 ? 4 : 1, n = (rep ? c->r[X86_ECX] : 1) * z, d = c->r[X86_EDI], s = c->r[X86_ESI], i = 0;
            uint8_t *t = (uint8_t *)(uintptr_t)d;
            const uint8_t *f = (const uint8_t *)(uintptr_t)s;
            if (d >= c->j_r5 && n < 0x100000u && (c->r[X86_ECX] < 0x40000u || !rep) && (*p >= 0xAA || d - s >= n || d - s >= 4)) {
                if (*p >= 0xAA) {
                    uint32_t v = z == 4 ? c->r[X86_EAX] : (c->r[X86_EAX] & 0xFF) * 0x01010101u;
                    if (!(d & 3)) for (; i + 4 <= n; i += 4) *(uint32_t *)(void *)(t + i) = v;
                    for (; i < n; i++) t[i] = (uint8_t)(v >> (i & 3) * 8);
                } else {
                    if (n >= 64 && (d - s >= n && s - d >= n)) { memcpy(t, f, n); i = n; }
                    else if (!((d | s) & 3)) for (; i + 4 <= n; i += 4) *(uint32_t *)(void *)(t + i) = *(const uint32_t *)(const void *)(f + i);
                    for (; i < n; i++) t[i] = f[i];
                    c->r[X86_ESI] = s + n;
                }
                c->r[X86_EDI] = d + n; if (rep) c->r[X86_ECX] = 0;
                c->eip = next;
                return 1;
            }
        }
    }
    exec_one(c);
    return c->eip == next && c->j_state->killed == k && !(c->flat && c->r[X86_ESP] & 3);
}
static uint32_t j86c_cond(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { (void)a; (void)b; J86_COUNT(cond[(c->lf_op & 15) << 4 | (k & 15)]); return (uint32_t)cond(c, (int)k); }
static uint32_t j86c_alu(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { return alu(c, (int)(k & 7), a, b, (int)(k >> 8)); }
/* the carry to lf_cf, where INC and DEC keep it */
static uint32_t j86c_carry(x86cpu *c, uint32_t a, uint32_t b, uint32_t k)
{
    uint32_t f;
    (void)a; (void)b; (void)k;
    switch (c->lf_op) {
    case LF_INC: case LF_DEC: break;
    case LF_ADD: case LF_SUB: case LF_LOGIC: c->lf_cf = get_cf(c) ? X86_CF : 0; break;
    default: f = x86_get_flags(c); c->eflags = f; c->lf_op = LF_NONE; c->lf_cf = f & X86_CF;      /* (others need lf_cf themselves) */
    }
    return 0;
}
/* BT where the other flags are still wanted: bit k of a to the carry */
static uint32_t j86c_bt(x86cpu *c, uint32_t a, uint32_t b, uint32_t k)
{
    (void)b; a = a >> k & 1u;
    x86_get_flags(c);
    c->eflags = (c->eflags & ~X86_CF) | (a ? X86_CF : 0);
    return a;
}
static uint32_t j86c_shift(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { J86_COUNT(shift[(k & 7) | (k >> 8 == 32 ? 0 : k >> 8 == 16 ? 8 : 16)]); return shift(c, (int)(k & 7), a, b, (int)(k >> 8)); }
static uint32_t j86c_shd(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { return shld(c, a, b, k & 31, 32, (int)(k >> 8)); }
/* a product: flags as the interpreter leaves them. k: bit 0 signed */
static uint32_t j86c_mulfl(x86cpu *c, uint32_t lo, uint32_t hi, uint32_t k)
{
    int over = k & 1 ? hi != (uint32_t)((int32_t)lo >> 31) : hi != 0;
    lf_set(c, LF_LOGIC, 32, lo, 0, 0);
    set_arith(c, X86_CF | X86_OF, over ? (X86_CF | X86_OF) : 0);
    return 0;
}
/* 32-bit divisions whose dividend is the extended EAX: quotient; the caller computes the rest */
static uint32_t j86c_divu(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { (void)c; (void)k; return a / b; }
static uint32_t j86c_divs(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { (void)c; (void)k; return (uint32_t)((int32_t)a / (int32_t)b); }

/* the floating point instructions met most: no decoding. a: the operand's guest address, k: group or register */
#define J86F(n) static uint32_t j86f_##n(x86cpu *c, uint32_t a, uint32_t b, uint32_t k)
#define J86M() (c->cur_eip = c->eip)
static inline void j86_arith(double *d, double s, uint32_t op)
{
    double a = *d, r;
    switch (op) {
    case 0: r = a + s; break;
    case 1: r = a * s; break;
    case 4: r = a - s; break;
    case 5: r = s - a; break;
    case 6: r = a / s; break;
    default: r = s / a; break;
    }
    *d = r == r ? r : nanfix(r, a, s);
}
static void j86_fop(x86cpu *c, double v, uint32_t k) { if (k == 2 || k == 3) { fcompare(c, ST(0), v); if (k == 3) fpop(c); } else j86_arith(&ST(0), v, k); }
J86F(d8) { (void)b; J86M(); j86_fop(c, u2f(m_r32(c, a)), k); return 0; }
J86F(dc) { (void)b; J86M(); j86_fop(c, u2d(m_r64(c, a)), k); return 0; }
J86F(da) { (void)b; J86M(); j86_fop(c, (double)(int32_t)m_r32(c, a), k); return 0; }
J86F(fld4) { (void)b; J86M(); (void)k; fpush(c, u2f(m_r32(c, a))); return 0; }
J86F(fld8) { (void)b; J86M(); (void)k; fpush(c, u2d(m_r64(c, a))); return 0; }
J86F(fild4) { (void)b; J86M(); (void)k; fpush(c, (double)(int32_t)m_r32(c, a)); return 0; }
J86F(fst4) { (void)b; J86M(); m_w32(c, a, f2u((float)ST(0))); if (k & 1) fpop(c); return 0; }
J86F(fst8) { (void)b; J86M(); m_w64(c, a, d2u(ST(0))); if (k & 1) fpop(c); return 0; }
J86F(r_d8) { (void)a; j86_fop(c, ST(b), k); return 0; }
J86F(r_dc) { (void)a; j86_arith(&ST(b), ST(0), k & 7); if (k & 8) fpop(c); return 0; }        /* k with the direction already changed */
J86F(r_fld) { double v = ST(b); (void)a; (void)k; fpush(c, v); return 0; }
static uint32_t j86c_sahf(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { (void)b; (void)k; c->eflags = (x86_get_flags(c) & ~0xD5u) | (a >> 8 & 0xD5u); return 0; }
static uint32_t j86c_fsw(x86cpu *c, uint32_t a, uint32_t b, uint32_t k) { (void)a; (void)b; (void)k; return (c->fsw & ~0x3800u) | (uint32_t)X87_TOP(c); }
/* the floating point registers go round, until the top one is where a block expects it. The program does not see it */
#define j86_rotate x87_rotate                                    /* qrx86x87.h, see adapt.py */
J86F(r_fst) { (void)a; ST(b) = ST(0); if (k & 1) fpop(c); return 0; }
typedef uint32_t (*j86_fn)(x86cpu *, uint32_t, uint32_t, uint32_t);

/* ---------------------------------------------------------------- the ways in and out */
#ifdef __sh__
extern int j86_enter(uint8_t *code, x86cpu *c) __asm__("j86_enter");
extern uint8_t j86_x_exit[] __asm__("j86_exit"), j86_x_jump[] __asm__("j86_jump"), j86_x_unlinked[] __asm__("j86_unlinked"), j86_x_guess[] __asm__("j86_guess"), j86_x_exec[] __asm__("j86_exec"), j86_x_quit[] __asm__("j86_quit"),
    j86_x_call[] __asm__("j86_call"), j86_x_callm[] __asm__("j86_callm"), j86_x_ld1[] __asm__("j86_ld1"), j86_x_ld2[] __asm__("j86_ld2"), j86_x_ld4[] __asm__("j86_ld4"),
    j86_x_st1[] __asm__("j86_st1"), j86_x_st2[] __asm__("j86_st2"), j86_x_st4[] __asm__("j86_st4"), j86_x_rw1[] __asm__("j86_rw1"), j86_x_rw2[] __asm__("j86_rw2"), j86_x_rw4[] __asm__("j86_rw4"),
    j86_f_ld1[] __asm__("j86f_ld1"), j86_f_ld2[] __asm__("j86f_ld2"), j86_f_ld4[] __asm__("j86f_ld4"), j86_f_st1[] __asm__("j86f_st1"), j86_f_st2[] __asm__("j86f_st2"), j86_f_st4[] __asm__("j86f_st4"),
    j86_f_rw1[] __asm__("j86f_rw1"), j86_f_rw2[] __asm__("j86f_rw2"), j86_f_rw4[] __asm__("j86f_rw4"), j86_x_ftol[] __asm__("j86_ftol");
static uint32_t j86_fpscr;              /* as C has it */
/* What a floating point block has in registers and not in memory yet; sp: the stack of J86_SLOWF */
__attribute__((used)) void j86h_fpfix(uint32_t *sp)
{
    const uint32_t *w = (const uint32_t *)(uintptr_t)sp[13] + 4;
    x86cpu *c = (x86cpu *)(uintptr_t)sp[16];
    unsigned i;
    for (i = 0; i < 6; i++) {
        unsigned f = w[0] >> (8 + 4 * i) & 15;
        if (f & 8) { uint32_t *s = (uint32_t *)(void *)&c->st[f & 7]; s[0] = sp[12 - (2 * i + 1)]; s[1] = sp[12 - 2 * i]; }
    }
    c->top = (int)(w[0] & 7);
    c->ftw = (uint16_t)((c->ftw & ~w[1]) | w[1] >> 16);
}
__attribute__((used)) uint64_t j86h_ftol(uint32_t hi, uint32_t lo) { return (uint64_t)fto_int(NULL, u2d((uint64_t)hi << 32 | lo), 64, 1); }
#define J86_STR2(x) #x
#define J86_STR(x) J86_STR2(x)
#define J86_C(n) J86_STR(__USER_LABEL_PREFIX__) #n
/* a slow access: R0 the site, R4 the address, R2 the value; back with R2 (load) or R4 (rw), all else kept */
#define J86_SLOW(name, fn, before, after) \
    ".align 2\n" name ":\n sts.l pr,@-r15\n mov.l r3,@-r15\n mov.l r4,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov.l r2,@-r15\n mov.l r0,@-r15\n" \
    before " mov.l 1f,r1\n jsr @r1\n mov r0,r5\n tst r1,r1\n bf 3f\n bra j86_give\n nop\n3:" \
    " mov.l @r15+,r1\n mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r4\n mov.l @r15+,r3\n lds.l @r15+,pr\n" \
    " mov r6,r5\n add #84,r5\n mov.l @r5,r5\n rts\n " after "\n .align 2\n1: .long " J86_C(fn) "\n"
/* the same where floating point registers are in use: all of them stay */
#define J86_FSAVE " fmov.s fr0,@-r15\n fmov.s fr1,@-r15\n fmov.s fr2,@-r15\n fmov.s fr3,@-r15\n fmov.s fr4,@-r15\n fmov.s fr5,@-r15\n fmov.s fr6,@-r15\n fmov.s fr7,@-r15\n" \
    " fmov.s fr8,@-r15\n fmov.s fr9,@-r15\n fmov.s fr10,@-r15\n fmov.s fr11,@-r15\n sts.l fpscr,@-r15\n mov.l 4f,r1\n mov.l @r1,r1\n lds r1,fpscr\n"
#define J86_FBACK " lds.l @r15+,fpscr\n fmov.s @r15+,fr11\n fmov.s @r15+,fr10\n fmov.s @r15+,fr9\n fmov.s @r15+,fr8\n fmov.s @r15+,fr7\n fmov.s @r15+,fr6\n fmov.s @r15+,fr5\n fmov.s @r15+,fr4\n" \
    " fmov.s @r15+,fr3\n fmov.s @r15+,fr2\n fmov.s @r15+,fr1\n fmov.s @r15+,fr0\n"
#define J86_SLOWF(name, fn, before, after) \
    ".align 2\n" name ":\n sts.l pr,@-r15\n mov.l r3,@-r15\n mov.l r4,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov.l r2,@-r15\n mov.l r0,@-r15\n" J86_FSAVE \
    before " mov.l 1f,r1\n jsr @r1\n mov r0,r5\n tst r1,r1\n bf 3f\n bra j86_givef\n nop\n .align 2\n1: .long " J86_C(fn) "\n4: .long " J86_C(j86_fpscr) "\n3:" J86_FBACK \
    " mov.l @r15+,r1\n mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r4\n mov.l @r15+,r3\n lds.l @r15+,pr\n" \
    " mov r6,r5\n add #84,r5\n mov.l @r5,r5\n rts\n " after "\n"
__asm__(".text\n .align 2\n"
"j86_enter:\n mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l pr,@-r15\n"
" mov r5,r6\n mov.l @(0,r6),r8\n mov.l @(4,r6),r9\n mov.l @(8,r6),r10\n mov.l @(12,r6),r11\n mov.l @(16,r6),r12\n mov.l @(20,r6),r13\n mov.l @(24,r6),r14\n"
" mov.l @(28,r6),r7\n mov.l @(60,r6),r3\n mov r6,r5\n add #84,r5\n mov.l @r5,r5\n jmp @r4\n nop\n"
/* R1: the address to go on at */
"j86_exit:\n mov.l r1,@(32,r6)\n"
"j86_leave:\n mov.l r8,@(0,r6)\n mov.l r9,@(4,r6)\n mov.l r10,@(8,r6)\n mov.l r11,@(12,r6)\n mov.l r12,@(16,r6)\n mov.l r13,@(20,r6)\n mov.l r14,@(24,r6)\n mov.l r7,@(28,r6)\n"
"j86_out:\n mov.l r3,@(60,r6)\n lds.l @r15+,pr\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
/* R1: the target, looked up among the blocks met by such jumps */
" .align 2\nj86_jump:\n mov.w 1f,r0\n mov r1,r2\n and r1,r0\n mov r6,r2\n add #64,r2\n shll2 r0\n mov.l @r2,r2\n shll r0\n add r0,r2\n mov.l @r2+,r0\n cmp/eq r0,r1\n bf j86_exit\n mov.l @r2,r0\n jmp @r0\n nop\n"
"1: .word 1023\n"
/* R0: an exit; for an indirect jump the first target it meets becomes its own */
" .align 2\nj86_guess:\n mov.l @(12,r0),r2\n tst r2,r2\n bf j86_jump\n mov.l r1,@(12,r0)\nj86_unlinked:\n mov r6,r1\n add #72,r1\n mov.l r0,@r1\n bra j86_exit\n mov.l @(12,r0),r1\n"
/* the interpreter has to do the instruction: undo J86_SLOW's stack */
/* R1: the address of an instruction for the interpreter */
" .align 2\nj86_quit:\n mov r6,r0\n add #68,r0\n bra j86_exit\n mov.l r0,@r0\n"
" .align 2\nj86_give:\n mov.l @r15+,r0\n mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r4\n mov.l @r15+,r3\n add #4,r15\n"
" mov r6,r1\n add #68,r1\n mov.l r1,@r1\n bra j86_exit\n mov.l @(8,r0),r1\n"
/* R4: the address of an instruction for exec_one, R1: of the next one */
" .align 2\nj86_exec:\n mov.l r4,@(32,r6)\n mov.l r8,@(0,r6)\n mov.l r9,@(4,r6)\n mov.l r10,@(8,r6)\n mov.l r11,@(12,r6)\n mov.l r12,@(16,r6)\n mov.l r13,@(20,r6)\n mov.l r14,@(24,r6)\n mov.l r7,@(28,r6)\n"
" sts.l pr,@-r15\n mov.l r6,@-r15\n mov.l r3,@-r15\n mov.l 1f,r0\n mov r6,r4\n jsr @r0\n mov r1,r5\n"
" mov.l @r15+,r3\n mov.l @r15+,r6\n tst r0,r0\n lds.l @r15+,pr\n bt j86_out\n"
" mov.l @(0,r6),r8\n mov.l @(4,r6),r9\n mov.l @(8,r6),r10\n mov.l @(12,r6),r11\n mov.l @(16,r6),r12\n mov.l @(20,r6),r13\n mov.l @(24,r6),r14\n mov.l @(28,r6),r7\n mov r6,r5\n add #84,r5\n mov.l @r5,r5\n rts\n nop\n"
" .align 2\n1: .long " J86_C(j86h_exec) "\n"
/* fn R0 (cpu, R4, R2, R1); its result in R2. It may not look at the registers */
" .align 2\nj86_call:\n sts.l pr,@-r15\n mov.l r3,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov r4,r5\n mov r6,r4\n mov r2,r6\n jsr @r0\n mov r1,r7\n"
" mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r3\n lds.l @r15+,pr\n mov r6,r5\n add #84,r5\n mov.l @r5,r5\n rts\n mov r0,r2\n"
/* the same for a function that uses memory and so may never come back; the instruction's address is in @(32,R6) already */
" .align 2\nj86_callm:\n mov.l r8,@(0,r6)\n mov.l r9,@(4,r6)\n mov.l r10,@(8,r6)\n mov.l r11,@(12,r6)\n mov.l r12,@(16,r6)\n mov.l r13,@(20,r6)\n mov.l r14,@(24,r6)\n bra j86_call\n mov.l r7,@(28,r6)\n"
J86_SLOW("j86_ld1", j86h_ld1, "", "mov r0,r2")
J86_SLOW("j86_ld2", j86h_ld2, "", "mov r0,r2")
J86_SLOW("j86_ld4", j86h_ld4, "", "mov r0,r2")
J86_SLOW("j86_st1", j86h_st1, " mov r2,r7\n", "nop")
J86_SLOW("j86_st2", j86h_st2, " mov r2,r7\n", "nop")
J86_SLOW("j86_st4", j86h_st4, " mov r2,r7\n", "nop")
J86_SLOW("j86_rw1", j86h_rw, " mov #1,r7\n", "mov r0,r4")
J86_SLOW("j86_rw2", j86h_rw, " mov #2,r7\n", "mov r0,r4")
J86_SLOW("j86_rw4", j86h_rw, " mov #4,r7\n", "mov r0,r4")
/* the double R4:R2 -> the integer R1:R2 */
" .align 2\nj86_ftol:\n sts.l pr,@-r15\n mov.l r3,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n" J86_FSAVE " mov.l 1f,r1\n jsr @r1\n mov r2,r5\n" J86_FBACK
" mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r3\n lds.l @r15+,pr\n mov r6,r5\n add #84,r5\n mov.l @r5,r5\n rts\n mov r0,r2\n .align 2\n1: .long " J86_C(j86h_ftol) "\n4: .long " J86_C(j86_fpscr) "\n"
" .align 2\nj86_givef:\n mov.l 1f,r1\n jsr @r1\n mov r15,r4\n add #52,r15\n bra j86_give\n nop\n .align 2\n1: .long " J86_C(j86h_fpfix) "\n"
J86_SLOWF("j86f_ld1", j86h_ld1, "", "mov r0,r2")
J86_SLOWF("j86f_ld2", j86h_ld2, "", "mov r0,r2")
J86_SLOWF("j86f_ld4", j86h_ld4, "", "mov r0,r2")
J86_SLOWF("j86f_st1", j86h_st1, " mov r2,r7\n", "nop")
J86_SLOWF("j86f_st2", j86h_st2, " mov r2,r7\n", "nop")
J86_SLOWF("j86f_st4", j86h_st4, " mov r2,r7\n", "nop")
J86_SLOWF("j86f_rw1", j86h_rw, " mov #1,r7\n", "mov r0,r4")
J86_SLOWF("j86f_rw2", j86h_rw, " mov #2,r7\n", "mov r0,r4")
J86_SLOWF("j86f_rw4", j86h_rw, " mov #4,r7\n", "mov r0,r4")
);
#endif
#include "jit86dec.h"
static const uint8_t *j86_fetch(x86cpu *c, uint32_t a, uint8_t *buf);
/* the 4 bytes at a are about to change, in translated code: are they a whole constant of an instruction? */
static int j86_soften(x86cpu *c, uint32_t a, unsigned n)
{
    j86_state *j = c->j_state;
    j86_pref *r;
    j86_op o;
    uint8_t buf[16];
    const uint8_t *p;
    uint32_t i;
    unsigned h, k;
    if (j86_softslot(j, a)) return 0;
    for (r = j->page[a >> 12 & 255]; r; r = r->next) {
        if (r->b->eip == J86_DEAD || r->b->eip >= a + n || r->b->end <= a) continue;
        for (i = r->b->eip; i < a; i += o.len) {
            if (!(p = j86_fetch(c, i, buf))) return 0;
            j86_decode(p, i, &o);
            if (!o.len) return 0;
            if (i + o.len > a) {
                if ((!o.ipos || i + o.ipos != a || n != (o.ib ? 1u : 4u)) && (!o.dpos || i + o.dpos != a || n != 4)) return 0;
                h = (a ^ a >> 9) & (J86_SOFT - 1);
                for (k = 0; k < 3 && j->soft[(h + k) & (J86_SOFT - 1)].a; k++) {}
                j->soft[(h + k) & (J86_SOFT - 1)] = (j86_softw){ a, 0, (uint8_t)n, NULL };
                j->nsoft = 1;
                return 1;
            }
        }
        return 0;
    }
    return 0;
}
/* a new block holds soft words as something else than it did when they became soft: they no longer are */
static void j86_soft_other(x86cpu *c, j86_op *op, unsigned n)
{
    j86_state *j = c->j_state;
    uint32_t from = op[0].eip, to = op[n - 1].eip + op[n - 1].len;
    unsigned i, k;
    for (i = 0; i < J86_SOFT; i++) {
        j86_softw *w = &j->soft[i];
        if (w->a + w->n <= from || w->a >= to || !w->a || w->no) continue;
        for (k = 0; k < n; k++) if ((op[k].soft & 1 && op[k].eip + op[k].ipos == w->a) || (op[k].soft & 2 && op[k].eip + op[k].dpos == w->a)) break;
        if (k < n) continue;
        w->no = 1; w->l = NULL;
        j86_holds(c, w->a, w->n, 1);
        for (k = 0; k < n; k++) { if (op[k].eip + op[k].ipos == w->a) op[k].soft &= ~1; if (op[k].eip + op[k].dpos == w->a) op[k].soft &= ~2; }
    }
}
#include "jit86gen.h"
