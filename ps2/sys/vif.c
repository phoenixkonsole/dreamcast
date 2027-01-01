/* The interfaces to the vector units: unpack data into their memories, start their programs, and pass pictures on.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "ps2.h"
static struct Vif { u32 code, left, at, num, cl, wl, cycle, usn, flag; u32 mode, mask, row[4], col[4], itops, err, mark, stat; u32 part[4]; u32 np; u32 direct[4], nd; } vif[2];
static void start(int n, u32 pc, int cont) {
	Vu *v = &vu[n]; if (n) { v->top = v->tops; v->tops = v->dbf ? v->base : v->base + v->ofst; v->dbf ^= 1; } v->itop = vif[n].itops; if (!cont) v->pc = pc * 8; vu_go(n);
}
static inline void put(struct Vif *f, u32 *d, const u32 *s, int row) {       /* one quadword, with everything that can happen to it */
	if (!(f->code >> 28 & 1) && !f->mode) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; return; }
	const u32 m = f->code >> 28 & 1 ? f->mask >> (row > 3 ? 3 : row) * 8 : 0;
	for (int i = 0; i < 4; i++) switch (m >> i * 2 & 3) {
		case 0: d[i] = f->mode == 0 ? s[i] : f->mode == 3 ? (f->row[i] = s[i]) : s[i] + f->row[i]; if (f->mode == 2) f->row[i] = d[i]; break;
		case 1: d[i] = f->row[i]; break; case 2: d[i] = f->col[row > 3 ? 3 : row]; break;
	}
}
static u32 unpack(int n, const u32 *p, u32 words) {       /* returns how many words it took */
	struct Vif *f = &vif[n]; Vu *v = &vu[n]; static const u8 size[16] = { 4, 2, 1, 0, 8, 4, 2, 0, 12, 6, 3, 0, 16, 8, 4, 2 }; const int k = f->code >> 24 & 15, sz = size[k], sx = !f->usn; const u32 had = words; u8 buf[16]; const u8 *s = (const u8 *)p, *e = s + words * 4;
	while (f->num) {
		u32 *d = (u32 *)(v->data + (f->at * 16 & v->mask)), q[4];
		if (f->cl >= f->wl || f->cycle < f->cl) {
			if (f->np) { u32 need = sz - f->np; if ((u32)(e - s) < need) { memcpy((u8 *)f->part + f->np, s, e - s); f->np += e - s; s = e; break; } memcpy(buf, f->part, f->np); memcpy(buf + f->np, s, need); s += need; f->np = 0; }
			else if (e - s < sz) { memcpy(f->part, s, e - s); f->np = e - s; s = e; break; } else { memcpy(buf, s, sz); s += sz; }
			const u32 *w = (const u32 *)buf; const u16 *h = (const u16 *)buf; const u8 *b = buf;
#define H(i) (sx ? (u32)(s32)(s16)h[i] : h[i])
#define B(i) (sx ? (u32)(s32)(s8)b[i] : b[i])
			switch (k) {
			case 0: q[0] = q[1] = q[2] = q[3] = w[0]; break; case 1: q[0] = q[1] = q[2] = q[3] = H(0); break; case 2: q[0] = q[1] = q[2] = q[3] = B(0); break;
			case 4: q[0] = q[2] = w[0]; q[1] = q[3] = w[1]; break; case 5: q[0] = q[2] = H(0); q[1] = q[3] = H(1); break; case 6: q[0] = q[2] = B(0); q[1] = q[3] = B(1); break;
			case 8: q[0] = w[0]; q[1] = w[1]; q[2] = w[2]; q[3] = 0; break; case 9: q[0] = H(0); q[1] = H(1); q[2] = H(2); q[3] = 0; break; case 10: q[0] = B(0); q[1] = B(1); q[2] = B(2); q[3] = 0; break;
			case 12: q[0] = w[0]; q[1] = w[1]; q[2] = w[2]; q[3] = w[3]; break; case 13: q[0] = H(0); q[1] = H(1); q[2] = H(2); q[3] = H(3); break; case 14: q[0] = B(0); q[1] = B(1); q[2] = B(2); q[3] = B(3); break;
			case 15: { u32 c = h[0]; q[0] = (c & 31) << 3; q[1] = (c >> 5 & 31) << 3; q[2] = (c >> 10 & 31) << 3; q[3] = c >> 15 << 7; } break;
			default: q[0] = q[1] = q[2] = q[3] = 0;
			}
			put(f, d, q, f->cycle);
		} else { q[0] = q[1] = q[2] = q[3] = 0; put(f, d, q, f->cycle); }
		f->num--; f->cycle++; f->at++;
		if (f->cl >= f->wl) { if (f->cycle == f->wl) { f->at += f->cl - f->wl; f->cycle = 0; } } else if (f->cycle == f->wl) f->cycle = 0;
	}
	u32 took = (s - (const u8 *)p + 3) / 4; if (f->num) took = had;
	return took;
}
static u32 words_of(const struct Vif *f) {
	static const u8 size[16] = { 4, 2, 1, 0, 8, 4, 2, 0, 12, 6, 3, 0, 16, 8, 4, 2 }; u32 n = f->num, sz = size[f->code >> 24 & 15];
	if (f->wl > f->cl) { u32 whole = n / f->wl, rest = n % f->wl; n = whole * f->cl + (rest > f->cl ? f->cl : rest); }
	return (n * sz + 3) >> 2;
}
void vif_data(int n, const u32 *p, u32 words) {
	struct Vif *f = &vif[n]; Vu *v = &vu[n]; const u32 *e = p + words;
	while (p < e) {
		if (f->left) {
			const u32 cmd = f->code >> 24 & 0x7F; u32 k = e - p; if (k > f->left) k = f->left;
			if (cmd >= 0x60) { unpack(n, p, k); if (f->left == k) f->np = f->num = 0; }
			else if (cmd == 0x4A) { u8 *to = v->code + (f->at & v->mask); if (memcmp(to, p, k * 4)) { memcpy(to, p, k * 4); vu_code_changed(n); } f->at += k * 4; }
			else if (cmd == 0x20) f->mask = *p;
			else if (cmd == 0x30) { for (u32 i = 0; i < k; i++) f->row[4 - f->left + i] = p[i]; }
			else if (cmd == 0x31) { for (u32 i = 0; i < k; i++) f->col[4 - f->left + i] = p[i]; }
			else if (cmd == 0x50 || cmd == 0x51) {      /* pictures come in quadwords, but the data may begin anywhere */
				const u32 *s = p; u32 w = k; while (f->nd && w) { f->direct[f->nd++] = *s++; w--; if (f->nd == 4) { gif_data(2, f->direct, 1); f->nd = 0; } }
				if (w >= 4) { gif_data(2, s, w / 4); s += w & ~3u; w &= 3; } while (w--) f->direct[f->nd++] = *s++;
			}
			f->left -= k; p += k; continue;
		}
		const u32 c = *p++, cmd = c >> 24 & 0x7F, im = c & 0xFFFF; f->code = c; if (c >> 31 && cmd < 0x60 + 32) { f->stat |= 1u << 11; intc_raise(n ? INTC_VIF1 : INTC_VIF0); }
		if (cmd >= 0x60) {
			f->num = c >> 16 & 255; if (!f->num) f->num = 256; f->at = (im & 0x3FF) + (n && im >> 15 ? v->tops : 0); f->usn = im >> 14 & 1; f->cycle = 0; f->np = 0; if (!f->wl) f->wl = 256; f->left = words_of(f); if (!f->left) unpack(n, p, 0); continue;
		}
		switch (cmd) {
		case 0: break; case 1: f->cl = im & 255; f->wl = im >> 8 & 255; break; case 2: if (n) { v->ofst = im & 0x3FF; v->dbf = 0; v->tops = v->base; } break; case 3: if (n) v->base = im & 0x3FF; break;
		case 4: f->itops = im & 0x3FF; break; case 5: f->mode = im & 3; break; case 6: break; case 7: f->mark = im; break; case 0x10: case 0x11: case 0x13: break;
		case 0x14: case 0x15: start(n, im, 0); break; case 0x17: start(n, 0, 1); break;
		case 0x20: f->left = 1; break; case 0x30: case 0x31: f->left = 4; break;
		case 0x4A: f->left = (c >> 16 & 255 ? c >> 16 & 255 : 256) * 2; f->at = im * 8; break;
		case 0x50: case 0x51: f->left = (im ? im : 65536) * 4; f->nd = 0; break;
		default: if (talk) say("VIF%d: %08X", n, c);
		}
	}
}
void vif_tag(int n, const u32 *t) { vif_data(n, t, 2); }
u32 vif_reg(int n, int r) {
	const struct Vif *f = &vif[n]; const Vu *v = &vu[n];
	switch (r) { case 0: return f->stat; case 2: return f->err; case 3: return f->mark; case 4: return f->cl | f->wl << 8; case 5: return f->mode; case 6: return f->num; case 7: return f->mask; case 8: return f->code; case 9: return f->itops; case 10: return v->base; case 11: return v->ofst; case 12: return v->tops; case 13: return v->itop; case 14: return v->top; case 16 ... 19: return f->row[r - 16]; case 20 ... 23: return f->col[r - 20]; }
	return 0;
}
void vif_reg_set(int n, int r, u32 v) {
	struct Vif *f = &vif[n];
	switch (r) { case 0: f->stat = (f->stat & 0x1F00) | (v & 0x00800000); break; case 1: if (v & 1) { u32 m = f->stat; memset(f, 0, sizeof *f); (void)m; f->cl = f->wl = 1; } if (v & 8) f->stat &= ~0x1F00u; break; case 2: f->err = v; break; case 3: f->mark = v & 0xFFFF; break; }
}
void vif_reset(void) { memset(vif, 0, sizeof vif); vif[0].cl = vif[0].wl = vif[1].cl = vif[1].wl = 1; }
