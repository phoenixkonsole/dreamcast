/* The USB of the Xbox: a host controller of the OHCI kind, with up to four gamepads on it. Programs bring their own drivers for both.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "krnl.h"
struct Pad pad[4];
static struct { u32 control, status, enable, hcca, head[2], done, interval, number, rh_a, rh_b, rh_status, port[4]; } hc;
static struct Dev { u8 address, next_address, config; u8 setup[8]; u8 reply[64]; int have, at; u8 last[20]; u8 told; } dev[4];
static const u8 port_of[4] = { 2, 3, 0, 1 };        /* the first socket at the front is the third one of the chip */
void usb_reset(void) { memset(&hc, 0, sizeof hc); hc.interval = 0x2EDF; hc.rh_a = 0x01000204; memset(dev, 0, sizeof dev); }
int usb_irq(void) { return hc.enable >> 31 && hc.status & hc.enable & 0x7FFFFFFF; }

static void report(int p, u8 *o) {
	struct Pad *g = &pad[p]; memset(o, 0, 20); o[1] = 20; o[2] = g->buttons; memcpy(o + 4, g->analog, 8); s16 s[4] = { g->lx, g->ly, g->rx, g->ry }; for (int i = 0; i < 4; i++) { o[12 + i * 2] = s[i]; o[13 + i * 2] = s[i] >> 8; }
}
static int reply(struct Dev *d, const void *s, int n) { int want = d->setup[6] | d->setup[7] << 8; d->have = n < want ? n : want; memcpy(d->reply, s, n); d->at = 0; return 1; }
static int ask(int p) {                             /* what was asked with the SETUP packet; 0: no answer to that */
	static const u8 device[18] = { 18, 1, 0x10, 1, 0, 0, 0, 64, 0x5E, 4, 0x89, 2, 0, 1, 0, 0, 0, 1 };
	static const u8 config[32] = { 9, 2, 32, 0, 1, 1, 0, 0x80, 50, 9, 4, 0, 0, 2, 0x58, 0x42, 0, 0, 7, 5, 0x82, 3, 32, 0, 4, 7, 5, 2, 3, 32, 0, 4 };
	static const u8 xid[16] = { 16, 0x42, 0, 1, 1, 2, 20, 6, 255, 255, 255, 255, 255, 255, 255, 255 }, can_in[20] = { 0, 20, 255, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }, can_out[6] = { 0, 6, 255, 255, 255, 255 };
	struct Dev *d = &dev[p]; const u8 *s = d->setup; u32 k = s[0] << 8 | s[1]; static const u8 zero[2]; d->have = d->at = 0;
	switch (k) {
	case 0x8006: if (s[3] == 1) return reply(d, device, 18); if (s[3] == 2) return reply(d, config, 32); return 0;
	case 0x0005: d->next_address = s[2]; return 1; case 0x0009: d->config = s[2]; d->told = 0; return 1; case 0x8008: return reply(d, &d->config, 1); case 0x8000: case 0x8100: case 0x8200: return reply(d, zero, 2); case 0x010B: case 0x0201: case 0x0001: case 0x210A: return 1;
	case 0xC106: if (s[3] == 0x42) return reply(d, xid, 16); return 0; case 0xC101: if (s[3] == 1) return reply(d, can_in, 20); if (s[3] == 2) return reply(d, can_out, 6); return 0;
	case 0xA101: { u8 r[20]; report(p, r); return reply(d, r, 20); } case 0x2109: return 1;
	}
	LOG("usb: request %02x %02x %02x%02x\n", s[0], s[1], s[3], s[2]); return 0;
}
static void rumble(int p, const u8 *b, int n) { if (n >= 6) { pad[p].rumble[0] = b[2] | b[3] << 8; pad[p].rumble[1] = b[4] | b[5] << 8; } }
#undef R_SILENT
#undef R_STALL
#undef R_SHORT
#undef R_NAK
#undef R_OK
enum { R_OK = 0, R_STALL = 4, R_SILENT = 5, R_SHORT = 9, R_NAK = 16 };
static int packet(int address, int ep, int kind, u32 buf, int n, int *done) {
	int p = 0; for (; p < 4; p++) if (pad[p].there && hc.port[port_of[p]] & 2 && dev[p].address == address) break; if (p == 4) return R_SILENT;
	struct Dev *d = &dev[p]; *done = n;
	if (ep == 0) {
		if (kind == 0) { memcpy(d->setup, GP(buf), 8); return ask(p) ? R_OK : (d->have = -1, R_OK); }
		if (d->have < 0) return R_STALL;
		if (kind == 2) { int k = d->have - d->at; if (k > n) k = n; if (k) memcpy(GP(buf), d->reply + d->at, k); d->at += k; *done = k; if (!n && d->next_address) { d->address = d->next_address; d->next_address = 0; } return k < n ? R_SHORT : R_OK; }
		if (n && d->setup[0] == 0x21 && d->setup[1] == 9) rumble(p, GP(buf), n); return R_OK;
	}
	if (ep == 2 && kind == 2) { u8 r[20]; report(p, r); if (d->told && !memcmp(r, d->last, 20)) return R_NAK; memcpy(d->last, r, 20); d->told = 1; int k = n < 20 ? n : 20; memcpy(GP(buf), r, k); *done = k; return k < n ? R_SHORT : R_OK; }
	if (ep == 2 && kind == 1) { rumble(p, GP(buf), n); return R_OK; }
	return R_STALL;
}
static void list(u32 ed, int periodic) {
	for (int guard = 0; ed && guard < 64; guard++, ed = G32(ed + 12) & ~15u) {
		u32 f = G32(ed); if (f & 0xC000) continue;
		for (int k = 0; k < (periodic ? 1 : 16); k++) {
			u32 head = G32(ed + 8), td = head & ~15u; if (head & 1 || td == (G32(ed + 4) & ~15u) || !td) break;
			u32 t = G32(td), cb = G32(td + 4), be = G32(td + 12); int dir = f >> 11 & 3, kind = dir == 1 ? 1 : dir == 2 ? 2 : t >> 19 & 3, n = cb ? (int)(be - cb) + 1 : 0, max = f >> 16 & 0x7FF, done = 0, r;
			if (cb && (cb ^ be) & ~0xFFFu) n = 4096 - (cb & 4095) + (be & 4095) + 1; int step = n > max ? max : n; r = packet(f & 127, f >> 7 & 15, kind, cb, step, &done);
			if (r == R_NAK) break;
			if (r == R_OK && step < n) { G32(td + 4) = cb + step; G32(ed + 8) = head ^ 2; continue; }
			if (r == R_SHORT && t & 1 << 18) r = R_OK;
			G32(td + 4) = (r == R_OK && done == step) ? 0 : cb + done; G32(td) = (t & 0x03FFFFFF) | (u32)r << 28; u32 next = G32(td + 8) & ~15u;
			G32(td + 8) = hc.done; hc.done = td; G32(ed + 8) = next | ((head ^ 2) & 2) | (r != R_OK); if (r != R_OK) break;
		}
	}
}
void usb_frame(u64 us) {
	(void)us;
	for (int p = 0; p < 4; p++) { u32 *q = &hc.port[port_of[p]]; int on = *q & 1; if (on != pad[p].there) { *q = (*q & 0x100) | pad[p].there | 1 << 16; memset(&dev[p], 0, sizeof dev[p]); hc.status |= 64; } }
	if ((hc.control >> 6 & 3) != 2) { if (usb_irq()) cpu.look = 1; return; }
	hc.number = (hc.number + 1) & 0xFFFF; hc.status |= 4; if (!hc.hcca) return;
	G16(hc.hcca + 0x80) = hc.number; G16(hc.hcca + 0x82) = 0;
	if (hc.control & 4) list(G32(hc.hcca + (hc.number & 31) * 4) & ~15u, 1);
	if (hc.control & 16) list(hc.head[0], 0);
	if (hc.control & 32) list(hc.head[1], 0);
	if (hc.done && !(hc.status & 2)) { G32(hc.hcca + 0x84) = hc.done; hc.done = 0; hc.status |= 2; }
	if (usb_irq()) cpu.look = 1;
}
u32 usb_read(u32 a) {
	switch (a) { case 0: return 0x10; case 4: return hc.control; case 8: return 0; case 12: return hc.status; case 16: case 20: return hc.enable; case 24: return hc.hcca; case 32: return hc.head[0]; case 40: return hc.head[1]; case 48: return hc.done; case 52: return hc.interval; case 56: return (u32)(hc.interval & 0x3FFF) - (u32)(now_us() % 1000) * 11; case 60: return hc.number; case 68: return 0x628; case 72: return hc.rh_a; case 76: return hc.rh_b; case 80: return 0; }
	if (a >= 84 && a < 100) return hc.port[(a - 84) >> 2]; return 0;
}
void usb_write(u32 a, u32 v) {
	switch (a) {
	case 4: hc.control = v; break; case 8: if (v & 1) { u32 p[4]; memcpy(p, hc.port, 16); u32 e = hc.rh_a; memset(&hc, 0, sizeof hc); hc.interval = 0x2EDF; hc.rh_a = e; memcpy(hc.port, p, 16); hc.control = 0xC0; } break;
	case 12: hc.status &= ~v; break; case 16: hc.enable |= v; break; case 20: hc.enable &= ~v; break; case 24: hc.hcca = v & 0x03FFFF00; break; case 32: hc.head[0] = v & 0x03FFFFF0; break; case 40: hc.head[1] = v & 0x03FFFFF0; break; case 52: hc.interval = v; break; case 72: hc.rh_a = (v & 0xFF001F00) | 4; break; case 76: hc.rh_b = v; break;
	case 80: for (int i = 0; i < 4; i++) { if (v & 0x10000) hc.port[i] |= 256; if (v & 1) hc.port[i] &= ~256u; } break;
	}
	if (a >= 84 && a < 100) {
		u32 *p = &hc.port[(a - 84) >> 2]; *p &= ~(v & 0x001F0000); if (v & 1) *p &= ~2u; if (v & 2 && *p & 1) *p |= 2; if (v & 4 && *p & 1) *p |= 4; if (v & 8) *p &= ~4u; if (v & 256) *p |= 256; if (v & 512) *p &= ~256u;
		if (v & 16 && *p & 1) { *p |= 2 | 1 << 20; *p &= ~16u; hc.status |= 64; for (int q = 0; q < 4; q++) if (port_of[q] == (a - 84) >> 2) { memset(&dev[q], 0, sizeof dev[q]); } }
	}
	cpu.look = 1;
}
