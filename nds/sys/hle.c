/* Pieces that are the same in nearly every program of the DS, because they come from Nintendo's own library: how an interrupt finds the one who wants it,
 * and how threads take turns. The recompiler knows them by what they look like (jit.c) and does each at once. What is not as expected goes step by step.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "nds.h"
#include "hle.h"
static u32 *plain_at(Cpu *c, u32 a, u32 n) { u32 room = n; u32 *p = a & 3 || (a >> 24 > 3 && a >> 24 < 8) ? NULL : (u32 *)mem_at(c, a, &room, 0); return p && room >= n ? p : NULL; }
static int looks(Cpu *c, u32 a, const u32 *w, int n) { const u32 *p; if (a >> 24 < 4) p = plain_at(c, a, n * 4); else { u32 room = n * 4; p = (const u32 *)mem_at(c, a, &room, 0); if (room < (u32)n * 4) p = NULL; } return p && !memcmp(p, w, n * 4); }
static void steps(Cpu *c, u32 pc, int n) { c->r[15] = pc; while (n--) arm_step(c); }

/* interrupts off, on, and as they were: small functions that are called all the time */
static const u32 w_off[] = { 0xE10F0000, 0xE3801080, 0xE121F001, 0xE2000080, 0xE12FFF1E }, w_on[] = { 0xE10F0000, 0xE3C01080, 0xE121F001, 0xE2000080, 0xE12FFF1E }, w_was[] = { 0xE10F1000, 0xE3C12080, 0xE1822000, 0xE121F002, 0xE2010080, 0xE12FFF1E };
int hle_call(Cpu *c, u32 to, int *words) { *words = 5; if (looks(c, to, w_off, 5)) return H_OFF; if (looks(c, to, w_on, 5)) return H_ON; *words = 6; return looks(c, to, w_was, 6) ? H_WAS : 0; }

/* a thread goes on: its registers from r0 */
static const u32 w_load[] = { 0xE4901004, 0xE16FF001, 0xE590D040, 0xE590E03C, 0xE8D07FFF, 0xE1A00000, 0xE25EF004 };
static void load(Cpu *c, u32 op, u32 pc) {
	const u32 *q = plain_at(c, c->r[0], 72); const u32 m = c->mode; if (!q || (m != 0x12 && m != 0x13)) { steps(c, pc, 7); return; }
	const u32 to = q[16] - 4; c->spsr[m - 0x10] = (c->spsr[m - 0x10] & 0x00FFFF00) | (q[0] & 0xFF0000FF); c->r[13] = q[17]; c->r[14] = q[16]; memcpy(c->r, q + 1, 52); c->r13[0] = q[14]; c->r14[0] = q[15]; cpu_back(c); c->r[15] = to & (c->thumb ? ~1u : ~3u);
}
/* the one that had the processor: what the interrupt put on the stack and the rest to r0 */
static const u32 w_save[] = { 0xE9BD000C, 0xE9A0000C, 0xE9BD500C, 0xE9E07FFC, 0xE9A04000, 0xE3A030D3, 0xE121F003, 0xE9A02000 };
static void save(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, *d = plain_at(c, r[0], 72); const u32 *s = plain_at(c, r[13], 28); if (!d || !s || c->mode != 0x12) { steps(c, pc, 8); return; }
	d[1] = s[1]; d[2] = s[2]; r[2] = s[3]; r[3] = s[4]; r[12] = s[5]; r[14] = s[6]; r[13] += 24; memcpy(d + 3, r + 2, 44); d[14] = c->r13[0]; d[15] = c->r14[0]; d[16] = r[14]; r[0] += 68; r[3] = 0xD3; cpsr_set(c, 0xD3, 0xFF); d[17] = r[13];
}
/* and the next one, out of an interrupt: from r1, by way of the stack */
static const u32 w_next[] = { 0xE591D044, 0xE3A030D2, 0xE121F003, 0xE5B12000, 0xE169F002, 0xE591E040, 0xE9D17FFF, 0xE1A00000, 0xE82D500F, 0xE8BD8000 };
static void next(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r; const u32 *q = plain_at(c, r[1], 72); u32 *s = plain_at(c, c->r13[2] - 24, 28); if (!q || !s || c->mode != 0x13) { steps(c, pc, 10); return; }
	r[13] = q[17]; cpsr_set(c, 0xD2, 0xFF); c->spsr[2] = (c->spsr[2] & 0x00FFFF00) | (q[0] & 0xFF0000FF); memcpy(r, q + 1, 52); c->r13[0] = q[14]; c->r14[0] = q[15]; r[14] = q[16];
	memcpy(s + 1, r, 16); s[5] = r[12]; s[6] = r[14]; r[13] -= 20; const u32 v = s[0]; c->thumb = c->nine ? v & 1 : 0; r[15] = v & (c->thumb ? ~1u : ~3u);
}
/* the end of an interrupt, in the BIOS */
static const u32 w_end[] = { 0xE8BD500F, 0xE25EF004 };
static void end(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r; const u32 *s = plain_at(c, r[13], 24); if (!s || c->mode != 0x12) { steps(c, pc, 2); return; }
	memcpy(r, s, 16); r[12] = s[4]; r[14] = s[5]; r[13] += 24; const u32 to = r[14] - 4; cpu_back(c); r[15] = to & (c->thumb ? ~1u : ~3u);
}
/* the division of the compiler's library, without a sign and with one: nearly all games have exactly this. Not told: what is left in V */
static const u32 w_udiv[] = { 0xE1500001, 0x31A01000, 0x33A00000, 0x312FFF1E, 0xE3A0201C, 0xE1A03220, 0xE1510623, 0xD2422010, 0xD1A03823, 0xE1510223, 0xD2422008, 0xD1A03423, 0xE1510003, 0xD2422004, 0xD1A03223, 0xE1A00210, 0xE2611000, 0xE0900000, 0xE0822082, 0xE08FF102 };
static const u32 w_sdiv[] = { 0xE020C001, 0xE20CC102, 0xE3500000, 0xB2600000, 0xB28CC001, 0xE3510000, 0xB2611000, 0x0A000075, 0xE1500001, 0x31A01000, 0x33A00000, 0x3A000071, 0xE3A0201C, 0xE1A03220, 0xE1510623, 0xD2422010, 0xD1A03823, 0xE1510223, 0xD2422008, 0xD1A03423, 0xE1510003, 0xD2422004, 0xD1A03223, 0xE1A00210, 0xE2611000, 0xE0900000, 0xE0822082, 0xE08FF102 };
static inline void divide(Cpu *c, u32 a, u32 b) {
	u32 *r = c->r; if (a < b) { r[0] = 0; r[1] = a; c->fc = 0; c->fn = c->fz = a - b; c->left += 15; return; }
	const u32 q = a / b; u32 s = 28, t = a >> 4; const s32 n = b; if (n <= (s32)(t >> 12)) s -= 16, t >>= 16; if (n <= (s32)(t >> 4)) s -= 8, t >>= 8; if (n <= (s32)t) s -= 4;
	r[0] = q; r[1] = r[3] = a - q * b; r[2] = s * 3; c->fc = 0; c->fn = c->fz = q; c->left -= (32 - s) * 3 + 4;
}
static inline void leave(Cpu *c) { c->thumb = c->r[14] & 1; c->r[15] = c->r[14] & (c->thumb ? ~1u : ~3u); }
static void udiv(Cpu *c, u32 op, u32 pc) { if (!c->r[1]) { steps(c, pc, 1); return; } divide(c, c->r[0], c->r[1]); leave(c); }
static void sdiv(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, a = r[0], b = r[1], sign = (a ^ b) & 0x80000000; if (!b) { steps(c, pc, 1); return; } if ((s32)a < 0) a = -a, sign++; if ((s32)b < 0) b = -b;
	divide(c, a, b); r[12] = sign; if (sign >> 31) r[0] = -r[0]; r[3] = sign & 1; if (sign & 1) r[1] = -r[1]; c->fn = 0; c->fz = sign & 1; c->fc = 1; leave(c);
}
/* what a thread has in the registers that divide and take roots: to r0, and back */
static const u32 w_cpsave[] = { 0xE59F1034, 0xE92D0010, 0xE891101C, 0xE8A0101C, 0xE151C1B0, 0xE2811028, 0xE891000C, 0xE8A0000C, 0xE20CC003, 0xE15120B8, 0xE1C0C0B0, 0xE2022001, 0xE1C020B2, 0xE8BD0010, 0xE12FFF1E, 0x04000290 };
static const u32 w_cpload[] = { 0xE92D0010, 0xE59F102C, 0xE890101C, 0xE881101C, 0xE1D021B8, 0xE1D031BA, 0xE14121B0, 0xE1C132B0, 0xE2800010, 0xE2811028, 0xE890000C, 0xE881000C, 0xE8BD0010, 0xE12FFF1E, 0x04000290 };
static void cpsave(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, *d = plain_at(c, r[0], 28), *s = plain_at(c, r[13] - 4, 4); if (!d || !s || !c->nine) { steps(c, pc, 1); return; }
	*s = r[4]; memcpy(d, io9 + 0x290, 16); memcpy(d + 4, io9 + 0x2B8, 8); r[3] = d[5]; r[12] = R16(io9 + 0x280) & 3; r[2] = R16(io9 + 0x2B0) & 1; d[6] = r[12] | r[2] << 16; r[0] += 24; r[1] = 0x040002B8; leave(c);
}
static void cpload(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, *d = plain_at(c, r[0], 28), *s = plain_at(c, r[13] - 4, 4); if (!d || !s || !c->nine) { steps(c, pc, 1); return; }
	*s = r[4]; memcpy(io9 + 0x290, d, 16); memcpy(io9 + 0x2B8, d + 4, 8); mem_write(c, 0x04000280, d[6] & 0xFFFF, 1); mem_write(c, 0x040002B0, d[6] >> 16, 1); r[2] = d[4]; r[3] = d[5]; r[12] = d[3]; r[0] += 16; r[1] = 0x040002B8; leave(c);
}
/* a page of the cartridge, word by word: r8 and r0 say where to. Two forms, with other registers for the addresses */
static const u32 w_card[] = { 0xE5962000, 0xE2121502, 0x0A000003, 0xE5951000, 0xE3500C02, 0x37881100, 0x32800001, 0xE2121102, 0x1AFFFFF6 }, w_card2[] = { 0xE5952000, 0xE2121502, 0x0A000003, 0xE59B1000, 0xE3500C02, 0x37881100, 0x32800001, 0xE2121102, 0x1AFFFFF6 };
static void page(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r; const int k = op == w_card[0]; int card_page(Cpu *c, u32 to, u32 at, u32 most); if (!c->nine || r[k ? 6 : 5] != 0x040001A4 || r[k ? 5 : 11] != 0x04100010 || r[8] & 3 || r[0] >> 16) { steps(c, pc, 1); return; }
	const int n = card_page(c, r[8], r[0], 512); if (!n) { steps(c, pc, 1); return; }
	static int each, last; if (!each) { for (int i = 0; i < 9; i++) each += arm_cost(w_card[i]); last = each; for (int i = 3; i < 7; i++) last -= arm_cost(w_card[i]); }
	if (r[0] < 512) { r[0] += n; if (r[0] > 512) r[0] = 512; } c->left -= each * n + last; r[2] = R32(io9 + 0x1A4); r[1] = r[2] & 0x80000000; c->fv = 0; c->fc = 1; c->fn = c->fz = r[1]; r[15] = pc + (r[1] ? 0 : 36);
}
/* matrices on their way to the geometry engine: 12 words, 16, and 9 that may as well go to memory; and the clip matrix without its last column */
void gx_send(const u32 *p, u32 n); u32 gx_read(u32 a);
static const u32 w_send12[] = { 0xE8B0100C, 0xE881100C, 0xE8B0100C, 0xE881100C, 0xE8B0100C, 0xE881100C, 0xE8B0100C, 0xE881100C, 0xE12FFF1E }, w_send16[] = { 0xE92D01F0, 0xE8B011FC, 0xE88111FC, 0xE8B011FC, 0xE88111FC, 0xE8BD01F0, 0xE12FFF1E },
	w_copy9[] = { 0xE8B0100C, 0xE8A1100C, 0xE8B0100C, 0xE8A1100C, 0xE8B0100C, 0xE8A1100C, 0xE12FFF1E }, w_clip[] = { 0xE8B0100C, 0xE2800004, 0xE8A1100C, 0xE8B0100C, 0xE2800004, 0xE8A1100C, 0xE8B0100C, 0xE2800004, 0xE8A1100C, 0xE8B0100C, 0xE2800004, 0xE8A1100C, 0xE12FFF1E };
#define TO_FIFO(c, a, n) ((c)->nine && !((a) & 3) && (a) >= 0x04000400 && (a) + (n) <= 0x04000440)
static u32 *data_at(Cpu *c, u32 a, u32 n) { return a >> 24 == 2 || (c->nine && a - c->dtcm < c->dtcm_size) ? plain_at(c, a, n) : NULL; }      /* no memory where programs are looked after as they are written */
static void send12(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r; const u32 *s = plain_at(c, r[0], 48); if (!s || !TO_FIFO(c, r[1], 12)) { steps(c, pc, 9); return; }
	gx_send(s, 12); r[0] += 48; r[2] = s[9]; r[3] = s[10]; r[12] = s[11]; leave(c);
}
static void send16(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, *t = plain_at(c, r[13] - 20, 20); const u32 *s = plain_at(c, r[0], 64); if (!s || !t || !TO_FIFO(c, r[1], 32)) { steps(c, pc, 7); return; }
	memcpy(t, r + 4, 20); gx_send(s, 16); r[0] += 64; r[2] = s[8]; r[3] = s[9]; r[12] = s[15]; leave(c);
}
static void copy9(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, *d = NULL; const u32 *s = plain_at(c, r[0], 36); const int fifo = TO_FIFO(c, r[1], 36); if (!s || (!fifo && !(d = data_at(c, r[1], 36)))) { steps(c, pc, 7); return; }
	if (fifo) gx_send(s, 9), d = (u32 *)s; else for (int i = 0; i < 9; i += 3) { const u32 x = s[i], y = s[i + 1], z = s[i + 2]; d[i] = x; d[i + 1] = y; d[i + 2] = z; }
	r[0] += 36; r[1] += 36; r[2] = d[6]; r[3] = d[7]; r[12] = d[8]; leave(c);
}
static void clip43(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r, *d = data_at(c, r[1], 48); const u32 *s = NULL; const int clip = c->nine && r[0] == 0x04000640; if (!d || (!clip && !(s = plain_at(c, r[0], 64)))) { steps(c, pc, 13); return; }
	if (clip) stats.io += 12; for (int i = 0; i < 4; i++, d += 3) { const u32 x = clip ? gx_read(0x640 + i * 16) : s[i * 4], y = clip ? gx_read(0x644 + i * 16) : s[i * 4 + 1], z = clip ? gx_read(0x648 + i * 16) : s[i * 4 + 2]; d[0] = x; d[1] = y; d[2] = z; }
	r[0] += 64; r[1] += 48; r[2] = d[-3]; r[3] = d[-2]; r[12] = d[-1]; leave(c);
}
const struct Piece hle_pieces[PIECES] = { { w_load, 7, 1, load }, { w_save, 8, 0, save }, { w_next, 10, 1, next }, { w_end, 2, 1, end }, { w_udiv, 20, 1, udiv }, { w_sdiv, 28, 1, sdiv }, { w_cpsave, 16, 1, cpsave }, { w_cpload, 15, 1, cpload }, { w_card, 9, 1, page }, { w_card2, 9, 1, page },
	{ w_send12, 9, 1, send12 }, { w_send16, 7, 1, send16 }, { w_copy9, 7, 1, copy9 }, { w_clip, 13, 1, clip43 } };
const struct Piece *hle_piece(Cpu *c, u32 pc, u32 op) { for (int i = 0; i < PIECES; i++) if (op == hle_pieces[i].w[0] && looks(c, pc, hle_pieces[i].w, hle_pieces[i].n)) return &hle_pieces[i]; return NULL; }

/* An interrupt was just taken: what the BIOS does, and then what the library does to find the function that was registered for it */
static struct { u32 at, from; int up; } who[2];
void hle_irq(Cpu *c) {
	u32 *r = c->r, *s = plain_at(c, r[13] - 28, 28), at = c->nine ? (c->dtcm_reg & 0xFFFFF000) + 0x3FFC : 0x03FFFFFC; const u32 *h = plain_at(c, at, 4); if (!s || !h || (c->nine && r[15] < 0xFFFF0000)) return;
	memcpy(s + 1, r, 16); s[5] = r[12]; s[6] = r[14]; r[13] -= 24; r[0] = at + 4; const u32 to = *h; r[14] = c->nine ? 0xFFFF0044 : 0x38; c->thumb = c->nine ? to & 1 : 0; r[15] = to & (c->thumb ? ~1u : ~3u); c->left -= 14;
	static const u32 head[] = { 0xE92D4000, 0xE3A0C301, 0xE28CCE21, 0xE51C1008, 0xE3510000 }, tail[] = { 0xE59F1008, 0xE7910100, 0xE59FE004, 0xE12FFF10 };
	const u32 *w; __typeof__(*who) *k = &who[c->nine]; if (c->thumb || !(w = plain_at(c, to, 34 * 4)) || memcmp(w, head, sizeof head)) return;
	if (k->at != to || memcmp(w + k->from, tail, sizeof tail)) { int up = 0, i; for (i = 9; i < 28 && memcmp(w + i, tail, sizeof tail); i++) if (w[i] == 0xE16F0F11 && w[i + 1] == 0xE1D11033) up |= 1; else if (w[i] == 0xE0112013) up |= 2; if (i == 28 || (up != 1 && up != 2)) return; k->at = to; k->from = i; k->up = up; }
	const u32 m = c->ie & c->iff; if (!m || !c->ime) return; const int n = __builtin_ctz(m);      /* the lowest one in both forms, the first goes down to it from the top */
	 w += k->from; const u32 *f = plain_at(c, w[4] + n * 4, 4); if (!f) return;
	s[0] = r[14]; r[13] -= 4; r[1] = w[4]; r[3] = k->up == 1 ? 0x80000000 : 1; r[2] = k->up == 1 ? c->iff : 1u << n; r[12] = 0x04000210; r[14] = w[5]; r[0] = *f; c->thumb = *f & 1; r[15] = *f & (*f & 1 ? ~1u : ~3u); c->left -= 34; mem_write(c, 0x04000214, 1u << n, 2);
}
