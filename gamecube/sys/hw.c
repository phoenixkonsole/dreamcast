/* The devices of the GameCube except for graphics and the signal processor: interrupts, time, picture output, controllers,
 * disc drive, the serial bus with clock, settings and memory cards, sound output. And the start of a program.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include "gc.h"
#include "gx.h"
struct Pi pi; struct Vi vi; struct Pad pad[4] = { { .there = 1 } }; struct Stats stats;
u8 sram[64]; int sram_dirty; u8 *card[2]; u32 card_size[2]; int card_dirty[2]; u32 gc_time = 820454400;
u64 now; s32 slice; static u64 event[EVENTS]; static u64 nearest;
int (*disc_read)(u32, void *, u32); u32 disc_size;
int cp_linked = 1; void mem_fifo_reset(void);

/* ---- interrupts */
static void look(void) { cpu.wait = (pi.cause & pi.mask) | cpu.dec_set; }
void cpu_soon(void) { now = NOW(); slice = cpu.left = 0; }
void cpu_check(void) { if (pi.cause & pi.mask && cpu.msr & MSR_EE) { cpu_exception(0x500, cpu.pc); } }
void pi_raise(u32 b) { pi.cause |= b; look(); if (pi.cause & pi.mask && cpu.msr & MSR_EE) cpu_soon(); }
void pi_drop(u32 b) { pi.cause &= ~b; look(); }

/* ---- time */
void ev_set(int e, u64 at) { event[e] = at; if (at < now + (u64)(u32)slice * (u32)cpu_cost) cpu_soon(); }
void ev_off(int e) { event[e] = ~0ull; }
u64 by12(u64 t) { t >>= 2; u32 h = t >> 24, q = h / 3; return ((u64)q << 24) + (((h - q * 3) << 24) + ((u32)t & 0xFFFFFF)) / 3; }        /* t / 12: the SH-4 is slow with 64 bits. Right for 2000 hours */
u32 tb_now(void) { return (u32)(by12(NOW()) + cpu.tb_off); }
u32 gc_idles;                                      /* how often the program had nothing to do */
void gc_idle(void) { gc_idles++; if (cpu.left > 0) cpu.left = 0; }

/* ---- picture output. The registers as they are; lines are calculated when somebody asks */
static u16 vr[64]; static u64 field_at; static u32 field; static int line_done;
static u32 per_line(void) { return CLOCK / (vi.pal ? 15625 : 15734); }
static u32 lines_all(void) { return vi.pal ? 625 : 525; }
static u32 line_now(void) { u32 l = (u32)((NOW() - field_at) / per_line()) + 1; return l > lines_all() ? lines_all() : l; }        /* of the whole picture, both halves */
static void vi_irq(void) { int on = 0; for (int i = 0; i < 4; i++) { u32 v = (u32)vr[24 + i * 2] << 16 | vr[25 + i * 2]; if (v >> 31 && v >> 28 & 1) on = 1; } if (on) pi_raise(PI_VI); else pi_drop(PI_VI); }
static u32 vi_xfb(int r) { u32 v = (u32)vr[r] << 16 | vr[r + 1], a = v & 0xFFFFFF; return v >> 28 & 1 ? a << 5 : a; }
static void vi_plan(void) {                         /* the next line where something happens */
	u32 best = lines_all() + 1, half = lines_all() / 2 + 1; for (int i = 0; i < 4; i++) { u32 v = vr[24 + i * 2], l = v & 0x7FF; if (v >> 12 & 1 && (int)l > line_done && l < best) best = l; }
	if (line_done < (int)half && half < best) best = half;
	ev_set(EV_LINE, field_at + (u64)(best - 1) * per_line());
}
static void vi_shown(void) {
	u16 w = vr[36]; vi.xfb = vi_xfb(14); vi.xfb2 = vi_xfb(18); vi.stride = (w & 255) * 32; vi.width = (w >> 8 & 127) * 16; vi.interlaced = !(vr[1] & 4);
	vi.lines = (vr[0] >> 4 & 0x3FF) * 2; if (vi.interlaced) vi.stride /= 2; else if (vr[54] & 1) vi.lines /= 2; vi.black = !(vr[1] & 1) || !vi.lines;
	vi.frames++;
}
static int shown;                                   /* gc_run_frame() may come back */
static void vi_event(void) {
	u32 half = lines_all() / 2 + 1, l = (u32)((now - field_at + per_line() / 2) / per_line()) + 1;
	for (int i = 0; i < 4; i++) { u32 v = vr[24 + i * 2]; if (v >> 12 & 1 && (v & 0x7FF) == l && (int)l > line_done) vr[24 + i * 2] |= 0x8000; }
	if ((int)l > line_done && line_done < (int)half && l >= half) { vi_shown(); shown = 1; }
	line_done = l;
	if (l > lines_all()) { field_at += (u64)lines_all() * per_line(); line_done = 0; field++; vi_shown(); shown = 1; }
	vi_irq(); vi_plan();
}

/* ---- controllers */
static struct { u32 out[4], in[4][2], poll, csr, sr; u32 buf[32]; } si;
static u32 pad_high(int i) { return (u32)(pad[i].buttons | 0x80) << 16 | (u8)(pad[i].x + 128) << 8 | (u8)(pad[i].y + 128); }
static u32 pad_low(int i) { return (u32)(u8)(pad[i].cx + 128) << 24 | (u32)(u8)(pad[i].cy + 128) << 16 | pad[i].l << 8 | pad[i].r; }
static void si_irq(void) { if ((si.csr >> 31 && si.csr >> 30 & 1) || (si.csr >> 28 & 1 && si.csr >> 27 & 1)) pi_raise(PI_SI); else pi_drop(PI_SI); }
static void si_poll(void) {
	for (int i = 0; i < 4; i++) if (si.poll >> (7 - i) & 1) {
		if (pad[i].there) { si.in[i][0] = pad_high(i); si.in[i][1] = pad_low(i); si.sr |= 0x20000000 >> (i * 8); }
		else { si.in[i][0] = 0x80000000; si.in[i][1] = 0; si.sr |= 0x08000000 >> (i * 8); }
	}
	if (si.sr & 0x20202020) si.csr |= 1 << 28; si_irq();
}
static void si_transfer(void) {
	int c = si.csr >> 1 & 3, cmd = si.buf[0] >> 24; si.csr &= ~0x20000001u; si.csr |= 0x80000000;
	if (!pad[c].there) { si.csr |= 0x20000000; si.sr |= 0x08000000 >> (c * 8); }
	else if (cmd == 0 || cmd == 0xFF) si.buf[0] = 0x09000000;
	else { si.buf[0] = pad_high(c); si.buf[1] = cmd == 0x40 ? pad_low(c) : 0x80800000; if (cmd != 0x40) si.buf[0] = 0x00808080; si.buf[2] = 0; }
	si_irq();
}

/* ---- serial bus: three channels with up to three devices. The first has the chip with clock, settings and start program */
typedef struct { u32 csr, mar, len, cr, data; int at; u32 cmd; u8 kind; int card_cmd; u32 card_at; int card_n; u8 status; } Exi; static Exi exi[3];
static u32 uart_n; static char uart[256];
static void exi_irq(void) { int on = 0; for (int i = 0; i < 3; i++) { u32 c = exi[i].csr; if ((c & 3) == 3 || (c & 12) == 12 || (c & 0xC00) == 0xC00) on = 1; } if (on) pi_raise(PI_EXI); else pi_drop(PI_EXI); }
static int exi_device(int c) { int s = exi[c].csr >> 7 & 7; return s == 1 ? 0 : s == 2 ? 1 : s == 4 ? 2 : -1; }
static u8 chip_byte(Exi *e, int write, u8 v) {
	int n = e->at - 4; u32 cmd = e->cmd & 0x7FFFFF00;
	if (cmd == 0x20000000) { u32 t = gc_time + (u32)(NOW() / CLOCK); if (!write && n < 4) return t >> (24 - n * 8); return 0; }
	if (cmd >= 0x20000100 && cmd < 0x20001100) { int at = (e->cmd >> 6 & 63) - 4 + n; at = ((cmd - 0x20000100) >> 6) + n; if (at < 0 || at > 63) return 0; if (write) { sram[at] = v; sram_dirty = 1; } return sram[at]; }
	if (cmd == 0x20010000) { if (write && v) { uart[uart_n++] = v == '\r' ? '\n' : v; if (v == '\r' || v == '\n' || uart_n == sizeof uart) { gc_text(uart, uart_n); uart_n = 0; } } return 0; }
	if (!write && cmd < 0x20000000) return font_rom((e->cmd >> 6) + n);
	return 0;
}
static u8 card_byte(int c, Exi *e, int write, u8 v) {       /* a byte goes one way or the other */
	int n = e->card_n++; u32 size = card_size[c];
	if (n == 0) { e->card_cmd = v; e->card_at = 0; if (v == 0x89) e->status &= ~0x18; return 0xFF; }
	switch (e->card_cmd) {
	case 0x00: return n == 1 ? 0 : n < 6 ? (size >> 17) >> ((5 - n) * 8) & 255 : 0;      /* who it is: its size in Mbit */
	case 0x83: return n >= 1 ? e->status | 0x41 : 0;
	case 0x85: return n == 2 ? 0xC2 : n == 3 ? 0x21 : 0;
	case 0x52: case 0xF1: case 0xF2: {
		static const u8 shift[] = { 0, 17, 9, 7, 0 }; if (n <= 4) { if (n == 4) e->card_at |= v & 127; else e->card_at |= (u32)(n == 2 ? v : v & (n == 1 ? 127 : 3)) << shift[n]; return 0; }
		if (e->card_cmd == 0x52) { int k = n - 9; return k < 0 ? 0 : card[c][(e->card_at + k) & (size - 1)]; }
		if (e->card_cmd == 0xF2 && write) { card[c][(e->card_at & ~127u & (size - 1)) | ((e->card_at + n - 5) & 127)] &= v; card_dirty[c] = 1; }
		return 0;
	}
	}
	return 0;
}
static void card_end(int c, Exi *e) {               /* the card is not selected any more: what it does then */
	if (e->card_n && (e->card_cmd == 0xF1 || e->card_cmd == 0xF2 || e->card_cmd == 0xF4)) {
		if (e->card_cmd == 0xF1 && e->card_n >= 3) { memset(card[c] + (e->card_at & ~8191u & (card_size[c] - 1)), 0xFF, 8192); card_dirty[c] = 1; }
		if (e->card_cmd == 0xF4) { memset(card[c], 0xFF, card_size[c]); card_dirty[c] = 1; }
		e->csr |= 2; exi_irq();
	}
	e->card_n = 0;
}
static u8 exi_byte(int c, int write, u8 v) {
	Exi *e = &exi[c]; int d = exi_device(c); u8 r = 0;
	if (c == 0 && d == 1) { if (e->at < 4) e->cmd = e->cmd << 8 | v; else r = chip_byte(e, e->cmd >> 31, v); e->at++; return r; }
	if (c < 2 && d == 0 && card[c]) return card_byte(c, e, write, v);
	if (d == 0 && sd_blocks && sd_slots >> c & 1) return sd_byte(write, v);
	return c == 2 || d == 0 ? 0xFF : 0;
}
static void exi_go(int c) {
	Exi *e = &exi[c]; int rw = e->cr >> 2 & 3;
	if (e->cr & 2) { u32 n = e->len, a = PHYS(e->mar) & ~31u; for (u32 i = 0; i < n && a + i < RAM_SIZE; i++) if (rw) exi_byte(c, 1, RAM8(a + i)); else RAM8(a + i) = exi_byte(c, 0, 0); if (!rw) gx_flushed(a, n); }
	else { int n = (e->cr >> 4 & 3) + 1; u32 v = e->data, r = 0; for (int i = 0; i < n; i++) r |= (u32)exi_byte(c, rw, v >> (24 - i * 8)) << (24 - i * 8); if (rw != 1) e->data = r; }
	e->cr &= ~1u; e->csr |= 8; exi_irq();
}

/* ---- disc drive */
static struct { u32 sr, cvr, cmd[3], mar, len, cr, imm, error; } di;
static void di_irq(void) { if ((di.sr & 4 && di.sr & 2) || (di.sr & 16 && di.sr & 8) || (di.sr & 64 && di.sr & 32) || (di.cvr & 4 && di.cvr & 2)) pi_raise(PI_DI); else pi_drop(PI_DI); }
static void di_go(void) {
	int ok = 1, cmd = di.cmd[0] >> 24; static u32 part[2048]; u32 wait = CLOCK / 20000;
	if (cmd == 0xA8 && disc_read) {
		u32 at = di.cmd[1] << 2, n = di.len, to = PHYS(di.mar); if ((di.cmd[0] & 255) == 0x40) at = 0;
		while (n) { u32 k = n > sizeof part ? sizeof part : n; if (disc_read(at, part, k)) memset(part, 0, k); mem_in(to, part, k); at += k; to += k; n -= k; }
		di.mar += di.len; wait += di.len * 20; di.len = 0;
	} else if (cmd == 0x12) { static const u32 drive[8] = { 0x00000000, 0x20011220 }; for (u32 i = 0; i < 32 && i < di.len; i += 4) mem_write(PHYS(di.mar) + i, drive[i >> 2], 4); di.len = 0; }
	else if (cmd == 0xE0) { di.imm = di.error; di.error = 0; }
	else if (cmd == 0xA8 || cmd == 0xAB) { if (!disc_read) { ok = 0; di.error = 0x01023A00; } }
	else di.imm = 0;
	if (!ok) di.sr |= 4; else di.sr |= 16;
	(void)wait; ev_set(EV_DISC, NOW() + wait);
}

/* ---- sound: the second part of the registers of the signal processor, and the counter */
static struct { u16 csr, r[32]; u32 dma_at, dma_n; int on; u64 end; } ds; static struct { u32 cr, vol, trigger, count; u64 from; } ai;
static u8 *apage[256];
static void dsp_irq(void) { u32 c = ds.csr; if ((c & 24) == 24 || (c & 96) == 96 || (c & 384) == 384) pi_raise(PI_DSP); else pi_drop(PI_DSP); }
void dsp_raise(void) { ds.csr |= 128; dsp_irq(); }
static u32 dma_rate(void) { return ai.cr & 64 ? 32000 : 48000; }
static void dma_next(void) {                        /* the next piece is latched, and the program hears of it */
	ds.dma_at = (u32)ds.r[24] << 16 | ds.r[25]; ds.dma_n = (ds.r[27] & 0x7FFF) * 32;
	if (!(ds.r[27] >> 15)) { ds.on = 0; ev_off(EV_AUDIO); return; }
	ds.on = 1; if (ds.dma_n) { gx_run(); audio_out(PHYS(ds.dma_at) & ~31u, ds.dma_n, dma_rate()); }
	u64 t = (u64)(ds.dma_n ? ds.dma_n / 4 : 8) * CLOCK / dma_rate(); ds.end = (ds.end && ds.end + t > NOW() ? ds.end : NOW()) + t;
	ev_set(EV_AUDIO, ds.end); ds.csr |= 8; dsp_irq();
}
#ifdef DREAMCAST
#include "dc.h"
static u8 *aram_page(u32 at, int make) { at &= 0xFF0000; return make || aram_there(at) ? (u8 *)(ARAM_AT + at) : NULL; }      /* pages that come and go, see pages.c */
#else
static u8 *aram_page(u32 at, int make) { u8 **p = &apage[at >> 16 & 255]; if (!*p && make) *p = calloc(65536, 1); return *p; }
#endif
int aram_read(u32 at) { at &= ARAM_SIZE - 1; const u8 *p = aram_page(at, 0); return p ? p[(at & 0xFFFF) ^ 3] : 0; }
static void aram_dma(void) {
	u32 m = ((u32)ds.r[16] << 16 | ds.r[17]) & 0x3FFFFE0, a = (u32)ds.r[18] << 16 | ds.r[19], n = (u32)(ds.r[20] & 0x7FFF) << 16 | ds.r[21]; int to_ram = ds.r[20] >> 15; n &= ~31u;
	if (to_ram) { gx_flushed(m, n); cpu_forget(m, n); }
	for (; n && m < RAM_SIZE; n -= 32, m += 32, a += 32) {
		u32 *w = &RAM32(m); if (a >= ARAM_SIZE) { if (to_ram) memset(w, 0, 32); continue; }
		u8 *p = aram_page(a, 0);
		if (to_ram) { if (p) memcpy(w, p + (a & 0xFFE0), 32); else if (ram_there(m)) memset(w, 0, 32); }
		else { u32 any = 0; if (!p) { if (ram_there(m)) for (int i = 0; i < 8; i++) any |= w[i]; if (!any) continue; p = aram_page(a, 1); if (!p) continue; } memcpy(p + (a & 0xFFE0), w, 32); }
	}
	ds.csr |= 32; dsp_irq();
}
static u32 ai_count(void) { return ai.cr & 1 ? ai.count + (u32)((NOW() - ai.from) * (ai.cr & 2 ? 48000 : 32000) / CLOCK) : ai.count; }

/* ---- the registers of the graphics chip that are not in the fifo */
static u16 cr[64], pe[16]; static u16 mi[64];
static void pe_irq(void) { if (pe[5] & 1 && pe[5] & 4) pi_raise(PI_TOKEN); else pi_drop(PI_TOKEN); if (pe[5] & 2 && pe[5] & 8) pi_raise(PI_FINISH); else pi_drop(PI_FINISH); }
void pe_token(u32 v, int irq) { pe[7] = v; if (irq) { pe[5] |= 4; pe_irq(); } }
void pe_finish(void) { pe[5] |= 8; pe_irq(); }
static u32 cp32(int r) { return (u32)cr[r + 1] << 16 | cr[r]; }
static void cp_work(void) {                         /* a fifo in memory that the program did not write through */
	if (!(cr[1] & 1) || cp_linked) return;
	u32 at = PHYS(cp32(0x38 / 2)), to = PHYS(cp32(0x34 / 2)), a = PHYS(cp32(0x20 / 2)), z = PHYS(cp32(0x24 / 2)) + 32;
	if (at == to || at >= RAM_SIZE || to >= RAM_SIZE) return;
	if (to < at) { if (z <= RAM_SIZE) gx_list(at, z - at); at = a; }
	gx_list(at, to - at); cr[0x38 / 2] = cr[0x34 / 2]; cr[0x3A / 2] = cr[0x36 / 2]; cr[0x30 / 2] = cr[0x32 / 2] = 0;
}

static u32 io_half(u32 a) {
	switch (a >> 10) {
	case 0: gx_run(); if (a < 128) { if (a == 0) return 0x000C; if (cp_linked && (a & ~2u) == 0x30) return 0; return cr[a >> 1]; } return 0;
	case 4: if (a < 0x1020) { gx_run(); return pe[a >> 1 & 15]; } return 0;
	case 8: if (a == 0x202C) return line_now(); if (a == 0x202E) return (u32)((NOW() - field_at) % per_line() * 857 / per_line()) + 1; if (a < 0x2080) return a == 0x206E ? 0 : vr[a >> 1 & 63]; return 0;
	case 16: return a < 0x4080 ? mi[a >> 1 & 63] : 0;
	case 20:
		switch (a) {
		case 0x5000: return dsp_mail_waits() << 15; case 0x5002: return 0;
		case 0x5004: return dsp_mail_from(0) >> 16; case 0x5006: return dsp_mail_from(1) & 0xFFFF;
		case 0x500A: return ds.csr & ~0x200u;
		case 0x5016: return 1;                      /* ARAM is ready */
		case 0x503A: { if (!ds.on || NOW() >= ds.end) return 0; return (u32)((ds.end - NOW()) * dma_rate() / CLOCK) / 8; }
		}
		return a < 0x5040 ? ds.r[a >> 1 & 31] : 0;
	}
	return 0;
}
static void io_half_write(u32 a, u32 v) {
	switch (a >> 10) {
	case 0:
		if (a >= 128) return; gx_run(); cr[a >> 1] = v;
		if (a == 2) { int l = v >> 4 & 1; if (l && !cp_linked) cp_work(); cp_linked = l; fifo_most = l ? FIFO_SIZE - 64 : 0; cp_work(); } else if (a >= 0x34 && a < 0x38) cp_work();
		return;
	case 4:
		if (a >= 0x1020) return;
		if (a == 0x100A) { gx_run(); pe[5] = (pe[5] & ~(v & 12) & 12) | (v & 3); pe_irq(); } else pe[a >> 1 & 15] = v; return;
	case 8:
		if (a >= 0x2080) return; v &= 0xFFFF;
		if (a >= 0x2030 && a < 0x2040 && !(a & 2)) { vr[a >> 1 & 63] = v; vi_irq(); vi_plan(); return; }        /* to clear bit 15 a program writes 0 there */
		vr[a >> 1 & 63] = v; if (a == 0x2002) { int p = (v >> 8 & 3) == 1; if (p != vi.pal) { vi.pal = p; field_at = NOW(); line_done = 0; vi_plan(); } } return;
	case 16: if (a < 0x4080) mi[a >> 1 & 63] = v; return;
	case 20:
		switch (a) {
		case 0x5000: ds.r[0] = v; return; case 0x5002: dsp_mail((u32)ds.r[0] << 16 | (v & 0xFFFF)); return;
		case 0x500A:
			ds.csr = (ds.csr & ~0x957u & ~(v & 0xA8)) | (v & 0x0154); if (v & 1) dsp_reset(); if (!(v & 4)) dsp_goes(); if (v & 2) dsp_poke(); dsp_irq(); return;
		case 0x502A: ds.r[21] = v; aram_dma(); return;
		case 0x5036: { int was = ds.r[27] >> 15; ds.r[27] = v; if (v >> 15 & 1 && !was) { ds.end = 0; dma_next(); } else if (!(v >> 15 & 1)) { ds.on = 0; ev_off(EV_AUDIO); } return; }
		}
		if (a < 0x5040) ds.r[a >> 1 & 31] = v; return;
	}
}
static u32 io_word(u32 a) {
	if (a >> 8 == 0x30) switch (a & 255) { case 0: return pi.cause | 0x10000; case 4: return pi.mask; case 12: return pi.fifo_base; case 16: return pi.fifo_end; case 20: return pi.fifo_at; case 0x2C: return 0x246500B1; default: return 0; }
	if (a >= 0x6000 && a < 0x6040) switch (a & 63) { case 0: return di.sr; case 4: return di.cvr | !disc_read; case 8: case 12: case 16: return di.cmd[(a - 8) >> 2 & 3]; case 20: return di.mar; case 24: return di.len; case 28: return di.cr; case 32: return di.imm; default: return 0; }
	if (a >= 0x6400 && a < 0x6500) {
		a &= 255; if (a >= 128) return si.buf[(a - 128) >> 2];
		if (a < 48) { int c = a / 12, k = a % 12; if (k == 0) return si.out[c]; if (k == 4) { si.sr &= ~(0x20000000u >> (c * 8)); if (!(si.sr & 0x20202020)) { si.csr &= ~(1u << 28); si_irq(); } } return si.in[c][k == 8]; }
		return a == 48 ? si.poll : a == 52 ? si.csr : a == 56 ? si.sr : 0;
	}
	if (a >= 0x6800 && a < 0x6840) { int c = (a & 63) / 20; if (c > 2) return 0; Exi *e = &exi[c]; switch ((a & 63) % 20) { case 0: return (e->csr & ~0x1000u) | (c < 2 && (card[c] || (sd_blocks && sd_slots >> c & 1)) ? 0x1000 : 0); case 4: return e->mar; case 8: return e->len; case 12: return e->cr; default: return e->data; } }
	if (a >= 0x6C00 && a < 0x6C10) switch (a & 15) { case 0: return ai.cr; case 4: return ai.vol; case 8: return ai_count(); default: return ai.trigger; }
	return io_half(a) << 16 | io_half(a + 2);
}
static void io_word_write(u32 a, u32 v) {
	if (a >> 8 == 0x30) switch (a & 255) {
		case 0: pi.cause &= ~(v & 3); look(); return; case 4: pi.mask = v; look(); if (pi.cause & pi.mask) cpu_soon(); return;
		case 12: pi.fifo_base = v & ~31u; return; case 16: pi.fifo_end = v & ~31u; return; case 20: pi.fifo_at = v & 0x1FFFFFE0; mem_fifo_reset(); return; default: return;
	}
	if (a >= 0x6000 && a < 0x6040) {
		switch (a & 63) {
		case 0: di.sr = (di.sr & ~(v & 0x54) & 0x54) | (v & 0x2A); if (v & 1) di.sr |= 64; di_irq(); return;
		case 4: di.cvr = (di.cvr & ~(v & 4) & 4) | (v & 2); di_irq(); return;
		case 8: case 12: case 16: di.cmd[(a - 8) >> 2 & 3] = v; return; case 20: di.mar = v; return; case 24: di.len = v; return; case 32: di.imm = v; return;
		case 28: di.cr = v; if (v & 1) { u32 s = di.sr; di_go(); u32 got = di.sr & ~s & 0x14; di.sr = s; di.error |= 0; di.cr = v | got << 8; } return;
		}
		return;
	}
	if (a >= 0x6400 && a < 0x6500) {
		a &= 255; if (a >= 128) { si.buf[(a - 128) >> 2] = v; return; }
		if (a < 48) { if (a % 12 == 0) si.out[a / 12] = v; return; }
		if (a == 48) si.poll = v; else if (a == 56) { si.sr &= ~(v & 0x0F0F0F0F); }
		else if (a == 52) { si.csr = (si.csr & 0x90000000 & ~(v & 0x80000000)) | (v & 0x6FFFFFFF & ~0x10000000u); if (v & 1) si_transfer(); else si_irq(); }
		return;
	}
	if (a >= 0x6800 && a < 0x6840) {
		int c = (a & 63) / 20; if (c > 2) return; Exi *e = &exi[c];
		switch ((a & 63) % 20) {
		case 0: { int was = exi_device(c); e->csr = (e->csr & ~(v & 0x80A) & 0x80A) | (v & 0x27F5); if (exi_device(c) != was) { if (was == 0 && c < 2 && card[c]) card_end(c, e); e->at = 0; e->cmd = 0; e->card_n = 0; sd_select(); } exi_irq(); return; }
		case 4: e->mar = v; return; case 8: e->len = v; return; case 12: e->cr = v; if (v & 1) exi_go(c); return; default: e->data = v; return;
		}
	}
	if (a >= 0x6C00 && a < 0x6C10) { switch (a & 15) { case 0: { u32 n = ai_count(); ai.count = v & 32 ? 0 : n; ai.from = NOW(); ai.cr = (v & ~0x28u) | (ai.cr & 8 & ~v); return; } case 4: ai.vol = v; return; case 12: ai.trigger = v; return; } return; }
	io_half_write(a, v >> 16); io_half_write(a + 2, v & 0xFFFF);
}
u32 io_read(u32 a, int size) {
	int word = (a >= 0x3000 && a < 0x3100) || a >= 0x6000; if (size == 4) return io_word(a & ~3u);
	if (size == 2) return word ? io_word(a & ~3u) >> (a & 2 ? 0 : 16) & 0xFFFF : io_half(a & ~1u);
	return word ? io_word(a & ~3u) >> (24 - (a & 3) * 8) & 255 : io_half(a & ~1u) >> (a & 1 ? 0 : 8) & 255;
}
void io_write(u32 a, u32 v, int size) {
	int word = (a >= 0x3000 && a < 0x3100) || a >= 0x6000; if (size == 4) { io_word_write(a & ~3u, v); return; }
	if (!word) { io_half_write(a & ~1u, size == 2 ? v & 0xFFFF : v & 255); return; }
	int s = size == 2 ? (a & 2 ? 0 : 16) : 24 - (a & 3) * 8; u32 m = size == 2 ? 0xFFFF : 255; io_word_write(a & ~3u, (io_word(a & ~3u) & ~(m << s)) | (v & m) << s);
}

/* ---- the machine runs */
static void fire(void) {
	for (int e = 0; e < EVENTS; e++) if (event[e] <= now) {
		event[e] = ~0ull;
		switch (e) {
		case EV_LINE: vi_event(); if (!line_done) si_poll(); else if (shown) si_poll(); break;
		case EV_DEC: cpu.dec_set = 1; look(); cpu.dec_at = now; break;
		case EV_AUDIO: dma_next(); break;
		case EV_DSP: if (dsp_event()) dsp_raise(); break;
		case EV_DISC: { u32 got = di.cr >> 8 & 0x14; di.cr &= ~1u; di.cr &= 0xFF; di.sr |= got; di_irq(); break; }
		}
	}
}
void gc_run_frame(void) {
	shown = 0;
	while (!shown) {
		nearest = ~0ull; for (int e = 0; e < EVENTS; e++) if (event[e] < nearest) nearest = event[e];
		u64 d = nearest > now ? nearest - now : 1; d = d / (u32)cpu_cost + 1; slice = cpu.left = d > 500000 ? 500000 : (s32)d;
		cpu_check(); if (cpu.dec_set && cpu.msr & MSR_EE) { cpu.dec_set = 0; look(); cpu_exception(0x900, cpu.pc); }
		cpu_run(); { static int z; if (!cpu.left) { if (++z > 2) gc_idles++; } else z = 0; } now = NOW(); slice = cpu.left = 0;
		if (fifo_n) gx_run();
		fire();
	}
}
static void low(u32 a, u32 v) { RAM32(a) = v; }
static u32 be(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
void gc_start(void) {                               /* what the start program of the console leaves behind */
	memset(event, 0xFF, sizeof event); memset(&pi, 0, sizeof pi); memset(vr, 0, sizeof vr); memset(&di, 0, sizeof di); memset(&si, 0, sizeof si); memset(exi, 0, sizeof exi); memset(&ds, 0, sizeof ds); memset(&ai, 0, sizeof ai);
	now = 0; slice = 0; field_at = 0; line_done = 0; cp_linked = 1; fifo_most = FIFO_SIZE - 64; cpu_reset(0x80003100); dsp_reset(); gx_reset();
	low(0x20, 0x0D15EA5E); low(0x24, 1); low(0x28, RAM_SIZE); low(0x2C, 3); low(0xC8, 0); low(0xCC, 0); low(0xD0, ARAM_SIZE); low(0xF0, RAM_SIZE); low(0xF8, 162000000); low(0xFC, CLOCK);
	low(0x38, 0x817FE8C0); low(0x3C, 0); low(0x34, 0x817FE8C0); low(0x3138, 0);
	vr[0] = 0x0F06; vr[1] = 0; vr[24] = 0x1107; vr[25] = 0x1AE; vr[26] = 0x1001; vr[27] = 1; vr[36] = 0x2850; cpu.gqr[0] = 0; cpu.r[1] = 0x816FFFF0;
	if (!sram[2] && !sram[3]) { memset(sram, 0, sizeof sram); sram[0x13] = 0x2C | 0; u16 a = 0, b = 0; for (int i = 0x0C; i < 0x14; i += 2) { u16 w = sram[i] << 8 | sram[i + 1]; a += w; b += ~w; } sram[0] = a >> 8; sram[1] = a; sram[2] = b >> 8; sram[3] = b; }
	cpu.dec_at = 0xFFFFFFFFull * 12; ev_set(EV_DEC, cpu.dec_at); vi_plan();
}
static int load(int (*get)(u32, void *, u32), u32 dol) {     /* a program, piece by piece */
	static u32 h[64], part[8192]; const u8 *p = (u8 *)h; if (get(dol, h, 256)) return -1; gc_start();
	for (int i = 0; i < 18; i++) {
		u32 at = be(p + i * 4), to = PHYS(be(p + 0x48 + i * 4)), k = be(p + 0x90 + i * 4); if (!k) continue; if (to >= RAM_SIZE || k > RAM_SIZE - to) return -1;
		while (k) { u32 m = k > sizeof part ? sizeof part : k; if (get(dol + at, part, m)) return -1; mem_in(to, part, m); at += m; to += m; k -= m; }
	}
	cpu.pc = be(p + 0xE0); return PHYS(cpu.pc) < RAM_SIZE ? 0 : -1;
}
int gc_load(int (*get)(u32 at, void *to, u32 n)) { return load(get, 0); }
int gc_boot_disc(void) {                            /* the main program of a disc, without its own loader */
	static u32 h[256 / 4 * 5]; u8 *b = (u8 *)h; if (!disc_read || disc_read(0x400, h, 0x440 - 0x400 + 0) || disc_read(0x420, h, 32)) return -1;
	u32 dol = be(b), fst = be(b + 4), fn = be(b + 8), fmax = be(b + 12); if (load(disc_read, dol)) return -1; static u32 part[8192];
	if (fmax < fn) fmax = fn; u32 to = (0x817FE8C0u - fmax) & ~31u; for (u32 i = 0; i < fn; i += sizeof part) { u32 m = fn - i > sizeof part ? sizeof part : fn - i; if (disc_read(fst + i, part, m)) return -1; mem_in(to + i, part, m); }
	disc_read(0, part, 32); mem_in(0, part, 32); low(0x38, to); low(0x3C, fmax); low(0x34, to); return 0;
}
