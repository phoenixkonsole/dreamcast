/* The SN76489 in the picture chip. (c) 2026 Pascal Papara, GPL v2 or later */
#include <string.h>
#include "md.h"
#include "state.h"
static struct { u16 period[4]; u8 vol[4], latch; s32 count[4]; u8 out[4]; u32 lfsr; int at; } p;
static const s16 level[16] = { 2047, 1626, 1292, 1026, 815, 647, 514, 408, 324, 258, 205, 163, 129, 103, 82, 0 };
void psg_reset(void) { memset(&p, 0, sizeof p); memset(p.vol, 15, 4); p.lfsr = 0x8000; }
void psg_write(u32 v) {
	psg_run(sound_now());
	int c;
	if (v & 0x80) { p.latch = v >> 4 & 7; c = p.latch >> 1; if (p.latch & 1) p.vol[c] = v & 15; else if (c == 3) { p.period[3] = v & 7; p.lfsr = 0x8000; } else p.period[c] = (p.period[c] & 0x3F0) | (v & 15); }
	else { c = p.latch >> 1; if (p.latch & 1) p.vol[c] = v & 15; else if (c == 3) { p.period[3] = v & 7; p.lfsr = 0x8000; } else p.period[c] = (p.period[c] & 15) | (v & 63) << 4; }
}
void psg_run(int upto) {
	int n = upto - p.at; if (n <= 0) return;
	s16 *o = sound_buf + p.at * 2; p.at = upto;
	/* one count is 16 clocks of 3.58 MHz, a sample 67.2 of them (times sound_step): 4.2 counts, here with 8 bits */
	const s32 step = 1075 * sound_step;
	for (int c = 0; c < 3; c++) {
		int v = level[p.vol[c]]; s32 per = (p.period[c] ? p.period[c] : 1) << 8;
		if (!v || per <= step) {
			if (v) for (int i = 0; i < n; i++) { o[i * 2] += v; o[i * 2 + 1] += v; }
			continue;
		}
		s32 k = p.count[c]; int out = p.out[c];
		for (int i = 0; i < n; i++) {
			int m = out ? v : -v; k -= step;
			if (k <= 0) { int part = -k * 2 / (step >> 7); out ^= 1; m = m + (((out ? v : -v) - m) * part >> 8); k += per; }
			o[i * 2] += m; o[i * 2 + 1] += m;
		}
		p.count[c] = k; p.out[c] = out;
	}
	int v = level[p.vol[3]]; if (!v) return;
	s32 per = ((p.period[3] & 3) == 3 ? (p.period[2] ? p.period[2] : 1) * 2 : 32 << (p.period[3] & 3)) << 8, k = p.count[3];
	for (int i = 0; i < n; i++) {
		k -= step;
		while (k <= 0) { u32 b = p.period[3] & 4 ? (p.lfsr ^ p.lfsr >> 3) & 1 : p.lfsr & 1; p.lfsr = p.lfsr >> 1 | b << 15; k += per; }
		int m = p.lfsr & 1 ? v : -v; o[i * 2] += m; o[i * 2 + 1] += m;
	}
	p.count[3] = k;
}
void psg_begin(void) { p.at = 0; }
void psg_state(State *s) { STATE(s, p); }
