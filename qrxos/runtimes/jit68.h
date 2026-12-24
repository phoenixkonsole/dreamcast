/* Translates 68000/68020 code into SH-4 code (included by qrx68100ec64.c behind fast68.h, whose
 * F68 is the state it works on; sh4emit.h is the assembler).
 *
 * D0-D4, A0, A1, A5 and A7 live in SH-4 registers all the time, the others in F68, one load away;
 * so blocks may simply jump to each other. The flags are worked out only where somebody looks at
 * them: mostly the branch right behind, and that one needs only the SH-4's T bit.
 * An access checks that it is aligned and in the memory; a store also that no translated code is
 * there (code_map, a byte for 256 bytes). Everything else goes a slow way, and what that cannot do
 * (chip registers, odd addresses) ends the block in front of the instruction: execute() does it. */
#include "sh4emit.h"
#include <stddef.h>
#ifdef __linux__
#include <sys/mman.h>
#define J68_SYNC(p, n) __builtin___clear_cache((char *)(p), (char *)(p) + (n))
#define J68_NEW(n) mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0)
#else
#include <malloc.h>
extern void qrx_sync_code(void *p, size_t n);
#define J68_SYNC(p, n) qrx_sync_code(p, n)
#define J68_NEW(n) memalign(32, n)
#endif
#define J68_WARM 2                      /* times code is met before it is translated */
#define J68_MAX 28                      /* instructions of one block */
#define J68_CHUNK 0x8000u
#ifndef J68_LIMIT
#define J68_LIMIT 0x80000u              /* bytes of translated code at most, then all is dropped */
#endif
#define J68_BLOCKS 2048
#define J68_HASH 1024
#define J68_PAGES 1024
#define J68_DEAD 0xFFFFFFFFu
#define J68_REL 20                      /* R6 points to D5: this far into F68 */
typedef struct { uint32_t pc; uint8_t *code; } j68_jumpto;
typedef struct j68_exit { uint8_t *code, *stub; struct j68_exit *next; uint32_t pc; } j68_exit;        /* in the literals */
typedef struct j68_block { uint32_t pc, end; uint8_t *code; j68_exit *in; struct j68_block *hnext; } j68_block;
typedef struct j68_pref { j68_block *b; struct j68_pref *next; } j68_pref;
static struct {
    j68_block *hash[J68_BLOCKS];
    j68_pref *page[J68_PAGES];
    uint8_t warm[4096], churn[J68_PAGES];
    uint8_t *all[J68_LIMIT / J68_CHUNK], *chunk, *map;
    unsigned nall, nuse, used, blocks, killed, flushes, off;
    uint32_t ram;
    se_t e;
} j68;
__attribute__((used)) j68_jumpto j68_table[J68_HASH];
_Static_assert(offsetof(F68, n) == 64 && offsetof(F68, x) == 80 && offsetof(F68, pc) == 84 && offsetof(F68, map) == 108, "the code below counts on it");

/* ---------------------------------------------------------------- code that changes */
static void j68_kill(j68_block *b)
{
    j68_block **p = &j68.hash[(b->pc >> 1 ^ b->pc >> 12) & (J68_BLOCKS - 1)];
    j68_jumpto *t = &j68_table[b->pc >> 1 & (J68_HASH - 1)];
    j68_exit *x;
    for (; *p; p = &(*p)->hnext) if (*p == b) { *p = b->hnext; break; }
    for (x = b->in; x; x = x->next) x->code = x->stub;
    b->in = NULL;
    if (t->pc == b->pc) t->pc ^= 2;
    b->pc = J68_DEAD;
    j68.killed++;
}
/* [a, a + n) within one 256: does a block hold it? kill: and it goes */
static int j68_holds(uint32_t a, uint32_t n, int kill)
{
    j68_pref **p, *r;
    int hit = 0, left = 0;
    for (p = &j68.page[a >> 8 & (J68_PAGES - 1)]; (r = *p); ) {
        if (r->b->pc == J68_DEAD) { *p = r->next; continue; }
        if (r->b->pc < a + n && r->b->end > a) { hit = 1; if (!kill) return 1; j68_kill(r->b); continue; }
        if (r->b->pc >> 8 <= a >> 8 && (r->b->end - 1) >> 8 >= a >> 8) left = 1;
        p = &r->next;
    }
    if (!left) j68.map[a >> 8] = 0;
    if (hit && j68.churn[a >> 8 & (J68_PAGES - 1)] < 255) j68.churn[a >> 8 & (J68_PAGES - 1)]++;
    return hit;
}
/* somebody writes n bytes at a */
static FNOINL void j68_written(uint32_t a, uint32_t n)
{
    if (!j68.map || a >= j68.ram) return;
    if (n > j68.ram - a) n = j68.ram - a;
    while (n) {
        uint32_t k = 256 - (a & 255);
        if (k > n) k = n;
        if (j68.map[a >> 8]) j68_holds(a, k, 1);
        a += k; n -= k;
    }
}
/* the libraries write to the program's memory themselves, or give it away anew */
void qrx_code_written(uint32_t a, uint32_t n) { j68_written(a, n); }
/* a free place holds an address that belongs into another */
static void j68_empty(void) { unsigned i; for (i = 0; i < J68_HASH; i++) j68_table[i].pc = (i ^ 1) << 1; }
static void j68_drop(void)
{
    j68_empty();
    memset(j68.hash, 0, sizeof j68.hash); memset(j68.page, 0, sizeof j68.page);
    memset(j68.map, 0, (j68.ram + 255) >> 8); memset(j68.churn, 0, sizeof j68.churn);
    j68.chunk = NULL; j68.nuse = 0; j68.flushes++;
}
void qrx_code_all_written(void) { if (j68.map && j68.blocks) j68_drop(); }
static void f_dirty(F68 *s, uint32_t a, uint32_t n) { (void)s; if (j68.map) j68_written(a, n); }

/* ---------------------------------------------------------------- the decoder */
enum { JN = 1, JZ = 2, JV = 4, JC = 8, JX = 16, JALL = 31 };
enum { K_NOP, K_MOVE, K_MOVEA, K_ALU, K_ALUM, K_ALUA, K_QA, K_NEG, K_NOT, K_CLR, K_TST, K_EXT, K_SWAP, K_LEA, K_PEA, K_LINK, K_UNLK, K_MOVEM, K_SHIFT, K_MULW, K_MULL,
    K_BIT, K_SCC, K_EXG, K_EXEC, K_JCC, K_DBCC, K_JMP, K_BSR, K_JSR, K_JMPR, K_RTS, K_BAD };
enum { A_ADD, A_SUB, A_CMP, A_AND, A_OR, A_EOR };
enum { E_DN, E_AN, E_IND, E_INC, E_DEC, E_DISP, E_IDX, E_ABS, E_IMM };          /* E_ABS: the address is in v; E_IDX: base reg (16: none) + index + v */
typedef struct { uint8_t k, r, x, xl, xs; uint32_t v; } j68_ea;                 /* r: 0-15, D0-A7 */
typedef struct { uint32_t pc, to; uint16_t op, list; uint8_t len, k, z, alu, cc, fr, fw, n; j68_ea s, d; } j68_op;
static const uint8_t j68_ccf[16] = { 0, 0, JC | JZ, JC | JZ, JC, JC, JZ, JZ, JV, JV, JN, JN, JN | JV, JN | JV, JN | JV | JZ, JN | JV | JZ };
#define G16(i) ((uint32_t)p[i] << 8 | p[(i) + 1])
#define G32(i) (G16(i) << 16 | G16((i) + 2))
/* the operand ea of size z; its words follow at o->len */
static int j68_dea(const uint8_t *p, j68_op *o, unsigned ea, unsigned z, j68_ea *d)
{
    unsigned r = ea & 7, i = o->len;
    uint32_t w;
    d->r = (uint8_t)(r | 8); d->v = 0; d->x = d->xl = d->xs = 0;
    switch (ea >> 3) {
    case 0: d->k = E_DN; d->r = (uint8_t)r; return 1;
    case 1: d->k = E_AN; return z != 0;
    case 2: d->k = E_IND; return 1;
    case 3: d->k = E_INC; d->v = z ? z * 2 : r == 7 ? 2 : 1; return 1;
    case 4: d->k = E_DEC; d->v = z ? z * 2 : r == 7 ? 2 : 1; return 1;
    case 5: d->k = E_DISP; d->v = (uint32_t)(int32_t)(int16_t)G16(i); o->len += 2; return 1;
    case 6: break;
    default:
        switch (r) {
        case 0: d->k = E_ABS; d->v = (uint32_t)(int32_t)(int16_t)G16(i); o->len += 2; return 1;
        case 1: d->k = E_ABS; d->v = G32(i); o->len += 4; return 1;
        case 2: d->k = E_ABS; d->v = o->pc + i + (uint32_t)(int32_t)(int16_t)G16(i); o->len += 2; return 1;
        case 3: d->r = 16; break;
        case 4: d->k = E_IMM; d->v = z == 2 ? G32(i) : z ? (uint32_t)(int32_t)(int16_t)G16(i) : (uint32_t)(int32_t)(int8_t)p[i + 1]; o->len += z == 2 ? 4 : 2; return 1;
        default: return 0;
        }
    }
    w = G16(i); o->len += 2;
    if (w & 0x100) return 0;
    d->k = E_IDX; d->x = (uint8_t)(w >> 12); d->xl = (uint8_t)(w >> 11 & 1); d->xs = (uint8_t)(w >> 9 & 3);
    d->v = (uint32_t)(int32_t)(int8_t)w + (d->r == 16 ? o->pc + i : 0);
    return 1;
}
#define EA_MEM(ea) ((ea) >= 0x10 && (ea) != 0x3C)
#define EA_ALT(ea) ((ea) >= 0x10 && (ea) <= 0x39)
#define EA_CTL(ea) (((ea) >= 0x10 && (ea) < 0x18) || ((ea) >= 0x28 && (ea) <= 0x3B))
#define SRC(ea, z) do { if (!j68_dea(p, o, ea, z, &o->s)) return; } while (0)
#define DST(ea, z) do { if (!j68_dea(p, o, ea, z, &o->d)) return; } while (0)
/* p must have 12 bytes; what is not known here ends the block (K_BAD) */
static void j68_decode1(const uint8_t *p, j68_op *o)
{
    unsigned op = o->op, ea = op & 63, z = op >> 6 & 3, n = op >> 9 & 7;
    unsigned k = K_BAD;
    o->z = (uint8_t)z;
    switch (op >> 12) {
    case 0:
        if ((op & 0x100) || n == 4) {                   /* bits */
            if ((ea >> 3) == 1) return;
            if (ea >= 8 && ea > (z ? 0x39 : 0x3B)) return;
            if (op & 0x100) { o->s.k = E_DN; o->s.r = (uint8_t)n; } else { o->s.k = E_IMM; o->s.v = G16(2); o->len += 2; }
            o->alu = (uint8_t)z; o->z = ea < 8 ? 2 : 0;
            DST(ea, 0);
            o->fw = JZ; k = K_BIT;
            break;
        }
        if (z == 3 || n == 7 || ea > (n == 6 ? 0x3B : 0x39) || (ea >> 3) == 1) return;
        { static const uint8_t alu[8] = { A_OR, A_AND, A_SUB, A_ADD, 0, A_EOR, A_CMP, 0 }; o->alu = alu[n]; }
        SRC(0x3C, z);
        DST(ea, z);
        k = ea < 8 ? K_ALU : K_ALUM;
        if (k == K_ALUM && o->alu == A_CMP) k = K_ALUM;
        o->fw = o->alu == A_ADD || o->alu == A_SUB ? JALL : JALL & ~JX;
        break;
    case 1: case 2: case 3: {
        unsigned d = n | (op >> 3 & 0x38);
        o->z = (uint8_t)(z = op >> 12 == 1 ? 0 : op >> 12 == 2 ? 2 : 1);
        if (d > 0x39) return;
        SRC(ea, z); DST(d, z);
        if ((d >> 3) == 1) k = K_MOVEA; else { k = K_MOVE; o->fw = JALL & ~JX; }
        break; }
    case 4:
        if (op == 0x4E75) { k = K_RTS; o->fr = JALL; break; }
        if (op == 0x4E71) { k = K_NOP; break; }
        if ((op & 0x1C0) == 0x1C0 && ea >= 0x10) { if (!EA_CTL(ea)) return; SRC(ea, 2); o->d.k = E_AN; o->d.r = (uint8_t)(n | 8); k = K_LEA; break; }
        switch (op >> 6 & 63) {
        case 0x3A: case 0x3B: if (!EA_CTL(ea)) return; SRC(ea, 2); o->fr = JALL;
            if (o->s.k == E_ABS) { o->to = o->s.v; k = op & 0x40 ? K_JMP : K_BSR; } else k = op & 0x40 ? K_JMPR : K_JSR;
            break;
        case 0x39:
            o->s.r = (uint8_t)((op & 7) | 8);
            if ((op & 0x38) == 0x10 && (op & 7) != 7) { o->to = (uint32_t)(int32_t)(int16_t)G16(2); o->len += 2; k = K_LINK; }
            else if ((op & 0x38) == 0x18 && (op & 7) != 7) k = K_UNLK;
            break;
        case 0x21:
            if (ea < 8) { o->z = 2; o->d.r = (uint8_t)ea; o->fw = JALL & ~JX; k = K_SWAP; break; }
            if (!EA_CTL(ea)) return;
            SRC(ea, 2); k = K_PEA; break;
        case 0x22: case 0x23: if (ea < 8) { o->z = op & 0x40 ? 2 : 1; o->d.r = (uint8_t)ea; o->alu = 1; o->fw = JALL & ~JX; k = K_EXT; break; }
            /* fall through */
        case 0x32: case 0x33:
            o->list = (uint16_t)G16(2); o->len += 2; o->z = z = op & 0x40 ? 2 : 1;
            if (ea < 0x10 || (op & 0x400 ? (ea >> 3) == 4 || ea > 0x3B : (ea >> 3) == 3 || ea > 0x39)) return;
            SRC(ea, z); k = K_MOVEM; break;
        case 0x27: if (ea < 8) { o->z = 2; o->d.r = (uint8_t)ea; o->alu = 0; o->fw = JALL & ~JX; k = K_EXT; } break;
        case 0x30: case 0x31: {
            uint32_t w = G16(2);
            o->len += 2;
            if ((ea >> 3) == 1) return;
            SRC(ea, 2); o->z = 2; o->d.k = E_DN; o->d.r = (uint8_t)(w >> 12 & 7); o->fw = JALL & ~JX; o->list = (uint16_t)w;
            k = (op & 0x40) || (w & 0x400) ? K_EXEC : K_MULL; if (k == K_EXEC) o->fw = 0; break; }
        case 0x08: case 0x09: case 0x0A: case 0x10: case 0x11: case 0x12: case 0x18: case 0x19: case 0x1A:
            if ((ea >> 3) == 1 || ea > 0x39) return;
            DST(ea, z); k = (op >> 9 & 7) == 1 ? K_CLR : (op >> 9 & 7) == 2 ? K_NEG : K_NOT;
            o->fw = k == K_NEG ? JALL : JALL & ~JX; break;
        case 0x28: case 0x29: case 0x2A: SRC(ea, z); o->fw = JALL & ~JX; k = K_TST; break;
        }
        break;
    case 5:
        if (z == 3) {
            o->cc = (uint8_t)(op >> 8 & 15); o->fr = j68_ccf[o->cc];
            if ((ea >> 3) == 1) { o->d.r = (uint8_t)(ea & 7); o->to = o->pc + 2 + (uint32_t)(int32_t)(int16_t)G16(2); o->len += 2; k = K_DBCC; break; }
            if (ea > 0x39) return;
            DST(ea, 0); o->z = 0; k = K_SCC; break;
        }
        o->s.k = E_IMM; o->s.v = n ? n : 8;
        if ((ea >> 3) == 1) { if (!z) return; o->d.r = (uint8_t)((ea & 7) | 8); if (op & 0x100) o->s.v = 0u - o->s.v; k = K_QA; break; }
        if (ea > 0x39) return;
        DST(ea, z); o->alu = op & 0x100 ? A_SUB : A_ADD; o->fw = JALL; k = ea < 8 ? K_ALU : K_ALUM;
        break;
    case 6: {
        int32_t d = (int8_t)op;
        if (!d) { d = (int16_t)G16(2); o->len += 2; } else if (d == -1) { d = (int32_t)G32(2); o->len += 4; }
        o->cc = (uint8_t)(op >> 8 & 15); o->to = o->pc + 2 + (uint32_t)d;
        k = o->cc == 0 ? K_JMP : o->cc == 1 ? K_BSR : K_JCC;
        o->fr = k == K_JCC ? j68_ccf[o->cc] : 0; if (k != K_JCC) o->fr = JALL;
        break; }
    case 7:
        if (op & 0x100) return;
        o->z = 2; o->s.k = E_IMM; o->s.v = (uint32_t)(int32_t)(int8_t)op; o->d.k = E_DN; o->d.r = (uint8_t)n; o->fw = JALL & ~JX; k = K_MOVE;
        break;
    case 8: case 9: case 11: case 12: case 13: {
        static const uint8_t alu[16] = { [8] = A_OR, [9] = A_SUB, [11] = A_CMP, [12] = A_AND, [13] = A_ADD };
        unsigned line = op >> 12;
        o->alu = alu[line]; o->d.k = E_DN; o->d.r = (uint8_t)n;
        if (z == 3) {
            if (line == 8 || line == 12) {
                if ((ea >> 3) == 1) return;
                SRC(ea, 1); o->z = 1; o->fw = JALL & ~JX; o->cc = op >> 8 & 1; k = line == 8 ? K_EXEC : K_MULW; if (line == 8) o->fw = 0;  /* (it may give up, and execute() leaves some as they are) */
                break;
            }
            o->z = op & 0x100 ? 2 : 1; SRC(ea, o->z); o->d.k = E_AN; o->d.r |= 8; k = K_ALUA; if (line == 11) o->fw = JALL & ~JX;
            break;
        }
        if (!(op & 0x100)) {
            if ((line == 8 || line == 12) && (ea >> 3) == 1) return;
            SRC(ea, z); k = K_ALU; o->fw = o->alu == A_ADD || o->alu == A_SUB ? JALL : JALL & ~JX;
            break;
        }
        if (line == 11 && (ea >> 3) == 1) { o->fw = JALL & ~JX; k = K_EXEC; break; }
        if (ea < 16 && line != 11) {
            if (line == 9 || line == 13) { if (ea >= 8) return; o->fr = JX | JZ; o->fw = JALL; k = K_EXEC; break; }
            if (line == 12 && z) {
                if (z == 1) { o->s.r = (uint8_t)(ea < 8 ? n : n | 8); o->d.r = (uint8_t)ea; } else if (z == 2 && ea >= 8) { o->s.r = (uint8_t)n; o->d.r = (uint8_t)ea; } else return;
                k = K_EXG; break;
            }
            return;
        }
        if (ea > 0x39) return;
        o->s.k = E_DN; o->s.r = (uint8_t)n; if (line == 11) o->alu = A_EOR;
        DST(ea, z); k = ea < 8 ? K_ALU : K_ALUM; o->fw = o->alu == A_ADD || o->alu == A_SUB ? JALL : JALL & ~JX;
        break; }
    case 14:
        if (z == 3) {
            unsigned f = op >> 8 & 7;
            if (!(op & 0x800) || (ea >> 3) == 1 || (ea >> 3) == 3 || (ea >> 3) == 4 || ea > ((f & 1) && f != 7 ? 0x3B : f ? 0x39 : 0x3B)) return;
            o->len += 2; if (!j68_dea(p, o, ea, 0, &o->s)) return;
            o->fw = JALL & ~JX; k = K_EXEC; break;
        }
        if ((op >> 3 & 3) == 2) return;
        o->alu = op >> 3 & 3; o->cc = op >> 8 & 1; o->d.k = E_DN; o->d.r = (uint8_t)(op & 7);
        if (op & 0x20) { o->s.k = E_DN; o->s.r = (uint8_t)n; } else { o->s.k = E_IMM; o->s.v = n ? n : 8; }
        o->fw = JALL & ~JX;                             /* X stays when the count is 0, so the one from before counts */
        if (o->alu != 3 && !(op & 0x20)) o->fw = JALL;
        k = K_SHIFT;
        break;
    }
    o->k = (uint8_t)k;
}
static void j68_decode(const uint8_t *p, uint32_t pc, j68_op *o)
{
    memset(o, 0, sizeof *o);
    o->pc = pc; o->op = (uint16_t)G16(0); o->len = 2; o->k = K_BAD;
    j68_decode1(p, o);
    if (o->k == K_BAD) { o->fr = JALL; o->fw = 0; }
    /* a shift by a register may leave X alone and by 0 sets C to 0: nothing is read. What may give up is done again by execute(), flags and all */
}
#define J68_CODE(s, a) (!((a) & 1) && (a) < (s)->top - 16u)
#ifndef J68_AHEAD
#define J68_AHEAD 8
#endif
/* the flags that code at pc wants from before it */
static uint32_t j68_flags_at(F68 *s, uint32_t pc, int depth)
{
    uint32_t open = JALL, want = 0;
    j68_op o;
    int n;
    for (n = 0; n < J68_AHEAD && open; n++) {
        if (!J68_CODE(s, pc)) return want | open;
        j68_decode(s->m + pc, pc, &o);
        if (o.k == K_JMP || o.k == K_BSR) { if (!depth) return want | open; pc = o.to; depth--; continue; }
        want |= o.fr & open; open &= ~(uint32_t)o.fr; open &= ~(uint32_t)o.fw;
        pc += o.len;
        if (o.k >= K_JCC) {
            if ((o.k == K_JCC || o.k == K_DBCC) && depth && open) return want | (open & (j68_flags_at(s, o.to, depth - 1) | j68_flags_at(s, pc, depth - 1)));
            return want | open;
        }
    }
    return want | open;
}

#ifdef __sh__
/* ---------------------------------------------------------------- the ways in and out */
extern int j68_enter(uint8_t *code, F68 *s) __asm__("j68_enter");
extern uint8_t j68_x_exit[] __asm__("j68_exit"), j68_x_jump[] __asm__("j68_jump"), j68_x_unlinked[] __asm__("j68_unlinked"), j68_x_exec[] __asm__("j68_exec"), j68_x_quit[] __asm__("j68_quit"),
    j68_x_call[] __asm__("j68_call"), j68_x_ld1[] __asm__("j68_ld1"), j68_x_ld2[] __asm__("j68_ld2"), j68_x_ld4[] __asm__("j68_ld4"),
    j68_x_st1[] __asm__("j68_st1"), j68_x_st2[] __asm__("j68_st2"), j68_x_st4[] __asm__("j68_st4");
#define J68_OK(v) ((uint64_t)1 << 32 | (uint32_t)(v))
#define J68_HOST(p) ((uint32_t)(uintptr_t)(p))
__attribute__((used)) uint64_t j68h_ld(uint32_t a, F68 *s, uint32_t v, uint32_t z)
{ (void)v; if (a >= s->top || (z && (a & 1))) return 0; { const uint8_t *p = s->m + a; return J68_OK(z == 2 ? f_rd32(p) : z ? (uint32_t)(int32_t)(int16_t)FSW16(*(const uint16_t *)p) : (uint32_t)(int32_t)(int8_t)*p); } }
__attribute__((used)) uint64_t j68h_st(uint32_t a, F68 *s, uint32_t v, uint32_t z)
{
    uint32_t n = 1u << z, k = 256 - (a & 255);
    uint8_t *p = s->m + a;
    if (a >= s->top || (z && (a & 1))) return 0;
    if (j68.map[a >> 8] && j68_holds(a, n < k ? n : k, 0)) return 0;                                    /* execute() writes it, and the block goes */
    if (n > k && j68.map[(a >> 8) + 1] && j68_holds(a + k, n - k, 0)) return 0;
    if (z == 2) f_wr32(p, v); else if (z) *(uint16_t *)p = FSW16((uint16_t)v); else *p = (uint8_t)v;
    return J68_OK(0);
}
/* one instruction by fast68's functions, which may leave through s->out; 1: go on behind it */
__attribute__((used)) uint32_t j68h_exec(F68 *s, uint32_t next)
{
    uint32_t k = j68.killed;
    int in;
    s->p = s->start = s->m + s->pc; s->un = 0;
    in = f_step(s);
    s->pc = (uint32_t)(s->p - s->m);
    return in && s->pc == next && j68.killed == k;
}
typedef uint32_t (*j68_fn)(F68 *, uint32_t, uint32_t, uint32_t);
static uint32_t j68c_shift(F68 *s, uint32_t v, uint32_t n, uint32_t k) { return f_shift(s, v, k & 3, k >> 2 & 3, (int)(k >> 4), n & 63); }
#define J68_STR2(x) #x
#define J68_STR(x) J68_STR2(x)
#define J68_C(n) J68_STR(__USER_LABEL_PREFIX__) #n
/* D0-D4 R8-R11 R7, A0 R12, A1 R13, A5 R5, A7 R14; R3 the instructions left; R6 the state; the others are free */
#define J68_SPILL " mov r6,r0\n mov.l r7,@-r0\n mov.l r11,@-r0\n mov.l r10,@-r0\n mov.l r9,@-r0\n mov.l r8,@-r0\n mov.l r12,@(12,r6)\n mov.l r13,@(16,r6)\n mov.l r5,@(32,r6)\n mov.l r14,@(40,r6)\n"
#define J68_FILL " mov r6,r0\n add #-20,r0\n mov.l @r0+,r8\n mov.l @r0+,r9\n mov.l @r0+,r10\n mov.l @r0+,r11\n mov.l @r0+,r7\n mov.l @(12,r6),r12\n mov.l @(16,r6),r13\n mov.l @(32,r6),r5\n mov.l @(40,r6),r14\n"
/* a slow access: R4 the address, R1 the instruction's, R2 the value; back with R2 (load), all else kept */
#define J68_SLOW(name, fn, z, after) \
    ".align 2\n" name ":\n sts.l pr,@-r15\n mov.l r1,@-r15\n mov.l r3,@-r15\n mov.l r4,@-r15\n mov.l r5,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov.l r2,@-r15\n" \
    " mov r6,r5\n add #-20,r5\n mov r2,r6\n mov.l 1f,r1\n jsr @r1\n mov #" #z ",r7\n tst r1,r1\n bf 3f\n bra j68_give\n nop\n3:" \
    " mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r4\n mov.l @r15+,r3\n mov.l @r15+,r1\n lds.l @r15+,pr\n" \
    " rts\n " after "\n .align 2\n1: .long " J68_C(fn) "\n"
__asm__(".text\n .align 2\n"
"j68_enter:\n mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l pr,@-r15\n"
" mov r5,r6\n add #20,r6\n mov #68,r0\n mov r4,r1\n mov.l @(r0,r6),r3\n" J68_FILL " jmp @r1\n nop\n"
/* R1: the address to go on at */
" .align 2\nj68_exit:\n mov #64,r0\n mov.l r1,@(r0,r6)\n" J68_SPILL
"j68_out:\n mov #68,r0\n mov.l r3,@(r0,r6)\n lds.l @r15+,pr\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
/* R1: the target, looked up among the blocks met by such jumps */
" .align 2\nj68_jump:\n mov.w 1f,r0\n mov r1,r2\n mov.l 2f,r4\n shll2 r2\n and r0,r2\n add r2,r4\n mov.l @r4+,r0\n cmp/eq r0,r1\n bf j68_exit\n mov.l @r4,r0\n jmp @r0\n nop\n"
"1: .word 0x1FF8\n .align 2\n2: .long " J68_C(j68_table) "\n"
/* R0: an exit that is not linked yet */
" .align 2\nj68_unlinked:\n mov.l @(12,r0),r1\n mov r0,r2\n mov #72,r0\n bra j68_exit\n mov.l r2,@(r0,r6)\n"
/* R1: the address of an instruction for execute() */
" .align 2\nj68_give:\n mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r4\n mov.l @r15+,r3\n mov.l @r15+,r1\n add #4,r15\n"
"j68_quit:\n mov #76,r0\n bra j68_exit\n mov.l r3,@(r0,r6)\n"
/* R1: the address of an instruction for j68h_exec, R4: of the next one */
" .align 2\nj68_exec:\n mov #64,r0\n mov.l r1,@(r0,r6)\n" J68_SPILL
" sts.l pr,@-r15\n mov.l r6,@-r15\n mov.l r3,@-r15\n mov #68,r0\n mov.l r3,@(r0,r6)\n mov.l 1f,r0\n mov r4,r5\n mov r6,r4\n jsr @r0\n add #-20,r4\n"
" mov.l @r15+,r3\n mov.l @r15+,r6\n tst r0,r0\n lds.l @r15+,pr\n bt j68_out\n" J68_FILL " rts\n nop\n .align 2\n1: .long " J68_C(j68h_exec) "\n"
/* R0: the place of a function and its last argument; fn(s, R4, R2, k); its result in R2. It may not look at the registers */
" .align 2\nj68_call:\n sts.l pr,@-r15\n mov.l r3,@-r15\n mov.l r5,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov r4,r5\n mov r6,r4\n add #-20,r4\n mov r2,r6\n mov.l @r0,r1\n jsr @r1\n mov.l @(4,r0),r7\n"
" mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r3\n lds.l @r15+,pr\n rts\n mov r0,r2\n"
J68_SLOW("j68_ld1", j68h_ld, 0, "mov r0,r2")
J68_SLOW("j68_ld2", j68h_ld, 1, "mov r0,r2")
/* a long word on an even address that is no multiple of 4 is common enough for a way of its own */
" .align 2\nj68_ld4:\n mov r4,r0\n tst #1,r0\n bf j68_ld4s\n mov #84,r0\n mov.l @(r0,r6),r2\n cmp/hs r2,r4\n mov #80,r0\n bt j68_ld4s\n mov.l @(r0,r6),r2\n add r4,r2\n mov.w @r2+,r1\n mov.w @r2,r2\n"
" swap.b r1,r1\n swap.b r2,r2\n shll16 r1\n extu.w r2,r2\n rts\n or r1,r2\n"
J68_SLOW("j68_ld4s", j68h_ld, 2, "mov r0,r2")
J68_SLOW("j68_st1", j68h_st, 0, "nop")
J68_SLOW("j68_st2", j68h_st, 1, "nop")
" .align 2\nj68_st4:\n mov r4,r0\n tst #1,r0\n mov.l r1,@-r15\n bf 9f\n mov #84,r0\n mov.l @(r0,r6),r1\n cmp/hs r1,r4\n mov #88,r0\n bt 9f\n mov.l @(r0,r6),r0\n mov r4,r1\n shlr8 r1\n mov.b @(r0,r1),r1\n tst r1,r1\n mov r4,r1\n bf 9f\n"
" add #2,r1\n shlr8 r1\n mov.b @(r0,r1),r1\n tst r1,r1\n mov #80,r0\n bf 9f\n mov.l @(r0,r6),r0\n swap.b r2,r1\n add r4,r0\n add #2,r0\n mov.w r1,@r0\n swap.w r1,r1\n swap.b r1,r1\n mov.w r1,@-r0\n rts\n mov.l @r15+,r1\n"
"9: mov.l @r15+,r1\n"
J68_SLOW("j68_st4s", j68h_st, 2, "nop")
);
#include "jit68gen.h"
#endif
