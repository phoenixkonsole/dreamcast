/* Translates programs of the N64 into code of the SH-4.
 *
 * Memory: the MMU puts the memory of the N64 at a fixed distance from its own addresses (J_SHIFT), for 0x80000000 as
 * for 0xA0000000. An access costs what it costs, nothing is checked. Device registers are not mapped: they raise an
 * exception, jit_fault() does the access in C, and the block is translated again with a call in this place.
 *
 * Registers of the N64 have 64 bits, but nearly all programs use 32. In narrow mode the upper halves are known to be
 * copies of the sign and are not kept. Instructions with 64 bits work; when a block leaves a register behind that
 * really has 64, the machine goes over to wide mode, where other translations keep the upper halves, until they are
 * no longer needed.
 *
 * A block follows the program over jumps that are not taken and over fixed ones. The registers it uses most have a
 * place in r4-r11 for the whole block; loops within a block stay in registers.
 *
 * Code is only void when the program says so (its instruction cache) or when it is loaded from the cartridge.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include "n64.h"
#include "jit.h"

void jit_enter(const void *code);
extern u8 jit_get8[], jit_get16[], jit_get32[], jit_put8[], jit_put16[], jit_put32[], jit_sdiv[], jit_udiv[], jit_quick[], jit_leave[], jit_interp[], jit_miss[], jit_again[], jit_unlinked[], jit_jump[], jit_call[], jit_back[], jit_near[], jit_up[], jit_down[], jit_round[];
void jit_flush_icache(void *at, u32 n);             /* by the platform */

_Static_assert(offsetof(Cpu, lo) == C_LO && offsetof(Cpu, hi) == C_LO + C_HI && offsetof(Cpu, f1) == C_LO + C_ODD && offsetof(Cpu, mlo) == C_LO + C_MISC, "jit.h");
typedef struct { u32 pc; const void *code; } Place;
#define TABLES 6                                    /* as many kinds as the hungriest program found so far uses; one less is emptied once a picture there */
static Place pool[TABLES][1 << J_HASH] __attribute__((aligned(32))), *table[8];
Place *jit_table;
static void empty(Place *t);
/* which translations count: 1: upper halves are in memory, 2: the program does not have the FPU, 4: it has all 32 registers of it */
static int mode(void) { return (cpu.wide != 0) | (cpu.cop0[C0_STATUS] & ST_CU1 ? 0 : 2) | (cpu.cop0[C0_STATUS] & ST_FR ? 4 : 0); }
void jit_table_set(void) {
	int m = mode(); if (table[m]) { jit_table = table[m]; return; }
	static int next; int k = next; next = (next + 1) % TABLES;       /* one after the other. The translations stay, only the quick way to them is lost */
	for (int i = 0; i < 8; i++) if (table[i] == pool[k]) table[i] = NULL;
	empty(pool[k]); jit_table = table[m] = pool[k];
}
#ifndef CODE_SIZE
#define CODE_SIZE (2552 << 10)                      /* with 2048 four of five translations in a race were made before and had been thrown away */
#endif
#define BLOCKS 10000
#define LINKS 24000
#define MOST 60                                     /* instructions in a block */
#define PARTS 8                                     /* so many times a block goes on somewhere else */
#define AT(p) ((u32)(p).w << 2)                      /* where this part is in memory */
#define LOOK 5                                       /* times 32 words */
typedef struct { u32 w : 21, n : 11; } Part;
typedef struct { u32 pc; u16 *code; u32 sum, look; u16 link, next, size; u8 mode, parts, looks, dead, slow, doubt, pages, len[2]; } Block;      /* dead: 1: its program is gone, 2: it is wrong. pages: its program is in more than one page of translated addresses */
/* Behind the code of a block and as long as needed: its parts, and what was looked at behind it from 'look' on, a bit for a word */
static Part *part_of(const Block *b) { return (Part *)(((uintptr_t)(b->code + b->size) + 3) & ~(uintptr_t)3); }
static u32 *seen_of(const Block *b) { return (u32 *)(part_of(b) + b->parts); }
/* Blocks and their code are used in turns: when the space is full, only the oldest ones go. So both are in the order of their age,
 * from 'oldest' on, 'living' of them, and begin again at 1 and at code_base behind their last places */
static Block *blocks; static int nblocks, oldest, living;      /* nblocks: the number of the next one */
static int block_next(int i) { return i + 1 < BLOCKS ? i + 1 : 1; }
static u32 **link_site; static u16 *link_next; static int nlinks, link_free, nfree;      /* those nobody needs any more are in a list */
#define LINKS_FULL (nlinks + 40 > LINKS && nfree < 40)
static int link_new(void) { int l = link_free; if (!l) return nlinks++; link_free = link_next[l]; nfree--; return l; }
static u16 heads[4096];
static u16 *code_base, *code_end, *code_limit, *o;       /* limit: so far may be written now */
/* Where a block lies in memory, in 256 bytes, for a quick search. Most lie in one place or go on in a second one far away: they are in the
 * list of the 2 KB where each of these begins (first, and len[] of the block: at most 8). Those in more places are in the last list, with the
 * first and the last of all. The lists hold 2 * block + place */
typedef struct { u16 first[2], next[2]; } Reach; static Reach *reach;
#define NEARS 4096
#define MANY 255                                      /* len[0]: in the last list */
#define ONE_ONLY 254                                     /* len[1]: there is no second place */
static u16 near_by[NEARS + 1];
static void list_out(u16 *q, int n) { while (*q && *q != n) q = &reach[*q >> 1].next[*q & 1]; if (*q) *q = reach[n >> 1].next[n & 1]; }
static void near_out(int i) {
	if (blocks[i].len[0] == MANY) { list_out(&near_by[NEARS], i * 2); return; }
	list_out(&near_by[reach[i].first[0] >> 3], i * 2); if (blocks[i].len[1] != ONE_ONLY) list_out(&near_by[reach[i].first[1] >> 3], i * 2 + 1);
}
typedef struct { u32 a, z; int at, end, next, far; } Walk; /* all blocks that reach into a..z, and a few more. One in two places may come twice */
static Walk walk_from(u32 from, u32 to) { u32 a = from >> 8, z = (to - 1) >> 8; Walk w = { a, z, (a > 8 ? a - 8 : 0) >> 3, z >> 3 < NEARS ? z >> 3 : NEARS - 1, near_by[NEARS], 1 }; return w; }
static int walk(Walk *w) {                          /* the block may be taken out of its lists before the next call */
	for (;;) {
		int n = w->next; if (!n) { if (w->at > w->end) return 0; w->far = 0; w->next = near_by[w->at++]; continue; }
		const int i = n >> 1, k = n & 1; const Reach *r = &reach[i]; w->next = r->next[k];
		if (r->first[k] <= w->z && (w->far ? r->first[1] >= w->a : r->first[k] + 8u >= w->a && r->first[k] + blocks[i].len[k] >= w->a)) return i;
	}
}
static u8 *line_has;                                /* a bit for 32 bytes of memory: there is code from here */
static u8 slow_at[8192];                            /* by address of the instruction: this access was none to memory */
static int all_void, use_tlb;
struct { u32 blocks, bytes, flushes, faults, wide, interp, again; } jit_stats;
#define HEAD(pc, wide) (((pc) >> 2 ^ (pc) >> 14 ^ (wide) << 11) & 4095)

static u32 fall_pc;                                 /* where the program goes on behind the block; 1: the block has ended itself */
static int now_at; static jmp_buf too_long; static int most;
#define FAR() longjmp(too_long, 1)

/* ---- what is known while a block is translated */
typedef struct {
	u32 in, dirty;                                  /* registers of the N64: their host register has the value; memory does not */
	u32 konst;                                      /* the value is known, and may not be anywhere yet */
	u32 wide;                                       /* the upper half in memory is valid and may differ from the sign */
	u32 direct;                                     /* point to memory that is not translated; asked for once */
	u32 none;                                       /* the value is nowhere, as nobody needs it */
	u32 fin, fdirty;
	u8 mac;                                         /* 1: MACL has LO and MACH has HI; 2: and memory has not; 3: memory has them, 32 bits each */
	s16 cycles; u32 val[32];                        /* the known values */
} State;
static State q;
#define kval q.val
static s8 host[32], fhost[32];
static u32 wide_mode, loop_pc, written, fwritten, start_pc;
static int has_loop; static u16 *loop_at, *join_at;     /* somebody jumps to these: what stands before them says nothing */
static int t_reg;                                   /* T has the value of this register; -1 */
static int base_reg; static s32 base_k;             /* r1 is the host address of register + base_k; -1 */
/* the same in host registers that this block has no other use for */
typedef struct { s8 h, reg; s32 k; } Base;
static int kind_of(u32 op);
static Base bases[8]; static int nbases, base_turn;
static void bases_gone(int below) { for (int i = 0; i < nbases; i++) if (bases[i].h < below) bases[i].reg = -1; }
/* The instructions of the block, and what known_op() says about each. k: see kind_of(); done: with an earlier one, see any_place() */
static struct { u32 op, pc; u8 slot, last, k, is; u32 r, w, fr, fw; u8 skip, join, ends, done, trap; } ins[MOST + 4]; static int nins;
enum { I_SIZE = 3, I_FPU = 4, I_DOUBLE = 8, I_ACCESS = 16 };      /* I_SIZE: an access near() can do: 1, 2 or 3 for 1, 2 or 4 bytes */

#define E(x) (*o++ = (u16)(x))
/* instructions of the SH-4 */
#define MOV(m, n) E(0x6003 | (n) << 8 | (m) << 4)
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADD(m, n) E(0x300C | (n) << 8 | (m) << 4)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define SUB(m, n) E(0x3008 | (n) << 8 | (m) << 4)
#define SUBC(m, n) E(0x300A | (n) << 8 | (m) << 4)
#define ADDC(m, n) E(0x300E | (n) << 8 | (m) << 4)
#define AND(m, n) E(0x2009 | (n) << 8 | (m) << 4)
#define OR(m, n) E(0x200B | (n) << 8 | (m) << 4)
#define XOR(m, n) E(0x200A | (n) << 8 | (m) << 4)
#define NOT(m, n) E(0x6007 | (n) << 8 | (m) << 4)
#define NEG(m, n) E(0x600B | (n) << 8 | (m) << 4)
#define TST(m, n) E(0x2008 | (n) << 8 | (m) << 4)
#define ANDI0(i) E(0xC900 | (i))
#define ORI0(i) E(0xCB00 | (i))
#define XORI0(i) E(0xCA00 | (i))
#define CMPEQ(m, n) E(0x3000 | (n) << 8 | (m) << 4)
#define CMPGT(m, n) E(0x3007 | (n) << 8 | (m) << 4)     /* n > m */
#define CMPHI(m, n) E(0x3006 | (n) << 8 | (m) << 4)
#define NEGC(m, n) E(0x600A | (n) << 8 | (m) << 4)      /* n = 0 - m - T */
#define MULL(m, n) E(0x0007 | (n) << 8 | (m) << 4)      /* to MACL */
#define CMPPL(n) E(0x4015 | (n) << 8)
#define CMPPZ(n) E(0x4011 | (n) << 8)
#define MOVT(n) E(0x0029 | (n) << 8)
#define SHLL(n) E(0x4000 | (n) << 8)
#define SHLR(n) E(0x4001 | (n) << 8)
#define SHAR(n) E(0x4021 | (n) << 8)
#define SHAD(m, n) E(0x400C | (n) << 8 | (m) << 4)
#define SHLD(m, n) E(0x400D | (n) << 8 | (m) << 4)
#define EXTSB(m, n) E(0x600E | (n) << 8 | (m) << 4)
#define EXTSW(m, n) E(0x600F | (n) << 8 | (m) << 4)
#define EXTUB(m, n) E(0x600C | (n) << 8 | (m) << 4)
#define EXTUW(m, n) E(0x600D | (n) << 8 | (m) << 4)
#define LDL(d, m, n) E(0x5000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define STL(m, d, n) E(0x1000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define NOP() E(9)

/* ---- constants and exits behind the code, in islands */
typedef struct { u16 *at; State s; u32 pc; u8 kind; s8 slot; int cost; } Out;     /* cost: what it may take in the island */
enum { X_JUMP, X_TIME, X_INTERP, X_ABORT, X_REG };         /* goes on at pc; time is up at pc; pc is interpreted; an exception has happened */
static struct { u16 *at; u32 v; } lit[128]; static int nlit;
static Out outs[32]; static int nouts;
/* the compiler has these as calls that take their time */
static inline int bits_in(u32 m) { int n = 0; for (; m; m &= m - 1) n++; return n; }
static const u8 low_bits[32] = { 0, 1, 28, 2, 29, 14, 24, 3, 30, 22, 20, 15, 25, 17, 4, 8, 31, 27, 13, 23, 21, 19, 16, 7, 26, 12, 18, 6, 11, 5, 10, 9 };
static inline int lowest(u32 m) { return low_bits[(m & -m) * 0x077CB531u >> 27]; }
/* i goes through the bits that are set, from below or from above */
#define EACH(i, m) for (u32 t_ = (m), i = 0; t_; t_ >>= 1, i++) if (t_ & 1)
#define EACH_DOWN(i, m) for (u32 t_ = (m), i = 31; t_; t_ <<= 1, i--) if (t_ >> 31)
static void constant(u32 v, int n) {                /* loads it */
	s32 s = (s32)v;
	if (s >= -128 && s < 128) { MOVI(s, n); return; }
	lit[nlit].at = o; lit[nlit++].v = v; E(0xD000 | n << 8);
}
static u32 v_const(int r) { return r ? kval[r] : 0; }

/* ---- registers in memory */
static void ctx_load(int off, int n) {              /* may use r0 */
	if (off >= 0 && off < 64) LDL(off, 14, n); else if (off >= 0 && off < 128) LDL(off - 64, 13, n);
	else { int k = (off - 64) >> 2; if (k >= -32 && k < 32) { MOVI(k * 4, 0); } else { MOVI(k, 0); E(0x4008); } E(0x000E | n << 8 | 13 << 4); }
}
static void ctx_store(int m, int off) {             /* not r0 if off is 128 or more */
	if (off >= 0 && off < 64) STL(m, off, 14); else if (off >= 0 && off < 128) STL(m, off - 64, 13);
	else { int k = (off - 64) >> 2; if (k >= -32 && k < 32) { MOVI(k * 4, 0); } else { MOVI(k, 0); E(0x4008); } E(0x0006 | 13 << 8 | m << 4); }
}
#define SMALL __attribute__((noinline, cold))           /* rare enough that its size counts more */
#define BIT(r) (1u << (r))
/* the host register with the lower half; tmp if it has no place */
static u16 *just; static int just_r, just_h;        /* the last instruction was the one that stores just_h as r */
static void no_value(int r);
static int use(int r, int tmp) {
	int h = host[r]; if (q.none & BIT(r)) no_value(r);
	if (h >= 0) {
		if (q.in & BIT(r)) return h;
		if (q.konst & BIT(r)) constant(kval[r], h); else ctx_load(r * 4, h);
		q.in |= BIT(r); return h;
	}
	if (!r) { MOVI(0, tmp); return tmp; }
	if (q.konst & BIT(r)) { constant(kval[r], tmp); return tmp; }
	if (just == o && just_r == r) { if (just_h != tmp) MOV(just_h, tmp); return tmp; }
	ctx_load(r * 4, tmp); return tmp;
}
static int def(int r, int tmp) { return host[r] >= 0 ? host[r] : tmp; }
static void changed(int r) { if (t_reg == r) t_reg = -1; if (base_reg == r) base_reg = -1; for (int i = 0; i < nbases; i++) if (bases[i].reg == r) bases[i].reg = -1; }
static void done(int r, int h) {                    /* h has the new value of r */
	changed(r); q.konst &= ~BIT(r); q.wide &= ~BIT(r); q.none &= ~BIT(r);
	if (host[r] >= 0) { q.in |= BIT(r); q.dirty |= BIT(r); } else { ctx_store(h, r * 4); q.dirty &= ~BIT(r); just = o; just_r = r; just_h = h; }
}
static void set_const(int r, u32 v) { if (!r) return; changed(r); kval[r] = v; q.konst |= BIT(r); q.dirty |= BIT(r); q.in &= ~BIT(r); q.wide &= ~BIT(r); q.none &= ~BIT(r); q.direct &= ~BIT(r); }
static void sign(int h, int to) { if (h != to) MOV(h, to); SHLL(to); SUBC(to, to); }    /* copies of the sign; changes T */
static void hi_of(int r, int to) {                  /* the upper half; not to r0 */
	if (!r) { MOVI(0, to); return; }
	if (q.wide & BIT(r)) { ctx_load(C_HI + r * 4, to); return; }
	if (q.konst & BIT(r)) { MOVI((s32)kval[r] < 0 ? -1 : 0, to); return; }
	sign(use(r, to), to); t_reg = -1;
}
static void hi_done(int r, int h) { ctx_store(h, C_HI + r * 4); q.wide |= BIT(r); }

/* ---- leaving: everything goes to memory */
static const State *fs;                             /* the state that is written back */
static void mac_store(void) {
	if (q.mac == 4) {
		E(0x021A); ctx_store(2, C_MISC); E(0x020A); ctx_store(2, C_MISC + 8); SHLL(2); SUBC(2, 2); ctx_store(2, C_MISC + 4); ctx_store(2, C_MISC + 12);
		q.mac = 0; t_reg = -1; return;
	}
	if (q.mac != 2) return;
	E(0x021A); ctx_store(2, C_MISC); SHLL(2); SUBC(2, 2); ctx_store(2, C_MISC + 8);
	E(0x020A); ctx_store(2, C_MISC + 4); SHLL(2); SUBC(2, 2); ctx_store(2, C_MISC + 12);
	q.mac = 1; t_reg = -1;
}
static void fp_addr(int off); static int fmem(int r), fr1(void);
static void fp_store(u32 set) {                     /* the single values that are only in registers */
	u32 m = q.fdirty & set; if (!m) return;
	if (!fr1()) {                              /* backwards, with a register that goes along, where this is shorter. f15 and f16 are not neighbours in memory */
		int n = bits_in(m), more = 0, last = -1; EACH_DOWN(i, m) { int d = last < 0 ? -999 : fmem(i) + 4 - fmem(last); more += d < -128 ? 2 : d != 0; last = i; }
		if (more < n) {
			last = -1; base_reg = -1;
			EACH_DOWN(i, m) {
				int d = last < 0 ? -999 : fmem(i) + 4 - fmem(last);
				if (d < -128) { MOV(13, 1); ADDI(fmem(i) - 64, 1); E(0xF00A | 1 << 8 | fhost[i] << 4); }
				else { if (d) ADDI(d, 1); E(0xF00B | 1 << 8 | fhost[i] << 4); }
				last = i;
			}
			m = 0;
		}
	}
	EACH(i, m) {
		fp_addr(fmem(i)); E(0xF007 | 13 << 8 | fhost[i] << 4);
	}
	q.fdirty &= ~set;
}
static void write_back(u32 set) {
	u32 m = q.dirty & set & ~1u;
	EACH(i, m) {
		if (q.in & BIT(i)) ctx_store(host[i], i * 4); else if (q.konst & BIT(i)) { constant(kval[i], 2); ctx_store(2, i * 4); }
	}
	q.dirty &= ~set;
}
static void flush(void) { write_back(~0u); mac_store(); fp_store(~0u); }

/* the end of the block's work: upper halves. ret: a function returns, or is called: scratch registers do not count */
enum { K_PLAIN, K_CALL, K_RETURN };
static void check_wide(u32 m) {                     /* narrow mode: r2 becomes something else than 0 if one of them needs 64 bits */
	int first = 1, zero = 0;                        /* zero: r1 is 0 */
	EACH(i, m & ~1u) {
		ctx_load(C_HI + i * 4, 0);
		if (q.in & BIT(i) && host[i] >= 0) { if (!zero) MOVI(0, 1); CMPGT(host[i], 1); NEGC(0, 0); }    /* 0 - upper half - (lower half < 0) */
		else { ctx_load(i * 4, 1); SHLL(1); MOVI(0, 1); ADDC(1, 0); }       /* offsets of the lower halves do not need r0 */
		if (first) MOV(0, 2); else OR(0, 2);
		first = 0; zero = 1;
	}
}
static u32 exit_wide;
/* everything in memory and jump to pc; pc -1: to r0's address, already loaded into memory at C_NPC */
static void leave_code(u32 pc, int how, int kind);

static void cycles_off(int c) { while (c > 0) { int k = c > 120 ? 120 : c; ADDI(-k, 12); c -= k; } }

static void align4(void) { if ((uintptr_t)o & 2) NOP(); }
static void word(u32 v) { o[0] = (u16)v; o[1] = (u16)(v >> 16); o += 2; }

void jit_widen(u32 narrow) {                        /* called from an exit: these upper halves are signs, the others are in memory */
	for (int i = 1; i < 32; i++) if (narrow & BIT(i)) cpu.hi[i] = (u32)((s32)cpu.lo[i] >> 31);
	cpu.wide = 1; jit_table_set(); jit_stats.wide++;
}
static void call_c(void *f) { constant((u32)(uintptr_t)f, 2); constant((u32)(uintptr_t)jit_call, 0); E(0x400B); NOP(); }
static void flush_lits(void) {
	align4();
	/* equal ones once */
	static u32 *place[128];
	for (int i = 0; i < nlit; i++) {
		place[i] = NULL;
		for (int k = 0; k < i; k++) if (lit[k].v == lit[i].v) { place[i] = place[k]; break; }
		if (!place[i]) { place[i] = (u32 *)o; word(lit[i].v); }
		u32 d = ((uintptr_t)place[i] - (((uintptr_t)lit[i].at + 4) & ~3u)) >> 2;
		*lit[i].at |= d;
	}
	nlit = 0;
}
#define SITE_PAD 0xDEAD                             /* between the jump and its two words, where they would not lie even. Nobody gets there */
static void jump_code(u32 pc, int cycles) {         /* a jump that can be joined; r0, r1, r2 are free */
	if (cycles > 0 && cycles <= 120) { ADDI(-cycles, 12); E(0xD000 | 1); E(0x402B); NOP(); if ((uintptr_t)o & 2) E(SITE_PAD); }     /* mov.l site,r0; jmp @r0 */
	else { cycles_off(cycles); align4(); E(0xD000 | 1); E(0x402B); NOP(); NOP(); }
	u32 *site = (u32 *)o; o += 4; site[0] = (u32)(uintptr_t)o; site[1] = pc;
	E(0xD000 | 2); E(0xD200 | 1); E(0x422B); NOP(); /* not joined: r0 = site, to jit_unlinked */
	word((u32)(uintptr_t)jit_unlinked); word((u32)(uintptr_t)site);
}
/* the first two instructions of such a jump: to a place nearby it takes only bra, and the time is counted behind it */
static u16 *site_code(u32 *site) { u16 *s = (u16 *)site; return s[-1] == SITE_PAD ? s - 5 : s - 4; }
static void site_near(u32 *site, const u16 *to) {
	u16 *c = site_code(site); int d = (int)(to - c) - 2; if (d < -2048 || d > 2047) return;
	c[1] = c[0] == 0xD001 ? 0x0009 : c[0]; c[0] = 0xA000 | (d & 0xFFF); jit_flush_icache(c, 4);
}
static void site_far(u32 *site) {
	u16 *c = site_code(site); if (c[0] >> 12 != 0xA) return;
	if (c[1] == 0x0009) { c[0] = 0xD001; c[1] = 0x402B; } else { c[0] = c[1]; c[1] = 0xD001; } jit_flush_icache(c, 4);
}
#define SITE_ALONE(site) (u32)(uintptr_t)((site) + 2)
static void load_near(const u32 *from, int n) { u32 d = (u32)((uintptr_t)from - (((uintptr_t)o + 4) & ~(uintptr_t)3)) >> 2; E(0xD000 | n << 8 | d); }
/* a jump to r0, for returns and the like: seven of ten go where the last one went. The place that is remembered lies behind the
 * code: where the translated code is, for which address, what to do if it is another one, and how often that has happened */
static void jump_back_code(int cycles) {
	if (cycles > 120) { cycles_off(cycles); cycles = 0; }
	u16 slot = cycles ? 0x7C00 | (-cycles & 255) : 9; u32 *site = (u32 *)(((uintptr_t)(o + 10) + 2) & ~(uintptr_t)3);
	load_near(site + 1, 2); load_near(site + 0, 1); E(0x3200); E(0x8B01); E(0x412B); E(slot);
	load_near(site + 2, 2); load_near(site + 4, 1); E(0x422B); E(slot); align4();
	word(0); word(1); word((u32)(uintptr_t)jit_back); word(0); word((u32)(uintptr_t)site);
}
static void go_to(void *f) { constant((u32)(uintptr_t)f, 2); E(0x422B); NOP(); }
extern u32 jit_scratch; static u32 dead_at(int kind);
/* a call or a return inside of a block: what nobody asks for behind it need not have 64 bits either, and LO, HI are gone */
static void crossed(int kind) {
#ifndef CHECK
	if (!wide_mode) q.wide &= ~dead_at(kind);
	if (kind == K_RETURN) q.fdirty &= ~jit_scratch;
#endif
	if (q.mac == 2 || q.mac == 4) q.mac = 1;
}
static u32 dead_at(int kind) { return kind == K_RETURN ? 0x0300FFF2u : kind == K_CALL ? 0x0300FF0Eu : 0; }
/* What does nobody read any more, from there on? Looked for in the program itself, a little way ahead: registers that get something
 * new on every way before they are read. LO and HI do not outlive a call, nor do the scratch registers of the FPU a return */
static u32 build_pc; static int build_pages;            /* what is made is from there; and from other pages, too */
#define OTHER_PAGE(pc) do { if (((pc) ^ build_pc) >> 12) build_pages = 1; } while (0)
static int is_code(u32 pc); static u32 code_place(u32 pc), code_at(u32 pc); static u32 reads(u32 op), writes(u32 op), freads(u32 op), fwrites(u32 op);
/* After a division: when it was by zero, a likely jump to what comes next anyway, with a break behind it. It never happens, so the
 * interpreter can do it then, and the block goes on */
static int checks(u32 op, u32 slot) { return op >> 26 >= 20 && op >> 26 < 24 && (slot & 0xFC00003F) == 13; }
typedef struct { u32 i, f, m; } Sets;
u32 jit_scratch = 0x000F0FF0;                       /* f4-f11, f16-f19: a function does not return anything in them. Random programs do */
static u32 look_at, look_seen[LOOK]; static int looked;      /* that program, a bit for a word: when it changes the block is not right any more */
static int ahead(u32 pc) {
	u32 a = code_place(pc) >> 2; if (!looked) { looked = 1; look_at = a > 32 ? a - 32 : 0; memset(look_seen, 0, sizeof look_seen); }
	a -= look_at; if (a >= LOOK * 32) return 0; look_seen[a >> 5] |= 1u << (a & 31); return 1;
}
/* what an instruction reads and writes, for those that were seen before: the same ones are asked for again and again */
typedef struct { u32 op, r, w, fr, fw; u8 kind, k, is; } Known; enum { N_PLAIN, N_END, N_READS_MAC, N_WRITES_MAC, N_OTHER };
static Known known_ops[1024]; static int known_fr = -1; static int fr1(void), kind_of_(u32 op), is_double(u32 op), is_fpu(u32 op), is_access(u32 op); static u32 reads_(u32 op), writes_(u32 op);
static SMALL const Known *know(u32 op, Known *k) {
	if (known_fr != fr1()) { known_fr = fr1(); memset(known_ops, 0, sizeof known_ops); }
	int c = op >> 26, f = op & 63, rt = op >> 16 & 31; k->op = op; k->r = reads_(op); k->w = writes_(op); k->fr = freads(op); k->fw = fwrites(op); k->k = kind_of_(op);
	k->is = (c == 32 || c == 36 || c == 40 ? 1 : c == 33 || c == 37 || c == 41 ? 2 : c == 35 || c == 43 || c == 49 || c == 57 || c == 55 || c == 63 || c == 53 || c == 61 ? 3 : 0) | (is_fpu(op) ? I_FPU : 0) | (is_double(op) ? I_DOUBLE : 0) | (is_access(op) ? I_ACCESS : 0);
	k->kind = c == 16 || c == 18 || (c == 0 && (f == 12 || f == 13)) || (c == 1 && rt >= 4 && rt < 16) ? N_END : c == 0 && f >= 16 && f < 20 ? N_READS_MAC : c == 0 && f >= 24 && f < 32 ? N_WRITES_MAC
		: (c == 0 && (f == 8 || f == 9)) || (c >= 1 && c < 8) || (c >= 20 && c < 24) || (c == 17 && (op >> 21 & 31) == 8) ? N_OTHER : N_PLAIN;
	return k;
}
/* What does not matter for that is taken out: distances of shifts, numbers, addresses. So most of them are found again */
#define NO_NUMBER 0xFFFF0000
static const u32 matters[64] = { 0xFFFFF83F, NO_NUMBER, 0xFC000000, 0xFC000000, [4 ... 15] = NO_NUMBER, [16 ... 19] = ~0u, [20 ... 63] = NO_NUMBER };
static inline const Known *known_op(u32 op) { op &= matters[op >> 26]; Known *k = &known_ops[op * 0x9E3779B1u >> 22]; return k->op == op ? k : know(op, k); }
static u32 reads(u32 op) { return known_op(op)->r; }
static u32 writes(u32 op) { return known_op(op)->w; }
static int kind_of(u32 op) { return known_op(op)->k; }
static Sets dead_from_(u32 pc, Sets want, u32 known) {       /* known: the first instruction does not need these */
	struct { u32 pc; Sets k; } todo[12], seen[12]; int n = 1, ns = 0, budget = 24; Sets live = { ~want.i, ~want.f, ~want.m }, none = { 0, 0, 0 };
	todo[0].pc = pc; u32 page = ~0u, frame = 0; todo[0].k = none;
	while (n) {
		Sets k = todo[--n].k; pc = todo[n].pc; int slot = 0; u32 to = 0; int both = 0, link = 0;
		for (;; pc += 4) {
			if (!~live.i && !~live.f && !~live.m) return none;
			if (budget-- <= 0) goto end;
			if (pc >> 12 != page) { if (!is_code(pc)) goto end; page = pc >> 12; frame = code_place(pc) >> 12 << 12; }
			u32 place = frame | (pc & 4095), a = (place >> 2) - look_at; if (place + 8 >= rdram_size) goto end;
			if (looked && a < LOOK * 32) look_seen[a >> 5] |= 1u << (a & 31); else if (!ahead(pc)) goto end;
			OTHER_PAGE(pc);
			u32 op = RAM32(place); int c = op >> 26, f = op & 63, rt = op >> 16 & 31;
			const Known *w = known_op(op); int kind = w->kind; if (kind == N_END) goto end;
			live.i |= w->r & ~k.i & ~known; known = 0; live.f |= w->fr & ~k.f;
			if (kind == N_READS_MAC && !k.m) live.m = ~0u;
			if (kind == N_WRITES_MAC) k.m = ~0u;
			k.i |= w->w; k.f |= w->fw;
			if (slot) {                             /* the jump was before this one */
				if (link == 2) { k.m = ~0u; k.f |= jit_scratch; goto end; }
				if (link == 1) k.m = ~0u;
				int i = 0; while (i < ns && seen[i].pc != to) i++;
				if (i < ns) { live.i |= seen[i].k.i & ~k.i; live.f |= seen[i].k.f & ~k.f; live.m |= seen[i].k.m & ~k.m; }
				else { if (ns == 12 || n == 12) return none; seen[ns].pc = to; seen[ns++].k = k; todo[n].pc = to; todo[n++].k = k; }
				if (!both) break; slot = 0; continue;
			}
			if (kind != N_OTHER) continue;
			if (c == 0 && (f == 8 || f == 9)) { if (f == 9 || (op >> 21 & 31) != 31) goto end; slot = 1; link = 2; continue; }
			if (c == 2 || c == 3) { slot = 1; both = 0; link = c == 3; to = ((pc + 4) & 0xF0000000) | op << 6 >> 4; continue; }
			int likely = (c >= 20 && c < 24) || (c == 1 && rt & 2) || (c == 17 && (op >> 21 & 31) == 8 && rt & 2);
			if (c == 1 || (c >= 4 && c < 8) || likely || (c == 17 && (op >> 21 & 31) == 8)) {
				if ((c == 1 && rt >= 16) || (s16)op == -1) goto end;       /* a call; a program that waits for ever */
				slot = 1; link = 0; to = pc + 4 + ((s32)(s16)op << 2); both = !((c == 4 || c == 20) && (op >> 21 & 31) == (op >> 16 & 31));
				if (likely && both && checks(op, RAM32(place + 4)) && looked && a + 1 < LOOK * 32) { look_seen[(a + 1) >> 5] |= 1u << ((a + 1) & 31); pc += 4; slot = 0; continue; }
				if (likely && both) {               /* the slot belongs to one of the ways only */
					int i = 0; while (i < ns && seen[i].pc != pc + 8) i++;
					if (i < ns) { live.i |= seen[i].k.i & ~k.i; live.f |= seen[i].k.f & ~k.f; live.m |= seen[i].k.m & ~k.m; }
					else { if (ns == 12 || n == 12) return none; seen[ns].pc = pc + 8; seen[ns++].k = k; todo[n].pc = pc + 8; todo[n++].k = k; }
					both = 0;
				}
			}
		}
		continue;
		end: live.i |= ~k.i; live.f |= ~k.f; live.m |= ~k.m;
	}
	Sets d = { ~live.i, ~live.f, ~live.m }; return d;
}
static Sets dead_from(u32 pc, Sets want) { return dead_from_(pc, want, 0); }
static int mac_dead(u32 pc) {
#ifdef CHECK
	return 0;
#endif
	Sets w = { 0, 0, ~0u }; return dead_from(pc, w).m != 0;
}
static int owed;                                     /* cycles that are still to be counted */
static void leave_code(u32 pc, int how, int kind) {    /* with X_REG the time in owed stays owed, and register pc has the address; 0: C_HOLD has it */
	int cyc = owed; if (how != X_REG) owed = 0; if (how != X_JUMP && how != X_REG) { cycles_off(cyc); cyc = 0; }
	u32 gone = 0;
#ifndef CHECK
	if (how == X_JUMP || how == X_TIME) {
		Sets w = { (q.dirty | (wide_mode ? written : q.wide)) & ~1u, q.fdirty, q.mac == 2 || q.mac == 4 ? ~0u : 0 };
		if (w.i | w.f | w.m) { w = dead_from(pc, w); gone = w.i; q.dirty &= ~w.i; q.fdirty &= ~w.f; if (w.m) q.mac = 1; }
	}
	if (how == X_REG && kind == K_RETURN) q.fdirty &= ~jit_scratch;
#endif
	if (kind != K_PLAIN && (q.mac == 2 || q.mac == 4)) q.mac = 1;   /* LO and HI do not outlive a call */
	flush();
	if (wide_mode) {                                /* the upper halves of what was calculated with 32 bits */
		u32 m = written & ~q.wide & ~1u & ~gone;
		EACH(i, m) { ctx_load(i * 4, 2); SHLL(2); SUBC(2, 2); ctx_store(2, C_HI + i * 4); }
	} else {
		u32 m = q.wide & ~1u & ~dead_at(kind) & ~gone;
		if (m) {
			check_wide(m); TST(2, 2); u16 *b = o; E(0x8900);
			cycles_off(cyc); constant(~m, 4); call_c(jit_widen);
			if (how == X_REG) { ctx_load(pc ? (int)pc * 4 : C_HOLD, 0); go_to(jit_jump); }
			if (how == X_JUMP) { constant(pc, 0); go_to(jit_miss); }        /* not where the others go: it needs the other translation */
			int d = (int)(o - b) - 2; if (d > 127) FAR(); *b |= d;
		}
	}
	if (how == X_JUMP) jump_code(pc, cyc);
	else if (how == X_ABORT) go_to(jit_again);
	else if (how != X_REG) { constant(pc, 0); go_to(how == X_TIME ? jit_leave : jit_interp); }
}
static int out_far, out_cost;                       /* for room(): the farthest of them, seen from o at the time 0, and what they take together */
static void island(void) {
	if (nouts) {
	State keep = q; int kt = t_reg, kb = base_reg, kk = base_k; Base kept[8]; memcpy(kept, bases, sizeof kept);
	for (int i = 0; i < nouts; i++) {
		Out *x = &outs[i];
		int d = (int)(o - x->at) - 2; if (d > 127) FAR();
		*x->at |= d;
		q = x->s; t_reg = base_reg = -1; bases_gone(16);
		if (x->slot >= 0) { extern void translate(int i); translate(x->slot); }   /* the slot behind a "likely" jump */
		if (x->kind != X_TIME) owed = q.cycles;
		leave_code(x->pc, x->kind, K_PLAIN);
		if (nlit > 60) flush_lits();
	}
	q = keep; t_reg = kt; base_reg = kb; base_k = kk; memcpy(bases, kept, sizeof kept);
	}
	nouts = out_cost = 0; flush_lits();
}
static void room(int more) {                        /* before an instruction: are the islands still within reach? */
	int far = 0, n = 0;
	if (!wide_mode) { if (nouts) far = (int)(o - code_base) + out_far, n = out_cost; }
	else for (int i = 0; i < nouts; i++) { int k = (int)(o - outs[i].at) + n; if (k > far) far = k; n += outs[i].cost + 10 * bits_in(written); }
	int old = nlit ? (int)(o - lit[0].at) + n + nlit * 2 : 0;
	if (far + more > 118 || old + more > 420 || nlit > 80) { u16 *b = o; E(0xA000); NOP(); island(); *b |= ((int)(o - b) - 2) & 0xFFF; }
}
static void out(int if_t, u32 pc, int kind, int slot) {      /* leaves here if T is that */
	Out *x = &outs[nouts++]; x->at = o; x->s = q; x->pc = pc; x->kind = kind; x->slot = slot; x->cost = 30 + 6 * bits_in(q.dirty) + 3 * bits_in(q.fdirty) + (wide_mode ? 0 : 10 * bits_in(q.wide));
	int k = out_cost - (int)(o - code_base); if (nouts == 1 || k > out_far) out_far = k; out_cost += x->cost; E(if_t ? 0x8900 : 0x8B00);
}

/* ---- calls into C from the middle of a block */
static u32 saved_hosts(void) { u32 k = 0; for (int i = 1; i < 32; i++) if (host[i] >= 8) k |= BIT(i); return k; }
static u32 saved_fhosts(void) { u32 k = 0; for (int i = 0; i < 32; i++) if (fhost[i] >= 12) k |= BIT(i); return k; }
/* the interpreter does this one; the registers it reads are in memory, what it writes comes from there. 1: exception */
static u32 fail_pc;
static void slot_failed(void) { cpu.cop0[C0_EPC] = fail_pc - 4; cpu.cop0[C0_CAUSE] |= 0x80000000u; }
#ifdef HIST
static u32 code_at(u32);
u32 hist[3][4096]; static void note(int k, u32 pc) { if (!is_code(pc)) return; u32 op = code_at(pc), c = op >> 26; hist[k][c == 0 ? op & 63 : c == 16 ? 0x100 | (op >> 21 & 31) << 5 & 0x60 | (op >> 21 & 16 ? 0x80 | (op & 31) : op >> 11 & 31) : c == 17 ? 0x200 | (op >> 21 & 31) << 6 & 0x7C0 | (op & 63) : c == 47 ? 0x900 | (op >> 16 & 31) : 0xA00 | c]++; }
#else
#define note(k, pc)
#endif
int jit_one(u32 pc, u32 slot) {
	note(0, pc);
	s32 l = cpu.left; cpu.left = 0x10000000; u64 due = cpu.due; cpu.due = due - paced(l) + paced(0x10000000);
	cpu.pc = pc; cpu.npc = pc + 4; cpu_interpret(1); jit_stats.interp++;
	if (cpu.left == 0x10000000 - cpi) { cpu.left = l; cpu.due = due; }      /* otherwise an event was planned: both are right */
	if (cpu.pc == pc + 4) return 0;
	if (slot) { fail_pc = pc; slot_failed(); }
	return 1;
}
static u32 reads(u32 op), writes(u32 op), fwrites(u32 op), freads(u32 op);
/* the common ones without the interpreter. jit_mtc0, jit_cache: 1: the block must end here */
static void later(void);
u32 jit_eret(void) { later(); return cpu_eret(); }
u32 jit_mfc0(int r) {
#ifdef CHECK
	extern u32 io_count; io_count++;                /* the time may differ by one */
#endif
	return cpu_mfc0(r);
}
static int go_on_at(u32 pc) { cpu.pc = pc + 4; cpu.npc = pc + 8; return 1; }
int jit_mtc0(int r, u32 v, u32 pc) {
	u32 s = cpu.cop0[C0_STATUS], n = jit_stats.flushes;
	if (r == C0_STATUS && !((v ^ s) & (ST_CU1 | ST_FR))) {     /* interrupts are allowed: most of the time by far */
		cpu.cop0[C0_STATUS] = v & 0xFFF7FFFF; if ((v & 7) == 1 && v & cpu.cop0[C0_CAUSE] & 0xFF00) { cpu_soon(); return go_on_at(pc); }
		if (v & 1) cpu_no_message(); return cpu.left <= 0 ? go_on_at(pc) : 0;
	}
	cpu_mtc0(r, v); jit_table_set(); if (r == C0_STATUS && v & 1) cpu_no_message();
	return n != jit_stats.flushes || cpu.left <= 0 || (s ^ cpu.cop0[C0_STATUS]) & 0x24000000 ? go_on_at(pc) : 0;
}
static u32 deaths;
int jit_cache(u32 at, int op, u32 pc) { u32 n = deaths; cpu_cache(op, at); return n != deaths || mem_fault() ? go_on_at(pc) : 0; }
u32 jit_cfc1(int r) { return r == 31 ? (cpu.fcr31 & ~0x800000u) | (cpu.fcc ? 0x800000 : 0) : r ? 0 : 0xB00; }
void jit_ctc1(int r, u32 v) { if (r == 31) { cpu.fcr31 = v & 0x103FFFF; cpu.fcc = v >> 23 & 1; } }
u32 jit_lwl(u32 at, u32 old) { int s = (at & 3) * 8; u32 v = mem_read(at & ~3, 2); return s ? v << s | (old & ((1u << s) - 1)) : v; }
u32 jit_lwr(u32 at, u32 old) { int s = 24 - (at & 3) * 8; u32 v = mem_read(at & ~3, 2); return s ? v >> s | (old & ~(~0u >> s)) : v; }
void jit_swl(u32 at, u32 r) { int s = (at & 3) * 8; mem_write(at & ~3, s ? r >> s | (mem_read(at & ~3, 2) & ~(~0u >> s)) : r, 2); }
void jit_swr(u32 at, u32 r) { int s = 24 - (at & 3) * 8; mem_write(at & ~3, s ? r << s | (mem_read(at & ~3, 2) & ((1u << s) - 1)) : r, 2); }
void jit_part8(u32 op) {                            /* ldl, ldr, sdl, sdr: registers are in memory with both halves */
	int rt = op >> 16 & 31, c = op >> 26; u32 at = cpu.lo[op >> 21 & 31] + (s16)op, a = at & ~7; int s = (at & 7) * 8;
	if ((a & 0xC0000000) == 0x80000000 && (a & 0x1FFFFFFF) < rdram_size) {      /* without 64 bits at once: the SH-4 has to call something to shift those */
		u32 *m = &RAM32(a & 0x1FFFFFFF), from[2], *to; if (c < 40) { if (!rt) return; from[0] = m[0]; from[1] = m[1]; to = NULL; } else { from[0] = cpu.hi[rt]; from[1] = cpu.lo[rt]; to = m; }
		u32 h = to ? to[0] : cpu.hi[rt], l = to ? to[1] : cpu.lo[rt];
		if (c == 26 || c == 45) {                   /* to the left: the lower part stays */
			if (c == 45) s = 56 - s;
			if (s < 32) { h = s ? from[0] << s | from[1] >> (32 - s) : from[0]; l = from[1] << s | (l & ((1u << s) - 1)); } else { s -= 32; h = from[1] << s | (h & ((1u << s) - 1)); }
		} else {
			if (c == 27) s = 56 - s;
			if (s < 32) { l = s ? from[1] >> s | from[0] << (32 - s) : from[1]; h = from[0] >> s | (h & ~(~0u >> s)); } else { s -= 32; l = from[0] >> s | (l & ~(~0u >> s)); }
		}
		if (to) { to[0] = h; to[1] = l; } else { cpu.hi[rt] = h; cpu.lo[rt] = l; }
		return;
	}
	u64 m = (u64)mem_read(a, 2) << 32 | mem_read(a + 4, 2), v = (u64)cpu.hi[rt] << 32 | cpu.lo[rt];
	if (c & 1) s = 56 - s;
	switch (c) {
	case 26: m = m << s | (s ? v & ((1ull << s) - 1) : 0); break; case 27: m = m >> s | (s ? v & ~(~0ull >> s) : 0); break;
	case 44: m = v >> s | (s ? m & ~(~0ull >> s) : 0); break; default: m = v << s | (s ? m & ((1ull << s) - 1) : 0);
	}
	if (c < 40) { if (rt) { cpu.lo[rt] = (u32)m; cpu.hi[rt] = (u32)(m >> 32); } } else { mem_write(a, (u32)(m >> 32), 2); mem_write(a + 4, (u32)m, 2); }
}
/* eight bytes at any address: what ldl and ldr, or sdl and sdr, do together */
void jit_any8(u32 op) {
	const int rt = op >> 16 & 31; const u32 at = cpu.lo[op >> 21 & 31] + (s16)op, a = at & ~3u; const int s = (at & 3) * 8, r = 32 - s;
	const u32 p = (a & 0xC0000000) == 0x80000000 ? a & 0x1FFFFFFF : ~0u;
	if (p < rdram_size && rdram_size - p >= 12) {
		u32 *m = &RAM32(p);
		if (op >> 26 == 26) { if (!rt) return; if (!s) { cpu.hi[rt] = m[0]; cpu.lo[rt] = m[1]; } else { const u32 v = m[1]; cpu.hi[rt] = m[0] << s | v >> r; cpu.lo[rt] = v << s | m[2] >> r; } return; }
		const u32 h = cpu.hi[rt], l = cpu.lo[rt]; if (!s) { m[0] = h; m[1] = l; return; }
		const u32 k = ~0u >> s; m[0] = (m[0] & ~k) | h >> s; m[1] = h << r | l >> s; m[2] = (m[2] & k) | l << r; return;
	}
	jit_part8(op); jit_part8(((op | 1u << 26) & ~0xFFFFu) | ((op + 7) & 0xFFFF));
}
void jit_whole8(u32 op) {                           /* ld, sd at a device */
	int rt = op >> 16 & 31; u32 at = cpu.lo[op >> 21 & 31] + (s16)op;
	if (op >> 26 == 63) { mem_write(at, cpu.hi[rt], 2); mem_write(at + 4, cpu.lo[rt], 2); } else { u32 h = mem_read(at, 2), l = mem_read(at + 4, 2); if (rt) { cpu.hi[rt] = h; cpu.lo[rt] = l; } }
}
void jit_long8(u32 op) {                           /* dsllv, dsrlv, dsrav, dmfc1, dmtc1 */
	int rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31; u64 v = (u64)cpu.hi[rt] << 32 | cpu.lo[rt]; int n = cpu.lo[rs] & 63;
	if (op >> 26) {
		int k = cpu.cop0[C0_STATUS] & ST_FR ? rd : rd & 30;
		if (rs == 5) { memcpy(&FPR(cpu, k), &v, 8); return; }
		memcpy(&v, &FPR(cpu, k), 8); rd = rt;
	} else if ((op & 63) == 20) v <<= n; else if ((op & 63) == 22) v >>= n; else v = (u64)((s64)v >> n);
	if (rd) { cpu.lo[rd] = (u32)v; cpu.hi[rd] = (u32)(v >> 32); }
}
void jit_mul8(u32 op) {                            /* dmult, dmultu, ddiv, ddivu: the same as in cpu.c */
	int rs = op >> 21 & 31, rt = op >> 16 & 31; u32 al = cpu.lo[rs], ah = cpu.hi[rs], bl = cpu.lo[rt], bh = cpu.hi[rt]; u64 l, h;
	if (!(op & 2)) {
		u64 p = (u64)al * bl, q = (u64)ah * bl + (p >> 32), r = (u64)al * bh + (u32)q;
		l = r << 32 | (u32)p; h = (u64)ah * bh + (q >> 32) + (r >> 32);
		if (!(op & 1)) { if ((s32)ah < 0) h -= (u64)bh << 32 | bl; if ((s32)bh < 0) h -= (u64)ah << 32 | al; }
	} else if (op & 1 || !((ah | bh) >> 31)) {
		if (!(ah | bh) && bl) { l = al / bl; h = al - (u32)l * bl; }
		else { u64 a = (u64)ah << 32 | al, b = (u64)bh << 32 | bl; if (!b) l = -1, h = a; else l = a / b, h = a - l * b; }
	} else { s64 a = (s64)((u64)ah << 32 | al), b = (s64)((u64)bh << 32 | bl); if (!b) l = a < 0 ? 1 : -1, h = a; else if (b == -1) l = 0ull - (u64)a, h = 0; else l = a / b, h = a - (s64)l * b; }
	cpu.mlo = (u32)l; cpu.mlo_hi = (u32)(l >> 32); cpu.mhi = (u32)h; cpu.mhi_hi = (u32)(h >> 32);
}
static void q_abort(void) { t_reg = -1; out(0, 0, X_ABORT, -1); }
static int pair8;                                /* this one and its other half */
static SMALL void in_c(int i) {
	u32 op = ins[i].op, rd = ins[i].r, wr = ins[i].w;
	flush(); mac_store();
	u32 need = rd & ~q.wide & ~1u;
	for (int r = 1; r < 32; r++) if (need & BIT(r)) { hi_of(r, 2); ctx_store(2, C_HI + r * 4); }
	int whole8 = op >> 26 == 55 || op >> 26 == 63, part8 = !use_tlb && (whole8 || op >> 26 == 26 || op >> 26 == 27 || op >> 26 == 44 || op >> 26 == 45);
	int mul8 = !(op >> 26) && (op & 60) == 28;
	int long8 = !(op >> 26) ? (op & 63) == 20 || (op & 63) == 22 || (op & 63) == 23 : op >> 26 == 17 && ((op >> 21 & 31) == 1 || (op >> 21 & 31) == 5);
	if (long8) { constant(op, 4); call_c(jit_long8); part8 = 1; } else if (mul8) { constant(op, 4); call_c(jit_mul8); part8 = 1; } else if (part8) { constant(op, 4); call_c(whole8 ? (void *)jit_whole8 : pair8 ? (void *)jit_any8 : (void *)jit_part8); } else { constant(ins[i].pc, 4); MOVI(ins[i].slot, 5); call_c(jit_one); }
	q.in &= saved_hosts() & ~wr; q.konst &= ~wr; q.fin &= saved_fhosts() & ~fwrites(op); q.mac = 0; t_reg = base_reg = -1; bases_gone(8);
	int c = op >> 26, f = op & 63; q.wide &= ~wr;
	if (!(c == 34 || c == 38 || c == 16 || c == 10 || c == 11 || c == 48 || c == 56 || (c == 17 && (op >> 21 & 31) != 1) || (c == 0 && (f < 8 || f == 42 || f == 43)))) q.wide |= wr;
	q.dirty &= ~wr;
	if (part8) return;
	TST(0, 0); q_abort();
}

/* ---- which registers an instruction reads and writes */
static u32 reads_(u32 op) {
	u32 s = BIT(op >> 21 & 31), t = BIT(op >> 16 & 31);
	switch (op >> 26) {
	case 0: { int f = op & 63; if (f < 4 || f >= 56) return t; if (f == 8 || f == 9 || f == 17 || f == 19) return s; if (f == 16 || f == 18 || f == 12 || f == 13 || f == 15) return 0; return s | t; }
	case 1: case 6: case 7: case 22: case 23: return s; case 2: case 3: case 15: return 0; case 4: case 5: case 20: case 21: return s | t;
	case 16: return (op >> 21 & 31) >= 4 && !(op & 1 << 25) ? t : 0; case 17: { int k = op >> 21 & 31; return k >= 4 && k < 8 ? t : 0; }
	case 26: case 27: case 34: case 38: return s | t;
	case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 56: case 60: case 63: return s | t;
	default: return s;
	}
}
static u32 writes_(u32 op) {
	u32 t = BIT(op >> 16 & 31), d = BIT(op >> 11 & 31), r = 0;
	switch (op >> 26) {
	case 0: { int f = op & 63; r = f == 8 || f == 12 || f == 13 || f == 15 || f == 17 || f == 19 || (f >= 24 && f < 32) || (f >= 48 && f < 56) ? 0 : d; break; }
	case 1: r = op & 1 << 20 ? BIT(31) : 0; break; case 3: r = BIT(31); break;
	case 2: case 4: case 5: case 6: case 7: case 20: case 21: case 22: case 23: r = 0; break;
	case 16: r = (op >> 21 & 31) < 4 ? t : 0; break; case 17: r = (op >> 21 & 31) < 4 ? t : 0; break;
	case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47: case 49: case 53: case 57: case 61: case 63: case 18: r = 0; break;
	default: r = t;
	}
	return r & ~1u;
}
/* registers of the FPU, as numbers of single values; doubles come as both of their halves */
static int fr1(void) { return cpu.cop0[C0_STATUS] >> 26 & 1; }
static u32 dbl(int r) { return fr1() ? BIT(r) : BIT(r & 30) | BIT(r | 1); }
static u32 freads(u32 op) {
	int k = op >> 26, ft = op >> 16 & 31, f = op >> 11 & 31;
	if (k == 57) return BIT(ft); if (k == 61) return dbl(ft); if (k != 17) return 0;
	switch (op >> 21 & 31) { case 0: return BIT(f); case 1: return dbl(f); case 16: return BIT(f) | ((op & 63) < 4 || (op & 63) >= 48 ? BIT(ft) : 0); case 20: return BIT(f); case 17: return dbl(f) | ((op & 63) < 4 || (op & 63) >= 48 ? dbl(ft) : 0); case 21: return dbl(f); }
	return 0;
}
static u32 fwrites(u32 op) {
	int k = op >> 26, ft = op >> 16 & 31, f = op >> 11 & 31, d = op >> 6 & 31, n = op & 63;
	if (k == 49) return BIT(ft); if (k == 53) return dbl(ft); if (k != 17) return 0;
	switch (op >> 21 & 31) {
	case 4: return BIT(f); case 5: return dbl(f);
	case 16: return n >= 48 ? 0 : n == 33 || n == 37 || (n >= 8 && n < 12) ? dbl(d) : BIT(d);
	case 17: return n >= 48 ? 0 : n == 32 || n == 36 || (n >= 12 && n < 16) ? BIT(d) : dbl(d);
	case 20: case 21: return n == 33 ? dbl(d) : BIT(d);
	}
	return 0;
}
static int is_double(u32 op) {                      /* does it use registers with 64 bits? */
	int k = op >> 26, s = op >> 21 & 31, n = op & 63;
	return k == 53 || k == 61 || (k == 17 && (s == 1 || s == 5 || s == 17 || s == 21 || (s == 16 && (n == 33 || n == 37 || (n >= 8 && n < 12))) || (s == 20 && n == 33)));
}

/* ---- the FPU */
static int f_at(int r) { return r & 1 ? C_ODD + (r >> 1) * 8 : (r < 16 ? -64 : 64) + r * 4; }        /* seen from r14, like everything in memory */
static void fp_addr(int off) { off -= 64; if (off >= -128 && off < 128) MOVI(off, 0); else { MOVI(off >> 2, 0); E(0x4008); } }        /* r0: seen from r13 */
static int fmem(int r) { return fr1() ? f_at(r) : f_at(r & 30) + (r & 1) * 4; }                /* where a single value is in memory */
static int fuse(int r, int tmp) {
	int h = fhost[r];
	if (h >= 0) { if (!(q.fin & BIT(r))) { fp_addr(fmem(r)); E(0xF006 | h << 8 | 13 << 4); q.fin |= BIT(r); } return h; }
	fp_addr(fmem(r)); E(0xF006 | tmp << 8 | 13 << 4); return tmp;
}
static int fdef(int r, int tmp) { return fhost[r] >= 0 ? fhost[r] : tmp; }
static void fdone(int r, int h) { if (fhost[r] >= 0) { q.fin |= BIT(r); q.fdirty |= BIT(r); } else { fp_addr(fmem(r)); E(0xF007 | 13 << 8 | h << 4); } }

/* ---- memory */
static int is_slow(u32 pc) { pc = code_place(pc); u8 b = 1 << (pc >> 2 & 7); return slow_at[pc >> 5 & 8191] & b; }
extern int fault_code; extern u32 fault_vector;
static int failed; int jit_failed(u32 pc, int slot) { failed = 0; cpu_exception(fault_code, pc, slot, fault_vector); return 1; }
u32 jit_load(u32 at, int size) {
	const struct mem_seen *m = &mem_seen[MEM_SEEN(at)];
	if (m->read == MEM_TAG(at)) { failed = 0; at = m->frame | (at & 4095); return size == 2 ? RAM32(at & ~3u) : size ? RAM16(at & ~1u) : RAM8(at); }
	u32 v = mem_read(at, size); failed = mem_fault(); return v; }
/* four bytes at any address: what lwl and lwr, or swl and swr, do together */
u32 jit_load_any(u32 at) {
	const int s = (at & 3) * 8; u32 v = jit_load(at & ~3u, 2); if (!s || failed) return v;
	u32 w = jit_load((at & ~3u) + 4, 2); return v << s | w >> (32 - s);
}
void jit_store_any(u32 at, u32 v) {                 /* a page that is not there is noticed before the other half is written */
	const int s = (at & 3) * 8; if (!s) { mem_write(at, v, 2); failed = mem_fault(); return; } at &= ~3u;
	u32 a = mem_read(at, 2); failed = mem_fault(); if (failed) return; u32 b = mem_read(at + 4, 2); failed = mem_fault(); if (failed) return;
	mem_write(at + 4, v << (32 - s) | (b & ~0u >> s), 2); failed = mem_fault(); if (failed) return;
	mem_write(at, v >> s | (a & ~(~0u >> s)), 2); failed = mem_fault();
}
void jit_store(u32 at, u32 v, int size) { mem_write(at, v, size); failed = mem_fault(); }
/* the same for a double in two registers of the FPU, the lower half first */
void jit_load_two(u32 at, u32 *to) {
	const struct mem_seen *m = &mem_seen[MEM_SEEN(at)]; u32 h;
	if (m->read == MEM_TAG(at)) { failed = 0; const u32 *p = &RAM32(m->frame | (at & 4088)); h = p[0]; to[0] = p[1]; to[1] = h; return; }
	h = mem_read(at & ~7u, 2); failed = mem_fault(); if (failed) return; u32 l = mem_read((at & ~7u) + 4, 2); failed = mem_fault(); if (!failed) to[0] = l, to[1] = h; }
void jit_store_two(u32 at, const u32 *from) { mem_write(at & ~7u, from[1], 2); failed = mem_fault(); if (!failed) { mem_write((at & ~7u) + 4, from[0], 2); failed = mem_fault(); } }
static void check_failed(int i) {                   /* only where addresses are translated. r0 stays */
	if (!use_tlb) return;
	constant((u32)(uintptr_t)&failed, 2); E(0x6002 | 2 << 8 | 2 << 4); TST(2, 2); u16 *b = o; E(0x8900);
	State keep = q; flush(); q = keep; constant(ins[i].pc, 4); MOVI(ins[i].slot, 5); call_c(jit_failed);
	/* everything is in memory now: the exit only has to see to the upper halves */
	State s2 = q; s2.dirty = s2.fdirty = 0; if (s2.mac == 2) s2.mac = 1; q = s2; TST(0, 0); q_abort(); q = keep;
	*b |= (int)(o - b) - 2; t_reg = -1;
}
static int mem_const(int rs, s32 imm, u32 *at) { if (rs && !(q.konst & BIT(rs))) return 0; *at = v_const(rs) + imm; return 1; }
static int in_ram(u32 a) { return ((a & 0xC0000000) == 0x80000000 && (a & 0x1FFFFFFF) < rdram_size) || mem_direct(a) || mem_fixed(a) != ~0u; }
/* where a fixed address is on this machine. What the TLB has put somewhere is used where the MMU has it: that can change */
static u32 place_of(u32 at) { if (at < 0x80000000) return (u32)(uintptr_t)rdram + mem_fixed(at); return at >= 0xC0000000 ? at + ((u32)J_SHIFT << 24) : (u32)(uintptr_t)rdram + (at & 0x7FFFFF); }
/* register for the address of an access of 4 bytes: r1 and a distance, or -1 with r0 seen from r3 */
/* which registers are multiples of 4 before each instruction: those that words were read by, and what was made from them */
static u32 even_at[MOST + 4];                       /* only asked for accesses to bytes and halves, only made when there are some */
static void find_even(void) {
	u32 e = BIT(0) | BIT(29);
	for (int i = 0; i < nins; i++) {
		if (ins[i].join) for (int k = 0; k < i; k++) if (ins[k].skip == i) e &= even_at[k] & ~ins[k + 1].w;
		even_at[i] = e; u32 op = ins[i].op, w = ins[i].w; int c = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31, f = op & 63, sa = op >> 6 & 31, imm = (s16)op, good = 0;
		if ((ins[i].is & I_SIZE) == 3 && !(imm & 3)) e |= BIT(rs);
		if (c == 9 || c == 8) good = e & BIT(rs) && !(imm & 3); else if (c == 13) good = e & BIT(rs) && !(op & 3); else if (c == 12) good = !(op & 3); else if (c == 15) good = 1;
		else if (c == 0 && (f == 33 || f == 32 || f == 35 || f == 34 || f == 37)) good = e & BIT(rs) && e & BIT(rt); else if (c == 0 && !f) good = sa >= 2 || e & BIT(rt);
		e = (good ? e | w : e & ~w) | BIT(0) | BIT(29);
		if (i && (ins[i - 1].op >> 28 == 5 || (ins[i - 1].op >> 26 == 1 && ins[i - 1].op >> 17 & 1) || (ins[i - 1].op >> 21 == 0x228 && ins[i - 1].op >> 17 & 1))) e &= even_at[i];       /* perhaps it was not done */
	}
}
static const u8 flips[3] = { 3, 2, 0 }, reaches[3] = { 15, 30, 60 };
/* a register that points near there: its distance to it is at least lo and at most hi, and a multiple of step. 0: none */
static s32 near_k; static int near_h;
static int near_have(int rs, s32 at, int lo, int hi, int step) {
	if (base_reg == rs && at - base_k >= lo && at - base_k <= hi && !((at - base_k) & (step - 1))) { near_k = at - base_k; return near_h = 1; }
	for (int i = 0; i < nbases; i++) { s32 d = at - bases[i].k; if (bases[i].reg == rs && d >= lo && d <= hi && !(d & (step - 1))) { near_k = d; return near_h = bases[i].h; } }
	return 0;
}
/* a place that near_h points to, for this access and those that follow nearby: its distance, or -1 */
static int near(int i, int rs, s32 imm, int size) {
	if (size < 2 && !(even_at[i] & BIT(rs))) return -1;
	s32 at = imm ^ flips[size];
	if (near_have(rs, at, 0, reaches[size], 1 << size)) return near_k;
	/* are there more accesses like this? */
	s32 lo = size == 2 ? imm : imm & ~3, least = at - reaches[size]; int more = 0;
	for (int k = i + 1; k < nins && k < i + 24; k++) {
		u32 op = ins[k].op; int z = (ins[k].is & I_SIZE) - 1;
		if (z >= 0 && (int)(op >> 21 & 31) == rs && (z == 2 || (even_at[k] & BIT(rs) && !(lo & 3)))) {
			s32 m = (s16)op, l = z == 2 ? m : m & ~3, need = (z == 2 ? m : m ^ flips[z]) - reaches[z]; if (l > lo) l = lo; if (need < least) need = least; if (need <= l && !((m - lo) & 3 && z == 2)) { lo = l; least = need; more++; }
		}
		if (ins[k].w & BIT(rs)) break;
	}
	if (!more) return -1;
	int w = -1; for (int k = 0; k < nbases && w < 0; k++) if (bases[k].reg < 0) w = k;
	if (w < 0 && nbases && base_reg >= 0) w = base_turn++ % nbases;
	const int to = near_h = w < 0 ? 1 : bases[w].h; int h = use(rs, to);
	if (h != to) MOV(h, to);
	if (lo >= -128 && lo < 128) { if (lo) ADDI(lo, to); } else { constant(lo, 0); ADD(0, to); }
	ADD(3, to); if (w < 0) base_reg = rs, base_k = lo; else bases[w].reg = rs, bases[w].k = lo;
	return at - lo;
}
static int here_even(int rs) { return even_at[now_at] >> rs & 1; }
static void addr0(int rs, s32 imm, int flip) {      /* r0 = the address in the N64, for bytes and halves turned */
	int h = use(rs, 0); if (flip && here_even(rs)) { imm ^= flip; flip = 0; }
	if (imm >= -128 && imm < 128) { if (h) MOV(h, 0); if (imm) ADDI(imm, 0); }
	else if (h) { constant(imm, 0); ADD(h, 0); } else { constant(imm, 2); ADD(2, 0); }
	if (flip) XORI0(flip);
}
static void after_call(void) { q.in &= saved_hosts(); q.fin &= saved_fhosts(); if (q.mac) q.mac = 3; t_reg = base_reg = -1; bases_gone(8); }
static void call_args(int rs, s32 imm) {            /* r4 = address; everything is in memory, or safe */
	u32 at; if (mem_const(rs, imm, &at)) { constant(at, 4); return; }
	int h = use(rs, 4); if (h != 4) MOV(h, 4);
	if (imm >= -128 && imm < 128) { if (imm) ADDI(imm, 4); } else { constant(imm, 0); ADD(0, 4); }
}
static u32 low_hosts(void) { u32 k = 0; for (int i = 1; i < 32; i++) if (host[i] >= 0 && host[i] < 8) k |= BIT(i); return k; }
static u32 low_fhosts(void) { u32 k = 0; for (int i = 0; i < 32; i++) if (fhost[i] >= 0 && fhost[i] < 12) k |= BIT(i); return k; }
static void save_low(void) { write_back(low_hosts()); fp_store(low_fhosts()); mac_store(); }

/* Where addresses are translated: does this register point to 0x80000000 and above? If not the interpreter does the access,
 * and says that it has to be a call the next time */
static void ask_direct(int rs, u32 pc) { int h = use(rs, 0); CMPPZ(h); t_reg = -1; out(1, pc, X_INTERP, -1); q.direct |= BIT(rs); }
static int is_access(u32 op) { int c = op >> 26; return (c >= 32 && c < 47 && c != 44 && c != 45) || c == 49 || c == 57 || c == 53 || c == 61 || c == 55 || c == 63; }
static int slow_access(int i, int rs, s32 imm) {    /* does this one go through C? */
	u32 at; if (mem_const(rs, imm, &at)) return !in_ram(at);
	if (is_slow(ins[i].pc)) return 1;
	if (!use_tlb || rs == 29 || q.direct & BIT(rs)) return 0;
	if (ins[i].slot) return 1;
	q.cycles -= cpi; ask_direct(rs, ins[i].pc); q.cycles += cpi; return 0;
}
/* Addresses that are not always in memory: the TLB, or a device now and then. This way needs only r0 to r2: all others stay where they are (jit_asm.S). The address comes in r0,
 * what is stored in r2, what was read is in r0 */
static int quick_way(int rs, s32 imm) { u32 at; return !mem_const(rs, imm, &at) || (use_tlb && (at < 0x80000000 || at >= 0xC0000000)); }
static void quick_call(int i, int rs, s32 imm, int size, int put) {
	static u8 *const way[6] = { jit_get8, jit_get16, jit_get32, jit_put8, jit_put16, jit_put32 }; u32 at; base_reg = -1;
	if (mem_const(rs, imm, &at)) constant(at, 0);
	else if (imm >= -128 && imm < 128) { int b = use(rs, 0); if (b) MOV(b, 0); if (imm) ADDI(imm, 0); }
	else { int b = use(rs, 1); constant(imm, 0); ADD(b, 0); }
	constant((u32)(uintptr_t)way[size + put * 3], 1); E(0x410B); NOP(); t_reg = base_reg = -1; check_failed(i);
}
static void load(int i, int rt, int rs, s32 imm, int size, int is_signed) {      /* 1, 2, 4 bytes into a general register */
	static const u8 flip[3] = { 3, 2, 0 };
	if (slow_access(i, rs, imm)) {
		if (quick_way(rs, imm)) quick_call(i, rs, imm, size, 0);
		else { save_low(); call_args(rs, imm); MOVI(size, 5); constant((u32)(uintptr_t)jit_quick, 0); E(0x400B); NOP(); after_call(); check_failed(i); }
		if (!rt) return; int d = def(rt, 0);
		if (size == 0) is_signed ? EXTSB(0, d) : EXTUB(0, d); else if (size == 1) is_signed ? EXTSW(0, d) : EXTUW(0, d); else if (d) MOV(0, d);
		done(rt, d); return;
	}
	u32 at; int d = rt ? def(rt, 2) : 2;
	if (mem_const(rs, imm, &at)) { constant((place_of(at) & ~((1u << size) - 1)) ^ flip[size], 0); E(0x6000 | d << 8 | size); }
	else {
		int k = near(i, rs, imm, size);
		if (k >= 0) { if (size == 2) LDL(k, near_h, d); else { E((size ? 0x8500 : 0x8400) | near_h << 4 | k >> size); if (is_signed) size ? EXTSW(0, d) : EXTSB(0, d); else size ? EXTUW(0, d) : EXTUB(0, d); if (rt) done(rt, d); return; } } else { addr0(rs, imm, flip[size]); E(0x000C | size | d << 8 | 3 << 4); }
	}
	if (!is_signed && size < 2) size ? EXTUW(d, d) : EXTUB(d, d);
	if (rt) done(rt, d);
}
static void store(int i, int rt, int rs, s32 imm, int size) {
	static const u8 flip[3] = { 3, 2, 0 }; u32 at;
	if (slow_access(i, rs, imm)) {
		if (quick_way(rs, imm)) { int h = use(rt, 2); if (h != 2) MOV(h, 2); quick_call(i, rs, imm, size, 1); return; }
		save_low(); int c = mem_const(rs, imm, &at), h = use(rt, 2), b = c ? -1 : use(rs, 0);
		if (h != 4) { if (!c && b != 4) MOV(b, 4); if (h != 5) MOV(h, 5); }
		else { if (b == 5) { MOV(b, 0); b = 0; } MOV(h, 5); if (!c) MOV(b, 4); }
		if (c) constant(at, 4); else if (imm >= -128 && imm < 128) { if (imm) ADDI(imm, 4); } else { constant(imm, 0); ADD(0, 4); }
		MOVI(size, 6); call_c(jit_store); after_call(); check_failed(i); return;
	}
	if (mem_const(rs, imm, &at)) { int h = use(rt, 2); constant((place_of(at) & ~((1u << size) - 1)) ^ flip[size], 0); E(0x2000 | h << 4 | size); return; }
	int k = near(i, rs, imm, size), h = use(rt, size == 2 ? 2 : 0);
	if (k >= 0) { if (size == 2) STL(h, k, near_h); else { if (h) MOV(h, 0); E((size ? 0x8100 : 0x8000) | near_h << 4 | k >> size); } return; }
	if (!h) { MOV(0, 2); h = 2; }
	if (h == 2 && (imm < -128 || imm >= 128) && host[rs] < 0) { /* both need a register: the address first */ addr0(rs, imm, flip[size]); h = use(rt, 2); }
	else addr0(rs, imm, flip[size]);
	E(0x0004 | size | 3 << 8 | h << 4);
}

/* Four bytes at any address are two instructions, lwl and lwr or swl and swr, perhaps with others in between. Does the other half of
 * instruction i follow, and is it all the same when the first one does everything? Returns it, or 0. Should the block be left between
 * them, then the second half is only done once more */
static SMALL int other_half(int i) {
	const u32 op = ins[i].op; const int c = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31, imm = (s16)op, load = c < 40, wide = c == 26 || c == 44, far = wide ? 15 : 11;
	if (ins[i].slot || (load && (rs == rt || !rt))) return 0;
	for (int k = i + 1; k < nins && k < i + 12; k++) {
		const u32 p = ins[k].op; const int d = p >> 26, m = (s16)p; if (ins[k].k || ins[k].join || ins[k].slot) return 0;
		if (d == c + (wide ? 1 : 4) && !((p ^ op) >> 16 & 1023) && m == imm + (wide ? 7 : 3)) return k;
		if (ins[k].w & (BIT(rs) | BIT(rt)) || (load && ins[k].r & BIT(rt)) || d == 16 || d == 47) return 0;
		if ((!is_access(p) && d != 26 && d != 27 && d != 44 && d != 45) || (load && (d < 40 || d == 49 || d == 53 || d == 55))) continue;
		/* somewhere else for sure? 8 bytes around it cover all kinds */
		if ((int)(p >> 21 & 31) != rs || (m < imm + far && m > imm - far)) return 0;
	}
	return 0;
}
/* How many such pairs of 4 bytes follow each other, for neighbours in memory? Structures are copied in this way. All that is loaded needs a place */
static SMALL int row_of(int i) {
	const u32 op = ins[i].op; u32 had = 0; int n = 0;
	for (; n < 4; n++) {
		const int k = i + 2 * n; if (k + 1 >= nins || (n && (ins[k].k || ins[k].join))) break;
		const u32 p = ins[k].op; const int rt = p >> 16 & 31; if ((p ^ op) >> 21 || (s16)p != (s16)op + 4 * n || other_half(k) != k + 1) break;
		if (op >> 26 == 34 && (host[rt] < 0 || had & BIT(rt))) break; had |= BIT(rt);
	}
	return n;
}
#define TO_HERE(b) (*(b) |= (o - (b) - 2) & (*(b) >> 12 == 10 ? 0xFFF : 0xFF))
static SMALL void load_row(int i, int n) {                /* r0: the address. Words, halves or anything */
	int d[4]; for (int j = 0; j < n; j++) d[j] = def(ins[i + 2 * j].op >> 16 & 31, 0);
	MOV(0, 1); ADD(3, 1); E(0xC803); u16 *b = o, *e, *f = o; E(0x8B00);
	for (int j = 0; j < n; j++) LDL(4 * j, 1, d[j]);
	e = o; E(0xA000); NOP();
	TO_HERE(b); E(0xC801); b = o; E(0x8B00); ADDI(-2, 1); LDL(0, 1, 0);
	for (int j = 0, was = 0; j < n; j++, was = 2 - was) { LDL(4 * j + 4, 1, d[j]); if (j < n - 1) MOV(d[j], 2 - was); else { f = o; E(0xA000); } E(0x200D | d[j] << 8 | was << 4); }
	TO_HERE(b); ANDI0(3); SUB(0, 1); E(0x4008); SHLL(0); LDL(0, 1, d[0]);
	for (int j = 0; j < n; j++) { LDL(4 * j + 4, 1, 2); SHLD(0, d[j]); if (j < n - 1) MOV(2, d[j + 1]); ADDI(-32, 0); SHLD(0, 2); OR(2, d[j]); if (j < n - 1) ADDI(32, 0); }
	TO_HERE(e); TO_HERE(f);
	for (int j = 0; j < n; j++) done(ins[i + 2 * j].op >> 16 & 31, d[j]);
}
static SMALL void store_row(int i, int n) {               /* the same; halves by r2, see jit_fault() */
#define VALUE(j, tmp) use(ins[i + 2 * (j)].op >> 16 & 31, tmp)
	just = NULL; MOV(0, 2); ADD(3, 2); E(0xC803); u16 *b = o, *e, *f; E(0x8B00);
	for (int j = 0; j < n; j++) { int h = VALUE(j, 1); STL(h, 4 * j, 2); }
	e = o; E(0xA000); NOP();          /* no access behind a jump: it could not be repeated */
	TO_HERE(b); E(0xC801); b = o; E(0x8B00); ADDI(-2, 2);
	for (int j = 0; j < n; j++) { int h = VALUE(j, 0); if (h) MOV(h, 0); E(0x8120 | (2 * j + 3)); E(0x6009); E(0x8120 | 2 * j); }
	f = o; E(0xA000); NOP();
	TO_HERE(b); ADDI(4 * n - 1, 0);
	for (int j = n - 1; j >= 0; j--) {              /* byte by byte, the last one first */
		int h = VALUE(j, 1); if (h != 1) MOV(h, 1);
		for (int k = 0; k < 4; k++) { if (k) E(0x4019 | 1 << 8); XORI0(3); E(0x0004 | 3 << 8 | 1 << 4); if (j || k < 3) { XORI0(3); ADDI(-1, 0); } }
	}
	TO_HERE(e); TO_HERE(f); just = NULL;
}
static SMALL int any_place(int i) {                       /* 1: done, and the other half with it */
	const u32 op = ins[i].op; const int load = op >> 26 == 34, rs = op >> 21 & 31, rt = op >> 16 & 31; const s32 imm = (s16)op; u32 at;
	const int k = other_half(i); if (!k) return 0; ins[k].done = 1;
	if (mem_const(rs, imm, &at) ? (at & 0xC0000000) != 0x80000000 || !in_ram(at) : slow_access(i, rs, imm)) {
		save_low();
		if (load) { call_args(rs, imm); call_c(jit_load_any); }
		else {
			int c = mem_const(rs, imm, &at), h = use(rt, 2); if (h == 4) { MOV(h, 2); h = 2; } int b = c ? -1 : use(rs, 0); if (h != 5 && b == 5) { MOV(b, 0); b = 0; } if (h != 5) MOV(h, 5);
			if (c) constant(at, 4); else { if (b != 4) MOV(b, 4); if (imm >= -128 && imm < 128) { if (imm) ADDI(imm, 4); } else { constant(imm, 0); ADD(0, 4); } }
			call_c(jit_store_any);
		}
		after_call(); check_failed(i); if (load) { int d = def(rt, 0); if (d) MOV(0, d); done(rt, d); } return 1;
	}
	const int n = row_of(i);
	if (!load || n > 1) {
		room(24 + 16 * n); for (int j = 0; j < n; j++) { int t = ins[i + 2 * j].op >> 16 & 31; if (!load && host[t] >= 0) use(t, 0); ins[i + 2 * j].done = ins[i + 2 * j + 1].done = 1; }
	}
	addr0(rs, imm, 0); base_reg = t_reg = -1;
	if (n > 1 && load) { load_row(i, n); return 1; }
	if (n && !load) { store_row(i, n); return 1; }
	if (load) {                                     /* both words, and what is wanted of them */
		int d = def(rt, 2); MOV(0, 1); ANDI0(3); SUB(0, 1); E(0x4008); ADD(3, 1); SHLL(0);
		LDL(0, 1, d); SHLD(0, d); LDL(4, 1, 1); ADDI(-32, 0); SHLD(0, 1); OR(1, d); done(rt, d); return 1;
	}
	int h = use(rt, 2); MOV(h, 1); ADDI(3, 0);      /* byte by byte, the last one first */
	for (int n = 0; n < 4; n++) { if (n) { XORI0(3); E(0x4019 | 1 << 8); ADDI(-1, 0); } XORI0(3); E(0x0004 | 3 << 8 | 1 << 4); }
	return 1;
}

/* ---- arithmetic */
static void shift_left(int h, int n) { while (n >= 16) { E(0x4028 | h << 8); n -= 16; } while (n >= 8) { E(0x4018 | h << 8); n -= 8; } while (n >= 2) { E(0x4008 | h << 8); n -= 2; } if (n) SHLL(h); }
static void shift_right(int h, int n) { while (n >= 16) { E(0x4029 | h << 8); n -= 16; } while (n >= 8) { E(0x4019 | h << 8); n -= 8; } while (n >= 2) { E(0x4009 | h << 8); n -= 2; } if (n) SHLR(h); }
static int steps(int n) { return n / 16 + n % 16 / 8 + n % 8 / 2 + n % 2; }
static void shift(int rd, int rt, int n, int kind) {        /* 0 left, 1 right, 2 right with sign */
	int s = use(rt, 2), d = def(rd, 2); if (s != d) MOV(s, d);
	if (kind == 2) { if (n == 1) SHAR(d); else if (n == 16) { E(0x4029 | d << 8); EXTSW(d, d); } else if (n == 24) { E(0x4029 | d << 8); E(0x4019 | d << 8); EXTSB(d, d); } else if (n == 31) { SHLL(d); SUBC(d, d); } else if (n) { MOVI(-n, 0); SHAD(0, d); } if (n) t_reg = -1; }
	else if (steps(n) <= 2) { kind ? shift_right(d, n) : shift_left(d, n); t_reg = -1; }
	else { MOVI(kind ? -n : n, 0); SHLD(0, d); }
	done(rd, d);
}
enum { A_ADD, A_SUB, A_AND, A_OR, A_XOR, A_NOR };
static void op2(int k, int m, int n) { switch (k) { case A_ADD: ADD(m, n); break; case A_SUB: SUB(m, n); break; case A_AND: AND(m, n); break; case A_OR: case A_NOR: OR(m, n); break; case A_XOR: XOR(m, n); break; } }
static u32 fold(int k, u32 a, u32 b) { switch (k) { case A_ADD: return a + b; case A_SUB: return a - b; case A_AND: return a & b; case A_OR: return a | b; case A_XOR: return a ^ b; default: return ~(a | b); } }
static void alu(int k, int rd, int rs, int rt) {
	if ((q.konst | 1) & BIT(rs) && (q.konst | 1) & BIT(rt)) { set_const(rd, fold(k, v_const(rs), v_const(rt))); return; }
	if (!rt && k != A_AND && k != A_NOR) { if (rd == rs) { if (q.wide & BIT(rd) && k < A_AND) done(rd, use(rd, 2)); return; } int s = use(rs, 2); if (host[rd] >= 0) MOV(s, host[rd]); done(rd, host[rd] >= 0 ? host[rd] : s); return; }
	if (!rs && (k == A_ADD || k == A_OR || k == A_XOR)) { if (rd == rt) { if (q.wide & BIT(rd) && k < A_AND) done(rd, use(rd, 2)); return; } int s = use(rt, 2); if (host[rd] >= 0) MOV(s, host[rd]); done(rd, host[rd] >= 0 ? host[rd] : s); return; }
	int d = def(rd, 2);
	if (!rs && k == A_SUB) { int s = use(rt, 2); NEG(s, d); done(rd, d); return; }
	if (!rt && k == A_NOR) { int s = use(rs, 2); NOT(s, d); done(rd, d); return; }
	if (!rs && k == A_NOR) { int s = use(rt, 2); NOT(s, d); done(rd, d); return; }
	int a = use(rs, 2), b = use(rt, a == 2 ? 0 : 2);
	if (d == b && d != a) {
		if (k == A_SUB) { if (a == 0 || b == 0) { SUB(b, a); MOV(a, d); } else { MOV(a, 0); SUB(b, 0); MOV(0, d); } done(rd, d); return; }
		op2(k, a, d);
	} else { if (a != d) MOV(a, d); op2(k, b, d); }
	if (k == A_NOR) NOT(d, d);
	done(rd, d);
}
static void addi(int rt, int rs, s32 imm) {
	if ((q.konst | 1) & BIT(rs)) { set_const(rt, v_const(rs) + imm); return; }
	int d = def(rt, 2), keep = rt == rs && base_reg == rs, k = base_k; int s = use(rs, 2); Base kept[8]; if (rt == rs) memcpy(kept, bases, sizeof kept);
	if (imm >= -128 && imm < 128) { if (s != d) MOV(s, d); if (imm) ADDI(imm, d); } else if (s != d) { constant(imm, d); ADD(s, d); } else { constant(imm, 0); ADD(0, d); }
	done(rt, d);
	if (keep) { base_reg = rs; base_k = k - imm; }      /* r1 stays where it is */
	if (rt == rs) for (int i = 0; i < nbases; i++) if (kept[i].reg == rs) bases[i].reg = rs, bases[i].k = kept[i].k - imm;
}
static void logic_imm(int k, int rt, int rs, u32 imm) {
	if ((q.konst | 1) & BIT(rs)) { set_const(rt, fold(k, v_const(rs), imm)); return; }
	int d = def(rt, 2), s = use(rs, 2);
	if (k == A_AND && imm == 255) EXTUB(s, d); else if (k == A_AND && imm == 0xFFFF) EXTUW(s, d);
	else if (imm < 256) { MOV(s, 0); k == A_AND ? ANDI0(imm) : k == A_OR ? ORI0(imm) : XORI0(imm); if (d) MOV(0, d); }
	else { constant(imm, 0); if (s != d) MOV(s, d); op2(k, 0, d); }
	done(rt, d);
}
/* the result of a comparison that only the branch behind it needs stays in T. If that does not work out, the block is made again */
static u8 keep[MOST + 4]; static u8 none_at[32];
static void no_value(int r) { keep[none_at[r]] = 1; longjmp(too_long, 2); }
static int only_branch(int r) {
#ifdef CHECK
	return 0;
#endif
	int i = now_at; if (keep[i] || ins[i].slot || i + 2 >= nins || wide_mode) return 0;
	u32 b = ins[i + 1].op, s = ins[i + 2].op; int c = b >> 26, k = s >> 26, f = s & 63; if ((c != 4 && c != 5 && c != 20 && c != 21) || (b >> 16 & 31) || (int)(b >> 21 & 31) != r) return 0;
	if (!((k >= 9 && k < 16) || (k == 0 && (f < 8 || (f >= 32 && f < 40 && f != 32 && f != 34)))) || (c > 5 && s && writes(s) & BIT(r))) return 0;     /* nothing that could fail: the branch would be done again */
	Sets w = { BIT(r), 0, 0 }; if (!(dead_from_(ins[i + 1].pc, w, BIT(r)).i & BIT(r))) return 0;
	changed(r); q.none |= BIT(r); q.in &= ~BIT(r); q.dirty &= ~BIT(r); q.konst &= ~BIT(r); q.wide &= ~BIT(r); none_at[r] = i; t_reg = r; return 1;
}
static void truth(int rd) { if (only_branch(rd)) return;
	int d = def(rd, 2); MOVT(d); done(rd, d); t_reg = rd; }
static void set_less(int rd, int rs, int rt, int uns) {     /* rs < rt */
	int a = use(rs, 2), b = use(rt, a == 2 ? 0 : 2); t_reg = -1;
	uns ? CMPHI(a, b) : CMPGT(a, b); truth(rd);
}
static void set_less_imm(int rt, int rs, s32 imm, int uns) {
	int a = use(rs, 2); t_reg = -1;
	if (!uns && imm == 0) { if (only_branch(rt)) { if (a != 2) MOV(a, 2); SHLL(2); return; } int d = def(rt, 2); if (a != d) MOV(a, d); SHLL(d); MOVT(d); done(rt, d); t_reg = rt; return; }
	if (uns && imm == 1) { TST(a, a); truth(rt); return; }
	constant(imm, 0); uns ? CMPHI(a, 0) : CMPGT(a, 0); truth(rt);
}
static void set_less_64(int rd, int rs, int rt, s32 imm, int uns) {    /* rt < 0: compared with imm */
	int a = use(rs, 0), b = rt < 0 ? (constant(imm, 2), 2) : use(rt, 2); CMPHI(a, b); MOVT(1); ctx_store(1, C_HOLD2);
	base_reg = t_reg = -1; hi_of(rs, 1); if (rt < 0) MOVI(imm < 0 ? -1 : 0, 2); else hi_of(rt, 2);
	if (!uns) { MOVI(-128, 0); E(0x4018); E(0x4028); XOR(0, 1); XOR(0, 2); }
	ctx_load(C_HOLD2, 0); SHLR(0); SUBC(2, 1); truth(rd);
}
static int wideuse(u32 op) { return q.wide & reads(op) & ~1u; }

/* Does nobody read HI after instruction i? Then it does not matter that the product of numbers with a sign has another one */
static int hi_dead(int i) {
#ifdef CHECK
	return 0;
#endif
	if (ins[i].slot) return 0;                      /* where the jump goes is not looked at */
	for (int k = i + 1; k < nins; k++) {
		u32 op = ins[k].op; int j = ins[k].k, m = known_op(op)->kind, f = op & 63;
		if (!j) { if (m == N_WRITES_MAC) return !ins[k].slot; if (m == N_END || (m == N_READS_MAC && f != 18)) return 0; continue; }
		if (k + 1 >= nins) return 0;
		int c = op >> 26, s = known_op(ins[k + 1].op)->kind, last = k + 2 >= nins; u32 to = c == 2 || c == 3 ? ((ins[k].pc + 4) & 0xF0000000) | op << 6 >> 4 : ins[k].pc + 4 + ((s32)(s16)op << 2);
		if (s == N_END || (s == N_READS_MAC && (ins[k + 1].op & 63) != 18)) return 0;
		if (j == 1) { if (!mac_dead(to)) return 0; }
		else if (ins[k].ends || (last && fall_pc == 1)) return j == 3 ? (op >> 21 & 31) == 31 || f == 9 : c == 3 || mac_dead(to);
	}
	return fall_pc != 1 && ins[nins].last != 4 && mac_dead(fall_pc);
}
static void lo_hi(int rd, int hi) {                 /* mflo, mfhi */
	if (!rd) return;
	int d = def(rd, 2);
	if (q.mac == 4) { E((hi ? 0x000A : 0x001A) | d << 8); if (hi) { SHLL(d); SUBC(d, d); t_reg = -1; } done(rd, d); if (!hi) { E(0x020A); hi_done(rd, 2); } return; }
	if (q.mac && q.mac < 3) { E((hi ? 0x000A : 0x001A) | d << 8); done(rd, d); return; }
	ctx_load(C_MISC + (hi ? 4 : 0), d); done(rd, d);
	if (!q.mac) { ctx_load(C_MISC + (hi ? 12 : 8), 2); hi_done(rd, 2); }
}
void jit_div(u32 a, u32 b) { s32 x = a, y = b; if (!y) { cpu.mlo = x < 0 ? 1 : -1; cpu.mhi = x; } else if (y == -1) { cpu.mlo = 0u - a; cpu.mhi = 0; } else { cpu.mlo = x / y; cpu.mhi = x % y; } cpu.mlo_hi = (s32)cpu.mlo >> 31; cpu.mhi_hi = (s32)cpu.mhi >> 31; }
void jit_divu(u32 a, u32 b) { if (!b) { cpu.mlo = ~0u; cpu.mhi = a; } else { cpu.mlo = a / b; cpu.mhi = a % b; } cpu.mlo_hi = (s32)cpu.mlo >> 31; cpu.mhi_hi = (s32)cpu.mhi >> 31; }

static int cu1_known;
/* numbers with 64 bits: they live in memory and are calculated in dr0 and dr2. The upper half is in the even register */
static void d_mode(int yes) { MOVI((yes ? 8 : 0) | JIT_DN, 0); E(0x4028); E(0x406A); }
static int d_at(int r) { return f_at(fr1() ? r : r & 30); }
static void d_load(int r, int n) { fp_addr(d_at(r) + 4); E(0xF006 | n << 8 | 13 << 4); ADDI(-4, 0); E(0xF006 | (n + 1) << 8 | 13 << 4); }
static void d_store(int r, int n) { fp_addr(d_at(r) + 4); E(0xF007 | 13 << 8 | n << 4); ADDI(-4, 0); E(0xF007 | 13 << 8 | (n + 1) << 4); }
/* Several in a row: the mode stays, and the last result is still in dr0. r: its register, or -1 */
static u16 *just_d; static int just_dr;
static int d_same(int r) { return fr1() ? r : r & 30; }
static int d_more(void) { if (just_d != o || loop_at == o) return -1; o -= 3; return just_dr; }
static void d_end(int d) { d_store(d, 0); d_mode(0); just_d = o; just_dr = d_same(d); }
/* f to dr0 and ft, if there is one, to dr2; 64 bits from then on. The register the second one is in; -1: they were exchanged */
static int d_get(int f, int ft, int may_swap) {
	int r = d_more(), a = d_same(f), b = ft < 0 ? -1 : d_same(ft), second = 2;
	if (r >= 0) {
		if (b == a) { second = 0; if (a != r) d_load(f, 0); }
		else if (a == r) { if (b >= 0) d_load(ft, 2); }
		else if (b == r) { if (may_swap) d_load(f, 2); else { E(0xF20C); E(0xF31C); d_load(f, 0); } }
		else { d_load(f, 0); if (b >= 0) d_load(ft, 2); }
		return second;
	}
	d_load(f, 0); if (b == a) second = 0; else if (b >= 0) d_load(ft, 2);
	d_mode(1); return second;
}
static int fpu(int i) {                             /* instruction 17 without branches; 0: not here */
	u32 op = ins[i].op; int ft = op >> 16 & 31, f = op >> 11 & 31, d = op >> 6 & 31, n = op & 63;
	switch (op >> 21 & 31) {
	case 0: { if (!ft) return 1; int s = fuse(f, 0); if (o[-1] != (0xF00D | s << 8) || loop_at == o || join_at == o) E(0xF01D | s << 8); /* it may still be there */ int h = def(ft, 2); E(0x005A | h << 8); done(ft, h); return 1; }
	case 4: { int h = use(ft, 2); E(0x405A | h << 8); int s = fdef(f, 0); E(0xF00D | s << 8); fdone(f, s); return 1; }
	case 16: {
		int a, b, t;
		if (n >= 48) {                              /* comparisons; what cannot be compared counts as not true */
			int c = n & 7; if (c < 2) { MOVI(0, 2); ctx_store(2, C_FCC); return 1; }
			a = fuse(f, 0); b = fuse(ft, 1); t_reg = -1;
			if (c == 2 || c == 3) E(0xF004 | b << 8 | a << 4); else E(0xF005 | b << 8 | a << 4);            /* b > a */
			if (c >= 6) { u16 *p = o; E(0x8900); E(0xF004 | b << 8 | a << 4); *p |= 0; p[0] = 0x8900 | ((int)(o - p) - 2); }
			MOVT(2); ctx_store(2, C_FCC); t_reg = 32; return 1;
		}
		switch (n) {
		case 0: case 1: case 2: case 3:
			a = fuse(f, 0); b = fuse(ft, 1); t = fdef(d, 0);
			if (t == b && t != a) { if (n == 0 || n == 2) { E(0xF000 | n | t << 8 | a << 4); fdone(d, t); return 1; } if (a) E(0xF00C | a << 4); E(0xF000 | n | b << 4); E(0xF00C | t << 8); fdone(d, t); return 1; }
			if (t != a) E(0xF00C | t << 8 | a << 4);
			E(0xF000 | n | t << 8 | b << 4); fdone(d, t); return 1;
		case 4: case 5: case 7: a = fuse(f, 0); t = fdef(d, 0); if (t != a) E(0xF00C | t << 8 | a << 4); E((n == 4 ? 0xF06D : n == 5 ? 0xF05D : 0xF04D) | t << 8); fdone(d, t); return 1;
		case 6: a = fuse(f, 0); t = fdef(d, a); if (t != a) E(0xF00C | t << 8 | a << 4); fdone(d, t); return 1;
		case 33: a = fuse(f, 0); E(0xF01D | a << 8); d_mode(1); E(0xF0AD); d_end(d); return 1;
		case 13: a = fuse(f, 0); t = fdef(d, 0); E(0xF03D | a << 8); E(0xF00D | t << 8); fdone(d, t); return 1;
		case 12: case 14: case 15: case 36:         /* rounded: fr0 to fpul, only r0, r2 and fr0 to fr2 are lost */
			a = fuse(f, 0); if (a) E(0xF00C | a << 4); t_reg = -1;
			constant((u32)(uintptr_t)(n == 12 ? jit_near : n == 14 ? jit_up : n == 15 ? jit_down : jit_round), 0); E(0x400B); NOP();
			t = fdef(d, 0); E(0xF00D | t << 8); fdone(d, t); return 1;
		}
		return 0;
	}
	case 17:
		if (n >= 48) {
			int c = n & 7; if (c < 2) { MOVI(0, 2); ctx_store(2, C_FCC); return 1; }
			{ int k = d_get(f, ft, 0) << 8; t_reg = -1;
			if (c < 4) E(0xF004 | k); else E(0xF005 | k);
			if (c >= 6) { u16 *p = o; E(0x8900); E(0xF004 | k); p[0] = 0x8900 | ((int)(o - p) - 2); }
			MOVT(2); d_mode(0); ctx_store(2, C_FCC); t_reg = -1; return 1; }
		}
		switch (n) {
		case 0: case 1: case 2: case 3: { int k = d_get(f, ft, n == 0 || n == 2); E(0xF000 | k << 4 | n); d_end(d); return 1; }
		case 4: d_get(f, -1, 0); E(0xF06D); d_end(d); return 1;
		case 5: case 6: case 7: d_load(f, 0); if (n == 5) E(0xF05D); else if (n == 7) E(0xF04D); d_store(d, 0); return 1;
		case 13: d_get(f, -1, 0); E(0xF03D); d_mode(0); E(0xF00D); fdone(d, 0); return 1;
		case 32: d_get(f, -1, 0); E(0xF0BD); d_mode(0); E(0xF00D); fdone(d, 0); return 1;
		}
		return 0;
	case 20: if (n == 33) { int a = fuse(f, 0); E(0xF01D | a << 8); d_mode(1); E(0xF02D); d_end(d); return 1; }
		if (n == 32) { int a = fuse(f, 0), t = fdef(d, 0); E(0xF01D | a << 8); E(0xF02D | t << 8); fdone(d, t); return 1; } return 0;
	}
	return 0;
}
#ifdef HIST
	u32 fhist[64 * 32];
#endif
void jit_fpu(u32 op) {
#ifdef HIST
	fhist[(op >> 21 & 31) << 6 | (op & 63)]++;
#endif
	cpu_fpu(op);
}

/* r2 = the lower half of a register shifted to the right by 1 to 31; r0, r1 */
static void right_64(int rt, int n) { hi_of(rt, 1); base_reg = t_reg = -1; int s = use(rt, 2); if (s != 2) MOV(s, 2); MOVI(32 - n, 0); SHLD(0, 1); MOVI(-n, 0); SHLD(0, 2); OR(1, 2); }
/* ---- one instruction */
/* these may stand behind a jump: a command for the data cache (there is none), a register for the TLB (only kept until tlbwi) */
static int no_cache(u32 op) { int k = op >> 16 & 31; return k & 3 || (k && k < 16); }
static int only_kept(u32 op) { int rd = op >> 11 & 31; return (op >> 21 & 31) == 4 && (rd == C0_INDEX || rd == C0_LO0 || rd == C0_LO1 || rd == C0_MASK || rd == C0_HI); }
static void translate_(int i);
void translate(int i) {
	u32 op = ins[i].op, w = ins[i].w, good = 0; int c = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31;
	if (c == 9 || c == 13) good = q.direct & BIT(rs); else if (c == 0 && (op & 63) == 37) good = (q.direct & BIT(rs) && !rt) || (q.direct & BIT(rt) && !rs);
	now_at = i; translate_(i); q.direct = (q.direct & ~w) | (good ? w : 0);
}
static void translate_(int i) {
	u32 op = ins[i].op; int rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, sa = op >> 6 & 31; s32 imm = (s16)op; u32 at;
	q.cycles += cpi;
	switch (op >> 26) {
	case 0:
		switch (op & 63) {
		case 0: if (!rd) return; if (q.konst & BIT(rt) || !rt) { set_const(rd, v_const(rt) << sa); return; } shift(rd, rt, sa, 0); return;
		case 2: if (!rd) return; if (q.konst & BIT(rt) || !rt) { set_const(rd, v_const(rt) >> sa); return; } shift(rd, rt, sa, 1); return;
		case 3: if (!rd) return; if (wideuse(op)) { if (!sa) break; right_64(rt, sa); int d = def(rd, 2); if (d != 2) MOV(2, d); done(rd, d); return; } if (q.konst & BIT(rt) || !rt) { set_const(rd, (s32)v_const(rt) >> sa); return; } shift(rd, rt, sa, 2); return;
		case 7: if (wideuse(op) & BIT(rt)) break; /* fall through */
		case 4: case 6: {
			if (!rd) return;
			int a = use(rs, 0), s, d = def(rd, 2); if (a) MOV(a, 0); ANDI0(31); if ((op & 63) != 4) NEG(0, 0);
			/* r0 is taken: the other one must not need it */
			s = q.konst & BIT(rt) && !(q.in & BIT(rt)) ? (constant(kval[rt], 2), 2) : use(rt, 2);
			if (d == a && d != s && a != 0) { MOV(s, d); } else if (s != d) MOV(s, d);
			(op & 63) == 7 ? SHAD(0, d) : SHLD(0, d); done(rd, d); return;
		}
		case 15: return;
		case 17: case 19: {
			mac_store(); int k = (op & 63) == 17 ? 4 : 0, h;
			if (q.mac == 1) q.mac = 3;
			h = use(rs, 2); ctx_store(h, C_MISC + k); hi_of(rs, 2); ctx_store(2, C_MISC + 8 + k); q.mac = 0; return;
		}
		case 16: lo_hi(rd, 1); return;
		case 18: lo_hi(rd, 0); return;
		case 28: case 29:                               /* 64 bits, but numbers of 32: the machine can do that */
			if ((wideuse(op) || op & 1) && !hi_dead(i)) break;
			if (wideuse(op)) {                      /* the lower 64 bits, which are the same with and without a sign */
				hi_of(rs, 1); int b = use(rt, 2); MULL(b, 1); E(0x011A);
				hi_of(rt, 2); int a = use(rs, 0); MULL(a, 2); E(0x021A); ADD(2, 1);
				a = use(rs, 0); b = use(rt, 2); E(0x3005 | b << 8 | a << 4);
				E(0x021A); ctx_store(2, C_MISC); E(0x020A); ADD(2, 1); ctx_store(1, C_MISC + 8); q.mac = 0; base_reg = t_reg = -1; return;
			}
			{ int a = use(rs, 2), b = use(rt, a == 2 ? 0 : 2); E(0x300D | b << 8 | a << 4); q.mac = 4; return; }
		case 24: case 25: {
			int a = use(rs, 2), b = use(rt, a == 2 ? 0 : 2); E(((op & 63) == 24 ? 0x300D : 0x3005) | b << 8 | a << 4); q.mac = 2;
			/* the upper halves of LO and HI, for what comes later */
			return;
		}
		case 26: case 27: {
			int a = use(rs, 2); if (a != 2) MOV(a, 2); int b = use(rt, 0); if (b) MOV(b, 0);
			constant((u32)(uintptr_t)((op & 63) == 26 ? jit_sdiv : jit_udiv), 1); E(0x410B); NOP(); q.mac = 2; base_reg = t_reg = -1; return;
		}
		case 32: case 33: if (rd) alu(A_ADD, rd, rs, rt); return;
		case 34: case 35: if (rd) alu(A_SUB, rd, rs, rt); return;
		case 36: case 37: case 38: case 39: {
			int k = A_AND + (op & 3); if (!rd) return;
			if (wideuse(op)) {
				if (!rt && k == A_OR) { if (rd == rs) return; ctx_load(C_HI + rs * 4, 2); alu(k, rd, rs, rt); /* r2 may be gone */ hi_of(rs, 2); hi_done(rd, 2); return; }
				if (!rs && k == A_OR) { if (rd == rt) return; alu(k, rd, rs, rt); hi_of(rt, 2); hi_done(rd, 2); return; }
				hi_of(rs, 1); base_reg = -1; hi_of(rt, 2); op2(k, 1, 2); if (k == A_NOR) NOT(2, 2);
				ctx_store(2, C_HI + rd * 4); alu(k, rd, rs, rt); q.wide |= BIT(rd); return;
			}
			alu(k, rd, rs, rt); return;
		}
		case 42: case 43: if (!rd) return; if (wideuse(op)) { set_less_64(rd, rs, rt, 0, op & 1); return; } set_less(rd, rs, rt, op & 1); return;
		case 44: case 45: case 46: case 47: {
			if (!rd) return; int sub = op & 2;
			if (!rt) { if (rd == rs) return; int w = q.wide & BIT(rs); alu(A_OR, rd, rs, 0); if (w) { hi_of(rs, 2); hi_done(rd, 2); } return; }
			if (!rs && !sub) { if (rd == rt) return; int w = q.wide & BIT(rt); alu(A_OR, rd, 0, rt); if (w) { hi_of(rt, 2); hi_done(rd, 2); } return; }
			hi_of(rs, 1); hi_of(rt, 2); base_reg = -1; t_reg = -1;
			/* lower halves with carry: in a register of their own */
			int a = use(rs, 0); if (a) MOV(a, 0); int b = q.in & BIT(rt) && host[rt] >= 0 ? host[rt] : -1;
			if (b < 0) { E(0x2006 | 15 << 8 | 0 << 4); b = use(rt, 0); if (b) { /* it has its place now */ E(0x6006 | 0 << 8 | 15 << 4); } else { E(0x6006 | 0 << 8 | 15 << 4); E(0x2006 | 15 << 8 | 2 << 4); ctx_load(rt * 4, 2); if (q.konst & BIT(rt)) constant(kval[rt], 2); E(8); sub ? SUBC(2, 0) : ADDC(2, 0); E(0x6006 | 2 << 8 | 15 << 4); goto upper; } }
			E(8); sub ? SUBC(b, 0) : ADDC(b, 0);
			upper: sub ? SUBC(2, 1) : ADDC(2, 1);
			{ int d = def(rd, 2); MOV(0, d); done(rd, d); hi_done(rd, 1); } return;
		}
		case 56: case 58: case 59: case 60: case 62: case 63: {
			if (!rd) return; int f = op & 63, n = sa + (f >= 60 ? 32 : 0), left = (f & 3) == 0;
			if (left) {
				if (n >= 32) { int s = use(rt, 1); if (s != 1) MOV(s, 1); base_reg = -1; t_reg = -1; shift_left(1, n - 32); MOVI(0, 2); int d = def(rd, 2); if (d != 2) MOVI(0, d); done(rd, d); hi_done(rd, 1); return; }
				if (!n) break;
				hi_of(rt, 1); base_reg = t_reg = -1; int s = use(rt, 2); if (s != 2) MOV(s, 2); MOVI(n, 0); SHLD(0, 1); MOVI(n - 32, 0); SHLD(0, 2); OR(2, 1);
				s = use(rt, 2); if (s != 2) MOV(s, 2); MOVI(n, 0); SHLD(0, 2); int d = def(rd, 2); if (d != 2) MOV(2, d); done(rd, d); hi_done(rd, 1); return;
			}
			if (n >= 32) {
				hi_of(rt, 1); base_reg = t_reg = -1; int sg = (f & 3) == 3, m = n - 32;
				if (m) { MOVI(-m, 0); sg ? SHAD(0, 1) : SHLD(0, 1); }
				int d = def(rd, 1); if (d != 1) MOV(1, d); done(rd, d); if (!sg && !m) { MOVI(0, 2); hi_done(rd, 2); } return;     /* otherwise the sign is right */
			}
			if (n) { right_64(rt, n); hi_of(rt, 1); MOVI(-n, 0); (f & 3) == 3 ? SHAD(0, 1) : SHLD(0, 1); int d = def(rd, 2); if (d != 2) MOV(2, d); done(rd, d); hi_done(rd, 1); return; }
			break;
		}
		}
		break;
	case 8: case 9: if (rt) addi(rt, rs, imm); return;
	case 10: case 11: if (!rt) return; if (wideuse(op)) { set_less_64(rt, rs, -1, imm, op >> 26 & 1); return; } if ((q.konst | 1) & BIT(rs)) { set_const(rt, op >> 26 == 10 ? (s32)v_const(rs) < imm : v_const(rs) < (u32)imm); return; } set_less_imm(rt, rs, imm, op >> 26 & 1); return;
	case 12: if (rt) logic_imm(A_AND, rt, rs, op & 0xFFFF); return;
	case 13: case 14: { if (!rt) return; int w = q.wide & BIT(rs); if (w && rt != rs) { hi_of(rs, 2); ctx_store(2, C_HI + rt * 4); } logic_imm(op >> 26 == 13 ? A_OR : A_XOR, rt, rs, op & 0xFFFF); if (w) q.wide |= BIT(rt); return; }
	case 15: if (rt) set_const(rt, op << 16); return;
	case 24: case 25: {
		if (!rt) return;
		if ((q.konst | 1) & BIT(rs)) { s64 v = (s64)(s32)v_const(rs) + imm; if (v == (s32)v) { set_const(rt, (u32)v); return; } break; }
		if (!q.in && 0) break;
		hi_of(rs, 1); base_reg = t_reg = -1; int s = use(rs, 2); constant(imm, 0); E(8); if (host[rt] >= 0 && s != host[rt]) { MOV(s, host[rt]); s = host[rt]; }
		ADDC(0, s); MOVI(imm < 0 ? -1 : 0, 0); ADDC(0, 1);
		if (host[rt] < 0 && s != 2) { FAR(); }
		done(rt, s); hi_done(rt, 1); return;
	}
	case 16:
		if (op & 1 << 25) break;
		if (rs == 0 && (rd == C0_COUNT || rd == C0_RANDOM)) { save_low(); MOVI(rd, 4); call_c(jit_mfc0); after_call(); if (rt) { int d = def(rt, 0); if (d) MOV(0, d); done(rt, d); } return; }
		if (only_kept(op)) { int h = use(rt, 2); constant((u32)(uintptr_t)&cpu.cop0[rd], 0); E(0x2002 | h << 4); return; }
		if (rs == 4 && !ins[i].slot) {
			save_low(); if (rd == C0_STATUS) { flush(); } int h = use(rt, 5); if (h != 5) MOV(h, 5); u16 *p = NULL;
			if (rd == C0_STATUS) {          /* interrupts are only switched off, or stay so: nothing else can come of it */
				constant((u32)(uintptr_t)&cpu.cop0[C0_STATUS], 1); LDL(0, 1, 0); SHLR(0); SHLL(0); CMPEQ(5, 0); E(0x8B01); p = o; NOP(); STL(5, 0, 1);
			}
			MOVI(rd, 4); constant(ins[i].pc, 6); call_c(jit_mtc0); after_call();
			TST(0, 0); q_abort(); if (p) *p = 0xA000 | (int)(o - p - 2); return;
		}
		if (rs == 0 && rd != C0_COUNT && rd != C0_RANDOM) { if (!rt) return; constant((u32)(uintptr_t)&cpu.cop0[rd], 0); int d = def(rt, 2); E(0x6002 | d << 8); done(rt, d); return; } break;
	case 17: if (fpu(i)) return;
		if (rs == 2 && rd == 31) { if (!rt) return; ctx_load(C_FCC, 2); E(0x4228); E(0x4218); SHLR(2); t_reg = -1; int d = def(rt, 0); ctx_load(C_FCR, d); OR(2, d); done(rt, d); return; }
		if (rs == 6 && rd == 31) { int h = use(rt, 2); base_reg = t_reg = -1; MOV(h, 1); E(0x4118); SHLL(1); MOVT(1); ctx_store(1, C_FCC); constant(0x103FFFF, 1); AND(h, 1); ctx_store(1, C_FCR); return; }
		if (rs == 2) { save_low(); MOVI(rd, 4); call_c(jit_cfc1); after_call(); if (rt) { int d = def(rt, 0); if (d) MOV(0, d); done(rt, d); } return; }
		if (rs == 6) { save_low(); int h = use(rt, 5); if (h != 5) MOV(h, 5); MOVI(rd, 4); call_c(jit_ctc1); after_call(); return; }
		if (rs >= 16) { u32 set = freads(op) | fwrites(op); (void)set; save_low(); fp_store(~0u); constant(op, 4); call_c(jit_fpu); after_call(); q.fin &= ~fwrites(op); if ((op & 63) >= 48) t_reg = -1; return; }
		break;
	case 32: load(i, rt, rs, imm, 0, 1); return; case 36: load(i, rt, rs, imm, 0, 0); return;
	case 33: load(i, rt, rs, imm, 1, 1); return; case 37: load(i, rt, rs, imm, 1, 0); return;
	case 35: load(i, rt, rs, imm, 2, 1); return;
	case 39: load(i, rt, rs, imm, 2, 1); if (rt) { MOVI(0, 2); hi_done(rt, 2); } return;
	case 40: store(i, rt, rs, imm, 0); return; case 41: store(i, rt, rs, imm, 1); return; case 43: store(i, rt, rs, imm, 2); return;
	case 47:
		if (no_cache(op)) return;    /* the data cache; and there is no other than ours */
		save_low(); call_args(rs, imm); MOVI(rt, 5); constant(ins[i].pc, 6); call_c(jit_cache); after_call(); TST(0, 0); q_abort(); return;
	case 34: case 38: case 42: case 46: {
		if (ins[i].done) return; if (!(op & 1 << 28) && any_place(i)) return;
		if (use_tlb && slow_access(i, rs, imm)) break;
		void *f = op >> 26 == 34 ? (void *)jit_lwl : op >> 26 == 38 ? (void *)jit_lwr : op >> 26 == 42 ? (void *)jit_swl : (void *)jit_swr;
		save_low(); int h = use(rt, 2); if (h == 4) { MOV(h, 2); h = 2; }
		int b = use(rs, 0); if (h != 5 && b == 5) { MOV(b, 0); b = 0; } if (h != 5) MOV(h, 5);
		if (b != 4) MOV(b, 4); if (imm >= -128 && imm < 128) { if (imm) ADDI(imm, 4); } else { constant(imm, 0); ADD(0, 4); }
		call_c(f); after_call(); if (op >> 26 < 40 && rt) { int d = def(rt, 0); if (d) MOV(0, d); done(rt, d); } return;
	}
	case 49: case 57: {
		int k = op >> 26;
		if (slow_access(i, rs, imm)) {
			if (quick_way(rs, imm)) {
				if (k == 57) { int h = fuse(rt, 0); E(0xF01D | h << 8); E(0x025A); quick_call(i, rs, imm, 2, 1); return; }
				quick_call(i, rs, imm, 2, 0); E(0x405A); int h = fdef(rt, 0); E(0xF00D | h << 8); fdone(rt, h); return;
			}
			save_low(); if (k == 57) { int h = fuse(rt, 0); E(0xF01D | h << 8); } call_args(rs, imm);
			if (k == 57) { E(0x055A); MOVI(2, 6); call_c(jit_store); after_call(); check_failed(i); return; }
			MOVI(2, 5); constant((u32)(uintptr_t)jit_quick, 0); E(0x400B); NOP(); after_call(); check_failed(i); E(0x405A); int h = fdef(rt, 0); E(0xF00D | h << 8); fdone(rt, h); return;
		}
		if (mem_const(rs, imm, &at)) { if (k == 57) { int h = fuse(rt, 0); constant(place_of(at & ~3u), 0); E(0xF00A | 0 << 8 | h << 4); } else { constant(place_of(at & ~3u), 0); int h = fdef(rt, 0); E(0xF008 | h << 8); fdone(rt, h); } return; }
		if (!near_have(rs, imm, -128, 127, 1)) {    /* are there more like this? */
			int more = 0; for (int j = i + 1; j < nins && j < i + 24; j++) { u32 p = ins[j].op; int c = p >> 26; if ((c == 49 || c == 57 || c == 35 || c == 43) && (int)(p >> 21 & 31) == rs && (s16)p - imm < 61 && (s16)p - imm > -61) more++; if (writes(p) & BIT(rs)) break; }
			if (more > 1) near(i, rs, imm, 2);
		}
		if (near_have(rs, imm, -128, 127, 1)) {
			int h = k == 57 ? fuse(rt, 0) : fdef(rt, 0), b = near_h; if (near_k) MOVI(near_k, 0);
			if (k == 57) { E((near_k ? 0xF007 : 0xF00A) | b << 8 | h << 4); return; }
			if (near_k) E(0xF006 | h << 8 | b << 4);
			else {                                      /* is the next one there the one behind it? Then the register moves on */
				int on = 0; for (int j = i + 1; j < nins && j < i + 24; j++) { u32 p = ins[j].op; if (is_access(p) && (int)(p >> 21 & 31) == rs) { on = p >> 26 == 49 && (s16)p == imm + 4; break; } if (writes(p) & BIT(rs) || kind_of(p)) break; }
				E((on ? 0xF009 : 0xF008) | h << 8 | b << 4);
				if (on) { if (b == 1) base_k += 4; else for (int j = 0; j < nbases; j++) if (bases[j].h == b) bases[j].k += 4; }
			}
			fdone(rt, h); return;
		}
		if (k == 57) { int h = fuse(rt, 0); addr0(rs, imm, 0); E(0xF007 | 3 << 8 | h << 4); } else { addr0(rs, imm, 0); int h = fdef(rt, 0); E(0xF006 | h << 8 | 3 << 4); fdone(rt, h); }
		return;
	}
	case 53: case 61: {                             /* doubles go through r2 */
		int m = f_at(fr1() ? rt : rt & 30);
		if (slow_access(i, rs, imm)) { save_low(); call_args(rs, imm); constant(m, 5); ADD(14, 5); call_c(op >> 26 == 53 ? (void *)jit_load_two : (void *)jit_store_two); after_call(); check_failed(i); return; }
		base_reg = -1; if (mem_const(rs, imm, &at)) constant(place_of(at & ~7u), 1);
		else { int h = use(rs, 1); if (h != 1) MOV(h, 1); if (imm >= -128 && imm < 128) { if (imm) ADDI(imm, 1); } else { constant(imm, 0); ADD(0, 1); } ADD(3, 1); }
		if (op >> 26 == 53) { LDL(4, 1, 2); ctx_store(2, m); LDL(0, 1, 2); ctx_store(2, m + 4); } else { ctx_load(m + 4, 2); STL(2, 0, 1); ctx_load(m, 2); STL(2, 4, 1); }
		return;
	}
	case 55: {
		if (slow_access(i, rs, imm)) break;
		if (!rt) return;
		if (mem_const(rs, imm, &at)) { base_reg = -1; constant(place_of(at & ~7u), 1); LDL(0, 1, 2); ctx_store(2, C_HI + rt * 4); int d = def(rt, 2); LDL(4, 1, d); done(rt, d); q.wide |= BIT(rt); return; }
		int k = near(i, rs, imm, 2);
		if (k >= 0 && k < 60) { const int b = near_h; LDL(k, b, 2); ctx_store(2, C_HI + rt * 4); int d = def(rt, 2); LDL(k + 4, b, d); done(rt, d); q.wide |= BIT(rt); return; }
		addr0(rs, imm, 0); base_reg = -1; MOV(0, 1); ADD(3, 1); LDL(0, 1, 2); ctx_store(2, C_HI + rt * 4); int d = def(rt, 2); LDL(4, 1, d); done(rt, d); q.wide |= BIT(rt); return;
	}
	case 63: {
		if (slow_access(i, rs, imm)) break;
		const int is_const = mem_const(rs, imm, &at); int k = is_const ? 0 : near(i, rs, imm, 2), c = t_reg;
		if (is_const) { base_reg = -1; constant(place_of(at & ~7u), 1); near_h = 1; }
		else if (k < 0 || k >= 60) { addr0(rs, imm, 0); base_reg = -1; MOV(0, 1); ADD(3, 1); k = 0; near_h = 1; }
		const int b = near_h; int h = use(rt, 2); STL(h, k + 4, b);
		if (!rt) { STL(h, k, b); return; }
		if (q.wide & BIT(rt)) { ctx_load(C_HI + rt * 4, 2); } else if (q.konst & BIT(rt)) MOVI((s32)kval[rt] < 0 ? -1 : 0, 2); else { if (h != 2) MOV(h, 2); SHLL(2); SUBC(2, 2); c = -1; }
		STL(2, k, b); t_reg = c; return;
	}
	case 18: return;
	}
	if (!use_tlb) {
		const int c = op >> 26; if ((c == 27 || c == 45) && ins[i].done) return;
		if (c == 26 || c == 44) { const int k = other_half(i); if (k) { ins[k].done = 1; pair8 = 1; in_c(i); pair8 = 0; return; } }
	}
	in_c(i);
}

/* ---- blocks */
static int kind_of_(u32 op) {                       /* 0 plain, 1 branch with a condition, 2 fixed jump, 3 jump to a register, 4 the interpreter does it */
	switch (op >> 26) {
	case 0: switch (op & 63) { case 8: case 9: return 3; case 12: case 13: case 48: case 49: case 50: case 51: case 52: case 54: return 4; } return 0;
	case 1: return (op >> 16 & 15) < 4 ? 1 : 4;
	case 2: case 3: return 2;
	case 4: if (((op >> 21 ^ op >> 16) & 31) == 0) return 2; return 1;
	case 5: case 6: case 7: case 20: case 21: case 22: case 23: return 1;
	case 16: return op & 1 << 25 || (op >> 21 & 31) > 4 ? 4 : 0;
	case 17: return (op >> 21 & 31) == 8 ? 1 : 0;
	case 48: case 52: case 56: case 60: return 4;
	}
	return 0;
}
static int is_code(u32 pc) { return (pc & 0xC0000003) == 0x80000000 ? (pc & 0x1FFFFFFF) + 8 < rdram_size : !(pc & 3) && mem_code(pc) != ~0u; }
static u32 code_place(u32 pc) { return (pc & 0xC0000000) == 0x80000000 ? pc & 0x7FFFFF : mem_code(pc) & 0x7FFFFF; }       /* only after is_code */
static u32 code_at(u32 pc) { return RAM32(code_place(pc)); }

/* a jump to r0 remembered this block: it has to learn again where it goes, unless it has given that up, see jit_learn() */
static void forget_way(u32 *site) { site[1] = 1; if (site[4]) site[2] = (u32)(uintptr_t)jit_back, site[3] = 0; }
static void unlink_to(Block *b) {
	for (int l = b->link, next; l; l = next) { u32 *site = link_site[l]; next = link_next[l]; link_next[l] = link_free; link_free = l; nfree++; if ((uintptr_t)site & 1) forget_way((u32 *)((u8 *)site - 1)); else { site_far(site); site[0] = SITE_ALONE(site); } }
	b->link = 0;
}
static void empty(Place *t) { for (int i = 0; i < 1 << J_HASH; i++) { t[i].pc = 1; t[i].code = 0; } }
/* Blocks that somebody was sure of since all were in doubt the last time; more than fit: then all are looked at */
#define SURES 2048
static u16 sures[SURES]; static int nsures;
static void sure(int i) { if (nsures < SURES) sures[nsures] = i; nsures++; }
static void flush_all(void) {
	o = code_base; code_limit = code_end; nblocks = oldest = 1; living = nsures = 0; nlinks = 1; link_free = nfree = 0; memset(heads, 0, sizeof heads); memset(near_by, 0, sizeof near_by); memset(line_has, 0, 8 << 20 >> 8);
	for (int w = 0; w < 8; w++) if (table[w]) empty(table[w]);
	all_void = 1; jit_stats.flushes++; deaths++;
}
/* the oldest block goes for good, its number and its place are used again */
static void evict(void) {
	int k = oldest; Block *b = &blocks[k]; if (!b->dead) near_out(k);
	unlink_to(b);
	Place *t = table[b->mode] ? &table[b->mode][b->pc >> 2 & ((1 << J_HASH) - 1)] : NULL; if (t && t->pc == b->pc) { t->pc = 1; t->code = 0; }
	u16 *h = &heads[HEAD(b->pc, b->mode)]; while (*h && *h != k) h = &blocks[*h].next; if (*h) *h = b->next;
	oldest = block_next(k); living--;
}
#define LONGEST 6200                                /* a block with all its exits is shorter */
static int no_room(void) { return living >= BLOCKS - 2 || LINKS_FULL || o + LONGEST > code_limit; }
static u32 evictions;
#define STEPS 32                                    /* so much of the space is made free at once: what goes later may be used until then */
static void make_room(void) {
	if (!no_room()) return;
	const u16 *end = o; int few = living >= BLOCKS - 2 || LINKS_FULL ? living - BLOCKS / STEPS : living; evictions++; deaths++;
	if (code_limit == code_end && o + LONGEST > code_end) o = code_base;      /* begins again: from here on the limit is the oldest one */
	const u16 *want = o + (code_end - code_base) / STEPS;
	while (living && (living > few || (blocks[oldest].code >= o && blocks[oldest].code < want))) evict();
	if (!living) { flush_all(); return; }
	code_limit = blocks[oldest].code >= o ? blocks[oldest].code : code_end;
	/* jumps from code that is no more: nobody may write there later */
	const u16 *first = blocks[oldest].code; int i = oldest;
	for (int n = living; n; n--, i = block_next(i)) for (u16 *l = &blocks[i].link; *l; ) {
		const u16 *at = (const u16 *)((uintptr_t)link_site[*l] & ~1u);
		if (first < end ? at >= first && at < end : at >= first || at < end) { l = &link_next[*l]; continue; }
		int gone = *l; *l = link_next[gone]; link_next[gone] = link_free; link_free = gone; nfree++;
	}
	if (no_room()) flush_all();
}
/* games clear the whole instruction cache when they load something: only what is different then has to go */
/* what a line with code held when the blocks over it were made. Often the same program is loaded again to the same place: then
   nothing has to be searched. Is a line not in here, or did it change in between, every block over it is looked at */
static struct { u32 line, sum; } lines[8192];        /* line ~0: nobody knows */
static u32 line_sum(u32 a) { const u32 *s = &RAM32(a & ~31u); u32 h = 0; for (int i = 0; i < 8; i++) h = (h + s[i]) * 0x9E3779B1u, h ^= h >> 15; return h; }
static void mark_line(u32 a) {
	u32 l = a >> 5; int bit = 1 << (l & 7), k = l & 8191;
	if (!(line_has[l >> 3] & bit)) { line_has[l >> 3] |= bit; lines[k].line = l; lines[k].sum = line_sum(a); }
	else if (lines[k].line == l && lines[k].sum != line_sum(a)) lines[k].line = ~0u;
}
#define SEEN(b, a) for (int k_ = 0; k_ < (b)->looks; k_++) for (u32 m_ = seen_of(b)[k_], a = ((b)->look + k_ * 32) << 2; m_; m_ >>= 1, a += 4) if (m_ & 1)
static void mark_seen(const Block *b) { u32 l = ~0u; SEEN(b, a) if (a >> 5 != l) mark_line(a), l = a >> 5; }
static u32 sum_of(const Block *b) {
	const Part *part = part_of(b); const u32 *seen = seen_of(b);
	u32 x = 0, y = 0; for (int p = 0; p < b->parts; p++) { const u32 *s = &RAM32(AT(part[p])); for (int n = part[p].n; n > 0; n--) { x += *s++; y += x; } }
	const u32 *s = &RAM32(b->look << 2); for (int k = 0; k < b->looks; k++, s += 32) { const u32 *w = s; for (u32 m = seen[k]; m; m >>= 1, w++) if (m & 1) { x += *w; y += x; } }
	return y ^ (x << 13 | x >> 19);
}
/* A dead one stays in its list: often the same program comes back, and then it only has to be found again (see revive()) */
static void forget_block(int i) {
	Block *b = &blocks[i]; if (!b->dead) near_out(i);
	b->dead = 1; deaths++; unlink_to(b);
	Place *t = table[b->mode] ? &table[b->mode][b->pc >> 2 & ((1 << J_HASH) - 1)] : NULL; if (t && t->pc == b->pc) { t->pc = 1; t->code = 0; }
}
/* Many programs empty the instruction cache first and then write the new program. So what is the same now can be different when
 * it is used the next time: these blocks are looked at then */
static void doubt(int i) {
	Block *b = &blocks[i]; if (b->dead || b->doubt) return; b->doubt = 1; unlink_to(b);
	Place *t = table[b->mode] ? &table[b->mode][b->pc >> 2 & ((1 << J_HASH) - 1)] : NULL; if (t && t->pc == b->pc) { t->pc = 1; t->code = 0; }
}
static u32 later_from, later_to;                    /* lines that were still the same */
static void later(void) {
	u32 from = later_from, to = later_to; if (!to) return; later_to = 0;
	Walk w = walk_from(from, to); for (int i; (i = walk(&w)); ) doubt(i);
}
static void forget(u32 from, u32 to) {
	if (from == 2) { later(); return; }
	if (from == ~0u) { if (!use_tlb) { use_tlb = 1; flush_all(); } return; }
	if (to == ~0u) { if (!all_void) flush_all(); return; }
	if (from == 1) { 
		if (all_void) nsures = 0;
		if (nsures > SURES) for (int n = living, i = oldest; n; n--, i = block_next(i)) doubt(i); else for (int k = 0; k < nsures; k++) doubt(sures[k]);
		nsures = 0; later_to = 0; return;
	}
	u32 lo = ~0u, hi = 0;
	for (u32 a = from & ~31u; a < to && a < rdram_size; ) {
		if (!(a & 255) && to - a >= 256 && !line_has[a >> 8]) { a += 256; continue; }
		u32 l = a >> 5;
		if (line_has[l >> 3] & 1 << (l & 7) && (lines[l & 8191].line != l || lines[l & 8191].sum != line_sum(a))) {
			line_has[l >> 3] &= ~(1 << (l & 7)); slow_at[l & 8191] = 0; if (lines[l & 8191].line == l) lines[l & 8191].line = ~0u;
			if (lo == ~0u) lo = a; hi = a + 32;
		} else if (to - from == 32 && line_has[l >> 3] & 1 << (l & 7)) { if (later_to != a) { later(); later_from = a; } later_to = a + 32; }
		a += 32;
	}
	if (lo == ~0u) return;
	from = lo; to = hi;                              /* whole lines: what is left over them afterwards is right as it is now */
	Walk w = walk_from(from, to);
	for (int i; (i = walk(&w)); ) {
		Block *b = &blocks[i]; const Part *part = part_of(b);
		int in = 0; for (int p = 0; p < b->parts; p++) in |= AT(part[p]) < to && AT(part[p]) + part[p].n * 4 > from;
		if (!in && (b->look << 2) < to && ((b->look + b->looks * 32) << 2) > from) SEEN(b, at) in |= at < to && at + 4 > from;
		if (in) { int p;
			if (sum_of(b) != b->sum) forget_block(i);
			else for (p = 0; p < b->parts; p++) for (u32 a = AT(part[p]) & ~31u; a < AT(part[p]) + part[p].n * 4; a += 32) mark_line(a);
			if (!b->dead) mark_seen(b);
		}
	}
}

/* a page of translated addresses is somewhere else now */
static int block_in(const Block *b, u32 from, u32 to) {
	const Part *part = part_of(b); for (int p = 0; p < b->parts; p++) if (AT(part[p]) < to && AT(part[p]) + part[p].n * 4 > from) return 1;
	if ((b->look << 2) < to && ((b->look + b->looks * 32) << 2) > from) SEEN(b, at) if (at < to && at + 4 > from) return 1;
	return 0;
}
static void bury(int k) {                          /* for good: it is not found again, though the program is the same */
	Block *b = &blocks[k]; if (b->dead == 2) return; if (!b->dead) forget_block(k); b->dead = 2;
	u16 *h = &heads[HEAD(b->pc, b->mode)]; while (*h && *h != k) h = &blocks[*h].next; if (*h) *h = b->next;
}
static void forget_at(u32 at) { Walk w = walk_from(at, at + 4); for (int i; (i = walk(&w)); ) if (block_in(&blocks[i], at, at + 4)) bury(i); }
static void moved(u32 frame) { Walk w = walk_from(frame, frame + 4096); for (int i; (i = walk(&w)); ) if (block_in(&blocks[i], frame, frame + 4096)) forget_block(i); }
/* the interpreter had to do this access because of its address: from now on it is a call */
static SMALL void note_access(u32 pc) {
	if (!is_code(pc)) return;
	u32 op = code_at(pc), at = code_place(pc); if (!is_access(op) || cpu.lo[op >> 21 & 31] & 0x80000000 || slow_at[at >> 5 & 8191] & 1 << (at >> 2 & 7)) return;
	slow_at[at >> 5 & 8191] |= 1 << (at >> 2 & 7);
	/* what follows with the same register will be no different */
	for (int k = 1, r = op >> 21 & 31; k < 24 && !(writes(op) & BIT(r)) && (pc + k * 4) & 4095; k++) { op = RAM32(at + k * 4); if (kind_of(op) == 3) break; if (is_access(op) && (int)(op >> 21 & 31) == r) slow_at[(at + k * 4) >> 5 & 8191] |= 1 << ((at >> 2) + k & 7); }
	Walk w = walk_from(at, at + 4); for (int i; (i = walk(&w)); ) if (block_in(&blocks[i], at, at + 4)) forget_block(i), blocks[i].dead = 2;
}
static int used_loop;
static int bad_slot(u32 slot) { return kind_of(slot) || (slot >> 26 == 16 && (slot >> 21 & 31) >= 4 && !only_kept(slot)) || (slot >> 26 == 47 && !no_cache(slot)); }
/* Short functions that call nothing become a part of the block: how many instructions until this one returns? 0: too many, or something else */
#define SHORT 12
#define SKIPS 50                                     /* so far ahead a jump inside of a block may go, see find_skips() */
#define RETURNS 0x03E00008u                         /* jr r31 */
static int short_call(u32 pc, u32 from) {           /* translated addresses only within the caller's page: another one may be somewhere else later, or not there */
	if ((from & 0xC0000000) != 0x80000000 && (from ^ (from + 8)) >> 12) return 0;
	for (int n = 0; n < SHORT; n++, pc += 4) {
		if ((pc & 0xC0000000) != 0x80000000 && ((pc ^ from) >> 12 || ((pc + 4) ^ from) >> 12)) return 0;
		if (!is_code(pc) || !is_code(pc + 4)) return 0;
		u32 op = code_at(pc); int k = kind_of(op);
		if (op == RETURNS) return bad_slot(code_at(pc + 4)) || writes(code_at(pc + 4)) & BIT(31) ? 0 : n + 2;
		if (k > 1 || writes(op) & BIT(31) || (k && ((s16)op <= 0 || (op >> 26 == 1 && op >> 20 & 1)))) return 0;
	}
	return 0;
}
/* where the program at pc is, NULL: nowhere. The last page is kept, while one block is collected */
static u32 fetch_page; static const u8 *fetch_at;
static const u32 *fetch_new(u32 pc) {
	if (!is_code(pc)) return NULL;
	u32 at = code_place(pc), page = at & ~4095u; if (page + 4096 + 8 < rdram_size) fetch_page = pc >> 12, fetch_at = rdram + page;
	return &RAM32(at);
}
static inline const u32 *fetch(u32 pc) { return pc >> 12 == fetch_page && !(pc & 3) ? (const u32 *)(fetch_at + (pc & 4095)) : fetch_new(pc); }
static inline void add_ins(const Known *k, u32 op, u32 pc, int slot) {
	typeof(&ins[0]) x = &ins[nins++]; x->op = op; x->pc = pc; x->slot = slot; x->last = 0; x->k = k->k; x->is = k->is; x->r = k->r; x->w = k->w; x->fr = k->fr; x->fw = k->fw; x->skip = x->join = x->ends = x->trap = 0;
}
static void collect(u32 pc) {
	u32 back = 0, seen[PARTS], ahead_[16]; int na = 0; int parts = 0; nins = 0; loop_pc = 0; fall_pc = pc; seen[parts++] = pc; fetch_page = ~0u;
	while (ins[nins].last = 0, nins < most) {
		const u32 *at = fetch(pc); if (!at || ((pc & 4095) == 4092 && !is_code(pc + 4)) || (u32)((const u8 *)at - rdram) + 12 >= rdram_size) { fall_pc = pc; return; }
		u32 op = *at; const Known *kn = known_op(op); int k = kn->k; const int far = (pc & 0xC0000000) != 0x80000000;      /* the next page may be anywhere */
		if (far && nins && !(pc & 4095) && pc != seen[parts - 1]) { fall_pc = pc; return; }
		if (far && k && (pc & 4095) == 4092) { ins[nins].op = op; ins[nins].last = 4; fall_pc = pc; return; }
		OTHER_PAGE(pc);
		add_ins(kn, op, pc, 0);
		if (k == 0) { pc += 4; fall_pc = pc; continue; }
		if (k == 4) { nins--; ins[nins].last = 4; fall_pc = pc; return; }               /* its command stays in ins[nins].op */
		u32 slot = (pc & 4095) == 4092 ? code_at(pc + 4) : at[1];
		if (k == 1 && checks(op, slot)) { add_ins(known_op(0), 0, pc + 4, 1); ins[nins - 2].trap = 1; pc += 8; fall_pc = pc; continue; }
		if (bad_slot(slot)) { nins--; fall_pc = pc; ins[nins].last = 4; return; }      /* strange: the interpreter does both */
		add_ins(known_op(slot), slot, pc + 4, 1);
		if (k == 1) {
			u32 to = pc + 4 + ((s32)(s16)op << 2); if (to == seen[0] && parts == 1) { loop_pc = to; }
			pc += 8; fall_pc = pc;
			if ((s16)op > 1 && (s16)op <= SKIPS && na < 16) ahead_[na++] = to;
			if (to == seen[0]) { ins[nins].last = 0; return; }      /* what is left there from an earlier block is not meant */
			continue;
		}
		/* the block ends here, but something before jumps to what is behind it: that belongs to it, too */
		int more = 0; if (!back && nins < most) for (int i = 0; i < na; i++) more |= ahead_[i] == pc + 8 || (ahead_[i] == pc + 12 && (pc & 4095) < 4080 && !kind_of(at[2]));      /* +12: compilers leave one behind that nobody runs */
#define GO_ON() { ins[nins - 2].ends = 1; pc += 8; fall_pc = pc; continue; }
		if (k == 2) {
			u32 to = op >> 26 == 4 ? pc + 4 + ((s32)(s16)op << 2) : ((pc + 4) & 0xF0000000) | op << 6 >> 4;
			if (op >> 26 == 3 && !back && parts + 2 <= PARTS && !(writes(slot) & BIT(31))) {
				int n = short_call(to, pc); if (n && nins + n < most - 2) { back = pc + 8; seen[parts++] = to; pc = to; fall_pc = pc; continue; }
			}
			if (more) { if (op >> 26 != 3 && to == seen[0] && parts == 1) loop_pc = to; else if (op >> 26 != 3 && to > pc + 8 && to <= pc + 4 + SKIPS * 4 && na < 16) ahead_[na++] = to; GO_ON(); }
			if (op >> 26 == 3 || parts == PARTS || nins > most - 12) { fall_pc = 1; return; }
			for (int i = 0; i < nins; i++) if (ins[i].pc == to) { if (to == seen[0] && parts == 1) loop_pc = to; fall_pc = 1; return; }
			seen[parts++] = to; pc = to; fall_pc = pc; continue;
		}
		if (op == RETURNS && back) { seen[parts++] = pc = back; back = 0; fall_pc = pc; continue; }
		if (more) GO_ON();
		fall_pc = 1; return;
	}
}

static int spin(void) {                             /* a loop that only waits: it reads memory, calculates nothing from the round before, and writes nothing */
	u32 set = 0, need = 0;
	for (int i = 0; i < nins; i++) {
		u32 op = ins[i].op; int c = op >> 26;
		if (c >= 40 && c != 48 && c != 49 && c != 55) return 0; if (c == 17 || c == 16) return 0;
		need |= reads(op) & ~set; set |= writes(op);
	}
	return !(need & set & ~1u);
}

/* tests the condition; what is returned: T must be this for the jump. 2, 3: never, always */
static int condition(int i) {
	u32 op = ins[i].op; int rs = op >> 21 & 31, rt = op >> 16 & 31, c = op >> 26;
	if (c == 17) { if (t_reg != 32) { ctx_load(C_FCC, 2); TST(2, 2); t_reg = -1; return !(rt & 1); } return rt & 1; }
	if (c == 1) {
		int ge = rt & 1;
		if (!rs) return ge ? 3 : 2;
		if (q.wide & BIT(rs)) { ctx_load(C_HI + rs * 4, 2); CMPPZ(2); t_reg = -1; return ge; }
		int h = use(rs, 2); CMPPZ(h); t_reg = -1; return ge;
	}
	c &= 15;
	if (c == 4 || c == 5) {
		if (rs == rt) return c == 4 ? 3 : 2;
		if (!rt || !rs) {
			int r = rs | rt;
			if (t_reg == r) return c == 5;
			if (q.wide & BIT(r)) { ctx_load(C_HI + r * 4, 2); int h = q.in & BIT(r) && host[r] >= 0 ? host[r] : -1; if (h < 0) { MOV(2, 1); base_reg = -1; h = use(r, 2); if (h == 2) OR(1, 2); else { OR(h, 1); MOV(1, 2); } } else OR(h, 2); TST(2, 2); t_reg = -1; return c == 4; }
			int h = use(r, 2); TST(h, h); t_reg = -1; return c == 4;
		}
		if (q.wide & (BIT(rs) | BIT(rt))) {
			hi_of(rs, 1); hi_of(rt, 2); base_reg = -1; XOR(1, 2); int a = use(rs, 1), b = use(rt, a == 1 ? 0 : 1); if (a == b) FAR();
			if (a == 1 || b == 1) { int z = a == 1 ? b : a; XOR(z, 1); } else { if (a) { MOV(a, 1); XOR(b, 1); } else { MOV(b, 1); XOR(a, 1); } }
			OR(1, 2); TST(2, 2); t_reg = -1; return c == 4;
		}
		int a = use(rs, 2), b = use(rt, a == 2 ? 0 : 2); CMPEQ(a, b); t_reg = -1; return c == 4;
	}
	/* blez, bgtz */
	if (!rs) return c == 6 ? 3 : 2;
	if (q.wide & BIT(rs)) {                         /* > 0: the upper half is, or it is 0 and the lower is not */
		ctx_load(C_HI + rs * 4, 2); int h = q.in & BIT(rs) && host[rs] >= 0 ? host[rs] : (base_reg = -1, use(rs, 1));
		if (h != 1) { MOV(h, 1); base_reg = -1; } TST(1, 1); MOVT(1); MOVI(1, 0); XOR(0, 1); OR(1, 2);       /* 1 at the end if there is anything below */
		CMPPL(2); t_reg = -1; return c == 7;
	}
	int h = use(rs, 2); CMPPL(h); t_reg = -1; return c == 7;
}
static int slot_harmless(int i) {                   /* can the slot come before the condition is tested? */
	u32 b = ins[i].op, s = ins[i + 1].op;
	if (!s) return 1; if (writes(s) & reads(b)) return 0; if (b >> 26 == 17 && s >> 26 == 17 && ((s & 63) >= 48 || (s >> 21 & 31) == 6)) return 0;      /* a comparison, or ctc1: it is a new condition */
	return 1;
}

static int is_fpu(u32 op) { int c = op >> 26; return c == 17 || c == 49 || c == 53 || c == 57 || c == 61; }
static void may_fpu(u32 pc) { if (cpu.cop0[C0_STATUS] & ST_CU1) return;      /* another one is made for when it has not */
	                      /* has the program the FPU? Before the first instruction that needs it; if not, the interpreter raises the exception */
	constant((u32)(uintptr_t)&cpu.cop0[C0_STATUS], 0); E(0x6002); E(0x4008); CMPPZ(0); t_reg = -1; out(1, pc, X_INTERP, -1);
}
/* 'again: cache (data), at; sltu $1, at, end; bnez $1, again; addiu at, at, 16' does nothing here but takes time: most of it at once */
static int cleans(u32 pc) {
	u32 a = code_at(pc), b = code_at(pc + 4), c = code_at(pc + 8), d = code_at(pc + 12); int r = a >> 21 & 31;
	return a >> 26 == 47 && (a >> 16 & 3) == 1 && b >> 26 == 0 && (b & 0x7FF) == 43 && (int)(b >> 21 & 31) == r && (b >> 11 & 31) == 1 && r > 1 && (b >> 16 & 31) > 1 && (int)(b >> 16 & 31) != r
	    && c == (5u << 26 | 1 << 21 | 0xFFFD) && d == (9u << 26 | (u32)r << 21 | (u32)r << 16 | 16);
}
static void skip_cleaning(u32 pc) {                 /* the registers are where they are in the loop; the last time is left for the loop itself */
	u32 op = code_at(pc + 4); int r = host[op >> 21 & 31], e = host[op >> 16 & 31]; if (r < 0 || e < 0) return;
	E(0x3002 | r << 8 | e << 4); u16 *none = o; E(0x8900);                       /* cmp/hs: at the end already? */
	MOV(e, 0); SUB(r, 0); E(0x4009); E(0x4009); u16 *late;
	if (cpi == 3) {                                 /* all or nothing: 12 cycles each */
		MOV(0, 2); ADD(0, 2); ADD(0, 2); E(0x4208); E(0x3002 | 2 << 8 | 12 << 4); late = o; E(0x8900);
	} else {                                        /* as many as there is time for, 8 or 16 */
		MOV(12, 2); E(0x4209); if (cpi == 2) SHLR(2); else E(0x4209); ADDI(-1, 2);
		CMPGT(2, 0); E(0x8B00); MOV(2, 0);           /* bf over it */
		CMPPL(0); late = o; E(0x8B00); MOV(0, 2); E(0x4208); if (cpi == 2) SHLL(2); else E(0x4208);
	}
	E(0x4008); E(0x4008); ADD(0, r); SUB(2, 12);
	*none |= (int)(o - none) - 2; *late |= (int)(o - late) - 2; t_reg = -1;
}
/* A loop that waits, in one block or, with jumps in it, in several. It writes nothing, and nothing is counted from round to round */
static int is_back(u32 op) { int c = op >> 26; return op >> 15 & 1 && ((c >= 4 && c < 8) || (c >= 20 && c < 24) || (c == 1 && (op >> 16 & 31) < 4)); }       /* a jump back with a condition */
static int asks(u32 pc) {                           /* by calling a function, for ever or as long as it says so: many do that when there is nothing to do */
	for (int i = 0, calls = 0; i < 10; i++) {
		u32 at = pc + i * 4; if (!is_code(at) || !is_code(at + 4)) return 0;
		u32 op = code_at(at); int c = op >> 26, f = op & 63;
		if (c == 2 || op >> 16 == 0x1000) return calls && !code_at(at + 4) && pc == (c == 2 ? ((at + 4) & 0xF0000000) | op << 6 >> 4 : at + 4 + (u32)(s16)op * 4);
		if (is_back(op)) return calls && !code_at(at + 4) && pc == at + 4 + (u32)(s16)op * 4;
		if (c == 3 || (!c && f == 9)) calls++; else if (c >= 40 || (c >= 16 && c < 24) || (c && c < 8) || (!c && f >= 8 && f < 32)) return 0;
	}
	return 0;
}
/* The same with a number of the FPU: lwc1, c.eq.s, nop, bc1f to the start, nop */
static int waits_float(u32 pc) {
	if (!is_code(pc) || !is_code(pc + 16) || (pc & 4095) > 4076) return 0;
	const u32 *p = &RAM32(code_place(pc)), c = p[1], f = p[0] >> 16 & 31; return p[0] >> 26 == 49 && (c & 0xFFE007FF) == 0x46000032 && (c >> 11 & 31) != (c >> 16 & 31) && ((c >> 11 & 31) == f || (c >> 16 & 31) == f) && !p[2] && p[3] == 0x4500FFFC && !p[4];
}
static int waits(u32 pc) {
	u32 set = 0, need = 0; int loads = 0;
	if ((pc & 0xC0000000) != 0x80000000) return 0;
	if (asks(pc) || waits_float(pc)) return 1;
	for (int i = 0; i < 32; i++) {
		if (!is_code(pc + i * 4)) return 0;
		u32 op = code_at(pc + i * 4); int c = op >> 26, k = kind_of(op); if (c == 2 || k == 3 || k == 4 || (c >= 16 && c < 20) || c >= 40) return 0;
		loads += c >= 32; need |= reads(op) & ~set; set |= writes(op); if (need & set & ~1u) return 0;
		if (k && c != 3) { s32 d = (s16)op + 1; if (d < -i) return 0; if (d == -i) { u32 slot = code_at(pc + i * 4 + 4); if (c >= 20 && slot >> 26 == 35 && !(reads(slot) & (set | writes(slot)))) return 1;      /* asks in the slot of a likely jump */
			return loads && !(reads(slot) & writes(slot)) && slot >> 26 < 16; } }
	}
	return 0;
}
static u32 works[64];                               /* loops that look like waiting but never were: they are made again without this */
static void forget_at(u32 at);
/* The program is at top. A round is only thought through: if it comes back, has read nothing that it changed and has written nothing that
 * was not there, the next one is the same. (What nobody reads any more may be old in cpu.lo.) More rounds: the first ones may still
 * put their registers on the stack. There may be a small loop inside that comes by, too: then it is the same only after a few times.
 * sure: it must be the same as now, and nothing is written.
 * Some count in memory meanwhile, or stir the random numbers: x = x * 1103515245 + 12345, or * 20077, or
 * (4 * x + 2) * (4 * x + 3) / 4. That is no change as long as nobody
 * looks at what comes of it. And a loop that no condition ends may count in registers */
static struct { u32 at, by, add; } counts[4];       /* what is counted: x = x * by + add (by is 0: the other one), how many of these, and the instructions of a round */
static int ncounts, round_;
static u32 next_of(u32 x, u32 by, u32 add) { return by ? x * by + add : (4 * x + 2) * (4 * x + 3) >> 2; }
static int circles(u32 top, int sure_) {
	int came = 0, next = 1, again = 0, from = 0, endless = 1, has_lo = 0; u32 random = 0, lo = 0; ncounts = 0;      /* random: registers that come of it */
	u32 r[32], was[32], pc = top, to = 0, need = 0, set = 0, ever = 0; int slot = 0, kept = 0, wrote = 0; struct { u32 at, v; } keep[8]; memcpy(r, cpu.lo, sizeof r); r[0] = 0; memcpy(was, r, sizeof r);
	if (waits_float(top)) {
		const u32 op = code_at(top), c = code_at(top + 4), at = r[op >> 21 & 31] + (s16)op, f = op >> 16 & 31, o = (c >> 11 & 31) == f ? c >> 16 & 31 : c >> 11 & 31;
		if ((at & 0xC0000003) != 0x80000000 || (at & 0x1FFFFFFF) >= rdram_size || !(cpu.cop0[C0_STATUS] & 0x20000000)) return 0;
		union { u32 u; float f; } x = { RAM32(at & 0x1FFFFFFF) }, y = { cpu_float(o) }; return x.f != y.f;
	}
	for (int i = 0; i < (ncounts || !sure_ ? 240 : 128); i++) {
		if (!is_code(pc)) return 0;
		u32 op = code_at(pc); int c = op >> 26, f = op & 63, sa = op >> 6 & 31; u32 a = r[op >> 21 & 31], b = r[op >> 16 & 31], v, at; s32 im = (s16)op; int d = op >> 16 & 31, go = -1, likely = c >= 20 || (c == 1 && d > 1);
		u32 asked = reads(op) & ~set & ~1u; need |= asked; set |= writes(op); const int of = (reads(op) & random) != 0; if (of && (c >= 32 ? c != 43 : c && c < 8)) return 0; if (c && c < 8 && c != 2 && c != 3 && !(c == 4 && !((op >> 21 ^ op >> 16) & 31))) endless = 0;
		if (c >= 20 && c < 24) endless = 0;
		if (of && !c && (f == 8 || f == 9)) return 0; random = of ? random | writes(op) : random & ~writes(op);
		if (cpu.wide) EACH(k, asked & ~ever) if (cpu.hi[k] != (u32)((s32)cpu.lo[k] >> 31)) return 0;       /* a real number of 64 bits */
		switch (c) {
		case 2: case 3: if (slot) return 0; if (c == 3) r[31] = pc + 8; to = ((pc + 4) & 0xF0000000) | op << 6 >> 4; slot = 1; pc += 4; continue;
		case 0: d = op >> 11 & 31; switch (f) {
			case 8: case 9: if (slot) return 0; endless = 0;      /* a function that is done twice comes by here, too, and goes back to another place */
				if (f == 9 && d) r[d] = pc + 8; to = a; slot = 1; pc += 4; continue;
			case 0: v = b << sa; break; case 2: v = b >> sa; break; case 3: v = (u32)((s32)b >> sa); break; case 4: v = b << (a & 31); break; case 6: v = b >> (a & 31); break; case 7: v = (u32)((s32)b >> (a & 31)); break;
			case 24: case 25: lo = a * b; has_lo = of ? 2 : 1; v = 0; d = 0; break; case 18: if (!has_lo) return 0; if (has_lo == 2) random |= BIT(d); v = lo; break; case 33: v = a + b; break; case 35: v = a - b; break; case 36: v = a & b; break; case 37: v = a | b; break;
			case 38: v = a ^ b; break; case 39: v = ~(a | b); break; case 42: v = (s32)a < (s32)b; break; case 43: v = a < b; break; default: return 0; } break;
		case 1: if (d > 3) return 0; go = d & 1 ? (s32)a >= 0 : (s32)a < 0; v = 0; d = 0; break;
		case 4: case 20: go = a == b; v = 0; d = 0; break; case 5: case 21: go = a != b; v = 0; d = 0; break;
		case 6: case 22: go = (s32)a <= 0; v = 0; d = 0; break; case 7: case 23: go = (s32)a > 0; v = 0; d = 0; break;
		case 9: v = a + im; break; case 10: v = (s32)a < im; break; case 11: v = a < (u32)im; if (im == 1 && !v) random &= ~BIT(d); break;      /* an overflow of the number: there is none, see jit_wait() */ case 12: v = a & (u16)im; break; case 13: v = a | (u16)im; break; case 14: v = a ^ (u16)im; break; case 15: v = (u32)im << 16; break;
		case 32: case 33: case 35: case 36: case 37: at = a + im; if ((at & 0xC0000000) != 0x80000000 || (at &= 0x1FFFFFFF) >= rdram_size || at & (c == 35 ? 3 : c & 1)) return 0;
			for (int k = 0; k < ncounts; k++) if (counts[k].at == (at & ~3u)) random |= BIT(d);
			v = RAM32(at & ~3u); for (int k = 0; k < kept; k++) if (keep[k].at == (at & ~3u)) v = keep[k].v;
			if (c != 35) { v >>= (c & 1 ? 2 - (at & 2) : 3 - (at & 3)) * 8; v = c == 33 ? (u32)(s16)v : c == 37 ? (u16)v : c == 32 ? (u32)(s8)v : (u8)v; } break;
		case 40: case 41: case 43: { at = a + im; d = 0; v = 0; if ((at & 0xC0000000) != 0x80000000 || (at &= 0x1FFFFFFF) >= rdram_size || at & (c == 43 ? 3 : c & 1)) return 0;
			if (c != 43) {
				const int by = (c == 41 ? 2 - (at & 2) : 3 - (at & 3)) * 8; const u32 part = (c == 41 ? 0xFFFFu : 0xFFu) << by; at &= ~3u;
				u32 old = RAM32(at); for (int k = 0; k < kept; k++) if (keep[k].at == at) old = keep[k].v;
				b = (old & ~part) | (b << by & part);
			} else if (b != RAM32(at)) {
				int held = 0; for (int k = 0; k < kept; k++) held |= keep[k].at == at;
				const u32 was_ = RAM32(at), by = b == was_ * 20077u + 12345 ? 20077 : b == was_ * 1103515245u + 12345 ? 1103515245 : b == next_of(was_, 0, 0) ? 0 : 1, add = by ? b - was_ * by : 0; int k = 0; while (k < ncounts && counts[k].at != at) k++;
				if (k < ncounts && (counts[k].by != by || counts[k].add != add)) return 0;
				if (k < ncounts || ((by != 1 || add - 1 < 16) && k < 4 && !held)) { if (k == ncounts) { ncounts++; counts[k] = (__typeof__(counts[0])){ at, by, add }; again = 1; random |= BIT(op >> 16 & 31); } break; }
			}
			if (of) return 0; for (int k = 0; k < ncounts; k++) if (counts[k].at == at) return 0;
			int k = 0; while (k < kept && keep[k].at != at) k++; if ((k < kept ? keep[k].v : RAM32(at)) == b) break;
			if (sure_ || k == 8) return 0; keep[k].at = at; keep[k].v = b; if (k == kept) kept++; wrote = 1; } break;
		default: return 0;
		}
		if (d) r[d] = v;
		if (go >= 0) { if (slot) return 0; if (!go) { pc += likely ? 8 : 4; continue; } to = pc + 4 + im * 4; slot = 1; pc += 4; continue; }
		pc += 4; if (slot) { slot = 0; pc = to; }
		if (pc == top) {
			round_ = i + 1 - from; from = i + 1; if (endless && !wrote && !again) return 1;
			const u32 both = need & set & ~1u; int other = wrote; EACH(k, both) if (r[k] != was[k]) other = 1; if (again) { again = 0; other = 1; }      /* it may change what it needs, when that is the same again in the end */
			if (!other) return 1; if (++came == (sure_ ? 12 : 17)) return 0;
			if (!sure_ && came == next) { next *= 2; memcpy(was, r, sizeof r); ever |= set; need = set = 0; wrote = 0; }
		}
	}
	return 0;
}
/* Who waits is there when an event comes: that is where to look for other ways of waiting, with functions and a stack */
static u32 stands[64];
static void look_where(void) {
	static u32 turn; if (++turn & 63) return;
	const u32 pc = cpu.pc; if (cpu.npc != pc + 4 || cpu.wide || (pc & 0xC0000000) != 0x80000000 || stands[pc >> 2 & 63] == pc || works[pc >> 2 & 63] == pc || !circles(pc, 0)) return;
	stands[pc >> 2 & 63] = pc; forget_at(code_place(pc));
}
int jit_wait(u32 top) {
	static struct { u32 pc, rest, vain; } not[16]; __typeof__(not[0]) *n = &not[top >> 2 & 15]; if (n->pc == top && n->rest & 63) { n->rest++; return 0; }
	if (cpu.left <= 0) return 0;
	if (circles(top, 1)) {
		const u32 times = (u32)cpu.left / (u32)(round_ * cpi); for (int k = 0; k < ncounts; k++) if (counts[k].by == 1 && RAM32(counts[k].at) + times * counts[k].add < RAM32(counts[k].at)) return 0;
		for (int k = 0; k < ncounts; k++) { u32 x = RAM32(counts[k].at); if (counts[k].by == 1) x += times * counts[k].add; else for (int j = (times & 31) + 1; j; j--) x = next_of(x, counts[k].by, counts[k].add); RAM32(counts[k].at) = x; }
		n->pc = 0; n->vain = 0; cpu.left = 0; cpu.pc = top; cpu.npc = top + 4; return 1; }
	if (n->pc != top) { n->pc = top; n->rest = 60; n->vain = 0; } n->rest++;
	if (++n->vain > 40) { n->pc = 0; works[top >> 2 & 63] = top; forget_at(code_place(top)); return go_on_at(top - 4); }
	return 0;
}
/* ---- jumps ahead inside of a block: a few instructions are left out, and the registers stay where they are.
 * What is known at the first of these jumps holds where it arrives, too: who comes there on another way brings everything into that order.
 * Where this is not possible (numbers of 64 bits on one of the ways) the block is made without them */
#define JOINS 8
static struct { State s; int at, n, cu1, reached; struct { u16 *at; int far; } from[6]; } joins[JOINS]; static int njoins, join_mode;      /* 1: with far jumps, 2: none at all */
#define NO_JOIN() longjmp(too_long, 4)
#define JOIN_FAR() longjmp(too_long, 3)
static void find_skips(void) {
	njoins = 0; if (wide_mode || join_mode == 2) return;
	for (int i = 0; i + 3 < nins; i++) {
		u32 op = ins[i].op; int c = op >> 26, d = c == 2 ? (int)(((ins[i].pc + 4) & 0xF0000000) | op << 6 >> 4) - (int)(ins[i].pc + 4) : (s16)op * 4; if (d & 3) continue; d >>= 2;
		if (!(ins[i].k == 1 || (ins[i].k == 2 && ins[i].ends && c != 3)) || d < (c >= 20 ? 1 : 2) || d > SKIPS || (c == 1 && op >> 20 & 1)) continue;
		int to = i + 1 + d, k = i + 1; if (to >= nins || ins[to].slot) continue;
		while (k < to && (ins[k].k < 2 || ins[k].ends) && ins[k].pc == ins[i].pc + (k - i) * 4) k++;
		if (!(cpu.cop0[C0_STATUS] & ST_CU1)) for (int m = i + 1; m < to; m++) if (ins[m].is & I_FPU) k = 0;        /* what is left out needs no FPU */
		if (k < to || ins[to].pc != ins[i].pc + (to - i) * 4) continue;
		int n = 0; while (n < njoins && joins[n].at != to) n++; if (n == JOINS || (n < njoins && ins[to].join == 6)) continue;
		if (n == njoins) { joins[n].at = to; joins[n].n = joins[n].reached = 0; njoins++; }
		ins[i].skip = to; ins[to].join++;
	}
}
static int join_of(int at) { int n = 0; while (joins[n].at != at) n++; return n; }
static SMALL void join_order(int n) {                     /* from here the way goes on at this place */
	State *j = &joins[n].s; u32 none = q.none | j->none, m;
	q.in &= ~none; q.dirty &= ~none; q.konst &= ~none; q.wide &= ~none; j->in &= ~none; j->dirty &= ~none; j->konst &= ~none; j->wide &= ~none; j->none = none; q.none = 0;
	if (q.wide != j->wide) NO_JOIN();
	if (q.mac != j->mac) {                          /* 1 and 3 are 0, too, if nobody relies on more; the others have to be stored */
		if (q.mac == 2 || q.mac == 4) { if (mac_dead(ins[joins[n].at].pc)) q.mac = 1; else mac_store(); }
		if (j->mac == 2 || j->mac == 4) NO_JOIN();
		if (q.mac != j->mac) j->mac = q.mac && j->mac ? 3 : 0;
	}
	EACH(i, j->konst) if (!(q.konst & BIT(i)) || kval[i] != j->val[i]) NO_JOIN();
	m = q.konst & ~j->konst;
	EACH(i, m) { if (j->in & BIT(i)) use(i, 0); else write_back(BIT(i)); q.konst &= ~BIT(i); }
	write_back(q.in & ~j->in & ~j->konst); q.in &= j->in;
	m = j->in & ~q.in; EACH(i, m) use(i, 0);
	fp_store(q.fin & ~j->fin); q.fin &= j->fin; m = j->fin & ~q.fin; EACH(i, m) fuse(i, 0);
	j->dirty |= q.dirty; j->fdirty |= q.fdirty; j->direct &= q.direct;
	int d = q.cycles - j->cycles; if (d > 0) cycles_off(d); for (; d < 0; d += 120) ADDI(d < -120 ? 120 : -d, 12);
	q.none = none;
}
static SMALL void skip_ahead(int i, int want, int likely_) {      /* the jump at i is done when T is want; the slot was done before, except for a likely one */
	int n = join_of(ins[i].skip); State *j = &joins[n].s; int first = !joins[n].n;
	if (first) {
		/* what is written on any way that meets this one: also before a jump that arrives behind this one, and up to where one goes that starts before the end */
		u32 w = 0; int from = i + (likely_ ? 1 : 2), to = ins[i].skip, mac = 0;
		for (int k = i - 1; k >= 0; k--) if (ins[k].skip > i && ins[k].skip < ins[i].skip) from = k + 1;
		for (int k = i + 1; k < to; k++) if (ins[k].skip > to) to = ins[k].skip;
		for (int k = from; k < to; k++) { w |= ins[k].w; if (!ins[k].k && (ins[k].op >> 26) == 0 && (ins[k].op & 56) == 24) mac = 1; if (ins[k].op >> 26 == 0 && ((ins[k].op & 63) == 17 || (ins[k].op & 63) == 19)) mac = 1; }
		w &= q.konst; EACH(k, w) { if (host[k] >= 0) use(k, 0); else write_back(BIT(k)); q.konst &= ~BIT(k); }
		*j = q; if (likely_) j->none &= ~ins[i + 1].w;    /* it is only done below */
		joins[n].cu1 = cu1_known; if (mac && (q.mac == 2 || q.mac == 4)) j->mac = q.mac == 2 ? 1 : 0;
	}
	cu1_known &= joins[n].cu1; joins[n].cu1 = cu1_known;
	if (want == 3) { if (likely_) translate(i + 1); join_order(n); int m = joins[n].n++; joins[n].from[m].far = 1; joins[n].from[m].at = o; E(0xA000); NOP(); return; }
	u16 *b = o; E(want ? 0x8B00 : 0x8900); State keep = q; int far = join_mode || ins[i].skip - i > 10, kb = base_reg; s32 kk = base_k; Base kept[8]; memcpy(kept, bases, sizeof kept);
	if (likely_) translate(i + 1);
	join_order(n); int m = joins[n].n++; joins[n].from[m].far = 1;
	if (o == b + 1 && !far) { *b = want ? 0x8900 : 0x8B00; joins[n].from[m].at = b; joins[n].from[m].far = 0; }
	else { joins[n].from[m].at = o; E(0xA000); NOP(); int d = (int)(o - b) - 2; if (d > 127) NO_JOIN(); *b |= d; }
	q = keep; if (o != b + 1) { base_reg = kb; base_k = kk; memcpy(bases, kept, sizeof kept); t_reg = -1; just = just_d = NULL; }
}
static int joined(int i) { return i < nins && ins[i].join && joins[join_of(i)].n; }      /* does somebody come there? */
/* the way ends before i. Does it go on for those that jumped? Then the number of the instruction before that */
static int go_on_from(int i) { return joined(i) ? i - 1 : i + 1 < nins && !ins[i].k && !ins[i].slot && joined(i + 1) ? i : -1; }
static SMALL void join_here(int i, int lost) {            /* lost: only those that jumped */
	int n = join_of(i); joins[n].reached = 1; if (!joins[n].n) return;
	if (!lost) { room(100); join_order(n); }
	 q = joins[n].s; t_reg = base_reg = -1; bases_gone(16); just = just_d = NULL; join_at = o; cu1_known = joins[n].cu1;
	for (int k = 0; k < joins[n].n; k++) {
		u16 *at = joins[n].from[k].at; int d = (int)(o - at) - 2; if (d > (joins[n].from[k].far ? 2047 : 127)) JOIN_FAR(); *at |= d;
	}
}
static Part part[MOST + 4];                         /* of the block that is made now, see part_of() */
static int keeps_t(u16 i) {                         /* does this instruction of the SH-4 leave T alone, and go nowhere? */
	static const u16 by_end[16] = { 0, 0xFFFF, 0xEE77, 0x3120, 0, 0xFFFF, 0xFBFF, 0xFFFF, 0, 0xFFFF, 0, 0, 0, 0xFFFF, 0xFFFF, 0xFFCF };
	const int n = i & 15, h = i >> 8 & 15;
	switch (i >> 12) {
	case 0: return n == 10 || i == 9 || (i & 255) == 0x29 || (n >= 4 && n < 8) || (n >= 12 && n < 15);
	case 4: return n == 12 || n == 13 || ((n == 8 || n == 9) && (i >> 4 & 15) < 3);
	case 8: return h < 2 || h == 4 || h == 5;
	case 12: return h == 7 || (h >= 9 && h < 12);
	default: return by_end[i >> 12] >> n & 1;
	}
}
/* The slot behind a jump whose condition is in T. Mostly nothing of it changes T: then it stays there. 0: it has to be done in another way */
static int slot_keeps_t(int i) {
	const int c = ins[i].op >> 26, f = ins[i].op & 63; u32 at;
	if (c == 0 ? !(f == 0 || f == 2 || f == 3 || f == 33 || (f > 34 && f < 40)) : !(c == 9 || (c > 11 && c < 16) || c == 32 || c == 33 || (c > 34 && c < 38))) return 0;
	if (q.wide || (c > 31 && (mem_const(ins[i].op >> 21 & 31, (s16)ins[i].op, &at) ? !in_ram(at) : is_slow(ins[i].pc) || (use_tlb && (ins[i].op >> 21 & 31) != 29 && !(q.direct & BIT(ins[i].op >> 21 & 31)))))) return 0;
	u16 *from = o; const State was = q; Base kept[8]; memcpy(kept, bases, sizeof kept); const int kb = base_reg, kt = t_reg, kl = nlit; const s32 kk = base_k;
	translate(i);
	for (u16 *p = from; p < o; p++) if (!keeps_t(*p)) { o = from; q = was; memcpy(bases, kept, sizeof kept); base_reg = kb; base_k = kk; t_reg = kt; nlit = kl; just = just_d = NULL; return 0; }
	t_reg = -1; return 1;
}
static u32 unpack_code(u32 pc) { return is_code(pc) ? code_at(pc) : 0; }
static u16 *build(u32 pc, Block *b) {
	if (known_fr != fr1()) { known_fr = fr1(); memset(known_ops, 0, sizeof known_ops); }
	collect(pc);
	if (!nins && ins[0].last == 4) { nins = 0; }
	else if (!nins) return NULL;
	find_skips(); for (int i = 0; i < nins; i++) ins[i].done = 0;
	/* the places for the registers */
	int weight[32] = { 0 }, fweight[32] = { 0 }; u32 fbad = 0, used = 0, fused = 0;
	written = fwritten = 0; int parts_of = 0;       /* parts_of: there are accesses to bytes or halves */
	for (int i = 0; i < nins; i++) { u32 r = ins[i].r, w = ins[i].w, f = ins[i].fr | ins[i].fw; written |= w; fwritten |= ins[i].fw; if (ins[i].is & I_DOUBLE) fbad |= f; parts_of |= ins[i].is & I_ACCESS && (ins[i].is & I_SIZE) != 3; used |= r | w; fused |= f;
		for (u32 m = r & ~1u; m; m &= m - 1) weight[lowest(m)] += 2;
		for (u32 m = w & ~1u; m; m &= m - 1) weight[lowest(m)] += 2;
		for (u32 m = f; m; m &= m - 1) fweight[lowest(m)]++; }
	if (!fr1()) fbad |= (fbad & 0x55555555) << 1 | (fbad >> 1 & 0x55555555);
	memset(host, -1, sizeof host); memset(fhost, -1, sizeof fhost);
	u32 taken = 0; static const u8 order[8] = { 8, 9, 10, 11, 4, 5, 6, 7 };
	for (int n = 0; n < 8; n++) { int best = 0; for (u32 m = used & ~1u; m; m &= m - 1) { int k = lowest(m); if (weight[k] > weight[best]) best = k; } if (weight[best] < (loop_pc ? 2 : 4)) break; used &= ~BIT(best); host[best] = order[n]; taken |= 1 << order[n]; weight[best] = 0; weight[0] = 0; }
	static const u8 forder[12] = { 12, 13, 14, 15, 4, 5, 6, 7, 8, 9, 10, 11 };        /* 0 to 3 are for calculating */
	for (int n = 0; n < 12; n++) { int best = -1; for (u32 m = fused & ~fbad; m; m &= m - 1) { int k = lowest(m); if (best < 0 || fweight[k] > fweight[best]) best = k; } if (best < 0) break; fused &= ~BIT(best); fhost[best] = forder[n]; }
	memset(&q, 0, sizeof q); nlit = nouts = out_cost = 0; just = just_d = NULL; owed = 0; looked = 0; t_reg = base_reg = -1; nbases = 0; cu1_known = 0;
	for (int h = 11; h >= 4; h--) if (!(taken >> h & 1)) bases[nbases++] = (Base){ h, -1, 0 }; used_loop = 0; start_pc = pc;
	if (wide_mode) { q.wide = ~1u; loop_pc = 0; }
#ifndef CHECK
	const int still = works[pc >> 2 & 63] != pc && (waits(pc) || stands[pc >> 2 & 63] == pc); if (still) loop_pc = 0;      /* rather left out than fast */
#endif
	/* a loop that calls C needs its registers anew each time: that is all right, but 64 bits are not */
	if (loop_pc) for (int i = 0; i < nins; i++) { int c = ins[i].op >> 26, f = ins[i].op & 63; if (c == 55 || c == 39 || c == 24 || c == 25 || c == 26 || c == 27 || (c == 0 && (f >= 44 || f == 16 || f == 18 || (f >= 20 && f < 24) || f >= 28) && !(f >= 32 && f < 44))) loop_pc = 0; }
#ifdef CHECK
	int spins = 0;
#else
	int spins = loop_pc && !njoins && spin();
#endif
	align4(); while ((uintptr_t)o & 31) NOP();
	u16 *begin = o;
	CMPPL(12); out(0, pc, X_TIME, -1);
#ifndef CHECK
	u32 top = pc; if (nins > 1 && ins[0].op >> 26 == 2 && !ins[1].op) top = ((pc + 4) & 0xF0000000) | ins[0].op << 6 >> 4;      /* the jump back is the start of a block, too */
	if (still) top = pc;
	int tests = nins > 1 && is_back(ins[0].op) && !ins[1].op && (pc & 0xC0000000) == 0x80000000 && asks(pc + 4 + (u32)(s16)ins[0].op * 4);
	if (!loop_pc && works[top >> 2 & 63] != top && (tests || top == pc ? tests || still : (top & 0xC0000000) == 0x80000000 && asks(top))) { constant(top, 4); call_c(jit_wait); after_call(); TST(0, 0); q_abort(); }
	if (ins[0].op == 0x22500080 && unpack_known(unpack_code, pc)) { call_c(unpack_go); after_call(); }
#endif
	int fp = 0; for (int i = 0; i < nins; i++) fp |= ins[i].is & I_FPU;
	if (fp && loop_pc) { may_fpu(pc); fp = 0; }
	if (loop_pc) {                                  /* all in registers before the first round */
		for (int k = 1; k < 32; k++) if (host[k] >= 0) use(k, 0);
		for (int k = 0; k < 32; k++) if (fhost[k] >= 0) fuse(k, 0);
		q.dirty = 0; for (int k = 1; k < 32; k++) if (host[k] >= 0 && written & BIT(k)) q.dirty |= BIT(k);
		q.fdirty = 0; for (int k = 0; k < 32; k++) if (fhost[k] >= 0 && fwritten & BIT(k)) q.fdirty |= BIT(k);
		if (cleans(loop_pc)) skip_cleaning(loop_pc);
		loop_at = o;
	}
	State first = q; int ended = 0, lost = 0; if (parts_of) find_even();
	for (int i = 0; i < nins; i++) {
		u32 op = ins[i].op; int k = ins[i].k;
		if (ins[i].join) { join_here(i, lost); lost = 0; }
		room(k ? 70 : 34);
		if (o + 1200 > code_limit) return NULL;
		if (fp && (ins[i].is & I_FPU || (k && ins[i + 1].is & I_FPU))) { may_fpu(ins[i].pc); fp = 0; }
		if (!k) { translate(i); continue; }
		if (use_tlb && is_access(ins[i + 1].op)) { int r = ins[i + 1].op >> 21 & 31; if (r != 29 && !((q.direct | q.konst | writes(op)) & BIT(r)) && r && !is_slow(ins[i + 1].pc)) ask_direct(r, ins[i].pc); }
		int c = op >> 26, likely_ = (c >= 20 && c < 24) || (c == 1 && op >> 17 & 1) || (c == 17 && op >> 17 & 1), link = c == 3 || (c == 1 && op >> 20 & 1);
		u32 here = ins[i].pc, to = c == 2 || c == 3 ? ((here + 4) & 0xF0000000) | op << 6 >> 4 : here + 4 + ((s32)(s16)op << 2);
		q.cycles += cpi; int want = 3;
		if (k == 3 && !ins[i].ends && (i + 2 < nins || fall_pc != 1)) { translate(i + 1); i++; crossed(K_RETURN); continue; }      /* back from a short function */
		if (k == 3) {
			int rs = op >> 21 & 31, rd = op >> 11 & 31, own = rs && !(writes(ins[i + 1].op) & BIT(rs)) && rd != rs;     /* own: the register still has it at the end */
			if (!own || q.none & BIT(rs)) { int h = use(rs, 2); if (!own) { if (h != 2) MOV(h, 2); ctx_store(2, C_HOLD); } }
			if ((op & 63) == 9 && rd) set_const(rd, here + 8), written |= BIT(rd);
			translate(i + 1);
			room(70); owed = q.cycles;
			leave_code(own ? rs : 0, X_REG, rs == 31 ? K_RETURN : (op & 63) == 9 ? K_CALL : K_PLAIN);
			{ int c = owed; owed = 0; if (own && host[rs] >= 0 && q.in & BIT(rs)) MOV(host[rs], 0); else ctx_load(own ? rs * 4 : C_HOLD, 0); jump_back_code(c); }
			{ int n = go_on_from(i + 2); if (n >= 0) { lost = 1; i = n; continue; } }
			ended = 1; break;
		}
		if (k == 2) {
			if (link) set_const(31, here + 8), written |= BIT(31);
			translate(i + 1); i++;
			const int ends = ins[i - 1].ends;
			if (i + 1 < nins && !ends) { if (link) crossed(K_CALL); continue; }      /* the program goes on in this block */
			if (loop_pc == to && loop_pc) goto loop;
			/* waits for an interrupt, and perhaps counts: nobody can ask for the number, nothing comes after it */
			if (to == here && (!ins[i].op || (ins[i].op >> 26 == 9 && (ins[i].op >> 21 & 31) == (ins[i].op >> 16 & 31)))) { MOVI(0, 12); q.cycles = 0; }
			room(70);
			if (ins[i - 1].skip) skip_ahead(i - 1, 3, 0); else { owed = q.cycles; leave_code(to, X_JUMP, link ? K_CALL : K_PLAIN); }
			{ int n = go_on_from(i + 1); if (n >= 0) { lost = 1; i = n; continue; } }
			ended = 1; break;
		}
		/* a condition */
		int harmless = slot_harmless(i) && !likely_, loops = loop_pc && to == loop_pc;
		if (harmless) { if (link) set_const(31, here + 8), written |= BIT(31); int t = t_reg; translate(i + 1); (void)t; room(60); want = condition(i); }
		else if (likely_) { want = condition(i); if (link) { int t = t_reg; set_const(31, here + 8); written |= BIT(31); t_reg = t; } }
		else {                                      /* the condition is kept while the slot is done */
			want = condition(i); if (link) set_const(31, here + 8), written |= BIT(31);
			if (want < 2 && slot_keeps_t(i + 1)) room(60);
			else if (want < 2) { MOVT(2); ctx_store(2, C_HOLD); translate(i + 1); room(60); ctx_load(C_HOLD, 2); TST(2, 2); want = !want; t_reg = -1; } else translate(i + 1);
		}
		i++;
		if (want == 2) continue;
		if (ins[i - 1].trap) {
			q.cycles -= cpi; if (want == 3) { owed = q.cycles; leave_code(here, X_INTERP, K_PLAIN); ended = 1; break; }
			out(want, here, X_INTERP, -1); q.cycles += cpi; continue;
		}
		if (want == 3) {
			if (ins[i - 1].skip) { room(100); skip_ahead(i - 1, 3, likely_); { int n = go_on_from(i + 1); if (n >= 0) { lost = 1; i = n; continue; } } ended = 1; break; }
			if (likely_) translate(i); if (loops) goto loop; room(70); owed = q.cycles; leave_code(to, X_JUMP, K_PLAIN); { int n = go_on_from(i + 1); if (n >= 0) { lost = 1; i = n; continue; } } ended = 1; break;
		}
		if (loops) {
			u16 *past = o; E(want ? 0x8B00 : 0x8900); State keep = q; int ko = nouts;
			if (likely_) translate(i);
			loop: used_loop = 1;
			if (q.wide & ~1u) { owed = q.cycles; leave_code(loop_pc, X_JUMP, K_PLAIN); goto looped; }
			for (int r = 1; r < 32; r++) if (host[r] >= 0) { if (q.konst & BIT(r) && !(q.in & BIT(r))) { constant(kval[r], host[r]); q.in |= BIT(r); } else if (q.none & BIT(r)) { q.none &= ~BIT(r); q.in |= BIT(r); q.dirty |= BIT(r); } else use(r, 0); }
			for (int r = 0; r < 32; r++) if (fhost[r] >= 0) fuse(r, 0);
			/* what has no place must be in memory */
			{ u32 m = 0; for (int r = 1; r < 32; r++) if (host[r] < 0) m |= BIT(r); write_back(m); if ((q.mac == 2 || q.mac == 4) && mac_dead(loop_pc)) q.mac = 1; mac_store(); }
			int cyc = q.cycles; State end = q; q = first; q.dirty |= end.dirty; q.fdirty |= end.fdirty; q.cycles = 0;
			if (to == here && !ins[i].op) MOVI(0, 12);       /* nothing can change it but an interrupt */
			else if (spins) { MOVI(100, 0); SUB(0, 12); }
			cycles_off(cyc); CMPPL(12); out(0, loop_pc, X_TIME, -1); t_reg = base_reg = -1; bases_gone(16);
			{ int d = (int)(loop_at - o) - 2; if (d < -2048) FAR(); E(0xA000 | (d & 0xFFF)); NOP(); }
			looped: base_reg = -1; bases_gone(16);
			if (want == 3 || k == 2) { { int n = go_on_from(i + 1); if (n >= 0) { lost = 1; i = n; continue; } } ended = 1; break; }
			{ int d = (int)(o - past) - 2; if (d > 127) FAR(); *past |= d; } (void)ko;
			q = keep; continue;
		}
		if (to == here && !ins[i].op) { E(want ? 0x8B00 : 0x8900); MOVI(0, 12); }
		if (ins[i - 1].skip) { skip_ahead(i - 1, want, likely_); continue; }
		out(want, to, X_JUMP, likely_ ? i : -1);
	}
	if (!ended) {
		room(70); if (ins[nins].last == 4 && fall_pc != 1 && ins[nins].op == 0x42000018) {
			q.cycles += cpi; cycles_off(q.cycles); q.cycles = 0; flush(); save_low(); call_c(jit_eret); after_call(); MOV(0, 2); ctx_store(2, C_HOLD);
			room(70); leave_code(0, X_REG, K_PLAIN); ctx_load(C_HOLD, 0); go_to(jit_jump);
		} else if (ins[nins].last == 4 && fall_pc != 1) { owed = q.cycles; leave_code(fall_pc, X_INTERP, K_PLAIN); } else { owed = q.cycles; leave_code(fall_pc, X_JUMP, K_PLAIN); }
	}
	for (int n = 0; n < njoins; n++) if (joins[n].n && !joins[n].reached) NO_JOIN();       /* the block has ended before */
	island();
	/* which memory it comes from */
	b->parts = 0; u32 line = ~0u;
	const int all = nins + (ins[nins].last == 4 && ins[nins].op == 0x42000018 && fall_pc != 1);
	for (int i = 0, n; i < all; i += n) {           /* pieces that lie in one row */
		u32 pc = ins[i].pc, a = code_place(pc), z = pc + 4; for (n = 1; i + n < all && ins[i + n].pc == z && z & 4095; n++) z += 4;
		for (u32 l = a >> 5; l <= (a + n * 4 - 4) >> 5; l++) if (l != line) mark_line(l << 5), line = l;
		int p = b->parts - 1; if (p >= 0 && AT(part[p]) + part[p].n * 4 == a) part[p].n += n; else { part[b->parts].w = a >> 2; part[b->parts++].n = n; }
	}
	if (!nins) { part[0].w = code_place(pc) >> 2; part[0].n = 1; b->parts = 1; mark_line(code_place(pc)); }
	return begin;
}

static void reach_of(int i) {
	Block *b = &blocks[i]; const Part *part = part_of(b); u32 lo[2], hi[2]; int n = 0, far = 0;
	for (int p = 0; p <= b->parts; p++) {
		u32 x, y;
		if (p < b->parts) x = AT(part[p]), y = x + part[p].n * 4 - 1; else if (b->looks) x = b->look << 2, y = x + b->looks * 128 - 1; else break;
		x >>= 8; y >>= 8; int k = 0;
		for (; k < n && !far; k++) { u32 l = x < lo[k] ? x : lo[k], h = y > hi[k] ? y : hi[k]; if (h - l <= 8) { lo[k] = l; hi[k] = h; break; } }
		if (k < n && !far) continue;
		if (n < 2) { lo[n] = x; hi[n++] = y; continue; }
		if (!far) { far = 1; if (lo[1] < lo[0]) lo[0] = lo[1]; if (hi[1] > hi[0]) hi[0] = hi[1]; }
		if (x < lo[0]) lo[0] = x; if (y > hi[0]) hi[0] = y;
	}
	if (far) { b->len[0] = MANY; reach[i].first[0] = lo[0]; reach[i].first[1] = hi[0]; reach[i].next[0] = near_by[NEARS]; near_by[NEARS] = i * 2; return; }
	b->len[1] = ONE_ONLY;
	for (int k = 0; k < n; k++) { u16 *q = &near_by[lo[k] >> 3]; b->len[k] = hi[k] - lo[k]; reach[i].first[k] = lo[k]; reach[i].next[k] = *q; *q = i * 2 + k; }
}
/* Is a dead block right again? Programs load parts of themselves in turns, with translated addresses also to another place each time */
static int revive(int i, u32 at) {
	Block *b = &blocks[i]; Part *part = part_of(b); const u32 was = AT(part[0]), by = at - was;
	if ((b->pc & 0xC0000000) != 0x80000000) {
		if (b->pages || by & 4095) return 0;
		if (by && ((b->look << 2) + by >= rdram_size || (b->look << 2) + by + b->looks * 128 > rdram_size)) return 0;
	} else if (by) return 0;
	for (int p = 0; p < b->parts; p++) part[p].w += by >> 2; b->look += (s32)by >> 2;
	if (sum_of(b) != b->sum) { for (int p = 0; p < b->parts; p++) part[p].w -= by >> 2; b->look -= (s32)by >> 2; return 0; }
	b->dead = b->doubt = b->slow = 0; reach_of(i); sure(i); jit_stats.again++;
	for (int p = 0; p < b->parts; p++) for (u32 a = AT(part[p]) & ~31u; a < AT(part[p]) + part[p].n * 4; a += 32) mark_line(a);
	mark_seen(b); return 1;
}
static Block *get(u32 pc) {
	int w = mode(); int h = HEAD(pc, w), old = 0;
	for (int i = heads[h]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == w) {
		if (blocks[i].dead) { old |= blocks[i].dead == 1; continue; }
		if (blocks[i].doubt) { if (sum_of(&blocks[i]) != blocks[i].sum) { forget_block(i); old = 1; continue; } blocks[i].doubt = 0; sure(i); }
		return &blocks[i];
	}
	if (!is_code(pc)) return NULL;
	if (old) { u32 at = code_place(pc); for (int i = heads[h]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == w && blocks[i].dead == 1 && revive(i, at)) return &blocks[i]; }
	make_room();
	Block *b = &blocks[nblocks]; memset(b, 0, sizeof *b); wide_mode = w & 1;
	u16 *volatile from = o, *volatile c = NULL; static int tries; most = MOST; tries = 0;
	memset(keep, 0, sizeof keep); build_pc = pc; build_pages = 0; join_mode = 0;
	{ int r = setjmp(too_long); if (r) o = from; if (r == 1) { most = most * 2 / 3; tries++; } if (r == 3) join_mode++; if (r == 4) join_mode = 2; }
	c = tries < 9 ? build(pc, b) : NULL; if (!c) { o = from; return NULL; }
	b->pc = pc; b->code = c; b->mode = w; b->size = (int)(o - c);
	int first = 0, n = looked ? LOOK : 0; while (n && !look_seen[n - 1]) n--; while (first < n && !look_seen[first]) first++;
	b->look = look_at + first * 32; b->looks = n - first; memcpy(part_of(b), part, b->parts * sizeof *part); memcpy(seen_of(b), look_seen + first, b->looks * 4);
	o = (u16 *)(seen_of(b) + b->looks); b->sum = sum_of(b); mark_seen(b);
	b->pages = build_pages; reach_of(nblocks); sure(nblocks); b->next = heads[h]; heads[h] = nblocks; nblocks = block_next(nblocks); living++; all_void = 0;
	jit_flush_icache(from, (o - from) * 2); jit_stats.blocks++; jit_stats.bytes += b->size * 2;
	return b;
}
/* one instruction, or a jump and what is behind it, by the interpreter: it wants upper halves and may leave some */
void jit_step(void) {
	if (cpu.pc < 0xA4000000) note(1, cpu.pc);
#if defined HIST && HIST > 1
	{ static int n; if (cpu.pc < 0xA4000000 && ++n > HIST && n < HIST + 60) say("step %08x: %08x left %d npc %08x", cpu.pc, code_at(cpu.pc), cpu.left, cpu.npc); }
#endif
	if (use_tlb && !(cpu.pc & 3) && is_code(cpu.pc)) { note_access(cpu.pc); int k = kind_of(code_at(cpu.pc)); if (k && k < 4 && is_code(cpu.pc + 4)) note_access(cpu.pc + 4); }
	u32 was = cpu.wide;
	if (!was) for (int i = 1; i < 32; i++) cpu.hi[i] = (u32)((s32)cpu.lo[i] >> 31);
	cpu_interpret(1); jit_stats.interp++; jit_table_set();
	if (!was) for (int i = 1; i < 32; i++) if (cpu.hi[i] != (u32)((s32)cpu.lo[i] >> 31)) { cpu.wide = 1; jit_table_set(); jit_stats.wide++; break; }
}
static u32 rounds;
static void narrow(void) {                          /* are 64 bits still needed? */
	if (!cpu.wide || ++rounds & 7) return;
	for (int i = 1; i < 32; i++) if (cpu.hi[i] != (u32)((s32)cpu.lo[i] >> 31)) return;
	cpu.wide = 0; jit_table_set();
}
#ifdef CHECK
static int one_only; static const void *find(void);
const void *jit_find(void) { return one_only ? NULL : find(); }
static
#define jit_find find
#endif
const void *jit_find(void) {
	if (cpu.left <= 0 || cpu.npc != cpu.pc + 4) return NULL;
	narrow();
	Block *b = get(cpu.pc); if (!b) return NULL;
#ifdef CHECK
	return b->code;
#endif
	Place *t = &jit_table[cpu.pc >> 2 & ((1 << J_HASH) - 1)]; t->pc = cpu.pc; t->code = b->code;
	return b->code;
}
/* A jump to an address that went somewhere else the last time. After a few times its next PROBES ways are counted: when enough go
 * to the same address, that one stays, otherwise the jump asks the table at once and compares nothing any more.
 * site[3]: how often it was here, and above that how many of the counted ones went to the address, which is in site[0] meanwhile */
#define PROBES 16
void jit_learn(u32 *site, u32 to) {
	u32 n = ++site[3] & 0xFFFF;
#ifdef CHECK
	if (n >= 4) site[2] = (u32)(uintptr_t)jit_jump;
#else
	if (n >= 5) {
		site[1] = 1; if (n == 5) return;            /* this one is here because it was another one: not a fair choice */
		if (n == 6) site[0] = to;
		int same = site[0] == to; site[3] += (u32)same << 16; if (n < 5 + PROBES) return;
		if (site[3] >> 16 < PROBES * 3 / 8) {
			u16 *c = (u16 *)site - 10; if (c[8] != 0x422B) c--;             /* see jump_back_code. c[5] counts the time */
			c[0] = 0xD200 | (u32)((uintptr_t)(site + 2) - (((uintptr_t)c + 4) & ~(uintptr_t)3)) >> 2; c[1] = 0x422B; c[2] = c[5];
			site[2] = (u32)(uintptr_t)jit_jump; site[4] = 0; jit_flush_icache(c, 6); return;
		}
		if (!same) return;                          /* the next one that goes there */
	}
	const Place *t = &jit_table[to >> 2 & ((1 << J_HASH) - 1)]; if (t->pc != to) return;
	if (n >= 5) site[2] = (u32)(uintptr_t)jit_jump;
	if (LINKS_FULL) return;
	int w = mode(), i = heads[HEAD(to, w)]; while (i && !(blocks[i].pc == to && blocks[i].mode == w && !blocks[i].dead)) i = blocks[i].next;
	if (!i || blocks[i].code != t->code) return;
	int l = link_new(); link_site[l] = (u32 *)((u8 *)site + 1); link_next[l] = blocks[i].link; blocks[i].link = l; site[0] = (u32)(uintptr_t)t->code; site[1] = to;
#endif
}
#define ASKS 2                                      /* so long is the question */
int jit_block_at(u32 pc);
const void *jit_link(u32 *site) {
#ifdef CHECK
	return NULL;
#endif
	u32 pc = site[1]; const u32 before = evictions; int was = mode();
	if (was & 1) narrow();
	Block *b = get(pc); if (!b || cpu.left <= 0) return NULL;
	if (before != evictions || LINKS_FULL || was != b->mode) return b->code;     /* the site may be gone; in wide mode the way back is looked for here */
	int l = link_new(); link_site[l] = site; link_next[l] = b->link; b->link = l;
	/* A block begins with the question whether time is up. Whoever comes from a lower address need not ask: every circle has a way back */
	const u16 *to = b->code + (pc > blocks[jit_block_at((u32)(uintptr_t)site)].pc ? ASKS : 0);
	site[0] = (u32)(uintptr_t)to; site_near(site, to);
	return b->code;
}
#ifdef CHECK
/* every block is compared with the interpreter the first times: make sh4 X=-DCHECK (=2: only those at translated addresses). Finds what random programs do not */
#include <stdio.h>
static void go(void) {
	static u8 *copy, *after, *times; static Cpu c0, c1; extern u32 io_count; static int bad;
	if (!copy) { copy = malloc(8 << 20); after = malloc(8 << 20); times = calloc(1, 1 << 20); }
	while (cpu.left > 0) {
		const void *c = find(); if (!c) { if (cpu.left > 0) jit_step(); continue; }
		u32 pc = cpu.pc; u8 *t = &times[pc >> 2 & 0xFFFFF]; int test = CHECK > 1 ? *t < CHECK - 1 && pc < 0x80000000 : *t < 2; u32 io = io_count, st = jit_stats.interp, fl = jit_stats.flushes;
		if (test) { ++*t; if (!cpu.wide) for (int i = 1; i < 32; i++) cpu.hi[i] = (u32)((s32)cpu.lo[i] >> 31); c0 = cpu; memcpy(copy, rdram, rdram_size); }
		one_only = 1; jit_enter(c); one_only = 0;
		if (!test || io != io_count || cpu.due != c0.due || cpu.left <= 0) continue;
		c1 = cpu; memcpy(after, rdram, rdram_size); cpu = c0; memcpy(rdram, copy, rdram_size);
		while (cpu.left > c1.left && cpu.left > 0) cpu_interpret(1);
		int e = 0;
		if (io == io_count) {
			for (int i = 1; i < 32; i++) { u32 h = c1.wide ? c1.hi[i] : (u32)((s32)c1.lo[i] >> 31); if (c1.lo[i] != cpu.lo[i]) { say("r%d is %08x and not %08x (before %08x)", i, c1.lo[i], cpu.lo[i], c0.lo[i]); e = 1; } else if (h != cpu.hi[i]) { say("r%d: upper half %08x and not %08x_%08x", i, h, cpu.hi[i], cpu.lo[i]); } }
			for (int i = 0; i < 32; i++) if (FPR(c1, i).d != FPR(cpu, i).d) { say("f%d is %016llx and not %016llx", i, FPR(c1, i).d, FPR(cpu, i).d); e = 1; }
			if (c1.pc != cpu.pc) { say("pc %08x and not %08x", c1.pc, cpu.pc); e = 1; } if (c1.left != cpu.left) { say("left %d and not %d of %d", c1.left, cpu.left, c0.left); e = 1; }
			for (u32 i = 0; i < rdram_size; i += 4) if (*(u32 *)(after + i) != RAM32(i)) { say("memory %x is %08x and not %08x (before %08x)", i, *(u32 *)(after + i), RAM32(i), *(u32 *)(copy + i)); e = 1; break; }
		}
		if (e) { say("block %08x, wide %d, interpreted %d, flushed %d", pc, c0.wide, jit_stats.interp - st, jit_stats.flushes - fl); for (int i = 0; i < 40; i++) say(".word 0x%08x", code_at(pc + i * 4)); if (++bad == 3) fatal("enough"); }
		u32 w = c1.wide; u32 hi[32]; memcpy(hi, cpu.hi, sizeof hi); cpu.wide = w; jit_table_set();
	}
}
#else
static void go(void) {
	later();
	while (cpu.left > 0) {
		const void *c = jit_find();
		if (c) jit_enter(c); else if (cpu.left > 0) jit_step();
	}
	look_where();
}
#endif

/* ---- an access that found no memory. What lies on the stack, see jit_asm.S */
typedef struct { float fr[16]; u32 fpul, macl, mach, pr, t, r12, r11, r10, r9, r8, r7, r6, r5, r4, r3, r1, r0, target, r2; } Frame;
u32 jit_fault_pc;                                   /* set by the handler of the exception */
int jit_is_code(u32 pc) { return pc >= (u32)(uintptr_t)code_base && pc < (u32)(uintptr_t)code_end; }
/* for PROFILE: the block at this place, its address in the program and its size */
static int by_age(int n) { n += oldest; return n < BLOCKS ? n : n - (BLOCKS - 1); }
int jit_block_at(u32 pc) {
	const u32 first = (u32)(uintptr_t)blocks[oldest].code; pc -= first; if ((s32)pc < 0) pc += CODE_SIZE;
	int lo = 0, hi = living - 1; while (lo < hi) { int m = (lo + hi + 1) / 2; u32 at = (u32)(uintptr_t)blocks[by_age(m)].code - first; if ((s32)at < 0) at += CODE_SIZE; if (at <= pc) lo = m; else hi = m - 1; }
	return by_age(lo);
}
u32 jit_block(int i, int *n) { *n = 0; for (int p = 0; p < blocks[i].parts; p++) *n += part_of(&blocks[i])[p].n; return blocks[i].pc; }
static u32 *reg_of(Frame *f, int n) {
	static const u8 at[13] = { 16, 15, 18, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5 };     /* behind fr: fpul is 0 */
	return n < 13 ? &f->fpul + at[n] : NULL;
}
SMALL void jit_fault(Frame *f) {
	u32 pc = jit_fault_pc; u16 i = *(u16 *)(uintptr_t)pc; int n = i >> 8 & 15, m = i >> 4 & 15, size = 2, st = 0, fl = 0; u32 a;
	u32 *r;
#ifdef __linux__
	extern u32 jit_fault_t; f->t = jit_fault_t;
#endif
	f->target = pc + 2; jit_stats.faults++;
#define R(x) ({ int x_ = (x); u32 v_; if (x_ == 13) v_ = (u32)(uintptr_t)&cpu.lo[16]; else if (x_ == 14) v_ = (u32)(uintptr_t)cpu.lo; else v_ = *reg_of(f, x_); v_; })
	switch (i >> 12) {
	case 0: size = i & 3; st = (i & 15) < 8; a = R(0) + R(st ? n : m); break;
	case 1: st = 1; a = R(n) + (i & 15) * 4; break;
	case 8: size = i >> 8 & 1; st = !(i & 0x400); a = R(m) + ((i & 15) << size); if (st) m = 0; else n = 0; break;       /* the value in r0 */
	case 5: a = R(m) + (i & 15) * 4; break;
	case 2: size = i & 3; st = 1; a = R(n); break; case 6: size = i & 3; a = R(m); break;
	case 15: fl = 1; st = (i & 15) == 7 || (i & 15) == 10; a = R(st ? n : m) + ((i & 15) < 8 ? R(0) : 0); if ((i & 15) == 9) *reg_of(f, m) += 4; break;
	default: fatal("access %04x at %08x", i, (unsigned)pc); return;
	}
	a -= (u32)J_SHIFT << 24; a ^= size == 0 ? 3 : size == 1 ? 2 : 0;
	cpu.left = (s32)f->r12;
#ifdef FAULTS
	{ static int n; if (n++ < FAULTS) say("access %04x at %08x: %s %08x size %d, program at %08x", i, (unsigned)pc, st ? "write" : "read", (unsigned)a, size, (unsigned)cpu.pc); }
#endif
	if (st) {
		u32 v = fl ? ((u32 *)f->fr)[m] : R(m);
		if (!size && m == 1) { int k = 24 - (a & 3) * 8; mem_write(a & ~3u, (mem_read(a & ~3u, 2) & ~(255u << k)) | (v & 255) << k, 2); }       /* from any_place(): devices take whole words */
		else if ((i & 0xFFF0) == 0x8120) { int k = 16 - (a & 2) * 8; mem_write(a & ~3u, (mem_read(a & ~3u, 2) & ~(65535u << k)) | (v & 65535) << k, 2); }
		else mem_write(a, v, size);
	}
	else {
		u32 v = mem_read(a, size); if (size == 0) v = (s8)v; else if (size == 1) v = (s16)v;
		if (fl) ((u32 *)f->fr)[n] = v; else { r = reg_of(f, n); if (r) *r = v; }
	}
	mem_fault();
	f->r12 = (u32)cpu.left;
	/* find the block and the instruction: next time it is a call */
	if (living) for (int k = jit_block_at(pc), once = 1; once; once = 0) {
		Block *b = &blocks[k]; if ((u32)(uintptr_t)b->code > pc || (u32)(uintptr_t)(b->code + b->size) <= pc) continue;
		if (b->slow++ < 2) break;                   /* once is no reason */
		b->slow = 0; const Part *part = part_of(b);
		for (int p = 0; p < b->parts; p++) for (int x = 0; x < part[p].n; x++) {
			u32 op = RAM32(AT(part[p]) + x * 4), c = op >> 26, at = AT(part[p]) + x * 4;
			int kind = c == 32 || c == 36 || c == 40 ? 0 : c == 33 || c == 37 || c == 41 ? 1 : c == 35 || c == 43 || c == 39 || c == 49 || c == 57 || c == 55 || c == 63 || c == 53 || c == 61 || c == 34 ? 2 : c == 42 ? 0 : 9;
			if ((kind != size && !(c == 42 && st)) || (c >= 40 && c != 49 && c != 53 && c != 55) != st) continue;
			slow_at[at >> 5 & 8191] |= 1 << (at >> 2 & 7);
		}
		if (!b->dead) near_out(k);
		b->dead = 2; unlink_to(b);
		Place *t = table[b->mode] ? &table[b->mode][b->pc >> 2 & ((1 << J_HASH) - 1)] : NULL; if (t && t->pc == b->pc) { t->pc = 1; t->code = 0; }
		u16 *h = &heads[HEAD(b->pc, b->mode)]; while (*h && *h != k) h = &blocks[*h].next; if (*h) *h = b->next;
		cpu.due = now(); cpu.left = 0; f->r12 = 0;       /* it may be in a loop of its own: out of it, the time stays as it is */
		break;
	}
}
int jit_map(void);                                  /* by the platform: puts rdram in its places */
SMALL int jit_start(void) {
	blocks = malloc(BLOCKS * sizeof *blocks); link_site = malloc(LINKS * sizeof *link_site); link_next = malloc(LINKS * sizeof *link_next); line_has = calloc(1, 8 << 20 >> 8); reach = malloc(BLOCKS * sizeof *reach);
	if (!code_base) { extern void *jit_code_space(u32 n); code_base = jit_code_space(CODE_SIZE); }
	if (!blocks || !link_site || !link_next || !reach || !line_has || !code_base || !jit_map()) return 0;
	code_end = code_base + CODE_SIZE / 2;
	flush_all(); cpu_forget = forget; cpu_moved = moved; cpu_go = go; jit_table_set();
	return 1;
}
#ifndef __DREAMCAST__
u16 *jit_dump(int *n) { *n = (int)(o - code_base); return code_base; }
void jit_slow_set(int v) { memset(slow_at, v, sizeof slow_at); }
#endif
