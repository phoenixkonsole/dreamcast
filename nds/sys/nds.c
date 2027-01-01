/* Starts a game, and lets both processors, the lines of the picture and the timers take turns.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "nds.h"
u64 now_base; int line, hblank; u32 frame_no; int stat_wants(int k, int bit); int stat_line(int k);
void disk_patch(u32 at, u32 size);

static void slice(u64 to) {                         /* both, up to this time */
	u32 n = to - now_base; Cpu *c = &arm9; stats.slices++;
	for (int k = 0; k < 2; k++, c = &arm7) {
		/* one who waited a long time (swi 3) or did much at once owes it */
		c->budget = (k ? n : n * 2); c->left = c->left < 0 ? c->budget + c->left : c->budget;
		if (c->left > 0) cpu_run(c);
		if (c->halted && c->left > 0) c->left = 0;
	}
	now_base = to; timers_run(to);
}
static void until(u64 to) {
	while (now_base < to) { u64 t = timers_next(), e = to; if (t <= now_base) { timers_run(now_base); t = timers_next(); } if (t < e) e = t; if (e < now_base + 64) e = now_base + 64 < to ? now_base + 64 : to; if (e > now_base + 1100) e = now_base + 1100; slice(e); }
}
void nds_frame(void) {
	for (line = 0; line < LINES; line++) {
		u64 from = now_base; hblank = 0;
		if (line < 192) { gpu_line(line); dma_start(DMA_LINE, 1); }
		if (line == 192) {
			gpu_picture(); gx_swap(); for (int k = 0; k < 2; k++) if (stat_wants(k, 0)) irq(k ? &arm7 : &arm9, I_VBLANK);
			dma_start(DMA_VBLANK, 1); dma_start(DMA_VBLANK, 0); sound_frame();
		}
		for (int k = 0; k < 2; k++) if (stat_wants(k, 2) && stat_line(k) == line) irq(k ? &arm7 : &arm9, I_VCOUNT);
		until(from + 1606); hblank = 1;
		for (int k = 0; k < 2; k++) if (stat_wants(k, 1)) irq(k ? &arm7 : &arm9, I_HBLANK);
		if (line < 192) dma_start(DMA_HBLANK, 1);
		until(from + LINE_CYCLES);
	}
	line = 0; frame_no++;
}
static int load(Cpu *c, const u32 *h) {             /* rom offset, entry, address, size */
	u32 at = h[0], to = h[2], n = h[3]; if (n > 4u << 20) return -1;
	while (n) { u32 k = n; u8 *p = mem_at(c, to, &k, 1); if (!p) return -1; if (k > n) k = n; if (rom_read(at, p, k)) return -1; at += k; to += k; n -= k; }
	return 0;
}
int nds_load(void) {
	static u32 h[128]; u8 *b = (u8 *)h; mem_init(); memset(main_ram, 0, MAIN_SIZE); memset(itcm, 0, 0x8000); memset(dtcm, 0, 0x4000); memset(wram, 0, 0x8000); memset(wram7, 0, 0x10000);
	for (int k = 0; k < 2; k++) { Cpu *c = k ? &arm7 : &arm9; memset(c, 0, sizeof *c); c->nine = !k; c->bias = k ? 0x20000000 : 0; c->mode = 31; c->fz = 1; }
	arm9.control = 0x00052078; arm9.dtcm_reg = 0x027C000A; arm9.itcm_reg = 0x20; mem_reset(); tcm_set(); gx_reset(); gpu_reset(); sound_reset(); now_base = 0; frame_no = 0;
	if (rom_read(0, h, 512)) return -1; if (h[11] > 4u << 20 || !h[11] || h[15] > 4u << 20) return -1;
	if (load(&arm9, h + 8) || load(&arm7, h + 12)) return -1;
	memcpy(main_ram + 0x3FFE00, h, 0x170); u32 id = rom_size > 8u << 20 ? 0x00000FC2 : 0x000007C2; R32(main_ram + 0x3FF800) = R32(main_ram + 0x3FF804) = R32(main_ram + 0x3FFC00) = R32(main_ram + 0x3FFC04) = id; R16(main_ram + 0x3FF850) = 0x5835; R16(main_ram + 0x3FFC10) = 0x5835; R16(main_ram + 0x3FFC40) = 1; R16(main_ram + 0x3FF808) = R16(main_ram + 0x3FFC08) = R16(b + 0x15E); R16(main_ram + 0x3FF80A) = R16(main_ram + 0x3FFC0A) = R16(b + 0x6C);
	extern void settings_to(u8 *p); settings_to(main_ram + 0x3FFC80); disk_patch(h[10], h[11]);
	static const u32 sp[2][3] = { { 0x03002F7C, 0x03003F80, 0x03003FC0 }, { 0x0380FD80, 0x0380FF80, 0x0380FFC0 } };
	for (int k = 0; k < 2; k++) { Cpu *c = k ? &arm7 : &arm9; c->r[13] = sp[k][0]; c->r13[2] = sp[k][1]; c->r13[3] = sp[k][2]; u32 e = h[k ? 13 : 9]; c->r[12] = c->r[14] = e; c->thumb = e & 1; c->r[15] = e & ~1u; }
	return 0;
}
