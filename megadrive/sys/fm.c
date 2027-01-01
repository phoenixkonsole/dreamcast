/* The YM2612. Six voices of four operators, LFO, SSG-EG, the DAC. (c) 2026 Pascal Papara, GPL v2 or later
 *
 * The chip works at 53267 Hz. With sound_step 2 every other sample is made, and the envelopes keep their speed. */
#include <math.h>
#include <string.h>
#include "md.h"
#include "state.h"
int sound_step = 2;
#ifndef PART
#define PART 8
#endif
s16 sound_buf[SOUND_MOST * 2];
void psg_begin(void);

enum { ATTACK = 4, DECAY = 3, SUSTAIN = 2, RELEASE = 1, OFF = 0 };
typedef struct {
	u32 phase, inc; int vol, tl, sl, key, state, ssg, inv;
	u8 ar, dr, sr, rr, ks, mul, dt, am;
	u8 sh[5], sel[5];                       /* speed of the envelope in each state */
	u16 mask[5];
} Op;
typedef struct { Op op[4]; int fb, alg, ams, pms, fnum, block, kc, dirty; u8 left, right; s32 last[2], mem; } Voice;
static struct {
	Voice v[6]; u8 addr[2], high, high3; int ch3, fnum3[3], block3[3], kc3[3], reg27;
	int at, dac_on, dac, dac_at; int timer_a, timer_b, count_a, count_b, status; int clock_at;
	u32 eg, lfo_phase, lfo_inc; int eg_part, lfo_am, lfo_pm, lfo_on;
} f;
static s16 dac_line[SOUND_MOST];
static u16 sin_log[1024], lin[256];              /* the sign is the lowest bit; what is quieter is shifted down */
static u8 inc_table[19][8]; static u8 dt_table[4][32];
static const u8 dt_[4][32] = { { 0 },
	{ 0,0,0,0,1,1,1,1,1,1,1,1,2,2,2,2,2,3,3,3,4,4,4,5,5,6,6,7,8,8,8,8 },
	{ 1,1,1,1,2,2,2,2,2,3,3,3,4,4,4,5,5,6,6,7,8,8,9,10,11,12,13,14,16,16,16,16 },
	{ 2,2,2,2,2,3,3,3,4,4,4,5,5,6,6,7,8,8,9,10,11,12,13,14,16,17,19,20,22,22,22,22 } };
static const u8 inc_[19][8] = {
	{0,1,0,1,0,1,0,1},{0,1,0,1,1,1,0,1},{0,1,1,1,0,1,1,1},{0,1,1,1,1,1,1,1}, {1,1,1,1,1,1,1,1},{1,1,1,2,1,1,1,2},{1,2,1,2,1,2,1,2},{1,2,2,2,1,2,2,2},
	{2,2,2,2,2,2,2,2},{2,2,2,4,2,2,2,4},{2,4,2,4,2,4,2,4},{2,4,4,4,2,4,4,4}, {4,4,4,4,4,4,4,4},{4,4,4,8,4,4,4,8},{4,8,4,8,4,8,4,8},{4,8,8,8,4,8,8,8},
	{8,8,8,8,8,8,8,8},{0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0} };
static const u8 lfo_len[8] = { 108, 77, 71, 67, 62, 44, 8, 5 };
static const u8 ams_shift[4] = { 8, 3, 1, 0 };
/* how far the LFO bends the pitch: for bits 4..10 of the number, by sensitivity and step */
static const u8 pm_table[7][8][8] = {
#define Z8 {0,0,0,0,0,0,0,0}
	{ Z8,Z8,Z8,Z8, {0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0},{0,0,0,0,1,1,1,1} },
	{ Z8,Z8,Z8,Z8, {0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0},{0,0,0,0,1,1,1,1},{0,0,1,1,2,2,2,3} },
	{ Z8,Z8,Z8,Z8, {0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,1},{0,0,1,1,2,2,2,3},{0,0,2,3,4,4,5,6} },
	{ Z8,Z8,{0,0,0,0,0,0,0,0},{0,0,0,0,1,1,1,1}, {0,0,0,1,1,1,1,2},{0,0,1,1,2,2,2,3},{0,0,2,3,4,4,5,6},{0,0,4,6,8,8,10,12} },
	{ Z8,{0,0,0,0,1,1,1,1},{0,0,0,1,1,1,2,2},{0,0,1,1,2,2,3,3}, {0,0,1,2,2,2,3,4},{0,0,2,3,4,4,5,6},{0,0,4,6,8,8,10,12},{0,0,8,12,16,16,20,24} },
	{ Z8,{0,0,0,0,2,2,2,2},{0,0,0,2,2,2,4,4},{0,0,2,2,4,4,6,6}, {0,0,2,4,4,4,6,8},{0,0,4,6,8,8,10,12},{0,0,8,12,16,16,20,24},{0,0,16,24,32,32,40,48} },
	{ Z8,{0,0,0,0,4,4,4,4},{0,0,0,4,4,4,8,8},{0,0,4,4,8,8,12,12}, {0,0,4,8,8,8,12,16},{0,0,8,12,16,16,20,24},{0,0,16,24,32,32,40,48},{0,0,32,48,64,64,80,96} } };

static void rates(Op *o, int kc) {
	int k = kc >> (3 - o->ks);
	int r[5] = { 0, o->rr * 4 + 2 + k, o->sr ? o->sr * 2 + k : 0, o->dr ? o->dr * 2 + k : 0, o->ar ? o->ar * 2 + k : 0 };
	for (int i = 1; i < 5; i++) {
		int v = r[i] > 63 ? 63 : r[i]; o->sh[i] = v < 48 ? 11 - (v >> 2) : 0;
		o->sel[i] = v < 2 ? 18 : v < 48 ? v & 3 : v < 60 ? 4 + (v - 48) : 16;
		o->mask[i] = (1 << o->sh[i]) - 1;
		if (i == ATTACK && o->ar * 2 + k >= 62) o->sel[i] = 17;          /* at once, see key_on */
	}
}
static u32 increment(Op *o, int fnum, int block, int kc) {       /* fnum with one bit more: 12 bits */
	s32 d = dt_table[o->dt & 3][kc]; u32 b = (fnum << block) >> 2; b = o->dt & 4 ? b - d : b + d; b &= 0x1FFFF;
	return (o->mul ? b * o->mul : b >> 1) * sound_step;
}
static int key_code(int fnum, int block) { int n = fnum >> 7 & 15; static const u8 t[16] = { 0,0,0,0,0,0,0,1,2,3,3,3,3,3,3,3 }; return block << 2 | t[n]; }
static void update(Voice *v) {
	int three = v == f.v + 2 && f.ch3; v->dirty = 0;
	for (int i = 0; i < 4; i++) {           /* 0..3: operators 1, 3, 2, 4 of the registers are put in the right order */
		static const s8 own[4] = { 1, 2, 0, -1 };   /* registers A9, AA, A8 */
		int fn = v->fnum, bl = v->block, kc = v->kc;
		if (three && own[i] >= 0) { fn = f.fnum3[own[i]]; bl = f.block3[own[i]]; kc = f.kc3[own[i]]; }
		v->op[i].inc = increment(v->op + i, fn * 2, bl, kc); rates(v->op + i, kc);
	}
}
static void ssg_flip(Op *o) { o->inv ^= 1; }
static void key(Voice *v, int n, int on) {
	Op *o = v->op + n;
	if (on == o->key) return;
	o->key = on;
	if (on) {
		if (v->dirty) update(v);
		o->phase = 0; o->inv = o->ssg & 8 ? o->ssg >> 2 & 1 : 0;
		if (o->sel[ATTACK] == 17) { o->vol = 0; o->state = o->sl ? DECAY : SUSTAIN; } else o->state = ATTACK;
	} else if (o->state) {
		if (o->ssg & 8 && o->inv) { o->vol = (0x200 - o->vol) & 0x3FF; }
		o->inv = 0; o->state = RELEASE;
	}
}
void fm_reset(void) {
	if (!lin[0]) {
		for (int i = 0; i < 1024; i++) {
			double s = sin((i * 2 + 1) * M_PI / 1024); int n = (int)(-log2(fabs(s)) * 256 + .5);
			sin_log[i] = n * 2 + (s < 0);
		}
		for (int i = 0; i < 256; i++) lin[i] = (int)(8192 * pow(2, -(i + 1) / 256.) - .5);
		memcpy(inc_table, inc_, sizeof inc_); memcpy(dt_table, dt_, sizeof dt_);
	}
	int at = f.at; memset(&f, 0, sizeof f); f.at = f.dac_at = at;
	for (int i = 0; i < 6; i++) { f.v[i].left = f.v[i].right = f.v[i].dirty = 1; f.v[i].ams = 8; for (int k = 0; k < 4; k++) { f.v[i].op[k].vol = 0x3FF; f.v[i].op[k].mul = 1; } }
	f.lfo_am = 0; memset(dac_line, 0, sizeof dac_line);
}
/* timers count in the clock of the chip: 144 clocks of the 68000 for one of A */
static void timers(void) {
	int now = md_now(), n = (now - f.clock_at) / 144; if (n <= 0) return;
	f.clock_at += n * 144;
	if (f.reg27 & 1) { f.count_a -= n; if (f.count_a <= 0) { int p = 1024 - f.timer_a; if (f.reg27 & 4) f.status |= 1; f.count_a = p - (-f.count_a % p); } }
	if (f.reg27 & 2) { f.count_b -= n; if (f.count_b <= 0) { int p = (256 - f.timer_b) * 16; if (f.reg27 & 8) f.status |= 2; f.count_b = p - (-f.count_b % p); } }
}
u32 fm_read(void) { timers(); return f.status; }
int fm_quiet(void) {                             /* cycles of the Z80 until one of the timers is up */
	int n = 1 << 20; if (f.reg27 & 1 && f.count_a < n) n = f.count_a; if (f.reg27 & 2 && f.count_b < n) n = f.count_b; n = n * 144 - (md_now() - f.clock_at); return n > 0 ? n * 7 / 15 : 0;
}
static void dac_fill(int upto) { int v = f.dac_on ? f.dac : 0; for (; f.dac_at < upto; f.dac_at++) dac_line[f.dac_at] = v; }
void fm_write(int port, u32 v) {
	port &= 3;
	if (!(port & 1)) { f.addr[0] = v; f.high3 = port >> 1; return; }
	int part = f.high3, r = f.addr[0]; v &= 255;
	if (!part && r == 0x2A) { int now = sound_now(); dac_fill(now); f.dac = ((int)v - 128) << 6; return; }
	if (!part && r >= 0x24 && r < 0x28) {
		timers();
		if (r == 0x24) f.timer_a = (f.timer_a & 3) | v << 2; else if (r == 0x25) f.timer_a = (f.timer_a & 0x3FC) | (v & 3); else if (r == 0x26) f.timer_b = v;
		else {
			if (v & 1 && !(f.reg27 & 1)) f.count_a = 1024 - f.timer_a;
			if (v & 2 && !(f.reg27 & 2)) f.count_b = (256 - f.timer_b) * 16;
			if (v & 16) f.status &= ~1; if (v & 32) f.status &= ~2;
			if ((v ^ f.reg27) & 0xC0) { fm_run(sound_now()); f.ch3 = v & 0xC0; f.v[2].dirty = 1; }
			f.reg27 = v;
		}
		return;
	}
	fm_run(sound_now() & ~7);                       /* a third of a millisecond: what is written together is heard together */
	if (r < 0x30) {
		if (part) return;
		if (r == 0x22) { f.lfo_on = v & 8; f.lfo_inc = (u32)(sound_step << 20) / (lfo_len[v & 7]); if (!f.lfo_on) { f.lfo_phase = 0; f.lfo_am = f.lfo_pm = 0; } }
		else if (r == 0x28) { int c = v & 3; if (c == 3) return; Voice *o = f.v + c + (v & 4 ? 3 : 0); key(o, 0, v >> 4 & 1); key(o, 1, v >> 5 & 1); key(o, 2, v >> 6 & 1); key(o, 3, v >> 7 & 1); }
		else if (r == 0x2B) { dac_fill(sound_now()); f.dac_on = v & 0x80; }
		return;
	}
	int c = r & 3; if (c == 3) return;
	Voice *o = f.v + c + part * 3;
	if (r < 0xA0) {
		Op *p = o->op + ((r >> 3 & 1) | (r >> 1 & 2)); o->dirty = 1;     /* 1, 3, 2, 4 -> 0, 2, 1, 3 */
		switch (r >> 4) {
		case 3: p->mul = v & 15; p->dt = v >> 4 & 7; break;
		case 4: p->tl = (v & 0x7F) << 3; break;
		case 5: p->ar = v & 31; p->ks = v >> 6; break;
		case 6: p->dr = v & 31; p->am = v >> 7; break;
		case 7: p->sr = v & 31; break;
		case 8: p->rr = v & 15; p->sl = (v >> 4) == 15 ? 0x3E0 : (v >> 4) << 5; break;
		case 9: p->ssg = v & 15; break;
		}
		return;
	}
	switch (r & 0xFC) {
	case 0xA0: o->fnum = (f.high & 7) << 8 | v; o->block = f.high >> 3 & 7; o->kc = key_code(o->fnum, o->block); o->dirty = 1; break;
	case 0xA4: f.high = v; break;
	case 0xA8: if (!part) { f.fnum3[c] = (f.high & 7) << 8 | v; f.block3[c] = f.high >> 3 & 7; f.kc3[c] = key_code(f.fnum3[c], f.block3[c]); f.v[2].dirty = 1; } break;
	case 0xAC: f.high = v; break;
	case 0xB0: o->alg = v & 7; o->fb = v >> 3 & 7; break;
	case 0xB4: o->left = v >> 7; o->right = v >> 6 & 1; o->ams = ams_shift[v >> 4 & 3]; o->pms = v & 7; break;
	}
}
static void envelope(Op *o) {                     /* one step of the envelope */
	int s = o->state; if (!s) return;
	int ssg = o->ssg & 8 && s != RELEASE;
	if (ssg && o->vol >= 0x200 && s != ATTACK) {
		if (o->ssg & 1) { if (o->ssg & 2 && !(o->inv ^ (o->ssg >> 2 & 1))) ssg_flip(o); o->state = SUSTAIN; o->vol = 0x3FF; if ((o->ssg ^ o->ssg >> 1) & 2) {} return; }
		if (o->ssg & 2) ssg_flip(o); else o->phase = 0;
		if (o->sel[ATTACK] == 17) { o->vol = 0; o->state = o->sl ? DECAY : SUSTAIN; } else o->state = ATTACK;
		return;
	}
	if (f.eg & o->mask[s]) return;
	int by = inc_table[o->sel[s]][f.eg >> o->sh[s] & 7]; if (!by) return;
	if (s == ATTACK) { o->vol += (~o->vol * by) >> 4; if (o->vol <= 0) { o->vol = 0; o->state = o->sl ? DECAY : SUSTAIN; } return; }
	o->vol += ssg ? by * 4 : by;
	if (s == DECAY && o->vol >= o->sl) o->state = SUSTAIN;
	if (o->vol >= 0x3FF) { o->vol = 0x3FF; if (s == RELEASE) o->state = OFF; }
}
static inline __attribute__((always_inline)) s32 op_out(u32 phase, u32 env, s32 pm) {     /* env: volume << 3 */
	u32 p = env + sin_log[((phase >> 10) + pm) & 1023]; s32 v = lin[p >> 1 & 255] >> (p >> 9), sign = -(s32)(p & 1);
	return (v ^ sign) - sign;
}
static inline u32 level_of(const Op *o, int am) {
	int v = o->vol; if (o->inv && o->ssg & 8) v = (0x200 - v) & 0x3FF;
	return v + o->tl + (o->am ? am : 0);
}
#define LINE(name, ARGS, pm, op) static void __attribute__((noinline)) name ARGS { s32 *end = to + n; do { *to op op_out(p, e, pm); to++; p += inc; } while (to != end); }
LINE(op_first, (s32 *to, u32 p, u32 inc, u32 e, int n), 0, =)
LINE(op_more, (s32 *to, u32 p, u32 inc, u32 e, int n), 0, +=)
LINE(op_set, (s32 *to, const s32 *by, u32 p, u32 inc, u32 e, int n), *by++ >> 1, =)
LINE(op_plus, (s32 *to, const s32 *by, u32 p, u32 inc, u32 e, int n), *by++ >> 1, +=)
static void voice(Voice *v, s16 *out, int n) {   /* the volumes stay the same during these samples */
	Op *a = v->op, *b = v->op + 1, *c = v->op + 2, *d = v->op + 3; int am = v->ams == 8 ? 0 : f.lfo_am >> v->ams;
	u32 ea = level_of(a, am), eb = level_of(b, am), ec = level_of(c, am), ed = level_of(d, am);
	u32 pa = a->phase, pb = b->phase, pc = c->phase, pd = d->phase, ia = a->inc, ib = b->inc, ic = c->inc, id = d->inc;
	int fb = v->fb ? 10 - v->fb : 31, L = v->left, R = v->right;
	if (v->pms && f.lfo_pm) {                    /* vibrato */
		int k = f.lfo_pm & 7, sum = 0; if (f.lfo_pm & 8) k ^= 7;
		for (int i = 0; i < 7; i++) if (v->fnum >> (4 + i) & 1) sum += pm_table[i][v->pms][k];
		if (f.lfo_pm & 16) sum = -sum;
		if (sum) { int fn = v->fnum * 2 + sum; ia = increment(a, fn, v->block, v->kc); ib = increment(b, fn, v->block, v->kc); ic = increment(c, fn, v->block, v->kc); id = increment(d, fn, v->block, v->kc); }
	}
	s32 l0 = v->last[0], l1 = v->last[1];
	static const u8 carriers[8] = { 8, 8, 8, 8, 10, 14, 14, 15 };
	int k = carriers[v->alg];
	if ((!(k & 8) || ed > 0x33F) && (!(k & 2) || eb > 0x33F) && (!(k & 4) || ec > 0x33F) && (!(k & 1) || ea > 0x33F)) {     /* silent */
		a->phase = pa + ia * n; b->phase = pb + ib * n; c->phase = pc + ic * n; d->phase = pd + id * n; v->last[0] = v->last[1] = 0; return;
	}
	/* one operator after the other, so everything it needs stays in registers. operators in the order of the chip's drawings: a 1, b 2, c 3, d 4 */
	s32 first[PART * 2 + 1], *x = first + 1, m[PART * 2], o[PART * 2]; first[0] = l1;
	if (fb == 31 || ea > 0x33F) {
		if (ea > 0x33F) memset(x, 0, n * 4); else op_first(x, pa, ia, ea << 3, n);
		v->last[0] = x[n - 2]; v->last[1] = x[n - 1];
	} else {
		u32 p = pa, e = ea << 3; s32 *q = x, *end = q + n;
		do { s32 t = op_out(p, e, (l0 + l1) >> fb); l0 = l1; l1 = t; *q++ = t; p += ia; } while (q != end);
		v->last[0] = l0; v->last[1] = l1;
	}
	int sb = eb > 0x33F, sc = ec > 0x33F, sd = ed > 0x33F; eb <<= 3; ec <<= 3; ed <<= 3;
#define SET_(to, by, E, P, I, S) do { if (S) memset(to, 0, n * 4); else op_set(to, by, P, I, E, n); } while (0)
#define SET0_(to, E, P, I, S) do { if (S) memset(to, 0, n * 4); else op_first(to, P, I, E, n); } while (0)
#define PLUS_(to, by, E, P, I, S) do { if (!(S)) op_plus(to, by, P, I, E, n); } while (0)
#define PLUS0_(to, E, P, I, S) do { if (!(S)) op_more(to, P, I, E, n); } while (0)
#define SET(...) SET_(__VA_ARGS__)
#define SET0(...) SET0_(__VA_ARGS__)
#define PLUS(...) PLUS_(__VA_ARGS__)
#define PLUS0(...) PLUS0_(__VA_ARGS__)
#define B_ eb, pb, ib, sb
#define C_ ec, pc, ic, sc
#define D_ ed, pd, id, sd
#define AND_X() for (int i = 0; i < n; i++) m[i] += x[i]
	switch (v->alg) {
	case 0: if (sc) memset(m, 0, n * 4); else { SET(m, x, B_); op_set(m, m, pc, ic, ec, n); } SET(o, m, D_); break;
	case 1: if (sc) memset(m, 0, n * 4); else { SET0(m, B_); AND_X(); op_set(m, m, pc, ic, ec, n); } SET(o, m, D_); break;
	case 2: if (sc) memset(m, 0, n * 4); else { SET0(m, B_); op_set(m, m, pc, ic, ec, n); } AND_X(); SET(o, m, D_); break;
	case 3: SET(m, x, B_); PLUS0(m, C_); SET(o, m, D_); break;
	case 4: SET(o, x, B_); if (!sd) { SET0(m, C_); op_plus(o, m, pd, id, ed, n); } break;
	case 5: SET(o, x, B_); PLUS(o, x, C_); PLUS(o, x, D_); break;
	case 6: SET(o, x, B_); PLUS0(o, C_); PLUS0(o, D_); break;
	case 7: memcpy(o, x, n * 4); PLUS0(o, B_); PLUS0(o, C_); PLUS0(o, D_); break;
	}
	a->phase = pa + ia * n; b->phase = pb + ib * n; c->phase = pc + ic * n; d->phase = pd + id * n;
	const s32 *f_ = o; s16 *t = out; int most = 8191;
	if (L && R) do { s32 k = *f_++; if (k > most) k = most; else if (k < ~most) k = ~most; k >>= 1; t[0] += k; t[1] += k; t += 2; } while (f_ != o + n);
	else if (L || R) { if (!L) t++; do { s32 k = *f_++; if (k > most) k = most; else if (k < ~most) k = ~most; *t += k >> 1; t += 2; } while (f_ != o + n); }
}
/* twice as many at once where no tone begins: the other steps of an envelope are so small that nobody hears it */
static int rising(void) { for (int c = 0; c < 6; c++) { const Op *o = f.v[c].op; if (o[0].state == ATTACK || o[1].state == ATTACK || o[2].state == ATTACK || o[3].state == ATTACK) return 1; } return 0; }
void fm_run(int upto) {
	if (upto > SOUND_MOST) upto = SOUND_MOST;
	while (f.at < upto) {
		/* The envelopes step every three samples of the chip; eg_part: what is left until then. The steps of up to PART
		 * samples are done together before these: that is a third of a millisecond */
		int n = upto - f.at; if (n > PART) n = rising() ? PART : n < PART * 2 ? n : PART * 2;
		int part = f.eg_part - n * sound_step, steps = 0; while (part <= 0) { part += 3; steps++; } f.eg_part = part;
		if (steps) {
			u32 was = f.eg;
			for (int c = 0; c < 6; c++) for (int k = 0; k < 4; k++) {
				Op *o = f.v[c].op + k; f.eg = was;
				for (int i = 0; i < steps && o->state; ) {
					if (!(o->ssg & 8)) { int m = o->mask[o->state]; if ((was & m) + steps <= m) break; }     /* nothing to do in all of them */
					f.eg = was + ++i; envelope(o);
				}
			}
			f.eg = was + steps; if (f.eg > 0xFFF) f.eg = (f.eg & 0xFFF) + 1;
			if (f.lfo_on) { f.lfo_phase += f.lfo_inc / sound_step * 3 * steps; int p = f.lfo_phase >> 20 & 127; f.lfo_am = p < 64 ? p * 2 : (127 - p) * 2; f.lfo_pm = p >> 2; }
		}
		for (int c = 0; c < 6; c++) {
			if (c == 5 && f.dac_on) continue;
			Voice *v = f.v + c; if (v->dirty) update(v);
			if (!v->op[0].state && !v->op[1].state && !v->op[2].state && !v->op[3].state) { v->last[0] = v->last[1] = 0; continue; }
			voice(v, sound_buf + f.at * 2, n);
		}
		f.at += n;
	}
}
int sound_begin(int count) { memset(sound_buf, 0, count * 4); f.at = f.dac_at = 0; f.clock_at -= md.cycles * vdp.total; psg_begin(); return count; }
static int wanted;
void sound_finish(int count) {
	fm_run(count); psg_run(count); dac_fill(count); wanted = count;
	Voice *v = f.v + 5; if (f.dac_on || f.dac) for (int i = 0; i < count; i++) { if (v->left) sound_buf[i * 2] += dac_line[i] >> 1; if (v->right) sound_buf[i * 2 + 1] += dac_line[i] >> 1; }
}
int sound_end(void) { return wanted; }
void fm_state(State *s) { STATE(s, f); }
