/* The sound chip YM2610: four voices with four sine waves each, three square waves, six and one voices with samples.
 * It gives 55555 samples a second, always several at once; what cannot be heard is not worked out.
 * The numbers behind it are those of the chip as ymfm (Aaron Giles) describes it, tests/ymtest.cpp compares with that.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <math.h>
#include "neo.h"
enum { ATTACK, DECAY, SUSTAIN, RELEASE };
enum { BLOCK = 64 };
typedef struct {
	u32 phase, step; s32 env; u16 vol;             /* vol: env and level together, 0x3FF is silent */
	u16 mask;                                      /* of the counter: when the envelope moves */
	u8 state, key, ssg, turned, am; u16 level, sustain; u8 rate[4]; s16 detune; u8 multiple;
} Wave;
typedef struct { Wave w[4]; s32 back[2]; u16 mask; u8 alg, fb, left, right, ams, pms, on; } Voice;
static Voice voice[4]; static u8 reg[2][256]; static int address; static u16 freq[4], freq3[3]; static u8 latch, latch3;
static u32 eg_count; static int eg_sub, lfo_count, lfo_sub, lfo_am, lfo_pm, lfo_on;
static struct { u32 at, end; s32 sum, step, out_l, out_r; u8 on, low, left, right, level, byte; const u8 *part; } pcma[6]; static u8 total_a;
static struct { u32 at; s32 sum, step, out, before; u32 pos; u16 delta; s8 nibbles; u8 on, latched, level, left, right; u32 buffer; } pcmb;
static u8 eos, eos_mask;
static struct { u16 period[3], env_period; u8 noise, mixer, vol[3], shape; int count[3], state[3], noise_count, env_count, env; u32 lfsr; } ssg;
static struct { int a, b, a_left, b_left; } timer; static u8 status, control; int ym_irq;
static u16 sine[512], power[256];

/* ---- tables */
static const u8 inc_of[64][8] = {
#define I(a,b,c,d,e,f,g,h) { a,b,c,d,e,f,g,h }
#define FOUR I(0,1,0,1,0,1,0,1), I(0,1,0,1,1,1,0,1), I(0,1,1,1,0,1,1,1), I(0,1,1,1,1,1,1,1)
I(0,0,0,0,0,0,0,0), I(0,0,0,0,0,0,0,0), I(0,1,0,1,0,1,0,1), I(0,1,0,1,0,1,0,1), I(0,1,0,1,0,1,0,1), I(0,1,0,1,0,1,0,1), I(0,1,1,1,0,1,1,1), I(0,1,1,1,0,1,1,1),
FOUR, FOUR, FOUR, FOUR, FOUR, FOUR, FOUR, FOUR, FOUR, FOUR,
I(1,1,1,1,1,1,1,1), I(1,1,1,2,1,1,1,2), I(1,2,1,2,1,2,1,2), I(1,2,2,2,1,2,2,2), I(2,2,2,2,2,2,2,2), I(2,2,2,4,2,2,2,4), I(2,4,2,4,2,4,2,4), I(2,4,4,4,2,4,4,4),
I(4,4,4,4,4,4,4,4), I(4,4,4,8,4,4,4,8), I(4,8,4,8,4,8,4,8), I(4,8,8,8,4,8,8,8), I(8,8,8,8,8,8,8,8), I(8,8,8,8,8,8,8,8), I(8,8,8,8,8,8,8,8), I(8,8,8,8,8,8,8,8) };
static const u8 detunes[32][4] = { {0,0,1,2},{0,0,1,2},{0,0,1,2},{0,0,1,2},{0,1,2,2},{0,1,2,3},{0,1,2,3},{0,1,2,3},{0,1,2,4},{0,1,3,4},{0,1,3,4},{0,1,3,5},{0,2,4,5},{0,2,4,6},{0,2,4,6},{0,2,5,7},
	{0,2,5,8},{0,3,6,8},{0,3,6,9},{0,3,7,10},{0,4,8,11},{0,4,8,12},{0,4,9,13},{0,5,10,14},{0,5,11,16},{0,6,12,17},{0,6,13,19},{0,7,14,20},{0,8,16,22},{0,8,16,22},{0,8,16,22},{0,8,16,22} };
static const u8 pm_shift[8][8] = { {0x77,0x77,0x77,0x77,0x77,0x77,0x77,0x77},{0x77,0x77,0x77,0x77,0x72,0x72,0x72,0x72},{0x77,0x77,0x77,0x72,0x72,0x72,0x17,0x17},{0x77,0x77,0x72,0x72,0x17,0x17,0x12,0x12},
	{0x77,0x77,0x72,0x17,0x17,0x17,0x12,0x07},{0x77,0x77,0x17,0x12,0x07,0x07,0x02,0x01},{0x77,0x77,0x17,0x12,0x07,0x07,0x02,0x01},{0x77,0x77,0x17,0x12,0x07,0x07,0x02,0x01} };
static const s16 amplitude[32] = { 0,32,78,141,178,222,262,306,369,441,509,585,701,836,965,1112,1334,1595,1853,2146,2576,3081,3576,4135,5000,6006,7023,8155,9963,11976,14132,16382 };
static const u16 steps_a[49] = { 16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552 };
static s16 delta_a[49][16]; static u8 next_a[49][16];

/* ---- the sine waves */
static void volume(Wave *w, int am) {
	int v = w->env;
	if (w->ssg & 8 && w->key && (w->turned ^ (w->ssg >> 2 & 1))) v = (0x200 - v) & 0x3FF;
	v += w->level + (w->am ? am : 0); w->vol = v > 0x3FF ? 0x3FF : v;
}
static int am_of(const Voice *v) { return lfo_am * 2 >> ((1 << (v->ams ^ 3)) - 1); }
static void settle(Wave *w) {                      /* what the envelope does next */
	if (w->state == ATTACK && w->env == 0) w->state = DECAY;
	if (w->state == DECAY && w->env >= w->sustain) w->state = SUSTAIN;
	int s = w->rate[w->state] >> 2; w->mask = s < 11 ? (1 << (11 - s)) - 1 : 0;
	if (!w->rate[w->state] || (w->env >= 0x3FF && w->state != ATTACK && !(w->ssg & 8))) w->mask = 0xFFFF;
}
static void masks(Voice *v) {
	u16 m = 0xFFFF; int am = am_of(v), hear = 0; static const u8 out[8] = { 8, 8, 8, 8, 10, 14, 14, 15 };
	for (int i = 0; i < 4; i++) { m &= v->w[i].mask; volume(v->w + i, am); if (out[v->alg] >> i & 1 && (v->w[i].env < 0x3FF || v->w[i].state == ATTACK || v->w[i].ssg & 8)) hear = 1; }
	v->mask = m; v->on = hear;
}
static void envelope(Voice *v, u32 count) {
	for (int i = 0; i < 4; i++) {
		Wave *w = v->w + i;
		if (w->mask == 0xFFFF || count & w->mask) continue;
		int r = w->rate[w->state], s = r >> 2, add = inc_of[r][(s < 11 ? count >> (11 - s) : count) & 7];
		if (!add) continue;
		if (w->state == ATTACK) { if (r < 62) w->env += (~w->env * add) >> 4; }
		else {
			if (!(w->ssg & 8)) w->env += add; else if (w->env < 0x200) w->env += 4 * add;
			if (w->env > 0x3FF) w->env = 0x3FF;
		}
		settle(w);
	}
	masks(v);
}
static void ssg_turn(Voice *v, Wave *w) {          /* the shapes with repetition, rare */
	if (!(w->env & 0x200)) return;
	int m = w->ssg & 7;
	if (m & 2) w->turned = m & 1 ? 1 : w->turned ^ 1;
	if (m & 1) { if (w->state != ATTACK && (m >> 1 & 1) == (m >> 2 & 1)) w->env = 0x3FF; }
	else {
		if (w->state == DECAY || w->state == SUSTAIN) { w->state = ATTACK; if (w->rate[ATTACK] >= 62) w->env = 0; }
		if (!(m & 2)) w->phase = 0;
	}
	if (w->state == RELEASE) w->env = 0x3FF;
	settle(w); masks(v);
}
static void pitch_wave(Voice *v, Wave *w, int bf) {
	int fnum = (bf & 0x7FF) << 1;
	if (lfo_on && v->pms && lfo_pm) {
		int pm = lfo_pm < 0 ? -lfo_pm : lfo_pm, s = pm_shift[v->pms][pm & 7], f = bf >> 4 & 127, a = (f >> (s & 15)) + (f >> (s >> 4));
		if (v->pms > 5) a <<= v->pms - 5;
		a >>= 2; fnum = (fnum + (lfo_pm < 0 ? -a : a)) & 0xFFF;
	}
	w->step = ((((fnum << (bf >> 11 & 7)) >> 2) + w->detune) & 0x1FFFF) * w->multiple >> 1;
}
static const u8 freq_of_wave[4] = { 1, 2, 0, 3 };     /* in the special mode of the second voice: register A9, AA, A8, the usual one */
static int freq_for(int c, int i) { return c == 1 && control & 0xC0 && i < 3 ? freq3[freq_of_wave[i]] : freq[c]; }
static void pitch(int c) { for (int i = 0; i < 4; i++) pitch_wave(voice + c, voice[c].w + i, freq_for(c, i)); }
static const u8 at_reg[4] = { 0, 8, 4, 12 };         /* the waves in their order */
static void update_voice(int c) {                  /* everything new from the registers */
	Voice *v = voice + c; const u8 *r = reg[c >> 1] + 1 + (c & 1);
	v->alg = r[0xB0] & 7; v->fb = r[0xB0] >> 3 & 7; v->left = r[0xB4] >> 7; v->right = r[0xB4] >> 6 & 1; v->ams = r[0xB4] >> 4 & 3; v->pms = r[0xB4] & 7;
	for (int i = 0; i < 4; i++) {
		Wave *w = v->w + i; const u8 *q = r + at_reg[i]; int bf = freq_for(c, i), code = (bf >> 10 & 15) << 1 | (0xFE80 >> (bf >> 7 & 15) & 1), d = detunes[code][q[0x30] >> 4 & 3];
		w->detune = q[0x30] & 0x40 ? -d : d; w->multiple = (q[0x30] & 15) * 2; if (!w->multiple) w->multiple = 1;
		w->level = (q[0x40] & 127) << 3; w->am = q[0x60] >> 7; w->ssg = q[0x90] & 15; if (!(w->ssg & 8)) w->turned = 0;
		int s = q[0x80] >> 4; s |= (s + 1) & 16; w->sustain = s << 5;
		int k = code >> ((q[0x50] >> 6) ^ 3); int raw[4] = { (q[0x50] & 31) * 2, (q[0x60] & 31) * 2, (q[0x70] & 31) * 2, (q[0x80] & 15) * 4 + 2 };
		for (int e = 0; e < 4; e++) { int x = raw[e] ? raw[e] + k : 0; w->rate[e] = x > 63 ? 63 : x; }
		settle(w);
	}
	pitch(c); masks(v);
}
static void key(int c, int on) {
	Voice *v = voice + c;
	for (int i = 0; i < 4; i++) {
		Wave *w = v->w + i; int k = on >> i & 1; if (k == w->key) continue;
		w->key = k;
		if (k) { w->turned = 0; w->phase = 0; if (w->state != ATTACK) { w->state = ATTACK; if (w->rate[ATTACK] >= 62) w->env = 0; } }
		else if (w->state != RELEASE) {
			if (w->ssg & 8 && w->turned ^ (w->ssg >> 2 & 1)) w->env = (0x200 - w->env) & 0x3FF;
			w->state = RELEASE; w->turned = 0;
		}
		settle(w);
	}
	masks(v);
}
#define WAVE(p, vol) ({ u32 p_ = (p); u32 a_ = sine[p_ & 511] + ((vol) << 2); s32 o_ = power[a_ & 255] >> (a_ >> 8); p_ & 512 ? -o_ : o_; })
/* n samples of a voice while its volumes stay the same */
static inline __attribute__((always_inline)) void waves(Voice *v, s32 *restrict to, int n, const int alg) {
	u32 p0 = v->w[0].phase, p1 = v->w[1].phase, p2 = v->w[2].phase, p3 = v->w[3].phase;
	const u32 s0 = v->w[0].step, s1 = v->w[1].step, s2 = v->w[2].step, s3 = v->w[3].step;
	const u32 v0 = v->w[0].vol, v1 = v->w[1].vol, v2 = v->w[2].vol, v3 = v->w[3].vol; s32 b0 = v->back[0], b1 = v->back[1]; const int fb = 10 - v->fb, use = v->fb ? -1 : 0;
	do {
		p0 += s0; p1 += s1; p2 += s2; p3 += s3;
		s32 o1 = WAVE((p0 >> 10) + ((b0 + b1) >> fb & use), v0), o2, o3, o;
		b0 = b1; b1 = o1;
		o2 = WAVE((p1 >> 10) + (alg == 0 || (alg >= 3 && alg <= 6) ? o1 >> 1 : 0), v1);
		o3 = WAVE((p2 >> 10) + (alg == 0 || alg == 2 ? o2 >> 1 : alg == 1 ? (o1 + o2) >> 1 : alg == 5 ? o1 >> 1 : 0), v2);
		o = WAVE((p3 >> 10) + (alg == 0 || alg == 1 || alg == 4 ? o3 >> 1 : alg == 2 ? (o1 + o3) >> 1 : alg == 3 ? (o2 + o3) >> 1 : alg == 5 ? o1 >> 1 : 0), v3) >> 1;
		if (alg >= 4) o += o2 >> 1;
		if (alg >= 5) o += o3 >> 1;
		if (alg == 7) o += o1 >> 1;
		*to++ = o;
	} while (--n);
	v->w[0].phase = p0; v->w[1].phase = p1; v->w[2].phase = p2; v->w[3].phase = p3; v->back[0] = b0; v->back[1] = b1;
}
static void voice_run(Voice *v, s32 *to, int n) {
	switch (v->alg) {
	case 0: waves(v, to, n, 0); break;
	case 1: waves(v, to, n, 1); break;
	case 2: waves(v, to, n, 2); break;
	case 3: waves(v, to, n, 3); break;
	case 4: waves(v, to, n, 4); break;
	case 5: waves(v, to, n, 5); break;
	case 6: waves(v, to, n, 6); break;
	case 7: waves(v, to, n, 7); break;
	}
}
static void lfo_step(void) {                       /* one step of the slow wave for all voices */
	lfo_count = (lfo_count + 1) & 127;
	lfo_am = lfo_count & 63; if (!(lfo_count & 64)) lfo_am ^= 63;
	int pm = lfo_count >> 2 & 7; if (lfo_count & 32) pm ^= 7; pm = lfo_count & 64 ? -pm : pm;
	int moved = pm != lfo_pm; lfo_pm = pm;
	for (int c = 0; c < 4; c++) if (voice[c].on) { if (moved && voice[c].pms) pitch(c); if (voice[c].ams) masks(voice + c); }
}
static void fm(s32 *restrict l, s32 *restrict r, int n) {
	static const u8 most[8] = { 109, 78, 72, 68, 63, 45, 9, 6 };
	int done = 0;
	while (done < n) {                             /* parts in which the slow wave does not move */
		int k = n - done;
		if (lfo_on) { int until = most[reg[0][0x22] & 7] - lfo_sub; if (until <= 0) { lfo_sub = 1; lfo_step(); continue; } if (k > until) k = until; lfo_sub += k; }
		for (int c = 0; c < 4; c++) {
			Voice *v = voice + c; s32 buf[BLOCK]; int i = 0, sub = eg_sub; u32 count = eg_count;
			int special = 0; for (int q = 0; q < 4; q++) special |= v->w[q].ssg & 8;
			int hear = 0;
			while (i < k) {
				/* run to the next move of an envelope; the counter goes on every third sample */
				int m;
				if (special) { m = 1; for (int q = 0; q < 4; q++) if (v->w[q].ssg & 8) ssg_turn(v, v->w + q); if (sub == 2) envelope(v, count + 1); }
				else {
					if (!v->on && v->mask == 0xFFFF) { for (int q = 0; q < 4; q++) v->w[q].phase += v->w[q].step * (k - i); break; }     /* nothing to hear and nothing changes */
					u32 togo = v->mask == 0xFFFF ? 100 : v->mask + 1 - (count & v->mask);     /* moves of the counter until then */
					m = 3 * togo - 1 - sub;       /* samples before the one with the move */
					if (!m) { envelope(v, count + 1); m = 1; }
					else if (m > k - i) m = k - i;
				}
				if (v->on) { if (!hear) { memset(buf, 0, i * 4); hear = 1; } voice_run(v, buf + i, m); }
				else { for (int q = 0; q < 4; q++) v->w[q].phase += v->w[q].step * m; if (hear) memset(buf + i, 0, m * 4); }
				i += m; sub += m; count += sub / 3; sub %= 3;
			}
			if (hear) {
				if (v->left) for (int q = 0; q < i; q++) l[done + q] += buf[q];
				if (v->right) for (int q = 0; q < i; q++) r[done + q] += buf[q];
			}
		}
		eg_sub += k; eg_count += eg_sub / 3; eg_sub %= 3;
		done += k;
	}
}

/* ---- samples */
static void level_a(int c) {
	int vol = (pcma[c].level ^ 31) + (total_a ^ 63), v = 0;
	if (vol < 63) v = (((s16)(pcma[c].sum << 4) * (15 - (vol & 7))) >> (5 + (vol >> 3))) & ~3;
	pcma[c].out_l = pcma[c].left ? v : 0; pcma[c].out_r = pcma[c].right ? v : 0;
}
/* The samples of a cartridge come from the disc in parts of 32 KB. While one is missing the voice waits for it */
#define PART_OF(which, at, part) (((part) && (at) & 0x7FFF) || ((part) = pcm_part(which, (at) & ~0x7FFF)))
static void adpcm_a(s32 *l, s32 *r, int n, int sub) {
	for (int c = 0; c < 6; c++) {
		if (!pcma[c].on) continue;
		int vol = (pcma[c].level ^ 31) + (total_a ^ 63), mul = vol < 63 ? 15 - (vol & 7) : 0, shift = 5 + (vol >> 3), i = 0, togo = 2 - sub;
		s32 sum = pcma[c].sum, step = pcma[c].step, out = vol < 63 ? (((s16)(sum << 4) * mul) >> shift) & ~3 : 0; u32 at = pcma[c].at;
		while (i < n) {
			int k = togo < n - i ? togo : n - i;
			if (out) { if (pcma[c].left) for (int q = 0; q < k; q++) l[i + q] += out; if (pcma[c].right) for (int q = 0; q < k; q++) r[i + q] += out; }
			i += k; togo -= k; if (togo || i >= n) { if (togo) break; if (i >= n) break; }
			int d;
			if (!pcma[c].low) {
				if (!((at ^ pcma[c].end) & 0xFFFFF)) { pcma[c].on = 0; sum = 0; eos |= 1 << c; break; }
				if (!PART_OF(0, at, pcma[c].part)) { togo = 3; out = 0; continue; }
				pcma[c].byte = pcma[c].part[at++ & 0x7FFF]; d = pcma[c].byte >> 4; pcma[c].low = 1;
			} else { d = pcma[c].byte & 15; pcma[c].low = 0; }
			sum = (sum + delta_a[step][d]) & 0xFFF; step = next_a[step][d];
			out = (((s16)(sum << 4) * mul) >> shift) & ~3; togo = 3;
		}
		pcma[c].sum = sum; pcma[c].step = step; pcma[c].at = at;
	}
}
static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static void adpcm_b(s32 *l, s32 *r, int n) {
	if (!pcmb.on && !pcmb.out) return;
	const u8 *q = reg[0]; u32 end = q[0x14] | q[0x15] << 8;
	for (int i = 0; i < n; i++) {
		if (!pcmb.on) pcmb.pos = 0, pcmb.before = pcmb.out;
		else {
			pcmb.pos += pcmb.delta;
			if (pcmb.pos >= 0x10000) {
				pcmb.pos &= 0xFFFF;
				if (pcmb.nibbles > 0) {
					int d = pcmb.buffer >> 28; pcmb.buffer <<= 4; pcmb.nibbles--;
					static const u8 scale[8] = { 57, 57, 57, 57, 77, 102, 128, 153 };
					int x = (2 * (d & 7) + 1) * pcmb.step / 8; pcmb.sum = clampi(pcmb.sum + (d & 8 ? -x : x), -32768, 32767);
					pcmb.step = clampi(pcmb.step * scale[d & 7] / 64, 127, 24576);
					pcmb.before = pcmb.out; pcmb.out = pcmb.sum;
					if (!pcmb.nibbles) { pcmb.sum = 0; pcmb.step = 127; eos |= 0x80; if (!(q[0x10] & 0x10)) pcmb.on = 0; }
				}
				if (pcmb.on && pcmb.nibbles < 3) {
					if (!pcmb.latched) { pcmb.at = (q[0x12] | q[0x13] << 8) << 8; pcmb.latched = 1; }
					static const u8 *part; static u32 part_at = 1; if (part_at != pcmb.at >> 15 || !part) { part = pcm_part(1, pcmb.at & ~0x7FFF); part_at = pcmb.at >> 15; }
					pcmb.buffer |= (u32)(part ? part[pcmb.at & 0x7FFF] : 0x80) << (24 - 4 * pcmb.nibbles); pcmb.nibbles += 2;
					if ((pcmb.at & 255) == 255 && pcmb.at >> 8 == end) { pcmb.buffer <<= 12; pcmb.nibbles -= 3; if (pcmb.nibbles < 1) pcmb.nibbles = 1; if (q[0x10] & 0x10) pcmb.latched = 0; }
					else pcmb.at = (pcmb.at + 1) & 0xFFFFFF;
				}
			}
		}
		s32 v = pcmb.before + ((pcmb.out - pcmb.before) * (s32)(pcmb.pos >> 1) >> 15);
		v = v * pcmb.level >> 9;
		if (pcmb.left) l[i] += v; if (pcmb.right) r[i] += v;
	}
}

/* ---- square waves; the time goes in half steps, nine for a sample */
static int env_volume(void) {
	int s = ssg.shape, attack = s >> 2 & 1;
	if ((s & 1 || !(s & 8)) && ssg.env >= 32) { ssg.env = 32; return (attack ^ (s >> 1 & 1)) & (s >> 3) ? 31 : 0; }
	if (s & 2) attack ^= ssg.env >> 5 & 1;
	return (ssg.env & 31) ^ (attack ? 0 : 31);
}
static void squares(s32 *restrict l, s32 *restrict r, int n) {
	int noise = 0, env = 0, any = 0;
	for (int c = 0; c < 3; c++) { int v = ssg.vol[c]; if (!(v & 31)) continue; any = 1; if (v & 16) env = 1; if (!(ssg.mixer >> (c + 3) & 1)) noise = 1; }
	s8 noises[BLOCK]; u8 envs[BLOCK];
	if (env) {
		int p = ssg.env_period ? ssg.env_period * 2 : 2;
		if (ssg.env_count >= p) { ssg.env_count = 0; ssg.env++; }
		for (int i = 0; i < n; i++) { ssg.env_count += 9; while (ssg.env_count >= p) { ssg.env_count -= p; ssg.env++; } envs[i] = env_volume(); if (ssg.env >= 128) ssg.env -= 64; }
	} else { int p = ssg.env_period ? ssg.env_period * 2 : 2; if (ssg.env_count >= p) { ssg.env_count = 0; ssg.env++; } ssg.env_count += 9 * n; ssg.env += ssg.env_count / p; ssg.env_count %= p; env_volume(); if (ssg.env >= 128) ssg.env = 64 + (ssg.env & 63); }
	if (!any) return;
	if (noise) {
		int p = ssg.noise ? ssg.noise * 4 : 4;
		if (ssg.noise_count >= p) ssg.noise_count = 0;
		for (int i = 0; i < n; i++) { ssg.noise_count += 9; while (ssg.noise_count >= p) { ssg.noise_count -= p; ssg.lfsr = (ssg.lfsr ^ ((ssg.lfsr ^ ssg.lfsr >> 3) & 1) << 17) >> 1; } noises[i] = ssg.lfsr & 1; }
	}
	for (int c = 0; c < 3; c++) {
		int v = ssg.vol[c], amp = amplitude[v & 15 ? (v & 15) * 2 + 1 : 0], tone = !(ssg.mixer >> c & 1), nz = !(ssg.mixer >> (c + 3) & 1), p = ssg.period[c] * 2;
		if (!(v & 31)) continue;
		int count = ssg.count[c], state = ssg.state[c]; if (tone && count >= p) { count = 0; state ^= 1; }
		for (int i = 0; i < n; i++) {
			int on = 9;                            /* so much of this sample is high */
			if (tone) {
				if (p < 9) on = p ? 5 : 5;
				else { count += 9; if (count >= p) { count -= p; if (count >= p) count %= p; on = state ? 9 - (count > 9 ? 9 : count) : (count > 9 ? 9 : count); state ^= 1; } else on = state ? 9 : 0; }
			}
			if (nz && !noises[i]) on = 0;
			if (!on) continue;
			int a = v & 16 ? amplitude[envs[i]] : amp;
			if (on != 9) a = a * on * 57 >> 9;
			a >>= 2;
			l[i] += a; r[i] += a;
		}
		ssg.count[c] = count; ssg.state[c] = state;
	}
}

int ym_samples(s16 *left, s16 *right, int n) {
	s32 l[BLOCK], r[BLOCK];
	for (int left_n = n; left_n > 0; ) {
		int k = left_n > BLOCK ? BLOCK : left_n;
		memset(l, 0, k * 4); memset(r, 0, k * 4);
		int sub = eg_sub; fm(l, r, k); adpcm_a(l, r, k, sub); adpcm_b(l, r, k); squares(l, r, k);
		for (int i = 0; i < k; i++) {
			s32 a = l[i], b = r[i];
			if (a != (s16)a) a = a < 0 ? -32768 : 32767; if (b != (s16)b) b = b < 0 ? -32768 : 32767;
			*left++ = a; *right++ = b;
		}
		left_n -= k;
	}
	return n;
}

/* ---- registers */
static void write_reg(int port, int a, int v) {
	int same = reg[port][a] == v; reg[port][a] = v;
	if (!port && a < 0x10) {
		switch (a) {
		case 0: case 1: case 2: case 3: case 4: case 5: { int c = a >> 1; ssg.period[c] = reg[0][2 * c] | (reg[0][2 * c + 1] & 15) << 8; break; }
		case 6: ssg.noise = v & 31; break;
		case 7: ssg.mixer = v; break;
		case 8: case 9: case 10: ssg.vol[a - 8] = v & 31; break;
		case 11: case 12: ssg.env_period = reg[0][11] | reg[0][12] << 8; break;
		case 13: ssg.shape = v & 15; ssg.env = 0; ssg.env_count = 0; break;
		}
		return;
	}
	if (!port && a < 0x1C) {
		switch (a) {
		case 0x10:
			if (v & 1) { if (pcmb.on) eos |= 0x80; pcmb.on = 0; }
			else { pcmb.on = 0; pcmb.latched = 0; if (v & 0x80) { pcmb.on = 1; pcmb.buffer = pcmb.nibbles = pcmb.pos = pcmb.sum = pcmb.out = pcmb.before = 0; pcmb.step = 127; eos &= ~0x80; } }
			break;
		case 0x11: pcmb.left = v >> 7; pcmb.right = v >> 6 & 1; break;
		case 0x19: case 0x1A: pcmb.delta = reg[0][0x19] | reg[0][0x1A] << 8; break;
		case 0x1B: pcmb.level = v; break;
		}
		return;
	}
	if (!port && a == 0x1C) { eos_mask = ~v & 0xBF; eos &= ~v; return; }
	if (port && a < 0x30) {
		int c = a & 7;
		if (a == 0) { for (c = 0; c < 6; c++) if (v >> c & 1) {
			if (v & 0x80) { pcma[c].on = 0; continue; }
			const u8 *q = reg[1] + c; pcma[c].at = (q[0x10] | q[0x18] << 8) << 8; pcma[c].end = ((q[0x20] | q[0x28] << 8) + 1) << 8;
			pcma[c].on = 1; pcma[c].low = 0; pcma[c].part = NULL; pcma[c].sum = pcma[c].step = 0; } }
		else if (a == 1) total_a = v & 63;
		else if (a >= 8 && a < 14) { pcma[c].left = v >> 7; pcma[c].right = v >> 6 & 1; pcma[c].level = v & 31; }
		else if (a >= 0x20 && c < 6) pcma[c].end = ((reg[1][0x20 + c] | reg[1][0x28 + c] << 8) + 1) << 8;
		return;
	}
	if (a < 0x30) {
		if (port) return;
		switch (a) {
		case 0x22: lfo_on = v >> 3 & 1; if (!lfo_on) { int moved = lfo_pm; lfo_count = lfo_sub = lfo_pm = 0; lfo_am = 63; for (int c = 0; c < 4; c++) { if (moved) pitch(c); masks(voice + c); } } break;
		case 0x24: case 0x25: timer.a = (1024 - (reg[0][0x24] << 2 | (reg[0][0x25] & 3))) * 72; break;   /* in cycles of the Z80 */
		case 0x26: timer.b = (256 - v) * 16 * 72; break;
		case 0x27:
			if (v & 1 && !(control & 1)) timer.a_left = timer.a; if (v & 2 && !(control & 2)) timer.b_left = timer.b;
			if (v & 16) status &= ~1; if (v & 32) status &= ~2;
			{ int was = control; control = v; if ((was ^ v) & 0xC0) update_voice(1); }
			ym_irq = (status & (control >> 2) & 3) != 0; break;
		case 0x28: if (v & 3 && (v & 3) != 3) key((v & 3) - 1 + (v & 4 ? 2 : 0), (v >> 4 & 1) | (v >> 5 & 1) << 1 | (v >> 6 & 1) << 2 | (v >> 7) << 3); break;
		}
		return;
	}
	int c = (a & 3) - 1;
	if (a >= 0xA0 && a < 0xB0) {                   /* the high part waits for the low one */
		if ((a & 3) == 3) return;
		switch (a & 0xFC) {
		case 0xA4: latch = v & 63; return;
		case 0xAC: latch3 = v & 63; return;
		case 0xA0: if (c < 0) return; c += 2 * port; v |= latch << 8; if (freq[c] == v) return; freq[c] = v; update_voice(c); return;
		case 0xA8: if (port) return; freq3[a & 3] = v | latch3 << 8; if (control & 0xC0) update_voice(1); return;
		}
	}
	if (c < 0 || c > 1 || same) return;
	update_voice(c + 2 * port);
}
void ym_write(int p, int v) {
	if (!(p & 1)) { address = v | (p & 2) << 7; return; }
	if (address >> 8 != p >> 1) return;
	int a = address & 255;
	if (address < 0x100 && (a >= 0x24 && a <= 0x27)) ; else sound_catch_up();
	write_reg(address >> 8, a, v);
}
int ym_read(int p) {
	switch (p & 3) {
	case 0: return status & 3;                     /* never busy */
	case 1: return address < 14 ? reg[0][address] : address == 255 ? 1 : 0;
	case 2: sound_catch_up(); return eos & eos_mask;
	}
	return 0;
}
void ym_line(int cycles) {
	if (control & 1 && timer.a > 0) { timer.a_left -= cycles; while (timer.a_left <= 0) { timer.a_left += timer.a; if (control & 4) status |= 1; if ((control & 0xC0) == 0x80) { sound_catch_up(); key(1, 0); key(1, 15); } } }
	if (control & 2 && timer.b > 0) { timer.b_left -= cycles; while (timer.b_left <= 0) { timer.b_left += timer.b; if (control & 8) status |= 2; } }
	ym_irq = (status & (control >> 2) & 3) != 0;
}
void ym_reset(void) {
	if (!sine[0]) {
		for (int i = 0; i < 256; i++) { int s = (int)floor(-log(sin((i * 2 + 1) * M_PI / 1024)) / log(2.0) * 256 + 0.5); sine[i] = s; sine[511 - i] = s; }
		for (int i = 0; i < 256; i++) power[i] = (int)floor(pow(2.0, 1 - (i + 1) / 256.0) * 1024 + 0.5) << 2;
		static const s8 next[8] = { -1, -1, -1, -1, 2, 5, 7, 9 };
		for (int s = 0; s < 49; s++) for (int d = 0; d < 16; d++) { int x = (2 * (d & 7) + 1) * steps_a[s] / 8; delta_a[s][d] = d & 8 ? -x : x; next_a[s][d] = clampi(s + next[d & 7], 0, 48); }
	}
	memset(reg, 0, sizeof reg); memset(voice, 0, sizeof voice); memset(pcma, 0, sizeof pcma); memset(&pcmb, 0, sizeof pcmb); memset(&ssg, 0, sizeof ssg); memset(&timer, 0, sizeof timer);
	memset(freq, 0, sizeof freq); memset(freq3, 0, sizeof freq3); latch = latch3 = 0; pcmb.step = 127;
	eg_count = eg_sub = lfo_count = lfo_sub = lfo_pm = lfo_on = 0; lfo_am = 63; eos = 0; eos_mask = 0xBF; status = control = 0; ym_irq = 0; total_a = 0; ssg.lfsr = 1; ssg.mixer = 0;
	timer.a = 1024 * 72; timer.b = 256 * 16 * 72;
	for (int i = 0; i < 2; i++) { reg[i][0xB5] = reg[i][0xB6] = 0xC0; }
	for (int c = 0; c < 4; c++) { for (int i = 0; i < 4; i++) { voice[c].w[i].env = 0x3FF; voice[c].w[i].state = RELEASE; } update_voice(c); }
}

/* ---- in the course of a picture */
