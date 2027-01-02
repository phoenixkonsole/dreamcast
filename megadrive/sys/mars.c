/* The 32X: what lies between the 68000 and the two SH-2, its picture and its pulse sound, and what its boot ROMs do, written anew from
 * the hardware manual: no part of the original is needed. (c) 2026 Pascal Papara, GPL v2 or later */
#include <stdlib.h>
#include <string.h>
#include "mars.h"
#include "state.h"
#include "sh2.h"
#ifndef POLL
#define POLL 1
#endif
#ifdef M68K_JIT
#include "m68kjit.h"
#endif
#ifdef SH2_JIT
extern u8 sh2_code[];
#else
static u8 sh2_code[SH2_SDRAM >> 4];
#endif
s16 pwm_buf[PWM_MOST * 2] __attribute__((aligned(4))); int pwm_count, pwm_rate = 22050;
MarsPicture mars_picture; int mars_on; u32 mars_swaps;
static u16 *sdram, *dram[2], *page0;             /* page0: the first 64 KB as the 68000 sees them, with the vectors of the adapter */
static struct {
	u16 adapter, bank, dreq, src[2], dst[2], len, tv;
	u16 cmd;                                     /* bits 0, 1: a command waits for the master, the slave */
	u16 mask[2], hen, hcount; u8 want[2];        /* want: bits as in the mask, what waits */
	u16 pwm_ctl, pwm_cycle, mode, shift, fill_len, fill_at, fill_val, fs, fs_next, cram[256];
	u16 fifo[8]; int fifo_n, hline;
	u16 pulse[2][32]; int pulses[2], first[2], last[2];         /* rings */
	 u32 pwm_at; int pwm_left;
	int held;                                    /* interrupts of the pulses that nobody has heard of yet, see BATCH */
	int owed[2];                                 /* interrupts of the pulses that come right after the one that waits, see BATCH */
	int vblank, booted, cd; u32 now;             /* cycles of the SH-2 since the start (they start again from 0 every three minutes, only differences count), the time of the program of the 68000 */
} m;
__attribute__((aligned(4))) u16 mars_comm[8]; int mars_clock = 256;
static u8 again[2]; static u32 asked[2], rush[2];                   /* when the 68000 last had a command for each SH-2, and last had one after a long time without */
static u32 in_irq;                               /* when the 68000 last waited for an SH-2 in the interrupt of the picture */
static u32 frame_at;                             /* when this picture began */
enum { W_PWM = 1, W_CMD = 2, W_H = 4, W_V = 8 };

static void irls(void) {
	for (int i = 0; i < 2; i++) {
		int w = (m.want[i] | (m.cmd >> i & 1 ? W_CMD : 0)) & m.mask[i]; int l = w & W_V ? 12 : w & W_H ? 10 : w & W_CMD ? 8 : w & W_PWM ? 6 : 0;
		if (l != sh2[i].ext) { sh2[i].ext = l; sh2_irq(&sh2[i]); }
	}
}
/* ---- frame buffer */
static void map_frame(void) {
	u16 *d = dram[!m.fs];
	for (int i = 0; i < 2; i++) for (u32 k = 0; k <= 0x20000000; k += 0x20000000) { sh2_map(&sh2[i], k + 0x04000000, d, 0x20000, 3); sh2_map(&sh2[i], k + 0x04020000, d, 0x20000, 1); }
	if (m.adapter & 1) { m68k_map(&cpu_main, 0x84, 0x84, d, 3); m68k_map(&cpu_main, 0x85, 0x85, d + 0x8000, 3); m68k_map(&cpu_main, 0x86, 0x86, d, 1); m68k_map(&cpu_main, 0x87, 0x87, d + 0x8000, 1); }
}
static u32 swapped;                              /* when it was */
static void swap(void) { if (m.fs != m.fs_next) { m.fs = m.fs_next; mars_swaps++; swapped = m.now; map_frame(); } }
static void over(u32 a, u32 v, int size) {       /* the overwrite image: bytes of 0 are left out */
	u8 *d = (u8 *)dram[!m.fs]; a &= 0x1FFFF;
	for (int i = 0; i < size; i++) { u32 b = v >> (size - 1 - i) * 8 & 255; if (b) d[(a + i) ^ 1] = b; }
}
static void fill(void) {                         /* only the low 8 bits of the address count up */
	int n = (m.fill_len & 255) + 1, at = m.fill_at & 255, v = m.fill_val; u16 *page = dram[!m.fs] + (m.fill_at & 0xFF00); u32 v2 = v << 16 | v;
	m.fill_at = (m.fill_at & 0xFF00) | ((at + n) & 255);
	while (n > 0) {
		int k = 256 - at; if (k > n) k = n; n -= k; u16 *d = page + at; at = 0;
		if ((uintptr_t)d & 2) { *d++ = v; k--; }
		u32 *q = (u32 *)d; for (; k >= 8; k -= 8, q += 4) { q[0] = v2; q[1] = v2; q[2] = v2; q[3] = v2; }
		d = (u16 *)q; while (k-- > 0) *d++ = v;
	}
}
/* ---- pulses: three places wait for each side. An interrupt for each sample would cost more than what it does, so BATCH of them come
 * one right after the other, and that many more places wait */
#define BATCH 16
static int places = 3;
static void pwm_put(int side, u32 v) {
	if (m.pulses[side] >= places) { m.first[side] += m.pulses[side] - places + 1; m.pulses[side] = places - 1; }
	m.pulse[side][(m.first[side] + m.pulses[side]++) & 31] = v & 0xFFF;
}
/* a DMA that brings one long word for both sides each time, the usual way */
static int pwm_straight(Sh2 *s) {
	u32 *d = s->dmac[1]; if ((d[3] & 0xDE03) != 0x1801 || (s->dmaor & 7) != 1 || (d[1] & 0xDFFFFFFF) != 0x4034 || d[2] < 2 || d[2] > 0xFFFFFF || d[0] & 3) return 0;
	uintptr_t rd = s->map[d[0] >> 16].rd; if (!rd) return 0;
	const u16 *f = (u16 *)(rd + d[0]); pwm_put(0, f[0]); pwm_put(1, f[1]); d[0] += 4; d[2]--; s->left -= 2; return 1;
}
static int pwm_len(void) { int c = (m.pwm_cycle - 1) & 0xFFF; return c < 64 ? 64 : c; }
static int pwm_runs(void) { return m.pwm_ctl & 15 && m.pwm_cycle != 0; }
static void pwm_until(u32 t) {
	if (!pwm_runs()) { m.pwm_at = t; return; }
	int c = pwm_len(); if ((int)(t - m.pwm_at) < c) return;
	static int len, scale; if (c != len) { len = c; scale = (40000 << 12) / c; }
	int each = m.pwm_ctl >> 8 & 15, l = m.pwm_ctl & 3, r = m.pwm_ctl >> 2 & 3, due = (u32)(t - m.pwm_at) / (u32)c; if (!each) each = 16;            /* l, r: which side goes where */
	while (due > 0) {
		/* as many as come before something else happens */
		int asks = (m.mask[0] | m.mask[1]) & W_PWM, n, dma = m.pwm_ctl & 0x80; if (m.pwm_left <= 0) m.pwm_left = 1;
		n = m.pwm_left; if (!(m.pwm_ctl & 0x80)) n += asks ? places - 3 > m.held ? each * (places - 3 - m.held) : 0 : due;
		if (n > due) n = due; due -= n; m.pwm_at += n * c; m.pwm_left -= n;
		s16 *to = pwm_buf + pwm_count * 2; int k = PWM_MOST - pwm_count; if (k > n) k = n; pwm_count += k;
		for (int q = m.pulses[0] > m.pulses[1] ? m.pulses[0] : m.pulses[1]; n > 0; ) {
			s16 out[2];
			for (int i = 0; i < 2; i++) {
				if (m.pulses[i]) { m.last[i] = m.pulse[i][m.first[i]++ & 31]; m.pulses[i]--; }
				int v = m.last[i]; if (v) { if (v > c) v = c; v = (int)((u32)v * scale >> 12) - 20000; if (v > 20000) v = 20000; } out[i] = v;
			}
			u32 both = (u16)(l == 1 ? out[0] : l == 2 ? out[1] : 0) | (u32)(u16)(r == 1 ? out[1] : r == 2 ? out[0] : 0) << 16;
			int same = --q > 0 ? 1 : n; n -= same; while (same-- > 0 && k > 0) { *(u32 *)to = both; to += 2; k--; }      /* nothing new is there: the last one goes on */
		}
		dma = dma && !m.pwm_left; while (m.pwm_left <= 0) { m.pwm_left += each; if (asks) m.held++; }
		if (asks && m.held > places - 3) {
			for (int i = 0; i < 2; i++) if (m.mask[i] & W_PWM) { int n = m.owed[i] + m.held - !(m.want[i] & W_PWM); m.want[i] |= W_PWM; m.owed[i] = n < places - 3 ? n : places - 3; }
			m.held = 0; irls();
		}
		if (dma) for (int i = 0; i < 2; i++) if ((sh2[i].dmac[1][3] & 3) == 1 && !pwm_straight(&sh2[i])) sh2_dma(&sh2[i], 1);
	}
}
/* ---- the way for DMA from the 68000 */
int mars_dreq(Sh2 *s, int c) {
	int size = 1 << (s->dmac[c][3] >> 10 & 3);
	if (c == 1) return m.pwm_ctl & 0x80 ? 1 : 0;
	if ((s->dmac[0][0] & 0x1FFFFFFF) != 0x4012) return 0;
	return size == 8 ? m.fifo_n / 8 * 4 : m.fifo_n * 2 / size;
}
static void fifo_put(u32 v) {
	if (!(m.dreq & 4)) return;
	if (m.fifo_n < 8) m.fifo[m.fifo_n++] = v;
	if (!(m.fifo_n & 3) || m.len < 4) for (int i = 0; i < 2; i++) sh2_dma(&sh2[i], 0);
	if (!--m.len) m.dreq &= ~4;
}
/* A word that an SH-2 already waits for goes where it belongs at once: programs send thousands of them, and nobody can tell the difference */
/* The rest of such a transfer needs no look at each word: m68kjit_asm.S puts them there, and what they change is done before anybody
 * can ask for it: the SH-2 go on, or the 68000 looks at another register */
#ifdef M68K_JIT
static struct { Sh2 *who; int n; } stream;
static void settle(void) {
	int k = stream.n - m68k_stream.left; u32 *d; if (!stream.n) return;
	d = stream.who->dmac[0]; d[1] += k * 2; d[2] -= k; m.len -= k; stream.n = m68k_stream.left = 0;
}
static void stream_open(Sh2 *s, uintptr_t at) {
	int n = (s->dmac[0][2] < m.len ? s->dmac[0][2] : m.len) - 1; if (n > 512) n = 512; if (at + n * 2 > SH2_SDRAM) return;
	for (uintptr_t i = at >> 4; i <= (at + n * 2 - 1) >> 4; i++) if (sh2_code[i]) return;
	if (n < 4) return; stream.who = s; stream.n = m68k_stream.left = n; m68k_stream.to = (u16 *)(sh2_memory + at);
}
#else
#define settle() (void)0
#define stream_open(s, at) (void)0
#endif
static int fifo_straight(unsigned v) {
	settle();
	if (!(m.dreq & 4) || m.len < 2 || m.fifo_n) return 0;
	for (int i = 0; i < 2; i++) {
		Sh2 *s = &sh2[i]; u32 *d = s->dmac[0];
		if ((d[3] & 0xCE03) != 0x4401 || (s->dmaor & 7) != 1 || (d[0] & 0x1FFFFFFF) != 0x4012 || d[2] < 2 || d[2] > 0xFFFFFF) continue;
		u32 a = d[1]; uintptr_t p = s->map[a >> 16].rd + a, at = p - (uintptr_t)sh2_memory;
		if (at < SH2_SDRAM && !(a & 1) && !sh2_code[at >> 4]) *(u16 *)p = v; else sh2_w16(s, a, v);
		d[1] += 2; d[2]--; s->left -= 2; m.len--; if (at < SH2_SDRAM && !(a & 1)) stream_open(s, at + 2);
		return 1;
	}
	return 0;
}
static u32 fifo_get(void) { u32 v = m.fifo[0]; if (!m.fifo_n) return 0; for (int i = 1; i < m.fifo_n; i++) m.fifo[i - 1] = m.fifo[i]; m.fifo_n--; return v; }

/* ---- the picture's own registers */
static int in_line(void) { return (int)(m.now - frame_at) % 1464; }
static u32 beam;                                  /* the time of who is asking */
/* An SH-2 below its clock does less in the same time, and the beam goes on meanwhile. Who waits for one place of the line (Cyber Brawl: 70 cycles of it) has to come by there */
static int clocks[2] = { 256, 256 };
static u32 beam_at(Sh2 *s, int left) { return s->done + (s->slice - left) * 256 / clocks[s->id]; }
int mars_beam(Sh2 *s, int left) {
	int h = (int)(beam_at(s, left) - frame_at) % 1464, n; if (h < 0) h += 1464;
	n = (h < 1171 ? 1171 : h < 1240 ? 1240 : 1464) - h; n = (n * clocks[s->id] + 255) >> 8; return n < 4 ? 4 : n;
}
static u32 vdp_reg(u32 a) {
	switch (a & 14) {
	case 0: return m.mode | (md.pal ? 0 : 0x8000); case 2: return m.shift; case 4: return m.fill_len; case 6: return m.fill_at; case 8: return m.fill_val;
	case 10: { int h = (int)(beam - frame_at) % 1464, busy = h > 1170 && h < 1240; h = h < 0 ? 0 : h > 1170; return (m.vblank ? 0x8000 : 0) | (h ? 0x4000 : 0) | (h || m.vblank || !(m.mode & 1) ? 0x2000 : 0) | busy * 2 | m.fs; }      /* busy: for a moment in each line the memory of the picture looks after itself, and some wait for that */
	}
	return 0;
}
static void vdp_reg_write(u32 a, u32 v) {
	switch (a & 14) {
	case 0: m.mode = v & 0xC3; break; case 2: m.shift = v & 1; break; case 4: m.fill_len = v & 255; break; case 6: m.fill_at = v; break;
	case 8: m.fill_val = v; fill(); break; case 10: m.fs_next = v & 1; if (m.vblank || !(m.mode & 3)) swap(); break;
	}
}
static u32 pwm_reg(u32 a) {
	switch (a & 14) { case 0: return m.pwm_ctl; case 2: return m.pwm_cycle; case 4: case 6: case 8: { int i = (a & 14) == 6, n = m.pulses[i]; return n >= places ? 0x8000 : n ? 0 : 0x4000; } }
	return 0;
}
static void pwm_write(u32 a, u32 v, int sh) {
	switch (a & 14) {
	case 0: { int on = pwm_runs(); m.pwm_ctl = sh ? v & 0xF8F | (v & 0xF00) : (m.pwm_ctl & 0xF80) | (v & 15); if (!on) m.pwm_left = m.pwm_ctl >> 8 & 15; break; }
	case 2: m.pwm_cycle = v & 0xFFF; break; case 4: pwm_put(0, v); break; case 6: pwm_put(1, v); break; case 8: pwm_put(0, v); pwm_put(1, v); break;
	}
}
/* ---- what the boot ROMs do */
static u32 rom_long(u32 a) { return rom32(md.rom, a); }
static void ctl(void) { for (int i = 0; i < 2; i++) sh2[i].ctl = (m.adapter & 0x8000) | 0x200 | (m.cd ? 0x100 : 0) | m.hen | m.mask[i]; }
static void begin(Sh2 *s, u32 pc, u32 vbr) {
	sh2_reset(s); ctl(); s->pc = pc; s->vbr = vbr; s->sr = 0xF0; s->done = s->frt_at = s->wdt_at = m.now; s->r[15] = s->id ? 0x0603F800 : 0x06040000; s->gbr = 0x20004000; s->chip[0x92] = 1; s->asleep = 0;
	s->chip[0x10] = 1; s->chip[0x16] = 1; s->chip[0x17] = 0xE2; s->chip[0x11] = 1; s->ocr[0] = 1;
}
static void start(void) {                         /* the 68000 has let the SH-2 go */
	m.booted = 0;
	memset(sdram, 0, 0x40000); sh2_touch(0x06000000, 0x40000);
	if (m.cd) return;                             /* they wait for a module in the frame buffer */
	u32 from = rom_long(0x3D4), to = rom_long(0x3D8) & 0x3FFFF, n = rom_long(0x3DC); from &= 0x3FFFFF;
	if (from >= md.rom_size) return; if (n > md.rom_size - from) n = md.rom_size - from; if (n > 0x40000 - to) n = 0x40000 - to;
	memcpy((u8 *)sdram + to, md.rom + from, n & ~1); sh2_touch(0x06000000 + to, n);
	begin(&sh2[0], rom_long(0x3E0), rom_long(0x3E8)); begin(&sh2[1], rom_long(0x3E4), rom_long(0x3EC));
	memcpy(mars_comm, (u16[]){ 0x4D5F, 0x4F4B, 0x535F, 0x4F4B }, 8); mars_comm[4] = *(u16 *)(md.rom + 0x18E); m.booted = 1;
}
static void start_cd(void) {
	u8 *f = (u8 *)dram[!m.fs]; u32 to = rom32(f, 0x18) & 0x3FFFF, n = rom32(f, 0x1C);
	if (n > 0x1FFC8) n = 0x1FFC8; if (n > 0x40000 - to) n = 0x40000 - to;
	memcpy((u8 *)sdram + to, f + 0x38, n & ~1); sh2_touch(0x06000000 + to, n);
	begin(&sh2[0], rom32(f, 0x20), rom32(f, 0x28)); begin(&sh2[1], rom32(f, 0x24), rom32(f, 0x2C));
	memcpy(mars_comm, (u16[]){ 0x4D5F, 0x4F4B, 0x535F, 0x4F4B }, 8); m.booted = 1;
}
/* ---- the 68000 looks */
static void map_main(void) {
	if (!(m.adapter & 1)) return;
	if (!m.cd) {
		m68k_map(&cpu_main, 0, 0, page0, 1);
		for (int i = 0; i < 8; i++) m68k_map(&cpu_main, 0x88 + i, 0x88 + i, (u32)i << 16 < md.rom_size ? md.rom + (i << 16) : NULL, 1);
		for (int i = 0; i < 16; i++) { u32 at = (u32)m.bank << 20 | i << 16; m68k_map(&cpu_main, 0x90 + i, 0x90 + i, at < md.rom_size ? md.rom + at : NULL, 1); }
	}
	map_frame();
}
void mars_vectors(void) { if (m.adapter & 1 && !m.cd) m68k_map(&cpu_main, 0, 0, page0, 1); }      /* somebody has mapped the cartridge anew */
static u32 main_time(void) { return frame_at + md_now() * 3; }
static void run_until(u32 t);
void mars_sync(void) { if (m.booted) run_until(main_time()); }
/* The 68000 asks the same again and again: the SH-2 go on in small steps until the answer is another one, or the line is over */
static u32 answer(u32 a) { if (a < 0xA15180) return mars_comm[a >> 1 & 7]; beam = main_time(); return vdp_reg(a); }
static struct Poll { u32 at, was; int last, by, times, waited, since, loop, habit; } polls[16];      /* since: when it got this value. loop: the time between two questions when waiting was right the last time, habit: how often it was */
#define POLLS(a) (polls + ((a) >> 1 & 7) + ((a) >> 4 & 8))
#define LEAST (mars_clock < 160 ? 240 : 120)         /* who is slow does not answer sooner for being asked more often */
static int burst, row; static u32 row_at;               /* so many questions for the same with the same answer, one soon after the other and nothing in between: some loops ask several times in each round */
static u32 polled(u32 a) {
	struct Poll *q = POLLS(a); int now = (int)main_time(), d = now - q->last; u32 v = answer(a);
	burst = 0; if (a == row_at && a == q->at && v == q->was && d > 0 && d < 480) row++; else row = 0; row_at = a;
	if (row > 16 && q->times < 6) { q->times = 6; q->by = d; }
	if (q->habit > 2 && q->times < 6 && d == q->loop && a == q->at && v == q->was && d < 200) { q->times = 6; q->by = d; }
	if (a == q->at && v == q->was && (d > 0 && d < 480 && (d == q->by || q->times > 6) || q->times > 6 && d > -1464 && d < 1464)) {      /* a line that was too long makes the time jump */
		if (++q->times > 6 && cpu_main.flag_I >= 6) in_irq = now | 1;
		if (q->times > 6 && POLL) for (int left = m68k_left(&cpu_main), n = 0, k; n < left && v == q->was; n += k) {
			k = q->waited >> 3; k = k < LEAST ? LEAST : k; if (k > left - n) k = left - n < 34 ? 34 : left - n;      /* who has waited for long has time */
			q->waited += k; m68k_take(&cpu_main, k); now += k * 3; if (m.booted && (int)((u32)now - m.now) > q->waited * 3 >> 3) run_until(now); v = answer(a);
			if (v != q->was) { if (q->loop == q->by) { if (q->habit < 8) q->habit++; } else q->habit = 0; q->loop = q->by; }
		}
		else q->by = d;
	} else if (a == q->at && v == q->was && d > -1464 && d < 1464) { q->by = d; if (q->times) q->times--; }      /* something came between */
	else { q->at = a; q->by = d; q->times = q->waited = 0; }
	if (v != q->was || d > 6000 || d < -6000) q->since = now;
	q->was = v; q->last = now; return v;
}
/* to look at something it need not be exact */
static void nearly(u32 a) {                       /* the longer the answer is the same, the less it matters when exactly it changes */
	if (!m.booted) return; u32 t = main_time(); int w = POLLS(a)->at == a ? (int)(t - POLLS(a)->since) >> 3 : 0;
	if ((int)(t - m.now) > (w < 300 ? 300 : w > 5856 ? 5856 : w)) run_until(t);
}
static u32 main16(u32 a) {
	if ((a & 0x3FE) != 0x106) settle();
	if (a >= 0xA15200) return m.cram[a >> 1 & 255];
	if (a >= 0xA15180) { beam = main_time(); return (a & 14) == 10 ? polled(a) : vdp_reg(a); }
	switch (a & 0x3E) {
	case 0: return m.adapter | 0x80; case 2: mars_sync(); return m.cmd; case 4: return m.bank;
	case 6: if (m.fifo_n) mars_sync(); return m.dreq | (m.fifo_n == 8 ? 0x80 : 0); case 8: case 10: return m.src[a >> 1 & 1]; case 12: case 14: return m.dst[a >> 1 & 1];
	case 16: return m.len; case 0x1A: return m.tv;
	case 0x30: case 0x32: case 0x34: case 0x36: case 0x38: mars_sync(); return pwm_reg(a);
	}
	if ((a & 0x30) == 0x20) { nearly(a); return polled(a); }
	return 0;
}

/* a command for SH-2 i after a while without one: loading, which wants the whole clock. But who has just shown a picture and does so again and again is
 * playing (Metal Head, every 20 to 60 pictures). WWF Raw does it once or twice, and gives up after 22 pictures: then it stays black */
static void rare(int i)
{
	enum { PICTURE = 262 * 1464 }; u32 rest = m.now - asked[i];
	if (rest > 60 * PICTURE || rest > 20 * PICTURE && m.now - swapped > 4 * PICTURE) { again[i] = 0; rush[i] = m.now; }
	else if (rest > 8 * PICTURE && again[i] < 3) { again[i]++; rush[i] = m.now; }
}
static void listen(int r); static void answered(int r, u32 v); static u8 fresh;        /* fresh: what the 68000 has written and no SH-2 had time to see yet */
static void main16w(u32 a, u32 v, u32 keep) {     /* keep: bits that are not written */
	settle();
	if (a >= 0xA15200) { m.cram[a >> 1 & 255] = v; return; }
	if (a >= 0xA15180) { if (keep && (a & 14) != 8) v |= vdp_reg(a) & keep; vdp_reg_write(a, v); return; }
	int r = a & 0x3E; row = 0;
	/* many words in a row: the SH-2 catch up for the first only, unless another one takes the place of what nobody has seen yet. Not for any word: what an
	 * SH-2 has still to write would come on top of what is newer */
	int next = burst; burst = m.booted && r >= 0x20 && r < 0x30;
	if (!(POLL && next && m.booted && (r == 2 || r >= 0x20 && r < 0x30 && !(fresh >> (r >> 1 & 7) & 1)) && (int)(main_time() - m.now) < 300)) mars_sync();
	if (keep && r != 0x12) v |= (r == 0 ? m.adapter : r == 6 ? m.dreq : r == 0x10 ? m.len : r >= 0x30 ? pwm_reg(a) : r >= 0x20 ? mars_comm[r >> 1 & 7] : r == 2 ? m.cmd : r == 4 ? m.bank : r == 8 || r == 10 ? m.src[r >> 1 & 1] : r == 12 || r == 14 ? m.dst[r >> 1 & 1] : 0) & keep;
	switch (r) {
	case 0: { u16 old = m.adapter; m.adapter = v & 0x8003; ctl(); if (~old & v & 1) { mars_on = 1; map_main(); } if (~old & v & 2) start(); else if (old & ~v & 2) m.booted = 0; break; }
	case 2:
		/* taken back before the SH-2 came to it? On the real thing it had all the time since then for it (Toughman Contest: two lines) */
		for (int i = 0; i < 2; i++) if (m.booted && m.cmd >> i & ~v >> i & 1 && m.mask[i] & W_CMD) for (int left = main_time() - asked[i]; left > 0 && m.cmd >> i & 1; left -= 60) sh2_run(&sh2[i], 60);
		for (int i = 0; i < 2; i++) if (v >> i & 1) { rare(i); asked[i] = m.now; } m.cmd = v & 3; irls(); break;
	case 4: if (m.bank != (v & 3)) { m.bank = v & 3; map_main(); } break;
	case 6: m.dreq = v & 7; if (!(v & 4)) m.fifo_n = 0; break;
	case 8: case 10: m.src[r >> 1 & 1] = v; break; case 12: case 14: m.dst[r >> 1 & 1] = v; break;
	case 16: m.len = v & ~3; break; case 18: fifo_put(v); break; case 0x1A: m.tv = v & 1; break;
	case 0x30: case 0x32: case 0x34: case 0x36: case 0x38: pwm_write(a, v, 0); break;
	default: if (r >= 0x20 && r < 0x30) { int k = r >> 1 & 7; if (m.booted && mars_comm[k] != (u16)v) listen(k); answered(k, v); fresh |= 1 << k; mars_comm[k] = v; if (m.cd && !m.booted && mars_comm[0] == 0x5F43 && mars_comm[1] == 0x445F) start_cd(); }
	}
}
u32 mars_main_read(u32 a, int size) {
	u32 v;
	if (a >= 0xA130EC && a < 0xA130F0) v = a & 2 ? 0x5253 : 0x4D41;
	else if (a >= 0xA15100 && a < 0xA15400) v = main16(a & ~1); else return 0xFFFF;
	return size == 2 ? v : a & 1 ? v & 255 : v >> 8;
}
int mars_main_write(u32 a, u32 v, int size) {
	if (a == 0xA15112 && size == 2 && fifo_straight(v)) return 1;
	if (a < 0x400000) {                           /* the vector for the line interrupt can be changed */
		if ((a & ~3) == 0x70 && mars_on && page0) { if (size == 2) page0[a >> 1] = v; else ((u8 *)page0)[a ^ 1] = v; return 1; }
		return 0;
	}
	if (a >= 0x860000 && a < 0x880000) { if (m.adapter & 1) over(a, v, size); return 1; }
	if (a < 0xA15100 || a >= 0xA15400) return 1;
	if (size == 2) main16w(a, v, 0); else main16w(a & ~1, a & 1 ? v & 255 : (v & 255) << 8, a & 1 ? 0xFF00 : 0xFF);
	return 1;
}
/* ---- and the SH-2 */
static u32 sh16(Sh2 *s, u32 a) {
	if (a >= 0x4200) return m.cram[a >> 1 & 255];
	if (a >= 0x4100) { beam = beam_at(s, s->left + s->hold); return vdp_reg(a); }
	switch (a & 0x3E) {
	case 0: return s->ctl; case 4: return m.hcount;
	case 6: return (m.dreq & 7) | (m.fifo_n == 8 ? 0x8000 : m.fifo_n ? 0 : 0x4000); case 8: case 10: return m.src[a >> 1 & 1]; case 12: case 14: return m.dst[a >> 1 & 1];
	case 16: return m.len + m.fifo_n; case 18: return fifo_get();     /* who is late with that question wants to know about those that wait already, too */
	case 0x34: case 0x36: case 0x38: { u32 v = pwm_reg(a); if (v & 0x8000) m.owed[s->id] = 0; return v; }      /* it has filled all places at once: the interrupts still owed would find nothing to do */
	case 0x30: case 0x32: return pwm_reg(a);
	}
	return (a & 0x30) == 0x20 ? mars_comm[a >> 1 & 7] : 0;
}
static int letter;                               /* which SH-2 has put something into the letter box, + 1 */
static void sh16w(Sh2 *s, u32 a, u32 v, u32 keep) {
	if (a >= 0x4200) { m.cram[a >> 1 & 255] = v; return; }
	if (a >= 0x4100) { if (keep && (a & 14) != 8) v |= vdp_reg(a) & keep; vdp_reg_write(a, v); return; }
	int r = a & 0x3E, i = s->id;
	if (keep && r != 0x12) v |= sh16(s, a) & keep;
	switch (r) {
	case 0: m.adapter = (m.adapter & 0x7FFF) | (v & 0x8000); m.hen = v & 0x80; m.mask[i] = v & 15; ctl(); irls(); break;
	case 4:                                       /* without interrupts by line it is a letter box for the other SH-2 (Virtua Fighter), who has to see it before this one goes on */
		if (m.hcount != (v & 255) && !((m.mask[0] | m.mask[1]) & W_H)) { s->left = s->hold = 0; letter = i + 1; }
		m.hcount = v & 255; break;
	case 0x14: break; case 0x16: m.want[i] &= ~W_V; irls(); break; case 0x18: m.want[i] &= ~W_H; irls(); break; case 0x1A: m.cmd &= ~(1 << i); irls(); break; case 0x1C: if (m.owed[i] > 0 && m.mask[i] & W_PWM) { m.owed[i]--; break; } m.want[i] &= ~W_PWM; irls(); break;
	case 0x30: case 0x32: case 0x34: case 0x36: case 0x38: pwm_write(a, v, 1); break;
	default: if (r >= 0x20 && r < 0x30) mars_comm[r >> 1 & 7] = v;
	}
}
u32 mars_sh_read(Sh2 *s, u32 a, int size) {
	if (a < 0x4000) {                             /* the boot ROM: only its vectors are of use, and a loop at each */
		return a < 0x200 ? (a & 2 ? 0x400 : 0) : 0xAFFE;
	}
	if (a >> 25 == 2) { u32 v = 0; for (int i = 0; i < size; i++) v = v << 8 | ((u8 *)dram[!m.fs])[(a + i & 0x1FFFF) ^ 1]; return v; }
	if (a >= 0x4400) return size == 1 ? 0xFF : ~0u;
	if (size == 4) return sh16(s, a) << 16 | sh16(s, a + 2);
	u32 v = sh16(s, a & ~1); return size == 2 ? v : a & 1 ? v & 255 : v >> 8;
}
void mars_sh_write(Sh2 *s, u32 a, u32 v, int size) {
	if (a >> 25 == 2) { if (a & 0x20000) over(a, v, size); else { u8 *d = (u8 *)dram[!m.fs]; a &= 0x1FFFF; for (int i = 0; i < size; i++) d[(a + i & 0x1FFFF) ^ 1] = v >> (size - 1 - i) * 8; } return; }      /* again and again in all of the 32 MB (Toughman Contest counts on it) */
	if (a < 0x4000 || a >= 0x4400) return;
	if (size == 4) { sh16w(s, a, v >> 16, 0); sh16w(s, a + 2, v & 0xFFFF, 0); }
	else if (size == 2) sh16w(s, a, v, 0); else sh16w(s, a & ~1, a & 1 ? v : v << 8, a & 1 ? 0xFF00 : 0xFF);
}
/* ---- the time. Both SH-2 go in steps, first the master, and end where something happens. */
#define STEP 2200                                /* half of it when one waits for the other */
static inline int still(Sh2 *s) { if (s->waits == 3) return sh2_still(s); return s->waits == 1 && s->level <= (int)SH2_LEVEL(s) && *s->wait == s->wait_value || s->asleep && s->level <= (int)SH2_LEVEL(s); }
/* Who waits for what is there now has to see it before something else takes its place: the other SH-2 may have put it there just now,
 * or the 68000, whose time does not go on between two jumps of its translated programs */
static void listen(int r) {
	int k = fresh >> r & 1; if (k) fresh = 0;
	for (int i = 0; i < 2; i++) if (sh2[i].waits ? !still(&sh2[i]) : k && !sh2[i].asleep) sh2_run(&sh2[i], 200);
}
/* Some do not ask if an SH-2 is done with the last word before they put the next one over it, they know how long it takes (Virtua Racing: 40 lines).
 * So who has answered each time and has not yet this time gets what it has missed by its slower clock, until it does.
 * Most put a new word there without waiting for anything. After eight times for nothing it is left alone, that time is missing elsewhere (Star Wars) */
static u16 mine[8]; static u32 when[8]; static u8 answers, vain[8];      /* what the 68000 has put where and when, and bits for the words that are answered */
static void answered(int r, u32 v) {
	u32 now = main_time(); int past = (int)(now - when[r]), b = 1 << r;
	if (mars_comm[r] != mine[r]) answers |= b;
	else if (answers & b && past > 10 * 1464 && vain[r] < 8) {
		int ran = 0; answers &= ~b;
		if (m.booted && mars_clock < 256) for (int left = ((past < 262 * 1464 ? past : 262 * 1464) >> 8) * (256 - mars_clock); left > 0 && mars_comm[r] == mine[r] && !(still(&sh2[0]) & still(&sh2[1])); left -= 400, ran = 1)
			for (int i = 0; i < 2; i++) if (!still(&sh2[i])) sh2_run(&sh2[i], 400);
		for (int i = 0; i < 2; i++) { int k = (int)(sh2[i].done - m.now); if (k > 0) sh2_back(&sh2[i], k); }      /* that was not in advance */
		if (mars_comm[r] != mine[r]) { answers |= b; vain[r] = 0; } else vain[r] += ran;
	}
	mine[r] = v; when[r] = now;
}
/* Who waits in the interrupt of the picture until the next one is there would never come back to the program (Chaotix) */
int mars_late(void) { return mars_on && mars_clock < 256 && in_irq && (int)(main_time() - in_irq) < (cpu_main.flag_I >= 6 ? 262 * 1464 : 262 * 1464 / 4); }
static int hasty;                                /* NBA Jam */
static void run_until(u32 t) {
	int d; settle();
	/* No new picture for a while: it loads something. That may not take as long as it likes (T-Mek gives up after 200 pictures), so the SH-2 have
	 * their whole clock, for five seconds at the most */
	int quiet = (int)(m.now - swapped), clock = quiet > 50 * 262 * 1464 && quiet < 350 * 262 * 1464 ? 256 : mars_clock;
	/* The same after the first command for a while: the 68000 may not ask if the work is done but count the pictures (WWF Raw) */
	for (int i = 0; i < 2; i++) clocks[i] = m.now - rush[i] < 24 * 262 * 1464 || m.now - rush[0] < 24 * 262 * 1464 ? 256 : clock;      /* it also waits for the second SH-2 then */
	while ((d = (int)(t - m.now)) > 0) {
		int n = d, a = still(&sh2[0]), b = still(&sh2[1]), least = STEP / 2;
		if (!(a & b)) { int most = a | b ? STEP / 2 : STEP; if (mars_clock < 160) most *= mars_clock < 64 && !(a | b) ? 4 : 2;      /* who is slow does the same in a longer step */
			/* One SH-2 has something for the other and takes it back after 500 cycles. Such short steps are too slow for the rest */
			if (hasty && a | b) { most = 300 * 256 / (clocks[0] > clocks[1] ? clocks[0] : clocks[1]); if (most > STEP) most = STEP; if (least > most) least = most; }
			if (n > most) n = most; }
		if (pwm_runs() && (m.mask[0] | m.mask[1]) & W_PWM) {
			int each = m.pwm_ctl >> 8 & 15, k = (int)(m.pwm_at - m.now) + pwm_len() * (m.pwm_left > 0 ? m.pwm_left : 1);
			places = POLL && each && each < 3 ? 2 + BATCH : 3; if (places - 3 > m.held) k += pwm_len() * each * (places - 3 - m.held); if (k < 1) k = 1; if (n > k) n = k; }
		u32 to = m.now + n;
		for (int i = 0; i < 2; i++) {
			Sh2 *s = &sh2[i]; if (!m.booted) { s->done = to; continue; }
			if ((s->chip[0x10] & 0x8E) | (s->chip[0x80] & 0x20)) sh2_timers(s);
			if (to != t && !(m.mask[i] & W_PWM) && (int)(to - s->done) < least) continue;      /* short steps are only for who gets the interrupts of the sound */
			if (letter && letter != i + 1) {      /* interrupts of the sound come many at once here: they must not keep it from the letter */
				letter = 0; for (int q = 0; q < 16 && ((m.want[i] & m.mask[i] & W_PWM) || m.owed[i] > 0); q++) sh2_run(s, 200);
				sh2_run(s, 600);
			}
			int k = (int)(to - s->done); if (k > 0) { if (still(s)) { if (s->waits == 3) sh2_rests(s, k); s->done = to; } else { int c = k * clocks[i] >> 8, r = sh2_run(s, c); s->done = to + (r > c ? r - c : 0); } }
		}
		m.now = to; fresh = 0; pwm_until(to);
	}
}
void mars_line(int line) {
	if (line < vdp.lines && line < 240) { mars_picture.mode[line] = mars_on ? m.mode & 3 : 0; mars_picture.shift[line] = m.shift; if (line == 100) mars_picture.pri = m.mode >> 7 & 1; }
	if ((line & (mars_clock < 64 ? 7 : mars_clock < 160 ? 3 : 1)) == (mars_clock < 64 ? 7 : mars_clock < 160 ? 3 : 1) || line + 2 >= vdp.lines && line <= vdp.lines || line == vdp.total - 1 || (m.mask[0] | m.mask[1]) & W_H) run_until(frame_at + (line + 1) * 1464);
	if (line < vdp.lines || m.hen) { if (--m.hline < 0) { m.hline = m.hcount; for (int i = 0; i < 2; i++) if (mars_clock == 256 || SH2_LEVEL(&sh2[i]) < 10 && !(m.want[i] & W_H)) m.want[i] |= W_H & m.mask[i]; irls(); } } else m.hline = m.hcount;
	if (line == vdp.total - 1) frame_at += vdp.total * 1464;
	if (line == vdp.total - 1) { int c = pwm_len(); pwm_rate = pwm_runs() ? 23011361 / c : pwm_rate; }
}
void mars_vblank(int on) {
	mars_sync(); m.vblank = on;
	if (!on) return;
	MarsPicture *p = &mars_picture; p->ram = dram[m.fs]; p->lines = vdp.lines; p->mixed = 0; for (int y = 1; y < p->lines; y++) if (p->mode[y] != p->mode[0]) p->mixed = 1;
	memcpy(p->colour, m.cram, 512); picture.overlay = mars_on; mars_show();
	swap(); for (int i = 0; i < 2; i++) if (mars_clock == 256 || SH2_LEVEL(&sh2[i]) < 12) m.want[i] |= W_V & m.mask[i];      /* the same for an SH-2 that is still in this interrupt (T-Mek) */
	irls();
}
void mars_runs(int y, u8 *line) {
	u16 *p = mars_picture.ram; u32 at = p[y]; int x = 0; while (x < 320) { u32 v = p[at++ & 0xFFFF]; int n = (v >> 8) + 1; if (n > 320 - x) n = 320 - x; memset(line + x, v, n); x += n; }
}
void mars_reset(void) {
	settle();
	memset(&m, 0, sizeof m); memset(mars_comm, 0, sizeof mars_comm); m.cd = md.kind & MD_CD; mars_on = 0; frame_at = 0; pwm_count = 0; memset(&mars_picture, 0, sizeof mars_picture); picture.overlay = 0;
	in_irq = 0; again[0] = again[1] = 0; answers = 0; memset(vain, 0, sizeof vain); swapped = asked[0] = asked[1] = m.now; rush[0] = rush[1] = m.now - (1u << 30);
	const u16 *name = (const u16 *)md.rom + 0x90; hasty = !m.cd && md.rom_size > 0x200 && name[0] == ('N' << 8 | 'B') && name[1] == ('A' << 8 | ' ') && name[2] == ('J' << 8 | 'A');
	mars_swaps++; memset(sdram, 0, 0x40000); sh2_flush(); memset(dram[0], 0, 0x20000); memset(dram[1], 0, 0x20000); mars_picture.ram = dram[0];
	if (page0) {
		memcpy(page0, md.rom, md.rom_size < 0x10000 ? md.rom_size : 0x10000);
		page0[0] = page0[1] = 0;                 /* the adapter has no stack there, and Shadow Squadron draws things that are not there yet from address 0 */
		for (int i = 1; i < 64; i++) { u32 to = 0x880200 + (i - 1) * 6; page0[i * 2] = to >> 16; page0[i * 2 + 1] = to; }
		/* games call the ROM of the adapter at C0 to write D0 to the switch of the cartridge at (A1), with the cartridge in its old place meanwhile */
		static const u16 bank[] = { 0x08F9, 0x0000, 0x00A1, 0x5107, 0x1280, 0x08B9, 0x0000, 0x00A1, 0x5107, 0x4E75 }; memcpy(page0 + 0x60, bank, sizeof bank);
	}
	for (int i = 0; i < 2; i++) {
		Sh2 *s = &sh2[i]; sh2_reset(s); ctl();
		for (u32 k = 0; k <= 0x20000000; k += 0x20000000) {
			for (u32 a = 0; a < 0x02000000; a += 0x40000) sh2_map(s, k + 0x06000000 + a, sdram, 0x40000, 3);
			if (!m.cd) for (u32 a = 0; a < 0x400000; a += 0x10000) sh2_map(s, k + 0x02000000 + a, a < md.rom_size ? md.rom + a : NULL, 0x10000, 1);
		}
	}
	map_frame();
}
int mars_init(void) {
	if (sh2_init()) return -1;
#ifdef M68K_JIT
	m68k_port = 0xA15112; m68k_port_to = fifo_straight;
#endif
	sdram = (u16 *)sh2_memory;
	for (int i = 0; i < 2; i++) if (!dram[i] && !(dram[i] = aligned_alloc(4096, 0x20000))) return -1;
	if (!(md.kind & MD_CD) && !page0 && !(page0 = aligned_alloc(4096, 0x10000))) return -1;
	return 0;
}
char *mars_trace(void) {
	static char t[600]; extern int sprintf(char *, const char *, ...); char *o = t;
	o += sprintf(o, "32X: adapter %04x booted %d mode %02x fs %d comm", m.adapter, m.booted, m.mode, m.fs); for (int i = 0; i < 8; i++) o += sprintf(o, " %04x", mars_comm[i]);
	for (int i = 0; i < 2; i++) o += sprintf(o, "\n  SH-2 %d: pc %08lx pr %08lx sr %03lx sp %08lx vbr %08lx mask %x want %x r0 %08lx asleep %d", i, sh2[i].pc, sh2[i].pr, sh2[i].sr | sh2[i].t, sh2[i].r[15], sh2[i].vbr, m.mask[i], m.want[i], sh2[i].r[0], sh2[i].asleep);
	return t;
}
/* ---- saved states */
void mars_state(State *s) {
	settle(); int load = s->mode == STATE_LOAD; state(s, sh2_memory, SH2_MEMORY); for (int i = 0; i < 2; i++) state(s, dram[i], 0x20000); if (page0) state(s, page0, 0x100);
	STATE(s, m); STATE(s, mars_comm); STATE(s, frame_at); STATE(s, places); STATE(s, mars_on); STATE(s, pwm_rate);
	static Sh2 keep; static MarsPicture p; p = mars_picture; p.ram = NULL; STATE(s, p); int shown = mars_picture.ram == dram[1]; STATE(s, shown); if (load) { mars_picture = p; mars_picture.ram = dram[shown & 1]; }
	for (int i = 0; i < 2; i++) {
		Sh2 *c = &sh2[i]; keep = *c; keep.hash = NULL; keep.map = NULL; keep.cache = NULL; keep.wait = NULL; keep.waits = 0; STATE(s, keep);
		if (load) { keep.hash = c->hash; keep.map = c->map; keep.cache = c->cache; keep.id = i; *c = keep; }
	}
	if (!load) return;
	in_irq = 0; again[0] = again[1] = 0; answers = 0; memset(vain, 0, sizeof vain); swapped = asked[0] = asked[1] = m.now; rush[0] = rush[1] = m.now - (1u << 30);
	mars_swaps++; memset(polls, 0, sizeof polls); pwm_count = 0; picture.overlay = mars_on; sh2_flush(); map_frame(); if (m.adapter & 1) map_main();
}
