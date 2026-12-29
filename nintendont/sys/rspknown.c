/* Loops in programs of the signal processor that take most of the time of these programs, done natively.
 *
 * The program itself is not replaced: when it comes to such a loop all rounds but the last are done here, exactly, and
 * the last one goes the usual way. So everything the loop leaves behind is right without being known here.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "rsp.h"
int rsp_known_off;
#define S16(a) (*(s16 *)((u8 *)spmem + (((a) & 0xFFE) ^ 2)))
#define U8(a) (((u8 *)spmem)[((a) & 0xFFF) ^ 3])
static inline s32 clamp(s32 x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }

/* A voice: eight samples a round, each from four with the curve for its place between them, then added to four sums with
 * volumes that go up or down. */
static void voice(void) {
	u32 *const r = rsp.r; Vec *const v = rsp.v; const int n = ((s32)(r[29] - r[26]) >> 4) - 1;
	if (n < 1 || n > 64 || (r[29] | r[26] | r[25] | r[27] | r[28]) & 15) return;
	for (int i = 0; i < 8; i++) if (v[28].s[i] != 1 || v[1].s[i] < 0 || v[1].s[i] > 0x6000) return;
	for (int i = 0; i < 16; i++) if (v[8 + (i >> 2)].s[i & 3] != ((i >> 2) == (i & 3)) || v[8 + (i >> 2)].s[4 + (i & 3)] != ((i >> 2) == (i & 3))) return;
	const s32 limit = v[31].s[1], back = v[31].s[2] - limit, first = v[31].s[0]; if (v[31].s[3] != 2 || v[31].s[4] != 8 || v[31].s[5] != 64 || first < 0 || first & 1) return;
	const u32 step = (u32)v[7].u[0] << 16 | v[7].u[1]; if (step >> 16 > 0x100) return;
	/* the four sums: where, volumes, how these change */
	static const u8 where[4] = { 28, 27, 25, 26 }, high[4] = { 18, 16, 13, 12 }, low[4] = { 19, 17, 15, 14 }, by[4] = { 3, 2, 1, 0 };
	static s32 vol[4][8]; s32 add[4]; int on[4];
	for (int k = 0; k < 4; k++) {
		add[k] = (s32)((u32)v[20].u[by[k]] << 16 | v[21].u[by[k]]); on[k] = add[k] != 0;
		for (int i = 0; i < 8; i++) {
			s32 x = vol[k][i] = (s32)((u32)v[high[k]].u[i] << 16 | v[low[k]].u[i]); s64 z = x + (s64)add[k] * n;
			if (z != (s32)z || x >> 16 == -32768 || z >> 16 == -32768) return;      /* it would stop at the end of the numbers */
			on[k] |= x >> 16 != 0;
		}
	}
	u32 pos[8], at[8], curve[8]; for (int i = 0; i < 8; i++) { pos[i] = (u32)v[1].u[i] << 16 | v[2].u[i]; at[i] = r[9 + i]; curve[i] = r[17 + i]; if ((at[i] | curve[i]) & 1) return; }
	s32 out[8]; u32 off = 0;
	for (int round = n; round > 0; round--, off += 16) {
		for (int i = 0; i < 8; i++) {
			const u32 a = at[i], c = curve[i];
			s32 x = clamp(((S16(a) * S16(c) + 0x4000) >> 15) + ((S16(a + 2) * S16(c + 2) + 0x4000) >> 15));
			out[i] = clamp(x + clamp(((S16(a + 4) * S16(c + 4) + 0x4000) >> 15) + ((S16(a + 6) * S16(c + 6) + 0x4000) >> 15)));
			u32 p = pos[i] + step; if ((s32)(p >> 16) >= limit) p += (u32)back << 16;
			pos[i] = p; at[i] = (p >> 16) * 2 & 0xFFFF; curve[i] = (((p & 0xFFFF) >> 10) * 8 + first) & 0xFFFF;
		}
		for (int k = 0; k < 4; k++) {
			if (!on[k]) continue;
			s16 *d = (s16 *)((u8 *)spmem + ((r[where[k]] + off) & 0xFF0)); s32 *w = vol[k]; const s32 m = add[k];
			for (int i = 0; i < 8; i++) { d[i ^ 1] = clamp(d[i ^ 1] + ((out[i] * (w[i] >> 16) + 0x4000) >> 15)); w[i] += m; }
		}
	}
	for (int k = 0; k < 4; k++) { r[where[k]] += off; for (int i = 0; i < 8; i++) { v[high[k]].s[i] = vol[k][i] >> 16; v[low[k]].s[i] = vol[k][i]; } }
	for (int i = 0; i < 8; i++) { v[1].s[i] = pos[i] >> 16; v[2].s[i] = pos[i]; r[9 + i] = at[i]; r[17 + i] = curve[i]; }
}
/* ADPCM: 32 samples a round. The first two are stored as they are, the others as 4 bits each */
static void unpack(void) {
	u32 *const r = rsp.r; const int n = (s32)r[15] - 1; u32 from = r[10], start = r[11], to = r[12]; if (n < 1 || n > 64 || to & 15 || start & 1 || r[14] > 1) return;
	for (int round = n; round > 0; round--) {
		const u32 head = U8(from), book = ((head & 0xF0) << 1) + 0xEE0; const int down = head & 15; s16 a[8], b[8]; for (int i = 0; i < 8; i++) { a[i] = S16(book + i * 2); b[i] = S16(book + 16 + i * 2); }
		s32 x = 0, y = 0;
		for (int g = 0; g < 4; g++) {
			s32 e[8], o[8]; for (int i = 0; i < 4; i++) { const s32 t = U8(from + g * 4 + i); e[i * 2] = (s16)(t << 8 & 0xF000) >> down; e[i * 2 + 1] = (s16)(t << 12) >> down; }
			int s = 0; if (!g) { s = 2; o[0] = x = S16(start); o[1] = y = S16(start + 2); }
			for (int i = s; i < 8; i++) { s32 z = a[i - s] * x + b[i - s] * y + (e[i] << 11); for (int j = s; j < i; j++) z += b[i - 1 - j] * e[j]; o[i] = clamp(z >> 11); }
			s16 *d = (s16 *)((u8 *)spmem + ((to + g * 16) & 0xFF0)); for (int i = 0; i < 8; i++) d[i ^ 1] = o[i];
			x = o[6]; y = o[7];
		}
		to += 64; from += 16; if (!(r[14] ^= 1)) { from += 8; start += 32; } start += 4;
	}
	r[10] = from; r[11] = start; r[12] = to; r[15] -= n;
}

static const struct { u32 first; int words; u32 sum; void (*fn)(void); } known[] = {
	{ 0x4b271094, 89, 0x1835c7f7, voice }, { 0x4a05296c, 146, 0xc565cba0, unpack },
};
/* is there one at this place? */
void (*rsp_known(u32 pc))(void) {
	const u32 *m = spmem + 1024 + (pc >> 2);
	for (int k = 0; k < (int)(sizeof known / sizeof *known); k++) {
		if (m[0] != known[k].first || (pc >> 2) + known[k].words > 1024 || rsp_known_off) continue;
		u32 sum = 0; for (int i = 0; i < known[k].words; i++) sum = (sum << 5 | sum >> 27) * 3 + m[i];
		if (sum == known[k].sum) return known[k].fn;
#ifdef RSP_SUMS
		say("RSP loop %d at %03x: sum %08x", k, (unsigned)pc, (unsigned)sum);
#endif
	}
	return 0;
}
