/* The common 32-bit x86 instructions on a short way, for the SH-4 (included by qrx86core.c).
 * fast86() runs until an instruction it does not have, or one whose memory is not in the
 * translation cache; that one is left untouched for exec_one(), which also raises all faults. */
#define F_INL static inline __attribute__((always_inline))
#define F_NOINL __attribute__((noinline))
F_INL uint8_t *f_rp(x86cpu *c, uint32_t a, unsigned n)
{
    unsigned i = (a >> 12) & 63u, o = a & X86_PAGE_MASK;
    return c->tlb_rtag[i] == ((a - o) | 1u) && o <= X86_PAGE_SIZE - n ? c->tlb_rptr[i] + o : NULL;
}
F_INL uint8_t *f_wp(x86cpu *c, uint32_t a, unsigned n)
{
    unsigned i = (a >> 12) & 63u, o = a & X86_PAGE_MASK;
    return c->tlb_wtag[i] == ((a - o) | 1u) && o <= X86_PAGE_SIZE - n ? c->tlb_wptr[i] + o : NULL;
}
static F_NOINL uint8_t *f_rp4(x86cpu *c, uint32_t a) { return f_rp(c, a, 4); }
static F_NOINL uint8_t *f_wp4(x86cpu *c, uint32_t a) { return f_wp(c, a, 4); }
static F_NOINL uint8_t *f_rp1(x86cpu *c, uint32_t a) { return f_rp(c, a, 1); }
static F_NOINL uint8_t *f_wp1(x86cpu *c, uint32_t a) { return f_wp(c, a, 1); }
/* the address of a memory operand; *pp behind the ModRM byte b */
static F_NOINL uint32_t f_ea86(x86cpu *c, const uint8_t **pp, unsigned b)
{
    const uint8_t *p = *pp;
    unsigned mod = b >> 6, rm = b & 7;
    uint32_t a;
    if (rm == 4) {
        unsigned s = *p++, ix = s >> 3 & 7;
        if ((s & 7) == 5 && !mod) { a = ld32(p); p += 4; } else a = c->r[s & 7];
        if (ix != 4) a += c->r[ix] << (s >> 6);
    } else if (rm == 5 && !mod) { a = ld32(p); p += 4; }
    else a = c->r[rm];
    if (mod == 1) a += (uint32_t)(int32_t)(int8_t)*p++;
    else if (mod == 2) { a += ld32(p); p += 4; }
    *pp = p;
    return a;
}
F_INL int f_cond86(x86cpu *c, unsigned cc)
{
    if (c->lf_op == LF_SUB && c->lf_sz == 32) {
        uint32_t a = c->lf_a, b = c->lf_b;
        switch (cc) {
        case 2: return a < b;
        case 3: return a >= b;
        case 4: return a == b;
        case 5: return a != b;
        case 6: return a <= b;
        case 7: return a > b;
        case 12: return (int32_t)a < (int32_t)b;
        case 13: return (int32_t)a >= (int32_t)b;
        case 14: return (int32_t)a <= (int32_t)b;
        case 15: return (int32_t)a > (int32_t)b;
        }
    }
    return cond(c, (int)cc);
}
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define F_R8(n) (((uint8_t *)&c->r[(n) & 3])[(n) >> 2 & 1])
#else
#define F_R8(n) (((uint8_t *)&c->r[(n) & 3])[3 - ((n) >> 2 & 1)])
#endif
/* sets the window [lo, lo + 4096) of the code at eip; 0: leave it to exec_one */
static F_NOINL int f_window(x86cpu *c, uint32_t eip, uint32_t stop)
{
    uint32_t lo = eip & ~X86_PAGE_MASK;
    uint8_t *q;
    if (stop - lo < X86_PAGE_SIZE) return 0;
    if (c->hle_count && (c->hle_base - lo < X86_PAGE_SIZE || lo - c->hle_base < c->hle_count)) return 0;
    if (c->f_lim == X86_PAGE_SIZE && c->f_lo == lo) return 1;
    if (!(q = f_rp(c, lo, 1))) return 0;
    c->f_lo = lo; c->f_base = q; c->f_lim = X86_PAGE_SIZE;
    return 1;
}
static unsigned fast86(x86cpu *c, uint32_t stop, unsigned max)
{
    const uint8_t *p, *start, *end;
    uint32_t *const r = c->r;
    uint32_t a, v, t;
    unsigned left = max, b, op;
    uint8_t *h;
    if (c->sbase[X86_DS] | c->sbase[X86_SS] | c->sbase[X86_CS]) return 0;
    t = c->eip;
newpage:
    if (!f_window(c, t, stop)) { c->eip = t; return max - left; }
    p = c->f_base + (t - c->f_lo);
    end = c->f_base + X86_PAGE_SIZE - 16;               /* the longest instruction fits before the page's end */
#define F_FLAGS(o, res, x, y) (c->lf_op = (o), c->lf_sz = 32, c->lf_res = (res), c->lf_a = (x), c->lf_b = (y))
#define F_JUMP(to) do { t = (to); if (t - c->f_lo < X86_PAGE_SIZE - 16) p = c->f_base + (t - c->f_lo); else { left--; goto newpage; } } while (0)
#define F_HERE() (c->f_lo + (uint32_t)(p - c->f_base))
#define F_EA() (b >> 6 == 1 && (b & 7) != 4 ? r[b & 7] + (uint32_t)(int32_t)(int8_t)*p++ : f_ea86(c, &p, b))
#define F_RD32(to) do { if (b >= 0xC0) to = r[b & 7]; else { a = F_EA(); if (!(h = f_rp4(c, a))) goto slow; to = ld32(h); } } while (0)
#define F_RD8(to) do { if (b >= 0xC0) to = F_R8(b & 7); else { a = F_EA(); if (!(h = f_rp1(c, a))) goto slow; to = *h; } } while (0)
#define F_REG (b >> 3 & 7)
    while (left && p <= end) {
        start = p;
        op = *p++;
        switch (op) {
#define F_ALU(base, expr, fl, store) \
        case base + 1: b = *p++; t = r[F_REG]; \
            if (b >= 0xC0) { v = r[b & 7]; a = (expr); if (store) r[b & 7] = a; } \
            else { a = F_EA(); h = store ? f_wp4(c, a) : f_rp4(c, a); if (!h) goto slow; v = ld32(h); a = (expr); if (store) st32(h, a); } \
            F_FLAGS(fl, a, v, t); break; \
        case base + 3: b = *p++; F_RD32(t); v = r[F_REG]; a = (expr); if (store) r[F_REG] = a; F_FLAGS(fl, a, v, t); break; \
        case base + 5: t = ld32(p); p += 4; v = r[0]; a = (expr); if (store) r[0] = a; F_FLAGS(fl, a, v, t); break;
        F_ALU(0x00, v + t, LF_ADD, 1)
        F_ALU(0x08, v | t, LF_LOGIC, 1)
        F_ALU(0x20, v & t, LF_LOGIC, 1)
        F_ALU(0x28, v - t, LF_SUB, 1)
        F_ALU(0x30, v ^ t, LF_LOGIC, 1)
        F_ALU(0x38, v - t, LF_SUB, 0)
        case 0x11: case 0x13: case 0x19: case 0x1B:     /* ADC, SBB between registers */
            b = *p++;
            if (b < 0xC0) goto slow;
            { unsigned d = op & 2 ? F_REG : (b & 7), s = op & 2 ? (b & 7) : F_REG; r[d] = alu(c, op >> 3, r[d], r[s], 32); }
            break;
        /* the byte forms */
        case 0x00: case 0x08: case 0x20: case 0x28: case 0x30: case 0x38: case 0x84:
            b = *p++; t = F_R8(F_REG);
            { int o = op == 0x84 ? 4 : (int)(op >> 3), st = op < 0x38;
              if (b >= 0xC0) { v = alu(c, o, F_R8(b & 7), t, 8); if (st) F_R8(b & 7) = (uint8_t)v; }
              else { a = F_EA(); h = st ? f_wp1(c, a) : f_rp1(c, a); if (!h) goto slow; v = alu(c, o, *h, t, 8); if (st) *h = (uint8_t)v; } }
            break;
        case 0x02: case 0x0A: case 0x22: case 0x2A: case 0x32: case 0x3A:
            b = *p++; F_RD8(t); v = alu(c, (int)(op >> 3), F_R8(F_REG), t, 8); if (op != 0x3A) F_R8(F_REG) = (uint8_t)v; break;
        case 0x04: case 0x0C: case 0x24: case 0x2C: case 0x34: F_R8(0) = (uint8_t)alu(c, (int)(op >> 3), F_R8(0), *p++, 8); break;
        case 0x3C: case 0xA8: alu(c, op == 0x3C ? 7 : 4, F_R8(0), *p++, 8); break;
        case 0xA9: v = r[0] & ld32(p); p += 4; F_FLAGS(LF_LOGIC, v, 0, 0); break;
        case 0x40 ... 0x4F: r[op & 7] = incdec(c, r[op & 7], 32, op >= 0x48); break;
        case 0x50 ... 0x57: v = r[op & 7]; a = r[X86_ESP] - 4; if (!(h = f_wp4(c, a))) goto slow; st32(h, v); r[X86_ESP] = a; break;
        case 0x58 ... 0x5F: a = r[X86_ESP]; if (!(h = f_rp4(c, a))) goto slow; r[X86_ESP] = a + 4; r[op & 7] = ld32(h); break;
        case 0x68: case 0x6A:
            if (op == 0x68) { v = ld32(p); p += 4; } else v = (uint32_t)(int32_t)(int8_t)*p++;
            a = r[X86_ESP] - 4; if (!(h = f_wp4(c, a))) goto slow; st32(h, v); r[X86_ESP] = a; break;
        case 0x69: case 0x6B: {
            int64_t q;
            b = *p++; F_RD32(v);
            if (op == 0x69) { t = ld32(p); p += 4; } else t = (uint32_t)(int32_t)(int8_t)*p++;
        imul:
            q = (int64_t)(int32_t)v * (int32_t)t;
            r[F_REG] = (uint32_t)q;
            F_FLAGS(LF_LOGIC, (uint32_t)q, 0, 0);
            set_arith(c, X86_CF | X86_OF, q != (int32_t)q ? (X86_CF | X86_OF) : 0);
            break; }
        case 0x70 ... 0x7F: p++; if (f_cond86(c, op & 15)) F_JUMP(F_HERE() + (uint32_t)(int32_t)(int8_t)p[-1]); break;
        case 0x81: case 0x83:
            b = *p++;
            if (b >= 0xC0) h = NULL; else { a = F_EA(); h = F_REG == 7 ? f_rp4(c, a) : f_wp4(c, a); if (!h) goto slow; }
            if (op == 0x81) { t = ld32(p); p += 4; } else t = (uint32_t)(int32_t)(int8_t)*p++;
            v = alu32(c, F_REG, h ? ld32(h) : r[b & 7], t);
            if (F_REG != 7) { if (h) st32(h, v); else r[b & 7] = v; }
            break;
        case 0x80:
            b = *p++;
            if (b >= 0xC0) h = &F_R8(b & 7); else { a = F_EA(); h = F_REG == 7 ? f_rp1(c, a) : f_wp1(c, a); if (!h) goto slow; }
            v = alu(c, F_REG, *h, *p, 8); p++;
            if (F_REG != 7) *h = (uint8_t)v;
            break;
        case 0x85: b = *p++; F_RD32(v); v &= r[F_REG]; F_FLAGS(LF_LOGIC, v, 0, 0); break;
        case 0x87: b = *p++; if (b < 0xC0) goto slow; v = r[b & 7]; r[b & 7] = r[F_REG]; r[F_REG] = v; break;
        case 0x88: b = *p++; if (b >= 0xC0) F_R8(b & 7) = F_R8(F_REG); else { a = F_EA(); if (!(h = f_wp1(c, a))) goto slow; *h = F_R8(F_REG); } break;
        case 0x89: b = *p++; if (b >= 0xC0) r[b & 7] = r[F_REG]; else { a = F_EA(); if (!(h = f_wp4(c, a))) goto slow; st32(h, r[F_REG]); } break;
        case 0x8A: b = *p++; F_RD8(v); F_R8(F_REG) = (uint8_t)v; break;
        case 0x8B: b = *p++; F_RD32(v); r[F_REG] = v; break;
        case 0x8D: b = *p++; if (b >= 0xC0) goto slow; v = F_EA(); r[F_REG] = v; break;
        case 0x90: break;
        case 0x98: r[0] = (uint32_t)(int32_t)(int16_t)r[0]; break;
        case 0x99: r[X86_EDX] = (uint32_t)((int32_t)r[0] >> 31); break;
        case 0xA0: if (!(h = f_rp1(c, ld32(p)))) goto slow; p += 4; F_R8(0) = *h; break;
        case 0xA1: if (!(h = f_rp4(c, ld32(p)))) goto slow; p += 4; r[0] = ld32(h); break;
        case 0xA2: if (!(h = f_wp1(c, ld32(p)))) goto slow; p += 4; *h = F_R8(0); break;
        case 0xA3: if (!(h = f_wp4(c, ld32(p)))) goto slow; p += 4; st32(h, r[0]); break;
        case 0xB0 ... 0xB7: F_R8(op & 7) = *p++; break;
        case 0xB8 ... 0xBF: r[op & 7] = ld32(p); p += 4; break;
        case 0xC1: case 0xD1: case 0xD3:
            b = *p++;
            if (b >= 0xC0) h = NULL; else { a = F_EA(); if (!(h = f_wp4(c, a))) goto slow; }
            t = op == 0xC1 ? *p++ : op == 0xD1 ? 1u : (r[X86_ECX] & 0xFF);
            v = shift(c, F_REG, h ? ld32(h) : r[b & 7], t, 32);
            if (h) st32(h, v); else r[b & 7] = v;
            break;
        case 0xC2: a = r[X86_ESP]; if (!(h = f_rp4(c, a))) goto slow; r[X86_ESP] = a + 4 + ld16(p); F_JUMP(ld32(h)); break;
        case 0xC3: a = r[X86_ESP]; if (!(h = f_rp4(c, a))) goto slow; r[X86_ESP] = a + 4; F_JUMP(ld32(h)); break;
        case 0xC6: b = *p++; if (b >= 0xC0) goto slow; a = F_EA(); if (!(h = f_wp1(c, a))) goto slow; *h = *p++; break;
        case 0xC7: b = *p++; if (b >= 0xC0) goto slow; a = F_EA(); if (!(h = f_wp4(c, a))) goto slow; st32(h, ld32(p)); p += 4; break;
        case 0xC9: a = r[X86_EBP]; if (!(h = f_rp4(c, a))) goto slow; r[X86_ESP] = a + 4; r[X86_EBP] = ld32(h); break;
        case 0xE8:
            t = ld32(p); p += 4; v = F_HERE();
            a = r[X86_ESP] - 4; if (!(h = f_wp4(c, a))) goto slow; st32(h, v); r[X86_ESP] = a;
            F_JUMP(v + t); break;
        case 0xE9: t = ld32(p); p += 4; F_JUMP(F_HERE() + t); break;
        case 0xEB: p++; F_JUMP(F_HERE() + (uint32_t)(int32_t)(int8_t)p[-1]); break;
        case 0xF6:
            b = *p++;
            if (F_REG > 1) goto slow;
            F_RD8(v); alu(c, 4, v, *p, 8); p++;
            break;
        case 0xF7:
            b = *p++;
            switch (F_REG) {
            case 0: case 1: F_RD32(v); v &= ld32(p); p += 4; F_FLAGS(LF_LOGIC, v, 0, 0); break;
            case 2: if (b < 0xC0) goto slow; r[b & 7] = ~r[b & 7]; break;
            case 3: if (b < 0xC0) goto slow; v = r[b & 7]; r[b & 7] = 0u - v; F_FLAGS(LF_NEG, 0u - v, 0, v); break;
            case 4: case 5: {
                uint64_t q; int over;
                F_RD32(v);
                if (F_REG == 4) { q = (uint64_t)r[0] * v; over = (uint32_t)(q >> 32) != 0; }
                else { q = (uint64_t)((int64_t)(int32_t)r[0] * (int32_t)v); over = (int64_t)q != (int32_t)q; }
                r[0] = (uint32_t)q; r[X86_EDX] = (uint32_t)(q >> 32);
                F_FLAGS(LF_LOGIC, (uint32_t)q, 0, 0);
                set_arith(c, X86_CF | X86_OF, over ? (X86_CF | X86_OF) : 0);
                break; }
            case 6: F_RD32(v); if (!v || r[X86_EDX]) goto slow; t = r[0] / v; r[X86_EDX] = r[0] - t * v; r[0] = t; break;
            default: F_RD32(v); if (!v || v == ~0u || r[X86_EDX] != (uint32_t)((int32_t)r[0] >> 31)) goto slow;
                t = (uint32_t)((int32_t)r[0] / (int32_t)v); r[X86_EDX] = r[0] - t * v; r[0] = t; break;
            }
            break;
        case 0xFE: b = *p++; if (F_REG > 1) goto slow;
            if (b >= 0xC0) h = &F_R8(b & 7); else { a = F_EA(); if (!(h = f_wp1(c, a))) goto slow; }
            *h = (uint8_t)incdec(c, *h, 8, F_REG); break;
        case 0xFF:
            b = *p++;
            switch (F_REG) {
            case 0: case 1:
                if (b >= 0xC0) { r[b & 7] = incdec(c, r[b & 7], 32, F_REG); break; }
                a = F_EA(); if (!(h = f_wp4(c, a))) goto slow;
                st32(h, incdec(c, ld32(h), 32, F_REG));
                break;
            case 2: F_RD32(t); v = F_HERE(); a = r[X86_ESP] - 4; if (!(h = f_wp4(c, a))) goto slow; st32(h, v); r[X86_ESP] = a; F_JUMP(t); break;
            case 4: F_RD32(t); F_JUMP(t); break;
            case 6: F_RD32(v); a = r[X86_ESP] - 4; if (!(h = f_wp4(c, a))) goto slow; st32(h, v); r[X86_ESP] = a; break;
            default: goto slow;
            }
            break;
        case 0x0F:
            op = *p++;
            switch (op) {
            case 0x80 ... 0x8F: p += 4; if (f_cond86(c, op & 15)) F_JUMP(F_HERE() + ld32(p - 4)); break;
            case 0x90 ... 0x9F: b = *p++;
                if (b >= 0xC0) { F_R8(b & 7) = (uint8_t)cond(c, op & 15); break; }
                a = F_EA(); if (!(h = f_wp1(c, a))) goto slow; *h = (uint8_t)cond(c, op & 15); break;
            case 0x40 ... 0x4F: b = *p++; F_RD32(v); if (f_cond86(c, op & 15)) r[F_REG] = v; break;
            case 0xAF: b = *p++; F_RD32(v); t = r[F_REG]; goto imul;
            case 0xB6: b = *p++; F_RD8(v); r[F_REG] = v; break;
            case 0xBE: b = *p++; F_RD8(v); r[F_REG] = (uint32_t)(int32_t)(int8_t)v; break;
            case 0xB7: case 0xBF: b = *p++;
                if (b >= 0xC0) v = r[b & 7] & 0xFFFF; else { a = F_EA(); if (!(h = f_rp(c, a, 2))) goto slow; v = ld16(h); }
                r[F_REG] = op == 0xB7 ? v : (uint32_t)(int32_t)(int16_t)v; break;
            default: goto slow;
            }
            break;
        case 0x66:                                      /* 16-bit moves */
            op = *p++;
            if (op == 0x89) { b = *p++; if (b >= 0xC0) goto slow; a = F_EA(); if (!(h = f_wp(c, a, 2))) goto slow; st16(h, (uint16_t)r[F_REG]); }
            else if (op == 0x8B) { b = *p++; if (b >= 0xC0) goto slow; a = F_EA(); if (!(h = f_rp(c, a, 2))) goto slow; r[F_REG] = (r[F_REG] & 0xFFFF0000u) | ld16(h); }
            else goto slow;
            break;
        default: goto slow;
        }
        left--;
        continue;
    slow:
        p = start;
        break;
    }
    c->eip = F_HERE();
    return max - left;
}
