/* What lies between the processors: time, interrupts, timers, DMA, and the registers of the devices.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "ps2.h"
u32 frames, intc_stat, intc_mask, dmac_stat; int machine_over, slice = 4096, talk; u64 due; struct Stats stats;
static u64 vblank_at; static int vblank_on;

/* ---- interrupts are only noted here; kernel_interrupts() calls the handlers */
void intc_raise(int n) { intc_stat |= 1u << n; if (intc_mask & 1u << n) cpu.left = 0; }
void dmac_raise(int n) { dmac_stat |= 1u << n; if (dmac_stat >> 16 & 1u << n) cpu.left = 0; }

/* ---- timers */
static struct { u32 mode, comp, hold, held; u64 from, told, overs; } tim[4];       /* from: when it was 0 */
static u32 per(int t) { static const u32 k[4] = { 2, 32, 512, (u32)(FRAME_CYCLES / 262) }; return k[tim[t].mode & 3]; }
static u64 ticks(int t) { return tim[t].mode & 128 ? (now() - tim[t].from) / per(t) : tim[t].held; }
static u32 tim_read(u32 a) {
	int t = a >> 11 & 3;
	switch (a & 0x7F0) {
	case 0: { u64 n = ticks(t); if (tim[t].mode & 64 && tim[t].comp) return n % tim[t].comp; return n & 0xFFFF; }
	case 0x10: return tim[t].mode;
	case 0x20: return tim[t].comp;
	}
	return tim[t].hold;
}
static u64 tim_due(int t) {                         /* when it has to interrupt */
	if (!(tim[t].mode & 128) || !(tim[t].mode & 0x300)) return ~0ull;
	u64 best = ~0ull, n = tim[t].told, k = per(t);  /* told: up to this tick everything was reported */
	if (tim[t].mode & 256) { u64 c = tim[t].comp, step = tim[t].mode & 64 ? (c ? c : 65536) : 65536; u64 x = n < c ? c : c + ((n - c) / step + 1) * step; best = tim[t].from + x * k; }
	if (tim[t].mode & 512 && !(tim[t].mode & 64)) { u64 x = (n / 65536 + 1) * 65536 * k + tim[t].from; if (x < best) best = x; }
	return best;
}
static void tim_look(int t) {
	u64 d = tim_due(t); if (d == ~0ull || now() < d) return;
	u64 n = ticks(t), o = tim[t].told; u32 c = tim[t].comp; tim[t].told = n; (void)o;
	int over = tim[t].mode & 512 && n / 65536 != o / 65536 && !(tim[t].mode & 64), same = tim[t].mode & 256 && (!over || (n & 0xFFFF) >= c);
	u32 had = tim[t].mode & 0xC00; if (same) tim[t].mode |= 1024; if (over) tim[t].mode |= 2048;
	if (had != (tim[t].mode & 0xC00)) intc_raise(INTC_T0 + t);
}
static void soon(void) { cpu.left = 0; }
static void tim_write(u32 a, u32 v) {
	int t = a >> 11 & 3; tim_look(t); u32 n = (u32)tim_read(a & ~0x7F0u); u64 part = tim[t].mode & 128 ? (now() - tim[t].from) % per(t) : 0;
	switch (a & 0x7F0) {
	case 0: n = v & 0xFFFF; break;
	case 0x10: tim[t].mode = (v & 0x3FF) | (tim[t].mode & 0xC00 & ~v); break;
	case 0x20: tim[t].comp = v & 0xFFFF; break;
	default: tim[t].hold = v & 0xFFFF; return;
	}
	tim[t].held = n; tim[t].from = now() - (u64)n * per(t) - ((a & 0x7F0) ? part : 0); tim[t].told = n; soon();
}

/* ---- DMA: everything is transferred at once */
static struct Dma { u32 chcr, madr, qwc, tadr, asr[2], sadr; } dma[10];
static u32 d_ctrl, d_sqwc, d_rbsr, d_rbor, d_stadr, d_pcr, d_enable = 0x1201; static int in_dma;
static const u32 dma_at[10] = { 0x8000, 0x9000, 0xA000, 0xB000, 0xB400, 0xC000, 0xC400, 0xC800, 0xD000, 0xD400 };
static int dma_of(u32 a) { a &= 0xFF00; for (int i = 0; i < 10; i++) if (dma_at[i] == a) return i; return -1; }
u8 *mem_dma(u32 a) { u8 *p = a & 0x80000000 ? mem_base + SPR_AT + (a & 0x3FF0) : at(a & 0x7FFFFFF0); return p; }
static void dma_go(int c);
static void give(int c, u32 from, u32 n) {          /* n quadwords to a device */
	if (c == DMAC_TO_SPR) {
		u32 to = dma[c].sadr; const u8 *s = mem_dma(from); if (!s) return;
		while (n) { u32 k = (0x4000 - (to & 0x3FF0)) >> 4; if (k > n) k = n; memcpy(mem_base + SPR_AT + (to & 0x3FF0), s, k * 16); s += k * 16; to += k * 16; n -= k; }
		dma[c].sadr = to & 0x3FFF; return;
	}
	while (n) {                                     /* the scratchpad begins again behind its end */
		u32 k = n; if (from & 0x80000000) { k = (0x4000 - (from & 0x3FF0)) >> 4; if (k > n) k = n; }
		const u32 *s = (const u32 *)mem_dma(from); if (!s) { if (talk) say("DMA %d from %08X", c, from); return; }
		if (c == DMAC_GIF) gif_data(3, s, k); else if (c == DMAC_VIF1) vif_data(1, s, k * 4); else if (c == DMAC_VIF0) vif_data(0, s, k * 4);
		from += k * 16; n -= k;
	}
}
static void take(int c) {                           /* from a device into memory */
	struct Dma *d = &dma[c]; u32 n = d->qwc;
	if (c == DMAC_FROM_SPR) {
		int ring = (d_ctrl >> 2 & 3) >= 2;
		while (n) {
			u32 f = d->sadr & 0x3FF0, k = (0x4000 - f) >> 4, to = d->madr; if (k > n) k = n;
			if (ring) { to = d_rbor | (to & d_rbsr); u32 r = ((d_rbsr | 15) + 1 - (to & d_rbsr)) >> 4; if (k > r) k = r; }
			u8 *p = mem_dma(to); if (p) memcpy(p, mem_base + SPR_AT + f, k * 16);
			d->sadr = (d->sadr + k * 16) & 0x3FFF; d->madr = to + k * 16; if (ring) d->madr = d_rbor | (d->madr & d_rbsr); n -= k;
		}
		d->qwc = 0;
	} else if (c == DMAC_FROM_IPU) { u8 *p = mem_dma(d->madr); u32 k = p ? ipu_out((u32 *)p, n) : n; d->madr += k * 16; d->qwc -= k; }
	else if (c == DMAC_VIF1) { extern u32 gs_read_back(u32 *to, u32 qwords); u8 *p = mem_dma(d->madr); if (p) gs_read_back((u32 *)p, n); d->madr += n * 16; d->qwc = 0; }
	else d->qwc = 0;
}
static void dma_end(int c) { dma[c].chcr &= ~256u; dmac_raise(c); }
static void interleave(int c) {
	u32 skip = d_sqwc & 255, n = d_sqwc >> 16 & 255; struct Dma *d = &dma[c]; if (!n) n = d->qwc;
	while (d->qwc) { u32 k = d->qwc < n ? d->qwc : n, left = d->qwc - k; if (c == DMAC_TO_SPR) { give(c, d->madr, k); d->madr += k * 16; } else { d->qwc = k; take(c); } d->madr += skip * 16; d->qwc = left; }
}
/* The decoder for films takes its data one quadword at a time, when it needs it: programs look how far it has come */
static int ipu_end(const struct Dma *d) { const u32 id = d->chcr >> 28 & 7; return (d->chcr >> 2 & 3) != 1 || id == 0 || id == 7 || (d->chcr & 128 && d->chcr >> 31); }
int dma_to_ipu(u32 *q) {
	struct Dma *d = &dma[DMAC_TO_IPU]; if (!(d->chcr & 256) || !(d_ctrl & 1) || d_enable & 0x10000) return 0;
	for (int guard = 0; !d->qwc && guard < 4096; guard++) {
		if ((d->chcr >> 2 & 3) != 1) { dma_end(DMAC_TO_IPU); return 0; }
		const u32 *t = (const u32 *)mem_dma(d->tadr); if (!t) { dma_end(DMAC_TO_IPU); return 0; } const u32 id = t[0] >> 28 & 7; d->chcr = (d->chcr & 0xFFFF) | (t[0] & 0xFFFF0000); d->qwc = t[0] & 0xFFFF;
		switch (id) { case 0: case 3: case 4: d->madr = t[1]; d->tadr += 16; break; case 2: d->madr = d->tadr + 16; d->tadr = t[1]; break; default: d->madr = d->tadr + 16; if (id != 7) d->tadr = d->madr + d->qwc * 16; }
		if (!d->qwc && ipu_end(d)) { dma_end(DMAC_TO_IPU); return 0; }
	}
	const u32 *s = (const u32 *)mem_dma(d->madr); if (s) memcpy(q, s, 16); d->madr += 16; if (!--d->qwc && ipu_end(d)) dma_end(DMAC_TO_IPU); return 1;
}
static void dma_go(int c) {
	struct Dma *d = &dma[c]; const int mode = d->chcr >> 2 & 3, out = c == DMAC_TO_IPU || c == DMAC_GIF || c == DMAC_TO_SPR || ((c == DMAC_VIF0 || c == DMAC_VIF1) && d->chcr & 1);
	if (!(d_ctrl & 1) || d_enable & 0x10000) return;
	if (c >= DMAC_SIF0 && c <= DMAC_SIF2) return;     /* only the kernel uses them */
	if (c == DMAC_TO_IPU) { if (!d->qwc && mode != 1) dma_end(c); else ipu_wake(); return; }
	if (mode == 2) { interleave(c); dma_end(c); return; }
	if (!out) { take(c); if (!d->qwc) dma_end(c); if (c == DMAC_FROM_SPR && (d_ctrl >> 2 & 3) >= 2) { int r = (d_ctrl >> 2 & 3) == 2 ? DMAC_VIF1 : DMAC_GIF; if (dma[r].chcr & 256 && !in_dma) dma_go(r); } return; }
	if (d->qwc) { give(c, d->madr, d->qwc); d->madr += d->qwc * 16; d->qwc = 0; if (mode == 1) { u32 id = d->chcr >> 28 & 7; if (id == 0 || id == 7 || (d->chcr & 128 && d->chcr >> 31)) { dma_end(c); return; } } }
	if (mode == 1) {
		int ring = ((d_ctrl >> 2 & 3) == 2 && c == DMAC_VIF1) || ((d_ctrl >> 2 & 3) == 3 && c == DMAC_GIF); in_dma++;
		for (int guard = 0; guard < 1000000; guard++) {
			if (ring) { d->tadr = d_rbor | (d->tadr & d_rbsr); if (d->tadr == (d_rbor | (dma[DMAC_FROM_SPR].madr & d_rbsr))) { in_dma--; return; } }
			const u32 *t = (const u32 *)mem_dma(d->tadr); if (!t) { if (talk) say("DMA %d: tag at %08X", c, d->tadr); break; }
			u32 id = t[0] >> 28 & 7, n = t[0] & 0xFFFF, to = t[1], next = d->tadr + 16; int end = 0;
			d->chcr = (d->chcr & 0xFFFF) | (t[0] & 0xFFFF0000);
			switch (id) {
			case 0: d->madr = to; end = 1; break;
			case 1: d->madr = next; next += n * 16; break;
			case 2: d->madr = next; next = to; break;
			case 3: case 4: d->madr = to; break;
			case 5: { u32 s = d->chcr >> 4 & 3; d->madr = next; if (s < 2) { d->asr[s] = next + n * 16; d->chcr = (d->chcr & ~48u) | (s + 1) << 4; } next = to; } break;
			case 6: { u32 s = d->chcr >> 4 & 3; d->madr = next; if (s) { next = d->asr[s - 1]; d->chcr = (d->chcr & ~48u) | (s - 1) << 4; } else end = 1; } break;
			case 7: d->madr = next; next += n * 16; end = 1; break;
			}
			if (d->chcr & 64 && (c == DMAC_VIF0 || c == DMAC_VIF1)) vif_tag(c == DMAC_VIF1, t + 2);
			if (ring && (id == 1 || id == 2 || id == 7)) {      /* the data goes around the end, too */
				u32 a = d_rbor | (d->madr & d_rbsr), left = n; while (left) { u32 k = ((d_rbor + d_rbsr + 16) - a) >> 4; if (k > left) k = left; give(c, a, k); left -= k; a = d_rbor | ((a + k * 16) & d_rbsr); }
			} else if (n) give(c, d->madr, n);
			d->madr += n * 16; d->tadr = next;
			if (end || (d->chcr & 128 && t[0] >> 31)) break;
		}
		in_dma--;
	}
	dma_end(c);
}
u32 dma_read(u32 a) {
	switch (a & 0xFFFF) {
	case 0xE000: return d_ctrl; case 0xE010: return dmac_stat; case 0xE020: return d_pcr; case 0xE030: return d_sqwc; case 0xE040: return d_rbsr; case 0xE050: return d_rbor; case 0xE060: return d_stadr;
	case 0xF520: return d_enable;
	}
	int c = dma_of(a); if (c < 0) return 0;
	switch (a & 0xF0) { case 0: return dma[c].chcr; case 0x10: return dma[c].madr; case 0x20: return dma[c].qwc; case 0x30: return dma[c].tadr; case 0x40: return dma[c].asr[0]; case 0x50: return dma[c].asr[1]; case 0x80: return dma[c].sadr; }
	return 0;
}
void dma_write(u32 a, u32 v) {
	switch (a & 0xFFFF) {
	case 0xE000: { u32 was = d_ctrl; d_ctrl = v; if (v & ~was & 1) for (int i = 0; i < 10; i++) if (dma[i].chcr & 256) dma_go(i); } return;
	case 0xE010: dmac_stat = (dmac_stat & ~(v & 0xFFFF)) ^ (v & 0xFFFF0000); cpu.left = 0; return;
	case 0xE020: d_pcr = v; return; case 0xE030: d_sqwc = v; return; case 0xE040: d_rbsr = v; return; case 0xE050: d_rbor = v; return; case 0xE060: d_stadr = v; return;
	case 0xF590: { u32 was = d_enable; d_enable = v; if (was & ~v & 0x10000) for (int i = 0; i < 10; i++) if (dma[i].chcr & 256) dma_go(i); } return;
	}
	int c = dma_of(a); if (c < 0) return;
	switch (a & 0xF0) {
	case 0: if (dma[c].chcr & 256) { dma[c].chcr = (dma[c].chcr & ~256u) | (v & 256); return; } dma[c].chcr = v; if (v & 256) dma_go(c); return;
	case 0x10: dma[c].madr = v & ~15u; return; case 0x20: dma[c].qwc = v & 0xFFFF; return; case 0x30: dma[c].tadr = v & ~15u; return;
	case 0x40: dma[c].asr[0] = v; return; case 0x50: dma[c].asr[1] = v; return; case 0x80: dma[c].sadr = v & 0x3FF0; return;
	}
}
void dma_reset(void) { memset(dma, 0, sizeof dma); d_ctrl = 1; d_sqwc = d_rbsr = d_rbor = d_stadr = d_pcr = 0; d_enable = 0x1201; dmac_stat = 0; }
/* the decoder for films has new data, or room */
void dma_ipu(void) { static int inside; if (inside) return; inside = 1; if (dma[DMAC_FROM_IPU].chcr & 256) dma_go(DMAC_FROM_IPU); inside = 0; }

/* ---- registers */
static u8 line[256]; static int nline; static u32 mch[2];
static u32 fifo[4];
u32 io_read(u32 a) {
	a &= 0x1FFFFFFF;
	if (a >= 0x12000000 && a < 0x12002000) { extern int polled; polled++; return gs_priv_read(a); }
	if (a < 0x10000000 || a >= 0x10010000) { if (talk && a != 0x1A000006) say("read %08X at %08X", a, cpu.pc); return 0; }
	switch (a >> 12 & 15) {
	case 0: case 1: return tim_read(a);
	case 2: return ipu_read(a);
	case 3: if (a < 0x10003800) return a == 0x10003020 ? 0 : 0; return vif_reg(a >= 0x10003C00, (a & 0x3FF) >> 4);
	case 7: return ipu_read(a);
	case 8: case 9: case 10: case 11: case 12: case 13: case 14: return dma_read(a);
	case 15:
		switch (a) {
		case 0x1000F000: { const u32 r = intc_stat | intc_late; intc_late = 0; intc_polls++; return r; } case 0x1000F010: return intc_mask; case 0x1000F130: return 0;
		case 0x1000F200: return iop_reg(1); case 0x1000F210: return iop_reg(2); case 0x1000F220: return iop_reg(3); case 0x1000F230: return iop_reg(4);
		case 0x1000F430: return mch[0];
		case 0x1000F440: { static int dev; if (!(mch[0] >> 6 & 15)) switch (mch[0] >> 16 & 0xFFF) { case 0x21: { int d = dev++; dev &= 1; (void)d; return 0x1F; } case 0x40: return mch[1] & 0x1F; } return 0; }
		case 0x1000F520: return dma_read(a);
		}
	}
	return 0;
}
void io_write(u32 a, u32 v) {
	a &= 0x1FFFFFFF;
	if (a >= 0x12000000 && a < 0x12002000) {            /* 64 bits; the first access to a device comes from the recompiler in two halves */
		static u32 low, low_at; if (!(a & 4)) { low = v; low_at = a; gs_priv_write(a, v); } else if (a < 0x12001000 && low_at == a - 4) gs_priv_write(a - 4, (u64)v << 32 | low); return;
	}
	if (a < 0x10000000 || a >= 0x10010000) { if (talk) say("write %08X = %08X at %08X", a, v, cpu.pc); return; }
	switch (a >> 12 & 15) {
	case 0: case 1: tim_write(a, v); return;
	case 2: ipu_write(a, v); return;
	case 3: if (a >= 0x10003800) vif_reg_set(a >= 0x10003C00, (a & 0x3FF) >> 4, v); return;
	case 4: case 5: case 6: case 7: fifo[a >> 2 & 3] = v; if ((a & 15) == 12) io_write128(a & ~15u, fifo); return;
	case 8: case 9: case 10: case 11: case 12: case 13: case 14: dma_write(a, v); return;
	case 15:
		switch (a) {
		case 0x1000F000: intc_stat &= ~v; return;
		case 0x1000F010: intc_mask ^= v & 0x7FFF; cpu.left = 0; return;
		case 0x1000F180: if (nline < 255 && (v & 255) != '\r') line[nline++] = v; if ((v & 255) == '\n' || nline == 255) { tty((char *)line, nline); nline = 0; } return;
		case 0x1000F430: mch[0] = v & ~0x80000000u; return; case 0x1000F440: mch[1] = v; return;
		case 0x1000F590: dma_write(a, v); return;
		}
	}
}
u64 io_read64(u32 a) { u32 v = io_read(a); return v | ((a & 0x1FFFFFCF) == 0x10002000 ? (u64)io_read(a + 4) << 32 : 0); }      /* the decoder for films says above its answer whether it is one yet */
void io_write64(u32 a, u64 v) { u32 p = a & 0x1FFFFFFF; if (p >= 0x12000000 && p < 0x12002000) { gs_priv_write(p, v); return; } if (p >= 0x10004000 && p < 0x10008000) { io_write(a, (u32)v); io_write(a + 4, (u32)(v >> 32)); return; } io_write(a, (u32)v); }
void io_write128(u32 a, const u32 *v) {
	switch (a & 0x1FFFF000) {
	case 0x10004000: vif_data(0, v, 4); return; case 0x10005000: vif_data(1, v, 4); return; case 0x10006000: gif_data(3, v, 1); return; case 0x10007000: ipu_data(v, 1); return;
	}
	io_write(a, v[0]);
}

/* ---- time */
int polled;
#ifndef DREAMCAST
static u64 clock_; static s32 given;                /* on a PC an instruction takes a fixed time: every run is the same */
int cycles_each = 4;
u64 now(void) { return clock_ + (u64)(given - cpu.left) * cycles_each; }
static void slice_start(void) { s64 n = due > clock_ ? (due - clock_) / cycles_each + 1 : 1; given = cpu.left = n > slice ? slice : n; }
static void slice_end(void) { clock_ += (s64)(given - cpu.left) * cycles_each; given = cpu.left = 0; }
void idle(u64 until) { if (until > clock_) clock_ = until; }
#else
static void slice_start(void) { cpu.left = slice; }
static void slice_end(void) { }
#endif
void machine_slice(void) { slice_start(); cpu_go(); slice_end(); }
static void next_due(void) {
	due = vblank_at; u64 k = kernel_alarm(); if (k < due) due = k; k = iop_due(); if (k < due) due = k;
	for (int i = 0; i < 4; i++) { k = tim_due(i); if (k < due) due = k; }
}
void machine_events(void) {
	u64 t = now();
	if (t >= vblank_at) {
		if (!vblank_on) {
			vblank_on = 1; vblank_at += FRAME_CYCLES * 22 / 262; frames++; iop_frame(); gs_vblank(1);
			for (int i = 0; i < 2; i++) if (vsync_flag[i]) { if (i) { u64 c = gs_priv_read(0x12001000); M32(vsync_flag[1]) = (u32)c; } else M32(vsync_flag[0]) = 1; vsync_flag[i] = 0; }
			intc_raise(INTC_VBON);
		} else {
			vblank_on = 0; vblank_at += FRAME_CYCLES - FRAME_CYCLES * 22 / 262; if (vblank_at + FRAME_CYCLES * 2 < t) vblank_at = t + FRAME_CYCLES / 2; gs_vblank(0); intc_raise(INTC_VBOFF);
		}
	}
	for (int i = 0; i < 4; i++) tim_look(i);
	kernel_alarms();
	next_due();
}
void machine_frame(void) {
	u32 f = frames;
	while (frames == f && !machine_over) {
		if (!kernel_idle()) { machine_slice(); iop_slice(); } machine_events(); kernel_interrupts(); iop_run();
		if (kernel_idle()) { if (!iop_idle() && !iop_busy()) { gs_waiting(); next_due(); if (now() < due) idle(due); } machine_events(); kernel_interrupts(); iop_run(); }
	}
	if (machine_over == 2) { f = frames; machine_reset(); if (kernel_next()) machine_over = 1; frames = f; }
}
void machine_reset(void) {
	mem_clear(); origin_reset(); memset(&cpu, 0, sizeof cpu); cpu.cop0[C0_PRID] = 0x2E20; cpu.cop0[C0_STATUS] = 0x70010013; memset(tim, 0, sizeof tim);
	frames = intc_stat = intc_mask = 0; machine_over = 0; vsync_flag[0] = vsync_flag[1] = 0; vblank_on = 0; vblank_at = now() + FRAME_CYCLES; due = 0; nline = 0;
	dma_reset(); gs_reset(); vif_reset(); vu_reset(); ipu_reset(); iop_reset(); kernel_reset(); cpu_forget();
}
int machine_boot(const char *elf) {
	u32 entry, g; machine_reset(); if (elf_load(elf, &entry, &g)) return -1;
	char name[96] = "cdrom0:\\"; for (int i = 8, k = 0; i < 90 && elf[k]; i++, k++) { name[i] = elf[k] == '/' ? '\\' : elf[k]; name[i + 1] = 0; }
	kernel_start(entry, g, name, 0, NULL); return 0;
}
