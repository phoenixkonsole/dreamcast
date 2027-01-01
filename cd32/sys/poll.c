/* Loops that only wait: btst #6,$dff002 / bne for the blitter, move.l $dff004,d0 / and / cmp / bne for a line of the picture. When such a
 * loop reads one of these registers, one round of it is worked out here. If that ends where it began and nothing was changed on the way
 * but registers that get the same values again, every round is like it until the blitter is done or the line is over, so the time goes on
 * at once. Whatever is not known here ends the attempt, and the loop just runs. */
#include "cd32.h"
typedef struct { uint32_t v, free; } val;                       /* free: bits that change all the time, or that nobody knows */
static const uint32_t M[3] = { 0xFF, 0xFFFF, 0xFFFFFFFF };
static struct { val r[8]; uint8_t set, has, before; uint32_t in[8]; uint32_t base; unsigned an; int z, n, c; uint8_t lines, blit; } P;    /* z n c: 0, 1, or -1: not known */
/* is the value of Dn known? If the loop has not set it, it has the one from before the loop, and must have it at the end, too */
static int known(unsigned d)
{
    if (!(P.set >> d & 1)) { P.r[d].v = P.in[d] = cpu_reg((int)d); P.r[d].free = 0; P.set |= (uint8_t)(1 << d); P.before |= (uint8_t)(1 << d); }
    return 1;
}
static int kept(void) { unsigned d; for (d = 0; d < 8; d++) if (P.before >> d & 1 && (P.r[d].free || P.r[d].v != P.in[d])) return 0; return 1; }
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
    a &= 0xFFFFFF; o->free = 0;
    if (z && (a & 1)) return 0;
    if ((p = code(a & ~1u))) { o->v = cut(p + (a & 1), z); return 1; }
    if (a >= 0xDFF002 && a + (1u << z) <= 0xDFF008) {
        uint8_t b[6]; static const uint8_t f[6] = { 0, 0, 0, 0, 0, 255 };
        k = a - 0xDFF002; b[0] = (uint8_t)(custom_look(2) >> 8); b[1] = (uint8_t)custom_look(2);
        { uint32_t v = custom_look(4), h = custom_look(6); b[2] = (uint8_t)(v >> 8); b[3] = (uint8_t)v; b[4] = (uint8_t)(h >> 8); b[5] = 0; }
        if (k < 2) P.blit = 1; if (k + (1u << z) > 2) P.lines = 1;
        o->v = cut(b + k, z); o->free = cut(f + k, z); return 1;
    }
    if (a >= 0xDFF01C && a + (1u << z) <= 0xDFF020) {           /* INTENAR, INTREQR: what sets a bit comes as an event */
        uint32_t v = custom_look(0x1C) << 16 | custom_look(0x1E);
        o->v = v >> ((0xDFF020 - a - (1u << z)) * 8) & M[z]; P.lines = 1; return 1;
    }
    if (a == 0xBFE001 && !z) { o->v = cia_r(a); return 1; }     /* the buttons: they change between two pictures */
    return 0;
}
/* an operand; *n: the bytes it has behind the instruction */
static int get(uint32_t pc, const uint8_t *p, unsigned m, int z, val *o, int *n)
{
    unsigned mode = m >> 3 & 7, r = m & 7;
    *n = 0;
    if (mode == 0) { if (!known(r)) return 0; o->v = P.r[r].v & M[z]; o->free = P.r[r].free & M[z]; return 1; }
    if (mode == 2) return P.has && r == P.an && peek(P.base, z, o);
    if (mode == 5) { *n = 2; return P.has && r == P.an && peek(P.base + (uint32_t)(int32_t)(int16_t)rd16(p), z, o); }
    if (mode != 7) return 0;
    if (r == 0) { *n = 2; return peek((uint32_t)(int32_t)(int16_t)rd16(p), z, o); }
    if (r == 1) { *n = 4; return peek(rd32(p), z, o); }
    if (r == 2) { *n = 2; return peek(pc + (uint32_t)(int32_t)(int16_t)rd16(p), z, o); }
    if (r == 4) { *n = z == 2 ? 4 : 2; o->v = z == 2 ? rd32(p) : rd16(p) & M[z]; o->free = 0; return 1; }
    return 0;
}
static void flags(val v, int z) { uint32_t s = (M[z] >> 1) + 1; P.z = v.v & ~v.free & M[z] ? 0 : v.free & M[z] ? -1 : 1; P.n = v.free & s ? -1 : (v.v & s) != 0; P.c = 0; }
static void put(unsigned d, val v, int z)
{
    if (z < 2 && !(P.set >> d & 1)) P.r[d].free = ~0u;          /* its upper part is whatever it is */
    P.r[d].v = (P.r[d].v & ~M[z]) | (v.v & M[z]); P.r[d].free = (P.r[d].free & ~M[z]) | (v.free & M[z]); P.set |= (uint8_t)(1 << d);
}
static void compare(val a, val b, int z)
{
    uint32_t f = (a.free | b.free) & M[z], lo = a.v & ~a.free & M[z], hi = (a.v | a.free) & M[z], lo2 = b.v & ~b.free & M[z], hi2 = (b.v | b.free) & M[z];
    P.z = ((a.v ^ b.v) & ~f & M[z]) ? 0 : f ? -1 : 1; P.n = -1; P.c = hi < lo2 ? 1 : lo >= hi2 ? 0 : -1;
}
/* 1: only waits. 0: not this time. -1: no such loop */
int poll_loop(uint32_t pc, uint32_t a)
{
    uint32_t at = pc; const uint8_t *p = code(pc); int i, n; unsigned op;
    if (!p) return -1;
    memset(&P, 0, sizeof P); P.z = P.n = P.c = -1;
    op = rd16(p);
    {                                                           /* the address register it goes by */
        unsigned m = op >> 12 && op >> 12 < 4 ? op & 63 : (op & 0xFFC0) == 0x0800 || (op & 0xFF00) == 0x0C00 || (op & 0xFF00) == 0x4A00 ? op & 63 : 0;
        int x = (op & 0xFFC0) == 0x0800 ? 2 : (op & 0xFF00) == 0x0C00 ? (op >> 6 & 3) == 2 ? 4 : 2 : 0;
        if (m >> 3 == 2) { P.has = 1; P.an = m & 7; P.base = a; } else if (m >> 3 == 5) { P.has = 1; P.an = m & 7; P.base = a - (uint32_t)(int32_t)(int16_t)rd16(p + 2 + x); } else if (m >> 3 != 7) return -1;
    }
    for (i = 0; i < 24; i++) {
        val v, w; unsigned h, m, d; int z;
        if (i && at == pc) return kept() ? 1 : -1;
        p = code(at); if (!p) return -1;
        op = rd16(p); h = op >> 12; m = op & 63; d = op >> 9 & 7; z = op >> 6 & 3;
        if (h == 6) {                                           /* Bcc */
            int t, c = op >> 8 & 15; uint32_t to = at + 2 + (uint32_t)((op & 255) == 255 ? (int32_t)rd32(p + 2) : op & 255 ? (int32_t)(int8_t)op : (int32_t)(int16_t)rd16(p + 2));
            switch (c >> 1) {
            case 0: if (c) return -1; t = 1; break;             /* BRA; BSR no */
            case 1: t = P.c == 1 || P.z == 1 ? 0 : P.c == 0 && P.z == 0 ? 1 : -1; break;            /* HI, LS */
            case 2: t = P.c < 0 ? -1 : !P.c; break;             /* CC, CS */
            case 3: t = P.z < 0 ? -1 : !P.z; break;             /* NE, EQ */
            case 5: t = P.n < 0 ? -1 : !P.n; break;             /* PL, MI */
            default: return -1;
            }
            if (t < 0) return P.lines || P.blit ? 0 : -1;
            if (c > 1) t ^= c & 1;
            at = t ? to : at + ((op & 255) == 255 ? 6 : op & 255 ? 2 : 4);
        } else if (h >= 1 && h <= 3) {                          /* MOVE to Dn */
            z = h == 1 ? 0 : h == 3 ? 1 : 2;
            if (op >> 6 & 7 || !get(at + 2, p + 2, m, z, &v, &n)) return -1;
            put(d, v, z); flags(v, z); at += 2 + (uint32_t)n;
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
        } else if (h == 0xE && z < 3 && (op & 0x38) == 0x08) {  /* LSR, LSL #n,Dn */
            unsigned s = d ? d : 8, r = op & 7; if (!known(r)) return -1;
            v.v = P.r[r].v & M[z]; v.free = P.r[r].free & M[z];
            if (op & 0x100) { v.v <<= s; v.free <<= s; } else { v.v >>= s; v.free >>= s; }
            v.v &= M[z]; v.free &= M[z]; put(r, v, z); flags(v, z); P.c = -1; at += 2;
        } else if (h == 7 && !(op & 0x100)) { v.v = (uint32_t)(int32_t)(int8_t)op; v.free = 0; put(d, v, 2); flags(v, 2); at += 2; }       /* MOVEQ */
        else if ((op & 0xFFF8) == 0x4840) {                     /* SWAP */
            unsigned r = op & 7; if (!known(r)) return -1;
            v = P.r[r]; v.v = v.v >> 16 | v.v << 16; v.free = v.free >> 16 | v.free << 16; put(r, v, 2); flags(v, 2); at += 2;
        } else if ((op & 0xFF00) == 0x4A00 && z < 3) { if (!get(at + 2, p + 2, m, z, &v, &n)) return -1; flags(v, z); at += 2 + (uint32_t)n; }            /* TST */
        else if (op == 0x4E71) at += 2;
        else return -1;
    }
    return -1;
}
static struct { uint32_t pc; int n; } no[16];                   /* where no such loop is: asked again now and then, code changes */
void poll_state(state_fn *f) { S_(no); }
/* the instruction at pc has read one of these registers: how long nothing happens now, in CCK */
uint32_t poll_wait(uint32_t pc, uint32_t a)
{
    unsigned i = pc >> 1 & 15; int r;
    if (no[i].pc == pc && no[i].n > 0) { no[i].n--; return 0; }
    r = poll_loop(pc, a);
    if (r < 0) { no[i].pc = pc; no[i].n = 200; }
    if (r <= 0) return 0;
    { uint32_t b = P.blit ? blit_left() : 0; return b && (b < LINE_CCK || !P.lines) ? b : LINE_CCK; }
}
