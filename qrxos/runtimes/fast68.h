/* The common 68000/68020 integer instructions in 32-bit mode for the SH-4 (included by
 * qrx68100ec64.c). fast68() runs until an instruction it does not have, or one that leaves the
 * program's memory (chip registers, library vectors); that one is left untouched for execute(). */
typedef struct {
    uint32_t r[16];                     /* D0-D7, A0-A7 */
    int32_t n, z;                       /* N: n < 0, Z: z == 0 */
    uint32_t v, c, x;                   /* 0 or 1 */
    uint32_t pc, left, link, bail;      /* for jit68.h, which counts on the places from here up */
    uint8_t *m;
    uint32_t top;                       /* memory size */
    uint8_t *map;                       /* a byte for 256: translated code there */
    uint32_t tmp;
    const uint8_t *p, *start;
    int un;
    struct { uint32_t r, v; } u[4];     /* address registers as they were, for an instruction given up */
    jmp_buf out;
} F68;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define F68_LOW16 0
#define F68_LOW8 0
#else
#define F68_LOW16 2
#define F68_LOW8 3
#endif
#define FNOINL __attribute__((noinline))
static _Noreturn FNOINL void f_give(F68 *s) { while (s->un) { s->un--; s->r[s->u[s->un].r] = s->u[s->un].v; } longjmp(s->out, 1); }
static inline void f_keep(F68 *s, unsigned r) { int i = s->un++; s->u[i].r = r; s->u[i].v = s->r[r]; }
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define FSW16(v) __builtin_bswap16(v)
#define FSW32(v) __builtin_bswap32(v)
#else
#define FSW16(v) (v)
#define FSW32(v) (v)
#endif
static inline uint32_t f_w(F68 *s) { uint32_t v = FSW16(*(const uint16_t *)s->p); s->p += 2; return v; }
static inline uint32_t f_l(F68 *s) { uint32_t v = f_w(s); return v << 16 | f_w(s); }
static inline uint32_t f_rd32(const uint8_t *p)
{ return !((uintptr_t)p & 3) ? FSW32(*(const uint32_t *)p) : (uint32_t)FSW16(*(const uint16_t *)p) << 16 | FSW16(*(const uint16_t *)(p + 2)); }
static inline void f_wr32(uint8_t *p, uint32_t v)
{ if (!((uintptr_t)p & 3)) *(uint32_t *)p = FSW32(v); else { *(uint16_t *)p = FSW16((uint16_t)(v >> 16)); *(uint16_t *)(p + 2) = FSW16((uint16_t)v); } }
static void f_dirty(F68 *s, uint32_t a, uint32_t n);
#define F_DIRTY(s, a, n) do { if (s->map && (s->map[(a) >> 8] | s->map[((a) + (n) - 1) >> 8])) f_dirty(s, a, n); } while (0)
/* sizes: 0 byte, 1 word, 2 long */
static inline uint8_t *f_at(F68 *s, uint32_t a, unsigned z)
{ if (a >= s->top || (z && (a & 1))) f_give(s); return s->m + a; }        /* (top is 4 below the end) */
static inline uint32_t f_load(F68 *s, uint32_t a, unsigned z)
{ const uint8_t *p = f_at(s, a, z); return z == 2 ? f_rd32(p) : z ? FSW16(*(const uint16_t *)p) : *p; }
static inline void f_store(F68 *s, uint32_t a, unsigned z, uint32_t v)
{ uint8_t *p = f_at(s, a, z); F_DIRTY(s, a, 1u << z); if (z == 2) f_wr32(p, v); else if (z) *(uint16_t *)p = FSW16((uint16_t)v); else *p = (uint8_t)v; }
static uint32_t f_index(F68 *s, uint32_t base)
{
    uint32_t e = f_w(s), i;
    if (e & 0x100) f_give(s);
    i = s->r[e >> 12];
    if (!(e & 0x800)) i = (uint32_t)(int32_t)(int16_t)i;
    return base + (i << (e >> 9 & 3)) + (uint32_t)(int32_t)(int8_t)e;
}
/* the address of a memory operand; mode 5 is the most common one */
static FNOINL uint32_t f_ea(F68 *s, unsigned ea, unsigned z)
{
    unsigned n = (ea & 7) | 8;
    uint32_t a = s->r[n], k;
    switch (ea >> 3) {
    case 2: return a;
    case 3: f_keep(s, n); s->r[n] = a + (z ? z * 2 : n == 15 ? 2 : 1); return a;
    case 4: f_keep(s, n); return s->r[n] = a - (z ? z * 2 : n == 15 ? 2 : 1);
    case 5: return a + (uint32_t)(int32_t)(int16_t)f_w(s);
    case 6: return f_index(s, a);
    case 7:
        switch (ea & 7) {
        case 0: return (uint32_t)(int32_t)(int16_t)f_w(s);
        case 1: return f_l(s);
        case 2: k = (uint32_t)(s->p - s->m); return k + (uint32_t)(int32_t)(int16_t)f_w(s);
        case 3: k = (uint32_t)(s->p - s->m); return f_index(s, k);
        }
    }
    f_give(s);
}
/* a source operand; the bits above its size are not cleared */
static FNOINL uint32_t f_src(F68 *s, unsigned ea, unsigned z)
{
    if (ea < 16) { if (ea >= 8 && !z) f_give(s); return s->r[ea]; }
    if (ea == 0x3C) return z == 2 ? f_l(s) : f_w(s);
    return f_load(s, f_ea(s, ea, z), z);
}
static inline void f_dn(F68 *s, unsigned r, unsigned z, uint32_t v)
{
    if (z == 2) s->r[r] = v;
    else if (z) *(uint16_t *)((uint8_t *)&s->r[r] + F68_LOW16) = (uint16_t)v;
    else *((uint8_t *)&s->r[r] + F68_LOW8) = (uint8_t)v;
}
static inline void f_logic(F68 *s, uint32_t v, unsigned z)
{ s->n = s->z = z == 2 ? (int32_t)v : z ? (int16_t)v : (int8_t)v; s->v = s->c = 0; }
/* both work in the upper end of the word, so that the 32-bit flags are the right ones */
static uint32_t f_add(F68 *s, uint32_t a, uint32_t b, unsigned z)
{
    unsigned h = 32 - (8u << z);
    uint32_t r;
    a <<= h; b <<= h; r = a + b;
    s->c = s->x = r < a; s->v = ((a ^ r) & (b ^ r)) >> 31; s->n = s->z = (int32_t)r;
    return r >> h;
}
static uint32_t f_sub(F68 *s, uint32_t a, uint32_t b, unsigned z, int cmp)
{
    unsigned h = 32 - (8u << z);
    uint32_t r;
    a <<= h; b <<= h; r = a - b;
    s->c = a < b; s->v = ((a ^ b) & (a ^ r)) >> 31; s->n = s->z = (int32_t)r;
    if (!cmp) s->x = s->c;
    return r >> h;
}
static inline int f_cond(const F68 *s, unsigned cc)
{
    int r;
    switch (cc >> 1) {
    case 0: r = 1; break;
    case 1: r = !s->c && s->z; break;
    case 2: r = !s->c; break;
    case 3: r = s->z != 0; break;
    case 4: r = !s->v; break;
    case 5: r = s->n >= 0; break;
    case 6: r = (s->n < 0) == (int)s->v; break;
    default: r = s->z && (s->n < 0) == (int)s->v; break;
    }
    return r ^ (int)(cc & 1);
}
/* the next instruction at a; 0 when it lies outside the memory */
static inline int f_jump(F68 *s, uint32_t a) { s->p = s->m + a; return a < s->top && !(a & 1); }
static inline void f_push(F68 *s, uint32_t v) { uint32_t a = s->r[15] - 4; f_store(s, a, 2, v); s->r[15] = a; }

/* the shifts: kind 0 AS, 1 LS, 2 ROX (not here), 3 RO */
static uint32_t f_shift(F68 *s, uint32_t v, unsigned z, unsigned kind, int left, unsigned n)
{
    unsigned bits = 8u << z, h = 32 - bits;
    uint32_t r;
    v <<= h;                            /* at the upper end */
    s->v = s->c = 0;
    if (!n) { s->n = s->z = (int32_t)v; return v >> h; }
    if (kind == 3) {
        uint32_t low = v >> h;
        n &= bits - 1;
        if (!left) n = (bits - n) & (bits - 1);
        r = n ? low << n | low >> (bits - n) : low;
        r <<= h;
        s->c = left ? r >> h & 1 : r >> 31;
        s->n = s->z = (int32_t)r;
        return r >> h;
    }
    if (left) {
        if (n > 32) { s->c = s->x = 0; r = 0; } else { s->c = s->x = v >> (32 - n) & 1; if (n > bits) s->c = s->x = 0; r = n > 31 ? 0 : v << n; }
        if (kind == 0) {                /* V: the sign changed on the way */
            if (n >= bits) s->v = v != 0;
            else { int32_t t = (int32_t)v >> (31 - n); s->v = t != 0 && t != -1; }
            if (n >= bits && v == 0) s->v = 0;
        }
    } else if (kind == 0) {
        int32_t t = (int32_t)v >> h;
        s->c = s->x = n > 31 ? t < 0 : (uint32_t)(t >> (n - 1)) & 1;
        r = (uint32_t)(t >> (n > 31 ? 31 : n)) << h;
    } else {
        uint32_t t = v >> h;
        if (n > 32) { s->c = s->x = 0; r = 0; } else { s->c = s->x = t >> (n - 1) & 1; r = n > 31 ? 0 : (t >> n) << h; }
    }
    s->n = s->z = (int32_t)r;
    return r >> h;
}

static FNOINL int f_movem(F68 *s, uint32_t op)
{
    unsigned ea = op & 63, z = op & 0x40 ? 2 : 1, st = z * 2, i, n;
    uint32_t list = f_w(s), a;
    uint8_t *p;
    n = (unsigned)__builtin_popcount(list) * st;
    if ((ea >> 3) == 4) {               /* registers to -(An) */
        unsigned r = (ea & 7) | 8;
        uint32_t t = s->r[r];
        if (op & 0x400) f_give(s);
        a = t - n;
        if (a >= s->top || t > s->top + 4 || (a & 1) || (list & (0x8000u >> r))) f_give(s);
        if (n && s->map) f_dirty(s, a, n);
        for (i = 0, p = s->m + t; list; i++, list >>= 1) if (list & 1) { p -= st; if (z == 2) f_wr32(p, s->r[15 - i]); else *(uint16_t *)p = FSW16((uint16_t)s->r[15 - i]); }
        s->r[r] = a;
        return 1;
    }
    if ((ea >> 3) < 2) f_give(s);
    if ((ea >> 3) == 3) { if (!(op & 0x400)) f_give(s); a = s->r[(ea & 7) | 8]; } else a = f_ea(s, ea, z);
    if (a >= s->top || a + n > s->top + 4 || (a & 1)) f_give(s);
    p = s->m + a;
    if (op & 0x400) {
        for (i = 0; list; i++, list >>= 1) if (list & 1) { s->r[i] = z == 2 ? f_rd32(p) : (uint32_t)(int32_t)(int16_t)FSW16(*(uint16_t *)p); p += st; }
        if ((ea >> 3) == 3) s->r[(ea & 7) | 8] = a + n;
    } else if (n && s->map) f_dirty(s, a, n);
    if (!(op & 0x400))
        for (i = 0; list; i++, list >>= 1) if (list & 1) { if (z == 2) f_wr32(p, s->r[i]); else *(uint16_t *)p = FSW16((uint16_t)s->r[i]); p += st; }
    return 1;
}
static FNOINL void f_line0(F68 *s, uint32_t op)
{
    unsigned ea = op & 63, z = op >> 6 & 3, k = op >> 9 & 7;
    uint32_t b, v, a = 0;
    if ((op & 0x100) || k == 4) {       /* the bit instructions */
        if (op & 0x100) { if ((ea >> 3) == 1) f_give(s); b = s->r[k]; } else b = f_w(s);
        if ((ea >> 3) == 0) {
            uint32_t bit = UINT32_C(1) << (b & 31);
            v = s->r[ea];
            s->z = (v & bit) != 0;
            if (z == 1) s->r[ea] = v ^ bit; else if (z == 2) s->r[ea] = v & ~bit; else if (z == 3) s->r[ea] = v | bit;
        } else {
            uint32_t bit = UINT32_C(1) << (b & 7);
            if (ea > (z ? 0x39 : 0x3B)) f_give(s);
            a = f_ea(s, ea, 0); v = f_load(s, a, 0);
            s->z = (v & bit) != 0;
            if (z) F_DIRTY(s, a, 1);
            if (z) s->m[a] = (uint8_t)(z == 1 ? v ^ bit : z == 2 ? v & ~bit : v | bit);
        }
        return;
    }
    if (z == 3 || k == 7 || ea > (k == 6 ? 0x3B : 0x39) || (ea >> 3) == 1) f_give(s);
    b = z == 2 ? f_l(s) : f_w(s);
    if (ea < 8) v = s->r[ea]; else { a = f_ea(s, ea, z); v = f_load(s, a, z); }
    switch (k) {
    case 0: v |= b; f_logic(s, v, z); break;
    case 1: v &= b; f_logic(s, v, z); break;
    case 2: v = f_sub(s, v, b, z, 0); break;
    case 3: v = f_add(s, v, b, z); break;
    case 5: v ^= b; f_logic(s, v, z); break;
    default: f_sub(s, v, b, z, 1); return;
    }
    if (ea < 8) f_dn(s, ea, z, v); else f_store(s, a, z, v);
}
/* line 4; 0: the program goes on outside the memory */
static FNOINL int f_line4(F68 *s, uint32_t op)
{
    unsigned ea = op & 63, z = op >> 6 & 3;
    uint32_t v, a;
    if (op == 0x4E75) { a = f_load(s, s->r[15], 2); s->r[15] += 4; return f_jump(s, a); }
    if ((op & 0x1C0) == 0x1C0 && (ea >> 3) >= 2) {      /* LEA */
        if ((ea >> 3) == 3 || (ea >> 3) == 4 || ea == 0x3C) f_give(s);
        s->r[(op >> 9 & 7) | 8] = f_ea(s, ea, 2);
        return 1;
    }
    switch (op >> 6 & 63) {
    case 0x3A:                                          /* JSR */
    case 0x3B:                                          /* JMP */
        if ((ea >> 3) < 2 || (ea >> 3) == 3 || (ea >> 3) == 4 || ea == 0x3C) f_give(s);
        a = f_ea(s, ea, 2);
        if (!(op & 0x40)) f_push(s, (uint32_t)(s->p - s->m));
        return f_jump(s, a);
    case 0x39:
        if ((op & 0x38) == 0x10) {                      /* LINK */
            unsigned r = (op & 7) | 8;
            int32_t d = (int16_t)f_w(s);
            if (r == 15) f_give(s);
            f_push(s, s->r[r]);
            s->r[r] = s->r[15];
            s->r[15] += (uint32_t)d;
            return 1;
        }
        if ((op & 0x38) == 0x18) {                      /* UNLK */
            unsigned r = (op & 7) | 8;
            a = s->r[r];
            v = f_load(s, a, 2);
            s->r[15] = a + 4;
            s->r[r] = v;
            return 1;
        }
        if (op == 0x4E71) return 1;
        break;
    case 0x21:
        if (ea < 8) { v = s->r[ea]; v = v >> 16 | v << 16; s->r[ea] = v; f_logic(s, v, 2); return 1; }                       /* SWAP */
        if ((ea >> 3) == 1 || (ea >> 3) == 3 || (ea >> 3) == 4 || ea == 0x3C) break;
        a = f_ea(s, ea, 2); f_push(s, a);               /* PEA */
        return 1;
    case 0x22: case 0x23:
        if (ea < 8) {                                   /* EXT */
            v = s->r[ea];
            if (op & 0x40) { v = (uint32_t)(int32_t)(int16_t)v; s->r[ea] = v; } else { v = (uint32_t)(int32_t)(int8_t)v; f_dn(s, ea, 1, v); }
            f_logic(s, v, 2);
            return 1;
        }
        return f_movem(s, op);
    case 0x32: case 0x33: return f_movem(s, op);
    case 0x27: if (ea < 8) { v = (uint32_t)(int32_t)(int8_t)s->r[ea]; s->r[ea] = v; f_logic(s, v, 2); return 1; } break;     /* EXTB */
    case 0x30: {                                        /* MULU.L, MULS.L */
        uint32_t e = f_w(s), hi;
        if ((ea >> 3) == 1) f_give(s);
        a = s->r[e >> 12 & 7]; v = f_src(s, ea, 2);
        if (e & 0x800) { int64_t t = (int64_t)(int32_t)a * (int32_t)v; v = (uint32_t)t; hi = (uint32_t)((uint64_t)t >> 32); s->v = hi != (uint32_t)((int32_t)v >> 31); }
        else { uint64_t t = (uint64_t)a * v; v = (uint32_t)t; hi = (uint32_t)(t >> 32); s->v = hi != 0; }
        s->n = s->z = (int32_t)v; s->c = 0;
        if (e & 0x400) { s->r[e & 7] = hi; s->v = 0; s->n = (int32_t)hi; s->z = (hi | v) != 0; }
        s->r[e >> 12 & 7] = v;
        return 1; }
    case 0x31: {                                        /* DIVU.L, DIVS.L of 32 bits */
        uint32_t e = f_w(s), q, m;
        if ((ea >> 3) == 1) f_give(s);
        a = s->r[e >> 12 & 7]; v = f_src(s, ea, 2);
        if (!v) f_give(s);
        if (e & 0x800) {
            if (v == 0xFFFFFFFFu || ((e & 0x400) && s->r[e & 7] != (uint32_t)((int32_t)a >> 31))) f_give(s);
            q = (uint32_t)((int32_t)a / (int32_t)v);
        } else { if ((e & 0x400) && s->r[e & 7]) f_give(s); q = a / v; }
        m = a - q * v;
        if ((e & 0x400) || (e & 7) != (e >> 12 & 7)) s->r[e & 7] = m;
        s->r[e >> 12 & 7] = q;
        s->n = s->z = (int32_t)q; s->v = s->c = 0;
        return 1; }
    case 0x08: case 0x09: case 0x0A:                    /* CLR */
        if ((ea >> 3) == 1 || ea > 0x39) break;
        if (ea < 8) f_dn(s, ea, z, 0); else f_store(s, f_ea(s, ea, z), z, 0);
        f_logic(s, 0, 2);
        return 1;
    case 0x10: case 0x11: case 0x12:                    /* NEG */
    case 0x18: case 0x19: case 0x1A:                    /* NOT */
        if ((ea >> 3) == 1 || ea > 0x39) break;
        a = 0;
        if (ea < 8) v = s->r[ea]; else { a = f_ea(s, ea, z); v = f_load(s, a, z); }
        if (op & 0x200) { v = ~v; f_logic(s, v, z); } else v = f_sub(s, 0, v, z, 0);
        if (ea < 8) f_dn(s, ea, z, v); else f_store(s, a, z, v);
        return 1;
    case 0x28: case 0x29: case 0x2A: f_logic(s, f_src(s, ea, z), z); return 1;                                               /* TST */
    }
    f_give(s);
}
static FNOINL void f_line5(F68 *s, uint32_t op, int *jump)
{
    unsigned ea = op & 63, z = op >> 6 & 3;
    uint32_t q = op >> 9 & 7, a, v;
    if (z == 3) {
        unsigned cc = op >> 8 & 15;
        if ((ea >> 3) == 1) {                           /* DBcc */
            const uint8_t *at = s->p;
            int32_t d = (int16_t)f_w(s);
            if (!f_cond(s, cc)) { uint32_t n = s->r[ea & 7] - 1; f_dn(s, ea & 7, 1, n); if ((uint16_t)n != 0xFFFF) *jump = !f_jump(s, (uint32_t)(at - s->m) + (uint32_t)d); }
            return;
        }
        if (ea > 0x39) f_give(s);
        v = f_cond(s, cc) ? 0xFF : 0;
        if (ea < 8) f_dn(s, ea, 0, v); else f_store(s, f_ea(s, ea, 0), 0, v);
        return;
    }
    if (!q) q = 8;
    if ((ea >> 3) == 1) { if (!z) f_give(s); s->r[ea] += op & 0x100 ? (uint32_t)-(int32_t)q : q; return; }
    if (ea < 8) { v = op & 0x100 ? f_sub(s, s->r[ea], q, z, 0) : f_add(s, s->r[ea], q, z); f_dn(s, ea, z, v); return; }
    if (ea > 0x39) f_give(s);
    a = f_ea(s, ea, z); v = f_load(s, a, z);
    f_store(s, a, z, op & 0x100 ? f_sub(s, v, q, z, 0) : f_add(s, v, q, z));
}
static uint32_t f_xadd(F68 *s, uint32_t a, uint32_t b, unsigned z, int sub)     /* ADDX, SUBX */
{
    unsigned h = 32 - (8u << z);
    uint32_t r, x = s->x, m = z == 2 ? ~0u : (1u << (8u << z)) - 1;
    a &= m; b &= m;
    r = sub ? a - b - x : a + b + x;
    r &= m;
    s->c = s->x = sub ? a < b || (x && a == b) : r < a || (x && r == a);
    a <<= h; b <<= h; x = r << h;
    s->v = (sub ? (a ^ b) & (a ^ x) : (a ^ x) & (b ^ x)) >> 31;
    s->n = (int32_t)x; if (x) s->z = 1;
    return r;
}
static FNOINL void f_alu(F68 *s, uint32_t op)
{
    unsigned line = op >> 12, ea = op & 63, z = op >> 6 & 3, n = op >> 9 & 7;
    uint32_t a, b, v;
    if (z == 3) {
        if (line == 8) {                                /* DIVU.W, DIVS.W */
            b = f_src(s, ea, 1); a = s->r[n];
            if ((ea >> 3) == 1 || !(uint16_t)b) f_give(s);
            if (op & 0x100) {
                int32_t d = (int16_t)b, q;
                if (a == 0x80000000u) f_give(s);
                q = (int32_t)a / d;
                if (q != (int16_t)q) f_give(s);
                v = (uint32_t)q; s->n = s->z = q; a = (uint32_t)((int32_t)a - q * d);
            } else {
                uint32_t d = (uint16_t)b;
                v = a / d;
                if (v > 0xFFFF) f_give(s);
                s->n = s->z = (int16_t)v; a -= v * d;
            }
            s->v = s->c = 0;
            s->r[n] = a << 16 | (v & 0xFFFF);
            return;
        }
        if (line == 12) {                               /* MULU.W, MULS.W */
            if ((ea >> 3) == 1) f_give(s);
            b = f_src(s, ea, 1);
            v = op & 0x100 ? (uint32_t)((int32_t)(int16_t)s->r[n] * (int16_t)b) : (uint32_t)(uint16_t)s->r[n] * (uint16_t)b;
            s->r[n] = v; s->n = s->z = (int32_t)v; s->v = s->c = 0;
            return;
        }
        if (op & 0x100) b = f_src(s, ea, 2); else b = (uint32_t)(int32_t)(int16_t)f_src(s, ea, 1);          /* ADDA, SUBA, CMPA */
        if (line == 9) s->r[n | 8] -= b; else if (line == 13) s->r[n | 8] += b; else f_sub(s, s->r[n | 8], b, 2, 1);
        return;
    }
    if (!(op & 0x100)) {                                /* the result to Dn */
        if ((line == 8 || line == 12) && (ea >> 3) == 1) f_give(s);
        b = f_src(s, ea, z); a = s->r[n];
        switch (line) {
        case 8: v = a | b; f_logic(s, v, z); break;
        case 9: v = f_sub(s, a, b, z, 0); break;
        case 11: f_sub(s, a, b, z, 1); return;
        case 12: v = a & b; f_logic(s, v, z); break;
        default: v = f_add(s, a, b, z); break;
        }
        f_dn(s, n, z, v);
        return;
    }
    if (line == 11 && (ea >> 3) == 1) {                 /* CMPM */
        b = f_load(s, f_ea(s, 0x18 | (ea & 7), z), z); a = f_load(s, f_ea(s, 0x18 | n, z), z);
        f_sub(s, a, b, z, 1);
        return;
    }
    if (ea < 16 && line != 11) {
        if (line == 9 || line == 13) {
            if (ea >= 8) f_give(s);                     /* -(Ay),-(Ax) */
            f_dn(s, n, z, f_xadd(s, s->r[n], s->r[ea], z, line == 9));
            return;
        }
        if (line == 12 && z) {                          /* EXG */
            unsigned x, y;
            if (z == 1) { if (ea < 8) x = n, y = ea; else x = n | 8, y = ea; } else if (ea >= 8) x = n, y = ea; else f_give(s);
            v = s->r[x]; s->r[x] = s->r[y]; s->r[y] = v;
            return;
        }
        f_give(s);                                      /* BCD, PACK */
    }
    if (ea > 0x39) f_give(s);
    b = s->r[n];                                        /* the result to memory (EOR: also Dn) */
    if (ea < 8) { v = s->r[ea] ^ b; f_logic(s, v, z); f_dn(s, ea, z, v); return; }
    a = f_ea(s, ea, z); v = f_load(s, a, z);
    switch (line) {
    case 8: v |= b; f_logic(s, v, z); break;
    case 9: v = f_sub(s, v, b, z, 0); break;
    case 11: v ^= b; f_logic(s, v, z); break;
    case 12: v &= b; f_logic(s, v, z); break;
    default: v = f_add(s, v, b, z); break;
    }
    f_store(s, a, z, v);
}
static FNOINL void f_field(F68 *s, uint32_t op)         /* the bit fields */
{
    unsigned ea = op & 63, k = op >> 8 & 7, w, o, i, n = 0, d;
    uint32_t e, m, v, a = 0, t;
    int32_t off;
    if (!(op & 0x800) || (ea >> 3) == 1 || (ea >> 3) == 3 || (ea >> 3) == 4 || ea > ((k & 1) && k != 7 ? 0x3B : k ? 0x39 : 0x3B)) f_give(s);
    e = f_w(s); d = e >> 12 & 7;
    off = (e & 0x800) ? (int32_t)s->r[e >> 6 & 7] : (int32_t)(e >> 6 & 31);
    w = (e & 0x20 ? s->r[e & 7] : e) & 31;
    if (!w) w = 32;
    m = ~0u << (32 - w);                                /* the field at the upper end */
    if (ea < 8) { o = off & 31; v = s->r[ea]; if (o) v = v << o | v >> (32 - o); }
    else {
        a = f_ea(s, ea, 0) + (uint32_t)(off >> 3); o = off & 7; n = (o + w + 7) >> 3;
        if (n > 4) f_give(s);
        for (v = 0, i = 0; i < 4; i++) v = v << 8 | (i < n ? f_load(s, a + i, 0) : 0);
        v <<= o;
    }
    t = v & m;
    if (k == 7) t = s->r[d] << (32 - w);
    s->n = s->z = (int32_t)t; s->v = s->c = 0;
    switch (k) {
    case 0: return;
    case 1: s->r[d] = t >> (32 - w); return;
    case 3: s->r[d] = (uint32_t)((int32_t)t >> (32 - w)); return;
    case 5: for (i = 0; i < w && !(t & (0x80000000u >> i)); i++) ; s->r[d] = (uint32_t)off + i; return;
    case 2: t = ~v & m; break;
    case 4: t = 0; break;
    case 6: t = m; break;
    }
    if (ea < 8) { v = (v & ~m) | t; s->r[ea] = o ? v >> o | v << (32 - o) : v; return; }
    v = ((v & ~m) | t) >> o; m >>= o;
    F_DIRTY(s, a, n);
    for (i = 0; i < n; i++) { uint8_t mm = (uint8_t)(m >> (24 - 8 * i)); s->m[a + i] = (uint8_t)((s->m[a + i] & ~mm) | ((v >> (24 - 8 * i)) & mm)); }
}
/* one instruction at s->p; 0: the program goes on outside the memory */
static inline __attribute__((always_inline)) int f_step(F68 *s)
{
    uint32_t op = f_w(s), v, z;
        switch (op >> 12) {
        case 0: f_line0(s, op); break;
        case 1: case 2: case 3: {                       /* MOVE */
            unsigned d = (op >> 9 & 7) | (op >> 3 & 0x38);
            z = op >> 12 == 1 ? 0 : op >> 12 == 2 ? 2 : 1;
            v = f_src(s, op & 63, z);
            if (d < 8) { f_dn(s, d, z, v); f_logic(s, v, z); }
            else if (d < 16) { if (!z) f_give(s); s->r[d] = z == 2 ? v : (uint32_t)(int32_t)(int16_t)v; }
            else { if (d > 0x39) f_give(s); f_store(s, f_ea(s, d, z), z, v); f_logic(s, v, z); }
            break; }
        case 4: if (!f_line4(s, op)) return 0; break;
        case 5: { int j = 0; f_line5(s, op, &j); if (j) return 0; break; }
        case 6: {
            unsigned cc = op >> 8 & 15;
            uint32_t at = (uint32_t)(s->p - s->m);
            int32_t d = (int8_t)op;
            if (cc > 1 && !f_cond(s, cc)) { if (!d) s->p += 2; else if (d == -1) s->p += 4; break; }
            if (!d) d = (int16_t)f_w(s); else if (d == -1) d = (int32_t)f_l(s);
            if (cc == 1) f_push(s, (uint32_t)(s->p - s->m));
            if (!f_jump(s, at + (uint32_t)d)) return 0;
            break; }
        case 7: if (op & 0x100) f_give(s); s->r[op >> 9 & 7] = (uint32_t)(int32_t)(int8_t)op; f_logic(s, op, 0); break;
        case 8: case 9: case 11: case 12: case 13: f_alu(s, op); break;
        case 14: {
            unsigned k = op >> 3 & 3, cnt = op >> 9 & 7;
            z = op >> 6 & 3;
            if (z == 3) { f_field(s, op); break; }
            if (k == 2) f_give(s);
            if (op & 0x20) cnt = s->r[cnt] & 63; else if (!cnt) cnt = 8;
            f_dn(s, op & 7, z, f_shift(s, s->r[op & 7], z, k, op >> 8 & 1, cnt));
            break; }
        default: f_give(s);
        }
    return 1;
}
static unsigned fast68(qec64_cpu *c, unsigned max)
{
    F68 st, *const s = &st;
    volatile unsigned left = max;
    unsigned i;
    if (c->pc >= c->ram_size - 64 || (c->pc & 1)) return 0;
    for (i = 0; i < 8; i++) { s->r[i] = (uint32_t)c->d[i]; s->r[i + 8] = (uint32_t)c->a[i]; }
    s->m = c->ram; s->top = (uint32_t)c->ram_size - 4; s->p = s->start = c->ram + (uint32_t)c->pc;
    s->n = c->ccr & NF ? -1 : 0; s->z = !(c->ccr & ZF);
    s->v = !!(c->ccr & VF); s->c = !!(c->ccr & CF); s->x = !!(c->ccr & XF);
    s->un = 0; s->map = c->code_map;
    if (setjmp(s->out)) { s->p = s->start; left = left + 1; goto out; }
    {
    unsigned n = left;
    while (n) {
        left = --n;
        s->start = s->p; s->un = 0;
        if (!f_step(s)) goto out;
    }
    }
out:
    for (i = 0; i < 8; i++) { c->d[i] = s->r[i]; c->a[i] = s->r[i + 8]; }
    c->pc = (uint32_t)(s->p - s->m);
    c->ccr = (uint8_t)((s->x ? XF : 0) | (s->n < 0 ? NF : 0) | (s->z ? 0 : ZF) | (s->v ? VF : 0) | (s->c ? CF : 0));
    return max - left;
}
