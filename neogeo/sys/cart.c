/* The parts of a cartridge in one file, as other emulators for this console use it.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include "neo.h"
static u32 le(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
int neo_header(const u8 *h, NeoFile *f) {
	if (memcmp(h, "NEO\1", 4)) return 0;
	u32 at = 4096; f->sizes = 6;
	for (int i = 0; i < 6; i++) { f->size[i] = le(h + 4 + 4 * i); f->at[i] = at; at += f->size[i]; }
	neo.ngh = le(h + 40); memcpy(neo.title, h + 44, 33); neo.title[33] = 0;
	return f->size[0] >= 0x400 && f->size[0] <= 0x900000 && f->size[5];
}
