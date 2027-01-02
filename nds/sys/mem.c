/* Memory of both processors, their devices, DMA, timers, interrupts, what they tell each other, cartridge, touch screen, clock.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "nds.h"

u8 *main_ram, *itcm, *dtcm, *wram, *wram7;
u8 vram[VRAM_SIZE] __attribute__((aligned(32))), palette[2048] __attribute__((aligned(32))), oam[2048] __attribute__((aligned(32)));
u8 bios9[256] __attribute__((aligned(4))), bios7[256] __attribute__((aligned(4)));
u32 vram_time = 1, vram_gen[VRAM_SIZE >> 10], palette_gen = 1, oam_gen = 1;
u8 io9[0x1100] __attribute__((aligned(32))), io7[0x600] __attribute__((aligned(32)));
u32 wram_mask9, wram_mask7; u8 *wram_at9, *wram_at7; u8 v_cnt[9], user_lang = 1;
s8 v_bg[2][32], v_obj[2][16], v_tex[32], v_texpal[8], v_bgx[2][2], v_objx[2], v_arm7[16];
struct Stats stats; struct Pad pad;

/* ---- video memory: who sees which bank */
static u8 wramcnt;
static void wram_map(void) {
	switch (wramcnt & 3) {
	case 0: wram_at9 = wram; wram_mask9 = 0x7FFF; wram_at7 = NULL; break;
	case 1: wram_at9 = wram + 0x4000; wram_mask9 = 0x3FFF; wram_at7 = wram; wram_mask7 = 0x3FFF; break;
	case 2: wram_at9 = wram; wram_mask9 = 0x3FFF; wram_at7 = wram + 0x4000; wram_mask7 = 0x3FFF; break;
	default: wram_at9 = NULL; wram_at7 = wram; wram_mask7 = 0x7FFF;
	}
	if (!wram_at7) { wram_at7 = wram7; wram_mask7 = 0xFFFF; }
	map_changed();
}
static void put(s8 *t, int at, int first, int n) { for (int i = 0; i < n; i++) t[at + i] = first + i; }
static s8 v_direct[64];
static void vram_map(void) {
	static const u8 first[9] = { 0, 8, 16, 24, 32, 36, 37, 38, 40 };
	memset(v_bg, -1, sizeof v_bg); memset(v_obj, -1, sizeof v_obj); memset(v_tex, -1, sizeof v_tex); memset(v_texpal, -1, sizeof v_texpal);
	memset(v_bgx, -1, sizeof v_bgx); memset(v_objx, -1, sizeof v_objx); memset(v_arm7, -1, sizeof v_arm7); io7[0x240] = 0; memset(v_direct, -1, sizeof v_direct);
	for (int b = 8; b >= 0; b--) {
		u8 v = v_cnt[b]; if (!(v & 0x80)) continue; int m = v & 7, o = v >> 3 & 3, f = first[b], p = (o & 1) + (o & 2) * 2;
		if (b < 2) m &= 3; static const u8 size[9] = { 8, 8, 8, 8, 4, 1, 1, 2, 1 }; if (!m) put(v_direct, f, f, size[b]);
		if (b < 4) {
			if (m == 1) put(v_bg[0], o * 8, f, 8); else if (m == 3) put(v_tex, o * 8, f, 8);
			else if (m == 2) { if (b < 2) put(v_obj[0], (o & 1) * 8, f, 8); else { put(v_arm7, (o & 1) * 8, f, 8); io7[0x240] |= 1 << (b - 2); } }
			else if (m == 4 && b == 2) for (int i = 0; i < 4; i++) put(v_bg[1], i * 8, f, 8);
			else if (m == 4) { put(v_obj[1], 0, f, 8); put(v_obj[1], 8, f, 8); }
		} else if (b == 4) { if (m == 1) put(v_bg[0], 0, f, 4); else if (m == 2) put(v_obj[0], 0, f, 4); else if (m == 3) put(v_texpal, 0, f, 4); else if (m == 4) put(v_bgx[0], 0, f, 2); }
		else if (b < 7) { if (m == 1) { v_bg[0][p] = f; v_bg[0][p + 2] = f; } else if (m == 2) { v_obj[0][p] = f; v_obj[0][p + 2] = f; } else if (m == 3) v_texpal[p] = f; else if (m == 4) v_bgx[0][o & 1] = f; else if (m == 5) v_objx[0] = f; }
		else if (b == 7) { if (m == 1) for (int i = 0; i < 8; i++) put(v_bg[1], i * 4, f, 2); else if (m == 2) put(v_bgx[1], 0, f, 2); }
		else if (m == 1) for (int i = 0; i < 16; i++) v_bg[1][i * 2 % 32 | (i & 1) | 2] = f;
		else if (m == 2) for (int i = 0; i < 16; i++) v_obj[1][i] = f;
		else if (m == 3) v_objx[1] = f;
	}
}
/* the way to all banks at once is open only for those that are given to nobody else: films go on decoding to where a picture is already */
static inline __attribute__((always_inline)) u8 *vram_at(Cpu *c, u32 a) {
	int k; if (!c->nine) k = v_arm7[a >> 14 & 15];
	else switch (a >> 21 & 7) {
	case 0: k = v_bg[0][a >> 14 & 31]; break; case 1: k = v_bg[1][a >> 14 & 31]; break; case 2: k = v_obj[0][a >> 14 & 15]; break; case 3: k = v_obj[1][a >> 14 & 15]; break;
	default: k = v_direct[a >> 14 & 63]; }
	return k < 0 ? NULL : vram + k * 0x4000 + (a & 0x3FFF);
}

/* ---- plain memory */
void tcm_set(void) {
	Cpu *c = &arm9; c->itcm_size = c->control & 0x40000 ? 512u << (c->itcm_reg >> 1 & 31) : 0; if (c->itcm_size > 0x2000000) c->itcm_size = 0x2000000;
	c->dtcm = c->dtcm_reg & 0xFFFFF000; c->dtcm_size = c->control & 0x10000 ? 512u << (c->dtcm_reg >> 1 & 31) : 0; map_changed();
}
static u32 back_again = 0x47704770;                  /* bx lr: some homebrew calls functions within the BIOS that have no number */
static inline u8 *plain(Cpu *c, u32 a, u32 *room) {
#define ROOM(mask) (*room = ((mask) + 1) - (a & (mask)))
	if (c->nine) {
		if (a < c->itcm_size) { ROOM(0x7FFF); return itcm + (a & 0x7FFF); }
		if (a - c->dtcm < c->dtcm_size) { ROOM(0x3FFF); return dtcm + (a & 0x3FFF); }
		switch (a >> 24) {
		case 2: { ROOM(MAIN_SIZE - 1); u32 d = c->dtcm - a; if (c->dtcm_size && d < *room) *room = d; return main_ram + (a & (MAIN_SIZE - 1)); }
		case 3: if (!wram_at9) return NULL; ROOM(wram_mask9); return wram_at9 + (a & wram_mask9);
		case 6: ROOM(0x3FFF); return vram_at(c, a);
		case 0xFF: if (a >= 0xFFFF0000 && a < 0xFFFF0100) { ROOM(0xFF); return bios9 + (a & 0xFF); }
		}
		return NULL;
	}
	switch (a >> 24) {
	case 0: if (a < 256) { ROOM(0xFF); return bios7 + a; } if (a < 0x4000) { ROOM(3); return (u8 *)&back_again + (a & 3); } return NULL;
	case 2: ROOM(MAIN_SIZE - 1); return main_ram + (a & (MAIN_SIZE - 1));
	case 3: if (a & 0x800000) { ROOM(0xFFFF); return wram7 + (a & 0xFFFF); } ROOM(wram_mask7); return wram_at7 + (a & wram_mask7);
	case 6: ROOM(0x3FFF); return vram_at(c, a);
	}
	return NULL;
}
static inline void vmark(const u8 *p, u32 n) { u32 o = p - vram; if (o < VRAM_SIZE) for (u32 k = o >> 10; k <= (o + n - 1) >> 10; k++) vram_gen[k] = vram_time; }
u8 *mem_at(Cpu *c, u32 a, u32 *room, int write) {
	u32 want = *room, have = 0; u8 *p = plain(c, a, &have);
	if (!p && c->nine && a >> 24 == 5) { p = palette + (a & 0x7FF); have = 0x800 - (a & 0x7FF); if (write) palette_gen++; }
	if (!p && c->nine && a >> 24 == 7) { p = oam + (a & 0x7FF); have = 0x800 - (a & 0x7FF); if (write) oam_gen++; }
	if (!p) return NULL; if (have < want) *room = have;
	if (write) { if (write > 1 && a >> 24 == 6) return NULL; if (a >> 24 == 6) vmark(p, *room); else if ((u32)(p - palette) >= 2048 && (u32)(p - oam) >= 2048) code_written(c, a, *room); }
	return p;
}

/* ---- interrupts */
void irq_check(Cpu *c) { if (c->ie & c->iff) { if (c->halted == 1) c->halted = 0; if (c->ime && !c->irq_off) cpu_end_slice(c); } }
void irq(Cpu *c, int n) { c->iff |= 1u << n; irq_check(c); }
static void gx_irq(void) { int k = io9[0x603] >> 6; u32 s = gx_read(0x600); if ((k == 1 && s >> 25 & 1) || (k == 2 && s >> 26 & 1)) irq(&arm9, I_GX); }

/* ---- timers */
static u64 card_due; static int card_by; static void card_end(void), card_ready(int k);   /* when what a DMA fetches from the cartridge is there */
static struct Timer { u16 reload, ctl; u32 count; u64 since; int shift; } tm[2][4];
u64 timers_due = ~0ull, timers_irq = ~0ull;
static void timers_next(void) {
	u64 b = ~0ull, d = ~0ull; for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) { struct Timer *t = &tm[k][i]; if ((t->ctl & 0x84) != 0x80) continue; u64 e = t->since + ((u64)(0x10000 - t->count) << t->shift); if (e < d) d = e; if ((t->ctl & 0x40 || (i < 3 && (t[1].ctl & 0x84) == 0x84)) && e < b) b = e; }
	if (card_due) { if (card_due < b) b = card_due; if (card_due < d) d = card_due; } timers_due = d; timers_irq = b;
}
static const u8 shifts[4] = { 0, 6, 8, 10 };
static u32 timer_count(struct Timer *t, u64 n) { return !(t->ctl & 0x80) || t->ctl & 4 ? t->count : t->count + (u32)((n - t->since) >> t->shift); }
static void overflow(int k, int i, u32 times) {
	struct Timer *t = &tm[k][i]; if (t->ctl & 0x40) irq(k ? &arm7 : &arm9, I_TIMER + i);
	if (i < 3 && tm[k][i + 1].ctl & 4 && tm[k][i + 1].ctl & 0x80) { struct Timer *u = t + 1; u->count += times; if (u->count > 0xFFFF) { u32 p = 0x10000 - u->reload, n = (u->count - 0x10000) / p + 1; u->count -= n * p; overflow(k, i + 1, n); } }
}
void timers_run(u64 n) {
	if (card_due && n >= card_due) card_end();
	for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
		struct Timer *t = &tm[k][i]; if (!(t->ctl & 0x80) || t->ctl & 4 || n < t->since) continue;
		u64 v = t->count + ((n - t->since) >> t->shift); if (v < 0x10000) continue;
		u32 p = 0x10000 - t->reload, m = (u32)(v - 0x10000) / p + 1; t->since += (u64)(0x10000 - t->count) << t->shift; t->since += (u64)(m - 1) * p << t->shift; t->count = t->reload; overflow(k, i, m);
	}
	timers_next();
}
static void timer_ctl(int k, int i, u16 v, u64 n) {
	struct Timer *t = &tm[k][i]; if (t->ctl & 0x80) { t->count = timer_count(t, n) & 0xFFFF; t->since = n; } if (v & 0x80 && !(t->ctl & 0x80)) t->count = t->reload;
	t->ctl = v; t->shift = shifts[v & 3]; t->since = n; timers_next(); cpu_end_slice(k ? &arm7 : &arm9);
}

/* ---- DMA */
static struct Dma { u32 src, dst, n, ctl; } dma[2][4];
static void dma_go(int k, int i) {
	struct Dma *d = &dma[k][i]; Cpu *c = k ? &arm7 : &arm9; u32 ctl = d->ctl; int wide = ctl >> 26 & 1, when = k ? (ctl >> 28 & 3) : ctl >> 27 & 7, s = ctl >> 23 & 3, t = ctl >> 21 & 3; u32 n = d->n, u = wide ? 4 : 2, todo = n;
	static const s8 step[4] = { 1, -1, 0, 1 }; u32 dst = d->dst, src = d->src;
	if (k == 0 && when == DMA_GX) { if (!wide) return; }
	c->left -= n * (wide ? 2 : 1) << c->nine >> 1;
	if (wide && k == 0 && dst >> 4 == 0x4000400 >> 4 && step[t] == 0 && s == 0) {
		while (todo) { u32 room = todo * 4; const u8 *p = mem_at(c, src, &room, 0); if (!p || room < 4) break; gx_fifo((const u32 *)p, room / 4); src += room & ~3u; todo -= room / 4; }
	}
	if (step[t] == 1 && s != 1) while (todo) {
		u32 r1 = todo * u, r2; if (s == 2) r1 = u; const u8 *p = s == 2 && !k && src >> 4 == 0x40000E ? io9 + (src & 0xFFF) : mem_at(c, src, &r1, 0); if (!p) break;      /* the library fills from registers that are there for it */
		r2 = s == 2 ? todo * u : r1; u8 *q = mem_at(c, dst, &r2, 1); if (!q) break; r2 &= ~(u - 1); if (!r2) break;
		if (s == 2) { if (wide) { u32 v = R32(p); for (u32 x = 0; x < r2; x += 4) R32(q + x) = v; } else { u16 v = R16(p); for (u32 x = 0; x < r2; x += 2) R16(q + x) = v; } } else { memmove(q, p, r2); src += r2; }
		dst += r2; todo -= r2 / u;
	}
	for (; todo; todo--) { if (wide) wr32(c, dst, rd32(c, src)); else wr16(c, dst, rd16(c, src)); src += step[s] * (int)u; dst += step[t] * (int)u; }
	d->src = src; if (t == 3) d->dst = (k ? R32(io7 + 0xB4 + i * 12) : IO9L(0xB4 + i * 12)) & ~(u - 1); else d->dst = dst;
	if (ctl >> 30 & 1) irq(c, I_DMA + i);
	if (!(ctl >> 25 & 1) || when == 0) { d->ctl &= 0x7FFFFFFF; (k ? io7 : io9)[0xBB + i * 12] &= 0x7F; }
}
static int dma_when(int k, u32 ctl) { if (!k) return ctl >> 27 & 7; static const u8 w[4] = { DMA_NOW, DMA_VBLANK, DMA_CARD, 99 }; return w[ctl >> 28 & 3]; }
static int dma_lines(void) { for (int i = 0; i < 4; i++) if (dma[0][i].ctl >> 31 && (dma[0][i].ctl >> 27 & 7) == DMA_HBLANK) return 1; return 0; }
void dma_start(int when, int nine) { int k = !nine; for (int i = 0; i < 4; i++) if (dma[k][i].ctl >> 31 && dma_when(k, dma[k][i].ctl) == when) dma_go(k, i); }
static void dma_set(int k, int i) {
	u8 *r = (k ? io7 : io9) + 0xB0 + i * 12; struct Dma *d = &dma[k][i]; u32 v = R32(r + 8), was = d->ctl; d->ctl = v; if (!(v >> 31) || was >> 31) return;
	u32 m = v >> 26 & 1 ? 3 : 1; d->src = R32(r) & 0x0FFFFFFF & ~m; d->dst = R32(r + 4) & 0x0FFFFFFF & ~m; d->n = k ? v & (i == 3 ? 0xFFFF : 0x3FFF) : v & 0x1FFFFF; if (!d->n) d->n = k ? (i == 3 ? 0x10000 : 0x4000) : 0x200000;
	int w = dma_when(k, v); if (w == DMA_NOW || w == DMA_GX) dma_go(k, i);
	else if (w == DMA_CARD && R32((k ? io7 : io9) + 0x1A4) >> 23 & 1) card_ready(k);
}

/* ---- what the processors tell each other. fifo[0]: from the ARM9 */
static struct { u32 w[16]; int at, n; u32 last; } fifo[2]; static u16 fifo_ctl[2], ipc_sync[2];
static u16 fifo_get(int k) { int s = k, r = !k; return (fifo_ctl[k] & 0xC404) | (fifo[s].n == 0) | (fifo[s].n == 16) << 1 | (fifo[r].n == 0) << 8 | (fifo[r].n == 16) << 9; }
void nap_over(int nine);
static void fifo_set(int k, u16 v) {
	u16 was = fifo_ctl[k]; Cpu *c = k ? &arm7 : &arm9;
	if (v & 8) { fifo[k].n = 0; if (v & 4) irq(c, I_SENT); }
	fifo_ctl[k] = (v & 0x8404) | (was & 0x4000 & ~v);
	if (v & 4 && !(was & 4) && !fifo[k].n) irq(c, I_SENT); if (v & 0x400 && !(was & 0x400) && fifo[!k].n) irq(c, I_RECV);
}
static void fifo_send(int k, u32 v) {
	if (!(fifo_ctl[k] & 0x8000)) return; if (fifo[k].n == 16) { fifo_ctl[k] |= 0x4000; return; }
	nap_over(k); fifo[k].w[(fifo[k].at + fifo[k].n++) & 15] = v; if (fifo_ctl[!k] & 0x400 && fifo[k].n == 1) irq(k ? &arm9 : &arm7, I_RECV); if (fifo[k].n > 12) cpu_end_slice(k ? &arm7 : &arm9);
}
static u32 fifo_recv(int k) {
	int s = !k; if (fifo[s].n == 16) nap_over(k); if (!fifo[s].n) { fifo_ctl[k] |= 0x4000; return fifo[s].last; }
	u32 v = fifo[s].w[fifo[s].at]; if (!(fifo_ctl[k] & 0x8000)) return v; fifo[s].last = v; fifo[s].at = (fifo[s].at + 1) & 15; if (!--fifo[s].n && fifo_ctl[s] & 4) irq(s ? &arm7 : &arm9, I_SENT); return v;
}
static void sync_set(int k, u16 v) { nap_over(k); ipc_sync[k] = v & 0x4F00; if (v & 0x2000 && ipc_sync[!k] & 0x4000) irq(k ? &arm9 : &arm7, I_IPC); cpu_end_slice(k ? &arm7 : &arm9); }

/* ---- the cartridge */
static struct { u32 at, left, kind; } card; static u32 card_buf[128], card_from = ~0u;
static u32 card_id(void) { return rom_size > 8u << 20 ? 0x00000FC2 : 0x000007C2; }
static void card_end(void) { int k = card_by; u32 *r = (u32 *)((k ? io7 : io9) + 0x1A4); card_due = 0; *r &= ~(1u << 31 | 1u << 23); if ((k ? io7 : io9)[0x1A1] & 0x40) irq(k ? &arm7 : &arm9, I_CARD); }
static void card_ready(int k) {
	u32 *r = (u32 *)((k ? io7 : io9) + 0x1A4); static int by_dma; card_by = k; if (!card.left) { if (!by_dma) card_end(); return; }
	/* a DMA gets all at once, but is told so only when it would have been there: programs do not expect it before they wait for it. 5 or 8 cycles a byte */
	u32 n = card.left; *r |= 1u << 23; by_dma = 1; for (u32 was = 0; card.left && card.left != was; ) { was = card.left; dma_start(DMA_CARD, !k); } by_dma = 0; if (!card.left) { *r &= ~(1u << 23); card_due = now(k ? &arm7 : &arm9) + 200 + n * (*r >> 27 & 1 ? 8 : 5); timers_next(); cpu_end_slice(k ? &arm7 : &arm9); }
}
static void card_go(int k) {
	u8 *io = k ? io7 : io9; u32 r = R32(io + 0x1A4); const u8 *q = io + 0x1A8; int b = r >> 24 & 7; card.left = b == 0 ? 0 : b == 7 ? 4 : 0x100u << b; card.kind = q[0];
	if (q[0] == 0xB7 || q[0] == 0) card.at = q[0] ? (u32)q[1] << 24 | q[2] << 16 | q[3] << 8 | q[4] : 0;
	if (q[0] == 0xB7 && card.at < 0x8000) card.at = 0x8000 + (card.at & 0x1FF);
	card_due = 0; if (b) card_ready(k); else { card_by = k; card_end(); }
}
/* What the cartridge keeps. Nobody says which chip it has: the length of what the program sends tells how long an address is, as it moves multiples of 4 bytes */
u8 *save_data; int save_size, save_dirty; static struct { u8 b[264]; int n, kind, may, was; u32 at; } bak; static u8 bak_out;
static int bak_room(u32 n) {
	if (n > 1 << 20) return 0; int want = bak.kind == 1 ? 512 : bak.kind == 2 ? 65536 : 256 << 10; while (want < (int)n) want *= 2; if (want <= save_size) return 1;
	u8 *p = realloc(save_data, want); if (!p) return 0; memset(p + save_size, 0xFF, want - save_size); save_data = p; save_size = want; return 1;
}
static void bak_end(void) {                         /* the chip is let go */
	int n = bak.n, c = bak.b[0]; bak.n = 0; if (!n) return; if (c == 6) bak.may = 1; else if (c == 4 || c == 1) bak.may = 0;
	if (c != 2 && c != 3 && c != 10 && c != 11 && c != 0xD8 && c != 0xDB) return; if (!bak.kind && save_size) bak.kind = save_size <= 512 ? 1 : save_size <= 65536 ? 2 : 3;
	if (!bak.kind && n > 2 && n < 6 && c == 3) bak.kind = n - 2;      /* the first question is for a single byte */
	if (!bak.kind && n > 8 && (n - 1) & 3 && c < 12) bak.kind = (n - 1) & 3; if (!bak.kind && c > 11) bak.kind = 3; if (c == 3 || c == 11 || !bak.kind || !bak.may) return;
	u32 a = 0; for (int i = 0; i < bak.kind; i++) a = a << 8 | bak.b[1 + i]; if (bak.kind == 1 && c > 9) a |= 256; int len = n - 1 - bak.kind; if (len > 264 - 1 - bak.kind) len = 264 - 1 - bak.kind;
	if (c > 11) { len = c == 0xD8 ? 65536 : 256; a &= ~(len - 1); if (!bak_room(a + len)) return; memset(save_data + a, 0xFF, len); }
	else { if (len <= 0) return; u32 page = bak.kind == 1 ? 16 : bak.kind == 2 ? 128 : 256; if (!bak_room(a + len)) return; for (int i = 0; i < len; i++) save_data[(a & ~(page - 1)) | ((a + i) & (page - 1))] = bak.b[1 + bak.kind + i]; }
	bak.may = 0; save_dirty = 1;
}
static void bak_write(u16 ctl, u8 v) {
	int c = bak.n ? bak.b[0] : v; if (bak.n < 264) bak.b[bak.n] = v; bak_out = 0xFF;
	if (c == 5) bak_out = bak.n ? bak.may * 2 | (bak.kind == 1 ? 0xF0 : 0) : 0xFF; else if ((c == 3 || c == 11) && bak.n) {
		if (!bak.kind && save_size) bak.kind = save_size <= 512 ? 1 : save_size <= 65536 ? 2 : 3; int k = bak.kind; if (k == 1 || c == 3) { if (bak.n <= k) bak.at = (bak.n == 1 ? 0 : bak.at << 8) | v; else if (k) { u32 a = bak.at + (k == 1 && c == 11 ? 256 : 0); if (save_size) bak_out = save_data[a & (save_size - 1)]; bak.at++; } } }
	bak.n++; if (!(ctl & 0x40)) bak_end();
}
static u32 card_data(int k) {
	u8 *io = k ? io7 : io9; if (!card.left || !(R32(io + 0x1A4) >> 23 & 1)) return 0xFFFFFFFF; u32 v = 0xFFFFFFFF;
	if (card.kind == 0xB7 || card.kind == 0) { u32 p = card.at & ~511u; if (p != card_from) { rom_read(p, card_buf, 512); card_from = p; } v = card_buf[card.at >> 2 & 127]; card.at = (card.at & ~0xFFFu) | ((card.at + 4) & 0xFFF); }
	else if (card.kind == 0x90 || card.kind == 0xB8) v = card_id();
	card.left -= 4; if (!card.left) card_ready(k); return v;
}

/* ---- the serial bus of the ARM7: power, settings of the user, touch screen */
static u16 spi_ctl; static u8 spi_out, flash[0x1000]; static u8 *const settings = flash + 0xE00;     /* the last 4 KB of what the console itself keeps; programs write there too */ static struct { u8 cmd, reg; u32 n, at; u16 v; } spi;
u16 crc16(u16 v, const u8 *p, u32 n) { while (n--) { v ^= *p++; for (int i = 0; i < 8; i++) v = v & 1 ? v >> 1 ^ 0xA001 : v >> 1; } return v; }
void settings_make(void) {
	memset(flash, 0xFF, sizeof flash); for (int i = 0xA00; i < 0xD00; i += 256) { memset(flash + i, 0, 256); flash[i + 0xE7] = 0xFF; R16(flash + i + 0xFE) = crc16(0, flash + i, 0xFE); }     /* three empty places for networks */
	u8 *s = settings; memset(s, 0, 256); s[0] = 5; s[2] = 11; s[3] = 1; s[4] = 1; static const char name[] = "Dreamcast"; for (int i = 0; name[i]; i++) s[6 + i * 2] = name[i]; s[0x1A] = 9;
	static const u16 cal[6] = { 32 * 16, 32 * 16, 32 | 32 << 8, 224 * 16, 160 * 16, 224 | 160 << 8 }; memcpy(s + 0x58, cal, 12); s[0x64] = 0xB0 | user_lang; s[0x65] = 0xFC; R16(s + 0x72) = crc16(0xFFFF, s, 0x70); memset(s + 0x74, 0xFF, 0x8C); memcpy(s + 256, s, 256);
}
static u8 firmware(u32 a) {
	a &= 0x3FFFF; if (a >= 0x3F000) return flash[a & 0xFFF]; static const u8 head[] = { 0xC0, 0x7F }; if (a == 0x20 || a == 0x21) return head[a & 1]; if (a == 0x1D) return 0xFF; if (a >= 0x36 && a < 0x3C) { static const u8 mac[] = { 0, 9, 0xBF, 0x12, 0x34, 0x56 }; return mac[a - 0x36]; }
	return a < 0x200 ? 0 : 0xFF;
}
static void spi_write(u8 v) {
	static u8 flash_may;
	if (!(spi_ctl & 0x8000)) return; spi_out = 0;
	switch (spi_ctl >> 8 & 3) {
	case 0: { static u8 reg[8] = { 0x0D }; if (!spi.n) spi.cmd = v; else if (spi.cmd & 0x80) spi_out = (spi.cmd & 7) == 1 ? 0 : reg[spi.cmd & 7]; else { reg[spi.cmd & 7] = v; if ((spi.cmd & 7) == 0 && v & 0x40) { arm9.halted = 2; say("the program switched the console off"); } } break; }
	case 1: if (!spi.n) { spi.cmd = v; spi.at = 0; if (v == 6) flash_may = 1; else if (v == 4) flash_may = 0; }
		else if (spi.cmd == 2 || spi.cmd == 10 || spi.cmd == 0xDB || spi.cmd == 0xD8) {
			if (spi.n < 4) spi.at = spi.at << 8 | v; u32 a = spi.at & 0x3FFFF; if (spi.n == 3 && flash_may && spi.cmd > 10 && a >= 0x3F000) { if (spi.cmd == 0xD8) memset(flash, 0xFF, sizeof flash); else memset(flash + (a & 0xF00), 0xFF, 256); }
			if (spi.n >= 4 && spi.cmd < 11) { if (flash_may && a >= 0x3F000) { u8 *p = flash + (a & 0xFFF); *p = spi.cmd == 2 ? *p & v : v; } spi.at = (spi.at & ~255u) | ((spi.at + 1) & 255); }
			if (!(spi_ctl & 0x800)) flash_may = 0;
		} else if (spi.cmd == 3) { if (spi.n < 4) spi.at = spi.at << 8 | v; else spi_out = firmware(spi.at++); } else if (spi.cmd == 5) spi_out = flash_may * 2; else if (spi.cmd == 0x9F) { static const u8 id[3] = { 0x20, 0x40, 0x12 }; spi_out = id[(spi.n - 1) % 3]; } break;
	case 2:
		if (v & 0x80) { spi.cmd = v; u32 x; switch (v >> 4 & 7) { case 1: x = pad.touch ? pad.y * 16 + 8 : 0xFFF; break; case 5: x = pad.touch ? pad.x * 16 + 8 : 0; break; case 3: x = pad.touch ? 0x3C0 : 0; break; case 4: x = pad.touch ? 0x480 : 0xFFF; break; case 6: x = 0x800; break; default: x = 0; }
			spi_out = spi.v & 0xFF; spi.v = x << 3; spi_out = spi.n ? spi_out : 0; spi.n = 0x1000; u16 w = spi.v; (void)w; }
		else { spi_out = spi.v >> 8; spi.v <<= 8; }
		break;
	}
	spi.n++; if (!(spi_ctl & 0x800)) spi.n = 0; if (spi_ctl & 0x4000) irq(&arm7, I_SPI);
}

/* ---- the clock: one bit after another */
static struct { u8 pins, cmd, n, bit, v, at, out[8], stat1, stat2; } rtc;
static u8 bcd(int v) { return v / 10 << 4 | v % 10; }
static void rtc_write(u8 v) {
	u8 was = rtc.pins; rtc.pins = v; int cs = v >> 2 & 1, clk = v >> 1 & 1;
	if (!cs) { rtc.n = rtc.bit = rtc.at = 0; rtc.v = 0; return; } if (!(was & 4)) { rtc.n = rtc.bit = rtc.at = 0; rtc.v = 0; return; }
	if (v & 0x10) {                                 /* to the clock, taken when the line goes up */
		if (clk && !(was & 2)) { rtc.v |= (v & 1) << rtc.bit; if (++rtc.bit == 8) {
			if (!rtc.n) { u8 c = rtc.v; if ((c & 0xF0) != 0x60) { u8 r = 0; for (int i = 0; i < 8; i++) r |= (c >> i & 1) << (7 - i); c = r; } rtc.cmd = c; rtc.at = 0;
				int t[7]; clock_get(t); int h = t[4]; u8 hb = bcd(h) | (h >= 12 ? 0x40 : 0); memset(rtc.out, 0, 8);
				switch (c >> 1 & 7) { case 0: rtc.out[0] = rtc.stat1; break; case 4: rtc.out[0] = rtc.stat2; break; case 1: rtc.out[0] = rtc.stat1; break; case 2: for (int i = 0; i < 7; i++) rtc.out[i] = i == 4 ? hb : i == 3 ? t[3] : bcd(t[i]); break; case 6: case 3: rtc.out[0] = hb; rtc.out[1] = bcd(t[5]); rtc.out[2] = bcd(t[6]); if ((c >> 1 & 7) == 6) break; break; }
				if ((c & 0x0F) >> 1 == 1) rtc.out[0] = rtc.stat2; }
			else if (rtc.n == 1 && !(rtc.cmd & 1)) { if ((rtc.cmd >> 1 & 7) == 0) rtc.stat1 = rtc.v & 0x0E; else if ((rtc.cmd >> 1 & 7) == 1) rtc.stat2 = rtc.v; }
			rtc.n++; rtc.bit = 0; rtc.v = 0; } }
	} else if (!clk && was & 2) { u8 b = rtc.at < 64 ? rtc.out[rtc.at >> 3] >> (rtc.at & 7) & 1 : 0; rtc.at++; rtc.pins = (v & ~1) | b; }
	else rtc.pins = (v & ~1) | (was & 1);
}

/* ---- division and roots */
static int div_old = 1, sqrt_old = 1;
static void divide(void) {
	div_old = 0; int m = IO9(0x280) & 3; s64 n = m ? *(s64 *)(io9 + 0x290) : (s64)(s32)IO9L(0x290), d = m == 2 ? *(s64 *)(io9 + 0x298) : (s64)(s32)IO9L(0x298), q, r;
	if (*(u64 *)(io9 + 0x298)) io9[0x281] &= ~0x40; else io9[0x281] |= 0x40;
	if (!d) { q = n < 0 ? 1 : -1; r = n; if (!m) q ^= 0xFFFFFFFF00000000ull; } else if (d == -1) { q = -(u64)n; r = 0; if (!m && n == -0x80000000LL) q = 0x80000000LL; }
	else if (n == (s32)n && d == (s32)d) { q = (s32)n / (s32)d; r = (s32)n % (s32)d; } else { q = n / d; r = n % d; }
	*(s64 *)(io9 + 0x2A0) = q; *(s64 *)(io9 + 0x2A8) = r;
}
u32 root64(u64 v) { u64 r = 0, b = 1ull << 62; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (u32)r; }
static void root(void) { sqrt_old = 0; IO9L(0x2B4) = IO9(0x2B0) & 1 ? root64(*(u64 *)(io9 + 0x2B8)) : root64(IO9L(0x2B8)); }

/* ---- devices */
u64 now(Cpu *c) { return now_base + (USED(c) >> c->nine); }
static u16 dispstat[2]; extern int hblank; int line_late(Cpu *c);
static u16 stat_get(int k) { int l = dispstat[k] >> 8 | (dispstat[k] & 0x80) << 1; return (dispstat[k] & 0xFFB8) | (line >= 192 && line < 262) | (hblank | line_late(k ? &arm7 : &arm9)) << 1 | (line == l) << 2; }
int stat_wants(int k, int bit) { return dispstat[k] >> (3 + bit) & 1; }
int line_matters(void) { return (dispstat[0] | dispstat[1]) & 16 || dma_lines(); }
int stat_line(int k) { return dispstat[k] >> 8 | (dispstat[k] & 0x80) << 1; }
static u32 io_read9(u32 a) {                        /* 16 bits */
	Cpu *c = &arm9; u32 o = a & 0xFFFFFF;
	if (o >= 0x320 && o < 0x6A4) { u32 v = gx_read(o & ~3u); return o & 2 ? v >> 16 : v & 0xFFFF; }
	switch (o) {
	case 0x004: return stat_get(0); case 0x006: return line; case 0x130: return ~pad.keys & 0x3FF;
	case 0x180: return ipc_sync[0] | ipc_sync[1] >> 8; case 0x184: return fifo_get(0);
	case 0x208: return c->ime; case 0x210: return c->ie; case 0x212: return c->ie >> 16; case 0x214: return c->iff; case 0x216: return c->iff >> 16;
	case 0x100: case 0x104: case 0x108: case 0x10C: return timer_count(&tm[0][o >> 2 & 3], now(c)) & 0xFFFF;
	case 0x102: case 0x106: case 0x10A: case 0x10E: return tm[0][o >> 2 & 3].ctl;
	case 0x280: case 0x2A0: case 0x2A2: case 0x2A4: case 0x2A6: case 0x2A8: case 0x2AA: case 0x2AC: case 0x2AE: if (div_old) divide(); break;
	case 0x2B4: case 0x2B6: if (sqrt_old) root(); break;
	case 0x300: return 1;
	}
	return o < sizeof io9 ? IO9(o) : 0;
}
static u32 io_read7(u32 a) {
	Cpu *c = &arm7; u32 o = a & 0xFFFFFF; if (o >= 0x800000) return 0;
	if (o >= 0x400 && o < 0x520) { u32 v = sound_read(o & ~3u); return o & 2 ? v >> 16 : v & 0xFFFF; }
	switch (o) {
	case 0x004: return stat_get(1); case 0x006: return line; case 0x130: return ~pad.keys & 0x3FF; case 0x136: return 0x3C | (~pad.keys >> 10 & 3) | (pad.touch ? 0 : 0x40);
	case 0x138: return rtc.pins; case 0x180: return ipc_sync[1] | ipc_sync[0] >> 8; case 0x184: return fifo_get(1);
	case 0x1C0: return spi_ctl & ~0x80; case 0x1C2: return spi_out;
	case 0x208: return c->ime; case 0x210: return c->ie; case 0x212: return c->ie >> 16; case 0x214: return c->iff; case 0x216: return c->iff >> 16;
	case 0x100: case 0x104: case 0x108: case 0x10C: return timer_count(&tm[1][o >> 2 & 3], now(c)) & 0xFFFF;
	case 0x102: case 0x106: case 0x10A: case 0x10E: return tm[1][o >> 2 & 3].ctl;
	case 0x204: return IO9(0x204); case 0x240: return io7[0x240] | wramcnt << 8; case 0x300: return 1;
	}
	return o < sizeof io7 ? R16(io7 + o) : 0;
}
static void io_write9(u32 o, u16 v) {
	Cpu *c = &arm9; if (o >= sizeof io9) return;
	if (o >= 0x0B0 && o < 0x0E0) { IO9(o) = v; if ((o - 0xB0) % 12 == 10) dma_set(0, (o - 0xB0) / 12); return; }
	switch (o) {
	case 0x004: dispstat[0] = v & 0xFFB8; return; case 0x006: return;
	case 0x100: case 0x104: case 0x108: case 0x10C: tm[0][o >> 2 & 3].reload = v; return;
	case 0x102: case 0x106: case 0x10A: case 0x10E: timer_ctl(0, o >> 2 & 3, v, now(c)); return;
	case 0x180: sync_set(0, v); return; case 0x184: fifo_set(0, v); return;
	case 0x1A0: IO9(o) = v & 0xFF7F; if (!(v & 0x8000)) bak_end(); return; case 0x1A2: bak_write(IO9(0x1A0), v); IO9(o) = bak_out; return; case 0x1A4: IO9(o) = v; return; case 0x1A6: IO9(o) = v; if (v & 0x8000) card_go(0); return;
	case 0x208: c->ime = v & 1; irq_check(c); return; case 0x210: c->ie = (c->ie & 0xFFFF0000) | v; irq_check(c); return; case 0x212: c->ie = (c->ie & 0xFFFF) | v << 16; irq_check(c); return;
	case 0x214: c->iff &= ~(u32)v; gx_irq(); return; case 0x216: c->iff &= ~((u32)v << 16); gx_irq(); return;
	case 0x240: case 0x242: case 0x244: case 0x246: case 0x248: {
		static const s8 b[10] = { 0, 1, 2, 3, 4, 5, 6, -1, 7, 8 }; for (int i = 0; i < 2; i++) { int k = b[o - 0x240 + i]; u8 x = v >> (i * 8); if (k >= 0) v_cnt[k] = x; else if (wramcnt != (x & 3)) { wramcnt = x & 3; wram_map(); } } IO9(o) = v; vram_map(); return; }
	case 0x304: IO9(o) = v; return;
	}
	if ((o & 0xEFF) >= 0x28 && (o & 0xEFF) < 0x40 && o & 8 && (o < 0x40 || o >= 0x1000)) { extern u8 ref_written[2]; ref_written[o >> 12] |= 1 << ((o >> 4 & 1) * 2 + (o >> 2 & 1)); }
	if (o >= 0x280 && o < 0x2A0) div_old = 1; else if (o >= 0x2B0 && o < 0x2C0) sqrt_old = 1; else if (o >= 0x2A0 && o < 0x2B8) return;
	if ((o & 0xEFFF) < 0x70) { extern u8 gpu_written[2]; gpu_written[o >> 12] = 1; }
	IO9(o) = v;
}
static void io_write7(u32 o, u16 v) {
	Cpu *c = &arm7; if (o >= sizeof io7) return;
	if (o >= 0x0B0 && o < 0x0E0) { R16(io7 + o) = v; if ((o - 0xB0) % 12 == 10) dma_set(1, (o - 0xB0) / 12); return; }
	switch (o) {
	case 0x004: dispstat[1] = v & 0xFFB8; return; case 0x006: case 0x240: return;
	case 0x100: case 0x104: case 0x108: case 0x10C: tm[1][o >> 2 & 3].reload = v; return;
	case 0x102: case 0x106: case 0x10A: case 0x10E: timer_ctl(1, o >> 2 & 3, v, now(c)); return;
	case 0x138: rtc_write(v); return; case 0x180: sync_set(1, v); return; case 0x184: fifo_set(1, v); return;
	case 0x1A0: R16(io7 + o) = v & 0xFF7F; if (!(v & 0x8000)) bak_end(); return; case 0x1A2: bak_write(R16(io7 + 0x1A0), v); R16(io7 + o) = bak_out; return; case 0x1A4: R16(io7 + o) = v; return; case 0x1A6: R16(io7 + o) = v; if (v & 0x8000) card_go(1); return;
	case 0x1C0: if (!(v & 0x8000)) spi.n = 0; spi_ctl = v; return; case 0x1C2: spi_write(v); return;
	case 0x208: c->ime = v & 1; irq_check(c); return; case 0x210: c->ie = (c->ie & 0xFFFF0000) | v; irq_check(c); return; case 0x212: c->ie = (c->ie & 0xFFFF) | v << 16; irq_check(c); return;
	case 0x214: c->iff &= ~(u32)v; return; case 0x216: c->iff &= ~((u32)v << 16); return;
	case 0x300: if ((v >> 8 & 0xC0) == 0x80) { c->halted = 1; cpu_end_slice(c); irq_check(c); } return;
	}
	R16(io7 + o) = v;
}
/* who asks the same register again and again waits for something, and time goes on faster */
static struct { u32 a, n; s32 left; } poll[2];
static void waits(Cpu *c, u32 a) {
	__typeof__(*poll) *p = &poll[c->nine]; const s32 d = p->left - c->left; if (p->a != a || d < 0 || d > 100) p->n = 0; else if (++p->n > 6 && c->left > 0) c->left -= c->left < 250 ? c->left : 250; p->a = a; p->left = c->left;
}
/* the clock, read over and over with next to nothing between: the same, whatever else is asked each time */
static void clock_asked(Cpu *c) {
	static struct { u32 n; u64 at; } last[2]; __typeof__(*last) *p = &last[c->nine]; const u64 t = now(c), d = t - p->at; if (d > 3000) p->n = 0;
	else if (++p->n > 60 && c->left > 0) { const s32 k = ((s32)d << c->nine) * (p->n > 300 ? 8 : 3); c->left -= c->left < k ? c->left : k; } p->at = now(c);
}
/* while nds.c looks whether a program goes round and round: what it writes must be the same again at the end, and what it asks may not change by itself */
int watching, watch_bad; static struct { u32 a, v; } seen_[48]; static int nseen;
void watch_start(void) { watching = 1; watch_bad = nseen = 0; }
/* 1: all is the same. 2: but for one or two words that count the rounds: *n, *at */
int watch_same(Cpu *c, int *n, u32 *at) {
	watching = *n = 0; for (int i = 0; i < nseen; i++) { const u32 d = rd32(c, seen_[i].a) - seen_[i].v; if (!d) continue; if (d != 1 || *n == 2) { *n = 9; break; } at[(*n)++] = seen_[i].a; }
	if (*n > 2) { watch_start(); return 0; } return *n ? 2 : 1;
}
static void watch_write(Cpu *c, u32 a) {
	if (a >> 24 == 4) { if ((a & 0xFFFFFF) != 0x208) watch_bad = 1; return; } if (a >> 24 > 3) { watch_bad = 1; return; }
	a &= ~3u; for (int i = 0; i < nseen; i++) if (seen_[i].a == a) return; if (nseen == 48) { watch_bad = 1; return; } watching = 0; seen_[nseen].a = a; seen_[nseen++].v = rd32(c, a); watching = 1;
}
static void watch_read(u32 a) { const u32 o = a & 0xFFFFFC; if (o != 0x208 && o != 0x210 && o != 0x214 && o != 0x180 && o != 0x184 && o != 0x130 && o != 0x600) watch_bad = 1; }
/* what it read, to see at one look whether the next round would be the same */
typedef struct { u32 a, v; } Word; static struct Reads { Word w[96]; int n; } reads[2][5]; static int reading;      /* of the loops that were proven, and the one that is looked at */
static u32 peek(Cpu *c, u32 a) { u32 room; if (a >> 24 == 4) return c->nine ? io_read9(a) | io_read9(a + 2) << 16 : io_read7(a) | io_read7(a + 2) << 16; const u8 *p = plain(c, a, &room); return p ? R32(p) : 0; }
static void note(Cpu *c, u32 a) { a &= ~3u; struct Reads *r = &reads[c->nine][4]; for (int i = (r->n > 96 ? 96 : r->n) - 1; i >= 0; i--) if (r->w[i].a == a) return; if (r->n >= 96 || a >> 24 > 4) r->n = 97; else r->w[r->n++].a = a; }
/* All a round touched, in order, and the state before each of its steps: so it is known again at any place of it, not only where it began */
#define LOGS 320
#define STEPS 512
static struct Log { int n, steps; u32 a[LOGS], v[LOGS], h[STEPS]; u16 at[LOGS]; s16 head[64], next[STEPS]; } logs[2][5];      /* by the lowest bits of the sum: where to look */
static void note_log(Cpu *c, u32 a, int write) { struct Log *l = &logs[c->nine][4]; if (l->n < LOGS) l->a[l->n] = (a & ~3u) | write, l->at[l->n] = l->steps - 1, l->v[l->n] = write ? 0 : peek(c, a & ~3u); l->n++; }
void watch_mark(Cpu *c, u32 h) { struct Log *l = &logs[c->nine][4]; if (l->steps < STEPS) l->h[l->steps] = h; l->steps++; }
/* Is it at a place of this round, and will all it reads from here on be what it was? What others see must be as it is at the beginning: it may not sleep with a lock in its hand */
int watch_full(Cpu *c, int k) { const struct Log *l = &logs[c->nine][k]; return l->n > LOGS || l->steps > STEPS; }
int watch_known(Cpu *c, int k, u32 h, u32 sp, const u32 *but, int n) {
	const struct Log *l = &logs[c->nine][k]; const u32 b0 = n > 0 ? but[0] & ~3u : 1, b1 = n > 1 ? but[1] & ~3u : 1;      /* those count the rounds */
	for (int i = l->head[h & 63]; i >= 0; i = l->next[i]) if (l->h[i] == h) {
		int from = 0, ok = 1; while (from < l->n && l->at[from] < i) from++;
		for (int q = 0; q < l->n && ok; q++) { const int j = from + q < l->n ? from + q : from + q - l->n; const u32 a = l->a[j] & ~3u; if (a == b0 || a == b1) continue; if (l->a[j] & 1) { if (a - sp + 0x400 >= 0x800 && peek(c, a) != l->v[j]) ok = 0; continue; }
			if (peek(c, a) == l->v[j]) continue; ok = 0; for (int z = 0; z < q && !ok; z++) { const int y = from + z < l->n ? from + z : from + z - l->n; if (l->a[y] == (a | 1)) ok = 1; } }
		if (ok) return 1; }
	return 0;
}
void watch_reads(Cpu *c, int on) { reading = on; if (on) reads[c->nine][4].n = logs[c->nine][4].n = logs[c->nine][4].steps = 0; }
void watch_keep(Cpu *c, int k) { struct Log *l = &logs[c->nine][k]; *l = logs[c->nine][4]; memset(l->head, -1, sizeof l->head); for (int i = (l->steps < STEPS ? l->steps : STEPS) - 1; i >= 0; i--) { s16 *t = &l->head[l->h[i] & 63]; l->next[i] = *t; *t = i; } if (l->n <= LOGS) for (int i = 0; i < l->n; i++) if (l->a[i] & 1) l->v[i] = peek(c, l->a[i] & ~3u); struct Reads *r = &reads[c->nine][k]; *r = reads[c->nine][4]; if (r->n < 97) for (int i = 0; i < r->n; i++) r->w[i].v = peek(c, r->w[i].a); }
int watch_still(Cpu *c, int k, const u32 *but, int n) { const struct Reads *r = &reads[c->nine][k]; if (r->n >= 97) return 0; for (int i = 0; i < r->n; i++) if (peek(c, r->w[i].a) != r->w[i].v) { int q = 0; while (q < n && (but[q] & ~3u) != r->w[i].a) q++; if (q == n) return 0; } return 1; }
/* for quiet.c: words that stay where they are, and registers of devices that can be asked without doing anything */
u32 *quiet_at(Cpu *c, u32 a) { u32 room; u32 *p = (u32 *)plain(c, a, &room); return a >> 24 == 6 || a >> 24 == 0xFF || (a >> 24 == 3 && a - c->dtcm >= c->dtcm_size) ? NULL : p; }
u32 quiet_io(Cpu *c, u32 a) { u32 v = peek(c, a); return (a & 0xFFFFFF) == 4 ? v & 0xFFFF : v; }
static u32 io_read(Cpu *c, u32 a, int size) {
	stats.io++; const u32 o = a & 0xFFFFFF; if (o == 0x208) { poll[c->nine].a = 0; return c->ime; }
	if (c->nine && size == 2) { if (o == 0x1A4) { poll[1].a = 0; return R32(io9 + 0x1A4); } if (o == 0x100010) return card_data(0); if (o == 0x600) { waits(c, a); return gx_read(0x600); } if (o >= 0x604 && o < 0x6A4) { poll[1].a = 0; return gx_read(o & ~3u); } }
	if (o == 0x100) clock_asked(c);
	if (o == 4 || o == 6 || o == 0x130 || o == 0x180 || o == 0x184 || (o & ~3u) == 0x600) waits(c, a); else poll[c->nine].a = 0;
	if ((a & 0xFFFFFF) >= 0x100000 && (a & 0xFFFFFF) < 0x100014) { if (size < 2) return 0; return (a & 0x1F) == 0x10 ? card_data(!c->nine) : (a & 0x1F) == 0 ? fifo_recv(!c->nine) : 0; }
	u32 v = c->nine ? io_read9(a & ~1u) : io_read7(a & ~1u);
	if (size == 2) return v | (c->nine ? io_read9((a & ~3u) + 2) : io_read7((a & ~3u) + 2)) << 16;
	return size ? v : v >> (a & 1) * 8 & 255;
}
static void io_write(Cpu *c, u32 a, u32 v, int size) {
	u32 o = a & 0xFFFFFF; stats.io++; poll[c->nine].a = 0; if (o == 0x208) { c->ime = v & 1; if (v & 1) irq_check(c); return; }
	if (!c->nine && o >= 0x400 && o < 0x520) { sound_write(o, v, size); return; } if (!c->nine && o >= 0x800000) return;
	if (c->nine && o >= 0x320 && o < 0x6A4) {
		if (size == 2) { gx_write(o, v); if (o == 0x600) gx_irq(); return; }
		if (o == 0x602 && size == 1) { gx_write(0x600, (gx_read(0x600) & 0x8000 & 0) | v << 16); gx_irq(); return; }
		static u8 part[0x400]; u32 p = o - 0x320; if (size) R16(part + (p & ~1u)) = v; else part[p] = v;
		if (o < 0x400 || o == 0x604 || o == 0x610) { gx_write(o & ~3u, R32(part + (p & ~3u))); return; }
		if (o >= 0x600 && o < 0x604) { gx_write(0x600, R32(part + 0x2E0)); return; }
		return;
	}
	if (size == 2) {
		if (o == 0x188) { fifo_send(!c->nine, v); return; }
		if (o >= 0x100000) return;
		if (o == 0x208 || o == 0x214) { if (o == 0x208) { c->ime = v & 1; irq_check(c); } else { c->iff &= ~v; if (c->nine) gx_irq(); } return; }
		if (c->nine) { io_write9(o, v); io_write9(o + 2, v >> 16); } else { io_write7(o, v); io_write7(o + 2, v >> 16); }
		return;
	}
	if (size == 1) { if (c->nine) io_write9(o, v); else io_write7(o, v); return; }
	if (!c->nine) {
		if (o == 0x301) { io_write7(0x300, v << 8); return; } if (o == 0x300) return; if (o == 0x138) { rtc_write(v); return; } if (o == 0x1C2) { spi_write(v); return; }
		if (o >= sizeof io7) return; if (o >= 0x1A8 && o < 0x1B0) { io7[o] = v; return; } u16 w; if (o >= 0x208 && o < 0x218 && (o & ~3u) == 0x214) w = 0; else w = io_read7(o & ~1u); w = o & 1 ? (w & 0xFF) | v << 8 : (w & 0xFF00) | (v & 255); io_write7(o & ~1u, w); return;
	}
	if (o >= 0x240 && o < 0x24A) { static const s8 b[10] = { 0, 1, 2, 3, 4, 5, 6, -1, 7, 8 }; int k = b[o - 0x240]; io9[o] = v; if (k >= 0) { v_cnt[k] = v; vram_map(); } else if (wramcnt != (v & 3)) { wramcnt = v & 3; wram_map(); } return; }
	if (o >= sizeof io9) return; if (o >= 0x1A8 && o < 0x1B0) { io9[o] = v; return; } u16 w; if ((o & ~3u) == 0x214) w = 0; else if (o < 0x70 && o > 7) w = IO9(o & ~1u); else if (o >= 0x1000) w = IO9(o & ~1u); else w = io_read9(o & ~1u);
	w = o & 1 ? (w & 0xFF) | v << 8 : (w & 0xFF00) | (v & 255); io_write9(o & ~1u, w);
}
u32 mem_read(Cpu *c, u32 a, int size) {
	if (watching) { if (watching == 2) { if (a != c->r[15]) quiet_touch(c, a, 0, 0, size); } else if (reading && a != c->r[15]) note(c, a), note_log(c, a, 0); }
	if (a >> 24 == 4) { if (watching == 1) watch_read(a); return io_read(c, a, size); }
	if (a >> 24 == 6) { const u8 *p = vram_at(c, a); return !p ? 0 : size == 2 ? R32(p) : size ? R16(p) : *p; }
#if defined CHECKSUMS && defined JIT
	if (a >= 0xFFFF0000) return 0;                  /* the SH-4 has registers there, and says nothing */
#endif
	u32 room; u8 *p = plain(c, a, &room);
	if (!p) switch (a >> 24) {
		case 4: return io_read(c, a, size);
		case 5: if (!c->nine) return 0; p = palette + (a & 0x7FF); break; case 7: if (!c->nine) return 0; p = oam + (a & 0x7FF); break;
		case 8: case 9: case 10: return size == 2 ? 0xFFFFFFFF : size ? 0xFFFF : 0xFF;
		default: return 0; }
	return size == 2 ? R32(p) : size ? R16(p) : *p;
}
void mem_write(Cpu *c, u32 a, u32 v, int size) {
	if (size == 2 && a - 0x4000400 < 0x200 && c->nine && !watching) { stats.io++; poll[1].a = 0; gx_write(a & 0xFFFFFF, v); return; }
	if (watching == 2) quiet_touch(c, a, 1, v, size); else if (watching) { watch_write(c, a); if (reading) note_log(c, a, 1); }
	if (a >> 24 == 4) { io_write(c, a, v, size); return; }
	if (a >> 24 == 6) { u8 *p = vram_at(c, a); if (!p || (!size && c->nine)) return; vram_gen[(p - vram) >> 10] = vram_time; if (size == 2) R32(p) = v; else if (size) R16(p) = v; else *p = v; return; }
	u32 room; u8 *p = plain(c, a, &room);
	if (!p) switch (a >> 24) {
		case 4: io_write(c, a, v, size); return;
		case 5: if (!c->nine || !size) return; p = palette + (a & 0x7FF); palette_gen++; break; case 7: if (!c->nine || !size) return; p = oam + (a & 0x7FF); oam_gen++; break;
		default: return; }
	else if (a >> 24 == 6) { if (!size && c->nine) return; vram_gen[(p - vram) >> 10] = vram_time; }
	else if (a >> 24 == 0xFF || (!c->nine && !(a >> 24))) return;
	if (size == 2) R32(p) = v; else if (size) R16(p) = v; else *p = v;
}
void mem_reset(void) {
	quiet_reset();
	memset(io9, 0, sizeof io9); memset(io7, 0, sizeof io7); memset(tm, 0, sizeof tm); memset(dma, 0, sizeof dma); memset(fifo, 0, sizeof fifo); memset(vram, 0, sizeof vram); memset(palette, 0, sizeof palette); memset(oam, 0, sizeof oam); memset(v_cnt, 0, sizeof v_cnt);
	wramcnt = 3; wram_map(); vram_map(); settings_make(); IO9(0x304) = 0x820F; IO9(0x1A0) = 0; IO9(0x204) = 0xE880; rtc.stat1 = 2;
	static const u32 b9[] = { [6] = 0xEA000002, [10] = 0xE92D500F, 0xEE190F11, 0xE1A00620, 0xE1A00600, 0xE2800901, 0xE28FE000, 0xE510F004, 0xE8BD500F, 0xE25EF004 };
	static const u32 b7[] = { [6] = 0xEA000002, [10] = 0xE92D500F, 0xE3A00301, 0xE28FE000, 0xE510F004, 0xE8BD500F, 0xE25EF004 };
	for (int i = 0; i < 64; i++) R32(bios9 + i * 4) = R32(bios7 + i * 4) = 0xEAFFFFFE; memcpy(bios9 + 0x28, b9 + 10, sizeof b9 - 40); memcpy(bios7 + 0x28, b7 + 10, sizeof b7 - 40); R32(bios9 + 0x18) = b9[6]; R32(bios7 + 0x18) = b7[6];
}
void settings_to(u8 *p) { memcpy(p, settings, 0x70); }
/* ldm and stm that went to devices before: mostly matrices on their way to the geometry engine and back */
void arm_many(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r; const int rn = op >> 16 & 15; u32 a = r[rn], l = op & 0xFFFF, n = 0; for (u32 k = l; k; k &= k - 1) n++; const int load = op >> 20 & 1;
	if (!c->nine || watching || (op & 0x1C00000) != 0x800000 || a & 3 || (load ? a < 0x4000640 || a + n * 4 > 0x4000680 || l >> rn & 1 : a < 0x4000400 || a + n * 4 > 0x4000440)) { arm_one(c, op, pc); return; }
	c->ops++; stats.io += n; poll[1].a = 0; if (op & 0x200000) r[rn] = a + n * 4;
	if (load) { for (; l; l >>= 1, r++) if (l & 1) *r = gx_read(a & 0xFFF), a += 4; return; }
	u32 w[16], *q = w; if (op & 0x200000) r[rn] = a; for (const u32 *s = r; l; l >>= 1, s++) if (l & 1) *q++ = *s; if (op & 0x200000) r[rn] = a + n * 4; gx_fifo(w, n);
}
/* many words for the geometry engine at once, for hle.c */
void gx_send(const u32 *p, u32 n) { stats.io += n; poll[1].a = 0; gx_fifo(p, n); }
/* a loop that fetches a page word by word, for hle.c: how many words it took; it ends when all are there */
int card_page(Cpu *c, u32 to, u32 at, u32 most) {
	int n = 0; while (card.left && R32(io9 + 0x1A4) >> 23 & 1) {
		if (card.left > 4 && at < most && to >> 24 == 2 && card_from == (card.at & ~511u) && (card.kind == 0xB7 || !card.kind)) {      /* many at once, but for the last one */
			u32 room, k = card.left / 4 - 1; u8 *p = plain(c, to + at * 4, &room); const u32 f = card.at >> 2 & 127; if (k > 128 - f) k = 128 - f; if (k > most - at) k = most - at; if (k > room / 4) k = room / 4;
			if (p && k) { memcpy(p, card_buf + f, k * 4); n += k; at += k; card.left -= k * 4; card.at = (card.at & ~0xFFFu) | ((card.at + k * 4) & 0xFFF); continue; } }
		const u32 v = card_data(0); n++; if (at < most) { u32 room; u32 *p = (u32 *)plain(c, to + at * 4, &room); if (p && to >> 24 == 2) *p = v; else mem_write(c, to + at * 4, v, 2); at++; } }
	stats.io += n * 2; poll[1].a = 0; return n;
}
/* ---- accesses of translated programs to what is not plain memory (jit.c). First what each interrupt asks for: that way is a short one */
#define DEV(a) const u32 o = (a) - 0x04000000; if (o - 0x1C0 < 0x58 && !watching)
u32 s_r8(u32 a, Cpu *c) { return (s8)mem_read(c, a - c->bias, 0); }
u32 s_r16(u32 a, Cpu *c) {
	a = (a - c->bias) & ~1u; DEV(a) { u32 v; switch (o) { case 0x208: v = c->ime; break; case 0x210: v = c->ie; break; case 0x214: v = c->iff; break; case 0x1C0: if (c->nine) goto no; v = spi_ctl & ~0x80; break; case 0x1C2: if (c->nine) goto no; v = spi_out; break; default: goto no; } stats.io++; poll[c->nine].a = 0; return (s16)v; }
no:	return (s16)mem_read(c, a, 1);
}
u32 s_r32(u32 a, Cpu *c) {
	a -= c->bias; DEV(a) { u32 v; switch (o) { case 0x208: v = c->ime; break; case 0x210: v = c->ie; break; case 0x214: v = c->iff; break; default: goto no; } stats.io++; poll[c->nine].a = 0; return v; }
no:;	const u32 v = mem_read(c, a & ~3u, 2); const int n = (a & 3) * 8; return n ? v >> n | v << (32 - n) : v;
}
void s_w8(u32 a, Cpu *c, u32 v) { mem_write(c, a - c->bias, v & 255, 0); }
void s_w16(u32 a, Cpu *c, u32 v) {
	a = (a - c->bias) & ~1u; v &= 0xFFFF; DEV(a) { if (o == 0x208) c->ime = v & 1, irq_check(c); else if (c->nine) goto no; else if (o == 0x1C0) { if (!(v & 0x8000)) spi.n = 0; spi_ctl = v; } else if (o == 0x1C2) spi_write(v); else goto no; stats.io++; poll[c->nine].a = 0; return; }
no:	mem_write(c, a, v, 1);
}
void s_w32(u32 a, Cpu *c, u32 v) {
	a = (a - c->bias) & ~3u; DEV(a) { if (o == 0x208) c->ime = v & 1, irq_check(c); else if (o == 0x210) c->ie = v, irq_check(c); else if (o == 0x214 && !c->nine) c->iff &= ~v; else goto no; stats.io++; poll[c->nine].a = 0; return; }
no:	mem_write(c, a, v, 2);
}
