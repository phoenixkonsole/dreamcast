/* The two RISC processors of the Jaguar, GPU and DSP: registers and the interpreter, which is also the measure for the recompiler.
 * What the rarer instructions do exactly follows Virtual Jaguar. GPL v3 or later. */
#include "jag.h"
#include <stddef.h>
#include <stdlib.h>

Risc gpu, dsp;

u32 risc_divide(u32 a, u32 b, int offset, u32 *remain) {
	if (!b) { *remain = a; return 0xFFFFFFFF; }
	if (!offset && b < 0x80000000) { u32 q = a / b, r = a % b; *remain = q & 1 ? r : r - b; return q; }
	if (offset && (a >> 16) < b) { u64 n = (u64)a << 16; u32 q = n / b, r = n % b; *remain = q & 1 ? r : r - b; return q; }
	u64 wk = offset ? a >> 16 : 0, sub = (1ull << 33) - b; u32 q = offset ? a << 16 : a, neg = 0;
	for (int i = 0; i < 32; i++) {
		wk = (wk << 1 | q >> 31) & 0x1FFFFFFFFull; q <<= 1;
		wk = (wk + (neg ? b : sub)) & 0x1FFFFFFFFull; neg = wk >> 32 & 1; q |= neg ^ 1;
	}
	*remain = wk; return q;
}

/* ---- registers */
static void bank(Risc *p) { p->bank = p->flags & IMASK ? 0 : p->flags & REGPAGE ? 32 : 0; }
void risc_retire(Risc *p) { p->retire = 0; bank(p); if (p->recheck) { p->recheck = 0; risc_irqs(p); } }
/* A write to the flags by the processor itself takes effect one instruction later: that one still has the old registers and cannot be
 * interrupted. A jump that is taken in between finishes it at once. */
void risc_flags(Risc *p, u32 v, int self) {
	u32 was = p->flags;
	p->fz = !(v & 1); p->fc = v >> 1 & 1; p->fn = v << 29;
	p->flags = (v & ~0xFu & ~(p->dsp ? 0x23E00u : 0x3E00u)) | (v & was & IMASK);
	p->ctrl &= ~((v & 0x3E00) >> 3); if (p->dsp) p->ctrl &= ~((v & 0x20000) >> 1);
	if (self) { p->retire = 2; if (was & IMASK && !(v & IMASK)) p->recheck = 1; if (p->ctrl & p->flags << 2 & 0x7C0) p->recheck = 1; }
	else { p->retire = p->recheck = 0; bank(p); risc_irqs(p); }
}
static u32 pending(Risc *p) { u32 b = p->ctrl >> 6 & 31 & p->flags >> 4; if (p->dsp && p->ctrl & p->flags & 0x10000) b |= 32; return b; }
void risc_irqs(Risc *p) {
	if (!RUNS(p) || p->flags & IMASK || (p->retire && p->recheck)) return;
	u32 b = pending(p);
	if (!b) return;
	int n = 31 - __builtin_clz(b);
	p->flags |= IMASK; p->retire = p->recheck = 0; p->idle = 0; bank(p);
	u32 back = p->slot ? (u32)p->target : p->pc;
	if (!IN_IRQ(p)) p->under = p->r[31];
	p->r[31] -= 4; const u32 sp = (p->r[31] & 0xFFFFFC) - p->base;
	if (sp <= p->mask) { put32(p->ram, sp, back - 2); risc_code_changed(p, sp, 4); } else bus_w32(p->r[31] & ~3u, back - 2, p->dsp ? DSP : GPU);
	p->r[30] = p->base + n * 16;
	if (p->slot) p->target = p->r[30]; else p->pc = p->r[30];
}
void risc_irq(Risc *p, int line) {
	if (!RUNS(p)) return;
	p->ctrl |= line == 5 ? 0x10000 : 0x40 << line; p->idle = 0;
}
#ifdef JIT
static void execute(Risc *p, u32 op); void risc_execute(Risc *p, u32 op) { execute(p, op); }
#endif
u32 risc_reg_read(Risc *p, u32 a) {
	switch (a) {
	case 0x00: return (p->flags & ~7u) | !p->fz | p->fc << 1 | (p->fn >> 31) << 2;
	case 0x04: return p->mtxc;
	case 0x08: return p->mtxa;
	case 0x0C: return 0;
	case 0x10: return p->pc;
	case 0x14: return p->ctrl | (p->dsp ? 0x2000 : 0x2000);     /* version 2 */
	case 0x18: return p->dsp ? p->mod : p->hidata;
	default: return p->remain;
	}
}
void risc_reg_write(Risc *p, u32 a, u32 v, int self) {
	switch (a) {
	case 0x00: risc_flags(p, v, self); break;
	case 0x04: p->mtxc = v; break;
	case 0x08: p->mtxa = v & 0xFFC; break;
	case 0x10: p->pc = v & 0xFFFFFE; p->idle = 0; break;
	case 0x14: {
		int was = RUNS(p);
#ifdef TRAP
		if (getenv("RT")) fprintf(stderr, "%s ctrl %08X self %d pc %06X 68k %06X\n", p->dsp ? "dsp" : "gpu", v, self, p->pc, cpu_get(16));
#endif
		u32 keep = p->dsp ? 0x1F7C0u : 0xF7C0u;
		if (v & 2) { if (p->dsp) jerry_irq(1); else tom_irq(1); }
		p->ctrl = (p->ctrl & keep) | (v & ~(keep | 6));
		if (v & 4 && RUNS(p)) risc_irq(p, 0);
		if (!was && RUNS(p)) { p->idle = 0; p->retire = 0; bank(p); if (!self) { if (p->dsp) { p->ctrl &= ~0x7C0u | (p->flags >> 4 & 31) << 6; jag_dsp_starts(); } jag_sync(p->dsp); } }
		if (self && (!RUNS(p) || v & 4 || v & 2)) p->left = p->left > 0 ? p->left - 0x100000 : p->left;     /* look again */
		break; }
	case 0x18: if (p->dsp) p->mod = v; else p->hidata = v; break;
	case 0x1C: p->divc = v; break;
	}
}

/* ---- interpreter */
#define Q(n) ((n) ? (n) : 32)
#define ZN(v) (p->fz = p->fn = (v))
static inline int jumps(Risc *p, int cc) {
	int z = !p->fz, k = cc & 16 ? p->fn >> 31 : p->fc;
	if (cc & 1 && z) return 0;
	if (cc & 2 && !z) return 0;
	if (cc & 4 && k) return 0;
	if (cc & 8 && !k) return 0;
	return 1;
}
static u32 fetch(Risc *p, u32 a) { return LIKELY(a - p->base <= p->mask) ? mem16(p->ram, (a - p->base) & ~1u) : bus_r16(a, p->dsp ? DSP : GPU); }
static void mmult(Risc *p, int s, int d) {
	int n = p->mtxc & 15, step = p->mtxc & 16 ? 4 * n : 4; s64 sum = 0; u32 a = p->mtxa & 0xFFC;
	for (int i = 0; i < n; i++) {
		u32 v = p->r[32 + ((s + (i >> 1)) & 31)];
		sum += (s16)(i & 1 ? v >> 16 : v) * (s16)mem16(p->ram, a + 2);
		a = (a + step) & 0xFFC;
	}
	p->mtxa = a; if (p->dsp) p->acc = sum;
	ZN(p->r[p->bank + d] = (u32)sum);
}
/* Cycles beyond the one each instruction takes, on average: memory outside, division, jumps */
#define SLOW_LOAD 4
#define SLOW_STORE 2

#define LOCAL(a) (((a) & 0xFFFFFF) - p->base <= p->mask)
#define OWN(a) (((a) - p->base) & p->mask & ~3u)
static void execute(Risc *p, u32 op) {
	u32 *r = p->r + p->bank, s = op >> 5 & 31, d = op & 31, a = r[s], b = r[d], v; int who = p->dsp ? DSP : GPU;
	switch (op >> 10) {
	case 0: v = b + a; p->fc = v < b; ZN(r[d] = v); break;                               /* add */
	case 1: { u64 w = (u64)a + b + p->fc; p->fc = w >> 32; ZN(r[d] = (u32)w); break; }           /* addc */
	case 2: a = Q(s); v = b + a; p->fc = v < b; ZN(r[d] = v); break;
	case 3: r[d] = b + Q(s); break;
	case 4: v = b - a; p->fc = b < a; ZN(r[d] = v); break;
	case 5: { u64 w = (u64)b - a - p->fc; p->fc = w >> 32 & 1; ZN(r[d] = (u32)w); break; }       /* subc */
	case 6: a = Q(s); v = b - a; p->fc = b < a; ZN(r[d] = v); break;
	case 7: r[d] = b - Q(s); break;
	case 8: p->fc = b != 0; ZN(r[d] = -b); break;
	case 9: ZN(r[d] = b & a); break;
	case 10: ZN(r[d] = b | a); break;
	case 11: ZN(r[d] = b ^ a); break;
	case 12: ZN(r[d] = ~b); break;
	case 13: p->fz = b & 1u << s; break;                                                         /* btst */
	case 14: ZN(r[d] = b | 1u << s); break;
	case 15: ZN(r[d] = b & ~(1u << s)); break;
	case 16: ZN(r[d] = (u16)a * (u16)b); break;
	case 17: ZN(r[d] = (s16)a * (s16)b); break;
	case 18: v = (s16)a * (s16)b; p->acc = (s32)v; ZN(v); break;                          /* imultn */
	case 19: r[d] = (u32)p->acc; break;
	case 20: p->acc += (s16)a * (s16)b; break;
	case 21: r[d] = risc_divide(b, a, p->divc & 1, &p->remain); p->left -= 8; break;
	case 22: p->fc = b >> 31; if (b >> 31 && b != 0x80000000) b = -b; ZN(r[d] = b); break;  /* abs */
	case 23: p->fc = (s32)a < 0 ? b >> 31 : b & 1; v = (s32)a < 0 ? (s32)a <= -32 ? 0 : b << -(s32)a : a >= 32 ? 0 : b >> a; ZN(r[d] = v); break;
	case 24: p->fc = b >> 31; ZN(r[d] = s ? b << (32 - s) : 0); break;                       /* shlq */
	case 25: p->fc = b & 1; ZN(r[d] = s ? b >> s : 0); break;
	case 26: p->fc = (s32)a < 0 ? b >> 31 : b & 1; v = (s32)a < 0 ? (s32)a <= -32 ? 0 : b << -(s32)a : (u32)((s32)b >> (a >= 32 ? 31 : a)); ZN(r[d] = v); break;
	case 27: p->fc = b & 1; ZN(r[d] = (s32)b >> (s ? s : 31)); break;
	case 28: a &= 31; p->fc = b >> 31; ZN(r[d] = b >> a | b << (-a & 31)); break;
	case 29: p->fc = b >> 31; ZN(r[d] = b >> s | b << (-s & 31)); break;
	case 30: p->fc = b < a; ZN(b - a); break;                                                   /* cmp */
	case 31: a = (s32)(s << 27) >> 27; p->fc = b < a; ZN(b - a); break;
	case 32:
		if (p->dsp) { a = Q(s); v = b - a; p->fc = b < a; v = (v & ~p->mod) | (b & p->mod); ZN(r[d] = v); }
		else ZN(r[d] = (s32)b < 0 ? 0 : b > 0xFF ? 0xFF : b);
		break;
	case 33:
		if (p->dsp) v = (s32)b < -32768 ? (u32)-32768 : (s32)b > 32767 ? 32767 : b; else v = (s32)b < 0 ? 0 : b > 0xFFFF ? 0xFFFF : b;
		ZN(r[d] = v); break;
	case 34: r[d] = a; break;
	case 35: r[d] = s; break;
	case 36: p->r[(p->bank ^ 32) + d] = a; break;
	case 37: r[d] = p->r[(p->bank ^ 32) + s]; break;
	case 38: v = fetch(p, p->pc); r[d] = v | fetch(p, p->pc + 2) << 16; p->pc += 4; p->left -= 2; break;
	case 39: if (LOCAL(a)) r[d] = mem32(p->ram, OWN(a)); else { r[d] = bus_r8(a, who); p->left -= SLOW_LOAD; } break;
	case 40: if (LOCAL(a)) r[d] = mem32(p->ram, OWN(a)); else { r[d] = bus_r16(a, who); p->left -= SLOW_LOAD; } break;
	case 41: goto load;
	case 42: if (p->dsp) { v = p->acc >> 32; ZN(r[d] = (s32)v < -1 ? 0x80000000 : (s32)v > 0 ? 0x7FFFFFFF : b); break; }       /* sat32s, loadp */
		p->hidata = bus_r32(a & ~7u, who); r[d] = bus_r32((a & ~7u) + 4, who); if (!LOCAL(a)) p->left -= SLOW_LOAD; break;
	case 43: a = r[14] + Q(s) * 4; goto load;
	case 44: a = r[15] + Q(s) * 4; goto load;
	case 45: if (LOCAL(a)) bus_w32(a & ~3u, b & 0xFF, who); else { bus_w8(a, b, who); p->left -= SLOW_STORE; } break;
	case 46: if (LOCAL(a)) bus_w32(a & ~3u, b & 0xFFFF, who); else { bus_w16(a, b, who); p->left -= SLOW_STORE; } break;
	case 47: goto store;
	case 48: if (p->dsp) { v = b; v = (v & 0x55555555) << 1 | (v >> 1 & 0x55555555); v = (v & 0x33333333) << 2 | (v >> 2 & 0x33333333); v = (v & 0x0F0F0F0F) << 4 | (v >> 4 & 0x0F0F0F0F);
			ZN(r[d] = __builtin_bswap32(v)); break; }                                    /* mirror, storep */
		bus_w32(a & ~7u, p->hidata, who); bus_w32((a & ~7u) + 4, b, who); if (!LOCAL(a)) p->left -= SLOW_STORE; break;
	case 49: a = r[14] + Q(s) * 4; goto store;
	case 50: a = r[15] + Q(s) * 4; goto store;
	case 51: r[d] = p->pc - 2; break;
	case 54: mmult(p, s, d); p->left -= p->mtxc & 15; break;
	case 55: ZN(r[d] = ((s32)a >> 8 & 0xFF800000) | (a & 0x7FFFFF)); break;
	case 56: ZN(r[d] = a ? (u32)(31 - __builtin_clz(a) - 23) : (u32)-32); break;
	case 58: a = r[14] + a; goto load;
	case 59: a = r[15] + a; goto load;
	case 60: a = r[14] + a; goto store;
	case 61: a = r[15] + a; goto store;
	case 62: if (!p->dsp) ZN(r[d] = (s32)b < 0 ? 0 : b > 0xFFFFFF ? 0xFFFFFF : b); break;
	case 63: if (p->dsp) { a = Q(s); v = b + a; p->fc = v < b; v = (v & ~p->mod) | (b & p->mod); ZN(r[d] = v); }
		else r[d] = !s ? (b >> 10 & 0xF000) | (b >> 5 & 0xF00) | (b & 0xFF) : (b & 0xF000) << 10 | (b & 0xF00) << 5 | (b & 0xFF);
		break;
	load: r[d] = bus_r32(a & ~3u, who); if (!LOCAL(a)) p->left -= SLOW_LOAD; break;
	store: bus_w32(a & ~3u, b, who); if (!LOCAL(a)) p->left -= SLOW_STORE; break;
	default: break;                                                                         /* nop */
	}
}

/* A loop that only looks: no writes, and nothing that one round hands on to the next. from: its first instruction, to: the jump back. */
int risc_waits(Risc *p, u32 from, u32 to) {
	static const u8 kind[64] = {     /* 1: reads and writes d, 2: also reads s, 4: writes d only, 8: only reads, 16: never */
		[0]=3,[1]=16,[2]=1,[3]=1,[4]=3,[5]=16,[6]=1,[7]=1,[8]=1,[9]=3,[10]=3,[11]=3,[12]=1,[13]=8,[14]=1,[15]=1,[16]=3,[17]=3,[18]=16,[19]=16,[20]=16,[21]=16,[22]=1,[23]=3,[24]=1,[25]=1,
		[26]=3,[27]=1,[28]=3,[29]=1,[30]=10,[31]=8,[32]=1,[33]=1,[34]=6,[35]=4,[36]=16,[37]=16,[38]=4,[39]=6,[40]=6,[41]=6,[42]=16,[43]=4,[44]=4,[45]=16,[46]=16,[47]=16,[48]=16,[49]=16,[50]=16,
		[51]=4,[52]=16,[53]=16,[54]=16,[55]=6,[56]=6,[57]=0,[58]=6,[59]=6,[60]=16,[61]=16,[62]=1,[63]=1 };
	if (to < from || to - from > 48) return 0;
	/* It waits when every register it writes comes from memory or from what stays the same, not from the round before. The first pass finds
	 * what is written, the second follows what still hangs on the round before. */
	u32 written = 0, old = 0;
	for (int pass = 0; pass < 2; pass++) {
		old = written;
		for (u32 a = from; a <= to + 2; ) {
			u32 op = fetch(p, a), k = op >> 10, s = op >> 5 & 31, d = op & 31; a += k == 38 ? 6 : 2;
			if (a - 2 == to) continue;                                                            /* the jump itself */
			if (k == 53 || k == 52) return 0;
			int t = kind[k]; if (t & 16) return 0;
			if (!(t & 5)) continue;
			u32 from = 0; if (t & 2) from |= 1u << s; if (t & 1) from |= 1u << d; if (k == 43 || k == 58) from |= 1u << 14; if (k == 44 || k == 59) from |= 1u << 15;
			written |= 1u << d; if (old & from) old |= 1u << d; else old &= ~(1u << d);
		}
	}
	return !old;
}

static int plain;                        /* risc_circles wants to go round itself, to see what the loop depends on */
void risc_step(Risc *p) {
	u32 op = fetch(p, p->pc), k = op >> 10;
	p->pc += 2; p->left--;
	if (k == 52 || k == 53) {
		if (!jumps(p, op & 31)) goto done;
		u32 to = k == 52 ? p->r[p->bank + (op >> 5 & 31)] & 0xFFFFFE : p->pc + ((s32)(op << 22) >> 27) * 2, at = p->pc - 2;
		if (p->retire) { p->retire = 0; bank(p); }
		u32 next = fetch(p, p->pc); p->pc += 2; p->slot = 1; p->target = to; p->left -= 2;
		if (next >> 10 != 52 && next >> 10 != 53) execute(p, next);
		p->slot = 0; p->pc = p->target;
		if (p->retire || p->recheck) risc_retire(p);
		if (!plain && p->pc == to && to <= at && risc_waits(p, to, at)) { p->idle = 1; if (p->left > 0) { p->spare = p->left; p->left = 0; } }
		return;
	}
	execute(p, op);
done:
	if (p->retire && !--p->retire) risc_retire(p);
}
/* Goes on from head, where the processor stands, until it comes by again. 1: everything is as it was then, so it waits for somebody.
 * Loops that look at several things, keep their own notes or jump to and fro are found that way; risc_waits sees the simple ones.
 * w: what it depended on. As long as all that is the same when it comes by there, it waits again: risc_still. */
static u32 look(Risc *p, u32 a) { return LOCAL(a) ? mem32(p->ram, a - p->base) : a < RAM_SIZE ? mem32(jag_ram, a) : bus_r32(a, p->dsp ? DSP : GPU); }
static int circles(Risc *p, Wait *w) {
	const u32 head = p->pc; u32 was[64], f[4], written = 0; int rounds = 0, flags = 0, usable = 1;
	if (p->retire || p->recheck) return 0;
	p->idle = 0; w->n = 0; w->needs = 0; w->flags = 0;
#define BEGIN() (w->left = p->left, memcpy(was, p->r, 256), f[0] = p->fz, f[1] = p->fn, f[2] = p->fc, f[3] = p->bank)
#define SAME(f) (!(f)[0] == !p->fz && !(((f)[1] ^ p->fn) >> 31) && (f)[2] == p->fc)
#define NEED(x) do { if (!(written >> (x) & 1)) w->needs |= 1u << (x); } while (0)
	BEGIN();
	for (int i = 0; i < 200 && RUNS(p); i++) {
		const u32 op = fetch(p, p->pc), k = op >> 10; u32 at[2] = { p->pc, 0 }; int n = 1;
		if (k == 52 || k == 53) { if (op & 31 && !flags) w->flags = 1; if (k == 52) NEED(op >> 5 & 31); if (jumps(p, op & 31)) at[1] = p->pc + 2, n = 2; }
		for (int j = 0; j < n; j++) {                                                        /* the jump and what stands behind it */
			const u32 in = fetch(p, at[j]), kk = in >> 10, s = in >> 5 & 31, d = in & 31; const u32 *r = p->r + p->bank; u32 a; int store = 0, size = 4;
			if (kk == 52 || kk == 53) continue;
			if (kk == 1 || kk == 5 || kk - 18 <= 3 || kk == 36 || kk == 37 || kk == 54 || kk == 42 && p->dsp) return 0;
			if (!(kk - 2 < 2 || kk - 6 < 3 || kk - 12 < 4 || kk == 22 || kk - 24 < 2 || kk == 27 || kk == 29 || kk - 31 < 3 && kk != 31 || kk == 31 || kk == 35 || kk == 38 || kk - 43 < 2 || kk - 49 < 3 || kk == 57 || kk == 62 || kk == 63)) NEED(s);
			if (kk - 34 > 10 && kk != 51 && kk - 55 > 4 || kk - 45 < 6) NEED(d);
			if (kk - 39 < 6 || kk - 45 < 6 && !(kk == 48 && p->dsp) || kk - 58 < 4) {
				store = kk - 45 < 6 || kk == 60 || kk == 61;
				if (kk == 43 || kk == 49 || kk == 58 || kk == 60) NEED(14); if (kk == 44 || kk == 50 || kk == 59 || kk == 61) NEED(15);
				a = kk == 43 || kk == 49 ? r[14] + Q(s) * 4 : kk == 44 || kk == 50 ? r[15] + Q(s) * 4 : kk == 58 || kk == 60 ? r[14] + r[s] : kk == 59 || kk == 61 ? r[15] + r[s] : r[s];
				if (kk == 42 || kk == 48) size = 8; a &= size == 8 ? 0xFFFFF8 : 0xFFFFFC;
				if (!LOCAL(a) && a >= RAM_SIZE && (store || a < 0x800000 || a - 0xDFFF00 < 0x100 || a - 0x800000 >= jag_rom_size && a < 0xF00000)) return 0;
				for (; size; size -= 4, a += 4) {
					int l = 0; while (l < w->n && w->look[l].a != a) l++; if (l < w->n) { w->look[l].stored |= store; continue; } if (w->n == 16) return 0;
					w->look[l].a = a; w->look[l].v = look(p, a); w->look[l].stored = store; w->n++;
				}
			}
			if (!(kk - 45 < 6 && !(kk == 48 && p->dsp) || kk == 60 || kk == 61 || kk == 13 || kk == 30 || kk == 31 || kk == 57)) written |= 1u << d;
			if (kk - 4 < 2 || kk == 0 || kk == 2 || kk == 6 || kk == 8 || kk == 22 || kk - 23 < 9) flags = 1;
		}
		risc_step(p);
		if (p->idle && p->left <= 0) usable = 0;                /* the simple way saw it */
		if (!usable) return 1;
		if (p->pc != head) continue;
		int same = !p->retire && !p->recheck && !memcmp(p->r, was, 256) && f[3] == p->bank && (!w->flags || SAME(f));      /* flags that are written before anybody asks do not matter */
		for (int l = 0; l < w->n && same; l++) if (look(p, w->look[l].a) != w->look[l].v) same = 0;
		if (same) {
			w->pc = head; w->bank = p->bank; w->cost = w->left - p->left; w->sure = 1; w->run = 0; w->f[0] = f[0]; w->f[1] = f[1]; w->f[2] = f[2]; w->mod = p->mod; memcpy(w->r, p->r + p->bank, 128);
			p->idle = 1; p->spare = p->left > 0 ? p->left : 0; p->left = 0; return 2; }
		if (++rounds == 3) return 0;
		BEGIN(); w->n = 0; w->needs = 0; w->flags = 0; written = 0; flags = 0;
	}
	return 0;
}
/* as it was when it waited for certain: whenever it comes by like that again, it waits again */
static void known(Wait *w) { w->known = 1; memcpy(w->r0, w->r, 128); memcpy(w->f0, w->f, sizeof w->f); w->mod0 = w->mod; for (int l = 0; l < w->n; l++) w->look[l].v0 = w->look[l].v; }
int risc_circles(Risc *p, Wait *w) { plain = 1; const int r = circles(p, w); plain = 0; if (r == 2) known(w); return r; }
/* run: another number for each slice. What it looks at may have changed, without what it waits for: then it has to come by once more, the same
 * way as far as the time tells, and find everything as it was. */
int risc_still(Risc *p, Wait *w, u32 run) {
	if (p->pc != w->pc || p->bank != w->bank || p->retire || p->recheck) return 0;
	if (w->known && p->mod == w->mod0 && (!w->flags || SAME(w->f0))) {
		const u32 *r = p->r + p->bank, *q = w->r0; u32 n = w->needs; while (n && (!(n & 1) || *r == *q)) n >>= 1, r++, q++;
		int l = n ? -1 : 0; if (!n) while (l < w->n && look(p, w->look[l].a) == w->look[l].v0) l++;
		if (l == w->n) { p->idle = 1; p->spare = p->left > 0 ? p->left : 0; p->left = 0; return 1; }
	}
	int same = p->mod == w->mod && (!w->flags || SAME(w->f));
	w->mod = p->mod; w->f[0] = p->fz; w->f[1] = p->fn; w->f[2] = p->fc;
	const u32 *r = p->r + p->bank; u32 *q = w->r; for (u32 n = w->needs; n; n >>= 1, r++, q++) if (n & 1 && *r != *q) *q = *r, same = 0;
	for (int l = 0; l < w->n; l++) { const u32 v = look(p, w->look[l].a); if (v != w->look[l].v) w->look[l].v = v, same = 0; }
	if (!same) w->sure = 0; else if (w->run == run && w->left - p->left == w->cost) w->sure = 1;
	w->run = run; w->left = p->left; if (!w->sure) return 0;
	known(w);
	p->idle = 1; p->spare = p->left > 0 ? p->left : 0; p->left = 0; return 1;
}
void risc_interpret(Risc *p) { risc_irqs(p); while (p->left > 0 && RUNS(p)) risc_step(p); }

#ifndef JIT
void risc_code_changed(Risc *p, u32 a, u32 n) { p->idle = 0; }
void risc_run(Risc *p, int cycles) {
	p->spare = 0;
	if (!RUNS(p)) { p->left = 0; p->spare = cycles; return; }
	p->left += cycles;
	if (p->left <= 0) return;
	for (int n = 0; n < 8 && p->left > 0 && RUNS(p); n++) { risc_interpret(p); if (p->left < -0x80000) p->left += 0x100000; }          /* see risc_reg_write */
	if (p->left > 0) { p->spare = p->left; p->left = 0; }
}
#endif
