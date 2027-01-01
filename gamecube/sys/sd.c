/* An SD card in an adapter at the serial bus, as homebrew likes it for its files. The platform has the blocks: on a disc they
 * are an image file, made by the Disc Creator. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "gc.h"
u32 sd_blocks; int sd_slots = 6; int (*sd_read)(u32 block, u8 *to); int (*sd_write)(u32 block, const u8 *from);
static struct { u8 cmd[6], out[520], in[514]; int have, at, n, idle, app, multi, writing, got, large; u32 block; } s;        /* large: counts in blocks. Programs that do not ask for that know only the older cards, which count in bytes */
static u16 crc16(const u8 *p, int n) {
	static u16 t[256]; if (!t[1]) for (int i = 0; i < 256; i++) { u16 c = i << 8; for (int k = 0; k < 8; k++) c = c & 0x8000 ? c << 1 ^ 0x1021 : c << 1; t[i] = c; }
	u16 c = 0; while (n--) c = c << 8 ^ t[(c >> 8 ^ *p++) & 255]; return c;
}
static void answer(int r1) { s.at = 0; s.n = 1; s.out[0] = r1; }
static void more(const u8 *p, int n) { memcpy(s.out + s.n, p, n); s.n += n; }
static void data(int n) { u8 *p = s.out + s.n; u16 c = crc16(p, n); p[n] = c >> 8; p[n + 1] = c; s.n += n + 2; }        /* is there already, after the mark */
static void block(void) { s.out[s.n++] = 0xFE; if (s.block >= sd_blocks || !sd_read || sd_read(s.block, s.out + s.n)) memset(s.out + s.n, 0, 512); data(512); s.block++; }
static void small(const u8 *p, int n) { s.out[s.n++] = 0xFE; memcpy(s.out + s.n, p, n); data(n); }
static void command(void) {
	u32 a = (u32)s.cmd[1] << 24 | s.cmd[2] << 16 | s.cmd[3] << 8 | s.cmd[4]; int c = s.cmd[0] & 63, app = s.app; s.app = 0; s.multi = 0; s.writing = 0;
	answer(s.idle);
	switch (c) {
	case 0: s.idle = 1; s.large = 0; answer(1); return;
	case 8: { const u8 r[4] = { 0, 0, 1, s.cmd[4] }; more(r, 4); return; }
	case 55: s.app = 1; return;
	case 1: case 41: s.idle = 0; s.large = a >> 30 & 1; answer(0); return;
	case 58: { const u8 r[4] = { s.large ? 0xC0 : 0x80, 0xFF, 0x80, 0 }; more(r, 4); return; }
	case 9: if (!s.large) { u32 k = (sd_blocks + 511) / 512 - 1; u8 r[16] = { 0, 0x0E, 0, 0x32, 0x5B, 0x59, 0x80 | (k >> 10 & 3), k >> 2, (k & 3) << 6 | 0x2D, 0xB7, 0xFF, 0x80, 0x0A, 0x40, 0, 1 }; small(r, 16); return; }
		{ u32 k = (sd_blocks + 1023) / 1024 - 1; u8 r[16] = { 0x40, 0x0E, 0, 0x32, 0x5B, 0x59, 0, k >> 16, k >> 8, k, 0x7F, 0x80, 0x0A, 0x40, 0, 1 }; small(r, 16); return; }
	case 10: { static const u8 r[16] = { 3, 'D', 'C', 'G', 'D', 'R', 'O', 'M', 0x10, 1, 2, 3, 4, 1, 0xB1, 1 }; small(r, 16); return; }
	case 13: { u8 z[64] = { 0 }; more(z, 1); if (app) small(z, 64); return; }
	case 51: { static const u8 r[8] = { 2, 0x35, 0x80 }; if (app) small(r, 8); return; }
	case 12: s.out[0] = 0xFF; s.out[1] = 0; s.out[2] = 0xFF; s.n = 3; return;
	case 18: s.multi = 1; /* fall */ case 17: s.block = s.large ? a : a / 512; block(); return;
	case 25: s.multi = 1; /* fall */ case 24: s.block = s.large ? a : a / 512; s.writing = 1; s.got = -1; return;
	}
}
void sd_select(void) { s.have = 0; }
u8 sd_byte(int write, u8 v) {
	if (write == 2) {                               /* both ways at once: old libraries read by sending ones */
		if (v == 0xFF && !s.have && !(s.writing && s.got >= 0)) write = 0; else { sd_byte(1, v); return 0xFF; }
	}
	if (!write) { if (s.at >= s.n && s.multi && !s.writing) { s.at = s.n = 0; block(); } return s.at < s.n ? s.out[s.at++] : 0xFF; }
	if (s.writing) {
		if (s.got < 0) { if (v == 0xFE || v == 0xFC) s.got = 0; else if (v == 0xFD) { s.writing = s.multi = 0; s.at = s.n = 0; } else if (v >> 6 == 1) { s.writing = 0; goto other; } return 0xFF; }
		s.in[s.got++] = v; if (s.got < 514) return 0xFF;
		answer(s.block < sd_blocks && sd_write && !sd_write(s.block, s.in) ? 0x05 : 0x0D); s.block++; s.got = -1; if (!s.multi) s.writing = 0; return 0xFF;
	}
other:
	if (!s.have && v >> 6 != 1) return 0xFF;
	s.cmd[s.have++] = v; if (s.have == 6) { s.have = 0; command(); } return 0xFF;
}
