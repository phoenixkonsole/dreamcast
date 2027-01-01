/* Loops that only wait: btst #6,$dff002 / bne for the blitter, move.l $dff004,d0 / and / cmp / bne for a line of the picture. When such a
 * loop reads one of these registers, one round of it is worked out here. If that ends where it began and nothing was changed on the way
 * but registers that get the same values again, every round is like it until the blitter is done or the line is over, so the time goes on
 * at once. Whatever is not known here ends the attempt, and the loop just runs.
 * Loops that read only memory (tst.w flag / beq, until an interrupt sets it) are looked at by the recompiler: poll_shape, poll_spin. */
#include "cd32.h"
typedef struct { uint32_t v, free; } val;                       /* free: bits that change all the time, or that nobody knows */
static unsigned ahead;                 /* so many low bits of the line are free, too: does it wait in all these lines? */
static const uint32_t M[3] = { 0xFF, 0xFFFF, 0xFFFFFFFF };
static struct { val a[8]; uint32_t ain[8]; uint8_t aset, abefore;      /* address registers, when all are known (has 2) */
    val r[8]; uint8_t set, has, before; uint32_t in[8]; uint32_t base; unsigned an; int z, n, c, lt; uint8_t lines, blit, shape, other, hard; } P;     /* z n c, lt (N and V differ: less): 0, 1, or -1: not known */
/* is the value of Dn known? If the loop has not set it, it has the one from before the loop, and must have it at the end, too */
static int known(unsigned d)
{
    if (!(P.set >> d & 1)) { P.r[d].v = P.in[d] = cpu_reg((int)d); P.r[d].free = 0; P.set |= (uint8_t)(1 << d); P.before |= (uint8_t)(1 << d); }
    return 1;
}
static int kept(void) { unsigned d; for (d = 0; d < 8; d++) { if (P.before >> d & 1 && (P.r[d].free || P.r[d].v != P.in[d])) return 0; if (P.abefore >> d & 1 && P.a[d].v != P.ain[d]) return 0; } return 1; }
static uint32_t areg(unsigned r)
{
    if (!(P.aset >> r & 1)) { P.a[r].v = P.ain[r] = cpu_reg(8 + (int)r); P.aset |= (uint8_t)(1 << r); P.abefore |= (uint8_t)(1 << r); }
    return P.a[r].v;
}
static const uint8_t *code(uint32_t a)
{
    if (a & 1) return NULL;
    if (a < RAM_SIZE - 64u) return ram + a;
    if (a - 0xF80000u < ROM_SIZE - 64u) return rom + (a - 0xF80000u);
    if (a - 0xE00000u < ROM_SIZE - 64u) return ext + (a - 0xE00000u);
    return NULL;
}
static uint32_t cut(const uint8_t *p, int z) { return z == 2 ? rd32(p) : z ? rd16(p) : p[0]; }
/* what is at an address, without disturbing anything */
static int peek(uint32_t a, int z, val *o)
{
    const uint8_t *p; uint32_t k;
    a &= 0xFFFFFF; o->free = 0; o->v = 0; P.hard = a >= RAM_SIZE;
    if (P.shape) return 1;
    if (z && (a & 1)) return 0;
    if (a < 0xDFF002 || a >= 0xDFF008) P.other = 1;
    if ((p = code(a & ~1u))) { o->v = cut(p + (a & 1), z); return 1; }
    if (a >= 0xDFF002 && a + (1u << z) <= 0xDFF008) {
        uint8_t b[6], f[6] = { 0, 0, 0, 0, (uint8_t)((1u << ahead) - 1), 255 };
        k = a - 0xDFF002; b[0] = (uint8_t)(custom_look(2) >> 8); b[1] = (uint8_t)custom_look(2);
        { uint32_t v = custom_look(4), h = custom_look(6); b[2] = (uint8_t)(v >> 8); b[3] = (uint8_t)v; b[4] = (uint8_t)(h >> 8); b[5] = 0; }
        if (k < 2) P.blit = 1; if (k + (1u << z) > 2) P.lines = 1;
        o->v = cut(b + k, z); o->free = cut(f + k, z); return 1;
    }
    if (a >= 0xDFF01C && a + (1u << z) <= 0xDFF020) {           /* INTENAR, INTREQR: what sets a bit comes as an event */
        uint32_t v = custom_look(0x1C) << 16 | custom_look(0x1E);
        o->v = v >> ((0xDFF020 - a - (1u << z)) * 8) & M[z]; P.lines = 1; return 1;
    }
    if (a >= 0xDFF00A && a + (1u << z) <= 0xDFF00E) { uint32_t v = joydat_r(0) << 16 | joydat_r(1); o->v = v >> ((0xDFF00E - a - (1u << z)) * 8) & M[z]; return 1; }
    if (a >= 0xDFF016 && a + (1u << z) <= 0xDFF018) { o->v = potgor_r() >> (z ? 0 : a & 1 ? 0 : 8) & M[z]; return 1; }
    if (a == 0xBFE001 && !z) { o->v = cia_r(a); return 1; }     /* the buttons: they change between two pictures */
    return 0;
}
/* an operand; *n: the bytes it has behind the instruction */
static int get(uint32_t pc, const uint8_t *p, unsigned m, int z, val *o, int *n)
{
    unsigned mode = m >> 3 & 7, r = m & 7;
    *n = 0;
    if (mode == 0) { if (!known(r)) return 0; o->v = P.r[r].v & M[z]; o->free = P.r[r].free & M[z]; return 1; }
    if (P.has == 2 && (mode >= 1 && mode <= 5)) P.base = areg(r);   /* between two blocks all registers are known */
    if (mode == 1) { if (P.has != 2 || !z) return 0; o->v = P.base & M[z]; o->free = 0; return 1; }
    if (mode == 3) { if (P.has != 2 || (r == 7 && !z) || !peek(P.base, z, o)) return 0; P.a[r].v += 1u << z; return 1; }
    if (mode == 2) return P.has && (r == P.an || P.has == 2) && peek(P.base, z, o);
    if (mode == 5) { *n = 2; return P.has && (r == P.an || P.has == 2) && peek(P.base + (uint32_t)(int32_t)(int16_t)rd16(p), z, o); }
    if (mode != 7) return 0;
    if (r == 0) { *n = 2; return peek((uint32_t)(int32_t)(int16_t)rd16(p), z, o); }
    if (r == 1) { *n = 4; return peek(rd32(p), z, o); }
    if (r == 2) { *n = 2; return peek(pc + (uint32_t)(int32_t)(int16_t)rd16(p), z, o); }
    if (r == 4) { *n = z == 2 ? 4 : 2; o->v = z == 2 ? rd32(p) : rd16(p) & M[z]; o->free = 0; return 1; }
    return 0;
}
static void flags(val v, int z) { uint32_t s = (M[z] >> 1) + 1; P.z = v.v & ~v.free & M[z] ? 0 : v.free & M[z] ? -1 : 1; P.lt = P.n = v.free & s ? -1 : (v.v & s) != 0; P.c = 0; }
static void put(unsigned d, val v, int z)
{
    if (z < 2 && !(P.set >> d & 1)) P.r[d].free = ~0u;          /* its upper part is whatever it is */
    P.r[d].v = (P.r[d].v & ~M[z]) | (v.v & M[z]); P.r[d].free = (P.r[d].free & ~M[z]) | (v.free & M[z]); P.set |= (uint8_t)(1 << d);
}
static void compare(val a, val b, int z)
{
    const uint32_t s = (M[z] >> 1) + 1;
    uint32_t f = (a.free | b.free) & M[z], lo = a.v & ~a.free & M[z], hi = (a.v | a.free) & M[z], lo2 = b.v & ~b.free & M[z], hi2 = (b.v | b.free) & M[z];
    P.z = ((a.v ^ b.v) & ~f & M[z]) ? 0 : f ? -1 : 1; P.n = -1; P.c = hi < lo2 ? 1 : lo >= hi2 ? 0 : -1;
    lo ^= s; hi ^= s; lo2 ^= s; hi2 ^= s; P.lt = f & s ? -1 : hi < lo2 ? 1 : lo >= hi2 ? 0 : -1;       /* with a sign */
}
/* 1: only waits. 0: not this time. -1: no such loop. a: what the first instruction reads, or 0: cs has all the registers.
 * end: only looks whether all up to there are instructions that a loop may have that waits */
static int poll_loop(uint32_t pc, uint32_t a, uint32_t end)
{
    uint32_t at = pc; const uint8_t *p = code(pc); int i, n; unsigned op;
    if (!p) return -1;
    memset(&P, 0, sizeof P); P.z = P.n = P.c = P.lt = -1; P.shape = end != 0;
    op = rd16(p);
    if (!a) P.has = 2; else {                                                           /* the address register it goes by */
        unsigned m = op >> 12 && op >> 12 < 4 ? op & 63 : (op & 0xFFC0) == 0x0800 || (op & 0xFF00) == 0x0C00 || (op & 0xFF00) == 0x4A00 ? op & 63 : 0;
        int x = (op & 0xFFC0) == 0x0800 ? 2 : (op & 0xFF00) == 0x0C00 ? (op >> 6 & 3) == 2 ? 4 : 2 : 0;
        if (m >> 3 == 2) { P.has = 1; P.an = m & 7; P.base = a; } else if (m >> 3 == 5) { P.has = 1; P.an = m & 7; P.base = a - (uint32_t)(int32_t)(int16_t)rd16(p + 2 + x); } else if (m >> 3 != 7) return -1;
    }
    for (i = 0; i < 24; i++) {
        val v, w; unsigned h, m, d; int z;
        if (end && at >= end) return at == end ? 1 : -1;
        if (i && at == pc) return kept() ? 1 : -1;
        p = code(at); if (!p) return -1;
        op = rd16(p); h = op >> 12; m = op & 63; d = op >> 9 & 7; z = op >> 6 & 3;
        if (h == 6) {                                           /* Bcc */
            int t, c = op >> 8 & 15; uint32_t to = at + 2 + (uint32_t)((op & 255) == 255 ? (int32_t)rd32(p + 2) : op & 255 ? (int32_t)(int8_t)op : (int32_t)(int16_t)rd16(p + 2));
            if (c == 1 && !end) return -1;
            if (end) { at += (op & 255) == 255 ? 6 : op & 255 ? 2 : 4; continue; }
            switch (c >> 1) {
            case 0: if (c) return -1; t = 1; break;             /* BRA; BSR no */
            case 1: t = P.c == 1 || P.z == 1 ? 0 : P.c == 0 && P.z == 0 ? 1 : -1; break;            /* HI, LS */
            case 2: t = P.c < 0 ? -1 : !P.c; break;             /* CC, CS */
            case 3: t = P.z < 0 ? -1 : !P.z; break;             /* NE, EQ */
            case 5: t = P.n < 0 ? -1 : !P.n; break;             /* PL, MI */
            case 6: t = P.lt < 0 ? -1 : !P.lt; break;           /* GE, LT */
            case 7: t = P.lt == 1 || P.z == 1 ? 0 : P.lt == 0 && P.z == 0 ? 1 : -1; break;          /* GT, LE */
            default: return -1;
            }
            if (t < 0) return P.lines || P.blit ? 0 : -1;
            if (c > 1) t ^= c & 1;
            at = t ? to : at + ((op & 255) == 255 ? 6 : op & 255 ? 2 : 4);
        } else if (h >= 1 && h <= 3) {                          /* MOVE to Dn */
            z = h == 1 ? 0 : h == 3 ? 1 : 2;
            unsigned to = op >> 6 & 7;
            if (to > 1 || (to && (!z || P.has != 2)) || !get(at + 2, p + 2, m, z, &v, &n)) return -1;
            if (to) { if (v.free) return -1; P.a[d].v = z == 2 ? v.v : (uint32_t)(int32_t)(int16_t)v.v; P.aset |= (uint8_t)(1 << d); }       /* MOVEA */
            else { put(d, v, z); flags(v, z); }
            at += 2 + (uint32_t)n;
        } else if ((op & 0xFFC0) == 0x0800) {                   /* BTST */
            unsigned b = rd16(p + 2) & (m < 8 ? 31 : 7);
            if (!get(at + 4, p + 4, m, m < 8 ? 2 : 0, &v, &n)) return -1;
            P.z = v.free >> b & 1 ? -1 : !(v.v >> b & 1); at += 4 + (uint32_t)n;
        } else if (h == 0 && z < 3 && ((op >> 8) == 0x0C || ((op >> 8) == 0x02 && m < 8) || ((op >> 8) == 0x00 && m < 8))) {    /* CMPI, ANDI, ORI */
            int k = z == 2 ? 4 : 2; w.v = (z == 2 ? rd32(p + 2) : rd16(p + 2)) & M[z]; w.free = 0;
            if (!get(at + 2 + (uint32_t)k, p + 2 + k, m, z, &v, &n)) return -1;
            if ((op >> 8) == 0x0C) compare(v, w, z);
            else { if (op >> 8) { v.v &= w.v; v.free &= w.v; } else { v.v |= w.v; v.free &= ~w.v; } put(m, v, z); flags(v, z); }
            at += 2 + (uint32_t)(k + n);
        } else if ((h == 0xB || h == 0xC || h == 8) && (op >> 6 & 7) < 3) {     /* CMP, AND, OR to Dn */
            if (!known(d) || !get(at + 2, p + 2, m, z, &w, &n)) return -1;
            v.v = P.r[d].v & M[z]; v.free = P.r[d].free & M[z];
            if (h == 0xB) compare(v, w, z);
            else {
                if (h == 0xC) { uint32_t zero = (~v.v & ~v.free) | (~w.v & ~w.free); v.free = (v.free | w.free) & ~zero; v.v &= w.v; }
                else { uint32_t one = (v.v & ~v.free) | (w.v & ~w.free); v.free = (v.free | w.free) & ~one; v.v |= w.v; }
                put(d, v, z); flags(v, z);
            }
            at += 2 + (uint32_t)n;
        } else if ((h == 0xD || h == 9) && z && z < 3 && (op >> 6 & 7) < 3) {   /* ADD, SUB to Dn: known up to the first bit that is not */
            uint32_t f; int sure = 0; if (!known(d) || !get(at + 2, p + 2, m, z, &w, &n)) return -1;
            v = P.r[d]; f = (v.free | w.free) & M[z]; if (h == 0xD && !((v.v | v.free) & (w.v | w.free) & M[z])) sure = 1;     /* nothing to carry */
            v.v = h == 9 ? v.v - w.v : v.v + w.v; v.free = sure ? f : f ? 0u - (f & (0u - f)) : 0;
            put(d, v, z); flags(v, z); P.c = P.lt = -1; at += 2 + (uint32_t)n;
        } else if (h == 0xE && z < 3 && ((op & 0x38) == 0x08 || (op & 0x38) == 0)) {     /* LSR, LSL, ASR, ASL #n,Dn */
            unsigned s = d ? d : 8, r = op & 7; if (!known(r)) return -1;
            v.v = P.r[r].v & M[z]; v.free = P.r[r].free & M[z];
            if (op & 0x100) { v.v <<= s; v.free <<= s; } else {
                const uint32_t top = (M[z] >> 1) + 1, in = op & 8 ? 0 : M[z] & ~(M[z] >> s);      /* ASR: the sign comes in */
                const uint32_t i1 = v.v & top ? in : 0, i2 = v.free & top ? in : 0;
                v.v = v.v >> s | i1; v.free = v.free >> s | i2;
            }
            v.v &= M[z]; v.free &= M[z]; put(r, v, z); flags(v, z); P.c = P.lt = -1; at += 2;
        } else if (h == 0xE && z < 3 && (op & 0x38) == 0x18) {  /* ROR, ROL #n,Dn */
            unsigned s = d ? d : 8, r = op & 7, w = 8u << z; if (!known(r)) return -1;
            v.v = P.r[r].v & M[z]; v.free = P.r[r].free & M[z]; s &= w - 1; if (op & 0x100) s = (w - s) & (w - 1);
            if (s) { v.v = (v.v >> s | v.v << (w - s)) & M[z]; v.free = (v.free >> s | v.free << (w - s)) & M[z]; }
            put(r, v, z); flags(v, z); P.c = -1; at += 2;
        } else if (h == 5 && z < 3 && (op & 0x38) < 0x10) {     /* ADDQ, SUBQ */
            uint32_t k = d ? d : 8; unsigned r = op & 7;
            if (op & 8) { if (P.has != 2 || !z) return -1; areg(r); P.a[r].v += op & 0x100 ? 0u - k : k; at += 2; continue; }
            if (!known(r)) return -1;
            v = P.r[r]; if (v.free & M[z]) return -1;
            v.v = (op & 0x100 ? v.v - k : v.v + k) & M[z]; v.free = 0; put(r, v, z); flags(v, z); P.c = P.lt = -1; at += 2;
        } else if ((op & 0xFF00) == 0x4200 && z < 3) {          /* CLR of what is 0 already */
            if (!get(at + 2, p + 2, m, z, &v, &n) || v.free) return -1;
            if (m < 8) { v.v = 0; put(m, v, z); } else if (!P.shape && (v.v || P.hard)) return -1;
            v.v = 0; flags(v, z); at += 2 + (uint32_t)n;
        } else if (h == 7 && !(op & 0x100)) { v.v = (uint32_t)(int32_t)(int8_t)op; v.free = 0; put(d, v, 2); flags(v, 2); at += 2; }       /* MOVEQ */
        else if ((op & 0xFFF8) == 0x4840) {                     /* SWAP */
            unsigned r = op & 7; if (!known(r)) return -1;
            v = P.r[r]; v.v = v.v >> 16 | v.v << 16; v.free = v.free >> 16 | v.free << 16; put(r, v, 2); flags(v, 2); at += 2;
        } else if ((op & 0xFF00) == 0x4A00 && z < 3) { if (!get(at + 2, p + 2, m, z, &v, &n)) return -1; flags(v, z); at += 2 + (uint32_t)n; }            /* TST */
        else if (op == 0x4E71 || (end && (op & 0xFFF8) == 0x4E90)) at += 2;      /* a way out of it may be a call */
        else if ((op & 0xF1FF) == 0x41F9) {                     /* LEA $,An: it is in there already */
            uint32_t to = rd32(p + 2);
            if (P.shape) ; else if (P.has == 2 ? (P.a[d].v = to, P.aset |= (uint8_t)(1 << d), 0) : !P.has || P.an != d || ((P.base ^ to) & 0xFFFFFF)) return -1;
            at += 6;
        }
        else return -1;
    }
    return -1;
}
static struct { uint32_t pc; int n; } no[16];                   /* where no such loop is: asked again now and then, code changes */
static struct { uint32_t pc, until; } far_[4]; static unsigned nfar;                     /* it waits there for a line: nothing but an interrupt gets it out before */
uint32_t asleep, asleep_to;
void poll_irq(void) { asleep = 0; far_[0].pc = far_[1].pc = far_[2].pc = far_[3].pc = 1; }
void poll_state(state_fn *f) { asleep = 0; S_(no); S_(far_); S_(nfar); }
/* btst #6,$dff002 / bne: most of all */
int poll_busy(uint32_t pc)
{
    const uint8_t *p = code(pc); unsigned op = p ? rd16(p) : 0, n = op == 0x0839 ? 8 : (op & 0xFFF8) == 0x0828 ? 6 : (op & 0xFFF8) == 0x0810 ? 4 : 0;
    return n && (p[3] & 7) == 6 && p[n] == 0x66 && (p[n + 1] == (uint8_t)(0u - n - 2) || (!p[n + 1] && rd16(p + n + 2) == (uint16_t)(0u - n - 2)));
}
/* the instruction at pc has read one of these registers: how long nothing happens now, in CCK */
uint32_t poll_wait(uint32_t pc, uint32_t a)
{
    unsigned i = pc >> 1 & 15; int r;
    if (a == 0xDFF002 && poll_busy(pc)) return blit_left();
    for (r = 0; r < 4; r++) if (far_[r].pc != 1) {
        if ((int32_t)(far_[r].until - line_at) <= 0) far_[r].pc = 1;
        else { if (far_[r].pc != pc) return 0; asleep = 2; asleep_to = far_[r].until; return LINE_CCK; }          /* or it is in that loop, at another place */
    }
    if (no[i].pc == pc && no[i].n > 0) { no[i].n--; return 0; }
    r = poll_loop(pc, a, 0);
    if (r < 0) { no[i].pc = pc; no[i].n = 200; }
    if (r <= 0) return 0;
    if (!P.blit && !P.other) for (i = 7; i >= 3; i -= 2) {
        int last = vpos | ((1 << i) - 1);
        if (last >= lines || last < vpos + 2) continue;
        ahead = i; r = poll_loop(pc, a, 0); ahead = 0;
        if (r > 0) { far_[nfar & 3].pc = pc; far_[nfar++ & 3].until = asleep_to = line_at + (uint32_t)(last + 1 - vpos) * LINE_CCK; asleep = 2; return LINE_CCK; }
    }
    { uint32_t b = P.blit ? blit_left() : 0; return b && (b < LINE_CCK || !P.lines) ? b : LINE_CCK; }
}
int poll_shape(uint32_t pc, uint32_t end) { return poll_loop(pc, 0, end) > 0; }
/* the same between two blocks: 0: it goes on, -1: and it is none that only waits */
int poll_spin(uint32_t pc)
{
    int r = poll_loop(pc, 0, 0); uint32_t b;
    if (r <= 0) return r;
    b = P.blit ? blit_left() : 0;
    if (!P.blit && !P.lines) asleep = 1;
    return (int)(b && (b < LINE_CCK || !P.lines) ? b : LINE_CCK * 400);
}
