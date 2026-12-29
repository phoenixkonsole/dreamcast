/* 80387 instructions as SH-4 floating point code (part of jit86gen.h).
 * Within a block the depth of the register stack is known: a test at the first such instruction compares it
 * with what it was when the block was translated. So ST(i) is a fixed place, and up to six of them stay in
 * DR0 to DR10. What memory does not have yet is written before a jump, a call, or an instruction that asks
 * for it; a memory access that needs the interpreter finds in two literals what j86h_fpfix has to write. */
#define F_OP(k, m, n) se(e, 0xF000 | (n) << 8 | (m) << 4 | (k))         /* FADD 0, FSUB 1, FMUL 2, FDIV 3, FCMP/EQ 4, FCMP/GT 5; to register n */
#define F_MOV(m, n) (F_OP(12, m, n), F_OP(12, (m) + 1, (n) + 1))
#define F_ONE(k, n) se(e, 0xF00D | (n) << 8 | (k) << 4)                 /* FSTS 0, FLDS 1, FLOAT 2, FTRC 3, FNEG 4, FABS 5, FSQRT 6, FCNVSD A, FCNVDS B */
#define S_LDFPUL(r) se(e, 0x405A | (r) << 8)
#define S_STFPUL(r) se(e, 0x005A | (r) << 8)
#define S_LDFPSCR(r) se(e, 0x406A | (r) << 8)
#define FP_ST(s) (offsetof(x86cpu, st) + 8u * (s))
static int fp_live(j86_gen *g)
{
    unsigned i;
    if (!g->fp.on) return 0;
    if (g->fp.pr || g->fp.dirty || g->fp.tagm || g->fp.t != g->fp.tmem) return 1;
    for (i = 0; i < 6; i++) if (g->fp.slot[i] >= 0) return 1;
    return 0;
}
static uint32_t fp_word(j86_gen *g)
{
    uint32_t w = (uint32_t)g->fp.t | 8u, i;
    for (i = 0; i < 6; i++) if (g->fp.dirty >> i & 1) w |= (8u | (uint32_t)g->fp.slot[i]) << (8 + 4 * i);
    return w;
}
static void fp_pr(j86_gen *g, int on)
{
    if (g->fp.pr == on) return;
    g->fp.pr = on;
    if (!(j86_fpscr & 0x80000u)) { se_ldlit(e, se_word(e, on ? j86_fpscr | 0x80000u : j86_fpscr), 0); S_LDFPSCR(0); }
}
static void fp_put(j86_gen *g, unsigned i)                      /* a register to memory; R0 is lost, T stays */
{
    se_const(e, FP_ST(g->fp.slot[i]), 0);
    F_OP(7, 2 * i + 1, 6); S_ADDI(4, 0); F_OP(7, 2 * i, 6);
    g->fp.dirty &= ~(1u << i);
}
/* everything where the interpreter has it; R0 and R1 are lost, T stays */
static void fp_sync(j86_gen *g)
{
    unsigned i;
    if (!g->fp.on) return;
    for (i = 0; i < 6; i++) if (g->fp.dirty >> i & 1) fp_put(g, i);
    if (g->fp.t != g->fp.tmem) { S_MOVI(g->fp.t, 1); se_const(e, offsetof(x86cpu, top), 0); S_STX(2, 1, 6); g->fp.tmem = g->fp.t; }
    if (g->fp.tagm) {
        uint32_t m = g->fp.tagm, o = g->fp.tago;
        S_PUSHL(2, 15);
        se_const(e, offsetof(x86cpu, ftw), 0); S_LDX(1, 6, 1);
        if (o != m) { se_const(e, ~m | 0xFFFF0000u, 2); S_AND(2, 1); }
        if (o) { se_const(e, o, 2); S_OR(2, 1); }
        S_STX(1, 1, 6); S_POPL(15, 2);
        g->fp.tagm = g->fp.tago = 0;
    }
    fp_pr(g, 0);
}
static void fp_lose(j86_gen *g) { memset(g->fp.slot, -1, sizeof g->fp.slot); g->fp.dirty = 0; }        /* the registers have been used */
static unsigned fp_new(j86_gen *g, unsigned lock)               /* a free one; lock: bits of those that have to stay */
{
    unsigned i, best = 9, cost = ~0u;
    for (i = 0; i < 6; i++) {
        unsigned k = g->fp.slot[i] < 0 ? 0 : (g->fp.dirty >> i & 1 ? 1000u : 1u) + (g->fp.used[i] & 511u);
        if (!(lock >> i & 1) && k < cost) { cost = k; best = i; }
    }
    if (g->fp.dirty >> best & 1) fp_put(g, best);
    g->fp.slot[best] = -1; g->fp.used[best] = ++g->fp.clock;
    return best;
}
static unsigned fp_get(j86_gen *g, unsigned s, unsigned lock)
{
    unsigned i;
    for (i = 0; i < 6; i++) if (g->fp.slot[i] == (int)s) { g->fp.used[i] = ++g->fp.clock; return i; }
    i = fp_new(g, lock);
    se_const(e, FP_ST(s), 0);
    F_OP(6, 6, 2 * i + 1); S_ADDI(4, 0); F_OP(6, 6, 2 * i);
    g->fp.slot[i] = (int8_t)s;
    return i;
}
static void fp_bind(j86_gen *g, unsigned i, unsigned s)         /* register i is the new value of place s */
{
    unsigned k;
    for (k = 0; k < 6; k++) if (k != i && g->fp.slot[k] == (int)s) { g->fp.slot[k] = -1; g->fp.dirty &= ~(1u << k); }
    g->fp.slot[i] = (int8_t)s; g->fp.dirty |= 1u << i;
}
static void fp_push(j86_gen *g, unsigned i)
{
    unsigned m;
    g->fp.t = (g->fp.t - 1) & 7; m = 3u << 2 * g->fp.t;
    g->fp.tagm |= m; g->fp.tago &= ~m;
    fp_bind(g, i, (unsigned)g->fp.t);
}
static void fp_pop(j86_gen *g)
{
    unsigned k, m = 3u << 2 * g->fp.t;
    for (k = 0; k < 6; k++) if (g->fp.slot[k] == g->fp.t) {
#ifdef J86_KEEPDEAD                     /* the tests look at places that are empty, too */
        if (g->fp.dirty >> k & 1) { fp_pr(g, 1); fp_put(g, k); }
#endif
        g->fp.slot[k] = -1; g->fp.dirty &= ~(1u << k);
    }
    g->fp.tagm |= m; g->fp.tago |= m;
    g->fp.t = (g->fp.t + 1) & 7;
}
/* what the instruction does to the depth; 99: not known */
static int fp_delta(const j86_op *o)
{
    static const int8_t mem[8][8] = { { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 99, 0, 1, 99, 0, 99, 0 }, { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 1, 0, 1, 99, -1, 99, 1 },
                                      { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 1, 0, 1, 99, 99, 99, 0 }, { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 1, 0, 1, -1, -1, 1, 1 } };
    static const int8_t misc[32] = { 0, 0, 99, 99, 0, 0, 99, 99, -1, -1, -1, -1, -1, -1, -1, 99, 0, 1, -1, 1, -1, 0, -1, 1, 0, 1, 0, -1, 0, 0, 0, 0 };
    unsigned n = o->reg, i = o->rm;
    if (o->k == J_FTOL) return 1;
    if (o->rm == J_NONE) return mem[o->xop & 7][n];
    switch (o->xop) {
    case 0xD8: case 0xDC: return n == 3;
    case 0xD9: return n == 0 ? -1 : n == 1 || (n == 2 && !i) ? 0 : n >= 4 ? misc[(n - 4) * 8 + i] : 99;
    case 0xDA: return n < 4 ? 0 : n == 5 && i == 1 ? 2 : 99;
    case 0xDB: return n < 4 || n == 5 || n == 6 || (n == 4 && i != 3) ? 0 : 99;
    case 0xDD: return n == 0 || n == 2 || n == 4 ? 0 : n == 3 || n == 5 ? 1 : 99;
    case 0xDE: return n == 3 ? 2 : 1;
    default: return n == 4 ? 0 : 1;
    }
}
static int fp_is(const j86_op *o) { return o->xop || o->k == J_FTOL; }
/* instructions that leave the floating point registers alone */
static int fp_apart(const j86_op *o)
{
    switch (o->k) {
    case J_NOP: case J_MOV: case J_MOVX: case J_LEA: case J_PUSH: case J_POP: case J_TEST: case J_CDQ: case J_CWDE: return 1;
    case J_ALU: return o->alu != 2 && o->alu != 3;
    }
    return 0;
}
static void fp_after(j86_gen *g, const j86_op *o)               /* is it time to write what is not in memory? */
{
    unsigned i = (unsigned)(o - g->op) + 1;
    if (!g->fp.on) return;
    while (i < g->next && fp_apart(&g->op[i])) i++;
    if (i < g->next && fp_is(&g->op[i])) return;
    fp_sync(g);
    while (i < g->next && !fp_is(&g->op[i])) i++;
    if (i >= g->next) fp_lose(g);
}
static int fp_on(j86_gen *g, const j86_op *o)
{
    se_cold *k;
    if (g->fp.on) return 1;
    if (g->fp.no || g->fp.guess < 0) return 0;
    j86_room(g);
    se_const(e, offsetof(x86cpu, top), 0); S_LDX(2, 6, 0); S_CMPEQI(g->fp.guess);
    k = j86_cold(g, C_FTOP, 0, 0, se_word(e, o->eip));
    k->extra = (uint8_t)g->fp.guess; k->back = (uint16_t)e->n; (void)o;
    g->fp.on = 1; g->fp.t = g->fp.tmem = g->fp.guess; g->fp.tagm = g->fp.tago = 0; g->fp.pr = 0;
    fp_lose(g);
    return 1;
}
/* an instruction that is done by a function which looks at the registers in memory */
static void fp_away(j86_gen *g, const j86_op *o)
{
    int d = fp_delta(o), t = g->fp.on ? g->fp.t : g->fp.guess;
    fp_sync(g); fp_lose(g); g->fp.on = 0;
    g->fp.guess = o->xop == 0xDB && o->rm != J_NONE && o->reg == 4 && o->rm == 3 ? 0 : d == 99 || t < 0 ? -1 : (t + d) & 7;
}
/* the operand in memory as a double: kind 0 float, 1 int32, 2 double, 3 int16; -1: not here */
static int fp_mem(j86_gen *g, j86_op *o, int kind, unsigned lock)
{
    unsigned i;
    if (kind == 2) {
        j86_op h = *o;
        if (o->soft & 2) return -1;
        i = fp_new(g, lock);
        h.disp += 4;
        j86_loado(g, 2, o, 2); S_LDFPUL(2); F_ONE(0, 2 * i + 1);
        j86_loado(g, 2, &h, 2); S_LDFPUL(2); F_ONE(0, 2 * i);
        return (int)i;
    }
    i = fp_new(g, lock);
    j86_loado(g, kind == 3 ? 1 : 2, o, 2); if (kind == 3) S_EXTSW(2, 2);
    S_LDFPUL(2); fp_pr(g, 1); F_ONE(kind ? 2 : 10, 2 * i);
    return (int)i;
}
/* place d = d op register s (tmp: which may be changed), op as in the instruction */
static void fp_arith(j86_gen *g, unsigned op, unsigned d, unsigned s, int tmp)
{
    unsigned r = fp_get(g, d, 1u << s);
    fp_pr(g, 1);
    switch (op) {
    case 0: F_OP(0, 2 * s, 2 * r); break;
    case 1: F_OP(2, 2 * s, 2 * r); break;
    case 4: F_OP(1, 2 * s, 2 * r); break;
    case 6: F_OP(3, 2 * s, 2 * r); break;
    default:
        if (!tmp) { unsigned n = fp_new(g, 1u << s | 1u << r); F_MOV(2 * s, 2 * n); s = n; }
        F_OP(op == 5 ? 1 : 3, 2 * r, 2 * s); r = s;
    }
    fp_bind(g, r, d);
}
static void fp_compare(j86_gen *g, unsigned a, unsigned b)      /* registers */
{
    unsigned x, y, z;
    fp_pr(g, 1);
    S_MOVI(0, 2); F_OP(5, 2 * b, 2 * a); x = se_br(e, 1);
    S_MOVI(1, 2); F_OP(5, 2 * a, 2 * b); y = se_br(e, 1);
    S_MOVI(0x40, 2); F_OP(4, 2 * a, 2 * b); z = se_br(e, 1);
    S_MOVI(0x45, 2);
    se_here(e, x); se_here(e, y); se_here(e, z);
    S_SHLL8(2);
    se_const(e, offsetof(x86cpu, fsw), 0); S_LDX(1, 6, 1); se_const(e, ~0x4700u, 4); S_AND(4, 1); S_OR(2, 1); S_STX(1, 1, 6);
}
static uint32_t j86_ftolhi;
static uint32_t j86c_ftol(x86cpu *c, uint32_t a, uint32_t b, uint32_t k)
{ uint64_t v = (uint64_t)fto_int(c, ST(0), 64, 1); (void)a; (void)b; (void)k; fpop(c); j86_ftolhi = (uint32_t)(v >> 32); return (uint32_t)v; }
/* FIST: ST(0) as an integer of k & 0xFF bits, rounded as the control word wants it */
static uint32_t j86c_fist(x86cpu *c, uint32_t a, uint32_t b, uint32_t k)     /* k: bits | which register << 8 */
{
    double v = c->st[k >> 8];
    (void)a; (void)b; k &= 255;
    if (v > -2147483000.0 && v < 2147483000.0) {
        int32_t i = (int32_t)v;                                 /* towards 0 */
        double d = v - (double)i;
        switch (c->fcw >> 10 & 3) {
        case 0: if (d > 0.5 || (d == 0.5 && (i & 1))) i++; else if (d < -0.5 || (d == -0.5 && (i & 1))) i--; break;
        case 1: if (d < 0) i--; break;
        case 2: if (d > 0) i++; break;
        }
        return k == 16 && i != (int16_t)i ? 0xFFFF8000u : (uint32_t)i;
    }
    return (uint32_t)(int32_t)fto_int(c, v, (int)k, 0);
}
/* R2 = ST(0), which is in register r, as a whole number. To the nearest one: added to 2^52 + 2^51 it is in the
 * low word, and the high word tells whether it fits. Everything else is for j86c_fist */
static void fp_fist(j86_gen *g, unsigned r, unsigned bits)
{
    unsigned q = fp_new(g, 1u << r), s1, s2 = 0, done, i, slot = (unsigned)g->fp.slot[r];
    int own = !(j86_fpscr & 0x80000u);
    fp_pr(g, 1);
    se_const(e, offsetof(x86cpu, fcw), 0); S_LDX(1, 6, 1); S_MOVI(12, 0); S_SHLL8(0); S_TST(0, 1); s1 = se_br(e, 0);
    S_MOVI(0, 0); S_LDFPUL(0); F_ONE(0, 2 * q + 1); se_const(e, 0x43380000u, 1); S_LDFPUL(1); F_ONE(0, 2 * q);
    F_OP(0, 2 * r, 2 * q);
    F_ONE(1, 2 * q + 1); S_STFPUL(2); F_ONE(1, 2 * q); S_STFPUL(0);
    S_MOV(2, 4); S_SHLL(4); S_MOVI(0, 4); S_ADDC(4, 0); S_CMPEQ(1, 0);
    if (bits == 16) { s2 = se_br(e, 0); S_EXTSW(2, 4); S_CMPEQ(2, 4); }
    done = se_br(e, 1);
    se_here(e, s1); if (s2) se_here(e, s2);
    se_const(e, FP_ST(slot), 0); F_OP(7, 2 * r + 1, 6); S_ADDI(4, 0); F_OP(7, 2 * r, 6);
    for (i = 0; i < 6; i++) if (g->fp.slot[i] >= 0) { F_OP(11, 2 * i, 15); F_OP(11, 2 * i + 1, 15); }
    if (own) { se_ldlit(e, se_word(e, j86_fpscr), 0); S_LDFPSCR(0); }
    j86_callc(g, j86c_fist, bits | slot << 8, 0);
    if (own) { se_ldlit(e, se_word(e, j86_fpscr | 0x80000u), 0); S_LDFPSCR(0); }
    for (i = 6; i--; ) if (g->fp.slot[i] >= 0) { F_OP(9, 15, 2 * i + 1); F_OP(9, 15, 2 * i); }
    se_here(e, done);
}
/* 1: done here */
static int fp_native(j86_gen *g, j86_op *o)
{
    static const uint32_t consts[7][2] = { { 0x3FF00000u, 0 }, { 0x400A934Fu, 0x0979A371u }, { 0x3FF71547u, 0x652B82FEu }, { 0x400921FBu, 0x54442D18u }, { 0x3FD34413u, 0x509F79FFu }, { 0x3FE62E42u, 0xFEFA39EFu }, { 0, 0 } };
    unsigned n = o->reg, op = o->xop & 7, i, r;
    int m, T;
    if (o->k == J_FTOL) {
        unsigned s1, s2, over;
        if (!fp_on(g, o)) {
            fp_away(g, o); j86_callc(g, j86c_ftol, 0, 0); S_MOV(2, 8); se_ldlit(e, J86_LIT(&j86_ftolhi), 0); S_LD(2, 0, 10); return 1;
        }
        r = fp_get(g, (unsigned)g->fp.t, 0); fp_pr(g, 1);
        F_ONE(3, 2 * r); S_STFPUL(8);
        se_const(e, 0x7FFFFFFFu, 1); S_CMPEQ(1, 8); s1 = se_br(e, 1); S_NOT(1, 1); S_CMPEQ(1, 8); s2 = se_br(e, 1);
        S_MOV(8, 0); S_SHLL(0); S_SUBC(10, 10); over = se_bra(e); S_NOP();
        se_here(e, s1); se_here(e, s2);
        F_ONE(1, 2 * r); S_STFPUL(4); F_ONE(1, 2 * r + 1); S_STFPUL(2);
        se_ldlit(e, J86_LIT(j86_x_ftol), 0); S_JSR(0); S_NOP(); S_MOV(2, 8); S_MOV(1, 10);
        se_here(e, over);
        fp_pop(g);
        fp_after(g, o);
        return 1;
    }
    if (o->rm == J_NONE) {
        static const int8_t kind[8] = { 0, 0, 1, 1, 2, 2, 3, 3 };
        int arith = !(op & 1);
        if (op == 1 && (n == 5 || n == 7)) {                    /* the control word */
            if (n == 5) { j86_loado(g, 1, o, 2); se_const(e, offsetof(x86cpu, fcw), 0); S_STX(1, 2, 6); }
            else { se_const(e, offsetof(x86cpu, fcw), 0); S_LDX(1, 6, 2); j86_storeo(g, 1, o, 2); }
            fp_after(g, o);
            return 1;
        }
        if (!arith && n && !((op == 1 || op == 5) && (n == 2 || n == 3)) && !((op == 3 || op == 7) && (n == 2 || n == 3))) return 0;
        if (kind[op] == 2 && (o->soft & 2)) return 0;
        if (!fp_on(g, o)) return 0;
        if (arith) {
            if ((m = fp_mem(g, o, kind[op], 0)) < 0) return 0;
            T = g->fp.t;
            if (n == 2 || n == 3) { i = fp_get(g, (unsigned)T, 1u << m); fp_compare(g, i, (unsigned)m); if (n == 3) fp_pop(g); }
            else fp_arith(g, n, (unsigned)T, (unsigned)m, 1);
        } else if (!n) {
            if ((m = fp_mem(g, o, kind[op], 0)) < 0) return 0;
            fp_push(g, (unsigned)m);
        } else {
            r = fp_get(g, (unsigned)g->fp.t, 0);
            if (op == 1) { fp_pr(g, 1); F_ONE(11, 2 * r); S_STFPUL(2); j86_storeo(g, 2, o, 2); }
            else if (op == 5) {
                j86_op h = *o;
                h.disp += 4;
                F_ONE(1, 2 * r + 1); S_STFPUL(2); j86_storeo(g, 2, o, 2);
                F_ONE(1, 2 * r); S_STFPUL(2); j86_storeo(g, 2, &h, 2);
            } else {
                fp_fist(g, r, op == 3 ? 32 : 16);
                j86_storeo(g, op == 3 ? 2 : 1, o, 2);
            }
            if (n == 3) fp_pop(g);
        }
        fp_after(g, o);
        return 1;
    }
    if (o->k == J_FSW) {
        if (!g->fp.on) return 0;
        se_const(e, offsetof(x86cpu, fsw), 0); S_LDX(1, 6, 2); se_const(e, ~0x3800u, 1); S_AND(1, 2);
        se_const(e, offsetof(x86cpu, fp_rot), 0); S_LDX(2, 6, 0); if (g->fp.t) S_ADDI(g->fp.t, 0); S_ANDI(7); S_SHLL8(0); S_SHLL2(0); S_SHLL(0); S_OR(0, 2);
        j86_set(g, 0, 1, 2);
        fp_after(g, o);
        return 1;
    }
    i = o->rm;
    switch (op) {
    case 0: case 4: case 6: break;
    case 1: if (n < 1 || (n == 1 && !g->fp.ints) || (n == 4 && i < 2) || (n == 5 && i < 7) || (n == 7 && i == 2)) break; return 0;
    case 2: if (n == 5 && i == 1) break; return 0;
    case 5: if (n >= 2 && n <= 5) break; return 0;
    default: return 0;
    }
    if (op == 6 && n == 3 && i != 1) return 0;
    if (op == 6 && n == 2) return 0;
    if (!fp_on(g, o)) return 0;
    T = g->fp.t;
    if (op == 0 || op == 4 || op == 6) {
        static const uint8_t map[8] = { 0, 1, 2, 3, 5, 4, 7, 6 };
        unsigned s = (unsigned)(T + (int)i) & 7, a = fp_get(g, (unsigned)T, 0), b = fp_get(g, s, 1u << a);
        if (n == 2 || n == 3) { fp_compare(g, a, b); if (n == 3) { fp_pop(g); if (op == 6) fp_pop(g); } }
        else if (!op) fp_arith(g, n, (unsigned)T, b, 0);
        else { fp_arith(g, map[n], s, a, 0); if (op == 6) fp_pop(g); }
    } else if (op == 2) {
        unsigned a = fp_get(g, (unsigned)T, 0), b = fp_get(g, (unsigned)(T + 1) & 7, 1u << a);
        fp_compare(g, a, b); fp_pop(g); fp_pop(g);
    } else if (op == 5) {
        unsigned s = (unsigned)(T + (int)i) & 7, a = fp_get(g, (unsigned)T, 0);
        if (n < 4) { if (i) { r = fp_new(g, 1u << a); F_MOV(2 * a, 2 * r); fp_bind(g, r, s); } if (n == 3) fp_pop(g); }
        else { fp_compare(g, a, fp_get(g, s, 1u << a)); if (n == 5) fp_pop(g); }
    } else if (n == 0) {
        unsigned a = fp_get(g, (unsigned)(T + (int)i) & 7, 0);
        r = fp_new(g, 1u << a); F_MOV(2 * a, 2 * r); fp_push(g, r);
    } else if (n == 1) {
        if (i) { unsigned s = (unsigned)(T + (int)i) & 7, a = fp_get(g, (unsigned)T, 0), b = fp_get(g, s, 1u << a); g->fp.slot[a] = (int8_t)s; g->fp.slot[b] = (int8_t)T; g->fp.dirty |= 1u << a | 1u << b; }
    } else if (n == 5) {
        r = fp_new(g, 0);
        se_const(e, consts[i][0], 2); S_LDFPUL(2); F_ONE(0, 2 * r);
        if (consts[i][1] != consts[i][0]) { se_const(e, consts[i][1], 2); S_LDFPUL(2); }
        F_ONE(0, 2 * r + 1);
        fp_push(g, r);
    } else {
        r = fp_get(g, (unsigned)T, 0); fp_pr(g, 1);
        F_ONE(n == 7 ? 6 : i ? 5 : 4, 2 * r); g->fp.dirty |= 1u << r;
    }
    fp_after(g, o);
    return 1;
}
