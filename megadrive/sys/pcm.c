/* The sound chip of the Mega CD: eight voices from 64 KB, 32552 Hz. (c) 2026 Pascal Papara, GPL v2 or later */
#include <string.h>
#include "cd.h"
#include "state.h"
s16 pcm_buf[PCM_MOST * 2]; int pcm_count;
static struct { u8 r[8][8], on, ch, bank, enable; u32 at[8]; } p;
static int pcm_at; static s8 value[256];
void pcm_reset(void) { for (int i = 0; i < 256; i++) value[i] = i & 0x80 ? i & 0x7F : -i; memset(&p, 0, sizeof p); p.on = 0; memset(cd.pcm, 0, sizeof cd.pcm); }
static int now(void) { int n = (int)((u64)(u32)md_now() * (u32)((32552ull << 32) / FM_CLOCK + 1) >> 32); return n > PCM_MOST ? PCM_MOST : n; }
void pcm_write(u32 a, u32 v) {
	if (a >= 0x1000) { cd.pcm[p.bank << 12 | (a & 0xFFF)] = v; return; }
	pcm_run(now());
	switch (a) {
	case 0 ... 6: p.r[p.ch][a] = v; if (a == 6 && !(p.on >> p.ch & 1)) p.at[p.ch] = v << 19; break;
	case 7: p.enable = v & 0x80; if (v & 0x40) p.ch = v & 7; else p.bank = v & 15; break;
	case 8: { u8 on = ~v; for (int i = 0; i < 8; i++) if (!(p.on >> i & 1)) p.at[i] = p.r[i][6] << 19; p.on = on; break; }
	}
}
u32 pcm_read(u32 a) {
	if (a >= 0x1000) return cd.pcm[p.bank << 12 | (a & 0xFFF)];
	if (a >= 0x10 && a < 0x20) { cd_sync(); pcm_run(now()); u32 v = p.at[a >> 1 & 7] >> 11; return a & 1 ? v >> 8 & 255 : v & 255; }
	return 0xFF;
}
void pcm_run(int upto) {
	int end = 0; if (upto > PCM_MOST) { upto = now(); end = 1; }
	int n = upto - pcm_at;
	if (!pcm_at && n > 0) memset(pcm_buf, 0, sizeof pcm_buf);
	if (n > 0) {
		/* the voices are added up first, what is too loud is cut off at the end, as the chip does it */
		static s32 mix[PCM_MOST * 2]; s32 *const e = mix + n * 2; int any = 0;
		if (p.enable) for (int c = 0; c < 8; c++) if (p.on >> c & 1) {
			u32 at = p.at[c]; const u32 by = p.r[c][2] | p.r[c][3] << 8; const s32 env = p.r[c][0], l = env * (p.r[c][1] & 15), r = env * (p.r[c][1] >> 4); const u8 *w = cd.pcm;
			if (!any) { any = 1; memset(mix, 0, n * 8); }
			for (s32 *o = mix; o != e; o += 2) {
				u32 v = w[at << 5 >> 16];
				if (v == 0xFF) { at = (p.r[c][4] | p.r[c][5] << 8) << 11; v = w[at << 5 >> 16]; if (v == 0xFF) break; }
				s32 m = value[v]; at += by; o[0] += m * l >> 6; o[1] += m * r >> 6;
			}
			p.at[c] = at & 0x7FFFFFF;
		}
		if (any) { s16 *o = pcm_buf + pcm_at * 2; for (s32 *f = mix; f != e; ) { s32 v = *f++; if (v != (s16)v) v = v < 0 ? -32768 : 32767; *o++ = v; } }
		pcm_at = upto;
	}
	if (end) { pcm_count = pcm_at; if (!pcm_at) memset(pcm_buf, 0, sizeof pcm_buf); pcm_at = 0; }
}
void pcm_state(State *s) { STATE(s, p); STATE(s, pcm_at); }
