/* 80386 instructions to SH-4 code, and the loop around it (see jit86.h) */
#define J86_MAX 40                      /* instructions of one block, */
#define J86_OPS 64                      /* and of a small loop, several times in a row */
#define S_SUBC(m, n) se(e, 0x300A | (n) << 8 | (m) << 4)
#define S_ADDC(m, n) se(e, 0x300E | (n) << 8 | (m) << 4)
#define S_DT(n) se(e, 0x4010 | (n) << 8)
enum { C_LD, C_ST = 3, C_RW = 6, C_QUIT = 9, C_EXIT, C_FTOP };
#define J86_EXITS 8
static const uint8_t j86_hr[8] = { 8, 9, 10, 11, 12, 13, 14, 7 };
/* Flags not stored: the operation can be told again from registers. lf < 0: none. Guest registers, J_NONE: not there
 * (then b is `val`, and the result or the first operand follows from the two others) */
#define J_MEMB 0xFE                     /* b came from memory and is in the cpu's lf_b */
typedef struct { int8_t lf; uint8_t z, a, b, r; uint32_t val; } j86_wr;
typedef struct { j86_wr f, c; int8_t tlf; uint8_t tz, ta, tb, tr; } j86_pend;  /* c: where the carry is from when f is INC or DEC; t: operands in SH-4 registers, for the next jump only */
typedef struct {
    se_t *e;
    x86cpu *c;
    j86_op op[J86_OPS + 1], *o;
    struct { uint8_t i, k; j86_op a, b; } half[8]; unsigned nhalf;  /* what j86_halves() changed */
    uint8_t live[J86_OPS + 1];          /* the flags wanted behind each instruction, */
    uint8_t out[J86_OPS + 1];           /* and where its jump goes */
    j86_pend pf, cold[SE_COLD];
    int later;                          /* the present instruction's flags wait */
    uint8_t pl, coldpl[SE_COLD];        /* not J_NONE: the low byte of this register (0-3) is in R2, and 0 in its place */
    uint8_t ev;                         /* flat memory: registers known to hold a multiple of 2 (al: of 4) */
    uint8_t two[J86_OPS + 1];           /* 1: done by a later instruction; 2: with two SHLDs before it */
    unsigned site[SE_COLD], nsite, ext[J86_EXITS], stub[J86_EXITS], at[J86_EXITS], exits, next, count, start;
    int fs, fsz;
    int cw;                             /* fs is LF_SUB, and it was j86_carryword() that stored it */                        /* the operation whose operands the CPU's lf_ fields hold, -1: not known */
    int bytesx;                         /* a constant of one byte is wanted with its sign */
    struct { uint32_t a; unsigned lit; int sx; } pat[24];       /* literals of soft words */
    unsigned npat;
    int flat;                           /* see jit86.h; what is known of the guest registers there: */
    uint8_t al, hi;                     /* bits: a multiple of 4; reg + low[reg] is behind the code */
    int32_t low[8];
    struct {                            /* jit86fpu.h */
        int on, t, tmem, pr, guess, no, ints;                   /* t: the depth now, tmem: what memory says */
        int8_t slot[6];                                         /* what DR0, 2, 4 ... hold: a place or -1 */
        unsigned dirty, tagm, tago, clock, used[6];
    } fp;
    uint8_t coldfp[SE_COLD];
    int8_t exttop[J86_EXITS];           /* the depth there, -1: not known */
    int t;                              /* the condition of the next instruction is in T: taken when T == t; -1: no */
} j86_gen;
#ifdef __sh__
static uint8_t *const j86_slow[18] = { j86_x_ld1, j86_x_ld2, j86_x_ld4, j86_x_st1, j86_x_st2, j86_x_st4, j86_x_rw1, j86_x_rw2, j86_x_rw4,
                                       j86_f_ld1, j86_f_ld2, j86_f_ld4, j86_f_st1, j86_f_st2, j86_f_st4, j86_f_rw1, j86_f_rw2, j86_f_rw4 };
static int fp_live(j86_gen *g);
static uint32_t fp_word(j86_gen *g);
static uint32_t j86c_ftop(x86cpu *c, uint32_t a, uint32_t b, uint32_t k);
#define J86_LIT(p) se_word(e, J86_HOST(p))
#define e (g->e)
/* the cold paths so far; inside: the hot path goes on behind them */
static void j86_pfstore(j86_gen *g, const j86_pend *p, unsigned tmp);
static void j86_join(j86_gen *g, unsigned n) { S_EXTUB(2, 2); S_OR(2, j86_hr[n]); }       /* (T stays) */
/* the way out through literal l, see j86_way */
static void j86_out(j86_gen *g, unsigned l)
{
    unsigned i;
    for (i = 0; i < g->exits; i++) if (g->ext[i] == l) g->at[i] = e->n;
    se_ldlit(e, l, 0); S_JMP(0); S_NOP();
}
static void j86_flush(j86_gen *g, int inside)
{
    unsigned i, over = 0;
    if (!e->nc) return;
    if (inside) { over = se_bra(e); S_NOP(); }
    for (i = 0; i < e->nc; i++) {
        se_cold *k = &e->cold[i];
        se_here(e, k->branch); if (k->branch2) se_here(e, k->branch2);
        if (g->coldpl[i] != J_NONE) j86_join(g, g->coldpl[i]);
        if (k->kind == C_EXIT) {
            j86_pfstore(g, &g->cold[i], 2);
            if (k->extra) S_ADDI(k->extra, 3);
            j86_out(g, k->site); continue;
        }
        j86_pfstore(g, &g->cold[i], 5);
        if (k->kind == C_FTOP) {                                /* the depth is not what it was */
            se_const(e, g->op[0].eip, 4); S_MOVI(k->extra, 2); se_ldlit(e, J86_LIT(j86c_ftop), 0); se_ldlit(e, J86_LIT(j86_x_call), 5); S_JSR(5); S_NOP();
            se_to(e, se_bra(e), k->back); S_NOP(); continue;
        }
        if (k->kind == C_QUIT) { se_ldlit(e, k->site, 1); se_ldlit(e, J86_LIT(j86_x_quit), 0); S_JMP(0); S_NOP(); continue; }
        se_mova(e, k->site); se_ldlit(e, J86_LIT(j86_slow[k->kind + (g->coldfp[i] ? 9 : 0)]), 1);
        if (k->kind >= C_ST && k->kind < C_RW && k->dst != 2) S_MOV(k->dst, 2);
        S_JSR(1); if (k->areg != 4) S_MOV(k->areg, 4); else S_NOP();
        if (g->coldpl[i] != J_NONE) {
            unsigned h = j86_hr[g->coldpl[i]];
            if (k->kind < C_ST && k->dst != 2) S_MOV(2, k->dst);
            if (k->relit) se_ldlit(e, k->relit - 1u, 4);
            S_MOV(h, 2); S_SHLR8(h); S_SHLL8(h); se_to(e, se_bra(e), k->back); S_NOP();
            continue;
        }
        if (k->relit) se_ldlit(e, k->relit - 1u, 4);
        se_to(e, se_bra(e), k->back); if (k->kind < C_ST && k->dst != 2) S_MOV(2, k->dst); else S_NOP();
    }
    e->nc = 0;
    if (inside) se_here(e, over);
}
static void j86_room(j86_gen *g)
{
    unsigned i, at = e->n + 2;
    for (i = 0; i < e->nc; i++) {
        if (at - e->cold[i].branch > 98) { j86_flush(g, 1); return; }
        at += (e->cold[i].kind == C_FTOP ? 16 : 8) + (g->coldpl[i] == J_NONE ? 0 : e->cold[i].kind == C_EXIT ? 2 : 7) + (g->cold[i].f.lf >= 0 ? 12 : 0) + (g->cold[i].c.lf >= 0 ? 6 : 0) + (g->cold[i].tlf >= 0 ? 7 : 0);
    }
}
static se_cold *j86_cold(j86_gen *g, unsigned kind, unsigned areg, unsigned dst, unsigned site)
{
    se_cold *k = &e->cold[e->nc < SE_COLD - 1 ? e->nc++ : (e->bad = 1, 0)];
    k->kind = (uint8_t)kind; k->areg = (uint8_t)areg; k->dst = (uint8_t)dst; k->site = (uint16_t)site; k->back = 0; k->relit = 0;
    g->coldfp[k - e->cold] = (uint8_t)fp_live(g);
    g->cold[k - e->cold] = g->pf; g->coldpl[k - e->cold] = g->pl; if (kind != C_EXIT) g->cold[k - e->cold].tlf = -1;
    k->branch2 = 0; k->branch = (uint16_t)se_br(e, 0);
    return k;
}
/* the test of an access; leaves the page's distance in R0 */
static se_cold *j86_check(j86_gen *g, unsigned kind, unsigned z, unsigned areg, unsigned dst)
{
    unsigned s;
    se_cold *k;
    j86_room(g);
    s = se_own(e, J86_NOPAGE); se_own(e, 0); se_own(e, g->o->eip); se_own(e, 0);
    if (fp_live(g)) { se_own(e, fp_word(g)); se_own(e, g->fp.tagm | g->fp.tago << 16); }
    if (g->nsite < SE_COLD) g->site[g->nsite++] = s; else e->bad = 1;
    se_ldlit(e, s, 1);
    if (z == 2) { se_ldlit(e, s + 1, 0); S_XOR(areg, 1); S_TST(5, 1); k = j86_cold(g, kind + z, areg, dst, s); }
    else { se_ldlit(e, se_word(e, z ? 0xFFFFF001u : 0xFFFFF000u), 0); S_XOR(areg, 1); S_TST(0, 1); k = j86_cold(g, kind + z, areg, dst, s); se_ldlit(e, s + 1, 0); }
    return k;
}
static void j86_load(j86_gen *g, unsigned z, unsigned areg, unsigned dst) { se_cold *k = j86_check(g, C_LD, z, areg, dst); S_LDX(z, areg, dst); k->back = (uint16_t)e->n; }
static void j86_store(j86_gen *g, unsigned z, unsigned areg, unsigned val) { se_cold *k = j86_check(g, C_ST, z, areg, val); S_STX(z, val, areg); k->back = (uint16_t)e->n; }
static void j86_rw(j86_gen *g, unsigned z, unsigned areg)       /* the host address -> R4 */
{ se_cold *k = j86_check(g, C_RW, z, areg, 2); if (areg != 4) S_MOV(areg, 4); S_ADD(0, 4); k->back = (uint16_t)e->n; }
/* a word of the instruction to r. One the program changes has a literal of its own, which j86h_st4 changes with it */
static void j86_word(j86_gen *g, const j86_op *o, unsigned which, uint32_t v, unsigned r)
{
    unsigned l;
    if (!(o->soft & which)) { se_const(e, v, r); return; }
    l = se_own(e, v);
    se_ldlit(e, l, r);
    if (g->npat >= 24) { e->bad = 1; return; }
    g->pat[g->npat].sx = o->z == 2 || g->bytesx;
    g->pat[g->npat].a = o->eip + (which == 1 ? o->ipos : o->dpos); g->pat[g->npat++].lit = l;
}
/* the operand's address: in the register returned, R4 or that of a guest register */
static unsigned j86_ea(j86_gen *g, const j86_op *o)
{
    if (o->base != J_NONE && o->idx == J_NONE && !o->disp && !(o->soft & 2) && o->seg == J_NONE) return j86_hr[o->base];
    if (o->idx != J_NONE) {
        S_MOV(j86_hr[o->idx], 4);
        if (o->sh & 2) S_SHLL2(4);
        if (o->sh & 1) S_SHLL(4);
        if (o->base != J_NONE) S_ADD(j86_hr[o->base], 4);
        if (o->soft & 2) { j86_word(g, o, 2, o->disp, 0); S_ADD(0, 4); } else se_addc(e, o->disp, 4, 0);
    } else if (o->base != J_NONE) {
        if (o->disp + 256u < 510u && !(o->soft & 2)) { S_MOV(j86_hr[o->base], 4); se_addc(e, o->disp, 4, 0); }
        else { j86_word(g, o, 2, o->disp, 4); S_ADD(j86_hr[o->base], 4); }
    } else j86_word(g, o, 2, o->disp, 4);
    if (o->seg != J_NONE) { S_MOVI((offsetof(x86cpu, sbase) + 4u * o->seg) >> 2, 0); S_SHLL2(0); S_LDX(2, 6, 0); S_ADD(0, 4); }
    return 4;
}
_Static_assert(offsetof(x86cpu, sbase) + 24 < 508, "too far for the code above");
static void j86_ext(j86_gen *g, unsigned z, int sx, unsigned r)
{ if (z == 0) { if (sx) S_EXTSB(r, r); else S_EXTUB(r, r); } else if (z == 1) { if (sx) S_EXTSW(r, r); else S_EXTUW(r, r); } }
/* guest register n of size z; a long is used in its place, others extended in tmp */
static unsigned j86_reg(j86_gen *g, unsigned n, unsigned z, int sx, unsigned tmp)
{
    if (z == 2) return j86_hr[n];
    if (z == 1) { if (sx) S_EXTSW(j86_hr[n], tmp); else S_EXTUW(j86_hr[n], tmp); return tmp; }
    if (n < 4) { if (sx) S_EXTSB(j86_hr[n], tmp); else S_EXTUB(j86_hr[n], tmp); return tmp; }
    S_SWAPB(j86_hr[n - 4], tmp);
    if (sx) S_EXTSB(tmp, tmp); else S_EXTUB(tmp, tmp);
    return tmp;
}
/* the low part of src to a guest register; src is lost for bytes and words. T stays */
static void j86_set(j86_gen *g, unsigned n, unsigned z, unsigned src)
{
    unsigned h = j86_hr[z ? n : n & 3];
    if (z == 2) { if (src != h) S_MOV(src, h); return; }
    if (n >= 4 && !z) S_SWAPB(h, h);
    S_XOR(h, src); if (z) S_EXTUW(src, src); else S_EXTUB(src, src); S_XOR(src, h);             /* only the bits that differ */
    if (z) return;
    if (n >= 4) S_SWAPB(h, h);
}
static uint32_t j86_imm(const j86_op *o, int sx)
{ return o->z == 2 ? o->val : o->z ? (sx ? (uint32_t)(int32_t)(int16_t)o->val : o->val & 0xFFFF) : (sx ? (uint32_t)(int32_t)(int8_t)o->val : o->val & 0xFF); }
/* ---- memory. How the operand is reached: R itself, R0 + R, or d + R */
typedef struct { uint8_t m, r, d; } j86_way1;
static int j86_dispok(const j86_op *o, uint32_t mask) { return !(o->soft & 2) && !(o->disp & mask); }
/* is the address known to be a multiple of 4? */
static int j86_even(j86_gen *g, const j86_op *o)
{
    if (o->seg != J_NONE || !j86_dispok(o, 3)) return 0;
    if (o->idx != J_NONE && o->sh < 2 && !(g->al >> o->idx & 1)) return 0;
    return o->base == J_NONE || (g->al >> o->base & 1);
}
/* flat memory: the tests an access needs, and the way to it. dst as in j86_cold; whole: the address in one register */
static int j86_even2(j86_gen *g, const j86_op *o)               /* of 2? */
{
    unsigned v = g->ev | g->al;
    return o->seg == J_NONE && j86_dispok(o, 1) && (o->idx == J_NONE || o->sh || (v >> o->idx & 1)) && (o->base == J_NONE || (v >> o->base & 1));
}
static j86_way1 j86_flatway(j86_gen *g, const j86_op *o, unsigned kind, unsigned z, unsigned dst, se_cold **cold, int whole)
{
    int st = kind != C_LD, sure, one = o->idx == J_NONE && o->seg == J_NONE && o->base != J_NONE && !(o->soft & 2), al, lim = 0;
    j86_way1 w = { 0, 4, 0 };
    al = z && !(z == 2 ? j86_even(g, o) : j86_even2(g, o));
    if (st) {
        lim = 1;
        if (one && (o->base == X86_ESP || ((g->hi >> o->base & 1) && (int32_t)o->disp >= g->low[o->base]))) lim = 0;
        if (o->idx == J_NONE && o->base == J_NONE && o->seg == J_NONE && !(o->soft & 2) && o->disp >= g->c->j_r5) lim = 0;
    }
    *cold = NULL;
    if (al || lim) {
        unsigned r, b2 = 0, s, h = J86_ODDBIT(g->o->eip);
        se_cold *k;
        sure = one && al && !(o->disp & (z == 2 ? 3 : 1)) && !(g->c->j_state->odd[h >> 5] >> (h & 31) & 1);
        j86_room(g);
        r = j86_ea(g, o);
        if (kind == C_RW && r != 4) { S_MOV(r, 4); r = 4; }
        if (al) { S_MOV(r, 0); S_TSTI(z == 2 ? 3 : 1); if (lim) b2 = se_br(e, 0); }
        if (lim) S_CMPHS(5, r);
        if (fp_live(g)) { s = se_own(e, g->o->eip); se_own(e, sure ? J86_HOST(J86_SURE) : 0); se_own(e, fp_word(g)); se_own(e, g->fp.tagm | g->fp.tago << 16); }
        else if (al) { s = se_own(e, g->o->eip); se_own(e, sure ? J86_HOST(J86_SURE) : 0); }
        else s = se_word(e, g->o->eip);
        *cold = k = j86_cold(g, kind + z, r, dst, s - 2);
        k->branch2 = (uint16_t)b2;
        if (one) {
            if (sure && z == 2) g->al |= 1u << o->base;
            if (sure) g->ev |= 1u << o->base;
            if (lim && (int32_t)o->disp > -4096 && (int32_t)o->disp < 0x100000) { g->hi |= 1u << o->base; g->low[o->base] = (int32_t)o->disp; }
        }
        w.r = (uint8_t)r;
        return w;
    }
    if (o->seg != J_NONE || (o->base == J_NONE && o->idx == J_NONE) || (one && !o->disp)) { w.r = (uint8_t)j86_ea(g, o); return w; }
    if (one && z == 2 && o->disp <= 60) { w.m = 2; w.r = j86_hr[o->base]; w.d = (uint8_t)o->disp; return w; }
    if (whole) { w.r = (uint8_t)j86_ea(g, o); return w; }
    w.m = 1;
    if (o->idx == J_NONE) { j86_word(g, o, 2, o->disp, 0); w.r = j86_hr[o->base]; return w; }
    S_MOV(j86_hr[o->idx], 0);
    if (o->sh & 2) S_SHLL2(0);
    if (o->sh & 1) S_SHLL(0);
    if (o->base == J_NONE) { j86_word(g, o, 2, o->disp, 1); w.r = 1; return w; }
    if (o->soft & 2) { j86_word(g, o, 2, o->disp, 1); S_ADD(1, 0); } else se_addc(e, o->disp, 0, 1);
    w.r = j86_hr[o->base];
    return w;
}
static void j86_get(j86_gen *g, unsigned z, j86_way1 w, unsigned dst)
{ if (w.m == 2) S_LDL(w.r, w.d, dst); else if (w.m) S_LDX(z, w.r, dst); else S_LD(z, w.r, dst); }
static void j86_put(j86_gen *g, unsigned z, unsigned val, j86_way1 w)
{ if (w.m == 2) S_STL(val, w.d, w.r); else if (w.m) S_STX(z, val, w.r); else S_ST(z, val, w.r); }
static void j86_loado(j86_gen *g, unsigned z, const j86_op *o, unsigned dst)
{
    se_cold *k;
    j86_way1 w;
    if (!g->flat) { j86_load(g, z, j86_ea(g, o), dst); return; }
    w = j86_flatway(g, o, C_LD, z, dst, &k, 0); j86_get(g, z, w, dst);
    if (k) k->back = (uint16_t)e->n;
}
static void j86_storeo(j86_gen *g, unsigned z, const j86_op *o, unsigned val)
{
    se_cold *k;
    j86_way1 w;
    if (!g->flat) { j86_store(g, z, j86_ea(g, o), val); return; }
    w = j86_flatway(g, o, C_ST, z, val, &k, 0); j86_put(g, z, val, w);
    if (k) k->back = (uint16_t)e->n;
}
/* for a read and a write: where */
static j86_way1 j86_rwo(j86_gen *g, unsigned z, const j86_op *o)
{
    se_cold *k;
    j86_way1 w = { 0, 4, 0 };
    if (!g->flat) { j86_rw(g, z, j86_ea(g, o)); return w; }
    w = j86_flatway(g, o, C_RW, z, 2, &k, 1);
    if (k) k->back = (uint16_t)e->n;
    return w;
}
/* flat memory: what is known of the registers behind instruction o */
static void j86_learn(j86_gen *g, const j86_op *o)
{
    unsigned d, s;
    int32_t v = (int32_t)o->val;
    switch (o->k) {
    case J_NOP: case J_BT: case J_TEST: case J_PUSH: case J_PUSHA: case J_JCC: case J_SAHF: case J_FPM: case J_FPR: return;
    case J_ALU: if (o->alu == 7) return;
        /* fall through */
    case J_MOV:
        if (o->rm == J_NONE && !o->dir) return;
        d = o->dir ? o->reg : o->rm; s = o->dir ? o->rm : o->reg;
        if (o->z == 2 && o->k == J_MOV && o->rm != J_NONE && !o->imm) {
            if (d == s) return;
            g->al = (uint8_t)((g->al & ~(1u << d)) | (g->al >> s & 1) << d);
            g->hi = (uint8_t)((g->hi & ~(1u << d)) | (g->hi >> s & 1) << d); g->low[d] = g->low[s];
            if (s == X86_ESP) { g->hi |= 1u << d; g->low[d] = 0; }
            return;
        }
        if (o->z == 2 && o->imm && !(o->soft & 1)) {
            if (o->k == J_MOV) { g->hi &= ~(1u << d); g->al = (uint8_t)((g->al & ~(1u << d)) | (!(v & 3)) << d); if (o->val >= g->c->j_r5) { g->hi |= 1u << d; g->low[d] = 0; } return; }
            if (o->alu == 0 || o->alu == 5) {
                if (v & 3) g->al &= ~(1u << d);
                if (o->alu) v = -v;
                g->low[d] -= v;
                if (v < -65536 || v > 65536 || g->low[d] < -0x100000 || g->low[d] > 0x100000) g->hi &= ~(1u << d);
                if (d == X86_ESP) g->al |= 1u << d;
                return;
            }
            if (o->alu == 4 && !(v & 3)) { g->al |= 1u << d; g->hi &= ~(1u << d); return; }
        }
        break;
    case J_LEA: d = o->reg;
        if (o->idx == J_NONE && o->base != J_NONE && !(o->soft & 2) && (int32_t)o->disp > -65536 && (int32_t)o->disp < 65536) {
            s = o->base; v = (int32_t)o->disp;
            g->al = (uint8_t)((g->al & ~(1u << d)) | ((g->al >> s & 1) && !(v & 3)) << d);
            g->hi = (uint8_t)((g->hi & ~(1u << d)) | (g->hi >> s & 1) << d); g->low[d] = g->low[s] - v;
            return;
        }
        break;
    case J_INC: if (o->rm == J_NONE) return; d = o->rm; if (o->z == 2) { g->al &= ~(1u << d); g->low[d] += o->alu ? 1 : -1; return; } break;
    case J_POP: if (o->rm == J_NONE) return; d = o->rm; break;
    case J_SH: if (o->rm == J_NONE) return;
        /* fall through */
    case J_SHD: case J_NOT: case J_NEG: case J_BSWAP: if (o->rm == J_NONE) return; d = o->rm; break;
    case J_SETCC: if (o->rm == J_NONE) return; d = o->rm; o = &(j86_op){ .k = J_MOV, .z = 0 }; break;
    case J_MOVX: case J_IMUL: case J_CMOV: d = o->reg; break;
    default: g->al = 1u << X86_ESP; g->hi = 0; return;
    }
    if (o->z == 0 && (o->k == J_ALU || o->k == J_MOV || o->k == J_INC || o->k == J_SH)) d &= 3;
    if (d == X86_ESP) return;
    g->al &= ~(1u << d); g->hi &= ~(1u << d);
    if (o->k == J_SH && o->z == 2 && o->imm && o->alu == 4 && o->val >= 2) g->al |= 1u << d;
}
/* flat memory: may instruction o leave ESP not aligned? 1: yes; 2: it is as aligned as EBP or the register rm */
static int j86_espsafe(const j86_op *o)
{
    switch (o->k) {
    case J_ALU: if (o->alu == 7 || !o->z || (o->dir ? o->reg : o->rm) != X86_ESP || (o->rm == J_NONE && !o->dir)) return 0; return !(o->imm && o->z == 2 && !(o->val & 3) && !(o->soft & 1));
    case J_MOV: if (!o->z || (o->dir ? o->reg : o->rm) != X86_ESP) return 0; return o->z == 2 && o->rm != J_NONE && !o->imm ? 2 : 1;
    case J_LEA: if (o->reg != X86_ESP) return 0; return o->idx != J_NONE || o->base == J_NONE || !j86_dispok(o, 3) ? 1 : o->base == X86_ESP ? 0 : 1;
    case J_LEAVE: return 2;
    case J_INC: case J_SH: return o->rm == X86_ESP && o->z;
    case J_SHD: case J_NOT: case J_NEG: case J_BSWAP: return o->rm == X86_ESP;
    case J_XCHG: return o->rm == X86_ESP || o->reg == X86_ESP;
    case J_MOVX: case J_IMUL: case J_CMOV: return o->reg == X86_ESP;
    }
    return 0;
}
/* calls fn(cpu, R4, R2, k); the result is in R2 */
static void j86_callc(j86_gen *g, j86_fn fn, uint32_t k, int mem)
{
    se_const(e, k, 1);
    if (mem) { se_const(e, g->o->eip, 0); S_STL(0, 32, 6); }
    se_ldlit(e, J86_LIT(fn), 0); se_ldlit(e, J86_LIT(mem ? j86_x_callm : j86_x_call), 5);
    S_JSR(5); S_NOP();
}

/* ---- flags */
static int j86_signed(unsigned cc) { return cc >= 12 || cc == 8 || cc == 9; }
/* can the condition be had from the operation's operands (ab) or result alone (r)? */
static unsigned j86_tz = 2;                 /* the size of the operation asked about */
static int j86_fusable(int lf, unsigned cc, int *ab)
{
    *ab = 0;
    if ((lf == LF_INC || lf == LF_DEC) && cc >= 12) return j86_tz == 2;
    if (cc < 2 || cc == 10 || cc == 11) return 0;
    if (cc == 4 || cc == 5 || cc == 8 || cc == 9) { *ab = lf == LF_SUB && cc < 8; return 1; }
    if (lf == LF_SUB) { *ab = 1; return 1; }
    if (lf == LF_ADD) { *ab = 1; return cc < 4; }
    if (lf == LF_LOGIC) return cc > 3;
    return 0;
}
/* T from operands A and B or the result R, all extended the right way (r < 0: not there); how T is to be read */
static int j86_test(j86_gen *g, int lf, unsigned cc, int A, int B, int R)
{
    int neg = cc & 1;
    if (cc == 8 || cc == 9) { S_CMPPZ(R); return neg; }
    if (lf == LF_SUB) {
        switch (cc >> 1) {
        case 1: S_CMPHI(A, B); return !neg;             /* B > A */
        case 2: S_CMPEQ(B, A); return !neg;
        case 3: S_CMPHS(A, B); return !neg;             /* B >= A */
        case 6: S_CMPGT(A, B); return !neg;
        default: S_CMPGE(A, B); return !neg;
        }
    }
    if (cc >= 12 && (lf == LF_INC || lf == LF_DEC)) {           /* signed: about the value before, in R1 */
        S_MOV(R, 1); S_ADDI(lf == LF_DEC ? 1 : -1, 1);
        if (lf == LF_DEC) { if (cc >= 14) S_SHAR(1); S_CMPPL(1); return neg; }      /* a > 1, a > 0 */
        if (cc >= 14) { S_CMPPZ(1); return neg; }               /* a >= 0 */
        S_NOT(1, 1); S_CMPPL(1); return !neg;                   /* a < -1 */
    }
    if (lf == LF_ADD && cc < 4) { S_CMPHI(R, A); return !neg; }         /* A > R */
    if (cc >= 14) { S_CMPPL(R); return neg; }
    if (cc >= 12) { S_CMPPZ(R); return neg; }
    S_TST(R, R);
    return !neg;
}
/* The flags of an operation. next: its condition is wanted in T; keep: store them. R may be extended here.
 * R0 is used last (its value is needed until then) and must be free after the caller's `mid` work. */
typedef struct { int lf, keep, fuse, later, tmp; unsigned cc; } j86_want;
static int j86_later(j86_gen *g, unsigned i);
static j86_want j86_wants(j86_gen *g, int lf)
{
    j86_want w;
    unsigned i = (unsigned)(g->o - g->op);
    const j86_op *x = &g->op[i + 1];
    int ab;
    j86_tz = g->op[i].z;
    w.lf = lf; w.fuse = 0; w.cc = 0; w.later = w.tmp = 0; w.keep = g->live[i] != 0;
    if (w.keep && i + 1 < g->next && (x->k == J_JCC || ((x->k == J_SETCC || x->k == J_CMOV) && x->rm != J_NONE)) && j86_fusable(lf, x->cc, &ab)) {
        w.fuse = 1; w.cc = x->cc;
        w.keep = ((g->live[i + 1] | (x->k == J_JCC ? g->out[i + 1] : 0)) & g->op[i].fw) != 0;
    }
    else if (w.keep && i + 1 < g->next && x->k == J_ALU && (x->alu == 2 || x->alu == 3) && x->rm != J_NONE && (lf == LF_ADD || lf == LF_SUB)) { w.fuse = 1; w.cc = 2; w.keep = 0; }  /* the carry goes on in T */
    if (w.keep && j86_later(g, i)) { w.keep = 0; w.later = g->later = 1; }
    else if (w.keep && w.fuse && x->k == J_JCC && !(g->live[i + 1] & g->op[i].fw) && (lf == LF_SUB || lf == LF_LOGIC) && (g->op[i].k == J_TEST || g->op[i].alu == 7)) { w.keep = 0; w.tmp = 1; }
    return w;
}
static int j86_needs_ab(const j86_want *w) { int ab = 0; if (w->fuse) j86_fusable(w->lf, w->cc, &ab); return ab || ((w->keep || w->tmp) && w->lf != LF_LOGIC && w->lf != LF_INC && w->lf != LF_DEC); }
static int j86_needs_r(const j86_want *w) { int ab = 0; if (w->keep || w->tmp) return 1; if (w->fuse) j86_fusable(w->lf, w->cc, &ab); return w->fuse && (!ab || w->lf == LF_ADD); }
static void j86_flags1(j86_gen *g, const j86_want *w, unsigned z, int A, int B, int R)
{
    if (w->keep) {
        if (A >= 0) S_STL(A, 48, 6);
        if (B >= 0) S_STL(B, 52, 6);
    }
    if (z < 2 && R >= 0 && w->fuse) j86_ext(g, z, j86_signed(w->cc), (unsigned)R);
    if (w->fuse) g->t = j86_test(g, w->lf, w->cc, A, B, R);
    if (w->tmp) { g->pf.tlf = (int8_t)w->lf; g->pf.tz = (uint8_t)z; g->pf.ta = A < 0 ? J_NONE : (uint8_t)A; g->pf.tb = B < 0 ? J_NONE : (uint8_t)B; g->pf.tr = (uint8_t)R; }
    if (w->keep) {
        if (z == 2) S_STL(R, 44, 6);
        else { if (z) S_EXTUW(R, 1); else S_EXTUB(R, 1); S_STL(1, 44, 6); }
    }
}
static void j86_flags2(j86_gen *g, const j86_want *w, unsigned z)       /* uses R0 */
{
    if (w->keep) { se_const(e, (uint32_t)w->lf | (8u << z) << 16, 0); S_STL(0, 40, 6); g->fs = w->lf; g->fsz = (int)z; g->cw = 0; }
    else g->fs = -1;
}
/* Only the carry is wanted, now in T: kept as the flags of 0 - carry. One store in a row of ADCs. Uses R0 */
static void j86_carryword(j86_gen *g)
{
    S_MOVT(0); S_STL(0, 52, 6);
    if (g->fs != LF_SUB || !g->cw) { S_MOVI(0, 0); S_STL(0, 48, 6); se_const(e, (uint32_t)LF_SUB | 32u << 16, 0); S_STL(0, 40, 6); }
    g->fs = LF_SUB; g->fsz = 2; g->cw = 1;
}
/* ---- flags told later */
static uint32_t j86_imm(const j86_op *o, int sx);
static unsigned j86_reg(j86_gen *g, unsigned n, unsigned z, int sx, unsigned tmp);
static const j86_wr j86_nowr = { -1, 0, J_NONE, J_NONE, J_NONE, 0 };
/* the flags of o as an operation on registers; 0: that cannot be */
static int j86_writer(const j86_op *o, j86_wr *w)
{
    unsigned d, s;
    *w = j86_nowr; w->z = o->z;
    if (o->soft & 1) return 0;
    if (o->k == J_INC) { if (o->rm == J_NONE || o->z != 2) return 0; w->lf = o->alu ? LF_DEC : LF_INC; w->r = o->rm; return 1; }
    if (o->k == J_TEST) {
        if (o->rm == J_NONE) return 0;
        w->lf = LF_LOGIC;
        if (!o->imm && o->reg == o->rm) { w->r = o->rm; return 1; }
        w->a = o->rm; if (o->imm) w->val = o->val; else w->b = o->reg;
        return 1;
    }
    if (o->k != J_ALU || o->alu == 2 || o->alu == 3) return 0;
    d = o->dir ? o->reg : o->rm; s = o->dir ? o->rm : o->reg;
    if (o->alu == 1 || o->alu == 4 || o->alu == 6) { if (d == J_NONE) return 0; w->lf = LF_LOGIC; w->r = (uint8_t)d; return 1; }
    if (o->rm == J_NONE) { if (!o->dir || o->z != 2) return 0; s = J_MEMB; }
    w->lf = o->alu ? LF_SUB : LF_ADD;
    if (o->imm) w->val = o->val; else w->b = (uint8_t)s;
    if (o->alu == 7) { w->a = (uint8_t)d; return 1; }
    w->r = (uint8_t)d;
    return o->z == 2 && (o->imm || s != d);
}
static unsigned j86_wregs(const j86_wr *w)
{
    unsigned m = w->z ? 7 : 3;
    return w->lf < 0 ? 0 : (w->a != J_NONE ? 1u << (w->a & m) : 0) | (w->b < J_MEMB ? 1u << (w->b & m) : 0) | (w->r != J_NONE ? 1u << (w->r & m) : 0);
}
/* the registers o changes */
static unsigned j86_writes(const j86_op *o)
{
    unsigned m = o->z ? 7 : 3;
    switch (o->k) {
    case J_NOP: case J_BT: case J_TEST: case J_JCC: return 0;
    case J_PUSH: case J_PUSHA: return 1u << X86_ESP;
    case J_POP: return 1u << X86_ESP | (o->rm == J_NONE ? 0 : 1u << o->rm);
    case J_LEAVE: return 1u << X86_ESP | 1u << X86_EBP;
    case J_ALU: if (o->alu == 7) return 0;
        /* fall through */
    case J_MOV: if (o->dir) return 1u << (o->reg & m); return o->rm == J_NONE ? 0 : 1u << (o->rm & m);
    case J_MOVX: case J_LEA: case J_IMUL: case J_CMOV: return 1u << o->reg;
    case J_SETCC: return o->rm == J_NONE ? 0 : 1u << (o->rm & 3);
    case J_INC: case J_SH: return o->rm == J_NONE ? 0 : 1u << (o->rm & m);
    case J_SHD: case J_NOT: case J_NEG: case J_BSWAP: return o->rm == J_NONE ? 0 : 1u << o->rm;
    case J_XCHG: return 1u << o->rm | 1u << o->reg;
    case J_CDQ: return 1u << X86_EDX;
    case J_CWDE: return 1u << X86_EAX;
    }
    return 0xFF;
}
static void j86_learn2(j86_gen *g, const j86_op *o)
{
    unsigned was = g->ev | g->al, d = o->dir ? o->reg : o->rm, s = o->dir ? o->rm : o->reg, on = 0;
    int whole = o->z == 2 && !(o->soft & 1);
    if (o->k == J_MOV && whole && o->rm != J_NONE) on = o->imm ? !(o->val & 1) : was >> s & 1;
    else if (o->k == J_ALU && whole && (o->alu == 0 || o->alu == 5) && (o->imm ? d != J_NONE : o->rm != J_NONE)) on = (was >> d & 1) && (o->imm ? !(o->val & 1) : was >> s & 1);
    else if (o->k == J_ALU && whole && o->alu == 4 && o->imm && d != J_NONE) on = !(o->val & 1) || (was >> d & 1);
    else if (o->k == J_LEA && !(o->soft & 2)) { d = o->reg; on = !(o->disp & 1) && (o->base == J_NONE || (was >> o->base & 1)) && (o->idx == J_NONE || o->sh || (was >> o->idx & 1)); }
    else if (o->k == J_SH && whole && o->imm && o->rm != J_NONE && (o->alu == 4 || o->alu == 6)) { d = o->rm; on = 1; }
    g->ev = (uint8_t)(was & ~j86_writes(o));
    if (on) g->ev |= (uint8_t)(1u << d);
}
/* Can the flags of instruction i wait? Its registers must stay until every place that may want them. */
static int j86_later(j86_gen *g, unsigned i)
{
    j86_wr w;
    unsigned k, regs, mine = g->op[i].fw;
    int ab;
    if (!j86_writer(&g->op[i], &w)) return 0;
    j86_tz = w.z;
    regs = j86_wregs(&w);
    if (g->op[i].k == J_INC && (g->live[i] & JF_C)) {
        const j86_wr *c = g->pf.f.lf == LF_INC || g->pf.f.lf == LF_DEC ? &g->pf.c : &g->pf.f;
        if (c->lf < 0 || (j86_wregs(c) & 1u << w.r)) return 0;
        regs |= j86_wregs(c); mine = JF_ALL;
    }
    for (k = i + 1; k < g->next; k++) {
        const j86_op *o = &g->op[k];
        if (!(g->live[k - 1] & mine)) return 1;
        if (o->k == J_JCC || o->k == J_SETCC || o->k == J_CMOV) {
            if (!j86_fusable(w.lf, o->cc, &ab)) return 0;
            if (o->k == J_JCC && k == g->next - 1) return 1;
        } else if (o->fr & mine) return 0;
        if (o->fw == JF_ALL || o->k == J_INC) return 1;
        if (j86_writes(o) & regs) return 0;
    }
    return 0;
}
/* the operands of w: B in tmp or its place; sx: extended with the sign */
static unsigned j86_wb(j86_gen *g, const j86_wr *w, int sx, unsigned tmp)
{
    if (w->b == J_MEMB) { S_LDL(6, 52, tmp); return tmp; }
    if (w->b != J_NONE) return j86_reg(g, w->b, w->z, sx, tmp);
    se_const(e, w->z == 2 ? w->val : w->z ? (sx ? (uint32_t)(int32_t)(int16_t)w->val : w->val & 0xFFFF) : (sx ? (uint32_t)(int32_t)(int8_t)w->val : w->val & 0xFF), tmp);
    return tmp;
}
static unsigned j86_wa(j86_gen *g, const j86_wr *w, unsigned B, int sx, unsigned tmp)
{
    if (w->a != J_NONE) return j86_reg(g, w->a, w->z, sx, tmp);
    S_MOV(j86_hr[w->r], tmp);                                   /* (long only) */
    if (w->lf == LF_ADD) S_SUB(B, tmp); else S_ADD(B, tmp);
    return tmp;
}
static unsigned j86_wres(j86_gen *g, const j86_wr *w, unsigned A, unsigned B, int sx, unsigned tmp)
{
    if (w->r != J_NONE) return j86_reg(g, w->r, w->z, sx, tmp);
    if (A != tmp) S_MOV(A, tmp);
    if (w->lf == LF_LOGIC) S_AND(B, tmp); else S_SUB(B, tmp);
    j86_ext(g, w->z, sx, tmp);
    return tmp;
}
static int j86_pftest(j86_gen *g, const j86_wr *w, unsigned cc)
{
    int ab, sx = j86_signed(cc);
    unsigned A = 0, B = 0, R = 0;
    j86_fusable(w->lf, cc, &ab);
    if (ab || w->r == J_NONE) B = j86_wb(g, w, sx, 2);
    if (w->lf == LF_ADD && ab) return j86_test(g, LF_ADD, cc, (int)B, -1, j86_hr[w->r]);      /* the sum is less than B */
    if (ab || w->r == J_NONE) A = j86_wa(g, w, B, sx, 1);
    if (!ab) R = j86_wres(g, w, A, B, sx, 0);
    return j86_test(g, w->lf, cc, (int)A, (int)B, (int)R);
}
/* the flags to the cpu's fields, with R0, R1 and tmp */
static void j86_pfstore(j86_gen *g, const j86_pend *p, unsigned tmp)
{
    unsigned A = 0, B = 0, R;
    if (p->tlf >= 0) {
        if (p->ta != J_NONE) S_STL(p->ta, 48, 6);
        if (p->tb != J_NONE) S_STL(p->tb, 52, 6);
        R = p->tr;
        if (p->tz < 2) { if (p->tz) S_EXTUW(R, 1); else S_EXTUB(R, 1); R = 1; }
        S_STL(R, 44, 6);
        se_const(e, (uint32_t)p->tlf | (8u << p->tz) << 16, 0); S_STL(0, 40, 6);
        return;
    }
    if (p->f.lf < 0) return;
    if (p->c.lf >= 0) {
        if (p->c.lf == LF_LOGIC) S_MOVI(0, 0);
        else {
            B = j86_wb(g, &p->c, 0, tmp);
            if (p->c.lf == LF_ADD) S_CMPHI(j86_hr[p->c.r], B); else S_CMPHI(j86_wa(g, &p->c, B, 0, 1), B);
            S_MOVT(0);
        }
        S_STL(0, 56, 6);
    }
    if (p->f.lf != LF_INC && p->f.lf != LF_DEC && !(p->f.lf == LF_LOGIC && p->f.r != J_NONE)) {
        B = j86_wb(g, &p->f, 0, tmp); A = j86_wa(g, &p->f, B, 0, 1);
        if (p->f.lf != LF_LOGIC) { S_STL(A, 48, 6); S_STL(B, 52, 6); }
    }
    R = j86_wres(g, &p->f, A, B, 0, 0);
    S_STL(R, 44, 6);
    se_const(e, (uint32_t)p->f.lf | (8u << p->f.z) << 16, 0); S_STL(0, 40, 6);
}
/* behind an instruction whose flags wait */
static void j86_pfset(j86_gen *g, const j86_op *o)
{
    j86_pend p;
    p.c = j86_nowr; p.tlf = -1;
    j86_writer(o, &p.f);
    if (o->k == J_INC && (g->live[o - g->op] & JF_C)) p.c = g->pf.f.lf == LF_INC || g->pf.f.lf == LF_DEC ? g->pf.c : g->pf.f;
    g->pf = p;
}
/* the condition of the present instruction: taken when T == the result. R4 stays */
static int j86_cond(j86_gen *g, unsigned cc, int keep4)
{
    int ab, sx = j86_signed(cc);
    if (g->t >= 0) { int t = g->t; g->t = -1; return t; }
    j86_tz = g->pf.f.z;
    if (g->pf.f.lf >= 0 && j86_fusable(g->pf.f.lf, cc, &ab)) return j86_pftest(g, &g->pf.f, cc);
    if (g->fs == LF_SUB && g->cw && (cc == 2 || cc == 3)) { S_LDL(6, 52, 0); S_CMPPL(0); return cc == 2; }
    j86_tz = (unsigned)g->fsz;
    if (g->fs >= 0 && j86_fusable(g->fs, cc, &ab)) {
        if (!ab || g->fs == LF_ADD) { S_LDL(6, 44, 0); j86_ext(g, (unsigned)g->fsz, sx, 0); }
        if (ab) { S_LDL(6, 48, 1); S_LDL(6, 52, 2); j86_ext(g, (unsigned)g->fsz, sx, 1); j86_ext(g, (unsigned)g->fsz, sx, 2); }
        return j86_test(g, g->fs, cc, 1, 2, 0);
    }
    if (keep4) { se_const(e, cc, 1); se_ldlit(e, J86_LIT(j86c_cond), 0); se_ldlit(e, J86_LIT(j86_x_call), 5); S_MOV(4, 2); S_JSR(5); S_STL(4, 60, 6); S_LDL(6, 60, 4); }
    else j86_callc(g, j86c_cond, cc, 0);
    g->fs = -1;
    S_TST(2, 2);
    return 0;
}

/* ---- the instructions */
static void j86_op2(j86_gen *g, unsigned alu, unsigned s, unsigned d)
{
    switch (alu) {
    case 0: S_ADD(s, d); break;
    case 1: S_OR(s, d); break;
    case 4: S_AND(s, d); break;
    case 6: S_XOR(s, d); break;
    default: S_SUB(s, d); break;
    }
}
static int j86_lfof(unsigned alu) { return alu == 0 ? LF_ADD : alu == 5 || alu == 7 ? LF_SUB : LF_LOGIC; }
static void j86_g_alu(j86_gen *g, j86_op *o, unsigned alu, int test)
{
    unsigned z = o->z, A, B, R = 0;
    j86_want w = j86_wants(g, j86_lfof(alu));
    int sx = w.fuse && j86_signed(w.cc), nowrite = alu == 7 || test, mem = o->rm == J_NONE, dst = o->dir ? o->reg : o->rm;
    int nab = j86_needs_ab(&w), nr = j86_needs_r(&w);
    uint32_t imm = o->imm ? j86_imm(o, sx) : 0;
    g->bytesx = sx;
    if (nowrite && !w.keep && !w.fuse) { if (mem) { j86_loado(g, z, o, 2); if (w.later && alu == 7) S_STL(2, 52, 6); } g->fs = -1; return; }
    if (mem && !o->dir) {
        j86_way1 y = { 0, 4, 0 };
        if (nowrite) j86_loado(g, z, o, 2);
        else { y = j86_rwo(g, z, o); j86_get(g, z, y, 2); }
        j86_ext(g, z, sx, 2); A = 2;
        if (o->imm) { j86_word(g, o, 1, imm, 1); B = 1; } else B = j86_reg(g, o->reg, z, sx, 1);
        if (!nowrite) {
            if (!w.keep && !w.fuse) { j86_op2(g, alu, B, 2); j86_put(g, z, 2, y); g->fs = -1; return; }
            S_MOV(2, 0); j86_op2(g, alu, B, 0); j86_put(g, z, 0, y);
            j86_flags1(g, &w, z, nab ? (int)A : -1, nab ? (int)B : -1, nr ? 0 : -1); j86_flags2(g, &w, z);
            return;
        }
    } else {
        if (mem) { B = g->pl != J_NONE ? 1 : 2; j86_loado(g, z, o, B); j86_ext(g, z, sx, B); if (w.later && (alu == 0 || alu == 5 || alu == 7)) S_STL(B, 52, 6); }
        else if (o->soft & 1) { j86_word(g, o, 1, imm, 1); B = 1; }
        else if (o->imm) B = 99;
        else B = j86_reg(g, o->dir ? o->rm : o->reg, z, sx, 1);
        A = j86_reg(g, (unsigned)dst, z, sx, 4);
    }
    if (nowrite) {
        if (test) {
            if (w.fuse && !w.keep && !w.tmp && (w.cc == 4 || w.cc == 5)) {
                if (B == 99) { if (imm < 256) { S_MOV(A, 0); S_TSTI(imm); } else { se_const(e, imm, 1); S_TST(1, A); } } else S_TST(B, A);
                g->t = w.cc == 4; g->fs = -1;
                return;
            }
            if (A == B) R = A;
            else {
                if (B == 99) { se_const(e, imm, 1); B = 1; }
                S_MOV(A, 0); S_AND(B, 0);
            }
            if (z < 2 && R) { S_MOV(R, 0); R = 0; }
            j86_flags1(g, &w, z, -1, -1, (int)R); j86_flags2(g, &w, z);
            return;
        }
        if (B == 99 && !imm && w.fuse && !w.keep && !w.tmp && w.cc != 2 && w.cc != 3 && w.cc != 6 && w.cc != 7) {         /* against 0 */
            g->t = j86_test(g, LF_LOGIC, w.cc, -1, -1, (int)A); g->fs = -1;
            return;
        }
        if (B == 99) { se_const(e, imm, 1); B = 1; }
        if (nr) { S_MOV(A, 0); S_SUB(B, 0); }
        j86_flags1(g, &w, z, nab ? (int)A : -1, nab ? (int)B : -1, nr ? 0 : -1); j86_flags2(g, &w, z);
        return;
    }
    if (z == 2) {
        R = A;
        if (!w.keep && !w.fuse && B == 99) {
            if (alu == 0 || alu == 5) { se_addc(e, alu ? 0u - imm : imm, R, 1); g->fs = -1; return; }
        }
        if (w.fuse && !w.keep && !w.later && !w.tmp && (w.cc == 2 || w.cc == 3) && (alu == 0 || alu == 5)) {       /* only the carry */
            if (B == 99) { se_const(e, imm, 1); B = 1; }
            S_CLRT(); if (alu) S_SUBC(B, R); else S_ADDC(B, R);
            g->t = w.cc == 2; g->fs = -1;
            return;
        }
        if (w.keep && !w.fuse && !w.tmp && g->live[o - g->op] == JF_C && (alu == 0 || alu == 5)) {
            if (B == 99) { se_const(e, imm, 1); B = 1; }
            S_CLRT(); if (alu) S_SUBC(B, R); else S_ADDC(B, R);
            j86_carryword(g);
            return;
        }
        if (nab) { S_MOV(A, 4); if (B == A) B = 4; A = 4; }
        if (B == 99 && !nab && (alu == 0 || alu == 5)) se_addc(e, alu ? 0u - imm : imm, R, 1);
        else { if (B == 99) { se_const(e, imm, 1); B = 1; } j86_op2(g, alu, B, R); }
        j86_flags1(g, &w, 2, nab ? (int)A : -1, nab ? (int)B : -1, nr ? (int)R : -1); j86_flags2(g, &w, 2);
        return;
    }
    if (B == 99) { se_const(e, imm, 1); B = 1; }
    S_MOV(A, 0); j86_op2(g, alu, B, 0);
    j86_flags1(g, &w, z, nab ? (int)A : -1, nab ? (int)B : -1, nr ? 0 : -1);
    j86_set(g, (unsigned)dst, z, 0); j86_flags2(g, &w, z);
}
#define J86_TMP60 60                     /* a word of the cpu for the translator's own use, see j86_cond */
static void j86_exec(j86_gen *g, j86_op *o);
/* BT x,n: the carry is a bit, the other flags stay */
static void j86_g_bt(j86_gen *g, j86_op *o)
{
    unsigned i = (unsigned)(o - g->op), r = 2, live = g->live[i], n = o->val & 31;
    const j86_op *x = &g->op[i + 1];
    if (live & JF_R) {
        if (o->rm == J_NONE) j86_loado(g, 2, o, 4); else S_MOV(j86_hr[o->rm], 4);
        j86_callc(g, j86c_bt, n, 0);
        g->fs = -1;
        if (i + 1 < g->next && x->k == J_JCC && x->cc >> 1 == 1) { S_TST(2, 2); g->t = x->cc & 1; }
        return;
    }
    if (o->rm == J_NONE) j86_loado(g, 2, o, 2); else r = j86_hr[o->rm];
    if (!live) { g->fs = -1; return; }
    if (n < 8) { S_MOV(r, 0); S_TSTI(1u << n); } else { se_const(e, 1u << n, 1); S_TST(1, r); }      /* T: it is 0 */
    if (i + 1 < g->next && x->k == J_JCC && x->cc >> 1 == 1 && !((g->live[i + 1] | g->out[i + 1]) & JF_C)) { g->t = x->cc & 1; g->fs = -1; return; }
    S_MOVT(0); S_TST(0, 0);
    j86_carryword(g);
}
static void j86_g_adcm(j86_gen *g, j86_op *o)                   /* the result to memory */
{
    unsigned z = o->z, B = 1;
    int keep = g->live[o - g->op] != 0, on = j86_cond(g, 2, 0);
    j86_way1 y;
    S_MOVT(0); S_STL(0, J86_TMP60, 6);
    y = j86_rwo(g, z, o); j86_get(g, z, y, 2); j86_ext(g, z, 0, 2);
    g->bytesx = 0;
    if (o->imm) j86_word(g, o, 1, j86_imm(o, 0), 1); else B = j86_reg(g, o->reg, z, 0, 1);
    if (keep) { S_STL(2, 48, 6); S_STL(B, 52, 6); }
    S_LDL(6, J86_TMP60, 0);
    if (on) S_CMPPL(0); else S_TST(0, 0);
    if (keep) { S_MOVT(0); S_STL(0, 56, 6); }
    S_MOV(2, 0);
    if (o->alu == 3) S_SUBC(B, 0); else S_ADDC(B, 0);
    j86_put(g, z, 0, y);
    if (keep) {
        if (z == 2) S_STL(0, 44, 6); else { if (z) S_EXTUW(0, 1); else S_EXTUB(0, 1); S_STL(1, 44, 6); }
        se_const(e, (uint32_t)(o->alu == 3 ? LF_SBB : LF_ADC) | (8u << z) << 16, 0); S_STL(0, 40, 6);
    }
    g->fs = -1;
}
static void j86_g_adc(j86_gen *g, j86_op *o)                    /* ADC, SBB: the result to a register */
{
    unsigned z = o->z, dst = o->dir ? o->reg : o->rm, sub = o->alu == 3, A, B, R;
    int keep = g->live[o - g->op] != 0, had = g->t >= 0, on = j86_cond(g, 2, 0);
    if (had && on && !keep && z == 2 && o->rm != J_NONE && !(o->soft & 1) && (!o->imm || o->val + 128 < 256)) {
        if (o->imm) { S_MOVI(o->val, 2); B = 2; } else B = j86_hr[o->dir ? o->rm : o->reg];
        if (sub) S_SUBC(B, j86_hr[dst]); else S_ADDC(B, j86_hr[dst]);
        g->fs = -1;
        return;
    }
    if (g->live[o - g->op] == JF_C && z == 2) {
        int cw = g->fs == LF_SUB && g->cw, simple = o->rm != J_NONE && !(o->soft & 1) && (!o->imm || o->val + 128 < 256);
        if (!simple) {
            S_MOVT(0);
            if (o->rm == J_NONE) { S_STL(0, J86_TMP60, 6); j86_loado(g, z, o, 2); S_LDL(6, J86_TMP60, 0); B = 2; }
            else { g->bytesx = 0; j86_word(g, o, 1, j86_imm(o, 0), 2); B = 2; }
            if (on) S_CMPPL(0); else S_TST(0, 0);
        } else {
            if (o->imm) { S_MOVI(o->val, 2); B = 2; } else B = j86_hr[o->dir ? o->rm : o->reg];
            if (!on) { S_MOVT(0); S_TST(0, 0); }
        }
        if (sub) S_SUBC(B, j86_hr[dst]); else S_ADDC(B, j86_hr[dst]);
        if (!cw) g->fs = -1;
        j86_carryword(g);
        return;
    }
    S_MOVT(0);
    if (o->rm == J_NONE) { S_STL(0, J86_TMP60, 6); j86_loado(g, z, o, 2); j86_ext(g, z, 0, 2); S_LDL(6, J86_TMP60, 0); B = 2; }
    else if (o->imm) { g->bytesx = 0; j86_word(g, o, 1, j86_imm(o, 0), 2); B = 2; }
    else B = j86_reg(g, o->dir ? o->rm : o->reg, z, 0, 2);
    A = j86_reg(g, dst, z, 0, 4);
    if (z == 2) R = A; else { S_MOV(A, 1); R = 1; }
    if (keep) { S_STL(A, 48, 6); S_STL(B, 52, 6); }
    if (on) S_CMPPL(0); else S_TST(0, 0);                       /* the carry flag to T */
    if (keep) { S_MOVT(0); S_STL(0, 56, 6); }
    if (sub) S_SUBC(B, R); else S_ADDC(B, R);
    if (keep) {
        if (z == 2) S_STL(R, 44, 6); else { if (z) S_EXTUW(R, 0); else S_EXTUB(R, 0); S_STL(0, 44, 6); }
        se_const(e, (uint32_t)(sub ? LF_SBB : LF_ADC) | (8u << z) << 16, 0); S_STL(0, 40, 6);
    }
    if (z < 2) j86_set(g, dst, z, R);
    g->fs = -1;
}
#define J86_LFCF offsetof(x86cpu, lf_cf)
_Static_assert(J86_LFCF < 64 && X86_CF == 1, "for the code below");
static void j86_g_inc(j86_gen *g, j86_op *o)
{
    unsigned z = o->z, r;
    j86_want w = j86_wants(g, o->alu ? LF_DEC : LF_INC);
    int carry = !w.later && (g->live[o - g->op] & JF_C) && (w.keep || w.fuse || g->pf.f.lf >= 0), mem = o->rm == J_NONE, d = o->alu ? -1 : 1;
    if (carry && g->pf.f.lf >= 0) { j86_pfstore(g, &g->pf, 2); g->fs = g->pf.f.lf; g->fsz = g->pf.f.z; g->cw = 0; }
    if (!w.later) g->pf.f.lf = -1;
    if (carry && !((w.fuse ? g->live[o - g->op + 1] | g->out[o - g->op + 1] : g->live[o - g->op]) & JF_R)) w.keep = 0;       /* the flags in memory still tell it */
    else if (carry) {                                           /* somebody still wants the carry from before */
        w.keep = 1;
        if (g->fs == LF_ADD || g->fs == LF_SUB) {
            unsigned a = g->fs == LF_ADD ? 44 : 48, b = g->fs == LF_ADD ? 48 : 52;
            S_LDL(6, a, 1); S_LDL(6, b, 2); j86_ext(g, (unsigned)g->fsz, 0, 1); j86_ext(g, (unsigned)g->fsz, 0, 2);
            S_CMPHI(1, 2); S_MOVT(0); S_STL(0, J86_LFCF, 6);
        } else if (g->fs == LF_LOGIC) { S_MOVI(0, 0); S_STL(0, J86_LFCF, 6); }
        else if (g->fs != LF_INC && g->fs != LF_DEC) j86_callc(g, j86c_carry, 0, 0);
    }
    if (mem) { j86_way1 y = j86_rwo(g, z, o); j86_get(g, z, y, 0); S_ADDI(d, 0); j86_put(g, z, 0, y); r = 0; }
    else if (z == 2) {
        r = j86_hr[o->rm];
        if (o->alu && w.fuse && !w.keep && (w.cc == 4 || w.cc == 5)) { S_DT(r); g->t = w.cc == 4; g->fs = -1; return; }
        S_ADDI(d, r);
    } else { r = j86_reg(g, o->rm, z, 0, 0); S_ADDI(d, 0); }
    if (w.keep || w.fuse) j86_flags1(g, &w, z, -1, -1, (int)r);
    if (!mem && z < 2) j86_set(g, o->rm, z, 0);
    j86_flags2(g, &w, z);
}
static void j86_exec(j86_gen *g, j86_op *o);
static void j86_g_shift(j86_gen *g, j86_op *o)
{
    unsigned z = o->z, r, n = o->val, i = (unsigned)(o - g->op), alu = o->alu == 6 ? 4 : o->alu;
    int live = g->live[i] != 0;
    if (o->rm == J_NONE || (z < 2 && alu >= 4 && (o->imm || !live))) {       /* in memory, a byte or a word */
        int mem = o->rm == J_NONE;
        j86_way1 y = { 0, 4, 0 };
        j86_want w;
        if (mem && live && !o->imm) { j86_exec(g, o); return; }
        r = mem ? 2 : 4;
        if (mem) { y = j86_rwo(g, z, o); j86_get(g, z, y, 2); j86_ext(g, z, alu == 7, 2); }
        else j86_reg(g, o->rm, z, alu == 7, 4);
        if (!o->imm) {
            S_MOV(j86_hr[X86_ECX], 0); S_ANDI(31);
            if (alu != 4) S_NEG(0, 0);
            if (alu == 7) S_SHAD(0, r); else S_SHLD(0, r);
            if (mem) j86_put(g, z, r, y); else j86_set(g, o->rm, z, r);
            g->fs = -1;
            return;
        }
        w = j86_wants(g, alu == 4 ? LF_SHL : alu == 5 ? LF_SHR : LF_SAR);
        if (w.keep) { if (z < 2 && alu == 7) { if (z) S_EXTUW(r, 1); else S_EXTUB(r, 1); S_STL(1, 48, 6); } else S_STL(r, 48, 6); S_MOVI(n, 0); S_STL(0, 52, 6); }
        se_shift(e, r, alu == 4 ? 0 : alu == 5 ? 1 : 2, n, 0);
        if (mem) j86_put(g, z, r, y);
        j86_flags1(g, &w, z, -1, -1, (int)r);
        if (!mem) j86_set(g, o->rm, z, r);
        j86_flags2(g, &w, z);
        return;
    }
    if (z == 2 && alu >= 4 && o->imm) {
        j86_want w = j86_wants(g, alu == 4 ? LF_SHL : alu == 5 ? LF_SHR : LF_SAR);
        r = j86_hr[o->rm];
        if (w.keep) { S_STL(r, 48, 6); S_MOVI(n, 0); S_STL(0, 52, 6); }
        se_shift(e, r, alu == 4 ? 0 : alu == 5 ? 1 : 2, n, 0);
        j86_flags1(g, &w, 2, -1, -1, (int)r); j86_flags2(g, &w, 2);
        return;
    }
    if (z == 2 && !live && alu != 2 && alu != 3) {              /* nobody looks at the flags */
        r = j86_hr[o->rm];
        if (alu >= 4) {
            S_MOV(j86_hr[X86_ECX], 0); S_ANDI(31);
            if (alu != 4) S_NEG(0, 0);
            if (alu == 7) S_SHAD(0, r); else S_SHLD(0, r);
        } else {
            if (o->imm && n == 16) { S_SWAPW(r, r); g->fs = -1; return; }
            if (o->imm && (n <= 2 || n >= 30)) {
                unsigned right = alu ? n <= 2 : n >= 30, k = n <= 2 ? n : 32 - n;
                while (k--) if (right) S_ROTR(r); else S_ROTL(r);
                g->fs = -1;
                return;
            }
            if (o->imm) S_MOVI(alu ? 32 - n : n, 0); else { S_MOV(j86_hr[X86_ECX], 0); if (alu) S_NEG(0, 0); S_ANDI(31); }
            S_MOV(r, 1); S_SHLD(0, 1);                          /* left by k, right by 32 - k (k 0: by 32 too, and that gives the value once more) */
            S_ADDI(-32, 0); S_SHLD(0, r); S_OR(1, r);
        }
        g->fs = -1;
        return;
    }
    if (alu < 4 && !live && z < 2 && o->imm) {                  /* a byte or word turned round */
        if (alu < 2) {
            unsigned s = 8u << z, k = alu ? (s - n % s) % s : n % s;
            r = j86_reg(g, o->rm, z, 0, 4);
            if (k == 8) S_SWAPB(r, r);
            else if (k) { S_MOV(r, 1); se_shift(e, r, 0, k, 0); se_shift(e, 1, 1, s - k, 0); S_OR(1, r); }
            if (k) j86_set(g, o->rm, z, r);
            g->fs = -1;
            return;
        }
    }
    r = j86_reg(g, o->rm, z, 0, 4); if (r != 4) S_MOV(r, 4);
    if (o->imm) se_const(e, n, 2); else S_EXTUB(j86_hr[X86_ECX], 2);
    j86_callc(g, j86c_shift, o->alu | (8u << z) << 8, 0);
    j86_set(g, o->rm, z, 2); g->fs = -1;
}
/* the operand rm, long, to R2 or in its place */
static unsigned j86_src(j86_gen *g, j86_op *o) { if (o->rm != J_NONE) return j86_hr[o->rm]; j86_loado(g, 2, o, 2); return 2; }
static void j86_push(j86_gen *g, unsigned val) { if (g->flat) { if (val == 12) { S_MOV(12, 2); val = 2; } S_PUSHL(val, 12); return; } S_MOV(12, 4); S_ADDI(-4, 4); j86_store(g, 2, 4, val); S_MOV(4, 12); }
static void j86_exec(j86_gen *g, j86_op *o)
{
    se_const(e, o->eip, 4); se_const(e, o->eip + o->len, 1); se_ldlit(e, J86_LIT(j86_x_exec), 0); S_JSR(0); S_NOP();
    if (o->fr) g->fs = -1;
}
/* the bits of register r that count behind instruction i: fixed point code shifts and masks */
static uint32_t j86_wanted(j86_gen *g, unsigned i, unsigned r)
{
    uint32_t m;
    const j86_op *o = &g->op[++i];
    while (g->flat && i < g->next && o->k == J_MOV && (o->dir || o->rm != J_NONE) && (o->z ? o->reg : o->reg & 3) != r && (o->rm == J_NONE || (o->z ? o->rm : o->rm & 3) != r) && o->base != r && o->idx != r) o = &g->op[++i];
    if (i >= g->next || g->live[i]) return ~0u;
    if (o->k == J_ALU && o->alu == 4 && o->imm && o->z == 2 && o->rm == r && !(o->soft & 1)) return o->val;
    if (o->k != J_SHD || !o->imm || o->rm != r || o->reg == r) return ~0u;
    m = j86_wanted(g, i, r);
    return o->alu ? m << o->val : m >> o->val;
}
static void j86_g_shd(j86_gen *g, j86_op *o)                    /* SHLD, SHRD (fixed point loops of drawing code) */
{
    unsigned d = j86_hr[o->rm], s = j86_hr[o->reg];
    if (g->live[o - g->op]) {
        if (!o->imm) { j86_exec(g, o); return; }
        S_MOV(d, 4); S_MOV(s, 2);
        j86_callc(g, j86c_shd, o->val | (uint32_t)o->alu << 8, 0);
        S_MOV(2, d);
    } else {
        uint32_t want = o->imm && s != d ? j86_wanted(g, (unsigned)(o - g->op), o->rm) : ~0u, hi = o->alu ? ~0u >> o->val : ~0u << o->val;
        if (o->imm && !(want & hi)) { S_MOV(s, d); se_shift(e, d, !o->alu, 32 - o->val, 0); g->fs = -1; return; }       /* only what comes in */
        if (o->imm && !(want & ~hi)) { se_shift(e, d, o->alu, o->val, 0); g->fs = -1; return; }
        S_MOV(s, 1);
        if (o->imm) { se_shift(e, d, o->alu, o->val, 0); se_shift(e, 1, !o->alu, 32 - o->val, 0); }
        else {
            S_MOV(j86_hr[X86_ECX], 0); S_ANDI(31);
            if (o->alu) { S_NEG(0, 0); S_SHLD(0, d); S_SHLL(1); S_ADDI(31, 0); }
            else { S_SHLD(0, d); S_ADDI(-32, 0); }
            S_SHLD(0, 1);
        }
        S_OR(1, d);
    }
    g->fs = -1;
}
static void j86_quit_unless(j86_gen *g, int t) { se_cold *k; j86_room(g); k = j86_cold(g, C_QUIT, 0, 0, se_word(e, g->o->eip)); if (!t) e->code[k->branch] = 0x8900; }
static void j86_leave_if(j86_gen *g, int t, uint32_t eip, unsigned want, unsigned rest);
/* Drawing loops load AL, use it in an address or store it, and load it again. Putting it into EAX each time
 * takes longer than all the rest, so it can wait in R2 (g->pl). */
static int j86_uses(const j86_op *o, unsigned n)
{
    unsigned m = o->z || o->k == J_LEA || o->k == J_PUSH || o->k == J_POP ? 7 : 3;
    return o->base == n || o->idx == n || (o->rm != J_NONE && (o->rm & m) == n) || (!o->imm && o->k != J_INC && o->k != J_PUSH && o->k != J_POP && o->k != J_JCC && (o->reg & m) == n);
}
/* 1: loads the low byte of n; 2: with n in the address; 3: stores it */
static int j86_plop(const j86_op *o, unsigned n)
{
    if (o->k != J_MOV || o->z || o->rm != J_NONE || o->imm || o->reg != n || o->soft & 2 || o->seg != J_NONE) return 0;
    if (!o->dir) return o->base != n && o->idx != n ? 3 : 0;
    if (o->base == n && o->idx == J_NONE) return 2;
    return o->base != n && o->idx != n;
}
/* leaves n and R2 alone, if its flags are not wanted */
static int j86_plquiet(const j86_op *o, unsigned n)
{
    if (o->k == J_JCC || o->k == J_NOP) return 1;
    if (j86_uses(o, n) || o->seg != J_NONE) return 0;
    switch (o->k) {
    case J_MOV: return o->z == 2 && !(o->imm && o->rm == J_NONE);
    case J_POP: return o->rm != J_NONE;
    case J_LEA: return 1;
    case J_PUSH: return !o->imm;
    case J_INC: return o->z == 2 && o->rm != J_NONE;
    case J_ALU: return o->z == 2 && o->alu != 2 && o->alu != 3 && (o->rm != J_NONE || o->dir);
    case J_SH: return o->z == 2 && o->rm != J_NONE && o->imm && o->alu >= 4;
    case J_SHD: return o->imm;
    }
    return 0;
}
static int j86_plpays(j86_gen *g, unsigned i, unsigned n)
{
    for (i++; i + 1 < g->next; i++) {
        int k = j86_plop(&g->op[i], n);
        if (k == 1 || k == 2) return 1;
        if (!k && !j86_plquiet(&g->op[i], n)) return 0;
    }
    return 0;
}
/* 1: the instruction is done */
static int j86_plone(j86_gen *g, j86_op *o)
{
    unsigned i = (unsigned)(o - g->op), n = g->pl, h;
    int k, ok = 1;
    if (n == J_NONE) {
        if (!g->flat || o->k != J_MOV || o->z || !o->dir || o->rm != J_NONE || o->reg > 3 || !j86_plpays(g, i, o->reg)) return 0;
        h = j86_hr[o->reg];
        j86_loado(g, 0, o, 2); S_SHLR8(h); S_SHLL8(h); g->pl = o->reg;
        return 1;
    }
    h = j86_hr[n]; k = j86_plop(o, n);
    if (k == 1) { j86_loado(g, 0, o, 2); return 1; }
    if (k == 2) { S_EXTUB(2, 0); se_addc(e, o->disp, 0, 1); S_LDX(0, h, 2); return 1; }
    if (k == 3) { j86_storeo(g, 0, o, 2); return 1; }
    if (g->two[i]) return 0;
    if (!j86_plquiet(o, n)) ok = 0;
    else if (o->k == J_JCC) ok = g->t >= 0;
    else if (o->k == J_SHD) ok = !g->live[i];
    else if (o->k == J_ALU || o->k == J_INC || o->k == J_SH) {
        j86_want w = j86_wants(g, o->k == J_ALU ? j86_lfof(o->alu) : o->k == J_INC ? (o->alu ? LF_DEC : LF_INC) : LF_SHL);
        ok = !w.keep && !w.tmp && (!w.fuse || (o->k == J_INC && o->alu && (w.cc == 4 || w.cc == 5)));
        if (o->k == J_INC && !w.later && (g->live[i] & JF_C) && (w.fuse || g->pf.f.lf >= 0)) ok = 0;
        g->later = 0;
    }
    if (!ok) { j86_join(g, n); g->pl = J_NONE; }
    return 0;
}
/* SHLD d,s,a; SHLD d,s,b; AND d,m: two fields of a fixed point position, the way textures are addressed */
static void j86_pairs(j86_gen *g, unsigned n)
{
    unsigned i, k, at[3], c;
    memset(g->two, 0, sizeof g->two);
    if (!g->flat) return;
    for (i = 0; i + 1 < n; i++) {
        const j86_op *a = &g->op[i], *o;
        if (a->k != J_SHD || !a->imm || a->alu || a->z != 2 || a->rm == a->reg || a->rm == J_NONE || a->soft || g->two[i]) continue;
        at[0] = i; c = 1;
        for (k = i + 1; k + 1 < n; k++) {
            o = &g->op[k];
            if (c == 1 && o->k == J_SHD && o->imm && !o->alu && o->z == 2 && o->rm == a->rm && o->reg == a->reg && !o->soft) { at[c++] = k; continue; }
            if (c == 2 && o->k == J_ALU && o->alu == 4 && o->imm && o->z == 2 && o->rm == a->rm && !o->soft && !g->live[k]) {
                unsigned y = g->op[at[1]].val, x = a->val + y;
                if (x < 32 && !(o->val >> x) && !(~o->val & ((1u << y) - 1))) { g->two[i] = g->two[at[1]] = 1; g->two[k] = 2; g->op[k].disp = a->val | y << 8; g->op[k].reg = a->reg; }
                break;
            }
            if (o->k != J_MOV || (!o->dir && o->rm == J_NONE) || j86_uses(o, a->rm) || (((o->dir ? o->reg : o->rm) & (o->z ? 7 : 3)) == a->reg)) break;
        }
    }
}
#include "jit86fpu.h"
static void j86_one(j86_gen *g, j86_op *o)
{
    unsigned a, r;
    g->o = o; g->later = 0;
    if (o->fw == JF_ALL && !o->fr) g->pf.f.lf = -1;
    if (!fp_apart(o) && !fp_is(o) && g->fp.on) { fp_sync(g); if (o->k != J_JCC) fp_lose(g); }
    if (j86_plone(g, o)) return;
    if (g->two[o - g->op]) {
        g->fs = -1;
        if (g->two[o - g->op] == 2) {
            unsigned d = j86_hr[o->rm], s = j86_hr[o->reg], y = o->disp >> 8, x = (o->disp & 255) + y;
            S_MOV(s, d); se_shift(e, d, 1, 32 - x, 0); se_const(e, o->val & ~0u << y, 4); S_AND(4, d);
            S_MOV(s, 1); se_shift(e, 1, 1, 32 - y, 0); S_OR(1, d);
        }
        return;
    }
    if (g->flat) {
        int q = j86_espsafe(o);
        if (q == 2 && !(g->al >> (o->k == J_LEAVE ? X86_EBP : o->dir ? o->rm : o->reg) & 1)) { S_MOV(j86_hr[o->k == J_LEAVE ? X86_EBP : o->dir ? o->rm : o->reg], 0); S_TSTI(3); j86_quit_unless(g, 1); }
    }
    if (fp_is(o)) { if (fp_native(g, o)) return; fp_away(g, o); }
    switch (o->k) {
    case J_NOP: break;
    case J_MOV:
        g->bytesx = 1;
        if (o->rm == J_NONE) {
            if (o->dir) { if (o->z == 2) j86_loado(g, 2, o, j86_hr[o->reg]); else { j86_loado(g, o->z, o, 2); j86_set(g, o->reg, o->z, 2); } }
            else if (o->imm) { j86_word(g, o, 1, j86_imm(o, 1), 2); j86_storeo(g, o->z, o, 2); }
            else if (o->z == 0 && o->reg >= 4) { S_SWAPB(j86_hr[o->reg - 4], 2); j86_storeo(g, 0, o, 2); }
            else j86_storeo(g, o->z, o, j86_hr[o->reg]);
        } else {
            unsigned d = o->dir ? o->reg : o->rm, s = o->dir ? o->rm : o->reg;
            if (o->imm) { if (o->z == 2) j86_word(g, o, 1, o->val, j86_hr[d]); else { j86_word(g, o, 1, j86_imm(o, 1), 2); j86_set(g, d, o->z, 2); } }
            else if (o->z == 2) { if (d != s) S_MOV(j86_hr[s], j86_hr[d]); }
            else j86_set(g, d, o->z, j86_reg(g, s, o->z, 0, 2));
        }
        break;
    case J_MOVX:
        r = j86_hr[o->reg];
        if (o->rm == J_NONE) { unsigned slow = e->nc; j86_loado(g, o->z, o, r); if (!o->sx || !g->flat || (e->nc && e->nc != slow)) j86_ext(g, o->z, o->sx, r); }
        else { a = j86_reg(g, o->rm, o->z, o->sx, 2); S_MOV(a, r); }
        break;
    case J_ALU: if (o->alu == 2 || o->alu == 3) { if (o->rm == J_NONE && !o->dir) j86_g_adcm(g, o); else j86_g_adc(g, o); } else j86_g_alu(g, o, o->alu, 0); break;
    case J_TEST: j86_g_alu(g, o, 4, 1); break;
    case J_LEA:
        r = j86_hr[o->reg];
        if (o->idx == J_NONE && o->base == o->reg && !(o->soft & 2)) se_addc(e, o->disp, r, 0);
        else if (o->idx == J_NONE && o->base != J_NONE && o->disp + 128u < 256u && !(o->soft & 2)) { S_MOV(j86_hr[o->base], r); if (o->disp) S_ADDI(o->disp, r); }
        else if (o->base == J_NONE && o->idx != J_NONE && !o->disp && !(o->soft & 2)) { if (o->idx != o->reg) S_MOV(j86_hr[o->idx], r); if (o->sh & 2) S_SHLL2(r); if (o->sh & 1) S_SHLL(r); }
        else { a = j86_ea(g, o); S_MOV(a, r); }
        break;
    case J_INC: j86_g_inc(g, o); break;
    case J_PUSH:
        if (o->imm) { j86_word(g, o, 1, o->val, 2); r = 2; } else r = j86_src(g, o);
        j86_push(g, r);
        break;
    case J_POP:
        if (o->rm == J_NONE) { if (g->flat) S_LDL(12, 0, 2); else j86_load(g, 2, 12, 2); j86_storeo(g, 2, o, 2); S_ADDI(4, 12); break; }
        if (g->flat) { S_POPL(12, j86_hr[o->rm]); break; } j86_load(g, 2, 12, j86_hr[o->rm]); S_ADDI(4, 12); break;
    case J_PUSHA: { static const uint8_t in[8] = { 8, 9, 10, 11, 0, 13, 14, 7 }; S_MOV(12, 0); for (r = 0; r < 8; r++) S_PUSHL(in[r], 12); break; }
    case J_POPA: { static const uint8_t in[7] = { 7, 14, 13, 11, 10, 9, 8 }; for (r = 0; r < 7; r++) { if (r == 3) S_ADDI(4, 12); S_POPL(12, in[r]); } break; }
    case J_LEAVE: if (g->flat) { S_MOV(13, 12); S_POPL(12, 13); break; } j86_load(g, 2, 13, 2); S_MOV(13, 12); S_ADDI(4, 12); S_MOV(2, 13); break;
    case J_SH: j86_g_shift(g, o); break;
    case J_BT: j86_g_bt(g, o); break;
    case J_SHD: j86_g_shd(g, o); break;
    case J_IMUL: {
        unsigned s = j86_src(g, o), t = o->imm ? 1 : j86_hr[o->reg];
        if (o->imm) j86_word(g, o, 1, o->val, 1);
        if (g->live[o - g->op]) { S_DMULS(s, t); S_STSL(4); S_STSH(2); S_MOV(4, j86_hr[o->reg]); j86_callc(g, j86c_mulfl, 1, 0); g->fs = -1; }
        else { S_MULL(s, t); S_STSL(j86_hr[o->reg]); }
        break; }
    case J_MUL:
        r = j86_src(g, o);
        if (o->alu) S_DMULS(r, 8); else S_DMULU(r, 8);
        S_STSL(8); S_STSH(10);
        if (g->live[o - g->op]) { S_MOV(8, 4); S_MOV(10, 2); j86_callc(g, j86c_mulfl, o->alu, 0); g->fs = -1; }
        break;
    case J_DIV:
        r = j86_src(g, o); if (r != 2) S_MOV(r, 2);
        if (o->alu) {                                           /* by neither 0 nor -1, and EDX only the sign */
            S_MOV(2, 0); S_ADDI(1, 0); S_MOVI(1, 1); S_CMPHI(1, 0); j86_quit_unless(g, 1);
            S_MOV(8, 0); S_SHLL(0); S_SUBC(0, 0); S_CMPEQ(0, 10); j86_quit_unless(g, 1);
        } else { S_TST(2, 2); j86_quit_unless(g, 0); S_TST(10, 10); j86_quit_unless(g, 1); }
        S_STL(2, 32, 6); S_MOV(8, 4);
        j86_callc(g, o->alu ? j86c_divs : j86c_divu, 0, 0);
        S_LDL(6, 32, 0); S_MULL(0, 2); S_STSL(0); S_MOV(8, 10); S_SUB(0, 10); S_MOV(2, 8);
        break;
    case J_NOT: S_NOT(j86_hr[o->rm], j86_hr[o->rm]); break;
    case J_NEG: { j86_want w = j86_wants(g, LF_NEG);
        if (o->rm == J_NONE) {
            j86_way1 y = j86_rwo(g, 2, o); j86_get(g, 2, y, 2);
            if (w.keep) S_STL(2, 52, 6);
            S_NEG(2, 0); j86_put(g, 2, 0, y); j86_flags1(g, &w, 2, -1, -1, 0); j86_flags2(g, &w, 2);
            break;
        }
        r = j86_hr[o->rm];
        if (w.keep) S_STL(r, 52, 6);
        S_NEG(r, r); j86_flags1(g, &w, 2, -1, -1, (int)r); j86_flags2(g, &w, 2);
        break; }
    case J_XCHG: if (o->rm != o->reg) { S_MOV(j86_hr[o->rm], 0); S_MOV(j86_hr[o->reg], j86_hr[o->rm]); S_MOV(0, j86_hr[o->reg]); } break;
    case J_CDQ: S_MOV(8, 0); S_SHLL(0); S_SUBC(10, 10); break;
    case J_CWDE: S_EXTSW(8, 8); break;
    case J_BSWAP: r = j86_hr[o->rm]; S_SWAPB(r, r); S_SWAPW(r, r); S_SWAPB(r, r); break;
    case J_SETCC:
        if (j86_cond(g, o->cc, 0)) S_MOVT(2); else { S_MOVT(0); S_XORI(1); S_MOV(0, 2); }
        if (o->rm == J_NONE) j86_storeo(g, 0, o, 2); else j86_set(g, o->rm, 0, 2);
        break;
    case J_CMOV: {
        unsigned s = j86_hr[o->rm & 7], b;
        int t;
        if (o->rm == J_NONE) { j86_loado(g, 2, o, 4); s = 4; }
        t = j86_cond(g, o->cc, s == 4);
        b = se_br(e, !t); S_MOV(s, j86_hr[o->reg]); se_here(e, b);
        break; }
    case J_JCC: { int t = j86_cond(g, o->cc, 0); unsigned i = (unsigned)(o - g->op); j86_leave_if(g, t, o->val, g->out[i], g->count - i - 1); break; }
    case J_EXEC: j86_exec(g, o); break;
    case J_FPM: a = j86_ea(g, o); if (a != 4) S_MOV(a, 4); j86_callc(g, o->fn, o->alu, 1); break;
    case J_FPR: S_MOVI(o->rm, 2); j86_callc(g, o->fn, o->alu, 0); break;
    case J_FSW: j86_callc(g, j86c_fsw, 0, 0); j86_set(g, 0, 1, 2); break;
    case J_SAHF: S_MOV(8, 4); j86_callc(g, j86c_sahf, 0, 0); g->fs = -1; break;
    }
}
/* the literal that holds the code of the block at eip */
static unsigned j86_way(j86_gen *g, uint32_t eip)
{
    unsigned l = se_own(e, 0);
    se_own(e, 0); se_own(e, 0); se_own(e, eip); se_own(e, 0);
    if (g->exits < J86_EXITS) { g->exttop[g->exits] = (int8_t)(g->fp.on ? g->fp.t : g->fp.guess); g->ext[g->exits++] = l; } else e->bad = 1;
    return l;
}
/* must the flags be stored before the program goes on where `want` are wanted? */
static int j86_owes(j86_gen *g, unsigned want) { return want && (g->pf.f.lf >= 0 || g->pf.tlf >= 0); }
/* out of the block when T == t, with the flags stored if need be */
static void j86_leave_if(j86_gen *g, int t, uint32_t eip, unsigned want, unsigned rest)
{
    se_cold *k;
    j86_pend p = g->pf;
    j86_room(g);
    if (!want) g->pf.f.lf = g->pf.tlf = -1;
    k = j86_cold(g, C_EXIT, 0, 0, j86_way(g, eip)); k->extra = (uint8_t)rest;
    g->pf = p;
    if (t) e->code[k->branch] = 0x8900;
}
/* Is the time up? Asked where the program goes back or to an address from memory, as nothing can go on for ever
 * without. A block's own beginning only counts. */
static void j86_late(j86_gen *g)                                /* R1: where to go on another time */
{ se_ldlit(e, J86_LIT(j86_x_exit), 0); S_JMP(0); S_NOP(); }
static void j86_go(j86_gen *g, uint32_t eip)
{
    unsigned b = 0;
    int back = eip <= g->op[0].eip;
    if (back) { S_CMPPL(3); b = se_br(e, 0); }
    j86_out(g, j86_way(g, eip));
    if (back) { se_here(e, b); se_const(e, eip, 1); j86_late(g); }
}
static void j86_go2(j86_gen *g, int t, uint32_t yes, uint32_t no)       /* yes when T == t */
{
    unsigned b, i = g->next - 1;
    int owe;
    if (yes == g->op[0].eip) j86_room(g);
    owe = j86_owes(g, g->live[i]);
    if (yes <= g->op[0].eip) {
        j86_pend p = g->pf;
        b = se_br(e, !t);
        if (j86_owes(g, g->out[i])) j86_pfstore(g, &p, 2);
        if (yes == g->op[0].eip) {                              /* a loop */
            S_CMPPL(3);
            if (e->n - g->start < 122) se_to(e, se_br(e, 1), g->start);
            else { unsigned b2 = se_br(e, 0); se_to(e, se_bra(e), g->start); S_NOP(); se_here(e, b2); }
            se_const(e, yes, 1); j86_late(g);
        } else j86_go(g, yes);
        se_here(e, b);
        if (owe) j86_pfstore(g, &g->pf, 2);
        j86_go(g, no);
        return;
    }
    if (owe || j86_owes(g, g->out[i]) || no <= g->op[0].eip) {  /* (no: once more through an unrolled loop) */
        j86_leave_if(g, t, yes, g->out[i], 0);
        if (owe) j86_pfstore(g, &g->pf, 2);
        j86_go(g, no);
        return;
    }
    b = se_br(e, !t); j86_out(g, j86_way(g, yes)); se_here(e, b); j86_out(g, j86_way(g, no));
}
/* where the program goes on when o does not jump. dir: the jump back of a loop, turned round */
static uint32_t j86_after(j86_gen *g, const j86_op *o) { return o->k == J_JCC && o->dir ? g->op[0].eip : o->eip + o->len; }
/* to the address in R1: mostly the same as the last time */
static void j86_goto(j86_gen *g)
{
    unsigned l = j86_way(g, 0), b, b2;
    S_CMPPL(3); b2 = se_br(e, 0);
    se_ldlit(e, l + 3, 0); S_CMPEQ(0, 1); b = se_br(e, 0);
    j86_out(g, l);
    se_here(e, b); se_mova(e, l); se_ldlit(e, J86_LIT(j86_x_guess), 2); S_JMP(2); S_NOP();
    se_here(e, b2); j86_late(g);
}
static void j86_end(j86_gen *g, j86_op *o)                      /* the last instruction */
{
    uint32_t next = j86_after(g, o);
    int t;
    g->o = o;
    switch (o->k) {
    case J_JCC: t = j86_cond(g, o->cc, 0); j86_go2(g, t, o->val, next); return;
    case J_LOOP: S_DT(9); j86_go2(g, 0, o->val, next); return;
    case J_JMP: j86_go(g, o->val); return;
    case J_CALL: se_const(e, next, 2); j86_push(g, 2); j86_go(g, o->val); return;
    case J_RET: if (g->flat && !(o->val & 3)) { S_POPL(12, 2); se_addc(e, o->val, 12, 0); } else if (g->flat) { se_const(e, o->eip, 1); se_ldlit(e, J86_LIT(j86_x_quit), 0); S_JMP(0); S_NOP(); return; } else { j86_load(g, 2, 12, 2); se_addc(e, 4 + o->val, 12, 0); } S_MOV(2, 1); j86_goto(g); return;
    case J_JMPR: t = (int)j86_src(g, o); S_MOV(t, 1); j86_goto(g); return;
    case J_CALLR: t = (int)j86_src(g, o); S_STL(t, 32, 6); se_const(e, next, 2); j86_push(g, 2);
        S_LDL(6, 32, 1); j86_goto(g); return;
    case J_BAD: se_const(e, o->eip, 1); se_ldlit(e, J86_LIT(j86_x_quit), 0); S_JMP(0); S_NOP(); return;
    default: j86_go(g, o->eip);                    /* the block was long enough */
    }
}
#undef e
#endif

/* 16 bytes of code at a, or 0 */
static const uint8_t *j86_fetch(x86cpu *c, uint32_t a, uint8_t *buf)
{
    x86page *p = pg(c, a);
    uint32_t o = a & X86_PAGE_MASK, k = X86_PAGE_SIZE - o;
    if (!p) return NULL;
    if (k >= 16) return p->mem + o;
    memset(buf, 0xCC, 16);
    memcpy(buf, p->mem + o, k);
    if ((p = pg(c, a + k))) memcpy(buf + k, p->mem, 16 - k);
    return buf;
}
#ifndef J86_AHEAD
#define J86_AHEAD 16
#endif
/* the flags that code at eip wants from before it */
/* MOV AL,[x] and MOV AH,[x + 1], maybe with an instruction between them: one word (as a rule its address is even) */
static void j86_halves(j86_gen *g, unsigned n)
{
    unsigned i, k, q;
    g->nhalf = 0;
    for (i = 0; i + 1 < n && g->nhalf < 8; i++) {
        j86_op *a = &g->op[i], *b, *m;
        if (a->k != J_MOV || !a->dir || a->z || a->rm != J_NONE || a->imm || a->reg > 3 || a->soft || (a->disp & 1) || (a->idx == J_NONE && a->base == J_NONE) || a->base == a->reg || a->idx == a->reg) continue;
        for (k = i + 1; k < n && k <= i + 3; k++) {
            b = &g->op[k];
            if (b->k == J_NOP) continue;
            if (b->k == J_MOV && b->dir && !b->z && b->rm == J_NONE && !b->imm && b->reg == a->reg + 4 && !b->soft && b->disp == a->disp + 1 && b->base == a->base && b->idx == a->idx && b->sh == a->sh && b->seg == a->seg) {
                if (a->idx == J_NONE || !a->sh) {               /* nothing tells that it is even: is it used as a word? */
                    for (q = k + 1; q < n && q <= k + 8; q++) { m = &g->op[q]; if (m->z && ((m->k == J_MOV && !m->dir && !m->imm && m->rm == J_NONE && m->reg == a->reg) || (m->k == J_ALU && m->z == 1 && m->rm == a->reg))) break; }
                    if (q >= n || q > k + 8) break;
                }
                g->half[g->nhalf].i = (uint8_t)i; g->half[g->nhalf].k = (uint8_t)k; g->half[g->nhalf].a = *a; g->half[g->nhalf++].b = *b;
                a->z = 1; b->k = J_NOP; b->fr = b->fw = 0; b->dpos = 0; b->rm = 0;
                break;
            }
            m = b;                                              /* the one between: registers only, others than these */
            if (m->k != J_ALU || m->rm == J_NONE || m->z != 2 || m->rm == a->reg || (!m->imm && m->reg == a->reg)) break;
            { unsigned d = m->dir ? m->reg : m->rm; if (d == a->base || d == a->idx || d == X86_ESP) break; }
        }
    }
}
static uint32_t j86_flags_at(x86cpu *c, uint32_t eip, int depth);
static uint32_t j86_flags_in(x86cpu *c, uint32_t eip, int depth, uint32_t *passed, uint32_t *own)
{
    uint32_t open = JF_ALL | JF_FAR, want = 0;
    uint8_t buf[16];
    j86_op o;
    int n;
    for (n = 0; n < J86_AHEAD && open; n++) {
        const uint8_t *p = eip - c->hle_base < c->hle_count ? NULL : j86_fetch(c, eip, buf);
        if (!p) return want | (open & JF_ALL);
        j86_decode(p, eip, &o);
        if (o.pass) { *passed |= open & JF_ALL; *own |= want | (o.fr & open); want = 0; open &= ~((uint32_t)o.fr * 5u); o.fr = 0; }     /* RCL, RCR: the carry for itself */
        if (o.fr & JF_ALL) { want |= o.fr & JF_ALL & open; open &= ~((uint32_t)(o.fr & JF_ALL) * 5u); }
        want |= o.fr & JF_FAR & open;
        open &= ~((uint32_t)o.fw * 5u);
        if (o.k == J_INC) open &= ~(JF_FAR & 4u);
        eip += o.len;
        if (o.k >= J_JCC || o.k == J_BAD) {
            if (!(open & JF_ALL) || (o.fr & JF_FAR & ~3u)) return want;
            if ((o.k == J_JMP || o.k == J_CALL) && depth) { eip = o.val; depth--; continue; }
            if ((o.k == J_JCC || o.k == J_LOOP) && depth) return want | (open & (j86_flags_at(c, o.val, depth - 1) | j86_flags_at(c, eip, depth - 1)));
            return want | (open & JF_ALL);
        }
    }
    return want | (open & JF_ALL);
}
static uint32_t j86_flags_at(x86cpu *c, uint32_t eip, int depth)
{
    uint32_t passed = 0, own = 0, w = j86_flags_in(c, eip, depth, &passed, &own);
    return (w ? w | passed : 0) | own;
}

#ifdef __sh__
/* 1 MB of code on the machine as sold, all of J86_LIMIT with 32 MB */
static unsigned j86_most(void)
{
#ifdef QRX_DC
    static unsigned n;
    if (!n) { uint32_t t; qrx_meminfo(NULL, &t, NULL); n = t > 16u << 20 ? J86_LIMIT / J86_CHUNK : (1u << 20) / J86_CHUNK; }
    if (zip_tight && qrx_ms() - zip_tight < 20000u) return J86_ENOUGH / J86_CHUNK;
    return x86_zip && n < (2u << 20) / J86_CHUNK ? (2u << 20) / J86_CHUNK : n;      /* (pages that are not used can make room, zip_dc.h) */
#else
    return J86_LIMIT / J86_CHUNK;
#endif
}
static uint8_t *j86_space(j86_state *j, unsigned n)
{
    if (j->used + n > J86_CHUNK || !j->chunk) {
        uint8_t *m;
        int fast = j->nall >= 4 && j->nall == j->have && j->evicts && j->back * 3 > j->made && zip_in - j->zipin < 100;     /* a third of the last chunk had been there before: the program needs more, */
        j->zipin = zip_in;                                      /* unless its data does, too */
        j->back = j->made = 0;
        if (fast && j->need < J86_LIMIT / J86_CHUNK / 2) j->need = j->nall + 1;
        if (j->nall < j->have) { j->chunk = j->all[j->nall++]; j->used = 0; return j->chunk; }
        if (j->nall >= J86_ENOUGH / J86_CHUNK) {
#ifdef __linux__
            return NULL;
#else
            extern void qrx_meminfo(uint32_t *freeb, uint32_t *total, uint32_t *vfree);
            uint32_t f, a, v;
            qrx_meminfo(&f, &a, &v);
            if (f < 900u * 1024 && !(f > 300u * 1024 && zip_cold(24, 0) >= 20)) {
                unsigned got;
                if (!fast) return NULL;
                zip_main = 1; got = zip_some(24, 1); zip_main = 0;
                if (got < 20) return NULL;
            }
#endif
        }
        if (j->nall >= (j->need > j86_most() ? j->need : j86_most()) || !(m = (uint8_t *)J86_NEW(J86_CHUNK))) return NULL;
        j->all[j->nall++] = j->chunk = m; j->used = 0; j->have = j->nall;
    }
    return j->chunk + j->used;
}
static j86_block *j86_find(j86_state *j, uint32_t eip)
{
    j86_block *b = j->hash[(eip ^ eip >> 11) & (J86_BLOCKS - 1)];
    while (b && b->eip != eip) b = b->hnext;
    return b;
}
static void j86_link(j86_exit *x, j86_block *b) { j86_aim(x, b->code); x->next = b->in; b->in = x; }
/* flat memory: writes to the page of a are seen, or do not happen */
static int j86_codeok(x86cpu *c, uint32_t a) { x86page *p = pg(c, a); return a < c->j_r5 || !p || (p->flags & X86_PG_TEXT); }
static int j86_topnow;                   /* how deep the x87 stack is where the block to translate begins */
/* the compilers' function for (int)double: rounds towards 0, EDX:EAX = ST(0), popped */
static int j86_isftol(x86cpu *c, uint32_t a)
{
    static const uint8_t is[] = { 0x55, 0x8B, 0xEC, 0x83, 0xC4, 0xF4, 0x9B, 0xD9, 0x7D, 0xFE, 0x9B, 0x66, 0x8B, 0x45, 0xFE, 0x80, 0xCC, 0x0C, 0x66, 0x89, 0x45, 0xFC, 0xD9, 0x6D, 0xFC, 0xDF, 0x7D, 0xF4,
                                  0xD9, 0x6D, 0xFE, 0x8B, 0x45, 0xF4, 0x8B, 0x55, 0xF8, 0xC9, 0xC3 };
    x86page *p = pg(c, a);
    uint32_t o = a & X86_PAGE_MASK;
    unsigned i, k = 0;
    if (a - c->hle_base < c->hle_count || !p || o > X86_PAGE_SIZE - sizeof is || p->mem[o] != 0x55) return 0;
    for (i = 0; i < sizeof is; i++) { if (is[i] == 0x9B && p->mem[o + k] != 0x9B) continue; if (p->mem[o + k++] != is[i]) return 0; }
    return 1;
}
static uint32_t j86c_ftop(x86cpu *c, uint32_t a, uint32_t b, uint32_t k)
{
    j86_state *j = c->j_state;
    j86_block *x = j86_find(j, a);
    uint8_t *n = &j->ftop[(a ^ a >> 8) & 255];
    (void)k;
    j86_rotate(c, (int)b);
    if (*n < 255 && (++*n == 8 || *n == 64) && x) j86_kill(j, x);      /* maybe it starts better at another depth */
    return 0;
}
static j86_block *j86_translate(x86cpu *c, uint32_t eip)
{
    static j86_gen gen;
    j86_state *j = c->j_state;
    j86_gen *g = &gen;
    se_t *e = &j->e;
    uint8_t buf[16], *to;
    const uint8_t *p;
    uint32_t a = eip, live, evicts = 0;
    unsigned i, n, count, entry, exits = 0, size, jumps = 0, round = 0, top = 0;
    j86_block *b, *t;
    j86_exit *x[J86_EXITS];
    static int depth;
    j86_patch *t2;
    j86_pref *r;
    J86_COUNT(trans); J86_COUNT(again[(eip ^ eip >> 12) & 4095]);
    if (eip >= 0xFFFFF000u) return NULL;                        /* J86_DEAD is there */
    if (j->churn[eip >> 12 & 255] >= 100) return NULL;          /* data and code too close together */
    memset(g, 0, offsetof(j86_gen, op)); g->e = e; g->c = c; g->nsite = g->npat = 0; g->nhalf = 0;
    e->n = e->np = e->nf = e->nc = 0; e->label = 0; e->bad = 0;
    for (n = 0; n < (round ? J86_OPS : J86_MAX); ) {
        j86_op *o = &g->op[n];
        if (a - c->hle_base < c->hle_count || !(p = j86_fetch(c, a, buf))) { memset(o, 0, sizeof *o); o->k = J_BAD; o->eip = a; o->fr = JF_ALL; }
        else j86_decode(p, a, o);
        if (j->nsoft) {
            j86_softw *w;
            if (o->ipos && (w = j86_soft(j, a + o->ipos)) && w->n == (o->ib ? 1 : 4)) o->soft |= 1;
            if (o->dpos && (w = j86_soft(j, a + o->dpos)) && w->n == 4) o->soft |= 2;
        }
        if ((o->k == J_PUSHA || o->k == J_POPA) && !c->flat) o->k = J_EXEC;
        if (c->flat && j86_espsafe(o) == 1) { o->k = J_EXEC; o->fr = JF_ALL; o->fw = 0; o->pass = 0; }     /* (ESP may lose its alignment) */
        if (o->k == J_CALL && j86_isftol(c, o->val)) { o->k = J_FTOL; o->fr = 0; o->fw = JF_ALL; o->rm = 0; }
        n++; a += o->len;
        if (o->k == J_JCC && o->val > o->eip && jumps++ < J86_EXITS - 3) continue;          /* on where it does not jump */
        if (a > top) top = a;
        if (o->k == J_JCC && o->val == eip && n + (round ? round : n) <= J86_OPS && jumps++ < J86_EXITS - 3) {  /* a small loop: once more, and out when it does not jump */
            if (!round) round = n;
            o->cc ^= 1; o->val = a; o->dir = 1; a = eip; continue;
        }
        if (o->k >= J_JCC || o->k == J_BAD) break;
    }
    if (g->op[0].k == J_BAD) return NULL;
    if (c->flat && !(j86_codeok(c, eip) && j86_codeok(c, top - 1))) x86_unflat(c, "code among the data", eip);
    if (j->nsoft) j86_soft_other(c, g->op, n);
again:
    while (g->nhalf) { g->nhalf--; g->op[g->half[g->nhalf].i] = g->half[g->nhalf].a; g->op[g->half[g->nhalf].k] = g->half[g->nhalf].b; }
    if (g->op[n - 1].k < J_JCC && g->op[n - 1].k != J_BAD) {    /* the block ends before the program's does */
        j86_op *o = &g->op[n];
        memset(o, 0, sizeof *o); o->k = J_JMP; o->val = o->eip = g->op[n - 1].eip + g->op[n - 1].len; n++;
    }
    {
        j86_op *o = &g->op[n - 1];
        switch (o->k) {
        case J_JCC: case J_LOOP: live = j86_flags_at(c, j86_after(g, o), 1); break;
        case J_JMP: case J_CALL: live = j86_flags_at(c, o->val, 1); break;
        default: live = 0;                                      /* (what they want themselves is in fr) */
        }
        for (i = n; i--; ) {
            if (g->op[i].k == J_ALU && g->op[i].imm && g->op[i].rm == X86_ESP && g->op[i].z == 2 && (g->op[i].alu == 0 || g->op[i].alu == 5)) live &= JF_ALL;
            if (g->op[i].k == J_INC) live &= ~(JF_FAR & 4u);
            if (g->op[i].k == J_BT) live &= ~(JF_FAR & 8u);     /* (BT leaves the others undefined) */
            g->live[i] = JF_NEAR(live); g->out[i] = 0;
            if (g->op[i].k == J_JCC || g->op[i].k == J_LOOP) { uint32_t l = g->op[i].val - eip - 1 < top - eip - 1 ? JF_ALL : j86_flags_at(c, g->op[i].val, 1); live |= l; g->out[i] = JF_NEAR(l); }  /* (a constant there may change) */
            if (g->op[i].k == J_BT) g->op[i].fr = JF_NEAR(live) & JF_R ? JF_ALL : 0;
            else if (g->op[i].pass) g->op[i].fr = live ? JF_ALL : g->op[i].k == J_SH && (g->op[i].alu == 2 || g->op[i].alu == 3) ? JF_C : 0;
            live = (live & ~((uint32_t)g->op[i].fw * 5u)) | g->op[i].fr;
        }
    }
    j86_halves(g, n);
    g->pf.f = g->pf.c = j86_nowr; g->pf.tlf = -1; g->exits = 0; g->pl = J_NONE;
    g->next = n; g->fs = g->t = -1;
    memset(&g->fp, 0, sizeof g->fp); memset(g->fp.slot, -1, sizeof g->fp.slot);
    g->fp.guess = j86_topnow; g->fp.no = 0;
    for (i = 0; i < n; i++) if (g->op[i].xop == 0xDF && g->op[i].rm == J_NONE && g->op[i].reg == 5) g->fp.ints = 1;
    g->flat = c->flat; j86_pairs(g, n); g->ev = 0; g->al = 1u << X86_ESP; g->hi = 0; memset(g->low, 0, sizeof g->low);
    if (g->flat) { se_own(e, 0); se_own(e, 0); }                /* before the first site */
    count = n - (g->op[n - 1].k == J_BAD || !g->op[n - 1].len);  /* the end of a block may be no instruction of the program */
    g->count = count; g->start = entry = e->n; e->label = e->n + 1; e->keep = C_RW;
    S_ADDI(-(int)count, 3);
    for (i = 0; i + 1 < n; i++) {
        if (se_size(e) > 760 && g->t < 0) {                     /* the literals would get too far away: end here */
            n = i; e->n = e->np = e->nf = e->nc = 0; e->label = 0; e->bad = 0; g->nsite = g->npat = 0;
            if (round && n >= round) { j86_op *o = &g->op[(n = n / round * round) - 1]; if (o->dir) { o->cc ^= 1; o->val = eip; o->dir = 0; } round = 0; }
            goto again;
        }
        j86_one(g, &g->op[i]);
        if (g->later) j86_pfset(g, &g->op[i]);
        if (g->op[i].k == J_JCC) g->pf.tlf = -1;
        if (!g->live[i]) g->pf.f.lf = -1;
        if (g->flat) { j86_learn2(g, &g->op[i]); j86_learn(g, &g->op[i]); g->al |= 1u << X86_ESP; }
    }
    if (g->pl != J_NONE) { j86_join(g, g->pl); g->pl = J_NONE; }
    j86_end(g, &g->op[n - 1]); exits = g->exits;
    j86_flush(g, 0);
    for (i = 0; i < exits; i++) {
        g->stub[i] = e->n * 2;
        se_mova(e, g->ext[i]); se_ldlit(e, J86_LIT(j86_x_unlinked), 1); S_JMP(1); S_NOP();
    }
    { const j86_op *o = &g->op[n - 1]; if (!e->nc && (round || !j->evicts || o->k == J_LOOP || (o->k == J_JCC && o->val <= o->eip && o->val + 512 > o->eip))) se_order(e, g->stub, exits); }    /* takes a while: with little room only for loops */
    size = se_size(e);
    if (!(to = j86_space(j, size + sizeof *b + 2 * sizeof *r + g->npat * sizeof *t2 + 32)) && !(j86_evict(j) && (to = j->chunk))) {
        j86_drop(c, 1);
        memset(j->warm, 0, sizeof j->warm);                     /* only what runs often comes back */
        j->warmth = j->warmth < 80 ? j->warmth * 3 : 240;
        if (!(to = j86_space(j, size + sizeof *b + 2 * sizeof *r + g->npat * sizeof *t2 + 32))) return NULL;
    }
    b = (j86_block *)(void *)to; r = (j86_pref *)(b + 1); t2 = (j86_patch *)(r + 2); to = (uint8_t *)(((uintptr_t)(t2 + g->npat) + 31) & ~(uintptr_t)31);
    if (!se_done(e, to)) {
        if (n <= 2) return NULL;
        n = (n + 1) / 2; e->n = e->np = e->nf = e->nc = 0; e->label = 0; e->bad = 0; g->nsite = g->npat = 0;
        goto again;
    }
    j->used = (unsigned)((to + size - j->chunk + 7) & ~7u);
    j->blocks++; j->bytes += size; j->made++;
    { unsigned h = (eip ^ eip >> 12) & 4095; if (j->gone[h >> 5] >> (h & 31) & 1) { j->back++; j->gone[h >> 5] &= ~(1u << (h & 31)); } }
    b->eip = eip; for (b->end = eip, i = 0; i < n; i++) if (g->op[i].eip + g->op[i].len > b->end) b->end = g->op[i].eip + g->op[i].len; if (b->end == b->eip) b->end++;
    b->code = to + entry * 2; b->in = NULL;
    { j86_block **h = &j->hash[(eip ^ eip >> 11) & (J86_BLOCKS - 1)]; b->hnext = *h; *h = b; }
    for (i = 0; i < 2; i++) {
        uint32_t at = i ? b->end - 1 : b->eip;
        x86page *q = pg(c, at);
        if (i && at >> 12 == b->eip >> 12) break;
        r[i].b = b; r[i].next = j->page[at >> 12 & 255]; j->page[at >> 12 & 255] = &r[i];
        if (q && !(q->flags & X86_PG_CODE)) {
            q->flags |= X86_PG_CODE;
            c->tlb_wtag[at >> 12 & 63] = 0;
            j86_forget_page(c, at);
        }
    }
    to += e->n * 2;                                             /* the literals */
    for (i = 0; i < g->nsite; i++) { j86_site *s = (j86_site *)(void *)(to + g->site[i] * 4); s->next = j->sites; j->sites = s; }
    for (i = 0; i < g->npat; i++, t2++) {
        j86_softw *w = j86_soft(j, g->pat[i].a);
        if (!w) { j86_kill(j, b); break; }                      /* (cannot be) */
        t2->b = b; t2->lit = (uint32_t *)(void *)(to + g->pat[i].lit * 4); t2->sx = g->pat[i].sx; t2->next = w->l; w->l = t2;
    }
    n = e->n * 2; to -= n;
    for (i = 0; i < exits; i++) {
        x[i] = (j86_exit *)(void *)(to + n + g->ext[i] * 4);
        x[i]->code = x[i]->stub = to + g->stub[i]; x[i]->at = (uint16_t *)(void *)to + g->at[i];
    }
    /* The blocks it leads to, if they have run before: then the jumps to them can be short. (gen and j->e are used again.) */
    for (i = 0; i < exits; i++) {
        uint32_t at = x[i]->eip, drops = j->flushes;
        if (!i) evicts = j->evicts;
        if (!at) continue;
        if (!(t = j86_find(j, at)) && depth < 6 && j->churn[at >> 12 & 255] < 3 && j->warm[(at ^ at >> 12) & 4095] > (j->warmth > J86_WARM ? j->warmth / 2 : 0) && j86_fetch(c, at, buf)) {
            int8_t was[J86_EXITS]; memcpy(was, g->exttop, sizeof was);
            j86_topnow = was[i];
            depth++; t = was[i] < 0 ? NULL : j86_translate(c, at); depth--; memcpy(g->exttop, was, sizeof was);
            if (drops != j->flushes || j->evicts - evicts >= 2) return NULL;        /* (this block, too, may be gone) */
        }
        if (t && b->eip != J86_DEAD && t->eip != J86_DEAD) { j86_early = 1; j86_link(x[i], t); j86_early = 0; }
    }
    J86_SYNC(to, size);
    return b;
}
/* runs at most max instructions; returns how many */
static unsigned jit86(x86cpu *c, uint32_t stop, unsigned max)
{
    j86_state *j = c->j_state;
    j86_block *b;
    j86_exit *link = NULL;
    if (max > 0x10000000u) max = 0x10000000u;
    c->j_left = (int32_t)max;
    if (c->sbase[X86_DS] | c->sbase[X86_SS] | c->sbase[X86_CS] | c->sbase[X86_ES]) return 0;
    if (!j) {
        if (c->j_off || !(j = (j86_state *)calloc(1, sizeof *j))) { c->j_off = 1; return fast86(c, stop, max); }
        __asm__("sts fpscr,%0" : "=r"(j86_fpscr));
        c->j_state = j; j->warmth = J86_WARM; c->j_tab = (uint32_t *)j->jump; J86_EMPTY(j);
        if (!c->flat) c->j_r5 = 0xFFFFF003u;
    }
#ifdef J86_STAT
    {
        static uint32_t last, runs; uint32_t t = qrx_ms();
        runs++;
        if (t - last > 2500u) {
            unsigned i, m = 0; for (i = 0; i < 4096; i++) if (j86_n.again[i] > 1) m += j86_n.again[i] - 1;
            fprintf(stderr, "STAT %lu ms: runs %lu, translated %lu (%u again), blocks %lu killed %lu flushes %lu, chunks %u of %u, warm %u, zip %u in %u out %u, interpreted %lu; slow", (unsigned long)(t - last), (unsigned long)runs, (unsigned long)j86_n.trans, m,
                (unsigned long)j->blocks, (unsigned long)j->killed, (unsigned long)(j->flushes * 1000 + j->evicts), j->nall, j86_most(), j->warmth, zip_pages, zip_in, zip_out, (unsigned long)j86_n.miss);
            for (i = 0; i < 9; i++) fprintf(stderr, " %lu", (unsigned long)j86_n.slow[i]);
            fprintf(stderr, "\n");
            j86_stat_top("exec", j86_n.op, 512, NULL); j86_stat_top("fp", j86_n.fp, 2048, NULL); j86_stat_top("cond", j86_n.cond, 256, NULL); j86_stat_top("shift", j86_n.shift, 64, NULL);
            {                                                   /* the samples of the kernel's profile, by block */
                extern int qrx_prof_at(int i, uint32_t *pc);
                static struct { uint32_t eip, n, end; } hot[300]; unsigned nh = 0, k; uint32_t pc; int s; static int done;
                for (s = 0; qrx_prof_at(s, &pc); s++) {}
                if (s >= 500 && s < 2048 && !done) {
                    done = 1;
                    for (s = 0; qrx_prof_at(s, &pc); s++) {
                        j86_block *best = NULL, *b2; unsigned q;
                        for (q = 0; q < j->nall && pc - (uint32_t)j->all[q] >= J86_CHUNK; q++) {}
                        if (q == j->nall) continue;
                        for (i = 0; i < J86_BLOCKS; i++) for (b2 = j->hash[i]; b2; b2 = b2->hnext) if ((uint32_t)b2->code <= pc && (!best || b2->code > best->code)) best = b2;
                        if (!best) continue;
                        for (k = 0; k < nh && hot[k].eip != best->eip; k++) {}
                        if (k == nh) { if (nh == 300) continue; nh++; hot[k].eip = best->eip; hot[k].end = best->end; hot[k].n = 0; }
                        hot[k].n++;
                    }
                    for (i = 0; i < nh; i++) if (hot[i].n > 2) fprintf(stderr, "HOT %lu %lx %lx\n", (unsigned long)hot[i].n, (unsigned long)hot[i].eip, (unsigned long)hot[i].end);
                    for (i = 0; i < nh && i < 12; i++) { unsigned m2 = 0; for (k = 0; k < nh; k++) if (hot[k].n > hot[m2].n) m2 = k; if (!hot[m2].n) break; { j86_block *bb = j86_find(j, hot[m2].eip); if (bb && i < 5) { fprintf(stderr, "SH4 %lx ", (unsigned long)hot[m2].eip); for (k = 0; k < 420; k++) fprintf(stderr, "%04x", ((uint16_t *)bb->code)[k]); fprintf(stderr, "\n"); } } fprintf(stderr, "CODE %lx ", (unsigned long)hot[m2].eip); hot[m2].n = 0; for (k = hot[m2].eip; k < hot[m2].end && k < hot[m2].eip + 200; k++) { uint8_t by = 0; x86_read_mem(c, k, &by, 1); fprintf(stderr, "%02x", by); } fprintf(stderr, "\n"); }
                }
            }
            memset(&j86_n, 0, sizeof j86_n); last = t; runs = 0;
        }
    }
#endif
    if (stop < 0xFFFF0000u) return fast86(c, stop, max);        /* a place to stop at within the program */
    while (c->j_left > 0 && c->eip != stop) {
        uint32_t eip = c->eip;
        if (eip - c->hle_base < c->hle_count) break;
        if (c->flat && (c->r[X86_ESP] & 3)) {                   /* until it is a multiple of 4 again */
            unsigned k = fast86(c, stop, c->j_left < 8 ? (unsigned)c->j_left : 8);
            c->j_left -= (int32_t)k; link = NULL;
            if (!k) break;
            continue;
        }
        if (!(b = j86_find(j, eip))) {
            uint8_t *w = &j->warm[(eip ^ eip >> 12) & 4095];
            uint32_t drops = j->flushes + j->evicts;
            if (*w >= j->warmth) { j86_topnow = c->top & 7; b = j86_translate(c, eip); } else ++*w;
            if (drops != j->flushes + j->evicts) link = NULL;
            if (!b) {
                unsigned k = fast86(c, stop, c->j_left < 24 ? (unsigned)c->j_left : 24);
                c->j_left -= (int32_t)k; link = NULL;
#ifdef J86_STAT
                j86_n.miss += k;
#endif
                if (!k) break;
                continue;
            }
        }
        if (link && link->eip == eip) j86_link(link, b);
        else { j86_jump *t = &j->jump[eip & (J86_HASH - 1)]; t->eip = eip; t->code = b->code; }
        c->j_link = 0; c->j_bail = 0;
        {
            int32_t before = c->j_left;
            j86_enter(b->code, c);
            if (c->j_bail) break;
            if (c->j_left == before && c->eip == eip) break;    /* the block is longer than the time left */
        }
        link = (j86_exit *)(uintptr_t)c->j_link;
        if (link && link->code != link->stub) link = NULL;
    }
    return (unsigned)((int32_t)max - c->j_left);
}
#endif
