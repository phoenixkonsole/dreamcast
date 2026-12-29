/* 68000 instructions to SH-4 code, and the loop around it (see jit68.h).
 * An instruction first does what may fail (its accesses), then changes registers and flags.
 * R4: addresses, then operand A; R2: values read, operand B; R1, R0: at hand. */
#define S_XTRCT(m, n) se(e, 0x200D | (n) << 8 | (m) << 4)
enum { J_LD, J_ST = 3, J_EX = 6, J_QT };
static const uint8_t j68_hr[16] = { 8, 9, 10, 11, 7, 0, 0, 0, 12, 13, 0, 0, 0, 5, 0, 14 };     /* 0: in memory */
#define J68_AT(g) (((g) - 5) * 4)       /* from R6 */
enum { J68_N = 44, J68_Z = 48, J68_V = 52, J68_CF = 56, J68_X = 60 };
typedef struct { uint16_t b1, b2, back, next; uint32_t pc; uint8_t kind, areg, val, len; } j68_cold;
typedef struct {
    se_t *e;
    F68 *s;
    j68_op op[J68_MAX + 1], *o;
    uint8_t live[J68_MAX + 1];
    j68_cold cold[SE_COLD];
    unsigned ncold, ext[2], stub[2], next;
    uint32_t known;                     /* the address in R4, when it is a constant within the memory */
    int t;                              /* the condition of the next instruction is in T: true when T == t; -1: no */
} j68_gen;
static uint8_t *const j68_slow[6] = { j68_x_ld1, j68_x_ld2, j68_x_ld4, j68_x_st1, j68_x_st2, j68_x_st4 };
#define J68_LIT(p) se_word(e, J68_HOST(p))
#define e (g->e)
static void j68_flush(j68_gen *g, int inside)
{
    unsigned i, over = 0;
    if (!g->ncold) return;
    if (inside) { over = se_bra(e); S_NOP(); }
    for (i = 0; i < g->ncold; i++) {
        j68_cold *k = &g->cold[i];
        se_here(e, k->b1); if (k->b2) se_here(e, k->b2);
        se_const(e, k->pc, 1);
        if (k->kind == J_QT) { se_ldlit(e, J68_LIT(j68_x_quit), 0); S_JMP(0); S_NOP(); continue; }
        if (k->kind == J_EX) { S_MOV(1, 4); S_ADDI(k->len, 4); se_ldlit(e, J68_LIT(j68_x_exec), 0); S_JSR(0); S_NOP(); se_to(e, se_bra(e), k->back); S_NOP(); continue; }
        if (k->kind >= J_ST && k->val != 2) S_MOV(k->val, 2);
        se_ldlit(e, J68_LIT(j68_slow[k->kind]), 0);
        S_JSR(0); if (k->areg != 4) S_MOV(k->areg, 4); else S_NOP();
        se_to(e, se_bra(e), k->back); if (k->kind < J_ST && k->val != 2) S_MOV(2, k->val); else S_NOP();
    }
    g->ncold = 0;
    if (inside) se_here(e, over);
}
static void j68_room(j68_gen *g) { if (g->ncold && e->n - g->cold[0].b1 + g->ncold * 9u > 64) j68_flush(g, 1); }
static j68_cold *j68_newcold(j68_gen *g, unsigned kind, unsigned areg, unsigned val)
{
    j68_cold *k = &g->cold[g->ncold < SE_COLD - 1 ? g->ncold++ : (e->bad = 1, 0)];
    k->kind = (uint8_t)kind; k->areg = (uint8_t)areg; k->val = (uint8_t)val; k->pc = g->o->pc; k->len = g->o->len; k->b2 = 0; k->back = 0;
    return k;
}
/* the bits an address in the fast part of the memory (a power of two) does not have */
static uint32_t j68_mask(j68_gen *g, unsigned z)
{ uint32_t t = g->s->top + 4, k = 0x80000000u; while (k > t) k >>= 1; return ~(k - 1) | (z == 2 ? 3 : z); }
static void j68_test(j68_gen *g, unsigned z, unsigned a) { se_const(e, j68_mask(g, z), 1); S_TST(1, a); }
/* loads leave the value sign-extended; dst may be R1, R2 or a register of the program's */
static void j68_load(j68_gen *g, unsigned z, unsigned a, unsigned dst)
{
    j68_cold *k;
    if (g->known && !(g->known & j68_mask(g, z))) { se_const(e, J68_HOST(g->s->m) + g->known, 0); S_LD(z, 0, dst); k = NULL; }
    else {
        j68_room(g);
        j68_test(g, z, a); k = j68_newcold(g, J_LD + z, a, dst); k->b1 = (uint16_t)se_br(e, 0);
        se_const(e, J68_HOST(g->s->m), 0); S_LDX(z, a, dst);
    }
    if (z) S_SWAPB(dst, dst);
    if (z == 2) { S_SWAPW(dst, dst); S_SWAPB(dst, dst); } else if (z == 1) S_EXTSW(dst, dst);
    if (k) k->back = (uint16_t)e->n;
}
/* sp: an access through A7, where nobody keeps code */
static void j68_store(j68_gen *g, unsigned z, unsigned a, unsigned val, int sp)
{
    j68_cold *k;
    j68_room(g);
    if (g->known && !(g->known & j68_mask(g, z))) {
        se_const(e, J68_HOST(j68.map) + (g->known >> 8), 0); S_LD(0, 0, 0); S_TST(0, 0);
        k = j68_newcold(g, J_ST + z, a, val); k->b1 = (uint16_t)se_br(e, 0);
        sp = 1;
    } else { j68_test(g, z, a); k = j68_newcold(g, J_ST + z, a, val); k->b1 = (uint16_t)se_br(e, 0); }
    if (!sp) { S_MOV(a, 1); S_SHLR8(1); se_const(e, J68_HOST(j68.map), 0); S_LDX(0, 1, 0); S_TST(0, 0); k->b2 = (uint16_t)se_br(e, 0); }
    if (z) { S_SWAPB(val, 1); if (z == 2) { S_SWAPW(1, 1); S_SWAPB(1, 1); } }
    se_const(e, J68_HOST(g->s->m), 0); S_STX(z, z ? 1 : val, a);
    k->back = (uint16_t)e->n;
}
/* a register to read: its place or loaded into tmp */
static unsigned j68_rd(j68_gen *g, unsigned r, unsigned tmp) { if (j68_hr[r]) return j68_hr[r]; S_LDL(6, J68_AT(r), tmp); return tmp; }
/* the low part of src into a register of the program's; src stays. Uses R0. T stays */
static void j68_wr(j68_gen *g, unsigned r, unsigned z, unsigned src)
{
    unsigned h = j68_hr[r];
    if (z == 2) { if (!h) S_STL(src, J68_AT(r), 6); else if (h != src) S_MOV(src, h); return; }
    if (!h) { S_LDL(6, J68_AT(r), 0); h = 0; }
    if (z == 1) { S_XTRCT(src, h); S_SWAPW(h, h); }
    else {                                                      /* swap.b would do, but src may be the register itself */
        S_XOR(src, h); S_SHLR8(h); S_SHLL8(h);                  /* the bytes above, mixed with src's */
        if (src == h) e->bad = 1;
        /* h = (h ^ src) & ~255; ^ src gives the bytes above again and src's low one */
        S_XOR(src, h);
    }
    if (!j68_hr[r]) S_STL(0, J68_AT(r), 6);
}
static void j68_addto(j68_gen *g, unsigned r, uint32_t v)       /* an address register += v; uses R0, R1 */
{
    unsigned h = j68_hr[r];
    if (h) { se_addc(e, v, h, 0); return; }
    S_LDL(6, J68_AT(r), 1); se_addc(e, v, 1, 0); S_STL(1, J68_AT(r), 6);
}
/* the operand's address: in the register returned, R4 or that of a guest register. Uses R0 */
static unsigned j68_addr(j68_gen *g, const j68_ea *a)
{
    unsigned h = a->k == E_ABS || a->r > 15 ? 0 : j68_hr[a->r];
    g->known = a->k == E_ABS ? a->v : 0;
    switch (a->k) {
    case E_IND: case E_INC: return j68_rd(g, a->r, 4);
    case E_DEC: case E_DISP: if (h) S_MOV(h, 4); else S_LDL(6, J68_AT(a->r), 4); se_addc(e, a->k == E_DEC ? 0u - a->v : a->v, 4, 0); return 4;
    case E_IDX: {
        unsigned x = j68_rd(g, a->x, 4);
        if (a->xl) { if (x != 4) S_MOV(x, 4); } else S_EXTSW(x, 4);
        if (a->xs & 2) S_SHLL2(4);
        if (a->xs & 1) S_SHLL(4);
        if (a->r < 16) S_ADD(j68_rd(g, a->r, 0), 4);
        se_addc(e, a->v, 4, 0);
        return 4; }
    }
    se_const(e, a->v, 4);
    return 4;
}
static int j68_sp(const j68_ea *a) { return a->r == 15 && (a->k == E_IND || a->k == E_DEC || a->k == E_INC || (a->k == E_DISP && a->v < 0x400)); }
static void j68_after(j68_gen *g, const j68_ea *a) { if (a->k == E_INC) j68_addto(g, a->r, a->v); else if (a->k == E_DEC) j68_addto(g, a->r, 0u - a->v); }
static int j68_moves(const j68_ea *a, unsigned r) { return (a->k == E_INC || a->k == E_DEC) && a->r == r; }
static int j68_uses(const j68_ea *a, unsigned r) { return a->k == E_IDX ? a->r == r || a->x == r : a->k != E_IMM && a->k != E_ABS && a->r == r; }
/* a source: the register it is in; what is above its size is undefined for a register */
static unsigned j68_src(j68_gen *g, const j68_ea *a, unsigned z, unsigned tmp)
{
    if (a->k <= E_AN) return j68_rd(g, a->r, tmp);
    if (a->k == E_IMM) { se_const(e, a->v, tmp); return tmp; }
    j68_load(g, z, j68_addr(g, a), tmp);
    return tmp;
}
static unsigned j68_ext(j68_gen *g, unsigned z, unsigned r, unsigned to)        /* sign-extended, in `to` when it has to change */
{ if (z == 2) return r; if (z) S_EXTSW(r, to); else S_EXTSB(r, to); return to; }

/* ---- flags */
typedef struct { unsigned keep; int fuse; unsigned cc; } j68_want;
enum { F_LOGIC, F_ADD, F_SUB };
static int j68_fusable(int f, unsigned cc)
{ return f == F_SUB ? cc != 8 && cc != 9 : f == F_ADD ? (cc >= 4 && cc < 8) || cc == 10 || cc == 11 : cc != 4 && cc != 5 && cc != 8 && cc != 9; }
static j68_want j68_wants(j68_gen *g, int f)
{
    unsigned i = (unsigned)(g->o - g->op);
    const j68_op *x = &g->op[i + 1];
    j68_want w = { g->live[i] & g->o->fw, 0, 0 };
    if (w.keep && i + 1 < g->next && (x->k == K_JCC || x->k == K_DBCC || (x->k == K_SCC && x->d.k == E_DN)) && x->cc > 1 && j68_fusable(f, x->cc)) {
        w.fuse = 1; w.cc = x->cc; w.keep = g->live[i + 1] & g->o->fw;
    }
    return w;
}
static int j68_wab(int f, const j68_want *w) { return f && ((w->keep & (JC | JX | JV)) || (w->fuse && w->cc < 16 && !(w->cc == 10 || w->cc == 11) && (f == F_SUB || w->cc < 6))); }
static int j68_wr_(int f, const j68_want *w) { return (w->keep & (JN | JZ)) || (f == F_ADD && ((w->keep & (JC | JX | JV)) || w->fuse)) || (w->fuse && (f == F_LOGIC || w->cc == 10 || w->cc == 11)) || (f && (w->keep & JV)); }
/* stores the flags wanted and leaves the condition of the next instruction in T. A, B, R sign-extended; not R0. */
static void j68_flags(j68_gen *g, int f, const j68_want *w, unsigned z, unsigned A, unsigned B, unsigned R)
{
    unsigned k = w->keep, neg;
    if (k & JN) S_STL(R, J68_N, 6);
    if (k & JZ) S_STL(R, J68_Z, 6);
    if (f == F_LOGIC) {
        if (k & (JV | JC)) { S_MOVI(0, 0); if (k & JV) S_STL(0, J68_V, 6); if (k & JC) S_STL(0, J68_CF, 6); }
    } else {
        if (k & (JC | JX)) { if (f == F_SUB) S_CMPHI(A, B); else S_CMPHI(R, A); S_MOVT(0); if (k & JC) S_STL(0, J68_CF, 6); if (k & JX) S_STL(0, J68_X, 6); }
        if (k & JV) {
            /* A >= B and R >= 0 disagree, or R >= A and B >= 0 (SUBV and ADDV are wrong in some emulators) */
            if (z == 2) { if (f == F_SUB) S_CMPGE(B, A); else S_CMPGE(A, R); S_MOVT(0); if (f == F_SUB) S_CMPPZ(R); else S_CMPPZ(B); se(e, 0x4024); S_ADDI(1, 0); S_SHLR(0); S_ANDI(1); }
            else { S_MOV(A, 0); if (f == F_SUB) S_SUB(B, 0); else S_ADD(B, 0); S_CMPEQ(0, R); S_MOVT(0); S_XORI(1); }
            S_STL(0, J68_V, 6);
        }
    }
    if (!w->fuse) return;
    neg = w->cc & 1;                    /* T is the condition of the even code: taken when T != neg; some give the odd one */
    if (w->cc == 10 || w->cc == 11) { S_CMPPZ(R); g->t = !neg; return; }
    if (f == F_SUB) {
        switch (w->cc >> 1) {
        case 1: S_CMPHI(B, A); g->t = !neg; return;             /* A > B */
        case 2: S_CMPHS(B, A); g->t = !neg; return;             /* A >= B */
        case 3: S_CMPEQ(B, A); g->t = neg; return;
        case 6: S_CMPGE(B, A); g->t = !neg; return;
        default: S_CMPGT(B, A); g->t = !neg; return;
        }
    }
    if (f == F_ADD && w->cc < 6) { S_CMPHI(R, A); g->t = neg; return; }          /* the carry */
    if (w->cc >= 14) { S_CMPPL(R); g->t = !neg; return; }
    if (w->cc >= 12) { S_CMPPZ(R); g->t = !neg; return; }
    S_TST(R, R); g->t = neg;                                    /* HI and NE: not 0 */
}
/* the condition in T: true when T == the result. Uses R0, R1 */
static int j68_cond(j68_gen *g, unsigned cc)
{
    int neg = cc & 1, t = g->t;
    g->t = -1;
    if (t >= 0) return t;
    switch (cc >> 1) {
    case 1: S_LDL(6, J68_Z, 1); S_LDL(6, J68_CF, 0); S_TST(1, 1); S_MOVT(1); S_OR(0, 1); S_TST(1, 1); return !neg;
    case 2: S_LDL(6, J68_CF, 0); S_TST(0, 0); return !neg;
    case 3: S_LDL(6, J68_Z, 0); S_TST(0, 0); return neg;
    case 4: S_LDL(6, J68_V, 0); S_TST(0, 0); return !neg;
    case 5: S_LDL(6, J68_N, 0); S_CMPPZ(0); return !neg;
    case 6: S_LDL(6, J68_N, 0); S_LDL(6, J68_V, 1); S_SHLL(0); S_MOVT(0); S_CMPEQ(0, 1); return !neg;
    default: S_LDL(6, J68_N, 0); S_LDL(6, J68_V, 1); S_SHLL(0); S_MOVT(0); S_XOR(0, 1); S_LDL(6, J68_Z, 0); S_TST(0, 0); S_MOVT(0); S_OR(0, 1); S_TST(1, 1); return !neg;
    }
}

/* ---- the instructions */
static void j68_op2(j68_gen *g, unsigned alu, unsigned s, unsigned d)
{ switch (alu) { case A_ADD: S_ADD(s, d); break; case A_AND: S_AND(s, d); break; case A_OR: S_OR(s, d); break; case A_EOR: S_XOR(s, d); break; default: S_SUB(s, d); } }
static void j68_exec(j68_gen *g, j68_op *o)
{ se_const(e, o->pc, 1); S_MOV(1, 4); S_ADDI(o->len, 4); se_ldlit(e, J68_LIT(j68_x_exec), 0); S_JSR(0); S_NOP(); }
static void j68_g_alu(j68_gen *g, j68_op *o)                    /* the result to Dn, or only compared with it */
{
    unsigned z = o->z, a, b, r, d = o->d.r, h = j68_hr[d];
    int f = o->alu == A_ADD ? F_ADD : o->alu <= A_CMP ? F_SUB : F_LOGIC, cmp = o->alu == A_CMP, ab, nr;
    j68_want w = j68_wants(g, f);
    ab = j68_wab(f, &w); nr = j68_wr_(f, &w);
    if (cmp && o->s.k == E_IMM && !o->s.v && w.fuse && !w.keep && w.cc >= 6) {          /* against 0 */
        r = j68_ext(g, z, j68_rd(g, d, 1), 1); j68_flags(g, F_LOGIC, &w, z, r, r, r); return;
    }
    if (!cmp && !ab && !nr && z == 2 && h && o->s.k == E_IMM && f) { se_addc(e, f == F_ADD ? o->s.v : 0u - o->s.v, h, 0); return; }
    b = j68_src(g, &o->s, z, 2);
    j68_after(g, &o->s);
    if (cmp) {
        if (!ab && !nr) return;
        a = j68_ext(g, z, j68_rd(g, d, 4), 4); b = j68_ext(g, z, b, 2); r = 1;
        if (nr) { S_MOV(a, 1); S_SUB(b, 1); j68_ext(g, z, 1, 1); }
        j68_flags(g, F_SUB, &w, z, a, b, r);
        return;
    }
    if (z == 2) {
        if (h) { r = h; a = h; if (ab) { S_MOV(h, 4); a = 4; if (b == h) b = 4; } j68_op2(g, o->alu, b, h); }
        else { S_LDL(6, J68_AT(d), 4); a = 4; S_MOV(4, 1); j68_op2(g, o->alu, b, 1); S_STL(1, J68_AT(d), 6); r = 1; }
        j68_flags(g, f, &w, 2, a, b, r);
        return;
    }
    a = j68_rd(g, d, 4);
    S_MOV(a, 1); j68_op2(g, o->alu, b, 1);
    if (ab) { a = j68_ext(g, z, a, 4); b = j68_ext(g, z, b, 2); }
    j68_wr(g, d, z, 1);
    if (nr) j68_ext(g, z, 1, 1);
    j68_flags(g, f, &w, z, a, b, 1);
}
static void j68_g_alum(j68_gen *g, j68_op *o)                   /* memory op= Dn or a constant */
{
    unsigned z = o->z, a, b;
    int f = o->alu == A_ADD ? F_ADD : o->alu <= A_CMP ? F_SUB : F_LOGIC, cmp = o->alu == A_CMP, ab;
    j68_want w = j68_wants(g, f);
    ab = j68_wab(f, &w);
    a = j68_addr(g, &o->d);
    j68_load(g, z, a, 2);
    if (cmp) {
        j68_after(g, &o->d);
        if (o->s.k == E_IMM && !o->s.v && w.fuse && !w.keep && w.cc >= 6) { j68_flags(g, F_LOGIC, &w, z, 2, 2, 2); return; }
        b = o->s.k == E_IMM ? (se_const(e, o->s.v, 4), 4) : j68_ext(g, z, j68_rd(g, o->s.r, 4), 4);
        if (j68_wr_(f, &w)) { S_MOV(2, 1); S_SUB(b, 1); j68_ext(g, z, 1, 1); }
        j68_flags(g, F_SUB, &w, z, 2, b, 1);
        return;
    }
    if (o->s.k == E_IMM && f) se_addc(e, f == F_ADD ? o->s.v : 0u - o->s.v, 2, 0);
    else { b = o->s.k == E_IMM ? (se_const(e, o->s.v, 1), 1) : j68_rd(g, o->s.r, 1); j68_op2(g, o->alu, b, 2); }
    j68_store(g, z, a, 2, j68_sp(&o->d));
    if (ab) {                                                   /* the operands once more: A from the result */
        b = o->s.k == E_IMM ? (se_const(e, o->s.v, 1), 1) : j68_ext(g, z, j68_rd(g, o->s.r, 1), 1);
        if (b != 1) S_MOV(b, 1);
        if (o->d.k == E_INC || o->d.k == E_DEC) { S_MOV(1, 4); j68_after(g, &o->d); S_MOV(4, 1); }
        S_MOV(2, 4); if (f == F_ADD) S_SUB(1, 4); else S_ADD(1, 4);
        j68_ext(g, z, 4, 4); j68_ext(g, z, 2, 2);
        j68_flags(g, f, &w, z, 4, 1, 2);
        return;
    }
    j68_after(g, &o->d);
    if (j68_wr_(f, &w)) j68_ext(g, z, 2, 2);
    j68_flags(g, f, &w, z, 4, 1, 2);
}
static void j68_logic(j68_gen *g, unsigned z, unsigned r)       /* N and Z from r, V = C = 0. Uses R1, R0 */
{ j68_want w = j68_wants(g, F_LOGIC); if (w.fuse || w.keep) { if (w.fuse || (w.keep & (JN | JZ))) r = j68_ext(g, z, r, 1); j68_flags(g, F_LOGIC, &w, z, r, r, r); } }
static void j68_g_move(j68_gen *g, j68_op *o)
{
    unsigned z = o->z, v, a;
    if (o->d.k == E_DN) {
        unsigned h = z == 2 ? j68_hr[o->d.r] : 0;
        if (h && o->s.k > E_AN) { v = j68_src(g, &o->s, 2, h); j68_after(g, &o->s); }
        else { v = j68_src(g, &o->s, z, 2); j68_after(g, &o->s); if (z == 0 && v == j68_hr[o->d.r]) ; else j68_wr(g, o->d.r, z, v); }
        j68_logic(g, z, v);
        return;
    }
    if ((o->s.k == E_INC || o->s.k == E_DEC) && j68_uses(&o->d, o->s.r)) { j68_exec(g, o); return; }
    v = j68_src(g, &o->s, z, 2);
    a = j68_addr(g, &o->d);
    j68_store(g, z, a, v, j68_sp(&o->d));
    j68_after(g, &o->s);
    if (o->s.k <= E_AN && j68_moves(&o->d, o->s.r) && j68_hr[o->s.r]) { S_MOV(v, 2); v = 2; }
    j68_after(g, &o->d);
    j68_logic(g, z, v);
}
static void j68_push(j68_gen *g, unsigned v) { g->known = 0; S_MOV(14, 4); S_ADDI(-4, 4); j68_store(g, 2, 4, v, 1); S_MOV(4, 14); }
static void j68_g_movem(j68_gen *g, j68_op *o)
{
    unsigned i, n = (unsigned)__builtin_popcount(o->list), r = o->s.r, at = 0;
    int load = o->op >> 10 & 1;
    j68_cold *k;
    if (o->z != 2 || !n || !((load && o->s.k == E_INC && !(o->list >> r & 1)) || (!load && o->s.k == E_DEC && r == 15 && !(o->list & 1)))) { j68_exec(g, o); return; }
    j68_flush(g, 1);
    if (load) { unsigned h = j68_rd(g, r, 4); if (h != 4) S_MOV(h, 4); } else { S_MOV(14, 4); S_ADDI(-(int)(n * 4), 4); }
    S_MOV(4, 2); S_ADDI(n * 4 - 4, 2); S_OR(4, 2);              /* both ends in the memory: all of it is (it starts at 0) */
    j68_test(g, 2, 2); k = j68_newcold(g, J_EX, 0, 0); k->b1 = (uint16_t)se_br(e, 0);
    if (!load) S_MOV(4, 14);
    se_const(e, J68_HOST(g->s->m), 0); S_ADD(0, 4);
    for (i = 0; i < 16; i++) {
        unsigned q = load ? i : 15 - i, h;
        if (!(o->list >> q & 1)) continue;
        if (load) {
            h = j68_hr[i] ? j68_hr[i] : 1;
            S_LDL(4, at, h); S_SWAPB(h, h); S_SWAPW(h, h); S_SWAPB(h, h);
            if (h == 1) S_STL(1, J68_AT(i), 6);
        } else { h = j68_rd(g, i, 1); S_SWAPB(h, 1); S_SWAPW(1, 1); S_SWAPB(1, 1); S_STL(1, at, 4); }
        at += 4;
    }
    if (load) j68_addto(g, r, n * 4);
    k->back = (uint16_t)e->n;
    if (n > 4) j68_flush(g, 1);
}
static void j68_g_shift(j68_gen *g, j68_op *o)
{
    unsigned z = o->z, d = o->d.r, h = j68_hr[d], n = o->s.v, i = (unsigned)(o - g->op), kind = o->alu, left = o->cc;
    unsigned live = g->live[i] & JALL;
    j68_want w = j68_wants(g, F_LOGIC);
    if (o->s.k == E_IMM && w.fuse && w.cc != 6 && w.cc != 7 && w.cc != 10 && w.cc != 11) w.fuse = 0, w.keep = g->live[i];
    if (o->s.k != E_IMM && (live & JX) && kind != 3) w.keep = live;
    if (kind < 2 && o->s.k == E_IMM && !(w.keep & (JV | JC | JX)) ) {
        unsigned r = h && z == 2 ? h : 1;
        if (r == 1) { unsigned s = j68_rd(g, d, 1); if (z == 2 || left) { if (s != 1) S_MOV(s, 1); } else if (kind) { if (z) S_EXTUW(s, 1); else S_EXTUB(s, 1); } else j68_ext(g, z, s, 1); }
        se_shift(e, r, left ? 0 : kind ? 1 : 2, n, 0);
        if (r == 1) j68_wr(g, d, z, 1);
        if (w.keep || w.fuse) { r = j68_ext(g, z, r, 1); j68_flags(g, F_LOGIC, &w, z, r, r, r); }
        return;
    }
    if (kind < 2 && z == 2 && !live && h) {                     /* by a register, 0 to 63 */
        unsigned c = j68_rd(g, o->s.r, 0), b;
        if (c) S_MOV(c, 0);
        S_ANDI(63);
        S_MOVI(31, 1); S_CMPHI(1, 0); b = se_br(e, 0);
        if (left || kind) S_MOVI(0, h); else S_MOVI(31, 0);
        se_here(e, b);
        if (!left) { S_NEG(0, 0); }
        if (kind) S_SHLD(0, h); else S_SHAD(0, h);
        return;
    }
    if (kind == 3 && o->s.k == E_IMM && !live && (z == 2 || (z == 1 && n == 8))) {
        if (z == 1) { S_SWAPB(j68_rd(g, d, 1), 1); j68_wr(g, d, 1, 1); return; }
        if (h) { if (n == 8) { } else if (n < 3) { while (n--) if (left) S_ROTL(h); else S_ROTR(h); return; }
            S_MOV(h, 1); se_shift(e, 1, !left, n, 0); se_shift(e, h, left, 32 - n, 0); S_OR(1, h); return; }
    }
    {
        unsigned v = j68_rd(g, d, 4), c, p;
        if (v != 4) S_MOV(v, 4);
        if (o->s.k == E_IMM) S_MOVI(n, 2); else { c = j68_rd(g, o->s.r, 2); if (c != 2) S_MOV(c, 2); }
        p = se_own(e, J68_HOST(j68c_shift)); se_own(e, z | kind << 2 | left << 4);
        se_mova(e, p); se_ldlit(e, J68_LIT(j68_x_call), 1); S_JSR(1); S_NOP();
        j68_wr(g, d, z, 2);
    }
}
static void j68_g_bit(j68_gen *g, j68_op *o)
{
    unsigned m = o->d.k == E_DN ? 31 : 7, v, a = 4, b = o->s.v & m, i = (unsigned)(o - g->op);
    j68_want w = j68_wants(g, F_LOGIC);
    if (w.fuse && w.cc != 6 && w.cc != 7) { w.fuse = 0; w.keep = g->live[i] & JZ; }
    if (o->d.k == E_DN) v = j68_rd(g, o->d.r, 4);
    else if (o->d.k == E_IMM) { se_const(e, o->d.v, 2); v = 2; }
    else { a = j68_addr(g, &o->d); j68_load(g, 0, a, 2); v = 2; }
    /* the bit's mask -> R1 */
    if (o->s.k == E_IMM) se_const(e, 1u << b, 1);
    else { unsigned r = j68_rd(g, o->s.r, 0); if (r) S_MOV(r, 0); if (m == 7) S_ANDI(7); S_MOVI(1, 1); if (m == 31) S_ANDI(31); S_SHLD(0, 1); }
    if (o->alu && o->d.k != E_DN) {
        int f = (w.keep & JZ) || w.fuse;
        S_MOV(2, 0);
        if (o->alu == 1) S_XOR(1, 2); else { S_OR(1, 2); if (o->alu == 2) S_XOR(1, 2); }
        if (f) { S_AND(0, 1); S_MOVI(92, 0); S_STX(2, 1, 6); }  /* the store may fail, and the flag changes only after it */
        j68_store(g, 0, a, 2, j68_sp(&o->d));
        j68_after(g, &o->d);
        if (f) { S_MOVI(92, 0); S_LDX(2, 6, 1); }
        if (w.keep & JZ) S_STL(1, J68_Z, 6);
        if (w.fuse) { S_TST(1, 1); g->t = w.cc == 7; }
        return;
    }
    if (w.keep & JZ) { S_MOV(v, 0); S_AND(1, 0); S_STL(0, J68_Z, 6); }
    if (w.fuse) { S_TST(1, v); g->t = w.cc == 7; }
    if (o->alu) {                                               /* T stays: only logic */
        unsigned h = j68_hr[o->d.r]; if (!h) h = 4;
        if (o->alu == 1) S_XOR(1, h); else { S_OR(1, h); if (o->alu == 2) S_XOR(1, h); }
        if (h == 4) S_STL(4, J68_AT(o->d.r), 6);
    }
    if (o->d.k == E_INC || o->d.k == E_DEC) j68_after(g, &o->d);
}
static void j68_one(j68_gen *g, j68_op *o)
{
    unsigned a, r, h;
    g->o = o; g->known = 0;
    switch (o->k) {
    case K_NOP: break;
    case K_MOVE: j68_g_move(g, o); break;
    case K_MOVEA:
        h = j68_hr[o->d.r];
        if (h && o->s.k > E_AN && !j68_moves(&o->s, o->d.r)) { j68_src(g, &o->s, o->z, h); j68_after(g, &o->s); break; }
        r = j68_src(g, &o->s, o->z, 2); j68_after(g, &o->s);
        if (o->z == 1 && o->s.k <= E_AN) { S_EXTSW(r, 2); r = 2; }
        j68_wr(g, o->d.r, 2, r);
        break;
    case K_ALU: j68_g_alu(g, o); break;
    case K_ALUM: j68_g_alum(g, o); break;
    case K_ALUA:
        h = j68_hr[o->d.r];
        if (o->alu == A_CMP) {
            j68_want w = j68_wants(g, F_SUB);
            r = j68_src(g, &o->s, o->z, 2); j68_after(g, &o->s); if (o->z == 1) r = j68_ext(g, 1, r, 2);
            a = j68_rd(g, o->d.r, 4);
            if (j68_wr_(F_SUB, &w)) { S_MOV(a, 1); S_SUB(r, 1); }
            j68_flags(g, F_SUB, &w, 2, a, r, 1);
            break;
        }
        if (o->s.k == E_IMM) { j68_addto(g, o->d.r, o->alu == A_ADD ? o->s.v : 0u - o->s.v); break; }
        r = j68_src(g, &o->s, o->z, 2); j68_after(g, &o->s); if (o->z == 1 && o->s.k <= E_AN) r = j68_ext(g, 1, r, 2);
        if (h) j68_op2(g, o->alu, r, h); else { S_LDL(6, J68_AT(o->d.r), 1); j68_op2(g, o->alu, r, 1); S_STL(1, J68_AT(o->d.r), 6); }
        break;
    case K_QA: j68_addto(g, o->d.r, o->s.v); break;
    case K_NEG: case K_NOT: {
        int f = o->k == K_NEG ? F_SUB : F_LOGIC;
        j68_want w = j68_wants(g, f);
        if (o->d.k == E_DN) {
            r = j68_rd(g, o->d.r, 2);
            if (f) S_NEG(r, 1); else S_NOT(r, 1);
            if (f && j68_wab(f, &w)) { r = j68_ext(g, o->z, r, 2); if (r != 2) S_MOV(r, 2); S_MOVI(0, 4); }
            j68_wr(g, o->d.r, o->z, 1);
            r = 1;
        } else {
            a = j68_addr(g, &o->d); j68_load(g, o->z, a, 2);
            if (f) S_NEG(2, 2); else S_NOT(2, 2);
            j68_store(g, o->z, a, 2, j68_sp(&o->d)); j68_after(g, &o->d);
            r = 1; S_MOV(2, 1); if (f && j68_wab(f, &w)) { S_NEG(2, 2); j68_ext(g, o->z, 2, 2); S_MOVI(0, 4); }
        }
        j68_ext(g, o->z, 1, 1);
        j68_flags(g, f, &w, o->z, 4, 2, 1);
        break; }
    case K_CLR:
        if (o->d.k == E_DN) { S_MOVI(0, 2); if (o->z == 2 && j68_hr[o->d.r]) S_MOVI(0, j68_hr[o->d.r]); else j68_wr(g, o->d.r, o->z, 2); }
        else { a = j68_addr(g, &o->d); S_MOVI(0, 2); j68_store(g, o->z, a, 2, j68_sp(&o->d)); j68_after(g, &o->d); }
        j68_logic(g, 2, 2);
        break;
    case K_TST: r = j68_src(g, &o->s, o->z, 2); j68_after(g, &o->s); j68_logic(g, o->z, r); break;
    case K_EXT:
        r = j68_rd(g, o->d.r, 2);
        if (o->z == 2) { h = j68_hr[o->d.r] ? j68_hr[o->d.r] : 2; if (o->alu) S_EXTSW(r, h); else S_EXTSB(r, h); if (h == 2) S_STL(2, J68_AT(o->d.r), 6); r = h; }
        else { S_EXTSB(r, 2); j68_wr(g, o->d.r, 1, 2); r = 2; }
        j68_logic(g, 2, r);
        break;
    case K_SWAP: r = j68_rd(g, o->d.r, 2); S_SWAPW(r, r); if (r == 2) S_STL(2, J68_AT(o->d.r), 6); j68_logic(g, 2, r); break;
    case K_LEA:
        h = j68_hr[o->d.r];
        if (o->s.k == E_DISP && o->s.r == o->d.r) { j68_addto(g, o->d.r, o->s.v); break; }
        if (h && o->s.k == E_ABS) { se_const(e, o->s.v, h); break; }
        r = j68_addr(g, &o->s); j68_wr(g, o->d.r, 2, r);
        break;
    case K_PEA: r = j68_addr(g, &o->s); if (r == 4) { S_MOV(4, 2); r = 2; } j68_push(g, r); break;
    case K_LINK: r = j68_rd(g, o->s.r, 2); j68_push(g, r); j68_wr(g, o->s.r, 2, 14); se_addc(e, o->to, 14, 0); break;
    case K_UNLK: r = j68_rd(g, o->s.r, 4); j68_load(g, 2, r, 2); S_MOV(r, 14); S_ADDI(4, 14); j68_wr(g, o->s.r, 2, 2); break;
    case K_MOVEM: j68_g_movem(g, o); break;
    case K_SHIFT: j68_g_shift(g, o); break;
    case K_MULW:
        r = j68_src(g, &o->s, 1, 2); j68_after(g, &o->s);
        a = j68_rd(g, o->d.r, 4);
        if (o->cc) S_MULSW(r, a); else S_MULUW(r, a);
        h = j68_hr[o->d.r] ? j68_hr[o->d.r] : 2; S_STSL(h); if (h == 2) S_STL(2, J68_AT(o->d.r), 6);
        j68_logic(g, 2, h);
        break;
    case K_MULL:
        if (g->live[o - g->op] & JV) { j68_exec(g, o); break; }
        r = j68_src(g, &o->s, 2, 2); j68_after(g, &o->s);
        a = j68_rd(g, o->d.r, 4); S_MULL(r, a);
        h = j68_hr[o->d.r] ? j68_hr[o->d.r] : 2; S_STSL(h); if (h == 2) S_STL(2, J68_AT(o->d.r), 6);
        j68_logic(g, 2, h);
        break;
    case K_BIT: j68_g_bit(g, o); break;
    case K_SCC:
        if (o->cc < 2) S_MOVI(o->cc ? 0 : -1, 2);
        else { int t = j68_cond(g, o->cc); S_MOVT(2); if (t) S_NEG(2, 2); else S_ADDI(-1, 2); }
        if (o->d.k == E_DN) j68_wr(g, o->d.r, 0, 2);
        else { a = j68_addr(g, &o->d); j68_store(g, 0, a, 2, j68_sp(&o->d)); j68_after(g, &o->d); }
        break;
    case K_EXG:
        a = j68_rd(g, o->s.r, 1); r = j68_rd(g, o->d.r, 2);
        S_MOV(a, 0); j68_hr[o->s.r] ? S_MOV(r, a) : S_STL(r, J68_AT(o->s.r), 6);
        if (j68_hr[o->d.r]) S_MOV(0, r); else S_STL(0, J68_AT(o->d.r), 6);
        break;
    case K_EXEC: j68_exec(g, o); break;
    }
}
static unsigned j68_way(j68_gen *g, unsigned i, uint32_t pc) { g->ext[i] = se_own(e, 0); se_own(e, 0); se_own(e, 0); se_own(e, pc); return g->ext[i]; }
static void j68_go(j68_gen *g, unsigned i, uint32_t pc) { se_ldlit(e, j68_way(g, i, pc), 0); S_JMP(0); S_NOP(); }
static void j68_go2(j68_gen *g, int t, uint32_t yes, uint32_t no)
{
    unsigned b;
    se_ldlit(e, j68_way(g, 0, yes), 0);
    b = se_br(e, t); se_ldlit(e, j68_way(g, 1, no), 0); se_here(e, b);
    S_JMP(0); S_NOP();
}
static unsigned j68_end(j68_gen *g, j68_op *o)
{
    uint32_t next = o->pc + o->len;
    unsigned r, b = 0;
    int t;
    g->o = o; g->known = 0;
    switch (o->k) {
    case K_JCC: t = j68_cond(g, o->cc); j68_go2(g, t, o->to, next); return 2;
    case K_DBCC: {
        unsigned h = j68_hr[o->d.r];
        if (o->cc == 0) { j68_go(g, 0, next); return 1; }
        if (o->cc > 1) { t = j68_cond(g, o->cc); se_ldlit(e, j68_way(g, 1, next), 0); b = se_br(e, t); }
        if (!h) { S_LDL(6, J68_AT(o->d.r), 4); h = 4; }
        S_EXTUW(h, 1); S_ADDI(-1, 1); S_XTRCT(1, h); S_SWAPW(h, h); S_CMPPZ(1);
        if (h == 4) S_STL(4, J68_AT(o->d.r), 6);
        if (o->cc < 2) { j68_go2(g, 1, o->to, next); return 2; }
        { unsigned f = se_br(e, 0); se_ldlit(e, j68_way(g, 0, o->to), 0); se_here(e, f); se_here(e, b); }
        S_JMP(0); S_NOP();
        return 2; }
    case K_JMP: j68_go(g, 0, o->to); return 1;
    case K_BSR: se_const(e, next, 2); j68_push(g, 2); j68_go(g, 0, o->to); return 1;
    case K_RTS: j68_load(g, 2, 14, 2); S_ADDI(4, 14); se_ldlit(e, J68_LIT(j68_x_jump), 0); S_JMP(0); S_MOV(2, 1); return 0;
    case K_JMPR: r = j68_addr(g, &o->s); se_ldlit(e, J68_LIT(j68_x_jump), 0); S_JMP(0); S_MOV(r, 1); return 0;
    case K_JSR:
        if (j68_uses(&o->s, 15)) { r = j68_addr(g, &o->s); S_MOV(r, 1); S_MOVI(92, 0); S_STX(2, 1, 6); se_const(e, next, 2); j68_push(g, 2); S_MOVI(92, 0); S_LDX(2, 6, 1); }
        else { se_const(e, next, 2); j68_push(g, 2); r = j68_addr(g, &o->s); S_MOV(r, 1); }
        se_ldlit(e, J68_LIT(j68_x_jump), 0); S_JMP(0); S_NOP(); return 0;
    case K_BAD: se_const(e, o->pc, 1); se_ldlit(e, J68_LIT(j68_x_quit), 0); S_JMP(0); S_NOP(); return 0;
    default: j68_go(g, 0, o->pc); return 1;
    }
}
#undef e

static uint8_t *j68_space(unsigned n)
{
    if (j68.used + n > J68_CHUNK || !j68.chunk) {
        if (j68.nuse == j68.nall) {
            uint8_t *m;
            if (j68.nall >= J68_LIMIT / J68_CHUNK) return NULL;
            m = (uint8_t *)J68_NEW(J68_CHUNK);
            if (!m || m == (uint8_t *)-1) return NULL;
            j68.all[j68.nall++] = m;
        }
        j68.chunk = j68.all[j68.nuse++]; j68.used = 0;
    }
    return j68.chunk + j68.used;
}
static j68_block *j68_find(uint32_t pc)
{
    j68_block *b = j68.hash[(pc >> 1 ^ pc >> 12) & (J68_BLOCKS - 1)];
    while (b && b->pc != pc) b = b->hnext;
    return b;
}
static void j68_link(j68_exit *x, j68_block *b) { x->code = b->code; x->next = b->in; b->in = x; }
static j68_block *j68_translate(F68 *s, uint32_t pc)
{
    static j68_gen gen;
    j68_gen *g = &gen;
    se_t *e = &j68.e;
    uint8_t *to;
    uint32_t a = pc, live;
    unsigned i, n, count, entry, exits, size, npref;
    j68_block *b, *t;
    j68_pref *r;
    if (j68.churn[pc >> 8 & (J68_PAGES - 1)] >= 60) return NULL;
    g->e = e; g->s = s;
    for (n = 0; n < J68_MAX; ) {
        j68_op *o = &g->op[n];
        if (!J68_CODE(s, a)) { memset(o, 0, sizeof *o); o->k = K_BAD; o->pc = a; o->fr = JALL; } else j68_decode(s->m + a, a, o);
        n++; a += o->len;
        if (o->k >= K_JCC) break;
    }
    if (g->op[0].k == K_BAD) return NULL;
again:
    if (g->op[n - 1].k < K_JCC) {                               /* the block ends before the program's does */
        j68_op *o = &g->op[n];
        memset(o, 0, sizeof *o); o->k = K_JMP; o->to = o->pc = g->op[n - 1].pc + g->op[n - 1].len; n++;
    }
    {
        j68_op *o = &g->op[n - 1];
        switch (o->k) {
        case K_JCC: case K_DBCC: live = j68_flags_at(s, o->to, 1) | j68_flags_at(s, o->pc + o->len, 1); break;
        case K_JMP: case K_BSR: live = j68_flags_at(s, o->to, 1); if (o->k == K_JMP || o->k == K_BSR) o->fr = 0; break;
        default: live = JALL;
        }
        for (i = n; i--; ) { g->live[i] = (uint8_t)live; live = (live & ~(uint32_t)g->op[i].fw) | g->op[i].fr; }
    }
    g->next = n; g->t = -1; g->ncold = 0;
    e->n = e->np = e->nf = e->nc = 0; e->bad = 0;
    count = n - (g->op[n - 1].k == K_BAD || !g->op[n - 1].len);
    S_ADDI(count, 3); se_const(e, pc, 1); se_ldlit(e, se_word(e, J68_HOST(j68_x_exit)), 0); S_JMP(0); S_NOP();
    if (e->n & 1) S_NOP();
    entry = e->n;
    S_ADDI(-(int)count, 3); S_CMPPL(3); se_to(e, se_br(e, 0), 0);
    for (i = 0; i + 1 < n; i++) {
        if (se_size(e) + g->ncold * 18 > 760 && g->t < 0) { n = i; if (n < 1) return NULL; goto again; }
        j68_one(g, &g->op[i]);
    }
    exits = j68_end(g, &g->op[n - 1]);
    j68_flush(g, 0);
    for (i = 0; i < exits; i++) {
        g->stub[i] = e->n * 2;
        se_mova(e, g->ext[i]); se_ldlit(e, se_word(e, J68_HOST(j68_x_unlinked)), 1); S_JMP(1); S_NOP();
    }
    size = se_size(e);
    a = g->op[n - 1].pc + g->op[n - 1].len; if (a == pc) a++;
    npref = ((a - 1) >> 8) - (pc >> 8) + 1;
    if (!(to = j68_space(size + sizeof *b + npref * sizeof *r + 32))) {
        j68_drop();
        if (!(to = j68_space(size + sizeof *b + npref * sizeof *r + 32))) return NULL;
    }
    b = (j68_block *)(void *)to; r = (j68_pref *)(b + 1); to = (uint8_t *)(((uintptr_t)(r + npref) + 31) & ~(uintptr_t)31);
    if (!se_done(e, to)) {
        if (n <= 2) return NULL;
        n = (n + 1) / 2;
        goto again;
    }
    j68.used = (unsigned)((to + size - j68.chunk + 7) & ~7u);
    j68.blocks++;
    b->pc = pc; b->end = a; b->code = to + entry * 2; b->in = NULL;
    { j68_block **h = &j68.hash[(pc >> 1 ^ pc >> 12) & (J68_BLOCKS - 1)]; b->hnext = *h; *h = b; }
    for (i = 0; i < npref; i++) {
        uint32_t q = (pc >> 8) + i;
        r[i].b = b; r[i].next = j68.page[q & (J68_PAGES - 1)]; j68.page[q & (J68_PAGES - 1)] = &r[i];
        j68.map[q] = 1;
    }
    to += e->n * 2;
    for (i = 0; i < exits; i++) {
        j68_exit *x = (j68_exit *)(void *)(to + g->ext[i] * 4);
        x->code = x->stub = to - e->n * 2 + g->stub[i];
        if ((t = j68_find(x->pc))) j68_link(x, t);
    }
    J68_SYNC(to - e->n * 2, size);
    return b;
}
static int jit68_gave;                  /* the last run ended in front of an instruction for execute() (for the test) */
/* as fast68(): runs at most max instructions, returns how many */
static unsigned jit68(qec64_cpu *c, unsigned max)
{
    static F68 st;
    F68 *const s = &st;
    unsigned i;
    j68_exit *volatile link = NULL;
    if (j68.off || c->pc >= c->ram_size - 64 || (c->pc & 1)) return fast68(c, max);
    if (!j68.map) {
        j68.ram = (uint32_t)c->ram_size;
        if (!(j68.map = (uint8_t *)calloc(1, (j68.ram >> 8) + 2))) { j68.off = 1; return fast68(c, max); }
        j68_empty();
    }
    c->code_map = j68.map;
    for (i = 0; i < 8; i++) { s->r[i] = (uint32_t)c->d[i]; s->r[i + 8] = (uint32_t)c->a[i]; }
    s->m = c->ram; s->top = (uint32_t)c->ram_size - 4; s->map = j68.map; s->pc = (uint32_t)c->pc;
    s->n = c->ccr & NF ? -1 : 0; s->z = !(c->ccr & ZF);
    s->v = !!(c->ccr & VF); s->c = !!(c->ccr & CF); s->x = !!(c->ccr & XF);
    s->un = 0; s->left = max; jit68_gave = 0;
    if (setjmp(s->out)) { s->pc = (uint32_t)(s->start - s->m); jit68_gave = 1; goto out; }       /* an instruction for execute() */
    while ((int32_t)s->left > 0) {
        uint32_t pc = s->pc, before = s->left;
        j68_block *b;
        if (!J68_CODE(s, pc)) break;
        if (!(b = j68_find(pc))) {
            uint8_t *w = &j68.warm[(pc >> 1 ^ pc >> 13) & 4095];
            unsigned drops = j68.flushes;
            if (*w >= J68_WARM) b = j68_translate(s, pc); else ++*w;
            if (drops != j68.flushes) link = NULL;
            if (!b) {                                           /* up to the next jump */
                unsigned k;
                link = NULL;
                s->p = s->m + pc;
                for (k = 0; k < 24 && (int32_t)s->left > 0; k++) {
                    const uint8_t *p = s->p;
                    int in;
                    s->start = p; s->un = 0;
                    in = f_step(s);
                    s->left--; s->pc = (uint32_t)(s->p - s->m);
                    if (!in) goto out;
                    if (s->p < p || s->p > p + 12) break;
                }
                continue;
            }
        }
        if (link) j68_link(link, b);
        else { j68_jumpto *t = &j68_table[pc >> 1 & (J68_HASH - 1)]; t->pc = pc; t->code = b->code; }
        s->link = 0; s->bail = 0;
        j68_enter(b->code, s);
        if (s->bail) { jit68_gave = 1; break; }
        if (s->left == before && s->pc == pc) {                 /* the block is longer than the time left */
            s->p = s->start = s->m + pc; s->un = 0;
            i = (unsigned)f_step(s); s->left--; s->pc = (uint32_t)(s->p - s->m);
            if (!i) break;
        }
        link = (j68_exit *)(uintptr_t)s->link;
        if (link && link->code != link->stub) link = NULL;
    }
out:
    for (i = 0; i < 8; i++) { c->d[i] = s->r[i]; c->a[i] = s->r[i + 8]; }
    c->pc = s->pc;
    c->ccr = (uint8_t)((s->x ? XF : 0) | (s->n < 0 ? NF : 0) | (s->z ? 0 : ZF) | (s->v ? VF : 0) | (s->c ? CF : 0));
    return max - s->left;
}
