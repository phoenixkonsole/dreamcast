/* Translates the code of the 68EC020 into SH-4 code; what is rare is done by Musashi (../../engine/musashi).
 * From qrxos/runtimes/jit68.h, changed for a machine with registers, a ROM and a clock:
 *
 * D0-D4, A0, A1, A5 and A7 live in SH-4 registers all the time, the others in the state, one load away;
 * so blocks may simply jump to each other. The flags are worked out only where somebody looks at
 * them: mostly the branch right behind, and that one needs only the SH-4's T bit.
 * R3 has the CPU cycles left. A block looks at them once, at its start, and takes all of its own off.
 * An access checks that it is aligned and in the memory; a store also that no translated code is
 * there (code_map, a byte for 256 bytes). Everything else goes a slow way: chip registers and ROM are
 * done there, and a write into translated code ends the block in front of the instruction. */
#include "../../qrxos/runtimes/sh4emit.h"
#include <stdlib.h>
#include <stddef.h>
#ifdef __linux__
#include <sys/mman.h>
#define J68_SYNC(p, n) __builtin___clear_cache((char *)(p), (char *)(p) + (n))
#define J68_NEW(n) mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0)
#else
#include <malloc.h>
void jit_sync(void *p, uint32_t n);
#define J68_SYNC(p, n) jit_sync(p, n)
#define J68_NEW(n) memalign(32, n)
#endif
#define J68_SLOWER SLOW                 /* cycles an access to the memory takes more than the tables say */
#ifndef J68_WARM
#define J68_WARM 10                     /* times code is met before it is translated: that takes as long as Musashi needs for some twenty rounds */
#endif
#define J68_HOT 60                      /* and if so many blocks were made in this picture already */
#define J68_EACH 40
#ifndef J68_LATE
#define J68_LATE 6                      /* or only so many when the time is short: each takes as long as Musashi for twenty rounds of it */
#endif
#ifndef J68_OFTEN
#define J68_OFTEN 60                    /* and where the program changes its code again and again: so many since it did */
#endif
#define J68_MAX 28                      /* instructions of one block */
#ifndef J68_CHUNK
#define J68_CHUNK 0x8000u
#endif
#ifndef J68_LIMIT
#define J68_LIMIT 0x100000u              /* bytes of translated code, then the oldest goes */
#endif
#ifndef J68_MOST
#define J68_MOST 0x380000u               /* and for a program that needs more than that again and again */
#endif
#define J68_SOON 300                    /* pictures: what is younger should not go yet */
#define J68_BLOCKS 8192
#define J68_HASH 4096
#define J68_PAGES 4096
#define J68_DEAD 0xFFFFFFFFu
#define J68_REL 20                      /* R6 points to D5: this far into F68 */
typedef cpu_state F68;
#ifdef J68_DEBUG
#include <stdio.h>
static int j68_debug;
#define J68_LOG(...) do { if (j68_debug) printf(__VA_ARGS__); } while (0)
#else
#define J68_LOG(...) (void)0
#endif
typedef struct { uint32_t pc; uint8_t *code; } j68_jumpto;
typedef struct j68_exit { uint8_t *code, *stub; struct j68_exit *next; uint32_t pc, end; } j68_exit;   /* in the literals; end: behind the jump */
typedef struct j68_block { uint32_t pc, end; uint8_t *code; j68_exit *in; struct j68_block *hnext; int spin; uint32_t size, page; uint16_t pages, exits; j68_exit *exit[2]; } j68_block;      /* spin: a loop back to it may be one that only waits, looked at so many times more */
typedef struct j68_pref { j68_block *b; struct j68_pref *next; } j68_pref;
static struct {
    j68_block *hash[J68_BLOCKS];
    j68_pref *page[J68_PAGES]; uint32_t mask[J68_PAGES][4];     /* a bit for 2 bytes of the 256: code */
    uint8_t warm[8192], churn[J68_PAGES];
    uint8_t *all[J68_MOST / J68_CHUNK], *chunk, *map;
    uint32_t since[J68_MOST / J68_CHUNK]; unsigned fill[J68_MOST / J68_CHUNK], at, limit, gone;       /* when each was begun, how full it is; the one in use, how many are allowed, how often one was emptied */
    unsigned made, one, need; uint32_t pressed; uint32_t when;              /* one: what is there can never be translated, but behind it goes on */
    struct { uint32_t pc; uint16_t op; } ones[256];             /* such places, and what is there: a program may write something else */
    unsigned nall, nuse, used, blocks, killed, flushes, off;
    uint32_t ram, runs;
    se_t e;
} j68;
__attribute__((used)) j68_jumpto j68_table[J68_HASH];
_Static_assert(offsetof(F68, n) == 64 && offsetof(F68, x) == 80 && offsetof(F68, pc) == 84 && offsetof(F68, left) == 88 && offsetof(F68, map) == 108, "the code below counts on it");

uint32_t jit_info(int i) { return i == 2 ? j68.flushes : i ? j68.nuse * J68_CHUNK : j68.blocks; }
/* ---------------------------------------------------------------- code that changes */
static int j68_churns(uint32_t pc) { return pc < 0x800000 && j68.churn[pc >> 8 & (J68_PAGES - 1)] >= 60; }
static void j68_kill(j68_block *b)
{
    j68_block **p = &j68.hash[(b->pc >> 1 ^ b->pc >> 12) & (J68_BLOCKS - 1)];
    j68_jumpto *t = &j68_table[b->pc >> 1 & (J68_HASH - 1)];
    j68_exit *x;
    for (; *p; p = &(*p)->hnext) if (*p == b) { *p = b->hnext; break; }
    for (x = b->in; x; x = x->next) x->code = x->stub;
    b->in = NULL;
    if (t->pc == b->pc) t->pc ^= 2;
    if (j68_churns(b->pc)) j68.warm[(b->pc >> 1 ^ b->pc >> 13) & 8191] = 0;
    b->pc = J68_DEAD;
    j68.killed++;
}
/* the bits of the bytes from..to within the 256 that are in word k */
static inline uint32_t j68_part(uint32_t from, uint32_t to, uint32_t k)
{ return (from >> 6 == k ? ~0u << (from >> 1 & 31) : ~0u) & (to >> 6 == k ? ~0u >> (31 - (to >> 1 & 31)) : ~0u); }
static void j68_bits(const j68_block *b, uint32_t page, uint32_t *m)
{
    uint32_t from = b->pc >> 8 == page ? b->pc & 255 : 0, to = (b->end - 1) >> 8 == page ? (b->end - 1) & 255 : 255, k;
    for (k = from >> 6; k <= to >> 6; k++) m[k] |= j68_part(from, to, k);
}
/* [a, a + n) within one 256: does a block hold it? kill: and it goes */
static int j68_holds(uint32_t a, uint32_t n, int kill)
{
    j68_pref **p, *r;
    int hit = 0, left = 0; uint32_t *mask = j68.mask[a >> 8 & (J68_PAGES - 1)], m[4] = { 0 }, k = a >> 6 & 3, t = (a & 255) + n - 1;
    for (; !(mask[k] & j68_part(a & 255, t, k)); k++) if (k == t >> 6) return 0;
    for (p = &j68.page[a >> 8 & (J68_PAGES - 1)]; (r = *p); ) {
        if (r->b->pc == J68_DEAD) { *p = r->next; continue; }
        if (r->b->pc < a + n && r->b->end > a) { hit = 1; if (!kill) return 1; j68_kill(r->b); continue; }
        if (r->b->pc >> 8 <= a >> 8 && (r->b->end - 1) >> 8 >= a >> 8) left = 1;
        j68_bits(r->b, (r->b->pc >> 8) + (uint32_t)(r - (j68_pref *)(r->b + 1)), m);
        p = &r->next;
    }
    if (!left) j68.map[a >> 8] = 0;
    memcpy(mask, m, sizeof m);
    if (hit && j68.churn[a >> 8 & (J68_PAGES - 1)] < 255) j68.churn[a >> 8 & (J68_PAGES - 1)]++;
    return hit;
}
/* somebody writes n bytes at a */
static __attribute__((noinline)) void j68_written(uint32_t a, uint32_t n)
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
/* a free place holds an address that belongs into another */
static void j68_empty(void) { unsigned i; for (i = 0; i < J68_HASH; i++) j68_table[i].pc = (i ^ 1) << 1; }
static void j68_drop(void)
{
    j68_empty();
    memset(j68.hash, 0, sizeof j68.hash); memset(j68.page, 0, sizeof j68.page); memset(j68.mask, 0, sizeof j68.mask);
    memset(j68.map, 0, (j68.ram + 255) >> 8); memset(j68.churn, 0, sizeof j68.churn);
    j68.chunk = NULL; j68.nuse = j68.at = 0; j68.need = J68_WARM; j68.flushes++;
}
/* ---------------------------------------------------------------- the decoder */
enum { JN = 1, JZ = 2, JV = 4, JC = 8, JX = 16, JALL = 31 };
enum { K_NOP, K_MOVE, K_MOVEA, K_ALU, K_ALUM, K_ALUA, K_QA, K_NEG, K_NOT, K_CLR, K_TST, K_EXT, K_SWAP, K_LEA, K_PEA, K_LINK, K_UNLK, K_MOVEM, K_SHIFT, K_ADDX, K_MULW, K_MULL,
    K_BIT, K_SCC, K_EXG, K_EXEC, K_JCC, K_DBCC, K_JMP, K_BSR, K_JSR, K_JMPR, K_RTS, K_SYS, K_BAD };       /* K_SYS: Musashi does it, and the program goes on wherever that leads */
enum { A_ADD, A_SUB, A_CMP, A_AND, A_OR, A_EOR };
enum { E_DN, E_AN, E_IND, E_INC, E_DEC, E_DISP, E_IDX, E_ABS, E_IMM };          /* E_ABS: the address is in v; E_IDX: base reg (16: none) + index + v */
typedef struct { uint8_t k, r, x, xl, xs; uint32_t v; } j68_ea;                 /* r: 0-15, D0-A7 */
typedef struct { uint32_t pc, to; uint16_t op, list; uint8_t len, k, z, alu, cc, fr, fw, n, cy, full; j68_ea s, d; } j68_op;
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
    if (w & 0x100) {                                            /* the long ones of the 68020: Musashi does them, only the length counts */
        static const uint8_t bd[4] = { 0, 0, 2, 4 };
        if (w >> 3 & 1 || !(w >> 4 & 3)) return 0;
        o->len += bd[w >> 4 & 3]; if (w & 3) o->len += bd[w & 3];
        o->full = 1; d->k = E_IDX; d->r = 16; return 1;
    }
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
            if ((ea >> 3) == 1) { if (!(op & 0x100)) return; o->len += 2; o->fr = 0; k = K_EXEC; break; }      /* MOVEP */
            if (ea >= 8 && ea > (z ? 0x39 : 0x3B)) return;
            if (op & 0x100) { o->s.k = E_DN; o->s.r = (uint8_t)n; } else { o->s.k = E_IMM; o->s.v = G16(2); o->len += 2; }
            o->alu = (uint8_t)z; o->z = ea < 8 ? 2 : 0;
            DST(ea, 0);
            o->fw = JZ; k = K_BIT;
            break;
        }
        if (ea == 0x3C && !z && (n == 0 || n == 1 || n == 5)) { o->len += 2; o->fr = JALL; k = K_EXEC; break; }        /* to CCR */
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
            k = (op & 0x40) || (w & 0x400) ? K_EXEC : K_MULL; if (k == K_EXEC) o->fw = 0; if (op & 0x40) o->fr = JALL; break; }
        case 0x08: case 0x09: case 0x0A: case 0x10: case 0x11: case 0x12: case 0x18: case 0x19: case 0x1A:
            if ((ea >> 3) == 1 || ea > 0x39) return;
            DST(ea, z); k = (op >> 9 & 7) == 1 ? K_CLR : (op >> 9 & 7) == 2 ? K_NEG : K_NOT;
            o->fw = k == K_NEG ? JALL : JALL & ~JX; break;
        case 0x00: case 0x01: case 0x02: if ((ea >> 3) == 1 || ea > 0x39) return; DST(ea, z); o->fr = JALL; k = K_EXEC; break;         /* NEGX */
        case 0x2B: if ((ea >> 3) == 1 || ea > 0x39) return; DST(ea, 0); o->fr = JALL; k = K_EXEC; break;                              /* TAS */
        case 0x0B: case 0x13: if ((op >> 6 & 63) == 0x0B ? ea > 0x39 : ea > 0x3C) return; if ((ea >> 3) == 1) return; SRC(ea, 1); o->fr = JALL; k = K_EXEC; break;    /* CCR */
        case 0x20: if ((ea >> 3) == 1 || ea > 0x39) return; DST(ea, 0); o->fr = JALL; k = K_EXEC; break;                              /* NBCD */
        case 0x28: case 0x29: case 0x2A: if (ea > 0x3C) return; SRC(ea, z); o->fw = JALL & ~JX; k = K_TST; break;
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
                SRC(ea, 1); o->z = 1; o->fw = JALL & ~JX; o->cc = op >> 8 & 1; k = line == 8 ? K_EXEC : K_MULW; if (line == 8) { o->fw = 0; o->fr = JALL; }    /* (it may give up, and leaves some as they are; or trap, and they go onto the stack) */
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
            if (line == 9 || line == 13) { if (ea >= 8) return; o->fr = JX | JZ; o->fw = JALL; o->z = z; o->s.k = o->d.k = E_DN; o->s.r = (uint8_t)ea; o->d.r = (uint8_t)n; o->alu = line == 9; k = K_ADDX; break; }
            if (line == 12 && z) {
                if (z == 1) { o->s.r = (uint8_t)(ea < 8 ? n : n | 8); o->d.r = (uint8_t)ea; } else if (z == 2 && ea >= 8) { o->s.r = (uint8_t)n; o->d.r = (uint8_t)ea; } else return;
                k = K_EXG; break;
            }
            if (!z) { o->fr = JALL; k = K_EXEC; break; }        /* ABCD, SBCD */
            return;
        }
        if (ea > 0x39) return;
        o->s.k = E_DN; o->s.r = (uint8_t)n; if (line == 11) o->alu = A_EOR;
        DST(ea, z); k = ea < 8 ? K_ALU : K_ALUM; o->fw = o->alu == A_ADD || o->alu == A_SUB ? JALL : JALL & ~JX;
        break; }
    case 14:
        if (z == 3) {
            unsigned f = op >> 8 & 7;
            if (!(op & 0x800)) { if (ea < 0x10 || ea > 0x39) return; DST(ea, 1); o->fr = JALL; k = K_EXEC; break; }        /* a shift in memory */
            if ((ea >> 3) == 1 || (ea >> 3) == 3 || (ea >> 3) == 4 || ea > ((f & 1) && f != 7 ? 0x3B : f ? 0x39 : 0x3B)) return;
            o->len += 2; if (!j68_dea(p, o, ea, 0, &o->s)) return;
            o->fw = JALL & ~JX; k = K_EXEC; break;
        }
        if ((op >> 3 & 3) == 2) o->fr = JX;             /* ROXL, ROXR */
        o->alu = op >> 3 & 3; o->cc = op >> 8 & 1; o->d.k = E_DN; o->d.r = (uint8_t)(op & 7);
        if (op & 0x20) { o->s.k = E_DN; o->s.r = (uint8_t)n; } else { o->s.k = E_IMM; o->s.v = n ? n : 8; }
        o->fw = JALL & ~JX;                             /* X stays when the count is 0, so the one from before counts */
        if (o->alu != 3 && !(op & 0x20)) o->fw = JALL;
        k = K_SHIFT;
        break;
    }
    o->k = (uint8_t)k;
}
/* what belongs to the system: TRAP, RTE, the whole SR, USP, MOVEC, RTR, RTD. Its words do not matter, for the block ends here */
static int j68_system(unsigned op)
{
    if ((op & 0xFFF0) == 0x4E40 || (op & 0xFFF0) == 0x4E60 || op == 0x4E73 || op == 0x4E77 || op == 0x4E74 || (op & 0xFFFE) == 0x4E7A) return 1;
    if (op == 0x007C || op == 0x027C || op == 0x0A7C) return 1;
    return ((op & 0xFFC0) == 0x40C0 || (op & 0xFFC0) == 0x46C0) && (op >> 3 & 7) != 1 && (op & 63) <= (op & 0x0600 ? 0x3C : 0x39);
}
static void j68_decode(const uint8_t *p, uint32_t pc, j68_op *o)
{
    memset(o, 0, sizeof *o);
    o->pc = pc; o->op = (uint16_t)G16(0); o->len = 2; o->k = K_BAD;
    j68_decode1(p, o);
    if (o->full && o->k != K_BAD) { o->k = o->k < K_JCC ? K_EXEC : K_BAD; o->fr = JALL; o->fw = 0; }
    if (o->k == K_BAD) { o->fr = JALL; o->fw = 0; if (j68_system(o->op)) o->k = K_SYS; }
    else if (o->k != K_EXEC) {
        unsigned n = (o->s.k >= E_IND && o->s.k <= E_ABS) + (o->d.k >= E_IND && o->d.k <= E_ABS) * (o->k == K_ALUM || o->k == K_BIT ? 2u : 1u);
        if (o->k == K_LEA || o->k == K_PEA || o->k == K_JMP || o->k == K_JMPR || o->k == K_JSR || o->k == K_BSR) n = 0;
        if (o->k == K_MOVEM) n = (unsigned)__builtin_popcount(o->list) * (2 + (J68_SLOWER ? 4 / J68_SLOWER : 0));       /* Musashi's 4 */
        if (o->k == K_PEA || o->k == K_RTS || o->k == K_BSR || o->k == K_JSR || o->k == K_LINK || o->k == K_UNLK) n++;
        o->cy = (uint8_t)(m68k_cycles[o->op] + n * J68_SLOWER);
    }
    /* a shift by a register may leave X alone and by 0 sets C to 0: nothing is read. What may give up is done again by execute(), flags and all */
}
/* where the code at an address is; NULL: Musashi has to do it */
static const uint8_t *j68_at(F68 *s, uint32_t a)
{
    if (a & 1) return NULL;
    if (a < s->top - 16u) return s->m + a;
    if (a - 0xF80000u < ROM_SIZE - 16u) return rom + (a - 0xF80000u);
    if (a - 0xE00000u < ROM_SIZE - 16u) return ext + (a - 0xE00000u);
    return NULL;
}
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
        const uint8_t *p = j68_at(s, pc);
        if (!p) return want | open;
        j68_decode(p, pc, &o);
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
extern uint8_t j68_x_exit[] __asm__("j68_exit"), j68_x_jump[] __asm__("j68_jump"), j68_x_unlinked[] __asm__("j68_unlinked"), j68_x_exec[] __asm__("j68_exec"), j68_x_quit[] __asm__("j68_quit"), j68_x_sys[] __asm__("j68_sys"),
    j68_x_call[] __asm__("j68_call"), j68_x_ld1[] __asm__("j68_ld1"), j68_x_ld2[] __asm__("j68_ld2"), j68_x_ld4[] __asm__("j68_ld4"),
    j68_x_st1[] __asm__("j68_st1"), j68_x_st2[] __asm__("j68_st2"), j68_x_st4[] __asm__("j68_st4");
#define J68_OK(v) ((uint64_t)1 << 32 | (uint32_t)(v))
#define J68_HOST(p) ((uint32_t)(uintptr_t)(p))
__attribute__((used)) uint64_t j68h_ld(uint32_t a, F68 *s, uint32_t v, uint32_t z)
{
    J68_LOG("load %x z %d left %d\n", a, z, s->left);
    (void)v; a &= 0xFFFFFF;
    if (a < s->top && !(z && (a & 1))) { const uint8_t *p = s->m + a; return J68_OK(z == 2 ? rd32(p) : z ? (uint32_t)(int32_t)(int16_t)rd16(p) : (uint32_t)(int32_t)(int8_t)*p); }
    if (a == 0xDFF002 && !z) return J68_OK((int32_t)(int8_t)custom_busy());
    v = bus_r(a, (int)z);
    return J68_OK(z == 2 ? v : z ? (uint32_t)(int32_t)(int16_t)v : (uint32_t)(int32_t)(int8_t)v);
}
__attribute__((used)) uint64_t j68h_st(uint32_t a, F68 *s, uint32_t v, uint32_t z)
{
    uint32_t n = 1u << z, k;
    J68_LOG("store %x z %d left %d\n", a, z, s->left);
    a &= 0xFFFFFF; k = 256 - (a & 255);
    if (a < s->top) {
        if (j68.map[a >> 8] && j68_holds(a, n < k ? n : k, 0)) return 0;                                /* Musashi writes it, and the block goes */
        if (n > k && j68.map[(a >> 8) + 1] && j68_holds(a + k, n - k, 0)) return 0;
        if (!(z && (a & 1))) { uint8_t *p = s->m + a; if (z == 2) wr32(p, v); else if (z) wr16(p, v); else *p = (uint8_t)v; return J68_OK(0); }
    }
    if (a >> 12 == 0xDFF && z == 1 && !(a & 1)) { s->left -= 8; custom_w(a & 0x1FE, v & 0xFFFF); return J68_OK(0); }
    bus_w(a, v, (int)z);
    return J68_OK(0);
}
/* MOVEM.L at an address that is no multiple of 4: the stack of an exception often is such a place */
static int j68_movem2(F68 *s, uint32_t next)
{
    const uint8_t *p = j68_at(s, s->pc); unsigned op, list, mode, r, n, i; uint32_t a, b; uint8_t *m;
    if (!p) return 0;
    op = G16(0); if ((op & 0xFBC0) != 0x48C0) return 0;
    mode = op >> 3 & 7; r = (op & 7) | 8; list = G16(2); if (!list || mode < 2 || mode > 5 || mode == (op & 0x400 ? 4u : 3u)) return 0;       /* the last ones do not exist */
    for (n = 0, i = list; i; i >>= 4) n += "\0\1\1\2\1\2\2\3\1\2\2\3\2\3\3\4"[i & 15]; a = s->r[r];
    if (mode == 5) a += (uint32_t)(int32_t)(int16_t)G16(4);
    if ((mode == 4 && list >> (15 - r) & 1) || (mode == 3 && list >> r & 1)) return 0;
    if (mode == 4) a -= n * 4;
    b = a + n * 4 - 4;
    if ((a & 1) || a >= s->top || b >= s->top) return 0;
    m = s->m + a;
    if (op & 0x400) { uint32_t *d = s->r; for (; list; list >>= 1, d++) if (list & 1) { *d = rd32(m); m += 4; } }
    else {
        if (j68.map[a >> 8] || j68.map[(b + 3) >> 8]) return 0;
        if (mode == 4) { const uint32_t *d = s->r + 16; m += n * 4; for (; list; list >>= 1) { d--; if (list & 1) { m -= 4; wr32(m, *d); } } }
        else { const uint32_t *d = s->r; for (; list; list >>= 1, d++) if (list & 1) { wr32(m, *d); m += 4; } }
    }
    if (mode == 3) s->r[r] = a + n * 4; else if (mode == 4) s->r[r] = a;
    s->left -= m68k_cycles[op] + (int)(n * (2 + (J68_SLOWER ? 4 / J68_SLOWER : 0)) * J68_SLOWER); s->pc = next;
    return 1;
}
/* one instruction by Musashi; 1: go on behind it */
__attribute__((used)) uint32_t j68h_exec(F68 *s, uint32_t next)
{
    uint32_t k = j68.killed, f = j68.flushes;
    J68_LOG("exec %x left %d x %x\n", s->pc, s->left, s->x);
    if (j68_movem2(s, next)) return 1;
    m68k_from_state(); m68k_cd32_step(); m68k_to_state();
    J68_LOG(" -> %x left %d x %x\n", s->pc, s->left, s->x);
    return s->pc == next && j68.killed == k && j68.flushes == f && !m68k_cd32_stopped();
}
/* an instruction of the system: where it goes on, or 0 */
static j68_block *j68_find(uint32_t pc);
__attribute__((used)) uint8_t *j68h_sys(F68 *s)
{
    j68_jumpto *t; j68_block *b;
    if (!m68k_cd32_trap(4 * J68_SLOWER)) {
        m68k_from_state(); m68k_cd32_step(); m68k_to_state();
        if (m68k_cd32_stopped()) { if (s->left > 0) s->left = 0; return NULL; }
    }
    if (s->left <= 0) return NULL;
    t = &j68_table[s->pc >> 1 & (J68_HASH - 1)];
    if (t->pc == s->pc) return t->code;
    if (!(b = j68_find(s->pc))) return NULL;
    t->pc = s->pc; return t->code = b->code;
}
/* 68000 shifts and rotations the generator has no short way for: n 0-63 */
static uint32_t j68_shifted(F68 *s, uint32_t v, unsigned z, unsigned kind, int left, unsigned n)
{
    unsigned w = 8u << z; uint32_t m = z == 2 ? 0xFFFFFFFFu : (1u << w) - 1, top = 1u << (w - 1), c = 0, r;
    v &= m; r = v; s->v = 0;
    if (kind == 3) {
        unsigned k = n & (w - 1);
        if (k) r = (left ? v << k | v >> (w - k) : v >> k | v << (w - k)) & m;
        if (n) c = left ? r & 1 : r / top & 1;
    } else if (kind == 2) {
        for (c = s->x != 0; n; n--) { uint32_t x = c; if (left) { c = r / top; r = (r << 1 | x) & m; } else { c = r & 1; r = r >> 1 | (x ? top : 0); } }
        s->x = (int32_t)c;
    } else if (n) {
        if (left) {
            r = n < w ? v << n & m : 0; c = n <= w ? v >> (w - n) & 1 : 0;
            if (!kind) { uint32_t h = n < w ? m & ~(m >> (n + 1)) : m; s->v = n >= w ? v != 0 : (v & h) != 0 && (v & h) != h; }
        } else if (kind) { r = n < w ? v >> n : 0; c = n <= w ? v >> (n - 1) & 1 : 0; }
        else { int32_t q = z == 2 ? (int32_t)v : z ? (int16_t)v : (int8_t)v; r = (uint32_t)(q >> (n < 32 ? n : 31)) & m; c = (uint32_t)(q >> (n <= 32 ? n - 1 : 31)) & 1; }
        s->x = (int32_t)c;
    }
    s->c = (int32_t)c; s->z = (int32_t)r; s->n = r & top ? -1 : 0;
    return r;
}
typedef uint32_t (*j68_fn)(F68 *, uint32_t, uint32_t, uint32_t);
static uint32_t j68c_shift(F68 *s, uint32_t v, uint32_t n, uint32_t k) { return j68_shifted(s, v, k & 3, k >> 2 & 3, (int)(k >> 4), n & 63); }
static uint32_t j68c_addx(F68 *s, uint32_t a, uint32_t b, uint32_t k)       /* a + b + X, a - b - X */
{
    unsigned z = k & 3, w = 32 - (8u << z); uint32_t x = s->x != 0, r;
    a <<= w; b <<= w; x <<= w;
    if (k >> 2) { r = a - b - x; s->c = a < b || (a == b && x); s->v = (int32_t)(((a ^ b) & (a ^ r)) >> 31); }
    else { r = a + b + x; s->c = r < a || (r == a && (b || x)); s->v = (int32_t)(((a ^ r) & (b ^ r)) >> 31); }
    s->x = s->c; s->n = (int32_t)r >> 31; r >>= w; if (r) s->z = (int32_t)r;
    return r;
}
#define J68_STR2(x) #x
#define J68_STR(x) J68_STR2(x)
#define J68_C(n) J68_STR(__USER_LABEL_PREFIX__) #n
/* D0-D4 R8-R11 R7, A0 R12, A1 R13, A5 R5, A7 R14; R3 the instructions left; R6 the state; the others are free */
#define J68_SPILL " mov r6,r0\n mov.l r7,@-r0\n mov.l r11,@-r0\n mov.l r10,@-r0\n mov.l r9,@-r0\n mov.l r8,@-r0\n mov.l r12,@(12,r6)\n mov.l r13,@(16,r6)\n mov.l r5,@(32,r6)\n mov.l r14,@(40,r6)\n"
#define J68_FILL " mov r6,r0\n add #-20,r0\n mov.l @r0+,r8\n mov.l @r0+,r9\n mov.l @r0+,r10\n mov.l @r0+,r11\n mov.l @r0+,r7\n mov.l @(12,r6),r12\n mov.l @(16,r6),r13\n mov.l @(32,r6),r5\n mov.l @(40,r6),r14\n"
/* a slow access: R4 the address, R1 the instruction's, R2 the value; back with R2 (load), all else kept */
#define J68_SLOW(name, fn, z, after) \
    ".align 2\n" name ":\n sts.l pr,@-r15\n mov.l r1,@-r15\n mov.l r4,@-r15\n mov.l r5,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov.l r2,@-r15\n" \
    " mov r6,r0\n mov.l r7,@-r0\n mov.l r11,@-r0\n mov.l r10,@-r0\n mov.l r9,@-r0\n mov.l r8,@-r0\n"         /* D0-D4 for poll.c */ \
    " mov #64,r0\n mov.l r1,@(r0,r6)\n mov #68,r0\n mov.l r3,@(r0,r6)\n mov r6,r5\n add #-20,r5\n mov r2,r6\n mov.l 1f,r1\n jsr @r1\n mov #" #z ",r7\n tst r1,r1\n bf 3f\n bra j68_give\n nop\n3:" \
    " mov r0,r1\n mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r4\n mov #68,r0\n mov.l @(r0,r6),r3\n add #4,r15\n lds.l @r15+,pr\n" \
    " rts\n " after "\n .align 2\n1: .long " J68_C(fn) "\n"
__asm__(".text\n .align 2\n"
"j68_enter:\n mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l pr,@-r15\n"
" mov r5,r6\n add #20,r6\n mov #68,r0\n mov r4,r1\n mov.l @(r0,r6),r3\n" J68_FILL " jmp @r1\n nop\n"
/* R1: the address to go on at */
" .align 2\nj68_exit:\n mov #64,r0\n mov.l r1,@(r0,r6)\n" J68_SPILL
"j68_out:\n mov #68,r0\n mov.l r3,@(r0,r6)\n lds.l @r15+,pr\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
/* R1: the target, looked up among the blocks met by such jumps */
" .align 2\nj68_jump:\n mov.w 1f,r0\n mov r1,r2\n mov.l 2f,r4\n shll2 r2\n and r0,r2\n add r2,r4\n mov.l @r4+,r0\n cmp/eq r0,r1\n bf j68_exit\n mov.l @r4,r0\n jmp @r0\n nop\n"
"1: .word 0x7FF8\n .align 2\n2: .long " J68_C(j68_table) "\n"
/* R0: an exit that is not linked yet */
" .align 2\nj68_unlinked:\n mov.l @(12,r0),r1\n mov r0,r2\n mov #72,r0\n bra j68_exit\n mov.l r2,@(r0,r6)\n"
/* R1: the address of an instruction for execute() */
" .align 2\nj68_give:\n mov.l @r15+,r2\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r4\n mov.l @r15+,r1\n add #4,r15\n mov #68,r0\n mov.l @(r0,r6),r3\n"
"j68_quit:\n mov #76,r0\n bra j68_exit\n mov.l r6,@(r0,r6)\n"
/* R1: the address of an instruction for j68h_exec, R4: of the next one */
" .align 2\nj68_exec:\n mov #64,r0\n mov.l r1,@(r0,r6)\n" J68_SPILL
" sts.l pr,@-r15\n mov.l r6,@-r15\n mov.l r3,@-r15\n mov #68,r0\n mov.l r3,@(r0,r6)\n mov.l 1f,r0\n mov r4,r5\n mov r6,r4\n jsr @r0\n add #-20,r4\n"
" mov.l @r15+,r3\n mov.l @r15+,r6\n mov r0,r1\n mov #68,r0\n mov.l @(r0,r6),r3\n tst r1,r1\n lds.l @r15+,pr\n bt j68_out\n" J68_FILL " rts\n nop\n .align 2\n1: .long " J68_C(j68h_exec) "\n"
/* R1: the address of an instruction of the system */
" .align 2\nj68_sys:\n mov #64,r0\n mov.l r1,@(r0,r6)\n" J68_SPILL
" mov.l r6,@-r15\n mov #68,r0\n mov.l r3,@(r0,r6)\n mov.l 1f,r0\n mov r6,r4\n jsr @r0\n add #-20,r4\n"
" mov.l @r15+,r6\n mov r0,r1\n mov #68,r0\n tst r1,r1\n bt/s 2f\n mov.l @(r0,r6),r3\n" J68_FILL " jmp @r1\n nop\n2: bra j68_out\n nop\n .align 2\n1: .long " J68_C(j68h_sys) "\n"
/* R0: the place of a function and its last argument; fn(s, R4, R2, k); its result in R2. It may not look at the registers */
" .align 2\nj68_call:\n sts.l pr,@-r15\n mov.l r3,@-r15\n mov.l r5,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov r4,r5\n mov r6,r4\n add #-20,r4\n mov r2,r6\n mov.l @r0,r1\n jsr @r1\n mov.l @(4,r0),r7\n"
" mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r3\n lds.l @r15+,pr\n rts\n mov r0,r2\n"
J68_SLOW("j68_ld1", j68h_ld, 0, "mov r1,r2")
J68_SLOW("j68_ld2", j68h_ld, 1, "mov r1,r2")
/* a long word on an even address that is no multiple of 4 is common enough for a way of its own */
" .align 2\nj68_ld4:\n mov r4,r0\n tst #1,r0\n bf j68_ld4s\n mov #84,r0\n mov.l @(r0,r6),r2\n cmp/hs r2,r4\n mov #80,r0\n bt j68_ld4s\n mov.l @(r0,r6),r2\n add r4,r2\n mov.w @r2+,r1\n mov.w @r2,r2\n"
" swap.b r1,r1\n swap.b r2,r2\n shll16 r1\n extu.w r2,r2\n rts\n or r1,r2\n"
J68_SLOW("j68_ld4s", j68h_ld, 2, "mov r1,r2")
J68_SLOW("j68_st1", j68h_st, 0, "nop")
J68_SLOW("j68_st2", j68h_st, 1, "nop")
" .align 2\nj68_st4:\n mov r4,r0\n tst #1,r0\n mov.l r1,@-r15\n bf 9f\n mov #84,r0\n mov.l @(r0,r6),r1\n cmp/hs r1,r4\n mov #88,r0\n bt 9f\n mov.l @(r0,r6),r0\n mov r4,r1\n shlr8 r1\n mov.b @(r0,r1),r1\n tst r1,r1\n mov r4,r1\n bf 9f\n"
" add #2,r1\n shlr8 r1\n mov.b @(r0,r1),r1\n tst r1,r1\n mov #80,r0\n bf 9f\n mov.l @(r0,r6),r0\n swap.b r2,r1\n add r4,r0\n add #2,r0\n mov.w r1,@r0\n swap.w r1,r1\n swap.b r1,r1\n mov.w r1,@-r0\n rts\n mov.l @r15+,r1\n"
"9: mov.l @r15+,r1\n"
J68_SLOW("j68_st4s", j68h_st, 2, "nop")
);

/* ---------------------------------------------------------------- the generator.
 * An instruction first does what may fail (its accesses), then changes registers and flags.
 * R4: addresses, then operand A; R2: values read, operand B; R1, R0: at hand. */
#define S_XTRCT(m, n) se(e, 0x200D | (n) << 8 | (m) << 4)
enum { J_LD, J_ST = 3, J_EX = 6, J_QT };
static const uint8_t j68_hr[16] = { 8, 9, 10, 11, 7, 0, 0, 0, 12, 13, 0, 0, 0, 5, 0, 14 };     /* 0: in memory */
#define J68_AT(g) (((g) - 5) * 4)       /* from R6 */
enum { J68_N = 44, J68_Z = 48, J68_V = 52, J68_CF = 56, J68_X = 60 };
typedef struct { uint16_t b1, b2, back, next; uint32_t pc; uint8_t kind, areg, val, len; int8_t rest, own; } j68_cold;
typedef struct {
    se_t *e;
    F68 *s;
    j68_op op[J68_MAX + 1], *o;
    uint8_t live[J68_MAX + 1];
    j68_cold cold[SE_COLD];
    unsigned ncold, ext[2], stub[2], next;
    int rest;                           /* cycles of this block behind the instruction */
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
        se_const(e, k->pc, 1); if (k->rest) S_ADDI(k->rest, 3);
        if (k->kind == J_QT) { se_ldlit(e, J68_LIT(j68_x_quit), 0); S_JMP(0); S_NOP(); continue; }
        if (k->kind == J_EX) { S_MOV(1, 4); S_ADDI(k->len, 4); se_ldlit(e, J68_LIT(j68_x_exec), 0); S_JSR(0); S_NOP(); se_to(e, se_bra(e), k->back); S_ADDI(k->own - k->rest, 3); continue; }     /* Musashi has taken its cycles */
        if (k->kind >= J_ST && k->val != 2) S_MOV(k->val, 2);
        se_ldlit(e, J68_LIT(j68_slow[k->kind]), 0);
        S_JSR(0); if (k->areg != 4) S_MOV(k->areg, 4); else S_NOP();
        if (k->rest) S_ADDI(-k->rest, 3);
        se_to(e, se_bra(e), k->back); if (k->kind < J_ST && k->val != 2) S_MOV(2, k->val); else S_NOP();
    }
    g->ncold = 0;
    if (inside) se_here(e, over);
}
static void j68_room(j68_gen *g) { if (g->ncold && e->n - g->cold[0].b1 + g->ncold * 11u > 56) j68_flush(g, 1); }
static j68_cold *j68_newcold(j68_gen *g, unsigned kind, unsigned areg, unsigned val)
{
    j68_cold *k = &g->cold[g->ncold < SE_COLD - 1 ? g->ncold++ : (e->bad = 1, 0)];
    k->kind = (uint8_t)kind; k->areg = (uint8_t)areg; k->val = (uint8_t)val; k->pc = g->o->pc; k->len = g->o->len; k->b2 = 0; k->back = 0;
    { int t = g->rest + g->o->cy;      /* what the instruction still has before it: itself, too */ k->rest = (int8_t)(t > 120 ? 120 : t); k->own = (int8_t)(g->o->cy > k->rest ? k->rest : g->o->cy); }
    return k;
}
/* the bits an address in the fast part of the memory (a power of two) does not have */
static uint32_t j68_mask(j68_gen *g, unsigned z)
{ uint32_t t = g->s->top + 4u, k = 0x80000000u; while (k > t) k >>= 1; return ~(k - 1) | (z == 2 ? 3 : z); }
static void j68_test(j68_gen *g, unsigned z, unsigned a) { se_const(e, j68_mask(g, z), 1); S_TST(1, a); }
/* loads leave the value sign-extended; dst may be R1, R2 or a register of the program's */
static void j68_load(j68_gen *g, unsigned z, unsigned a, unsigned dst)
{
    j68_cold *k;
    if (g->known && !(g->known & j68_mask(g, z))) { se_const(e, J68_HOST(g->s->m) + g->known, 0); S_LD(z, 0, dst); k = NULL; }
    else if (g->known && (g->known - 0xF80000u < ROM_SIZE - 4 || g->known - 0xE00000u < ROM_SIZE - 4) && (z != 2 || !(g->known & 3))) {
        se_const(e, J68_HOST(g->known >= 0xF80000u ? rom + (g->known - 0xF80000u) : ext + (g->known - 0xE00000u)), 0); S_LD(z, 0, dst); k = NULL;
    } else {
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
{ int t = g->rest + o->cy; se_const(e, o->pc, 1); S_MOV(1, 4); S_ADDI(o->len, 4); se_ldlit(e, J68_LIT(j68_x_exec), 0); se_addc(e, (uint32_t)t, 3, 2); S_JSR(0); S_NOP(); se_addc(e, (uint32_t)-g->rest, 3, 0); }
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
    if (o->z != 2 || !n || ((o->s.k == E_INC || o->s.k == E_DEC) && (o->list >> (load ? r : 15 - r) & 1)) || (o->s.k == E_ABS && o->s.v >= g->s->top - 64)) { j68_exec(g, o); return; }
    j68_flush(g, 1);
    if (o->s.k == E_DEC) { unsigned h = j68_hr[r]; if (h) S_MOV(h, 4); else S_LDL(6, J68_AT(r), 4); S_ADDI(-(int)(n * 4), 4); }
    else { unsigned h = j68_addr(g, &o->s); if (h != 4) S_MOV(h, 4); }
    S_MOV(4, 2); S_ADDI(n * 4 - 4, 2);
    if (!load && !j68_sp(&o->s)) {                              /* is code there? at one of the ends then, it is 64 bytes at most */
        S_MOV(4, 0); S_OR(2, 0); j68_test(g, 2, 0);     /* it needs R1 */ k = j68_newcold(g, J_EX, 0, 0); k->b1 = (uint16_t)se_br(e, 0);
        S_MOV(4, 1); S_SHLR8(1); S_SHLR8(2); se_const(e, J68_HOST(j68.map), 0); S_LDX(0, 1, 1); S_LDX(0, 2, 2); S_OR(1, 2); S_TST(2, 2); k->b2 = (uint16_t)se_br(e, 0);
    } else { S_OR(4, 2); j68_test(g, 2, 2); k = j68_newcold(g, J_EX, 0, 0); k->b1 = (uint16_t)se_br(e, 0); }    /* both ends in the memory: all of it is (it starts at 0) */
    if (o->s.k == E_DEC) { if (j68_hr[r]) S_MOV(4, j68_hr[r]); else S_STL(4, J68_AT(r), 6); }
    se_const(e, J68_HOST(g->s->m), 0); S_ADD(0, 4);
    for (i = 0; i < 16; i++) {
        unsigned q = load || o->s.k != E_DEC ? i : 15 - i, h;
        if (!(o->list >> q & 1)) continue;
        if (load) {
            h = j68_hr[i] ? j68_hr[i] : 1;
            S_LDL(4, at, h); S_SWAPB(h, h); S_SWAPW(h, h); S_SWAPB(h, h);
            if (h == 1) S_STL(1, J68_AT(i), 6);
        } else { h = j68_rd(g, i, 1); S_SWAPB(h, 1); S_SWAPW(1, 1); S_SWAPB(1, 1); S_STL(1, at, 4); }
        at += 4;
    }
    if (load && o->s.k == E_INC) j68_addto(g, r, n * 4);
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
    if (o->s.k == E_IMM && kind < 3 && (kind < 2 || n == 1) && !((w.keep & JV) && !kind && left)) {      /* with the bit that falls out */
        unsigned s = j68_rd(g, d, 1), up = 32 - (8u << z);
        if (kind == 2) {
            if (z == 2 || left) { if (s != 1) S_MOV(s, 1); }
            if (z < 2) { if (z) S_EXTUW(s, 1); else S_EXTUB(s, 1); }
            S_LDL(6, J68_X, 0);
            if (left) { S_SHLR(0); S_ROTCL(1); if (z == 2) S_MOVT(0); else { S_MOV(1, 0); if (z) S_SWAPW(0, 0); else S_SWAPB(0, 0); S_ANDI(1); } }
            else if (z == 2) { S_SHLR(0); S_ROTCR(1); S_MOVT(0); }
            else { if (z) S_SWAPW(0, 0); else S_SWAPB(0, 0); S_OR(0, 1); S_SHLR(1); S_MOVT(0); }
        } else {
            if (z == 2 || left) { if (s != 1) S_MOV(s, 1); } else if (kind) { if (z) S_EXTUW(s, 1); else S_EXTUB(s, 1); } else if (z) S_EXTSW(s, 1); else S_EXTSB(s, 1);
            if (left) { if (up + n > 1) se_shift(e, 1, 0, up + n - 1, 0); S_SHLL(1); S_MOVT(2); if (up) se_shift(e, 1, 1, up, 0); S_MOV(2, 0); }
            else { if (n > 1) se_shift(e, 1, kind ? 1 : 2, n - 1, 0); if (kind) S_SHLR(1); else S_SHAR(1); S_MOVT(0); }
        }
        if (w.keep & JC) S_STL(0, J68_CF, 6);
        if (w.keep & JX) S_STL(0, J68_X, 6);
        j68_wr(g, d, z, 1);
        if (w.keep & JV) { S_MOVI(0, 0); S_STL(0, J68_V, 6); }
        w.keep &= JN | JZ;
        if (w.keep || w.fuse) { unsigned r = j68_ext(g, z, 1, 1); j68_flags(g, F_LOGIC, &w, z, r, r, r); }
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
    case K_ADDX: {
        const unsigned live = g->live[o - g->op];
        if (o->z == 2 && !(live & (JZ | JV))) {
            h = j68_rd(g, o->d.r, 2); r = j68_rd(g, o->s.r, 4);
            S_LDL(6, J68_X, 0); S_CMPPL(0); se(e, (o->alu ? 0x300A : 0x300E) | h << 8 | r << 4);           /* SUBC, ADDC */
            if (live & (JC | JX)) { S_MOVT(0); if (live & JC) S_STL(0, J68_CF, 6); if (live & JX) S_STL(0, J68_X, 6); }
            if (h == 2) S_STL(2, J68_AT(o->d.r), 6);
            if (live & JN) S_STL(h, J68_N, 6);
            break;
        }
        unsigned p; a = j68_rd(g, o->d.r, 4); if (a != 4) S_MOV(a, 4);
        r = j68_rd(g, o->s.r, 2); if (r != 2) S_MOV(r, 2);
        p = se_own(e, J68_HOST(j68c_addx)); se_own(e, o->z | (unsigned)o->alu << 2);
        se_mova(e, p); se_ldlit(e, J68_LIT(j68_x_call), 1); S_JSR(1); S_NOP();
        j68_wr(g, o->d.r, o->z, 2);
        break; }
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
static unsigned j68_way(j68_gen *g, unsigned i, uint32_t pc) { g->ext[i] = se_own(e, 0); se_own(e, 0); se_own(e, 0); se_own(e, pc); se_own(e, g->o->pc + g->o->len); return g->ext[i]; }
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
    case K_SYS: se_const(e, o->pc, 1); se_ldlit(e, J68_LIT(j68_x_sys), 0); S_JMP(0); S_NOP(); return 0;
    case K_BAD: se_const(e, o->pc, 1); se_ldlit(e, J68_LIT(j68_x_quit), 0); S_JMP(0); S_NOP(); return 0;
    default: j68_go(g, 0, o->pc); return 1;
    }
}
#undef e

static j68_block *j68_find(uint32_t pc)
{
    j68_block *b = j68.hash[(pc >> 1 ^ pc >> 12) & (J68_BLOCKS - 1)];
    while (b && b->pc != pc) b = b->hnext;
    return b;
}
/* empties chunk i: nothing outside may point into it any more */
static void j68_evict(unsigned i)
{
    uint8_t *const from = j68.all[i], *const to = from + j68.fill[i], *q;
    unsigned k;
    /* when it is still young there is more code than room: then only what runs often is worth it */
    if (frames - j68.since[i] < J68_SOON) { j68.need *= 2; if (j68.need > 240) j68.need = 240; j68.pressed = frames; }
    for (q = from; q < to; q += ((j68_block *)(void *)q)->size) {
        j68_block *b = (j68_block *)(void *)q;
        if (b->pc != J68_DEAD) { j68.warm[(b->pc >> 1 ^ b->pc >> 13) & 8191] = 0; j68_kill(b); }
    }
    for (q = from; q < to; q += ((j68_block *)(void *)q)->size) {
        j68_block *b = (j68_block *)(void *)q, *t;
        for (k = 0; k < b->exits; k++) {                        /* the ways to blocks that stay */
            j68_exit *x = b->exit[k], **p;
            if (x->code == x->stub || !(t = j68_find(x->pc))) continue;
            for (p = &t->in; *p; p = &(*p)->next) if (*p == x) { *p = x->next; break; }
        }
        for (k = 0; k < b->pages; k++) {
            j68_pref *r = (j68_pref *)(b + 1) + k, **p = &j68.page[(b->page + k) & (J68_PAGES - 1)], *o; int left = 0;
            while ((o = *p)) {
                if (o == r) { *p = o->next; continue; }
                if (o->b->pc != J68_DEAD && o->b->page <= b->page + k && o->b->page + o->b->pages > b->page + k) left = 1;
                p = &o->next;
            }
            if (!left) j68.map[b->page + k] = 0;
        }
    }
    j68.gone++;
}
static uint8_t *j68_space(unsigned n)
{
    if (!j68.chunk || j68.used + n > J68_CHUNK) {
        unsigned next = j68.chunk ? j68.at + 1 : 0;
        if (j68.chunk) j68.fill[j68.at] = j68.used;
        if (next >= j68.nuse) {
            /* all are in use: more of them if the oldest is still young, or that one is emptied */
            if (next >= j68.limit && j68.limit < J68_MOST / J68_CHUNK && frames - j68.since[0] < J68_SOON) j68.limit += 8;
            if (j68.limit > J68_MOST / J68_CHUNK) j68.limit = J68_MOST / J68_CHUNK;
            if (next < j68.limit && next == j68.nall) {
                uint8_t *m = (uint8_t *)J68_NEW(J68_CHUNK);
                if (m && m != (uint8_t *)-1) j68.all[j68.nall++] = m; else { if (!j68.nall) return NULL; j68.limit = j68.nall; }
            }
            if (next < j68.limit && next < j68.nall) j68.nuse = next + 1; else { next = 0; j68_evict(0); }
        } else j68_evict(next);
        j68.at = next; j68.chunk = j68.all[next]; j68.used = 0; j68.fill[next] = 0; j68.since[next] = frames;
    }
    return j68.chunk + j68.used;
}
static void j68_link(j68_exit *x, j68_block *b) { x->code = b->code; x->next = b->in; b->in = x; }
/* x jumps back to t. Is that a loop that perhaps only waits? Then the way stays open and j68_run looks at each round */
static int j68_waits(j68_block *t, const j68_exit *x)
{
    if (x->pc >= x->end || x->end - x->pc > 80 || t->spin < 0) return 0;
    if (!t->spin) t->spin = poll_shape(x->pc, x->end) ? 32 : -1;
    return t->spin > 0;
}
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
    g->e = e; g->s = s;
    for (n = 0; n < J68_MAX; ) {
        j68_op *o = &g->op[n];
        const uint8_t *p = j68_at(s, a);
        if (!p) { memset(o, 0, sizeof *o); o->k = K_BAD; o->pc = a; o->fr = JALL; } else j68_decode(p, a, o);
        n++; a += o->len;
        if (o->k >= K_JCC) break;
    }
    if (g->op[0].k == K_BAD) { j68.one = 1; return NULL; }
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
    for (count = i = 0; i < n; i++) if (g->op[i].k == K_BAD || g->op[i].k == K_SYS) g->op[i].cy = 0; else if (g->op[i].k != K_EXEC) count += g->op[i].cy;
    se_const(e, pc, 1); se_ldlit(e, se_word(e, J68_HOST(j68_x_exit)), 0); S_JMP(0); S_NOP();
    if (e->n & 1) S_NOP();
    entry = e->n;
    S_CMPPL(3); se_to(e, se_br(e, 0), 0); se_addc(e, 0u - count, 3, 0);
    g->rest = (int)count;
    for (i = 0; i + 1 < n; i++) {
        if (se_size(e) + g->ncold * 22 > 740 && g->t < 0) { n = i; if (n < 1) return NULL; goto again; }
        if (g->op[i].k != K_EXEC) g->rest -= g->op[i].cy;
        j68_one(g, &g->op[i]);
    }
    g->rest = 0;
    exits = j68_end(g, &g->op[n - 1]);
    j68_flush(g, 0);
    for (i = 0; i < exits; i++) {
        g->stub[i] = e->n * 2;
        se_mova(e, g->ext[i]); se_ldlit(e, se_word(e, J68_HOST(j68_x_unlinked)), 1); S_JMP(1); S_NOP();
    }
    size = se_size(e);
    a = g->op[n - 1].pc + g->op[n - 1].len; if (a == pc) a++;
    npref = pc >= 0x800000 ? 0 : ((a - 1) >> 8) - (pc >> 8) + 1;
    if (!(to = j68_space(size + sizeof *b + npref * sizeof *r + 32))) return NULL;
    b = (j68_block *)(void *)to; r = (j68_pref *)(b + 1); to = (uint8_t *)(((uintptr_t)(r + npref) + 31) & ~(uintptr_t)31);
    if (!se_done(e, to)) {
        if (n <= 2) return NULL;
        n = (n + 1) / 2;
        goto again;
    }
    j68.used = (unsigned)((to + size - j68.chunk + 7) & ~7u);
    j68.blocks++;
    b->size = (uint32_t)(j68.chunk + j68.used - (uint8_t *)b); b->page = pc >> 8; b->pages = (uint16_t)npref; b->exits = (uint16_t)exits;
    if (g->op[n - 1].k == K_JMP && !g->op[n - 1].len && j68.need <= J68_WARM) { uint32_t q = g->op[n - 1].to; j68.warm[(q >> 1 ^ q >> 13) & 8191] = J68_WARM; }       /* only too long for one block: what follows runs as often */
    b->pc = pc; b->end = a; b->code = to + entry * 2; b->in = NULL; b->spin = 0;
    { j68_block **h = &j68.hash[(pc >> 1 ^ pc >> 12) & (J68_BLOCKS - 1)]; b->hnext = *h; *h = b; }
    for (i = 0; i < npref; i++) {
        uint32_t q = (pc >> 8) + i;
        r[i].b = b; r[i].next = j68.page[q & (J68_PAGES - 1)]; j68.page[q & (J68_PAGES - 1)] = &r[i];
        j68.map[q] = 1; j68_bits(b, q, j68.mask[q & (J68_PAGES - 1)]);
    }
    to += e->n * 2;
    for (i = 0; i < exits; i++) {
        j68_exit *x = (j68_exit *)(void *)(to + g->ext[i] * 4);
        x->code = x->stub = to - e->n * 2 + g->stub[i]; b->exit[i] = x;
        if ((t = j68_find(x->pc)) && !j68_waits(t, x)) j68_link(x, t);
    }
    J68_SYNC(to - e->n * 2, size);
    return b;
}
/* the ways between Musashi's flags and these */
/* gives back what is more than usual: somebody needs the memory */
void jit_trim(void)
{
    if (j68.nall <= J68_LIMIT / J68_CHUNK) return;
    j68_drop(); j68.limit = J68_LIMIT / J68_CHUNK;
#ifndef __linux__
    while (j68.nall > j68.limit) free(j68.all[--j68.nall]);
#endif
}
static void j68_init(void)
{
    j68.need = J68_WARM; j68.ram = RAM_SIZE; j68.limit = J68_LIMIT / J68_CHUNK;
    j68.map = code_map = (uint8_t *)calloc(1, (RAM_SIZE >> 8) + 2);
    cs.map = j68.map; cs.m = ram;
    j68_empty();
}
#ifdef J68_COUNT                                                /* tests: what Musashi has to do, and why: cold, never translated, left from a block */
#include <stdio.h>
static uint16_t *j68_n[3]; static uint32_t j68_all[3], j68_why[3];
static void j68_count(int why, uint32_t pc)
{
    const uint8_t *p = j68_at(&cs, pc);
    if (!j68_n[0]) { int i; for (i = 0; i < 3; i++) j68_n[i] = (uint16_t *)calloc(0x10000, 2); }
    if (!why) j68_why[pc < 0x800000 && j68.churn[pc >> 8 & (J68_PAGES - 1)] >= 60 ? 1 : 2]++;
    if (p) { j68_all[why]++; if (j68_n[why][p[0] << 8 | p[1]] < 65535) j68_n[why][p[0] << 8 | p[1]]++; }
}
void j68_counted(int show)
{
    int i, k; unsigned o;
    if (show) printf("COUNT cold: %u evicted, %u of %u chunks, need %u, changes %u, new %u\n", j68.gone, j68.nuse, j68.limit, j68.need, (unsigned)j68_why[1], (unsigned)j68_why[2]); memset(j68_why, 0, sizeof j68_why);
    for (i = 0; i < 3 && j68_n[0]; i++) {
        if (show) printf("COUNT %d all %u:", i, (unsigned)j68_all[i]);
        for (k = 0; show && k < 14; k++) { unsigned m = 0; for (o = 1; o < 65536; o++) if (j68_n[i][o] > j68_n[i][m]) m = o; if (j68_n[i][m]) printf(" %04x %u", m, j68_n[i][m]); j68_n[i][m] = 0; }
        if (show) printf("\n"); memset(j68_n[i], 0, 131072); j68_all[i] = 0;
    }
}
#else
#define j68_count(a, b) (void)0
#endif
/* while there is more code than room: how often something runs counts by the picture; and after a while the next try */
static void j68_relax(void)
{
    static uint32_t last; unsigned i;
    if (frames - last >= 16) { last = frames; for (i = 0; i < sizeof j68.warm; i++) j68.warm[i] /= 2; }
    if (frames - j68.pressed >= 64) { j68.pressed = frames; j68.need /= 2; if (j68.need < J68_WARM) j68.need = J68_WARM; }
}
static void j68_run(void)
{
    F68 *const s = &cs;
    j68_exit *link = NULL;
    if (!(++j68.runs & 0x3FFF)) { unsigned i; for (i = 0; i < J68_PAGES; i++) j68.churn[i] /= 2; }
    while (s->left > 0) {
        uint32_t pc = s->pc;
        unsigned drops = j68.flushes + j68.gone;
        j68_block *b = NULL;
        if (j68.ones[pc >> 1 & 255].pc == pc) { const uint8_t *p = j68_at(s, pc); if (p && (p[0] << 8 | p[1]) == j68.ones[pc >> 1 & 255].op) { j68.one = 1; goto musashi; } }
        b = j68_find(pc);
        if (!b) {
            uint8_t *w = &j68.warm[(pc >> 1 ^ pc >> 13) & 8191];
            if (j68.when != frames) { j68.when = frames; j68.made = 0; if (j68.need > J68_WARM) j68_relax(); }
            unsigned need = j68.need;
            if (need < J68_HOT && j68.made >= (fb_skip ? J68_LATE : J68_EACH)) need = J68_HOT;
            if (need < J68_OFTEN && j68_churns(pc)) need = J68_OFTEN;
            if (*w >= need) { j68.one = 0; if (j68_at(s, pc)) b = j68_translate(s, pc); if (b) j68.made++; } else { j68.one = 0; ++*w; }
            if (!b) {                                           /* up to the next jump */
                unsigned k;
                if (j68.one) { const uint8_t *p = j68_at(s, pc); if (p) { j68.ones[pc >> 1 & 255].pc = pc; j68.ones[pc >> 1 & 255].op = (uint16_t)(p[0] << 8 | p[1]); } }
musashi:
                link = NULL;
                m68k_from_state();
#ifndef J68_COUNT
                (void)k; if (s->left > 0) m68k_cd32_jump(j68.one ? 1 : 200);
#else
                for (k = j68.one ? 199 : 0; k < 200 && s->left > 0; k++) {
                    uint32_t p = s->pc;
                    j68_count(j68.one, p);
                    m68k_cd32_step();
                    if (s->pc < p || s->pc > p + 12) break;
                }
#endif
                m68k_to_state();
                if (m68k_cd32_stopped()) { if (s->left > 0) s->left = 0; return; }
                continue;
            }
        }
        if (link && drops == j68.flushes + j68.gone && j68_waits(b, link)) {
            int n = poll_spin(pc);
            if (n > 0) { if (b->spin != 32) b->spin = 32; if ((s->left -= n << 2) < 0) s->left = 0; if (!s->left) return; }
            else if (!--b->spin) b->spin = -1;
        } else if (link && drops == j68.flushes + j68.gone) j68_link(link, b);
        else { j68_jumpto *t = &j68_table[pc >> 1 & (J68_HASH - 1)]; t->pc = pc; t->code = b->code; }
        s->link = 0; s->bail = 0; drops = j68.flushes + j68.gone;
#ifdef J68_WHERE
        { static unsigned n; if (n++ > J68_WHERE) printf("%x>%p m %p map %p\n", (unsigned)pc, b->code, s->m, s->map); }
#endif
        j68_enter(b->code, s);
        J68_LOG("block %x -> pc %x left %d bail %x n %x z %x v %x c %x x %x\n", pc, s->pc, s->left, s->bail, s->n, s->z, s->v, s->c, s->x);
        link = drops == j68.flushes + j68.gone ? (j68_exit *)(uintptr_t)s->link : NULL;
        if (link && link->code != link->stub) link = NULL;
        if (s->bail) {
            link = NULL;
            j68_count(2, s->pc);
            m68k_from_state(); m68k_cd32_step(); m68k_to_state();
            if (m68k_cd32_stopped()) { if (s->left > 0) s->left = 0; return; }
        }
    }
}
#endif
