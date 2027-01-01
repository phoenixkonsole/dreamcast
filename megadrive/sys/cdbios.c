/* The firmware of the Mega CD, rebuilt: what programs may call, for both processors, and the drive behind it.
 * Written from public descriptions of the calls; nothing of the original is used. (c) 2026 Pascal Papara, GPL v2 or later */
#include <string.h>
#include "cd.h"
#include "state.h"
#define REG(a) cd.r[(a) >> 1 & 0xFF]
CdDisc cddisc;
static u32 bcd(u32 n) { return n / 10 % 10 << 4 | n % 10; }
static u32 unbcd(u32 n) { return (n >> 4 & 15) * 10 + (n & 15); }
static u32 msf(u32 lba) { lba += 150; return bcd(lba / 4500) << 24 | bcd(lba / 75 % 60) << 16 | bcd(lba % 75) << 8; }
static void carry(c68k_struc *c, int on) { c->flag_C = on ? C68K_SR_C : 0; }

/* ---- the drive */
void cdbios_reset(void) { cdisc_music_stop(); cdisc_volume(1024); }
static CdTrack *track(int n) { for (int i = 0; i < cddisc.tracks; i++) if (cddisc.track[i].number == n) return cddisc.track + i; return NULL; }
static void read_start(u32 lba, u32 count) {
	cdisc_music_stop(); cd.da.playing = 0;
	cd.dc.in = cd.dc.out = cd.dc.count = cd.dc.taken = 0; cd.dc.lba = lba; cd.dc.left = count; cd.dc.seek = 6; cd.dc.on = 1; cdisc_ahead(lba);
}
static void play(CdTrack *t, u32 from, int all, int loop) {
	cd.dc.on = 0; if (!t) return;
	u32 end = all ? cddisc.leadout : t->lba + t->sectors;
	cd.da.playing = 1; cd.da.paused = 0; cd.da.track = t->number; cd.da.fresh = 8; cd.da.from = from; cd.da.to = end; cd.da.loop = loop; cdisc_music(from, end, loop);
}
void cdbios_tick(void) {
	if (cd.da.fade_by) {
		int v = cd.da.volume, to = cd.da.fade_to; v += v < to ? cd.da.fade_by : -cd.da.fade_by;
		if ((cd.da.volume < to) != (v < to)) { v = to; cd.da.fade_by = 0; } cd.da.volume = v; cdisc_volume(v);
	}
	if (cd.da.fresh) cd.da.fresh--;
	else if (cd.da.playing && !cd.da.paused && cdisc_music_at() < 0) {
		if (cd.da.loop) { cd.da.fresh = 8; cdisc_music(cd.da.from, cd.da.to, 1); } else cd.da.playing = 0;      /* after a load it went on in the middle */
	}
	if (cd.dc.on) {
		if (cd.dc.seek) { cd.dc.seek--; return; }
		if (!cd.dc.left) { cd.dc.on = 0; return; }
		if (cd.dc.count == 8) return;             /* the program is late: the drive waits */
		u8 *b = cd.dc.buf[cd.dc.in]; int r = cdisc_read(cd.dc.lba, b + 4);
		if (!r) return;
		if (r < 0) memset(b + 4, 0, 2048);
		u32 h = msf(cd.dc.lba) | 1; b[0] = h >> 24; b[1] = h >> 16; b[2] = h >> 8; b[3] = h;
		cd.dc.in = cd.dc.in + 1 & 7; cd.dc.count++; cd.dc.lba++; cd.dc.left--; cdisc_ahead(cd.dc.lba);
	}
}
int cdc_host(void) {
	if (!cd.dc.open) return 0xFFFF;
	u8 *b = cd.dc.buf[cd.dc.out]; int v = b[cd.dc.pos] << 8 | b[cd.dc.pos + 1]; cd.dc.pos += 2;
	if (cd.dc.pos >= 2052) { cd.dc.open = 0; REG(4) = (REG(4) & 0x7FF) | 0x8000; }
	return v;
}
static void to_words(u16 *ram, u32 at, u32 mask, const u8 *b, int n) { at &= mask; m68k_touch((u8 *)ram + at, n); for (int i = 0; i < n; i += 2) ram[(at + i & mask) >> 1] = b[i] << 8 | b[i + 1]; }
void cdc_start(void) {
	const u8 *b = cd.dc.buf[cd.dc.out] + 4; int dest = REG(4) >> 8 & 7; u32 a = REG(0xA) << 3;
	REG(4) &= 0x7FF;
	switch (dest) {
	case 2: case 3: cd.dc.open = 1; cd.dc.pos = 0; REG(4) |= 0x4000; return;
	case 4: for (int i = 0; i < 2048; i++) pcm_write(0x1000 | ((a >> 1) + i & 0xFFF), b[i]); break;
	case 5: to_words((u16 *)cd.prg, a, 0x7FFFF, b, 2048); break;
	case 7: if (cd.mode1m) to_words((u16 *)(cd.word + (cd.ret ^ 1) * 0x20000), a, 0x1FFFF, b, 2048); else to_words((u16 *)cd.word, a, 0x3FFFF, b, 2048); break;
	default: return;
	}
	REG(0xA) += 2048 >> 3; REG(4) |= 0x8000; cd_irq(5);
}
/* ---- the memory for games: a table of our own in front, each file 64 bytes for each block */
#define ENTRY 16
#define FILES 60
#define FIRST 0x400
static int memory_ready(void) { return !memcmp(cd.bram, "DCMD", 4); }
static void format(void) { memset(cd.bram, 0, 0x2000); memcpy(cd.bram, "DCMD", 4); cd.bram_dirty = 1; }
static u8 *file(int i) { return cd.bram + 16 + i * ENTRY; }                /* 11 letters, flag, blocks, start / 64 */
static int find(u32 name) {
	for (int i = 0; i < FILES; i++) { u8 *f = file(i); if (!f[13]) continue; int k = 0; while (k < 11 && f[k] == m68k_read8(&cpu_sub, name + k)) k++; if (k == 11) return i; }
	return -1;
}
static int memory_free(void) { int n = (0x2000 - FIRST) / 64; for (int i = 0; i < FILES; i++) if (file(i)[13]) n -= file(i)[12]; return n; }
static void memory_delete(int i) {
	u8 *f = file(i); int at = f[14] * 64, n = f[12] * 64; if (!at) return;
	memmove(cd.bram + at, cd.bram + at + n, 0x2000 - at - n);
	for (int k = 0; k < FILES; k++) if (k != i && file(k)[13] && file(k)[14] > f[14]) file(k)[14] -= f[12];
	memset(f, 0, ENTRY); cd.bram_dirty = 1;
}
static void bram(c68k_struc *c) {
	int i, k = 0; u32 a0 = c->A[0], a1 = c->A[1]; carry(c, 0);
	switch (c->D[0] & 0xFFFF) {
	case 0: if (!memory_ready()) format(); c->D[0] = 2; c->D[1] = 2; for (i = 0; i < 12; i++) m68k_write8(c, a1 + i, 0); break;
	case 1: for (i = 0; i < FILES; i++) k += file(i)[13] != 0; c->D[0] = memory_free(); c->D[1] = k; break;
	case 2: i = find(a0); if (i < 0) { carry(c, 1); break; } c->D[0] = file(i)[12]; c->D[1] = file(i)[11]; c->A[0] = 0xFE0001 + file(i)[14] * 128; break;
	case 3: i = find(a0); if (i < 0) { carry(c, 1); c->D[0] = 0; break; } { u8 *f = file(i); int size = f[11] ? 32 : 64; (void)size;
		for (k = 0; k < f[12] * 64; k++) m68k_write8(c, a1 + k, cd.bram[f[14] * 64 + k]); c->D[0] = f[12]; c->D[1] = f[11]; } break;
	case 4: {
		int n = m68k_read16(c, a0 + 12), flag = m68k_read8(c, a0 + 11); i = find(a0);
		if (i >= 0 && file(i)[12] != n) { if (memory_free() + file(i)[12] < n) { carry(c, 1); break; } memory_delete(i); i = -1; }
		if (i < 0) {
			for (i = 0; i < FILES && file(i)[13]; i++) ;
			if (i == FILES || memory_free() < n || n > 255) { carry(c, 1); break; }
			int at = FIRST / 64; for (k = 0; k < FILES; k++) if (file(k)[13] && file(k)[14] + file(k)[12] > at) at = file(k)[14] + file(k)[12];
			for (k = 0; k < 11; k++) file(i)[k] = m68k_read8(c, a0 + k);
			file(i)[12] = n; file(i)[13] = 1; file(i)[14] = at;
		}
		file(i)[11] = flag; for (k = 0; k < n * 64; k++) cd.bram[file(i)[14] * 64 + k] = m68k_read8(c, a1 + k);
		cd.bram_dirty = 1; break; }
	case 5: i = find(a0); if (i < 0) carry(c, 1); else memory_delete(i); break;
	case 6: format(); break;
	case 7: {
		int skip = c->D[1] >> 16, room = c->D[1] & 0xFFFF;
		for (i = 0; i < FILES; i++) { u8 *f = file(i); if (!f[13]) continue; if (skip-- > 0) continue; if (!room--) { carry(c, 1); break; }
			for (k = 0; k < 11; k++) m68k_write8(c, a1 + k, f[k]); m68k_write8(c, a1 + 11, 0); m68k_write16(c, a1 + 12, f[14]); m68k_write16(c, a1 + 14, f[12]); a1 += 16; }
		break; }
	case 8: i = find(a0); if (i < 0) { carry(c, 1); break; } for (k = 0; k < file(i)[12] * 64; k++) if (cd.bram[file(i)[14] * 64 + k] != m68k_read8(c, a1 + k)) { carry(c, 1); break; } break;
	}
}
/* ---- the sub processor */
#define STAT 0x5E80
static int was[7];
static void write_status(void) {                  /* programs that wait ask very often: only when something is new */
	int tray = cdisc_tray(), at = cdisc_music_at(); if (at < 0) at = cd.dc.on ? cd.dc.lba : 0;
	int is[7] = { tray, at, cd.dc.on | (cd.dc.seek > 0) << 1 | cd.da.playing << 2 | cd.da.paused << 3, cd.da.volume, cddisc.tracks, cddisc.leadout, 1 };
	u16 *p = (u16 *)(cd.prg + STAT); if (!memcmp(is, was, sizeof is) && p[8] == (0x100 | cddisc.tracks)) return;
	memcpy(was, is, sizeof was);
	int s = tray == 1 ? 0x4000 : tray ? 0x1000 : cd.dc.on && cd.dc.seek ? 0x0800 : cd.dc.on ? 0x0100 : cd.da.playing ? cd.da.paused ? 0x0500 : 0x0100 : 0x0000;
	int t = 1; for (int i = 0; i < cddisc.tracks; i++) if (cddisc.track[i].lba <= (u32)at) t = cddisc.track[i].number;
	CdTrack *k = track(t); u32 here = msf(at) | bcd(t), rel = (msf(k && (u32)at >= k->lba ? at - k->lba : 0) - 0x20000) | bcd(t), end = msf(cddisc.leadout);
	p[0] = s; p[2] = (tray == 1 ? 5 : tray ? 11 : cd.da.playing || cd.dc.on ? cd.da.paused ? 4 : 1 : 0) << 8; p[3] = (k && k->data ? 0x400 : 0) | bcd(t);
	p[4] = here >> 16; p[5] = here; p[6] = rel >> 16; p[7] = rel; p[8] = 0x100 | cddisc.tracks; p[9] = 0; p[10] = end >> 16; p[11] = end; p[12] = cd.da.volume;
	m68k_touch(p, 26);
}
static void vectors(c68k_struc *c, u32 a1, u32 a0) {  /* the entries of a program */
	u32 list = a1 + m68k_read32(c, a1 + 24);
	for (int i = 0; i < 4; i++) {
		int o = (s16)m68k_read16(c, list + i * 2); if (!o) break;
		m68k_write16(c, a0, 0x4EF9); m68k_write32(c, a0 + 2, list + o); a0 += 6;
	}
	c->A[0] = a0;
}
static void bios(c68k_struc *c) {
	int f = c->D[0] & 0xFFFF; u32 a0 = c->A[0]; carry(c, 0);
	switch (f) {
	case 2: cdisc_music_stop(); cd.da.playing = 0; cd.dc.on = 0; break;
	case 3: cdisc_music_pause(1); cd.da.paused = 1; break;
	case 4: cdisc_music_pause(0); cd.da.paused = 0; break;
	case 8: cd.dc.on = 0; break;
	case 9: cd.dc.on = cd.dc.left > 0; break;
	case 0x10: { int t = m68k_read8(c, a0); cdisc_music_stop(); cd.da.playing = cd.dc.on = 0; if (t & 0x80) play(track(t & 0x7F), track(t & 0x7F) ? track(t & 0x7F)->lba : 0, 1, 0); break; }
	case 0x11: case 0x12: case 0x13: { CdTrack *t = track(m68k_read16(c, a0) & 0x7F); if (t) play(t, t->lba, f == 0x11, f == 0x13); break; }
	case 0x14: { u32 v = m68k_read32(c, a0), lba = unbcd(v >> 24) * 4500 + unbcd(v >> 16 & 255) * 75 + unbcd(v >> 8 & 255) - 150; CdTrack *t = NULL;
		for (int i = 0; i < cddisc.tracks; i++) if (cddisc.track[i].lba <= lba) t = cddisc.track + i; play(t, lba, 1, 0); break; }
	case 0x15: case 0x19: case 0x16: cdisc_music_stop(); cd.da.playing = 1; cd.da.paused = 1; cd.dc.on = 0; break;
	case 0x17: read_start(m68k_read32(c, a0), 0x7FFFFFFF); break;
	case 0x18: read_start(m68k_read32(c, a0), 0); break;
	case 0x20: read_start(m68k_read32(c, a0), m68k_read32(c, a0 + 4)); break;
	case 0x21: { u32 a = m68k_read32(c, a0), b = m68k_read32(c, a0 + 4); read_start(a, b >= a ? b - a + 1 : 0); break; }
	case 0x80: carry(c, 0); break;
	case 0x81: write_status(); c->A[0] = STAT; break;
	case 0x83: { CdTrack *t = track(c->D[1] & 0xFFFF); if (!t && (c->D[1] & 0xFFFF) == cddisc.tracks + 1) { c->D[0] = msf(cddisc.leadout) | bcd(cddisc.tracks + 1); c->D[1] = 0; break; }
		c->D[0] = t ? msf(t->lba) | bcd(t->number) : 0; c->D[1] = t && t->data ? 0xFF : 0; break; }
	case 0x85: { int v = c->D[1] & 0xFFFF; if (v & 0x8000) break; cd.da.volume = cd.da.fade_to = v > 1024 ? 1024 : v; cd.da.fade_by = 0; cdisc_volume(cd.da.volume); break; }
	case 0x86: { int to = c->D[1] >> 16, by = c->D[1] & 0xFFFF; cd.da.fade_to = to > 1024 ? 1024 : to; cd.da.fade_by = by ? by : 1; break; }
	case 0x87: case 0x88: cd.dc.on = cd.dc.left > 0; break;
	case 0x89: cd.dc.on = 0; cd.dc.taken = 0; cd.dc.count = cd.dc.in = cd.dc.out = cd.dc.open = 0; break;
	case 0x8A: carry(c, !cd.dc.count); break;
	case 0x8B: if (!cd.dc.count || cd.dc.taken) { carry(c, 1); break; } cd.dc.taken = 1; {      /* only once for a sector: some programs wait for that */ u8 *b = cd.dc.buf[cd.dc.out]; c->D[0] = b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; } cdc_start(); break;
	case 0x8C: if (!cd.dc.count || !cd.dc.open) { carry(c, 1); break; } {
		u8 *b = cd.dc.buf[cd.dc.out]; u32 a1 = c->A[1]; for (int i = 0; i < 4; i += 2) m68k_write16(c, a1 + i, b[i] << 8 | b[i + 1]);
		for (int i = 0; i < 2048; i += 2) m68k_write16(c, a0 + i, b[4 + i] << 8 | b[5 + i]);
		c->A[0] = a0 + 2048; c->A[1] = a1 + 4; cd.dc.open = 0; REG(4) = (REG(4) & 0x7FF) | 0x8000; break; }
	case 0x8D: cd.dc.taken = 0; if (cd.dc.count) { cd.dc.count--; cd.dc.out = cd.dc.out + 1 & 7; } cd.dc.open = 0; break;
	case 0x91: c->D[0] = c->D[1] = 0; break;
	case 0x92: case 0x93: case 0x94: carry(c, 1); break;
	}
}
int cdbios_sub(u32 pc, u32 op) {
	c68k_struc *c = &cpu_sub;
	if (pc >= 0x6000) return 0;
	switch (op) {
	case 0xA080: {
		u8 *h = cd.prg + 0x6000; if (h[0 ^ 1] == 'M' && h[1 ^ 1] == 'A') vectors(c, 0x6000, 0x5F28);
		return 1; }
	case 0xA081: return 1;
	case 0xA082: vectors(c, c->A[1], c->A[0]); return 1;
	case 0xA083: bram(c); return 1;
	case 0xA084: return 1;
	case 0xA085: bios(c); return 1;
	}
	return 0;
}
/* ---- the main processor */
#define RD8(a) m68k_read8(c, a)
#define RD16(a) m68k_read16(c, a)
#define WR8(a, v) m68k_write8(c, a, v)
#define WR16(a, v) m68k_write16(c, a, v)
#define WR32(a, v) m68k_write32(c, a, v)
static void vreg(int r, int v) { c68k_struc *c = &cpu_main; vdp_write(4, 0x8000 | r << 8 | v); if (r < 19) WR16(0xFFFDB4 + r * 2, 0x8000 | r << 8 | v); }
static void vcmd(u32 v) { vdp_write(4, v >> 16); vdp_write(4, v & 0xFFFF); }
static void vfill(u32 cmd, int words, u32 v) { vcmd(cmd); while (words-- > 0) vdp_write(0, v); }
static void default_registers(void) {
	static const u16 r[] = { 0x8004, 0x8124, 0x9011, 0x8B00, 0x8C81, 0x8328, 0x8230, 0x8407, 0x855C, 0x8D2F, 0x8700, 0x8A00, 0x8F02, 0x9100, 0x9200 };
	for (int i = 0; i < 15; i++) vreg(r[i] >> 8 & 31, r[i] & 255);
	c68k_struc *c = &cpu_main; WR16(0xFFFE2E, 128);
}
static void joypads(void) {
	c68k_struc *c = &cpu_main;
	for (int i = 0; i < 2; i++) {
		static const u8 at[8] = { 0, 1, 2, 3, 4, 5, 6, 7 }; u32 v = 0; for (int k = 0; k < 8; k++) if (md.pad[i] >> k & 1) v |= 1 << at[k];
		u32 old = RD8(0xFFFE20 + i * 2); WR8(0xFFFE20 + i * 2, v); WR8(0xFFFE21 + i * 2, v & ~old);
	}
}
static void hold(u32 list) { c68k_struc *c = &cpu_main; WR16(0xFFFD0C, 0x4EF9); WR32(0xFFFD0E, list); vreg(0, (RD16(0xFFFDB4) & 255) | 16); }
static u32 seed = 0x2A6D365B;
static u32 random_number(void) { c68k_struc *c = &cpu_main; u32 s = seed = seed * 1103515245 + 12345 + (md_now() >> 4); WR16(0xFFFE2A, s >> 16); return s >> 16; }
static void copy_sprites(void) { c68k_struc *c = &cpu_main; vcmd(0x78000002); for (int i = 0; i < 0x280; i += 2) vdp_write(0, RD16(0xFFF900 + i)); }
static void copy_palette(void) { c68k_struc *c = &cpu_main; vcmd(0xC0000000); for (int i = 0; i < 128; i += 2) vdp_write(0, RD16(0xFFFB80 + i)); }
#include "font.h"
static void letters(c68k_struc *c, const u8 *own, u32 a, u32 cmd, int n, u32 pairs) {    /* pairs: colour for each two bits */
	vcmd(cmd);
	for (int i = 0; i < n * 8; i++) { u32 b = own ? own[i] : RD8(a + i), v = 0; for (int k = 0; k < 8; k++) v = v << 4 | (b >> (7 - k) & 1 ? pairs & 15 : pairs >> 12 & 15); vdp_write(0, v >> 16); vdp_write(0, v & 0xFFFF); }
}
/* the packing of pictures that Sega gave to everybody ("Nemesis") */
static void nemesis(c68k_struc *c, u32 a, u32 ram, int to_ram) {
	u16 head = RD16(a); a += 2; int rows = (head & 0x7FFF) * 8, xor = head >> 15; static struct { u8 len, nib, run; } code[256];
	memset(code, 0, sizeof code); u32 pal = 0, b = RD8(a++);
	while (b != 0xFF) {
		if (b & 0x80) { pal = b & 15; b = RD8(a++); continue; }
		int len = b & 15, run = (b >> 4) + 1, bits = RD8(a++); if (!len || len > 8) break;
		for (int i = bits << (8 - len); i < (bits + 1) << (8 - len) && i < 256; i++) { code[i].len = len; code[i].nib = pal; code[i].run = run; }
		b = RD8(a++);
	}
	u32 buf = RD16(a) , row = 0, last = 0; a += 2; int have = 16, n = 0;
#define NEED(k) while (have < (k)) { buf = buf << 8 | RD8(a++); have += 8; }
	while (rows > 0) {
		NEED(8) int i = buf >> (have - 8) & 255, nib, run;
		if (i >> 2 == 0x3F) { have -= 6; NEED(7) i = buf >> (have - 7) & 127; have -= 7; nib = i & 15; run = (i >> 4) + 1; }
		else { if (!code[i].len) break; have -= code[i].len; nib = code[i].nib; run = code[i].run; }
		while (run-- && rows > 0) { row = row << 4 | nib; if (++n == 8) { n = 0; if (xor) row = last ^= row; if (to_ram) { WR32(ram, row); ram += 4; } else { vdp_write(0, row >> 16); vdp_write(0, row & 0xFFFF); } row = 0; rows--; } }
	}
}
/* maps in the packing "Enigma" */
static u32 en_a, en_buf; static int en_have;
static u32 en_bits(int n) { c68k_struc *c = &cpu_main; while (en_have < n) { en_buf = en_buf << 8 | RD8(en_a++); en_have += 8; } en_have -= n; return en_buf >> en_have & ((1u << n) - 1); }
static u32 en_word(int bits, int mask) { u32 v = 0; for (int i = 4; i >= 0; i--) if (mask >> i & 1) v |= en_bits(1) << (11 + i); return v | en_bits(bits); }
static void enigma(c68k_struc *c, u32 a, u32 to, u32 base) {
	int bits = RD8(a), mask = RD8(a + 1); u32 up = RD16(a + 2) + base, same = RD16(a + 4) + base; en_a = a + 6; en_have = 0;
	for (int most = 0; most < 0x8000; ) {
		if (!en_bits(1)) { int k = en_bits(1), n = en_bits(4) + 1; most += n; while (n--) { WR16(to, (k ? same : up) & 0xFFFF); if (!k) up++; to += 2; } continue; }
		int k = en_bits(2), n = en_bits(4) + 1; most += n;
		if (k == 3) { if (n == 16) break; while (n--) { WR16(to, en_word(bits, mask) + base & 0xFFFF); to += 2; } continue; }
		u32 v = en_word(bits, mask) + base; while (n--) { WR16(to, v & 0xFFFF); to += 2; v += k == 1 ? 1 : k == 2 ? -1 : 0; }
	}
}
/* one thing made of several sprites; A1 moves on, D6 counts */
static void thing(c68k_struc *c) {
	u32 o = c->A[0], l = m68k_read32(c, o + 4), t = c->A[1]; if (!l || RD8(o + 2) & 2) return;
	int n = RD8(l) + 1, turn = RD8(o + 2) >> 7, link = c->D[6] & 255; s32 x = (s16)RD16(o + 8), y = (s16)RD16(o + 12); u32 flags = RD8(o + 24) << 8; WR8(o + 25, RD8(l + 1) + turn); l += 2;
	for (; n--; l += 6) {
		int sx = x + 128 + (s8)RD8(l + (turn ? 5 : 4)), sy = y + 128 + (s8)RD8(l); if (sx <= 96 || sx >= 448 || sy <= 96 || sy >= 352 || link >= 80) continue;
		WR16(t, sy); WR8(t + 2, RD8(l + 1)); WR8(t + 3, ++link); WR16(t + 4, (RD16(l + 2) | flags) ^ (turn ? 0x800 : 0)); WR16(t + 6, sx); t += 8;
	}
	c->A[1] = t; c->D[6] = (c->D[6] & ~255) | link;
}
static u32 next_line(u32 cmd, int bytes) { u32 a = (cmd >> 16 & 0x3FFF) | (cmd & 3) << 14; a = a + bytes & 0xFFFF; return (cmd & 0xC000FFFC) | (a & 0x3FFF) << 16 | a >> 14; }
static void start_disc(void) {
	static u8 s[2048]; c68k_struc *c = &cpu_main; u16 *ram = (u16 *)md_ram;
	for (int i = 0; i < 3000 && !cdisc_read(0, s); i++) ;
	u32 v[8]; for (int i = 0; i < 8; i++) { u8 *p = s + 0x30 + i * 4; v[i] = p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
	memset(md_ram, 0, 0x10000);
	to_words(ram, 0, 0xFFFF, s + 0x200, 0x600);
	/* a program that begins in the first sector counts on finding the whole start area behind that */
	u32 at = 0x600; for (u32 k = 0; k < (v[0] >= 0x800 ? (v[1] + 2047) / 2048 : 16) && at < 0xF000; k++) { while (!cdisc_read(v[0] / 2048 + k, s)) ; to_words(ram, at, 0xFFFF, s, 2048); at += 2048; }
	at = 0x6000; for (u32 k = 0; k < (v[5] + 2047) / 2048 && at < 0x7F800; k++) { while (!cdisc_read(v[4] / 2048 + k, s)) ; to_words((u16 *)cd.prg, at, 0x7FFFF, s, 2048); at += 2048; }
	for (u32 a = 0xFFFD00; a < 0xFFFD90; a += 6) { WR16(a, 0x4EF9); WR32(a + 2, 0x200); }
	WR32(0xFFFD02, 0x202); WR32(0xFFFD08, 0x290); WR16(0xFFFDA8, 0x4E75); WR32(0xFFFDAA, 0);
	c->A[7] = 0xFFFD00; default_registers(); REG(6) = 0xFD0C; WR32(0xC00000 + 4 * 0, 0); vfill(0x40000000, 0x8000, 0); vfill(0xC0000000, 64, 0); vfill(0x40000010, 40, 0);
	vreg(1, 0x64);                                 /* the picture is on when a disc begins */
	WR8(0xFFFE20, 0); md.z80_reset = 0; md.z80_bus = 0; z80_ram[0] = 0xF3; z80_ram[1] = 0x18; z80_ram[2] = 0xFE;
	WR8(0xA10009, 0x40); WR8(0xA1000B, 0x40); WR8(0xA10003, 0x40); WR8(0xA10005, 0x40);
	cd.dmna = 0; cd.ret = 1; cd_map(); cd.sub_reset = 0; m68k_reset(&cpu_sub); REG(0x32) = 0x34; REG(4) = 0x300; cd.sub_at = md_now();
}
static int sync_left;
static void sync_begin(void) {                    /* only when the sub processor asks with its bit 0 */
	c68k_struc *c = &cpu_main; int sub = RD8(0xA1200F); WR8(0xFFFDDF, sub); sync_left = -1;
	if (sub & 1) { int m = (RD8(0xA1200E) | 1) ^ 2; WR8(0xA1200E, m); WR8(0xFFFDDE, m); sync_left = 400; }
	WR8(0xA12000, 1);
}
static void sync_copy(void) { c68k_struc *c = &cpu_main; for (int i = 0; i < 16; i += 2) { WR16(0xA12010 + i, RD16(0xFFFDE0 + i)); WR16(0xFFFDF0 + i, RD16(0xA12020 + i)); } }
int cdbios_main(u32 pc, u32 op) {
	c68k_struc *c = &cpu_main; u32 *d = c->D, *a = c->A;
	if (pc >= 0x20000) return 0;
	if (op == 0xA000) { start_disc(); return 1; }
	if (op == 0xA001) {
		sync_begin(); return 1;
	}
	if (op == 0xA002) {                              /* the other side answers with its bit 1; not for ever */
		if (sync_left > 0 && ((RD8(0xA1200E) ^ RD8(0xA1200F)) & 2)) { sync_left--; c->flag_notZ = 0; return 1; }
		if (sync_left >= 0) sync_copy(); c->flag_notZ = 1;
		if (!RD8(0xFFFE28)) {
			if (RD8(0xFFFE29) & 1) { copy_palette(); WR8(0xFFFE29, RD8(0xFFFE29) & ~1); }
			if (RD8(0xFFFE26) & 1) copy_sprites();
			WR8(0xFFFE27, RD8(0xFFFE27) + 1);
		} else WR8(0xFFFE26, RD8(0xFFFE26) & ~2);
		joypads(); return 1;
	}
	switch (op - 0xA020) {
	case 2: case 3: default_registers(); break;
	case 5: hold(a[1]); REG(6) = 0xFD0C; break;
	case 6: joypads(); break;
	case 7: d[6] = 13; break;
	case 8: vfill(0x40000000, 0x8000, 0); vfill(0x40000010, 40, 0); break;
	case 9: vfill(0x60000002, 0x3000, 0); vfill(0x78000002, 0x500, 0); break;
	case 10: vfill(0x40000010, 40, 0); break;
	case 11: default_registers(); break;
	case 12: for (u32 p = a[1]; ; ) { u32 v = RD16(p); p += 2; a[1] = p; if (!v) break; vreg(v >> 8 & 31, v & 255); } break;
	case 13: vfill(d[0], (d[1] & 0xFFFF) + 1, d[2] & 0xFFFF); break;
	case 14: vfill(d[0], (d[1] & 0xFFFF) + 1, 0); break;
	case 15: case 16: { u32 v = op - 0xA020 == 15 ? 0 : d[2] & 255; vfill(d[0], ((d[1] & 0xFFFF) + 1) / 2, v << 8 | v); break; }
	case 17: case 18: case 19: {                     /* maps: from memory, counting up, one value */
		u32 p = a[1], at = d[0]; int w = (d[1] & 0xFFFF) + 1, h = (d[2] & 0xFFFF) + 1, k = op - 0xA020; u32 v = d[3];
		for (; h; h--) { vcmd(at); for (int i = 0; i < w; i++) if (k == 17) { vdp_write(0, RD16(p)); p += 2; } else if (k == 18) { vdp_write(0, RD16(p) + d[3] & 0xFFFF); p += 2; } else vdp_write(0, v & 0xFFFF); at = next_line(at, RD16(0xFFFE2E)); }
		a[1] = p; break; }
	case 20: case 21: { vcmd(d[0]); vdp_words(d[1], d[2] & 0xFFFF); break; }
	case 22: vreg(1, (RD16(0xFFFDB6) & 255) | 0x40); break;
	case 23: vreg(1, RD16(0xFFFDB6) & 0xBF); break;
	case 24: case 25: { u32 o = RD8(a[1]), n = RD8(a[1] + 1) + 1; for (u32 i = 0; i < n; i++) WR16(0xFFFB80 + o + i * 2, RD16(a[1] + 2 + i * 2)); a[1] += 2 + n * 2; if (op & 1) WR8(0xFFFE29, 1); break; }
	case 26: copy_palette(); break;
	case 27: nemesis(c, a[1], 0, 0); break;
	case 28: nemesis(c, a[1], a[2], 1); break;
	case 30: { u32 n = (d[7] & 0xFFFF) + 1; while (n--) { WR32(a[0], 0); a[0] += 4; } break; }
	case 32: thing(c); break;
	case 35: copy_sprites(); break;
	case 37: hold(a[1]); REG(6) = a[1]; break;
	case 38: vreg(0, RD16(0xFFFDB4) & 0xEF); break;
	case 39: { u32 at = d[0]; vcmd(at); for (int i = 0; i < 4000; i++) { u32 v = RD8(a[1]); a[1]++; if (v == 0xFF) break; if (!v) { at = next_line(at, RD16(0xFFFE2E)); vcmd(at); continue; } vdp_write(0, v + RD16(0xFFFE2C) & 0xFFFF); } break; }
	case 40: letters(c, NULL, a[1], d[0], (d[2] & 0xFFFF) + 1, d[1]); break;
	case 41: letters(c, font8x8, 0, d[0], 96, d[1]); break;
	case 42: WR16(0xFFFE2C, 0); letters(c, font8x8, 0, 0x44000000, 96, 0x0001); break;
	case 44: enigma(c, a[1], a[2], d[0]); break;
	case 45: { u32 at = d[0]; int w = d[1] & 0xFFFF, h = d[2] & 0xFFFF; for (int y = 0; y <= h; y++) { vcmd(at); for (int x = 0; x <= w; x++) vdp_write(0, d[3] + x * (h + 1) + y & 0xFFFF); at = next_line(at, RD16(0xFFFE2E)); } break; }
	case 59: { u32 at = d[0], p = a[1]; int w = d[1] & 0xFFFF, h = d[2] & 0xFFFF; for (int y = 0; y <= h; y++) { vcmd(at); for (int x = 0; x <= w; x++) { vdp_write(0, d[3] & 0xFFFF); d[3]++; } at = next_line(at, RD16(0xFFFE2E)); } (void)p; break; }
	case 46: d[0] = random_number() % ((d[0] & 0xFFFF) ? d[0] & 0xFFFF : 1); break;
	case 47: d[0] = random_number(); break;
	case 48: for (int i = 0; i < 16; i += 2) { WR16(0xA12010 + i, 0); WR16(0xFFFDE0 + i, 0); } WR8(0xA1200E, 0); WR8(0xFFFDDE, 0); break;
	case 49: sync_begin(); if (sync_left >= 0) sync_copy(); break;
	case 56: WR8(0xA12000, 1); break;
	case 57: break;                                  /* the licence and its melody: nothing here */
	case 58: WR16(0xFFFD06, 0x4EF9); WR32(0xFFFD08, a[1]); break;
	case 63: d[0] = (d[0] & ~255) | bcd(d[0] & 255); d[1] = d[0]; break;
	case 64: d[1] = bcd((d[0] & 0xFFFF) / 100) << 8 | bcd((d[0] & 0xFFFF) % 100); break;
	case 65: vfill(0xC0000000, 64, 0); vreg(1, RD16(0xFFFDB6) & 0xBF); break;
	case 66: { int o = d[0] & 0x7E, n = d[1] & 0xFFFF, more = 0; for (int i = 0; i <= n && o + i * 2 < 128; i++) { u32 p = 0xFFFB80 + o + i * 2, v = RD16(p); for (int k = 0; k < 12; k += 4) if (v >> k & 14) v -= 2 << k; if (v) more = 1; WR16(p, v); } WR8(0xFFFE29, 1); c->flag_notZ = more; break; }
	case 67: { int o = RD8(0xFFFE46), n = RD8(0xFFFE47), s = (s16)RD16(0xFFFE48); u32 p = m68k_read32(c, 0xFFFE4A); if (s < 0) break;
		for (int i = 0; i <= n; i++) { u32 v = RD16(p + i * 2), t = 0; for (int k = 0; k < 12; k += 4) { int m = (int)(v >> k & 14) - s; if (m > 0) t |= m << k; } WR16(0xFFFB80 + o + i * 2, t); } WR16(0xFFFE48, s - 2); WR8(0xFFFE29, 1); break; }
	case 68: WR8(0xFFFE46, RD8(a[1])); WR8(0xFFFE47, RD8(a[1] + 1)); WR16(0xFFFE48, 14); WR32(0xFFFE4A, a[1] + 2); break;
	}
	return 1;
}
void cdbios_state(State *s) { STATE(s, sync_left); STATE(s, was); STATE(s, seed); }
