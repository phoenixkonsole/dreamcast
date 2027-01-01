/* The disc: its files, where they go, and the music.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <stdlib.h>
#include <ctype.h>
#include "neo.h"
#include "c68k/c68k.h"
static u8 sector[2048]; static u32 dir_at, dir_size;
static int root(void) {
	if (disc_read(16, sector, 1) || memcmp(sector + 1, "CD001", 5)) return 1;
	u8 *r = sector + 156; dir_at = r[2] | r[3] << 8 | r[4] << 16; dir_size = r[10] | r[11] << 8 | r[12] << 16;
	return 0;
}
static int same(const char *a, const char *b, int n) {   /* b: from the disc, may end with ;1 */
	int i = 0;
	for (; a[i] && a[i] != ';' && i < n; i++) if (toupper((u8)a[i]) != toupper((u8)b[i])) return 0;
	if (i && a[i - 1] == '.' && 0) return 0;
	return i == n || b[i] == ';' || (b[i] == '.' && (i + 1 == n || b[i + 1] == ';'));
}
static int find(const char *name, u32 *at, u32 *size) {
	for (u32 s = 0; s < dir_size; s += 2048) {
		if (disc_read(dir_at + s / 2048, sector, 1)) return 0;
		for (int i = 0; i < 2048 && sector[i]; i += sector[i]) {
			u8 *e = sector + i; if (e[25] & 2) continue;
			if (same(name, (char *)e + 33, e[32])) { *at = e[2] | e[3] << 8 | e[4] << 16; *size = e[10] | e[11] << 8 | e[12] << 16 | (u32)e[13] << 24; return 1; }
		}
	}
	return 0;
}

/* ---- to its place. The bytes are as on the disc */
int cd_copy(int kind, int bank, u32 to, const u8 *p, u32 n) {
	switch (kind) {
	case PRG:
		if (to + n > RAM_SIZE) n = to < RAM_SIZE ? RAM_SIZE - to : 0;
		if (to & 1) { for (u32 i = 0; i < n; i++) neo.ram[(to + i) ^ 1] = p[i]; break; }
		{ u16 *d = (u16 *)(neo.ram + to); for (u32 i = 0; i + 1 < n; i += 2) *d++ = p[i] << 8 | p[i + 1]; if (n & 1) neo.ram[(to + n - 1) ^ 1] = p[n - 1]; }
#ifdef DREAMCAST
		{ extern void m68k_flush_soon(void); m68k_flush_soon(); }
#endif
		break;
	case FIX: to = to >> 1 & 0x1FFFF; if (to + n > 0x20000) n = 0x20000 - to; memcpy(neo.fix + to, p, n); gfx_fix_changed(to, n); break;
	case SPR: to = ((bank << 20) + to) & 0x3FFFFF; if (to + n > 0x400000) n = 0x400000 - to; gfx_spr_write(to, p, n); break;
	case Z80: to = to >> 1 & 0xFFFF; if (to + n > 0x10000) n = 0x10000 - to; memcpy(neo.z80 + to, p, n); break;
	case PCM: to = ((bank << 19) + (to >> 1)) & 0xFFFFF; if (to + n > 0x100000) n = 0x100000 - to; memcpy((u8 *)neo.pcm[0] + to, p, n); break;
	case PAT: {                                    /* a list of addresses in the sound program that have to be moved */
		int base = ((bank << 20) + to) >> 8 & 0xFFFF;
		for (; n >= 10 && (p[0] | p[1]); p += 10, n -= 10) {
			int w[5]; for (int i = 0; i < 5; i++) w[i] = p[2 * i] << 8 | p[2 * i + 1];
			for (int k = 0; k < 4; k++) {
				if (k == 2 && !(w[3] && w[4])) break;
				int at = (w[0] + (int[]){ 0, 2, 5, 7 }[k]) & 0xFFFF, v = ((w[k + 1] + base) >> 1) - (k & 1);
				neo.z80[at] = v; neo.z80[(at + 1) & 0xFFFF] = v >> 8;
			}
		}
		break; }
	}
	return n;
}
static int kind_of(const char *name) {
	const char *e = strrchr(name, '.'); char x[4] = "";
	if (e) for (int i = 0; i < 3 && isalnum((u8)e[1 + i]); i++) x[i] = toupper((u8)e[1 + i]);
	static const char *const k[] = { "PRG", "FIX", "SPR", "Z80", "PCM", "PAT", "OBJ", "ACM", NULL };
	for (int i = 0; k[i]; i++) if (!strcmp(x, k[i])) return i == 6 ? SPR : i == 7 ? PCM : i;
	return x[0] == 'A' && isdigit((u8)x[1]) ? PRG : -1;
}
enum { BUFFER = 32 };
static int load(const char *name, int bank, u32 to) {
	static u8 *b; u32 at, size; int kind = kind_of(name);
	if (!b) b = memalign(32, BUFFER * 2048);
	if (!find(name, &at, &size)) { neo_say("%s is not on the disc\n", name); return 2; }
	if (kind < 0) { neo_say("%s: what is it?\n", name); return 3; }
	int twice = kind == FIX || kind == Z80 || kind == PCM;
	while (size) {
		u32 n = size > BUFFER * 2048 ? BUFFER * 2048 : size;
		if (disc_read(at, b, (n + 2047) / 2048)) return 4;
		cd_copy(kind, bank, to, b, n); if (kind == PAT) break;
		at += BUFFER; to += twice ? 2 * n : n; size -= n;
	}
	if (kind == Z80) neo.z80_stop |= 4;
	return 0;
}
static void loaded(void) {
	if (neo.z80_stop & 4) { neo.z80_stop &= ~7; z80_reset(); ym_reset(); neo.sound_code = neo.sound_reply = 0; }
	if (!(rd16(0x64) | rd16(0x66)) && 0) wr32(0x64, 0xC00438);
	static const u32 zero[] = { 0x10F68C, 0x10F742, 0x10F746 };
	for (int i = 0; i < 3; i++) wr32(zero[i], 0);
	wr8(0x10F6C3, 0); wr8(0x10F6D9, 1); wr8(0x10F6DB, 1); wr8(0x10FDC2, 0); wr8(0x10FDDC, 0); wr8(0x10FDDD, 0); wr8(0x10FE85, 1); wr8(0x10FE88, 0); wr8(0x10FEC4, 1);
}
int cd_load(u32 p) {
	int bad = 0;
	if (!rd8(p)) return 0;
	cdda_pause();
	while (rd8(p)) {
		char name[32]; int n = 0, c;
		while ((c = rd8(p++)) && c != 0xFF) if (n < 31) name[n++] = c;
		name[n] = 0;
		int bank = rd8(p++); p = (p + 1) & ~1;
		int e = load(name, bank, rd32(p)); if (e) bad = e;
		p += 4;
	}
	loaded();
	return bad;
}
int cd_start(void) {
	static char list[2049]; u32 at, size;
	if (root()) return 1;
	memset(neo.ram, 0, RAM_SIZE);
	if (!find("IPL.TXT", &at, &size) || disc_read(at, list, 1)) return 2;
	if (size > 2048) size = 2048;
	list[size] = 0;
	for (char *l = list; *l && *l != 0x1A; ) {
		char name[32]; int n = 0; while (*l && *l != ',' && *l != '\r' && *l != '\n' && *l != 0x1A) { if (n < 31 && *l > ' ') name[n++] = *l; l++; }
		name[n] = 0;
		int bank = 0; u32 to = 0;
		if (*l == ',') { bank = strtol(l + 1, &l, 16); while (*l == ' ') l++; if (*l == ',') to = strtoul(l + 1, &l, 16); }
		while (*l && *l != '\n' && *l != 0x1A) l++;
		if (*l == '\n') l++;
		if (n) { neo_say("%s %x %x\n", name, bank, to); int e = load(name, bank, to); if (e) return e; }
	}
	loaded();
	return 0;
}

void cd_upload(void) {
	int zone = rd8(0x10FEDA), bank = rd8(0x10FEDB); u32 to = rd32(0x10FEF4), from = rd32(0x10FEF8), n = rd32(0x10FEFC);
	static const s8 kinds[8] = { PRG, FIX, SPR, Z80, PCM, PAT, 6, 7 };
	int kind = kinds[zone & 7], twice = kind == FIX || kind == Z80 || kind == PCM;
	static u8 b[1024] __attribute__((aligned(32)));
	if (n > 0x400000) return;
	if (kind == 6) { for (u32 i = 0; i + 1 < n; i += 2) wr16(0x400000 + to + i, rd16(from + i)); wr32(0x10FEF4, to + n); return; }
	if (kind == PAT) { for (int i = 0; i < 1024; i++) b[i] = rd8(from + i); cd_copy(PAT, bank, to, b, 1024); return; }
	if (kind == 7) {                               /* a 0 is followed by how many of them */
		u32 end = from + 4 + rd32(from), have = 0; from += 4;
		while (from < end) {
			u32 v = rd32(from), k = 1; from += 4; if (!v) { k = rd32(from); from += 4; if (k > 0x100000) return; }
			while (k--) {
				b[have] = v >> 24; b[have + 1] = v >> 16; b[have + 2] = v >> 8; b[have + 3] = v; have += 4;
				if (have == 1024 || to + have >= 0x100000) { cd_copy(SPR, bank, to, b, have); to += have; have = 0; if (to >= 0x100000) { to -= 0x100000; bank++; } }
			}
		}
		if (have) cd_copy(SPR, bank, to, b, have); to += have;
		wr32(0x10FEF4, to); wr8(0x10FEDB, bank); return;
	}
	while (n) {
		u32 k = n > 1024 ? 1024 : n;
		if (!((from | k) & 1) && from + k <= RAM_SIZE) { const u16 *q = (const u16 *)(neo.ram + from); u16 *d = (u16 *)b; for (u32 i = 0; i < k; i += 2) { u32 v = *q++; *d++ = v << 8 | v >> 8; } }
		else for (u32 i = 0; i < k; i++) b[i] = rd8(from + i);
		cd_copy(kind, bank, to, b, k);
		from += k; n -= k; to += twice ? 2 * k : k;
		if ((kind == SPR || kind == PCM) && to >= 0x100000) { to -= 0x100000; bank++; }
	}
	wr32(0x10FEF4, to); wr32(0x10FEF8, from); wr8(0x10FEDB, bank);
}

void cd_command(int cmd, int bcd) {
	int t = (bcd >> 4) * 10 + (bcd & 15);
	if (cmd > 7 || (!cmd && !bcd)) return;
	wr8(0x10F64B, bcd); wr8(0x10F6F8, bcd); wr8(0x10F6F7, cmd); wr8(0x10F6F6, cmd); wr8(0x10F6D9, 1);
	switch (cmd & 3) {
	case 0: case 1: if (t > 1 && t < 100) cdda_play(t, !(cmd & 1)); else if (!t) cdda_resume(); break;
	case 2: cdda_pause(); break;
	case 3: cdda_resume(); break;
	}
}
