/* The video chip of the Xbox (NV2A) from the side of the program: registers, the list of commands that it fetches by itself, interrupts.
 * What it draws is in gpu.c. This is the place of the driver: Direct3D is a part of every game there, and homebrew does without it,
 * but all of them write the same commands. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include "krnl.h"
#include "nv2a.h"
struct NvStats nv_stats;
static u32 *page[4096];                             /* registers that somebody wrote: 4 KB each */
static u32 *reg(u32 a, int make) { u32 **p = &page[a >> 12 & 4095]; if (!*p) { static u32 none; if (!make) { none = 0; return &none; } *p = calloc(1, 4096); if (!*p) { none = 0; return &none; } } return *p + ((a & 4095) >> 2); }
#define REG(a) (*reg(a, 1))
#define PMC_INTR_EN 0x140
#define PGRAPH_INTR 0x400100
#define PRAMIN 0x700000
static u32 get, put, back, vblank, trap, crtc; static int running; static u8 object[8];
static u32 flip_read, flip_write, flip_mod = 2, semaphore, notify, report;
void nv_reset(void) {
	for (int i = 0; i < 4096; i++) { free(page[i]); page[i] = NULL; }
	get = put = back = vblank = trap = crtc = 0; running = 0; memset(object, 0, sizeof object); flip_read = flip_write = 0; flip_mod = 2; semaphore = notify = report = 0;
	REG(0) = 0x02A000A1; REG(0x200) = ~0u; REG(0x100200) = 0x03070103; REG(0x100204) = 0x11448000; REG(0x680500) = 0x00011C01; REG(0x680504) = 0x0003C20D; REG(0x101000) = 0x803D4401; REG(0x400720) = 1; REG(0x680600) = 0x00101110;
	gpu_reset();
}
/* objects lie in a part of the memory that only the chip has; a table leads from their names to them */
static u32 find(u32 h) {
	u32 at = PRAMIN + ((*reg(0x2210, 0) & 0x1F0) << 8); static u32 last, where; if (!h) return 0; if (last == h && where && *reg(where, 0) == h) return (*reg(where + 4, 0) & 0xFFFF) << 4;
	for (int i = 0; i < 1024; i++) if (*reg(at + i * 8, 0) == h) { last = h; where = at + i * 8; return (*reg(where + 4, 0) & 0xFFFF) << 4; }
	return 0;
}
u32 nv_ramht(u32 h) { u32 o = find(h); return o ? *reg(PRAMIN + o, 0) & 0xFF : 0; }
u32 dma_base(u32 h) { u32 o = find(h); return o ? ((*reg(PRAMIN + o + 8, 0) & ~0xFFFu) | *reg(PRAMIN + o, 0) >> 20) & 0x0FFFFFFF : 0; }

/* ---- the engines for copies */
static u32 m2m[16], blit[32], surf_format, surf_pitch, surf_from, surf_to, surf_dma[2];
static void copy_lines(u32 from, u32 to, int pf, int pt, u32 n, u32 lines) { for (; lines--; from += pf, to += pt) if ((from & MASK) + n <= RAM_SIZE && (to & MASK) + n <= RAM_SIZE) memmove(GP(to), GP(from), n); }
static void m2mf(u32 m, u32 v) {
	static u32 in, out; if (m == 0x184) in = dma_base(v); else if (m == 0x188) out = dma_base(v); else if (m >= 0x30C && m < 0x32C) m2m[(m - 0x30C) >> 2] = v;
	if (m == 0x328) copy_lines(in + m2m[0], out + m2m[1], m2m[2], m2m[3], m2m[4], m2m[5]);
}
static void surfaces(u32 m, u32 v) { switch (m) { case 0x184: surf_dma[0] = dma_base(v); break; case 0x188: surf_dma[1] = dma_base(v); break; case 0x300: surf_format = v; break; case 0x304: surf_pitch = v; break; case 0x308: surf_from = v; break; case 0x30C: surf_to = v; break; } }
static void image_blit(u32 m, u32 v) {
	if (m >= 0x300 && m < 0x310) blit[(m - 0x300) >> 2] = v;
	if (m == 0x308) { int b = surf_format >= 6 ? 4 : surf_format >= 2 ? 2 : 1; u32 pf = surf_pitch & 0xFFFF, pt = surf_pitch >> 16; copy_lines(surf_dma[0] + surf_from + (blit[0] >> 16) * pf + (blit[0] & 0xFFFF) * b, surf_dma[1] + surf_to + (blit[1] >> 16) * pt + (blit[1] & 0xFFFF) * b, pf, pt, (v & 0xFFFF) * b, v >> 16); }
}

/* ---- commands */
static u32 irq_graph(void) { return *reg(PGRAPH_INTR, 0) & *reg(0x400140, 0); }
static void method(u32 sub, u32 m, u32 v) {
	if (!m) { object[sub] = nv_ramht(v); return; }
	if (m == 0x100) { if (v) { REG(PGRAPH_INTR) |= 1 << 20; REG(0x400108) = 1; REG(0x400704) = m | sub << 16; REG(0x400708) = v; REG(0x40014C) = object[sub]; trap = 1; cpu.look = 1; } return; }
	switch (object[sub]) {
	case 0x39: m2mf(m, v); return; case 0x62: surfaces(m, v); return; case 0x9F: case 0x5F: image_blit(m, v); return;
	case 0x97: break; default: if (m == 0x310) REG(0x400B10) = v; return;      /* Direct3D marks how far the chip came, and looks for it in that register */
	}
	switch (m) {
	case 0x120: flip_read = v; return; case 0x124: flip_write = v; return; case 0x128: flip_mod = v ? v : 1; return; case 0x12C: flip_write = (flip_write + 1) % flip_mod; gpu_flip(~0u); return;
	case 0x130: trap = flip_read == flip_write ? 2 : 0; return;
	case 0x180: notify = dma_base(v); return; case 0x1A4: semaphore = dma_base(v); return; case 0x1A8: report = dma_base(v); return;
	case 0x1D6C: REG(0x401D6C) = v; return; case 0x1D70: { u32 a = semaphore + *reg(0x401D6C, 0); if ((a & MASK) < RAM_SIZE) G32(a) = v; return; }
	case 0x17D0: { u32 a = report + (v & 0xFFFFFF); u64 t = now_us() * 1000; if ((a & MASK) < RAM_SIZE - 16) { G32(a) = t; G32(a + 4) = t >> 32; G32(a + 8) = 20000; G32(a + 12) = 0; } return; }
	case 0x1D8C: REG(0x401A88) = v; break; case 0x1D90: REG(0x40186C) = v; break;
	}
	gpu_method(m, v);
}
void nv_run(u32 g, u32 p) { (void)g; (void)p; }
static void fetch(void) {
	if (running || trap || !(*reg(0x400720, 0) & 1)) return; running = 1;     /* the bit is off while an interrupt is being looked after */ u32 n = 0;
	while (get != put && !trap) {
		u32 at = get & 0x0FFFFFFC; if ((at & MASK) >= RAM_SIZE) { LOG("the list of the chip leaves the memory: %08x\n", get); get = put; break; }
		u32 w = A32(at);
		if ((w & 0xE0000003) == 0x20000000) { get = w & 0x1FFFFFFC; if (n++ > 1000000) break; continue; }
		if ((w & 3) == 1) { get = w & 0x0FFFFFFC; if (n++ > 1000000) break; continue; }
		if ((w & 3) == 2) { back = get + 4; get = w & 0x0FFFFFFC; continue; }
		if (w == 0x00020000) { get = back; continue; }
		u32 k = w >> 18 & 0x7FF, sub = w >> 13 & 7, m = w & 0x1FFC, step = w >> 30 & 1 ? 0 : 4; get += 4; nv_stats.words += k + 1;
		if ((w & 0xA0000003) && w) { static int told; if (!told++) say("unknown command %08x for the video chip at %08x\n", w, at); }
		/* nearly everything is for the 3D engine, and nothing that stops the list */
		if (object[sub] == 0x97 && m >= 0x200 && m != 0x17D0 && (m + k * step <= 0x1D6C || m >= 0x1D94) && (get & MASK) + k * 4 <= RAM_SIZE) { gpu_methods(m, step, &A32(get), k); get += k * 4; continue; }
		for (; k && !trap; k--, m += step) { u32 v = A32(get & 0x0FFFFFFC); get += 4; method(sub, m, v); }
		if (trap && k > 1) { LOG("a stop inside of a command\n"); }
	}
	running = 0;
}
/* the list stops at a command that the program has an interrupt for */
int nv_hold(void) { return trap; }
void nv_poll(void) { if (trap == 1 && !(*reg(PGRAPH_INTR, 0) & 1 << 20)) trap = 0; if (trap == 2 && flip_read != flip_write) trap = 0; if (get != put && !trap) fetch(); }
void hw_vblank(void) { vblank = 1; cpu.look = 1; }
static u32 pending(void) { return (irq_graph() ? 1 << 12 : 0) | (vblank && *reg(0x600140, 0) & 1 ? 1 << 24 : 0); }
int nv_irq(void) { return *reg(PMC_INTR_EN, 0) & 1 && pending(); }
u32 nv_screen(void) { return crtc; }

u32 nv_read(u32 a) {
	a &= 0xFFFFFC;
	if (a >= 0x800000) { u32 o = a & 0xFFFF; if (o == 0x40) return put; if (o == 0x44) { nv_poll(); return get; } return 0; }
	switch (a) {
	case 0x100: return pending(); case 0x2100: return 0; case 0x2400: return 0x10; case 0x3214: nv_poll(); return get == put ? 0x10 : 0; case 0x3220: nv_poll(); return (*reg(a, 0) & ~0x10u) | (get != put && !trap ? 0x10 : 0);
	case 0x3240: return put; case 0x3244: nv_poll(); return get; case 0x400700: nv_poll(); return 0; case 0x400710: return flip_write << 20 | flip_read << 24 | flip_mod << 28;
	case 0x600100: return vblank; case 0x600800: return crtc; case 0x600808: return (u32)(now_us() * 3 / 95 % 525); case 0x100410: return *reg(a, 0) & ~0x10000u;
	case 0x9400: return (u32)(now_us() * 1000) & ~31u; case 0x9410: return (u32)(now_us() * 1000 >> 32); case 0x6013D8: return now_us() % 16667 < 800 ? 8 << 16 | 8 << 8 : 0;
	}
	return *reg(a, 0);
}
void nv_write(u32 a, u32 v) {
	a &= 0xFFFFFC;
	if (a >= 0x800000) { if ((a & 0xFFFF) == 0x40) { put = v & 0x0FFFFFFC; if (put != get) cpu.look = 1; } else if ((a & 0xFFFF) == 0x44) get = v & 0x0FFFFFFC; return; }
	switch (a) {
	case 0x600100: if (v & 1) vblank = 0; return; case 0x600800: crtc = v & 0x03FFFFFF; gpu_flip(crtc); return;
	case PGRAPH_INTR: REG(a) &= ~v; if (!(*reg(a, 0) & 1 << 20) && trap == 1) { trap = 0; REG(0x400108) = 0; cpu.look = 1; } return;
	case 0x40071C: if (v & 2) { flip_read = (flip_read + 1) % flip_mod; cpu.look = 1; } return;
	case 0x400720: REG(a) = v; if (v & 1) cpu.look = 1; return;
	case 0x3240: put = v & 0x0FFFFFFC; cpu.look = 1; return; case 0x3244: get = v & 0x0FFFFFFC; return;
	}
	REG(a) = v;
}
