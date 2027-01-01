/* The six voices of the HuC6280. They are worked out up to the moment of each write.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include "pce.h"
static struct {
	u8 sel, main, lfo_freq, lfo_ctl;
	struct { u16 freq; u8 ctl, pan, noise, at, dda, wave[32]; u32 phase, step, noise_phase, lfsr; s32 l, r; } c[6];
} psg;
s32 mix[1600][2]; static int done;            /* samples of this picture that are ready */
static u16 volume[96]; static u32 rest;       /* parts of a sample left from the last picture */
#define PER_SAMPLE (CLOCK / RATE)

static void level(int n) {
	const u8 k = psg.c[n].ctl & 31, p = psg.c[n].pan, m = psg.main;
	/* steps of 1.5 dB: 31 in the voice, 15 of 3 dB in the balance and in the master */
	int l = (31 - k) + (15 - (p >> 4)) * 2 + (15 - (m >> 4)) * 2, r = (31 - k) + (15 - (p & 15)) * 2 + (15 - (m & 15)) * 2;
	psg.c[n].l = volume[l > 91 ? 91 : l]; psg.c[n].r = volume[r > 91 ? 91 : r];
}
static void pitch(int n) {
	u32 f = psg.c[n].freq; if (!f) f = 4096;
	psg.c[n].step = (u32)(((u64)(CLOCK / 2) << 16) / RATE) / f;       /* 32 steps of the wave: 5.16 */
}
void psg_reset(void) {
	memset(&psg, 0, sizeof psg);
	double v = 1024; for (int i = 0; i < 92; i++) { volume[i] = (u16)v; v /= 1.18850222744; } volume[91] = 0;      /* 1.5 dB */
	for (int n = 0; n < 6; n++) { psg.c[n].lfsr = 1; level(n); pitch(n); }
	done = 0; rest = 0;
}
void psg_state(void) { ST(psg); ST(rest); }

int sound_position(void) { return (rest + cpu_now()) / ((float)CLOCK / RATE); }
static void voice(int n, s32 (*to)[2], int count) {
	__typeof__(psg.c[0]) *c = psg.c + n; const s32 l = c->l, r = c->r;
	if (!(c->ctl & 0x80) || !(l | r)) return;
	if (c->ctl & 0x40) { const s32 v = (s32)c->dda - 16; const s32 a = v * l >> 2, b = v * r >> 2; if (v) while (count--) { (*to)[0] += a; (*to++)[1] += b; } return; }
	if (n >= 4 && c->noise & 0x80) {
		const u32 f = (c->noise & 31) ^ 31, step = (u32)(((u64)(CLOCK / 2) << 16) / RATE) / ((f ? f : 1) * (f ? 64 : 32)); u32 at = c->noise_phase, q = c->lfsr;
		while (count--) {
			at += step; while (at >= 0x10000) { at -= 0x10000; q = q >> 1 | ((q ^ q >> 1 ^ q >> 11 ^ q >> 12 ^ q >> 17) & 1) << 17; }
			const s32 v = q & 1 ? 15 : -16; (*to)[0] += v * l >> 2; (*to++)[1] += v * r >> 2;
		}
		c->noise_phase = at; c->lfsr = q; return;
	}
	const u8 *w = c->wave; u32 at = c->phase, step = c->step;
	if (step >= 16 << 16) { c->phase = (at + step * count) & 0x1FFFFF; return; }         /* higher than can be heard */
	if (n == 0 && psg.lfo_ctl & 3 && !(psg.lfo_ctl & 0x80)) {                             /* the second voice bends the first */
		const u32 ls = psg.c[1].step / (psg.lfo_freq ? psg.lfo_freq : 256); u32 la = psg.c[1].phase; const int sh = ((psg.lfo_ctl & 3) - 1) * 2; s32 was = 99;
		while (count--) {
			la = (la + ls) & 0x1FFFFF; s32 d = (s32)psg.c[1].wave[la >> 16] - 16;
			if (d != was) { was = d; s32 f = ((c->freq ? c->freq : 4096) + (d << sh)) & 0xFFF; step = (u32)(((u64)(CLOCK / 2) << 16) / RATE) / (f ? f : 4096); }
			at = (at + step) & 0x1FFFFF; const s32 v = (s32)w[at >> 16] - 16; (*to)[0] += v * l >> 2; (*to++)[1] += v * r >> 2;
		}
		psg.c[1].phase = la; c->phase = at; return;
	}
	if (step >= 0x10000) {                      /* more than one step in a sample: the middle of two */
		const u32 half = step >> 1;
		while (count--) { const s32 v = (s32)w[at >> 16] + w[(at + half) >> 16 & 31] - 32; at = (at + step) & 0x1FFFFF; (*to)[0] += v * l >> 3; (*to++)[1] += v * r >> 3; }
	} else while (count--) { const s32 v = (s32)w[at >> 16] - 16; at = (at + step) & 0x1FFFFF; (*to)[0] += v * l >> 2; (*to++)[1] += v * r >> 2; }
	c->phase = at;
}
static void upto(int n) {
	if (n > 1600) n = 1600;
	if (n <= done) return;
	const int lfo = psg.lfo_ctl & 3 && !(psg.lfo_ctl & 0x80);
	for (int i = 0; i < 6; i++) if (!(i == 1 && lfo)) voice(i, mix + done, n - done);
	if (pce.cd) adpcm_mix(mix + done, done, n - done);
	done = n;
}
void psg_write(int a, u8 v) {
	if (a == 0) { psg.sel = v & 7; return; }
	if (psg.sel > 5 && a > 1 && a < 8) return;
	const int n = psg.sel; __typeof__(psg.c[0]) *c = psg.c + n;
	/* a wave that is loaded into a silent voice changes nothing that is heard */
	if (!(a == 6 && !(c->ctl & 0xC0))) upto(sound_position());
	switch (a) {
	case 1: psg.main = v; for (int i = 0; i < 6; i++) level(i); break;
	case 2: c->freq = (c->freq & 0xF00) | v; pitch(n); break;
	case 3: c->freq = (c->freq & 0xFF) | (v & 15) << 8; pitch(n); break;
	case 4: if (c->ctl & 0x40 && !(v & 0x40)) c->at = 0, c->phase = 0; if (v & 0x80 && !(c->ctl & 0x80)) c->phase = c->at << 16; c->ctl = v; level(n); break;
	case 5: c->pan = v; level(n); break;
	case 6: v &= 31; if (!(c->ctl & 0x40)) { if (!(c->ctl & 0x80)) { c->wave[c->at] = v; c->at = (c->at + 1) & 31; } } else c->dda = v; break;
	case 7: c->noise = v; break;
	case 8: psg.lfo_freq = v; break;
	case 9: psg.lfo_ctl = v; if (v & 0x80) psg.c[1].phase = 0; break;
	}
}
void sound_frame_start(void) { memset(mix, 0, sizeof mix[0] * (done > 800 ? done : 800)); done = 0; }
void sound_catch_up(void) { upto(sound_position()); }
int sound_frame_end(s16 *out, int max) {
	const float per = (float)CLOCK / RATE; const u32 t = rest + cpu.line_at; int n = t / per;
	upto(n); if (n > max) n = max;
	rest = t - (u32)(n * per);
	static s32 dl, dr; static int once;
	for (int i = 0; i < n; i++) {
		s32 l = mix[i][0], r = mix[i][1];         /* a slow high pass: samples stand on one side of zero */
		dl += ((l << 8) - dl) >> 10; dr += ((r << 8) - dr) >> 10; l -= dl >> 8; r -= dr >> 8;
		out[i * 2] = l > 32767 ? 32767 : l < -32768 ? -32768 : l; out[i * 2 + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
	}
	(void)once;
	return n;
}
