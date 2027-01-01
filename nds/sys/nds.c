/* Starts a game, and lets both processors, the lines of the picture and the timers take turns.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "nds.h"
u64 now_base; int line, hblank; u32 frame_no; int stat_wants(int k, int bit); int stat_line(int k);
void disk_patch(u32 at, u32 size);

static u64 line_from; int line_late(Cpu *c) { return now(c) - line_from >= 1606; }       /* behind the 256 dots of a line */
/* Programs that wait without telling the processor: they go round through many functions. Now and then one is followed step by step. If it comes back to
 * where it was with every register and all it wrote the same, nothing but an interrupt or the other processor will ever change that: it may sleep a while */
#define NAP (24 * LINE_CYCLES)
static struct { u64 until, next; u32 gap, pc, sp, often, round; int sure, known, counts, missed; u32 state[22], at[2]; } nap[2]; void watch_reads(Cpu *c, int on); int watch_still(Cpu *c, const u32 *but, int n);  void nap_over(int nine) { if (nap[nine].until > now_base) { nap[nine].until = nap[nine].next = 0; cpu_end_slice(nine ? &arm7 : &arm9); } }      /* the other one has said something */ void watch_start(void); int watch_same(Cpu *c, int *n, u32 *at);
static inline int naps(Cpu *c) { return now_base < nap[c->nine].until && !(c->ie & c->iff); }
static void state(Cpu *c, u32 *r) { memcpy(r, c->r, 64); r[16] = c->fn & 0x80000000; r[17] = !c->fz; r[18] = c->fc; r[19] = c->fv; r[20] = c->thumb; r[21] = c->mode | c->irq_off << 8 | c->ime << 9; }
static void nap_try(Cpu *c) {
	__typeof__(*nap) *p = &nap[c->nine]; if (c->halted || now_base < p->next || c->ie & c->iff) return;
	if (p->known) {                                 /* is it back where it was shown that nothing can happen, and is all it reads the same? */
		u32 s[22]; int i = 0, hit = 0; const int most = p->round * 2; for (; i <= most && !c->halted && c->left > -3000; i++) { if (c->r[15] == p->state[15] && c->r[13] == p->state[13]) { state(c, s); if (!memcmp(s, p->state, sizeof s) && watch_still(c, p->at, p->counts)) { hit = 1; break; } } arm_step(c); }
		stats.steps += i; if (hit) { for (int k = 0; k < p->counts; k++) wr32(c, p->at[k], rd32(c, p->at[k]) + (NAP * 4 << c->nine) / p->known); stats.naps++; p->missed = 0; p->until = p->next = now_base + NAP * 4; if (c->left > 0) c->left = 0; return; }
		if (++p->missed < 5) { p->next = now_base + (LINE_CYCLES << p->missed); return; } p->known = 0; p->often = 0; }
	/* compared is where the stack is shortest, in the outermost of the functions: within the others numbers that count may lie in registers */
	u32 r[22], g[22], top = 0, top_pc = 0, at[2]; int same = 0, n = 0, rounds = 0, from = 0, taken = 0, began = 0, i; watch_start(); watching = 0;
	int look = 700, most = 1900; if (p->often) most = p->round * 3 + 60, look = 1, top = p->sp, top_pc = p->pc;      /* it is known from the last time */
	for (i = 0; i < look + most && !c->halted && c->left > -6000; i++) {
		if (i < look ? !i : !taken && c->r[15] == top_pc && c->r[13] == top) { state(c, r); from = c->left; taken = i > 0; began = i; watch_start(); watch_reads(c, 1); }
		arm_step(c); if (look > 1 && i < look && c->r[13] > top) top = c->r[13], top_pc = c->r[15];
		if (watch_bad) break;
		if (c->r[15] == r[15] && c->r[13] == r[13]) { state(c, g); if (!memcmp(r, g, sizeof r)) { if ((same = watch_same(c, &n, at))) break; from = c->left; began = i; watch_start(); watch_reads(c, 1); } }
	}
	stats.steps += i; watching = 0; const u32 nap_ = p->often > 4 || p->sure == 8 ? NAP * 4 : NAP; watch_reads(c, 0); if (same) p->round = i - began + 1;
	/* a program that counts its rounds may also have a certain number of them to do: it has to be seen some times. Then the counter goes on as if it ran */
	const int n_ = n; if (same == 2) { if (p->sure < 8) { p->sure++; p->gap = 0; p->next = now_base + 10 * LINE_CYCLES; return; } if (from > c->left) for (rounds = (nap_ << c->nine) / (from - c->left); n--; ) wr32(c, at[n], rd32(c, at[n]) + rounds); } else if (!same && p->sure && p->gap > 2) p->sure--;
	if (same) { p->missed = 0; p->known = from > c->left ? from - c->left : 1; p->counts = same == 2 ? n_ : 0; p->at[0] = at[0]; p->at[1] = at[1]; memcpy(p->state, r, sizeof r); stats.naps++; p->often = taken || p->often ? p->often + 1 : 0; if (taken) p->pc = top_pc, p->sp = top; p->gap = 0; p->until = now_base + nap_; p->next = p->until; if (c->left > 0) c->left = 0; return; }
	const int good = p->often || (p->sure == 8 && !p->gap); p->often = 0; if (good) { p->gap = 2; p->next = now_base + 2 * LINE_CYCLES; return; }
	if (p->gap == 2) p->gap = 0; p->gap = p->gap ? p->gap < 700 ? p->gap * 2 : p->gap : 20; p->next = now_base + p->gap * LINE_CYCLES;
}
static inline int rests(Cpu *c) { if (naps(c)) return c->left >= 0; return c->halted && !(c->ie & c->iff && c->halted == 1) && c->left >= 0; }
static void slice(u64 to) {                         /* both, up to this time */
	u32 n = to - now_base; Cpu *c = &arm9; stats.slices++;
	for (int k = 0; k < 2; k++, c = &arm7) {
		/* one who waited a long time (swi 3) or did much at once owes it */
		c->budget = (k ? n : n * 2); c->left = c->left < 0 ? c->budget + c->left : c->budget;
		if (c->left > 0) { if (naps(c)) c->left = 0; else { nap_try(c); if (c->left > 0) cpu_run(c); } }
		if (c->halted && c->left > 0) c->left = 0;
	}
	now_base = to; if (to >= timers_due) timers_run(to);
}
/* If one of them waits for an interrupt, the other need not be stopped so often: nobody is there to notice */
static void until(u64 to) {
	while (now_base < to) {
		u64 t = timers_irq; if (t <= now_base) { timers_run(now_base); t = timers_irq; } u64 e = to; if (t < e) e = t; const int r9 = rests(&arm9), r7 = rests(&arm7);
		if (r9 && r7) { now_base = e; arm9.left = arm7.left = arm9.budget = arm7.budget = 0; if (e >= timers_due) timers_run(e); continue; }
		if (e < now_base + 64) e = now_base + 64 < to ? now_base + 64 : to; if (!r9 && !r7 && e > now_base + 1100) e = now_base + 1100; slice(e);
	}
}
void nds_frame(void) {
	for (line = 0; line < LINES; line++) {
		u64 from = line_from = now_base; hblank = 0;
		if (line < 192) { gpu_line(line); dma_start(DMA_LINE, 1); }
		if (line == 192) {
			gpu_picture(); gx_swap(); for (int k = 0; k < 2; k++) if (stat_wants(k, 0)) { if (nap[!k].until > now_base) nap[!k].until = nap[!k].next = 0; irq(k ? &arm7 : &arm9, I_VBLANK); }
			dma_start(DMA_VBLANK, 1); dma_start(DMA_VBLANK, 0); sound_frame();
		}
		for (int k = 0; k < 2; k++) if (stat_wants(k, 2) && stat_line(k) == line) irq(k ? &arm7 : &arm9, I_VCOUNT);
		if (line_matters()) {
			until(from + 1606); hblank = 1;
			for (int k = 0; k < 2; k++) if (stat_wants(k, 1)) irq(k ? &arm7 : &arm9, I_HBLANK);
			if (line < 192) dma_start(DMA_HBLANK, 1);
		}
		until(from + LINE_CYCLES);
	}
	line = 0; frame_no++;
#ifdef CHECKSUMS                                    /* to see where two versions begin to differ */
	u32 a = 0, b = 0; for (u32 i = 0; i < MAIN_SIZE / 4; i++) a = (a << 1 | a >> 31) + ((u32 *)main_ram)[i]; for (int i = 0; i < 16; i++) b = b * 33 + arm9.r[i] * 7 + arm7.r[i]; if (frame_no >= CHECKSUMS) say("sum %u: %08x %08x pc %08x %08x", frame_no, a, b, arm9.r[15], arm7.r[15]);
#endif
}
static int load(Cpu *c, const u32 *h) {             /* rom offset, entry, address, size */
	u32 at = h[0], to = h[2], n = h[3]; if (n > 4u << 20) return -1;
	while (n) { u32 k = n; u8 *p = mem_at(c, to, &k, 1); if (!p) return -1; if (k > n) k = n; if (rom_read(at, p, k)) return -1; at += k; to += k; n -= k; }
	return 0;
}
int nds_load(void) {
	static u32 h[128]; u8 *b = (u8 *)h; mem_init(); memset(main_ram, 0, MAIN_SIZE); memset(itcm, 0, 0x8000); memset(dtcm, 0, 0x4000); memset(wram, 0, 0x8000); memset(wram7, 0, 0x10000);
	for (int k = 0; k < 2; k++) { Cpu *c = k ? &arm7 : &arm9; memset(c, 0, sizeof *c); c->nine = !k; c->bias = k ? 0x20000000 : 0; c->mode = 31; c->fz = 1; }
	arm9.control = 0x00052078; arm9.dtcm_reg = 0x027C000A; arm9.itcm_reg = 0x20; mem_reset(); tcm_set(); gx_reset(); gpu_reset(); sound_reset(); now_base = 0; memset(nap, 0, sizeof nap); frame_no = 0;
	if (rom_read(0, h, 512)) return -1; if (h[11] > 4u << 20 || !h[11] || h[15] > 4u << 20) return -1;
	if (load(&arm9, h + 8) || load(&arm7, h + 12)) return -1;
	memcpy(main_ram + 0x3FFE00, h, 0x170); u32 id = rom_size > 8u << 20 ? 0x00000FC2 : 0x000007C2; R32(main_ram + 0x3FF800) = R32(main_ram + 0x3FF804) = R32(main_ram + 0x3FFC00) = R32(main_ram + 0x3FFC04) = id; R16(main_ram + 0x3FF850) = 0x5835; R16(main_ram + 0x3FFC10) = 0x5835; R16(main_ram + 0x3FFC40) = 1; R16(main_ram + 0x3FF808) = R16(main_ram + 0x3FFC08) = R16(b + 0x15E); R16(main_ram + 0x3FF80A) = R16(main_ram + 0x3FFC0A) = R16(b + 0x6C);
	extern void settings_to(u8 *p); settings_to(main_ram + 0x3FFC80); disk_patch(h[10], h[11]);
	static const u32 sp[2][3] = { { 0x03002F7C, 0x03003F80, 0x03003FC0 }, { 0x0380FD80, 0x0380FF80, 0x0380FFC0 } };
	for (int k = 0; k < 2; k++) { Cpu *c = k ? &arm7 : &arm9; c->r[13] = sp[k][0]; c->r13[2] = sp[k][1]; c->r13[3] = sp[k][2]; u32 e = h[k ? 13 : 9]; c->r[12] = c->r[14] = e; c->thumb = e & 1; c->r[15] = e & ~1u; }
	return 0;
}
