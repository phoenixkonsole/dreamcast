/* The memory card that homebrew reads its files from: programs made for it hold an empty driver (DLDI), which is filled with one that asks us.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "nds.h"
int disk_there;
static const u8 magic[12] = { 0xED, 0xA5, 0x8D, 0xBF, ' ', 'C', 'h', 'i', 's', 'h', 'm', 0 };
void disk_patch(u32 at, u32 size) {
	if (!disk_there) return; u8 *b = main_ram + (at & (MAIN_SIZE - 1)); if ((at & (MAIN_SIZE - 1)) + size > MAIN_SIZE) return;
	for (u32 i = 0; i + 0x200 < size; i += 4) {
		u8 *d = b + i; if (memcmp(d, magic, 12) || d[0x0F] < 9 || d[0x0F] > 16) continue; u32 base = R32(d + 0x40);
		static const char name[] = "Disc of the Dreamcast"; d[0x0C] = 1; d[0x0D] = 9; d[0x0E] = 0; memset(d + 0x10, 0, 0x30); memcpy(d + 0x10, name, sizeof name);
		R32(d + 0x44) = base + 0x200; R32(d + 0x48) = R32(d + 0x4C) = R32(d + 0x50) = R32(d + 0x54) = R32(d + 0x58) = R32(d + 0x5C) = base + 0x200; memcpy(d + 0x60, "DCGD", 4); R32(d + 0x64) = 0x23;
		for (int k = 0; k < 6; k++) { R32(d + 0x68 + k * 4) = base + 0x80 + k * 16; u32 *p = (u32 *)(d + 0x80 + k * 16); p[0] = 0xE3A0C000 | k; p[1] = 0xEF1E0000; p[2] = 0xE12FFF1E; p[3] = 0; }
		say("its memory card: patched at %08x", (unsigned)base); return;
	}
}
void disk_swi(Cpu *c) {
	u32 *r = c->r, k = r[12]; static u32 b[128]; u8 *s = (u8 *)b;
	if (k == 2 || k == 3) {
		u32 sec = r[0], n = r[1], to = r[2]; c->left -= n * 600; r[0] = 0;
		for (; n; n--, sec++, to += 512) {
			if (k == 2) { u32 room = 512; u8 *p = to & 3 ? NULL : mem_at(c, to, &room, 1); if (p && room == 512) { if (disk_read(sec, p, 1)) return; continue; } if (disk_read(sec, s, 1)) return; for (int i = 0; i < 512; i += 2) { u16 v = s[i] | s[i + 1] << 8; if (to & 1) { wr8(c, to + i, v); wr8(c, to + i + 1, v >> 8); } else wr16(c, to + i, v); } }
			else { for (int i = 0; i < 512; i++) s[i] = rd8(c, to + i); if (disk_write(sec, s, 1)) return; } }
	}
	r[0] = 1;
}
