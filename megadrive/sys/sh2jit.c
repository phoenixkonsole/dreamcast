/* Translates the programs of the two SH-2 of the 32X into code of the SH-4, see sh2jit.h. A block starts where a jump goes to and ends
 * with a jump that is always taken. Both processors use the same blocks. The memory of the 32X is kept as words in the order
 * of this machine: a word is one access, a long one more swap.w, a byte lies at the address with its last bit turned.
 * (c) 2026 Pascal Papara, GPL v2 or later */
#ifdef SH2_JIT
#include <stdlib.h>
#include <string.h>
#include "sh2.h"
#include "sh2jit.h"
#ifdef __linux__
#include <sys/mman.h>
#define icache_sync_range(a, n) __builtin___clear_cache((char *)(a), (char *)(a) + (n))
#else
#include <kos.h>
#endif
#ifndef POLL
#define POLL 1
#endif
struct Sh2JitStats sh2_stats; int sh2_exact;
u8 sh2_code[SH2_MEMORY >> 4];                    /* a bit for each word that a block was made from */
int sh2_enter(Sh2 *s, void *code, struct Sh2Page *map);
extern u8 sh2_leave[], sh2_link[], sh2_time[], sh2_jump[], sh2_rb[], sh2_rw[], sh2_rl[], sh2_wb[], sh2_ww[], sh2_wl[], sh2_setsr[], sh2_zero10[], sh2_zero11[];
#define CODE_SIZE (1 << 20)
#define BLOCKS 6000
#define EXITS 16000
#define LOOK 4096
#define MOST 40
typedef struct { void *code; u32 to; } Record;   /* behind a jump, in the code */
#define UNLINKED(r) ((u8 *)(r) - 8)
typedef struct { u32 pc, end, lit, lit_end; u16 *code; int in; u16 next, dead; u8 cpu; s8 w_base, w_size; u32 w_at; u16 *text; } Block;      /* w_: what a waiting loop looks at. w_base -1: nothing known, 18: w_at is the address */
static Block *blocks; static int nblocks; static u16 *look;
static struct { Record *at; int next; } *exits; static int nexits;
static u16 *base, *limit, *o; static int bad, flush_wanted;
typedef struct { u32 pc; void *code; } Hash;
#define HASHES 8192

/* ---- what C does for a block */
static int killed;                               /* the block that runs may be one of those that are no longer true: out of it at the next jump */
static void soon(Sh2 *s) { if ((killed || s->level > (int)SH2_LEVEL(s)) && s->left > 0) { s->hold += s->left; s->left = 0; } killed = 0; }
s32 sh2_jr8(Sh2 *s, u32 a) { return (s8)sh2_r8(s, a); }
s32 sh2_jr16(Sh2 *s, u32 a) { return (s16)sh2_r16(s, a); }
u32 sh2_jr32(Sh2 *s, u32 a) { return sh2_r32(s, a); }
void sh2_jw8(Sh2 *s, u32 a, u32 v) { sh2_w8(s, a, v); soon(s); }
void sh2_jw16(Sh2 *s, u32 a, u32 v) { sh2_w16(s, a, v); soon(s); }
void sh2_jw32(Sh2 *s, u32 a, u32 v) { sh2_w32(s, a, v); soon(s); }

/* ---- writes to programs */
/* Many programs keep their variables between the constants behind a function, or even change a constant. What has been written once is
 * from then on no longer part of the program, it is read each time */
static u8 soft[SH2_MEMORY >> 4];
int sh2_soft(const void *host, int n) { uintptr_t at = (uintptr_t)host - (uintptr_t)sh2_memory; return at < SH2_MEMORY && (soft[at >> 4] >> (at >> 1 & 7) & 1 || n == 4 && soft[at + 2 >> 4] >> (at + 2 >> 1 & 7) & 1); }
static u16 cached[2][BLOCKS]; static int ncached[2];      /* the living blocks of programs in the cache: those are written over again and again */
void sh2_flush(void) {
	if (!base) return;
	sh2_restless(); ncached[0] = ncached[1] = 0; nblocks = nexits = 1; o = base; memset(look, 0, LOOK * 2); memset(sh2_code, 0, sizeof sh2_code); flush_wanted = 0; sh2_stats.flushes++;
	for (int i = 0; i < 2; i++) {
		Hash *h = sh2[i].hash; for (int k = 0; k < HASHES; k++) h[k].pc = 1;
		for (u32 m = 0; m < 0x10000; m++) { struct Sh2Page *p = sh2[i].map + m; if (p->rd && !p->wr && p->rd + (m << 16) - (uintptr_t)sh2_memory < SH2_MEMORY) p->wr = p->rd; }
	}
}
static u32 plain(int cpu, u32 a) {               /* a place in sh2_memory, or more than that. In the cache each has its own */
	uintptr_t d = sh2[cpu].map[a >> 16].rd; return d ? (u32)(d + a - (uintptr_t)sh2_memory) : ~0u;
}
static void kill_block(int n) {
	Block *b = blocks + n; if (b->dead) return; b->dead = 1; sh2_stats.killed++;
	for (int e = b->in; e; e = exits[e].next) exits[e].at->code = UNLINKED(exits[e].at);
	b->in = 0;
	for (int i = 0; i < 2; i++) { Hash *h = (Hash *)sh2[i].hash + (b->pc >> 1 & (HASHES - 1)); if (h->pc == b->pc) h->pc = 1; }
}
static int in_block(Block *b, u32 at, u32 n) {
	u32 p = plain(b->cpu, b->pc), q = plain(b->cpu, b->lit); return (at < p + (b->end - b->pc) && at + n > p) || (b->lit_end > b->lit && at < q + (b->lit_end - b->lit) && at + n > q);
}
static void wrote(u32 at, u32 n) {
	int hit = 0; if (at >= SH2_MEMORY) return; if (n > SH2_MEMORY - at) n = SH2_MEMORY - at;
	for (u32 i = at >> 1; i <= (at + n - 1) >> 1 && !hit; i++) { if (!(i & 7) && !sh2_code[i >> 3]) { i += 7; continue; } hit = sh2_code[i >> 3] >> (i & 7) & 1; }
	if (!hit) return;
	if (n > 256) { flush_wanted = 1; if (n >= 0x20000) memset(soft, 0, sizeof soft); return; }
	if (at >= SH2_SDRAM) {
		int c = at - SH2_SDRAM >> 16, k = 0; u16 *l = cached[c];
		u32 w = at - SH2_SDRAM & 0xFFFF;             /* in the cache the place is known without the map */
		for (int i = 0; i < ncached[c]; i++) {
			Block *b = blocks + l[i]; if (b->dead) continue; u32 p = b->pc & 0xFFFF, e = p + (b->end - b->pc);
			if (w < e && w + n > p || b->lit_end > b->lit && ((b->lit ^ b->pc) >> 16 ? in_block(b, at, n) : w < (b->lit & 0xFFFF) + (b->lit_end - b->lit) && w + n > (b->lit & 0xFFFF))) kill_block(l[i]); else l[k++] = l[i];
		}
		ncached[c] = k;
	} else for (int i = 1; i < nblocks; i++) if (!blocks[i].dead && in_block(blocks + i, at, n)) kill_block(i);
	for (u32 i = at >> 1; i <= (at + n - 1) >> 1; i++) { if (sh2_code[i >> 3] >> (i & 7) & 1) soft[i >> 3] |= 1 << (i & 7); sh2_code[i >> 3] &= ~(1 << (i & 7)); }
	killed = 1;
}
int sh2_marked(Sh2 *s, u32 a, u32 v, int size) {
	uintptr_t d = s->map[a >> 16].rd; if (!d) return 0; u32 at = (u32)(d + a - (uintptr_t)sh2_memory); if (at >= SH2_MEMORY) return 0;
	if (size == 1 ? sh2_memory[at ^ 1] == (u8)v : size == 2 ? *(u16 *)(sh2_memory + at) == (u16)v : *(u16 *)(sh2_memory + at) == v >> 16 && *(u16 *)(sh2_memory + at + 2) == (u16)v) return 1;
	if (size == 1) sh2_memory[at ^ 1] = v; else if (size == 2) *(u16 *)(sh2_memory + at) = v; else { *(u16 *)(sh2_memory + at) = v >> 16; *(u16 *)(sh2_memory + at + 2) = v; }
	if (size < 4 && !(sh2_code[at >> 4] >> (at >> 1 & 7) & 1)) return 1;
	wrote(at & ~1, size == 4 ? 4 : 2); return 1;
}
void sh2_touch(u32 at, u32 n) { if (base && n) wrote(plain(0, at), n); }
static void mark(int cpu, u32 a, u32 end) {
	for (; a < end; a += 2) {
		u32 at = plain(cpu, a); if (at >= SH2_MEMORY) return; sh2_code[at >> 4] |= 1 << (at >> 1 & 7);
		for (int i = 0; i < 2; i++) if (sh2[i].map[a >> 16].wr) {       /* all places where this page is seen */
			uintptr_t host = sh2[i].map[a >> 16].wr + (a & 0xFFFF0000);
			if (a >> 29 == 6) { if (i == cpu) sh2[i].map[a >> 16].wr = 0; }
			else for (u32 k = 0; k <= 0x2000; k += 0x2000) for (u32 m = 0x600; m < 0x800; m++) if (sh2[i].map[k + m].wr && sh2[i].map[k + m].wr + ((k + m) << 16) == host) sh2[i].map[k + m].wr = 0;
		}
	}
}

/* ---- what an instruction does */
enum { ALU, IMM0, LOAD, STORE, CONST, JUMP, COND, RARE, MACS, SPECIAL, BITS };
#define T_RD 1
#define T_WR 2
typedef struct { u16 op; u8 kind, t, cyc, size, slot; s8 b, v, x, post; s16 disp; u32 rd, wr, pc; s32 imm; u32 alt; } In;      /* b: base, v: value, x: index */
enum { PR = 16, GBR, MACHL };
#define SETS_SR(op) (((op) & 0xF0FF) == 0x400E || ((op) & 0xF0FF) == 0x4007)
#define UNFIT(f) ((f)->kind == RARE || (f)->kind == JUMP || (f)->kind == COND || (f)->kind == MACS || SETS_SR((f)->op))
#define B(n) (1u << (n))
static void decode(u32 pc, u16 op, In *f) {
	int n = op >> 8 & 15, m = op >> 4 & 15, d = op & 15, i = op & 255; memset(f, 0, sizeof *f);
	f->op = op; f->pc = pc; f->cyc = 1; f->b = f->v = f->x = -1; f->kind = RARE;
#define AL(r, w, tt) do { f->kind = ALU; f->rd = (r); f->wr = (w); f->t = (tt); } while (0)
#define LD(bb, vv, s, dd) do { f->kind = LOAD; f->b = (bb); f->v = (vv); f->size = (s); f->disp = (dd); f->rd = B(bb); f->wr = B(vv); f->cyc = 2; } while (0)
#define ST(bb, vv, s, dd) do { f->kind = STORE; f->b = (bb); f->v = (vv); f->size = (s); f->disp = (dd); f->rd = B(bb) | B(vv); } while (0)
#define SP(r, w) do { f->kind = SPECIAL; f->rd = (r); f->wr = (w); } while (0)
	switch (op >> 12) {
	case 0:
		switch (d) {
		case 2: if (m == 0) { SP(0, B(n)); f->t = T_RD; } else if (m == 1) SP(B(GBR), B(n)); else if (m == 2) SP(0, B(n)); break;
		case 3: if (m == 0 || m == 2) { f->kind = JUMP; f->rd = B(n); } break;
		case 4: case 5: case 6: ST(n, m, 1 << (d - 4), 0); f->x = 0; f->rd |= 1; break;
		case 7: AL(B(n) | B(m), B(MACHL), 0); f->cyc = 2; break;
		case 8: if (op == 0x0008 || op == 0x0018) AL(0, 0, T_WR); else if (op == 0x0028) AL(0, B(MACHL), 0); break;
		case 9: if (op == 0x0009) AL(0, 0, 0); else if (op == 0x0019) AL(0, 0, T_WR); else if (m == 2) AL(0, B(n), T_RD); break;
		case 10: if (m < 2) AL(B(MACHL), B(n), 0); else if (m == 2) SP(B(PR), B(n)); break;
		case 11: if (op == 0x000B) { f->kind = JUMP; f->rd = B(PR); } break;
		case 12: case 13: case 14: LD(m, n, 1 << (d - 12), 0); f->x = 0; f->rd |= 1; break;
		case 15: f->kind = MACS; f->size = 4; f->rd = B(n) | B(m) | B(MACHL); f->wr = f->rd; f->cyc = 3; break;
		}
		break;
	case 1: ST(n, m, 4, d * 4); break;
	case 2:
		if (d < 3) ST(n, m, 1 << d, 0); else if (d == 3) break; else if (d < 7) { ST(n, m, 1 << (d - 4), 0); f->post = -f->size; f->wr = B(n); }
		else if (d == 7 || d == 8 || d == 12) AL(B(n) | B(m), 0, T_WR); else if (d >= 14) AL(B(n) | B(m), B(MACHL), 0); else AL(B(n) | B(m), B(n), 0);
		break;
	case 3:
		if (d == 1 || d == 9) break;
#ifdef __linux__
		if (d == 15 || d == 11) break;           /* qemu 8: the sum in the wrong register, the wrong T */
#endif
		if (d == 5 || d == 13) { AL(B(n) | B(m), B(MACHL), 0); f->cyc = 2; break; }
		AL(B(n) | B(m), d == 0 || d == 2 || d == 3 || d == 6 || d == 7 ? 0 : B(n), d == 8 || d == 12 ? 0 : d == 4 || d == 10 || d == 14 ? T_RD | T_WR : T_WR); break;
	case 4:
#ifdef __linux__
		if (i == 4 || i == 5) break;             /* qemu 8 forgets T */
#endif
		switch (i) {
		case 0x00: case 0x01: case 0x04: case 0x05: case 0x10: case 0x20: case 0x21: AL(B(n), B(n), T_WR); break;
		case 0x11: case 0x15: AL(B(n), 0, T_WR); break; case 0x24: case 0x25: AL(B(n), B(n), T_RD | T_WR); break;
		case 0x08: case 0x18: case 0x28: case 0x09: case 0x19: case 0x29: AL(B(n), B(n), 0); break;
		case 0x02: case 0x12: ST(n, MACHL, 4, 0); f->rd = B(n) | B(MACHL); f->post = -4; f->wr = B(n); break;
		case 0x22: ST(n, PR, 4, 0); f->post = -4; f->wr = B(n); break; case 0x13: ST(n, GBR, 4, 0); f->post = -4; f->wr = B(n); f->cyc = 2; break;
		case 0x03: ST(n, 20, 4, 0); f->rd = B(n); f->post = -4; f->wr = B(n); f->cyc = 2; f->t = T_RD; break; case 0x0E: SP(B(n), 0); f->t = T_WR; break; case 0x07: LD(n, 20, 4, 0); f->post = 4; f->wr = B(n); f->cyc = 3; f->t = T_WR; break;
		case 0x06: case 0x16: LD(n, MACHL, 4, 0); f->post = 4; f->wr = B(n) | B(MACHL); f->cyc = 1; break;
		case 0x26: LD(n, PR, 4, 0); f->post = 4; f->wr |= B(n); f->cyc = 1; break; case 0x17: LD(n, GBR, 4, 0); f->post = 4; f->wr |= B(n); f->cyc = 3; break;
		case 0x0A: case 0x1A: AL(B(n), B(MACHL), 0); break; case 0x2A: SP(B(n), B(PR)); break; case 0x1E: SP(B(n), B(GBR)); break;
		case 0x0B: case 0x2B: f->kind = JUMP; f->rd = B(n); break;
		default: if (d == 15) { f->kind = MACS; f->size = 2; f->rd = B(n) | B(m) | B(MACHL); f->wr = f->rd; f->cyc = 3; }
		}
		break;
	case 5: LD(m, n, 4, d * 4); break;
	case 6:
		if (d < 3) LD(m, n, 1 << d, 0); else if (d == 3) AL(B(m), B(n), 0);
		else if (d < 7) { LD(m, n, 1 << (d - 4), 0); if (m != n) { f->post = f->size; f->wr |= B(m); } }
		else AL(B(m), B(n), d == 10 ? T_RD | T_WR : 0);
		break;
	case 7: AL(B(n), B(n), 0); f->imm = (s8)i; break;
	case 8:
		switch (n) {
		case 0: ST(m, 0, 1, d); break; case 1: ST(m, 0, 2, d * 2); break; case 4: LD(m, 0, 1, d); break; case 5: LD(m, 0, 2, d * 2); break;
		case 8: f->kind = IMM0; f->rd = 1; f->t = T_WR; break;
		case 9: case 11: case 13: case 15: f->kind = COND; f->t = T_RD; f->slot = n > 11; f->imm = pc + 4 + (s8)i * 2; break;
		}
		break;
	case 9: f->kind = CONST; f->size = 2; f->wr = B(n); f->v = n; f->imm = pc + 4 + i * 2; f->cyc = 2; break;
	case 13: f->kind = CONST; f->size = 4; f->wr = B(n); f->v = n; f->imm = ((pc + 4) & ~3) + i * 4; f->cyc = 2; break;
	case 10: case 11: f->kind = JUMP; f->imm = pc + 4 + ((s32)(op << 20) >> 19); break;
	case 12:
		if (n < 3) { ST(GBR, 0, 1 << n, i << n); } else if (n >= 4 && n < 7) { LD(GBR, 0, 1 << (n - 4), i << (n - 4)); }
		else if (n == 7) { f->kind = CONST; f->size = 0; f->v = 0; f->wr = 1; f->imm = ((pc + 4) & ~3) + i * 4; }
		else if (n >= 8 && n < 12) { f->kind = IMM0; f->rd = 1; f->wr = n == 8 ? 0 : 1; f->t = n == 8 ? T_WR : 0; }
		else if (n >= 12) { f->kind = BITS; f->rd = 1 | B(GBR); f->b = GBR; f->x = 0; f->v = 20; f->size = 1; f->t = n == 12 ? T_WR : 0; f->cyc = 3; }      /* TST.B, AND.B, XOR.B, OR.B #i,@(R0,GBR) */
		break;
	case 14: f->kind = CONST; f->size = 0; f->wr = B(n); f->v = n; f->imm = (s8)i; break;
	}
}
static Sh2 *who; static int own;                 /* whose program is translated. own: it is in the cache, only this one runs it */
static int fixed(u32 a) { return who->map[a >> 16].rd && (a >> 24 & 0x1F) != 4 && (a >> 29 < 2 || own && a >> 29 == 6); }     /* always the same memory */
static int varies(u32 a, int size) { return fixed(a) && sh2_soft((void *)(who->map[a >> 16].rd + a), size); }
static int readable(u32 pc) { return !(pc & 1) && who->map[pc >> 16].rd; }
static u16 peek(Sh2 *s, u32 a) { uintptr_t d = s->map[a >> 16].rd; return d ? *(u16 *)(d + a) : 0; }
static int t_live_(u32 pc) {                      /* does somebody there want to know T? */
	for (int i = 0, jumps = 0; i < 16; i++) {
		if (!readable(pc)) return 1;
		In f; decode(pc, peek(who, pc), &f);
		if (f.t & T_RD || f.kind == RARE) return 1; if (f.t & T_WR) return 0;
		if (f.kind == JUMP) {
			if (f.op >> 12 != 10 && f.op >> 12 != 11 || jumps++ > 1) return 1;
			In g; decode(pc + 2, peek(who, pc + 2), &g); if (g.t & T_RD || g.kind == RARE) return 1; if (g.t & T_WR) return 0; pc = f.imm; continue;
		}
		pc += 2;
	}
	return 1;
}

static struct { u32 pc, yes; } asked[MOST * 2 + 8]; static int nasked;      /* what the block depends on besides its own text */
static int t_live(u32 pc) { int y = t_live_(pc); if (nasked < MOST * 2 + 8) { asked[nasked].pc = pc; asked[nasked++].yes = y; } return y; }

/* ---- code of this machine */
#define E(x) (*o++ = (u16)(x))
#define NM(op, n, m) E((op) | (n) << 8 | (m) << 4)
#define MOV(m, n) NM(0x6003, n, m)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define LDC_(off, n) E(0x5000 | (n) << 8 | 14 << 4 | (off) >> 2)
#define STC_(m, off) E(0x1000 | 14 << 8 | (m) << 4 | (off) >> 2)
#define SWAPW(m, n) NM(0x6009, n, m)
#define NOP 9
static struct { u16 *at; u32 val; } pool[200]; static int npool;
static void literal(u32 v, int r) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, r); return; }
	if (npool == 200) { bad = 1; return; }
	pool[npool].at = o; pool[npool++].val = v; E(0xD000 | r << 8);
}
static void put_pool(void) {
	if (!npool) return; if ((uintptr_t)o & 2) E(NOP);
	u32 *start = (u32 *)o, *e = start;
	for (int i = 0; i < npool; i++) {
		u32 *p = start; while (p < e && *p != pool[i].val) p++; if (p == e) *e++ = pool[i].val;
		u32 d = (u32)((uintptr_t)p - (((uintptr_t)pool[i].at + 4) & ~3)) >> 2; if (d > 255) bad = 1; else *pool[i].at |= d;
	}
	o = (u16 *)e; npool = 0;
}
static void patch(u16 *at, u16 *to) { int d = to - at - 2; if (d > 127 || d < -128) bad = 1; else *at = (*at & 0xFF00) | (d & 255); }
static int low(int g) { return g < 8 ? g + 2 : -1; }
static int off(int g) { return g == PR ? JS_PR : g == GBR ? JS_GBR : (g - 8) * 4; }
static int get(int g, int r) { if (g < 8) return g + 2; LDC_(off(g), r); return r; }      /* where it is, r: if it has to be fetched */
static void fetch(int g, int r) { if (g < 8) MOV(g + 2, r); else LDC_(off(g), r); }
static void put(int r, int g) { if (g >= 8) STC_(r, off(g)); else if (r != g + 2) MOV(r, g + 2); }

static void fetch_any(int v, int r) { if (v == 18) E(0x000A | r << 8); else if (v == 19) E(0x001A | r << 8); else if (v == 20) LDC_(JS_TMP, r); else fetch(v, r); }      /* 18: MACH, 19: MACL, 20: SR, put there before */

typedef struct { const In *f; u16 *from, *back; u8 kind, live, split, D; int cyc; u32 to; } Stub;
enum { S_LOAD, S_STORE, S_ZERO, S_EXIT, S_INTERP, S_LEAVE };
static Stub stubs[80]; static int nstubs;
typedef struct { int g, lo, hi, w, used, born; Stub *by; } Held; static Held held[2]; static int tick;      /* r10, r11: whose, how far around, also for writing */
static u32 known, value[18]; static int cyc;
static Stub *stub(int kind, const In *f, int live) {
	if (nstubs > 78) { bad = 1; nstubs = 0; } Stub *s = stubs + nstubs++; memset(s, 0, sizeof *s); s->kind = kind; s->f = f; s->live = live; s->cyc = cyc; return s;
}
static void lose(u32 set) { for (int i = 0; i < 2; i++) if (held[i].g >= 0 && set >> held[i].g & 1) held[i].g = -1; known &= ~set; }
static void moved(int g, int by) { for (int i = 0; i < 2; i++) if (held[i].g == g) { held[i].lo -= by; held[i].hi -= by; } value[g] += by; }
static void add_to(int g, int by) { if (g < 8) ADDI(by, g + 2); else { LDC_(off(g), 0); ADDI(by, 0); STC_(0, off(g)); } }

/* ---- the memory: r0 gets the address, then one of r10, r11 what is to be added to it */
static int reach(const In *f, int g, int x, int disp, int write, int live, int kind, Stub **st) {
	int k = -1; *st = NULL;
	fetch(g, 0); if (x >= 0) NM(0x300C, 0, x + 2);
	if (disp) { if (disp < 128) ADDI(disp, 0); else { literal(disp, 1); NM(0x300C, 0, 1); } }
	if (x < 0) for (int i = 0; i < 2; i++) if (held[i].g == g && disp >= held[i].lo && disp <= held[i].hi && (held[i].w || !write)) k = i;
	if (k >= 0) { held[k].used = ++tick; if (held[k].by) held[k].by->split = 1; return 10 + k; }
	for (int i = 0; i < 2 && x < 0; i++) if (held[i].g == g) k = i;       /* the same one again, but further away or for writing */
	if (k < 0) k = held[0].g < 0 ? 0 : held[1].g < 0 ? 1 : held[1].used < held[0].used;
	int D = 10 + k;
	MOV(0, D); E(0x4029 | D << 8); E(0x4008 | D << 8); NM(0x300C, D, D); NM(0x300C, D, 12); E(0x5000 | D << 8 | D << 4 | (write ? 1 : 0));
	if (live) E(0x0129); NM(0x2008, D, D); Stub *s = stub(kind, f, live); s->from = o; s->D = D; if (live) { E(0x8D00); E(0x4101); } else E(0x8900);
	*st = s; held[k].g = x < 0 ? g : -1; held[k].lo = disp - 128; held[k].hi = disp + 128; held[k].w = write; held[k].used = held[k].born = ++tick; held[k].by = kind == S_INTERP ? NULL : s; return D;
}
static u8 *const rd_[] = { 0, sh2_rb, sh2_rw, 0, sh2_rl }, *const wr_[] = { 0, sh2_wb, sh2_ww, 0, sh2_wl };
static u32 comm(u32 a, int size) { a &= 0x3FFFFFFF & ~0x20000000; return a >= 0x4020 && a < 0x4030 && !(a & (size - 1)) ? (u32)(uintptr_t)mars_comm + (size == 1 ? a ^ 1 : a) - 0x4020 : 0; }      /* the registers for talking are only memory */
#define SELF(field) ((int)offsetof(Sh2, field) - 32)      /* from r14 */
static int io(u32 a) { return a >> 29 < 2 && (a >> 24 & 0x1F) == 0; }
static Stub *load(const In *f, int g, int disp, int r, int live, int kind) {      /* into r, r0 is lost */
	int size = f->size, x = f->x;
	if (x < 0 && known >> g & 1) {
		u32 a = value[g] + disp;
		if (fixed(a) && !(a & (size - 1)) || io(a) && comm(a, size)) {
			literal(io(a) ? comm(a, size) : (u32)(uintptr_t)(who->map[a >> 16].rd + (size == 1 ? a ^ 1 : a)), 0); E((size == 1 ? 0x6000 : size == 2 ? 0x6001 : 0x6002) | r << 8); if (size == 4) SWAPW(r, r); return NULL;
		}
		if (io(a) && (a & 0x1FFFFFFE) == 0x4000 && size < 4) { literal(SELF(ctl) + (size == 1 ? (a & 1) ^ 1 : 0), 0); E((size == 1 ? 0x00EC : 0x00ED) | r << 8); return NULL; }
		if (io(a)) { literal(a, 0); literal((u32)(uintptr_t)rd_[size], 1); E(0x410B); E(NOP); MOV(0, r); return NULL; }
	}
	Stub *s; int D = reach(f, g, x, disp, 0, live, kind, &s);
	if (size == 1) E(0xCA01);
	NM(size == 1 ? 0x000C : size == 2 ? 0x000D : 0x000E, r, D); if (size == 4) SWAPW(r, r);
	if (s) s->back = o; return s;
}
static int again;
static void store(const In *f, int v, int disp, int live) {
	int size = f->size, x = f->x, g = f->b;
	if (x < 0 && known >> g & 1) {                /* into its own constants: this block must know that before it does so */
		u32 a = value[g] + disp; if (a - f->pc + 1028 < 2056 && !(a & (size - 1)) && fixed(a) && !sh2_soft((void *)(who->map[a >> 16].rd + (a & ~1)), size)) for (int i = 0; i < size; i += 2) { u32 at = plain(who->id, (a & ~1) + i); if (at < SH2_MEMORY) soft[at >> 4] |= 1 << (at >> 1 & 7), again = 1; }
	}
	if (x < 0 && known >> g & 1 && io(value[g] + disp) && comm(value[g] + disp, size)) {
		int r = v < 8 ? v + 2 : 1; if (v >= 8) fetch_any(v, 1); literal(comm(value[g] + disp, size), 0); if (size == 4) { SWAPW(r, 1); r = 1; } E((size == 1 ? 0x2000 : size == 2 ? 0x2001 : 0x2002) | r << 4); return;
	}
	if (x < 0 && known >> g & 1 && value[g] + disp == 0xFFFFFE92 && size == 1) { fetch_any(v, 1); literal(SELF(chip[0x92]), 0); E(0x0E14); return; }      /* the cache is not there, but some empty it all the time */
	if (x < 0 && known >> g & 1 && io(value[g] + disp)) { fetch_any(v, 1); literal(value[g] + disp, 0); literal((u32)(uintptr_t)wr_[size], 10); held[0].g = -1; E(0x4A0B); E(NOP); return; }
	Stub *s, *z = NULL; int D = reach(f, g, x, disp, 1, live, S_STORE, &s), r = v < 8 ? v + 2 : 1;
	int zero = size == 1 && !(v < 18 && known >> v & 1 && value[v] & 255) && !(x < 0 && known >> g & 1 && !SH2_PICTURE(value[g] + disp));
	if (zero && live) { E(0x0129); STC_(1, JS_TMP + 4); }
	if (v >= 8) fetch_any(v, 1);
	if (zero) {                                  /* a byte of 0 for the memory of the picture stays away */
		E(0x610C | r << 4); E(0x2118); if (live) LDC_(JS_TMP + 4, 1);
		z = stub(S_ZERO, f, live); z->from = o; z->D = D; if (live) { E(0x8D00); E(0x4101); if (v >= 8) fetch_any(v, 1); } else E(0x8900);
	}
	if (size == 1) { E(0xCA01); NM(0x0004, D, r); } else if (size == 2) NM(0x0005, D, r); else { SWAPW(r, 1); NM(0x0006, D, 1); }
	if (s) { s->back = o; s->to = v; } if (z) z->back = o;
}
static int value_of(const In *f) { return f->v == MACHL ? f->op & 0x10 ? 19 : 18 : f->v; }
static int into(const In *f) { return f->v < 8 ? f->v + 2 : 1; }
static void finish(const In *f) {                /* what is left to do when the value is there or away */
	if (f->kind == LOAD) { if (f->v == MACHL) E(f->op & 0x10 ? 0x411A : 0x410A); else if (f->v >= 8) STC_(1, off(f->v)); }
	if (f->post) add_to(f->b, f->post);
}
/* jumps ahead that stay inside of the block: what was held when they were taken */
static struct { u16 *at; u32 to; int cyc, bra, live; Held h[2]; u32 known, value[18]; } ahead[MOST]; static int naheads, no_ahead;
/* the way out to a known address, the cycles are not yet taken */
static void leave_to(u32 to, int n, int live) {
	if (n > 127) { ADDI(-127, 13); n -= 127; } if (n) ADDI(-n, 13);
	if (to >> 29 == 6 && !own) { literal(to, 0); literal((u32)(uintptr_t)sh2_jump, 1); E(0x412B); E(NOP); return; }      /* there each has something else */
	if (live) E(0x0B29);
	E(0x4D15); u16 *no = o; E(live ? 0x8F00 : 0x8B00); if (live) E(0x4B01);
	u16 *get_ = o; E(0xD100); E(0x412B); E(NOP); patch(no, o); u16 *t = o; E(0xD100); u16 *mova = o; E(0xC700); E(0x412B); E(NOP);
	if ((uintptr_t)o & 2) E(NOP);
	u16 *mov2 = o; E(0xC700); u16 *l = o; E(0xD100); E(0x412B); E(NOP);      /* as long as it is not linked: right before the record */
	Record *r = (Record *)o; r->code = UNLINKED(r); r->to = to; o += 4; *(u32 *)o = (u32)(uintptr_t)sh2_time; o += 2; *(u32 *)o = (u32)(uintptr_t)sh2_link; o += 2;
#define FAR(at, p) (((u8 *)(p) - (u8 *)(((uintptr_t)(at) + 4) & ~3)) >> 2)
	*mova |= FAR(mova, r); *get_ |= FAR(get_, r); *t |= FAR(t, o - 4); *mov2 |= FAR(mov2, r); *l |= FAR(l, o - 2);
}
static void leave_why(u32 pc, int n, int why) {
	if (why == JS_IDLE) MOVI(0, 13); else { if (n > 127) { ADDI(-127, 13); n -= 127; } if (n) ADDI(-n, 13); }
	literal(pc, 0); literal((u32)(uintptr_t)sh2_leave, 1); E(0x412B); MOVI(why, 1);
}
static void put_stubs(void) {
	for (int k = 0; k < naheads; k++) if (ahead[k].at) bad = no_ahead = 1;      /* the block has ended before */
	for (int i = 0; i < nstubs; i++) {
		Stub *s = stubs + i; const In *f = s->f; patch(s->from, o);
		switch (s->kind) {
		case S_EXIT: leave_to(s->to, s->cyc, s->live); continue;
		case S_INTERP: leave_why(f->pc, s->cyc - f->cyc, JS_INTERP); continue;
		case S_LEAVE: leave_why(f->pc + 2, s->cyc, JS_TIME); continue;
		case S_LOAD: literal((u32)(uintptr_t)rd_[f->size], 1); E(0x410B); E(NOP); MOV(0, into(f)); break;
		case S_ZERO: literal((u32)(uintptr_t)(s->D == 10 ? sh2_zero10 : sh2_zero11), 1); E(0x410B); E(NOP); break;
		case S_STORE: fetch_any(s->to, 1); literal((u32)(uintptr_t)wr_[f->size], s->D); E(0x400B | s->D << 8); E(NOP); break;
		}
		if (s->split) { finish(f); leave_to(f->pc + 2, s->cyc, s->live); }      /* what follows counts on a page that is not there */
		else { int d = s->back - o - 2; if (d < -2048) bad = 1; E(0xA000 | (d & 0xFFF)); E(NOP); }
	}
}
static void sr_to(int r) {                       /* what the program sees as SR. r0 is lost */
#ifndef __linux__
	LDC_(JS_SR, r); E(0x0002); NM(0x200A, 0, r); literal(0x301, 10); held[0].g = -1; NM(0x2009, 0, 10); NM(0x200A, r, 0);      /* T, M and Q from the processor */
#else
	LDC_(JS_SR, r); E(0x0029); NM(0x200B, r, 0);
#endif
}
static void sr_from(const In *f) {               /* r1 */
	literal((u32)(uintptr_t)sh2_setsr, 0); E(0x400B); E(NOP); E(0x0129); E(0x4015); Stub *s = stub(S_LEAVE, f, 1); s->from = o; E(0x8D00); E(0x4101);
}
/* ---- everything but jumps. live: T is wanted afterwards */
static void one(const In *f, int live) {
	int n = f->op >> 8 & 15, m = f->op >> 4 & 15, op = f->op;
	switch (f->kind) {
	case CONST: {
		u32 v = f->imm;
		if (f->size && varies(v, f->size)) {
			int r = f->v < 8 ? f->v + 2 : 1; literal((u32)(uintptr_t)(who->map[v >> 16].rd + v), 0); E((f->size == 2 ? 0x6001 : 0x6002) | r << 8); if (f->size == 4) SWAPW(r, r);
			if (f->v >= 8) STC_(1, off(f->v)); lose(f->wr); break;
		}
		if (f->size) {
			if (fixed(v)) v = f->size == 2 ? (u32)(s32)(s16)peek(who, v) : (u32)peek(who, v) << 16 | peek(who, v + 2);
			else v = f->size == 2 ? (u32)(s32)(s16)peek(who, v) : (u32)peek(who, v) << 16 | peek(who, v + 2);
		}
		lose(f->wr); if (f->v < 8) literal(v, f->v + 2); else { literal(v, 1); STC_(1, off(f->v)); } known |= f->wr; value[f->v] = v; break; }
	case ALU:
		if (op == NOP) break;
		if (op >> 12 == 7) { add_to(n, f->imm); moved(n, f->imm); break; }
		if ((op & 0xF00F) == 0x6003) { int r = get(m, 1); put(r, n); u32 k = known >> m & 1, v = value[m]; if (n != m) { lose(B(n)); if (k) { known |= B(n); value[n] = v; } } break; }
		if (op == 0x08 || op == 0x18 || op == 0x28 || op == 0x19) { E(op); break; }
		{
			int two = op >> 12 != 4 && !(op >> 12 == 0 && (op & 15) != 7), h = f->rd >> n & 1 ? get(n, 1) : n < 8 ? n + 2 : 1;
			if (two) { int k = get(m, 0); E((op & 0xF00F) | h << 8 | k << 4); } else E((op & 0xF0FF) | h << 8);
			if (f->wr >> n & 1) { if (n >= 8) STC_(1, off(n)); lose(B(n)); }
		}
		break;
	case IMM0: MOV(2, 0); E(op); if (f->wr) { MOV(0, 2); lose(1); } break;
	case LOAD: if (SETS_SR(op)) { load(f, n, 0, 1, 0, S_INTERP); held[0].g = held[1].g = -1; add_to(n, 4); moved(n, 4); sr_from(f); break; }
		load(f, f->b, f->disp, into(f), live, S_LOAD); finish(f); if (f->v < 18) lose(B(f->v)); if (f->post) moved(f->b, f->post); break;
	case STORE: if (f->v == 20) { sr_to(1); STC_(1, JS_TMP); } store(f, value_of(f), f->post < 0 ? f->post : f->disp, live); if (f->post) { add_to(f->b, f->post); moved(f->b, f->post); } break;
	case MACS: {
		load(f, n, 0, 1, live, S_INTERP); STC_(1, JS_TMP); load(f, m, n == m ? f->size : 0, 1, live, S_INTERP); STC_(1, JS_TMP + 4);
		add_to(n, f->size); moved(n, f->size); add_to(m, f->size); moved(m, f->size); MOV(14, 0); ADDI(JS_TMP, 0);
#ifdef __linux__
		MOV(0, 1); ADDI(4, 1); E(0x001F); break; }       /* and does not count up twice */
#else
		E(0x000F); break; }
#endif
	case BITS:
		load(f, GBR, 0, 1, live && !(f->t & T_WR), S_LOAD); MOV(1, 0); E((op & 0xFF) | (0xC800 + ((op & 0x300)))); if (f->t & T_WR) break;
		STC_(0, JS_TMP); store(f, 20, 0, live); break;
	case SPECIAL:
		if ((op & 0xF0FF) == 0x0022) { int r = n < 8 ? n + 2 : 1; literal(SELF(vbr), 0); E(0x00EE | r << 8); if (n >= 8) STC_(1, off(n)); lose(B(n)); break; }
		if (op == (n << 8 | 2)) { sr_to(1); put(1, n); lose(B(n)); break; }
		if (SETS_SR(op)) { fetch(n, 1); sr_from(f); break; }
		{
		int from = (op & 0xF0FF) == 0x0012 ? GBR : (op & 0xF0FF) == 0x002A ? PR : n, to = (op & 0xF0FF) == 0x402A ? PR : (op & 0xF0FF) == 0x401E ? GBR : n;
		int r = get(from, 1), k = known >> from & 1; put(r, to); u32 v = value[from]; lose(B(to)); if (k) { known |= B(to); value[to] = v; } break; }
	}
}
/* ---- a block */
static In ins[MOST + 2]; static u8 live[MOST + 2]; static int nins;
static int w_base, w_size; static u32 w_at;
static int waits(int last) {                     /* does it only look and go round? */
	u32 done = 0, seen = 0; int t = 0, tr = 0;
	for (int i = 0; i <= last; i++) {
		In *f = ins + i; if (f->kind == CONST && f->size && varies(f->imm, f->size)) return 0; if (f->kind != ALU && f->kind != IMM0 && f->kind != CONST && f->kind != COND && !(f->kind == LOAD && !f->post) && !(f->kind == JUMP && f->op >> 12 == 10)) return 0;
		seen |= f->rd & ~done; done |= f->wr; if (f->t & T_RD && !t) tr = 1; if (f->t & T_WR) t = 1;
	}
	if (seen & done || tr && t) return 0;
	int n = 0; for (int i = 0; i <= last; i++) if (ins[i].kind == LOAD) {      /* one place that it looks at: then nobody has to run it again before that changes */
		In *f = ins + i; if (n++ || f->x >= 0) { w_base = -1; return 1; }
		w_base = f->b; w_size = f->size; w_at = f->disp; if (done >> f->b & 1) { w_base = -1; if (known >> f->b & 1 && !(f->wr >> f->b & 1)) w_base = 18, w_at += value[f->b]; }
	}
	return 1;
}
static u8 head[MOST + 2];                        /* this one can be jumped to: not in a slot */
static int inside(int i, u32 to) { u32 d = (to - ins[i].pc) >> 1; return !no_ahead && !(to & 1) && to > ins[i].pc && d <= 12 && i + (int)d < nins && head[i + d]; }
static void go_ahead(u16 *at, u32 to, int bra, int lv) {
	if (naheads == MOST) { bad = 1; return; } int k = naheads++; ahead[k].at = at; ahead[k].to = to; ahead[k].cyc = cyc; ahead[k].bra = bra; ahead[k].live = lv; memcpy(ahead[k].h, held, sizeof held); ahead[k].known = known; memcpy(ahead[k].value, value, sizeof value);
}
static int arrive(u32 pc, int reached) {         /* only what every way here agrees on is still true */
	for (int k = 0; k < naheads; k++) if (ahead[k].at && ahead[k].to == pc) {
		if (ahead[k].bra) { int d = o - ahead[k].at - 2; *ahead[k].at = 0xA000 | (d & 0xFFF); } else { int d = o - ahead[k].at - 2; if (d > 127) bad = no_ahead = 1; *ahead[k].at |= d & 255; }
		ahead[k].at = NULL;
		if (!reached) { memcpy(held, ahead[k].h, sizeof held); known = ahead[k].known; memcpy(value, ahead[k].value, sizeof value); reached = 1; if (ahead[k].cyc > cyc) cyc = ahead[k].cyc; continue; }
		for (int i = 0; i < 2; i++) if (held[i].g != ahead[k].h[i].g || held[i].born != ahead[k].h[i].born || held[i].lo != ahead[k].h[i].lo || held[i].hi != ahead[k].h[i].hi) held[i].g = -1;
		for (int i = 0; i < 18; i++) if (known >> i & 1 && (!(ahead[k].known >> i & 1) || ahead[k].value[i] != value[i])) known &= ~(1u << i);
		if (ahead[k].cyc > cyc) cyc = ahead[k].cyc;
	}
	return reached;
}
static int body(u16 *start) {
	u32 pc0 = ins[0].pc; cyc = 0; int reached = 1; memset(head, 0, sizeof head);
	for (int i = 0; i < nins; i++) { head[i] = 1; if (ins[i].kind == JUMP || ins[i].kind == COND && ins[i].slot) i++; }
	for (int i = 0; i < nins; i++) {
		In *f = ins + i, *g = f + 1; int n = f->op >> 8 & 15, dyn = 0; u32 to = f->imm;
		reached = arrive(f->pc, reached); if (!reached) { if (f->kind == JUMP || f->kind == COND && f->slot) i++; continue; }
		if (f->kind == RARE) { leave_why(f->pc, cyc, JS_INTERP); { reached = 0; continue; } }
		if (f->kind == COND) {
			int on = !(f->op & 0x200), kept = 0;               /* jumps when T is set */
			if (f->slot) { u32 v2 = 0; int two = 0;
				if (g->kind == CONST && g->op >> 12 != 14) {      /* the address counts from where it goes to, if it goes there */
					g->alt = g->op >> 12 == 9 ? to + 2 + (g->op & 255) * 2 : ((to + 2) & ~3) + (g->op & 255) * 4; two = !g->size || fixed(g->imm) && fixed(g->alt) && !varies(g->imm, g->size) && !varies(g->alt, g->size) ? 1 : -1;
					if (two > 0) v2 = !g->size ? g->alt : g->size == 2 ? (u32)(s32)(s16)peek(who, g->alt) : (u32)peek(who, g->alt) << 16 | peek(who, g->alt + 2);
				}
				if (UNFIT(g) || two < 0) { leave_why(f->pc, cyc, JS_INTERP); i++; reached = 0; continue; } cyc += f->cyc + g->cyc; kept = g->t & T_WR; if (kept) { E(0x0129); STC_(1, JS_TMP + 4); } one(g, !kept || g->t & T_RD); i++;
				if (two) { u16 *past = o; E(on ? 0x8B00 : 0x8900); int r = g->v < 8 ? g->v + 2 : 1; literal(v2, r); if (g->v >= 8) STC_(1, off(g->v)); patch(past, o); lose(g->wr); }
				 for (int h = 0; h < 2; h++) if (held[h].by && held[h].by->f == g) held[h].g = -1; }
			else cyc += f->cyc;
			int more = f->slot ? 0 : 2;
			if (kept) { LDC_(JS_TMP + 4, 1); E(0x0029); E(0x4101); }      /* the jump asks for T as it was before, what follows for the new one */
			if (to == pc0 && !t_live(to)) {
				u16 *past = o; E((on ? 0x8B00 : 0x8900) | (kept ? 0x400 : 0)); if (kept) E(0x4001);
				if (!sh2_exact && waits(i)) { leave_why(pc0, 0, JS_IDLE); held[0].g = held[1].g = -1; }      /* or else a slow read in here leaves the loop */
				else {
					if (cyc + more > 127) bad = 1; ADDI(-(cyc + more), 13); E(0x4D15); int d = start - o - 2;
					if (d >= -128) E(0x8900 | (d & 255)); else { E(0x8B01); d = start - o - 2; E(0xA000 | (d & 0xFFF)); E(NOP); }
					leave_why(pc0, 0, JS_TIME);
				}
				patch(past, o); continue;
			}
			if (inside(i - f->slot, to)) { u16 *at = o; E((on ? 0x8900 : 0x8B00) | (kept ? 0x400 : 0)); if (kept) E(0x4001); go_ahead(at, to, 0, 1); continue; }
			Stub *s = stub(S_EXIT, f, t_live(to)); s->to = to; s->cyc += more; s->from = o; E((on ? 0x8900 : 0x8B00) | (kept ? 0x400 : 0)); if (kept) E(0x4001); continue;
		}
		if (f->kind != JUMP) { cyc += f->cyc; one(f, live[i]); continue; }
		/* always taken */
		if (UNFIT(g)) { leave_why(f->pc, cyc, JS_INTERP); i++; { reached = 0; continue; } }
		int k = f->op >> 12, reg = k >= 10 ? -1 : f->op == 0x000B ? PR : n, calls = k == 11 || (k == 0 && (f->op & 0xF0FF) == 3) || (k == 4 && (f->op & 0xFF) == 0x0B), rel = k == 0 && reg != PR, saved = 0;
		if (reg >= 0) { if (known >> reg & 1) to = value[reg] + (rel ? f->pc + 4 : 0); else dyn = 1; }
		if (g->kind == CONST && g->op >> 12 != 14) {     /* seen from where it goes to */
			if (dyn) { leave_why(f->pc, cyc, JS_INTERP); { reached = 0; continue; } }
			g->imm = g->op >> 12 == 9 ? to + 2 + (g->op & 255) * 2 : ((to + 2) & ~3) + (g->op & 255) * 4; if (g->size && !fixed(g->imm)) { leave_why(f->pc, cyc, JS_INTERP); { reached = 0; continue; } }
		}
		if (dyn && (f->rd | (calls ? B(PR) : 0)) & g->wr || dyn && calls && reg == PR) { fetch(reg, 0); STC_(0, JS_TMP); saved = 1; if (g->kind == MACS) bad = 1; }
		if (calls) { literal(f->pc + 4, 0); STC_(0, off(PR)); lose(B(PR)); }
		cyc += f->cyc + g->cyc; one(g, dyn || t_live(to)); 
		if (!dyn && k == 10 && inside(i, to) && naheads < MOST - 1) { u16 *at = o; E(0xA000); E(NOP); go_ahead(at, to, 1, 1); i++; reached = 0; continue; }
		if (!dyn) { if (to == pc0 && !sh2_exact && waits(i + 1)) leave_why(pc0, 0, JS_IDLE); else leave_to(to, cyc, t_live(to)); { reached = 0; continue; } }
		if (saved) LDC_(JS_TMP, 0); else fetch(reg, 0); if (rel) { literal(f->pc + 4, 1); NM(0x300C, 0, 1); }
		if (cyc > 127) { ADDI(-127, 13); cyc -= 127; } ADDI(-cyc, 13); literal((u32)(uintptr_t)sh2_jump, 1); E(0x412B); E(NOP); reached = 0;
	}
	if (reached) leave_to(ins[nins - 1].pc + 2, cyc, 1); return 1;
}
#define VARIES 0x5A17C0DE                         /* stands for a constant that is read each time */
static u32 text_of(u32 a, int size) { return varies(a, size) ? VARIES : size == 2 ? peek(who, a) : (u32)peek(who, a) << 16 | peek(who, a + 2); }
static Block *make(Sh2 *s, u32 pc) {
	if (nblocks >= BLOCKS || o > limit || nexits > EXITS - 100) sh2_flush();
	killed = 0; w_base = -1; own = pc >> 29 == 6; Block *b = blocks + nblocks; u16 *start; u32 lit = ~0u, lit_end = 0;
	no_ahead = 0;
	for (int most = MOST; ; most = again ? most : most * 2 / 3) {
		nins = again = 0; int jump = 0;
		for (u32 a = pc; nins < most || (nins && (ins[nins - 1].kind == JUMP || (ins[nins - 1].kind == COND && ins[nins - 1].slot))); a += 2) {
			In *f = ins + nins; decode(a, peek(s, a), f); int slot = nins && (ins[nins - 1].kind == JUMP || (ins[nins - 1].kind == COND && ins[nins - 1].slot)); nins++;
			if (slot && ins[nins - 2].kind == JUMP || (!slot && f->kind == RARE)) {      /* does an earlier jump lead over it? */
				int over = 0; for (int i = nins - 14 < 0 ? 0 : nins - 14; i < nins - 1; i++) if (!no_ahead && (ins[i].kind == COND || ins[i].kind == JUMP && ins[i].op >> 12 == 10) && (u32)ins[i].imm == a + 2) over = 1;
				if (!over || nins >= most) { jump = 1; break; }
			}
			if ((a & 0xFFFF) == 0xFFFE && !readable(a + 2)) break;
		}
		int l = 1; for (int i = nins - 1; i >= 0; i--) {
			In *f = ins + i; if (f->kind == RARE) l = 1; live[i] = l; if (f->kind == COND) l = 1; else { if (f->t & T_WR) l = 0; if (f->t & T_RD) l = 1; }
			if (f->kind == RARE) l = 1; if (f->kind == JUMP) l = !(f[1].t & T_WR) || f[1].t & T_RD;
		}
		bad = 0; npool = nstubs = naheads = nasked = 0; known = 0; held[0].g = held[1].g = -1; start = o = (u16 *)(((uintptr_t)o + 3) & ~3);
		body(start); put_stubs(); put_pool();
		if (!bad && !again) break; o = start; if (most <= 1 && !again) return NULL;
	}
	icache_sync_range((uintptr_t)start, (uintptr_t)o - (uintptr_t)start); sh2_stats.host += o - start;
	for (int i = 0; i < nins; i++) if (ins[i].kind == CONST && ins[i].size) { if ((u32)ins[i].imm < lit) lit = ins[i].imm; if ((u32)ins[i].imm + ins[i].size > lit_end) lit_end = ins[i].imm + ins[i].size;
		if (ins[i].alt) { if (ins[i].alt < lit) lit = ins[i].alt; if (ins[i].alt + ins[i].size > lit_end) lit_end = ins[i].alt + ins[i].size; } }
	int h = pc >> 1 & (LOOK - 1); b->pc = pc; b->end = ins[nins - 1].pc + 2; b->lit = lit; b->lit_end = lit_end; b->code = start; b->in = 0; b->dead = 0; b->cpu = s->id; b->w_base = w_base; b->w_size = w_size; b->w_at = w_at; b->next = look[h]; look[h] = nblocks++;
	mark(s->id, pc, b->end);
	for (int i = 0; i < nins; i++) if (ins[i].kind == CONST && ins[i].size && !varies(ins[i].imm, ins[i].size)) mark(s->id, ins[i].imm, ins[i].imm + ins[i].size);
	for (int i = 0; i < nins; i++) if (ins[i].alt && ins[i].size) mark(s->id, ins[i].alt, ins[i].alt + ins[i].size);
	sh2_stats.blocks++; sh2_stats.guest += nins;
	/* Some programs put one part after the other into the same place. What it was made from stays with the block: when that is back, the block is, too */
	b->text = NULL; for (int i = 0; i < nins; i++) if (ins[i].kind == CONST && ins[i].size == 4 && (text_of(ins[i].imm, 4) == VARIES && !varies(ins[i].imm, 4) || ins[i].alt && text_of(ins[i].alt, 4) == VARIES && !varies(ins[i].alt, 4))) nasked = 999;      /* the one number that cannot be told apart */
	if (nasked < MOST * 2 + 8) {
		b->text = o; *o++ = nins; u16 *nl = o++; *nl = 0; *o++ = nasked; *o++ = 0; for (int i = 0; i < nins; i++) *o++ = ins[i].op; if ((uintptr_t)o & 2) E(0);
		u32 *q = (u32 *)o; for (int i = 0; i < nins; i++) if (ins[i].size && (ins[i].kind == CONST)) { *q++ = ins[i].imm | (ins[i].size == 2); *q++ = text_of(ins[i].imm, ins[i].size); ++*nl; if (ins[i].alt) { *q++ = ins[i].alt | (ins[i].size == 2); *q++ = text_of(ins[i].alt, ins[i].size); ++*nl; } }
		for (int i = 0; i < nasked; i++) { *q++ = asked[i].pc; *q++ = asked[i].yes; }
		o = (u16 *)q;
	}
	if (own) cached[s->id][ncached[s->id]++] = b - blocks; return b;
}
/* was there one for what is there now? */
static Block *revive(Sh2 *s, u32 pc) {
	if (flush_wanted || nexits > EXITS - 100) return NULL;
	for (int n = look[pc >> 1 & (LOOK - 1)]; n; n = blocks[n].next) {
		Block *b = blocks + n; if (b->pc != pc || !b->dead || !b->text || b->cpu != s->id) continue;
		uintptr_t d = s->map[pc >> 16].rd; u16 *t = b->text; int k = t[0], nl = t[1], na = t[2], bad = 0; if (memcmp(t + 4, (void *)(d + pc), k * 2)) continue;
		own = pc >> 29 == 6; u32 *q = (u32 *)(((uintptr_t)(t + 4 + k) + 3) & ~3), *l = q;
		for (int i = 0; i < nl && !bad; i++, q += 2) bad = text_of(q[0] & ~1, q[0] & 1 ? 2 : 4) != q[1];
		for (int i = 0; i < na && !bad; i++, q += 2) bad = t_live_(q[0]) != (int)q[1];
		if (bad) continue;
		b->dead = 0; mark(s->id, pc, b->end); for (int i = 0; i < nl; i++, l += 2) if (l[1] != VARIES) mark(s->id, l[0] & ~1, (l[0] & ~1) + (l[0] & 1 ? 2 : 4));
		if (own) cached[s->id][ncached[s->id]++] = n; return b;
	}
	return NULL;
}
static Block *block_at(Sh2 *s, u32 pc) {
	who = s; if (!readable(pc)) return NULL;
	Hash *h = (Hash *)s->hash + (pc >> 1 & (HASHES - 1));
	for (int i = look[pc >> 1 & (LOOK - 1)]; i; i = blocks[i].next) if (blocks[i].pc == pc && !blocks[i].dead && (pc >> 29 != 6 || blocks[i].cpu == s->id)) { h->pc = pc; h->code = blocks[i].code; return blocks + i; }
	Block *b = revive(s, pc); if (!b) b = make(s, pc); if (b) { h = (Hash *)s->hash + (pc >> 1 & (HASHES - 1)); h->pc = pc; h->code = b->code; } return b;
}
static int begin(void) {
	for (int i = 0; i < 2; i++) if (!sh2[i].hash && !(sh2[i].hash = malloc(HASHES * sizeof(Hash)))) return -1;
	if (!(blocks = malloc(BLOCKS * sizeof *blocks)) || !(look = malloc(LOOK * 2)) || !(exits = malloc(EXITS * sizeof *exits))) return -1;
#ifdef __linux__
	base = mmap((void *)0x20000000, CODE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#else
	base = memalign(32, CODE_SIZE);
#endif
	limit = base + (CODE_SIZE - 8192) / 2; sh2_flush(); return 0;
}
#ifdef __linux__
u16 *sh2_start, *sh2_stop;                        /* the test wants to see it */
#endif
int sh2_is_code(unsigned long pc) { return pc - (unsigned long)base < CODE_SIZE; }
void *sh2_code_base(void) { return base; }
#include <stdio.h>
void sh2_dump(int at, int n) {                   /* for the profile: which program is this from */
	int b = 0; for (int i = 1; i < nblocks; i++) if ((u8 *)blocks[i].code - (u8 *)base <= at && (!b || blocks[i].code > blocks[b].code)) b = i;
	printf("PROFBL %x block %lx-%lx starts %x:", at, (unsigned long)blocks[b].pc, (unsigned long)blocks[b].end, (int)((u8 *)blocks[b].code - (u8 *)base)); for (int i = 0; i < n / 2; i++) printf(" %04x", base[at / 2 + i]); printf("\n");
}
#ifdef SH2_HIST                                  /* counts by address: 0 to 3 as JS_..., 4: one instruction by itself */
#include <stdio.h>
static struct { u32 pc, op; int why, n; } seen_[4096]; int sh2_hist_on;
static void count(Sh2 *s, u32 pc, int why) { if (!sh2_hist_on) return; pc |= s->id; u32 h = (pc >> 1) * 5 + why & 4095; while (seen_[h].n && (seen_[h].pc != pc || seen_[h].why != why)) h = h + 1 & 4095; seen_[h].pc = pc; seen_[h].why = why; seen_[h].op = peek(s, pc & ~1); seen_[h].n++; }
void sh2_hist(void) { for (int k = 0; k < 40; k++) { int b = 0; for (int i = 0; i < 4096; i++) if (seen_[i].n > seen_[b].n) b = i; if (seen_[b].n) printf("%8d why %d SH-2 %d %08x %04x\n", seen_[b].n, seen_[b].why, seen_[b].pc & 1, seen_[b].pc & ~1, seen_[b].op); seen_[b].n = 0; } }
#else
#define count(s, pc, why)
#endif
int sh2_run(Sh2 *s, int cycles) {
	if (cycles <= 0) return 0;
	if (s->waits) {
		if (s->waits == 3 ? sh2_still(s) : s->level <= (int)SH2_LEVEL(s) && (s->waits == 1 ? *s->wait : sh2_r16(s, s->wait_at)) == s->wait_value) { if (s->waits == 3) sh2_rests(s, cycles); s->done += cycles; return cycles; }
		if (s->waits == 3) sh2_spun(s);
		s->waits = 0;
	}
	if (!base && begin()) return sh2_interpret(s, cycles);
	s->left = s->slice = cycles; Record *open = NULL; int flushes = 0;
	while (s->left > 0) {
		if (flush_wanted) { sh2_flush(); open = NULL; }
		if (s->level > (int)SH2_LEVEL(s)) { sh2_take_irq(s); open = NULL; }
		if (s->asleep) { s->left = 0; break; }
		Block *b = block_at(s, s->pc);
		if (!b) { count(s, s->pc, 4); sh2_step(s); sh2_stats.stepped++; open = NULL; continue; }
		if (open && flushes == sh2_stats.flushes && nexits < EXITS) { exits[nexits].at = open; exits[nexits].next = b->in; b->in = nexits++; open->code = b->code; }
		open = NULL; sh2_stats.enters++;
		int why = sh2_enter(s, b->code, s->map); s->left += s->hold; s->hold = 0; count(s, why == JS_LINK ? ((Record *)(uintptr_t)s->pc)->to : s->pc, why == JS_TIME && s->left > 0 ? 5 : why);
		if (why == JS_LINK) { open = (Record *)(uintptr_t)s->pc; s->pc = open->to; flushes = sh2_stats.flushes; }
		else if (why == JS_INTERP && peek(s, s->pc) == 0x002B && peek(s, s->pc + 2) == 9) {      /* rte: the way out of every interrupt */
			if (s->left > 0) { u32 sp = s->r[15], v; s->pc = sh2_r32(s, sp); v = sh2_r32(s, sp + 4) & 0x3F3;
				if (s->level > (int)(v >> 4 & 15)) { s->sr = (v & ~0xF1) | s->level << 4; s->t = v & 1; s->pc = sh2_r32(s, s->vbr + s->vector * 4); s->left -= 17; continue; }      /* the next one right after it: what it would put on the stack is there */
				s->r[15] = sp + 8; s->sr = v & ~1; s->t = v & 1; s->left -= 4; if (POLL && !sh2_exact && s->left > 0 && sh2_again(s)) { s->waits = 3; sh2_rests(s, s->left); s->left = 0; sh2_stats.idle++; } }
		}
		else if (why == JS_INTERP) { if (s->level <= (int)SH2_LEVEL(s) && s->left > 0) { sh2_step(s); sh2_stats.stepped++; } }
		else if (why == JS_IDLE) {
			sh2_stats.idle++; int left = s->left; s->left = left > 200 ? left - 200 : 0;      /* unknown: again and again, at other places of the line */
			for (int i = look[s->pc >> 1 & (LOOK - 1)]; i; i = blocks[i].next) if (blocks[i].pc == s->pc && !blocks[i].dead && (s->pc >> 29 != 6 || blocks[i].cpu == s->id)) {
				Block *b = blocks + i; if (b->w_base < 0 || b->w_size == 4) break;
				u32 a = (b->w_base == 18 ? 0 : (&s->r[0])[b->w_base]) + b->w_at; uintptr_t d = s->map[a >> 16].rd; if ((a >> 24 & 31) == 4 || !d && !(a >> 29 < 2 && (a & 0x1FFFFFFF) >= 0x4000 && (a & 0x1FFFFFFF) < 0x4200 && (a & 0x3E) != 0x12 || (a & ~1) == 0xFFFFFE04)) break;
				a &= ~1; if (!d && (a & 0x1FFFFFFF) == 0x410A) { s->left = left > 40 ? left - 40 : 0; break; }      /* changes within each line: sh2spin.c knows which bits matter */
				s->left = 0; if (!d && comm(a, 2)) { s->wait = (u16 *)(uintptr_t)comm(a, 2); s->waits = 1; s->wait_value = *s->wait; break; }
				s->waits = d ? 1 : 2; s->wait = (u16 *)(d + a); s->wait_at = a; s->wait_value = d ? *s->wait : sh2_r16(s, a); break;
			}
		}
	}
	if (!s->waits && !s->asleep && !sh2_exact && POLL && sh2_spins(s)) { s->waits = 3; sh2_stats.idle++; }
#ifdef __linux__
	sh2_start = base; sh2_stop = o;
#endif
	int d = cycles - s->left; s->done += d; s->left = s->slice = 0; return d;
}
#endif
