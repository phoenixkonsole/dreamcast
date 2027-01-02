/* The chips around the processor: who answers at which address, lines for interrupts, and the sound output (AC97).
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "krnl.h"
#include "nv2a.h"
void nv_poll(void); int nv_irq(void);
/* ---- AC97: two channels for the same sound, one to the speakers and one to the digital output. Lists of pieces of memory */
static struct Channel { u32 list; u8 civ, lvi, cr; u16 sr; int left; u8 halted; } box[2]; static u32 ac_reg[0x200 / 4]; static u64 ac_last;
static void ac_reset(void) { memset(box, 0, sizeof box); memset(ac_reg, 0, sizeof ac_reg); box[0].sr = box[1].sr = 1; ac_reg[0x12C / 4] = 2; }
static void piece(struct Channel *c, int i) {       /* begin with the next one */
	u32 d = c->list + c->civ * 8, n = G16(d + 4); c->left = n ? n / 2 : 0; if (!i && n && (G32(d) & MASK) < RAM_SIZE) sound_out(G32(d) & 0x03FFFFFF, n / 2, 48000);
}
static void ac_poll(void) {
	u64 t = real_us(); static u64 rest; u64 d = (t - ac_last) * 48 + rest; if (t - ac_last < 200) return; ac_last = t; u32 n = d / 1000; rest = d % 1000;
	for (int i = 0; i < 2; i++) {
		struct Channel *c = &box[i]; u32 k = n; if (!(c->cr & 1) || c->sr & 1) continue;
		while (k) {
			if (c->left > (int)k) { c->left -= k; break; }
			k -= c->left; c->left = 0; if (G16(c->list + c->civ * 8 + 6) & 0x8000) c->sr |= 8;
			if (c->civ == c->lvi) { c->sr |= 1 | 4; break; }
			c->civ = (c->civ + 1) & 31; piece(c, i);
		}
	}
}
static int box_irq(int i) { u16 s = box[i].sr; u8 c = box[i].cr; return (s & 4 && c & 4) || (s & 8 && c & 16); }
static int ac_irq(void) { return box_irq(0) || box_irq(1); }
static u32 ac_read(u32 o) {
	if (o == 0x130) return 0x100 | (box_irq(0) ? 0x40 : 0) | (box_irq(1) ? 0x10 : 0); if (o == 0x134) return 0;
	for (int i = 0; i < 2; i++) { u32 b = 0x110 + i * 0x60, k = o - b; struct Channel *c = &box[i]; if (k < 16) switch (k) { case 0: return c->list; case 4: ac_poll(); return c->civ | c->lvi << 8 | (u32)c->sr << 16; case 8: ac_poll(); return (u32)((c->left * 2) & 0xFFFF) | (u32)((c->civ + 1) & 31) << 16 | (u32)c->cr << 24; } }
	return o < 0x200 ? ac_reg[o >> 2] : 0;
}
static void ac_write(u32 o, u32 v, int n) {
	u32 w = o & ~3u, s = (o & 3) * 8;
	for (int i = 0; i < 2; i++) {
		struct Channel *c = &box[i]; u32 k = o - (0x110 + i * 0x60); if (k >= 16) continue;
		for (int j = 0; j < n; j++) { u8 b = v >> j * 8; switch (k + j) {
			case 0: case 1: case 2: case 3: c->list = (c->list & ~(255u << (k + j) * 8)) | (u32)b << (k + j) * 8; break;
			case 5: { int was = c->lvi; c->lvi = b & 31; if (c->sr & 1 && c->cr & 1) { if (c->civ != c->lvi || was != c->lvi) { if (c->sr & 4 || c->left == 0) { if (c->halted) c->civ = (c->civ + 1) & 31; } c->sr &= ~5; piece(c, i); } } break; }
			case 6: c->sr &= ~(b & 0x1C); break;
			case 11: if (b & 2) { u32 l = c->list; memset(c, 0, sizeof *c); c->list = l; c->sr = 1; c->cr = 0; break; }
				if (b & 1 && !(c->cr & 1)) { c->cr = b; c->sr &= ~1; ac_last = real_us(); piece(c, i); c->halted = 1; } else c->cr = b; break;
		} }
		return;
	}
	if (w < 0x200) ac_reg[w >> 2] = n == 4 ? v : (ac_reg[w >> 2] & ~((n == 2 ? 0xFFFFu : 255u) << s)) | v << s;
}

/* ---- where what is */
/* the network chip: it is there, but no cable is plugged in */
static u32 net[0x100];
static u32 word(u32 a, int n) {
	u32 o = a & 0xFFFFFF;
	if (a < 0xFE000000) return nv_read(a);
	if (a < 0xFE800000) return 0;
	if (a < 0xFE880000) return apu_read(o - 0x800000, n);
	if (a >= 0xFEC00000 && a < 0xFEC01000) return ac_read(o - 0xC00000);
	if (a >= 0xFED00000 && a < 0xFED01000) return usb_read(o - 0xD00000);
	if (a >= 0xFED08000 && a < 0xFED09000) return (o & 0xFF) == 0x34 ? 0x01010000 : 0;
	if (a >= 0xFEF00000 && a < 0xFEF00400) { o &= 0x3FF; return o == 0x144 ? net[o >> 2] | 8 : o == 0x190 || o == 0x194 || o == 0x98 || o == 0x88 || !o ? 0 : net[o >> 2]; }
	return 0;
}
u32 io_read(u32 a, int n) { u32 v = word(a & ~3u, n) >> (a & 3) * 8; return n == 1 ? v & 255 : n == 2 ? v & 0xFFFF : v; }
void io_write(u32 a, u32 v, int n) {
	u32 o = a & 0xFFFFFF, s = (a & 3) * 8;
	if (a < 0xFE000000) { if (n < 4) { u32 m = (n == 1 ? 255u : 0xFFFFu) << s, w = a & ~3u; v = (o >= 0x600100 && o < 0x600104 ? 0 : nv_read(w) & ~m) | (v << s & m); a = w; } nv_write(a, v); return; }
	if (a < 0xFE800000) return;
	if (a < 0xFE880000) { apu_write(o - 0x800000, v, n); return; }
	if (a >= 0xFEC00000 && a < 0xFEC01000) { ac_write(o - 0xC00000, v, n); return; }
	if (a >= 0xFED00000 && a < 0xFED01000) { usb_write(o - 0xD00000, v); return; }
	if (a >= 0xFEF00000 && a < 0xFEF00400) { o &= 0x3FC; net[o >> 2] = v; }
}
void hw_reset(void) { memset(net, 0, sizeof net); nv_reset(); ac_reset(); usb_reset(); apu_reset(); }
static u64 next_ms;
void hw_poll(void) { nv_poll(); ac_poll(); apu_poll(); u64 t = now_us(); if (t >= next_ms) { next_ms = t - next_ms > 50000 ? t + 1000 : next_ms + 1000; usb_frame(t); } }
u32 hw_irqs(void) { return (usb_irq() ? 1u << IRQ_USB : 0) | (nv_irq() ? 1u << IRQ_GPU : 0) | (apu_irq() ? 1u << IRQ_APU : 0) | (ac_irq() ? 1u << IRQ_AC97 : 0); }
