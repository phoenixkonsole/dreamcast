/* Memory and the devices of the N64: addresses, DMA, interrupts, cartridge, controllers, memories for saves.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include "n64.h"
#include "rsp.h"

u8 *rdram; u32 rdram_size = 4 << 20;
u32 spmem[2048] __attribute__((aligned(32)));
struct Vi vi; struct Sp sp; struct Dp dp;
struct Rom rom; struct Pad pad[4];
int (*rom_source)(u32, void *, u32); const u32 *rom_whole; const u32 *(*rom_page)(u32 at);
u8 save_data[131072] __attribute__((aligned(4))); int save_dirty;
u8 pak_kind[4] = { PAK_MEMORY }, pak_data[32768]; int pak_dirty;
u8 pif_ram[64];
#define SMALL __attribute__((cold))                     /* rare enough that its size counts more */
static struct { u32 mode, intr, mask; } mi;
static struct { u32 addr[2], len[2], rate, on, carry; int n; u64 end; } ai;
static struct { u32 dram, cart, status, dom[8], open; u8 held; } pi;
static struct { u32 dram, status; } si;
static u32 ri[8], rdreg[16];
static u32 flash_status[2]; static int flash_mode; static u32 flash_at; static u8 flash_page[128];
typedef struct { u32 mask, hi, lo[2]; } Tlb; static Tlb tlb[32];
struct mem_seen mem_seen[64];                       /* what was translated last */
static struct { u32 page, frame; int write; } far_seen;      /* and the last one that is not memory: page is a MEM_TAG */

/* ---- interrupts */
static void mi_update(void) {
	if (mi.intr & mi.mask) { if (!(cpu.cop0[C0_CAUSE] & 0x400)) { cpu.cop0[C0_CAUSE] |= 0x400; cpu_soon(); } } else cpu.cop0[C0_CAUSE] &= ~0x400u;
}
void mi_raise(int b) { mi.intr |= b; mi_update(); }
void mi_drop(int b) { mi.intr &= ~b; mi_update(); }

/* ---- translation */
static int faulted; int fault_code; u32 fault_vector;
int mem_fault(void) { int f = faulted; faulted = 0; return f; }
static u32 miss(u32 a, int code, int refill) {
	faulted = 1; fault_code = code; fault_vector = refill && !(cpu.cop0[C0_STATUS] & ST_EXL) ? 0 : 0x180;
	cpu.cop0[C0_BADV] = a; cpu.cop0[C0_CONTEXT] = (cpu.cop0[C0_CONTEXT] & 0xFF800000) | (a >> 13 << 4);
	cpu.cop0[C0_HI] = (a & 0xFFFFE000) | (cpu.cop0[C0_HI] & 255);
	return ~0u;
}
static u32 found(int i, u32 a, u32 *lo) {           /* where entry i has this address; ~0: it does not */
	u32 m = tlb[i].mask | 0x1FFF; if (((a ^ tlb[i].hi) & ~m) || !(tlb[i].lo[0] | tlb[i].lo[1]) || (!(tlb[i].lo[0] & tlb[i].lo[1] & 1) && (tlb[i].hi & 255) != (cpu.cop0[C0_HI] & 255))) return ~0u;
	u32 half = (m >> 1) + 1; *lo = tlb[i].lo[(a & half) != 0];
	return (((*lo >> 6 << 12) & ~(half - 1)) | (a & (half - 1))) & 0x1FFFFFFF;
}
u32 mem_phys(u32 a, int write) {
	if ((a & 0xC0000000) == 0x80000000) return a & 0x1FFFFFFF;
	u32 h = MEM_SEEN(a), lo;
	const u32 tag = MEM_TAG(a); struct mem_seen *m = &mem_seen[h];
	if ((write ? m->write : m->read) == tag) return m->frame | (a & 4095);
	if (far_seen.page == tag && far_seen.write >= write) return far_seen.frame | (a & 4095);
	for (int i = 0; i < 32; i++) {
		u32 p = found(i, a, &lo); if (p == ~0u) continue;
		if (!(lo & 2)) return miss(a, write ? 3 : 2, 0);
		if (write && !(lo & 4)) return miss(a, 1, 0);
		if (p >= rdram_size) { far_seen.page = tag; far_seen.frame = p & ~4095u; far_seen.write = write; return p; }
		m->read = tag; m->write = write ? tag : 0; m->frame = p & ~4095u; m->host = (u32)(uintptr_t)rdram + m->frame - (a & ~4095u);
		return p;
	}
	return miss(a, write ? 3 : 2, 1);
}
u32 mem_look(u32 a, int write) {                    /* the same without consequences: ~0 when it is not memory */
	if ((a & 0xC0000000) == 0x80000000) { a &= 0x1FFFFFFF; return a < rdram_size ? a : ~0u; }
	const struct mem_seen *m = &mem_seen[MEM_SEEN(a)]; u32 lo; if ((write ? m->write : m->read) == MEM_TAG(a)) return m->frame | (a & 4095);
	for (int i = 0; i < 32; i++) { u32 p = found(i, a, &lo); if (p != ~0u) return (lo & 2) && (!write || lo & 4) && p < rdram_size ? p : ~0u; }
	return ~0u;
}
/* Programs at translated addresses. What was made from a page stays when its entry is replaced by another one: a real N64
 * would only stop to put the same one in again. When it comes back from somewhere else, what was made from it goes. When
 * something else is loaded to its place that goes too, as always; new translations are only made from what the TLB has now */
static struct { u32 page, place; } last[16]; static u32 code_page[2048];      /* last: what the TLB has now, by the page */ static int mapped; static void nothing(u32 a) { (void)a; } void (*cpu_moved)(u32) = nothing;
static void tlb_forget(void) { memset(mem_seen, 0, sizeof mem_seen); far_seen.page = 0; memset(last, 0, sizeof last); }
/* Each page can be at four places of the list: programs with pages at 0x7000A000 and 0x7F00A000 would lose one for the other all the time */
#define CODE_SET(a) (((a) >> 12) * 0x9E3779B1u >> 23 << 2)
static u32 *code_seen(u32 a) { u32 *c = &code_page[CODE_SET(a)]; for (int w = 0; w < 4; w++) if (c[w] && !((c[w] ^ a) >> 12)) return &c[w]; return NULL; }
static u32 *code_new(u32 a) {
	static int next; u32 *c = &code_page[CODE_SET(a)]; for (int w = 0; w < 4; w++) if (!c[w]) return &c[w];
	c += next++ & 3; u32 f = *c << 12 & 0x7FF000; *c = 0; memset(last, 0, sizeof last); cpu_moved(f); return c;
}
static void code_check(int i, u32 *c) {             /* does the new entry i have this page somewhere else? */
	u32 lo, p = found(i, *c & ~4095u, &lo);
	if (p != ~0u && lo & 2 && p >> 12 != (*c & 0x7FF)) { u32 f = *c << 12 & 0x7FF000; *c = 0; cpu_moved(f); }
}
u32 mem_code(u32 pc) {
	if ((pc & 0xC0000000) == 0x80000000) { pc &= 0x1FFFFFFF; return pc + 8 < rdram_size ? pc : ~0u; }
	if (!mapped) return ~0u;
	u32 page = pc >> 12 << 12 | 0x800;
	typeof(&last[0]) l = &last[pc >> 12 & 15]; if (l->page == page) return l->place | (pc & 4095);
	u32 lo, p = ~0u; for (int i = 0; i < 32 && p == ~0u; i++) p = found(i, pc, &lo);
	if (p == ~0u || !(lo & 2) || p >= rdram_size) return ~0u;
	u32 *c = code_seen(pc); if (!c) c = code_new(pc); else if (*c != (page | p >> 12)) cpu_moved(*c << 12 & 0x7FF000);
	l->page = page; l->place = p & ~4095u; *c = page | p >> 12; return p;
}
/* Large pages above 0xC0000000 are put into the MMU of this machine, then translated programs get at them without a call.
 * Only pieces of 1 MB for reading and writing; everything else goes through mem_phys */
void (*mem_map)(u32 a, u32 to);                     /* by the platform: this MB is there from now on; to ~0: no longer */
static u32 big[8];                                  /* what is there: the address, or 0. An entry is given away once */
int mem_direct(u32 a) { if (a < 0xC0000000) return 0; for (int x = 0; x < 8; x++) if (big[x] == (a & 0xFFF00000)) return 1; return 0; }
/* Programs that are at such pages below 0x80000000 as a whole get at their own variables all the time, at addresses that are known
 * when they are translated. The entry is remembered: when another one takes its place, what was made with it is void */
static u32 fixed;
u32 mem_fixed(u32 a) {
	static u32 page = ~0u, place; if (a >= 0x80000000 || !mapped) return ~0u;
	if (fixed && a >> 20 == page) return place | (a & 0xFFFFF);
	for (int i = 0; i < 32; i++) {
		u32 lo, p; if (tlb[i].mask < 0x1FE000 || !(tlb[i].lo[0] & tlb[i].lo[1] & 1)) continue;
		p = found(i, a, &lo); if (p == ~0u) continue;
		if ((lo & 6) != 6 || (p & ~0xFFFFFu) + (1 << 20) > rdram_size) return ~0u;
		fixed |= 1u << i; page = a >> 20; place = p & ~0xFFFFFu; return p;
	}
	return ~0u;
}
static void map_big(int i, int on) {
	u32 half = (tlb[i].mask + 0x2000) >> 1, lo; if (!mem_map || half < 1 << 20 || tlb[i].hi < 0xC0000000 || (on && !(tlb[i].lo[0] & tlb[i].lo[1] & 1))) return;
	for (u32 k = 0; k < half * 2 && k < 32 << 20; k += 1 << 20) {
		u32 a = tlb[i].hi + k, p = found(i, a, &lo);
		if (!on) { for (int x = 0; x < 8; x++) if (big[x] == a) { big[x] = 1; mem_map(a, ~0u); } continue; }
		if (p == ~0u || (lo & 6) != 6 || p & 0xFFFFF || p >= rdram_size) continue;
		int x = 0; while (x < 8 && big[x]) x++; if (x == 8) return;
		big[x] = a; mem_map(a, p);
	}
}
SMALL void tlb_write(int i) {
	u32 m = cpu.cop0[C0_MASK] & 0x1FFE000, l0 = cpu.cop0[C0_LO0], l1 = cpu.cop0[C0_LO1];
	/* The start of many programs makes entries for a debugger, at 0xC0000000 or to places where no N64 has anything */
	int code = (l0 & 2 && (l0 >> 6) < 0x20000) || (l1 & 2 && (l1 >> 6) < 0x20000);
	map_big(i, 0); const Tlb was = tlb[i];
	tlb[i].mask = m; tlb[i].hi = cpu.cop0[C0_HI] & ~m; tlb[i].lo[0] = l0; tlb[i].lo[1] = l1;
	if (fixed >> i & 1 && (was.mask != tlb[i].mask || was.hi != tlb[i].hi || was.lo[0] != tlb[i].lo[0] || was.lo[1] != tlb[i].lo[1])) { fixed = 0; cpu_forget(0, ~0u); }
	tlb_forget(); map_big(i, 1);
	/* From now on addresses are translated. Above 0x80000000 translated programs find out by themselves */
	if (code && (tlb[i].hi < 0x80000000 || tlb[i].hi >= 0xC0000000)) { mapped = 1; cpu_forget(~0u, 0); }
	u32 pages = ((m | 0x1FFF) + 1) >> 12; if (pages > 2048) pages = 2048;
	if (mapped) cpu_forget(2, 0);
	if (mapped && pages > 512) { for (int k = 0; k < 2048; k++) if (code_page[k]) code_check(i, &code_page[k]); }
	else if (mapped) for (u32 n = 0; n < pages; n++) { u32 *c = code_seen(tlb[i].hi + (n << 12)); if (c) code_check(i, c); }
}
void tlb_read(void) {
	int i = cpu.cop0[C0_INDEX] & 31; u32 g = tlb[i].lo[0] & tlb[i].lo[1] & 1;
	cpu.cop0[C0_MASK] = tlb[i].mask; cpu.cop0[C0_HI] = tlb[i].hi; cpu.cop0[C0_LO0] = (tlb[i].lo[0] & ~1u) | g; cpu.cop0[C0_LO1] = (tlb[i].lo[1] & ~1u) | g;
}
void tlb_probe(void) {
	u32 h = cpu.cop0[C0_HI];
	cpu.cop0[C0_INDEX] = 0x80000000;
	for (int i = 0; i < 32; i++) if (!((h ^ tlb[i].hi) & ~(tlb[i].mask | 0x1FFF)) && ((tlb[i].lo[0] & tlb[i].lo[1] & 1) || (h & 255) == (tlb[i].hi & 255))) { cpu.cop0[C0_INDEX] = i; return; }
}

/* ---- cartridge */
static u32 swap(u32 v) { return __builtin_bswap32(v); }
#define CACHE 8
static u32 near_at = ~0u, near_word[CACHE];
u32 rom_word(u32 at) {
	at &= ~3u;
	if (at >= rom.size) return (at & 0xFFFF) << 16 | (at & 0xFFFF);        /* nobody answers: the address stays on the bus */
	if (rom_whole) return rom_whole[at >> 2];
	if (rom_page) return rom_page(at)[(at & (ROM_PAGE - 1)) >> 2];
	if (at - near_at >= CACHE * 4) { near_at = at & ~(CACHE * 4 - 1); rom_source(near_at, near_word, CACHE * 4); for (int i = 0; i < CACHE; i++) near_word[i] = swap(near_word[i]); }
	return near_word[(at - near_at) >> 2];
}
void rom_read(u32 at, u32 to, u32 n) {
	if (to >= rdram_size) return;
	if (n > rdram_size - to) n = rdram_size - to;
	if (rom_page && !rom_whole) {                   /* a piece at a time comes from the disc */
		while (n) {
			u32 k = ROM_PAGE - (at & (ROM_PAGE - 1)); if (k > n) k = n;
			if (at < rom.size) { rom_whole = rom_page(at) - ((at & ~(ROM_PAGE - 1)) >> 2); rom_read(at, to, k); rom_whole = NULL; } else for (u32 i = 0; i < k; i++) RAM8(to + i) = 0;
			at += k; to += k; n -= k;
		}
		return;
	}
	if (rom_whole) {
		u32 have = at < rom.size ? rom.size - at : 0, k = n < have ? n : have, i = 0;
		if (!((at | to) & 3)) { i = k & ~3u; memcpy(rdram + to, (const u8 *)rom_whole + at, i); }
		else if (!((at | to) & 1) && k > 3) {       /* half a word further here than there */
			if (to & 2) { RAM16(to) = *(const u16 *)((const u8 *)rom_whole + (at ^ 2)); i = 2; }
			if ((at + i) & 3) { const u32 *s = (const u32 *)((const u8 *)rom_whole + (at + i - 2)); u32 *d = &RAM32(to + i), v = *s++; for (u32 n = (k - i) >> 2; n; n--) { u32 w = *s++; *d++ = v << 16 | w >> 16; v = w; } i += (k - i) & ~3u; }
			else { memcpy(rdram + to + i, (const u8 *)rom_whole + at + i, (k - i) & ~3u); i += (k - i) & ~3u; }
		}
		for (; i < k; i++) RAM8(to + i) = ((const u8 *)rom_whole)[(at + i) ^ 3];
		for (; i < n; i++) RAM8(to + i) = 0;
		return;
	}
	static u32 part[512] __attribute__((aligned(32)));
	while (n) {
		u32 k = n < sizeof part ? n : sizeof part, i = 0;
		rom_source(at, part, k);
		if (!(to & 3)) for (; i + 3 < k; i += 4) RAM32(to + i) = swap(part[i >> 2]);
		for (; i < k; i++) RAM8(to + i) = ((u8 *)part)[i];
		at += k; to += k; n -= k;
	}
}

static const struct { char id[4]; u8 save; } known[] = {   /* what cannot be found out by watching the program */
	{ "NYS", SAVE_EEP16 }, { "NB7", SAVE_EEP16 }, { "NDO", SAVE_EEP16 }, { "NFU", SAVE_EEP16 }, { "NPD", SAVE_EEP16 }, { "NMX", SAVE_EEP16 },
	{ "NRZ", SAVE_EEP16 }, { "NM8", SAVE_EEP16 }, { "NCW", SAVE_EEP16 }, { "NEV", SAVE_EEP16 }, { "NGC", SAVE_EEP16 }, { "NEP", SAVE_EEP16 }, { "NUB", SAVE_EEP16 },
};
SMALL int rom_open(const u8 h[4096]) {
	if (h[0] != 0x80) return -1;
	for (int i = 0; i < 20; i++) rom.title[i] = h[0x20 + i] < 32 || h[0x20 + i] > 126 ? ' ' : h[0x20 + i];
	rom.title[20] = 0; for (int i = 19; i >= 0 && rom.title[i] == ' '; i--) rom.title[i] = 0;
	memcpy(rom.id, h + 0x3B, 4); rom.id[4] = 0;
	if (!memcmp(rom.id, "NCT", 3)) memset(pak_kind, PAK_NONE, 4);        /* does not go on while there is one with memory */
	for (int i = 0; i < 2; i++) rom.crc[i] = h[16 + i * 4] << 24 | h[17 + i * 4] << 16 | h[18 + i * 4] << 8 | h[19 + i * 4];
	rom.pal = strchr("DFIPSUXYH", h[0x3E]) != NULL && h[0x3E]; rom.save = SAVE_NONE;
	if (h[0x3C] == 'E' && h[0x3D] == 'D') { static const u8 kind[16] = { SAVE_NONE, SAVE_EEP4, SAVE_EEP16, SAVE_SRAM, SAVE_SRAM, SAVE_FLASH, SAVE_SRAM }; rom.save = kind[h[0x3F] >> 4]; }
	for (unsigned i = 0; i < sizeof known / sizeof *known; i++) if (!memcmp(known[i].id, h + 0x3B, 3)) rom.save = known[i].save;
	/* which chip belongs to the starter: known by its CRC-32 */
	u32 crc = ~0u; for (int i = 0x40; i < 0x1000; i++) { crc ^= h[i]; for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0); }
	crc = ~crc; rom.cic = crc == 0x0B050EE0 ? 6103 : crc == 0x98BC2C86 ? 6105 : crc == 0xACC8580A ? 6106 : 6102;
	return 0;
}
int save_size(void) { return rom.save == SAVE_EEP4 ? 512 : rom.save == SAVE_EEP16 ? 2048 : rom.save == SAVE_SRAM ? 32768 : rom.save == SAVE_FLASH ? 131072 : 0; }

/* the memory for saves on the cartridge: SRAM, or flash memory, which takes commands */
static void flash_command(u32 v) {
	switch (v >> 24) {
	case 0x4B: flash_at = (v & 0xFFFF) * 128; break;
	case 0x78: flash_mode = 1; flash_status[0] = 0x11118008; flash_status[1] = 0xC2001E; break;           /* erase */
	case 0xA5: flash_at = (v & 0xFFFF) * 128; flash_status[0] = 0x11118004; flash_status[1] = 0xC2001E; break;
	case 0xB4: flash_mode = 2; break;                                                                      /* write */
	case 0xD2:
		if (flash_at + 128 <= sizeof save_data) { if (flash_mode == 1) memset(save_data + (flash_at & ~0x3FFFu & 0x1FFFF), 0xFF, flash_at & 0x3FFF ? 128 : 0x4000); else if (flash_mode == 2) memcpy(save_data + flash_at, flash_page, 128); save_dirty++; }
		break;
	case 0xE1: flash_mode = 3; flash_status[0] = 0x11118001; flash_status[1] = 0xC2001E; break;           /* status */
	case 0xF0: flash_mode = 4; flash_status[0] = 0x11118004; flash_status[1] = 0xF0000000; break;         /* read */
	}
}
static void save_dma(int to_ram, u32 at, u32 d, u32 n) {
	at &= 0x7FFFFFF;
	if (rom.save == SAVE_FLASH) {
		if (to_ram && flash_mode == 3) { RAM32(d & ~3u) = flash_status[0]; RAM32((d & ~3u) + 4) = flash_status[1]; return; }
		if (!to_ram) { for (u32 i = 0; i < n && i < 128; i++) flash_page[i] = RAM8(d + i); return; }
		at = (at & 0xFFFF) * 2;
	} else if (rom.save != SAVE_SRAM) { rom.save = SAVE_SRAM; }
	u32 size = save_size();
	for (u32 i = 0; i < n && d + i < rdram_size; i++) { u32 a = (at + i) & (size - 1); if (to_ram) RAM8(d + i) = save_data[a]; else save_data[a] = RAM8(d + i); }
	if (!to_ram) save_dirty++;
}
static void pi_dma(int to_ram, u32 len) {
	u32 n = (len & 0xFFFFFF) + 1, d = pi.dram & 0xFFFFFE, c = pi.cart & ~1u;
	if (to_ram && n & 1 && n >= 127) n++;           /* only short ones can be odd */
	if (c >= 0x10000000 && c < 0x1FC00000) { if (to_ram) { rom_read(c - 0x10000000, d, n); cpu_forget(d, d + n); } }
	else if (c >= 0x08000000 && c < 0x10000000) save_dma(to_ram, c - 0x08000000, d, n);
	else if (to_ram && d < rdram_size) for (u32 i = 0; i < n && d + i < rdram_size; i++) RAM8(d + i) = 0;
	pi.dram = (d + n + 7) & 0xFFFFF8; pi.cart = c + n; pi.status |= 1;
	ev_in(EV_PI, 400 + n * 8);
}

/* ---- PIF */
static u8 pak_crc(const u8 *p) {
	int c = 0;
	for (int i = 0; i <= 32; i++) for (int b = 7; b >= 0; b--) { int x = c & 128 ? 0x85 : 0; c = (c << 1 & 255) | (i < 32 ? p[i] >> b & 1 : 0); c ^= x; }
	return c;
}
void pak_format(void) {                            /* an empty Controller Pak */
	memset(pak_data, 0, sizeof pak_data);
	static const int at[4] = { 0x20, 0x60, 0x80, 0xC0 };
	for (int k = 0; k < 4; k++) {
		u8 *p = pak_data + at[k]; for (int i = 0; i < 24; i++) p[i] = i * 37 + 11;
		p[24] = 0; p[25] = 1; p[26] = 1; p[27] = 0;
		u32 s = 0; for (int i = 0; i < 28; i += 2) s += p[i] << 8 | p[i + 1];
		p[28] = s >> 8; p[29] = s; s = 0xFFF2 - (s & 0xFFFF); p[30] = s >> 8; p[31] = s;
	}
	for (int k = 1; k < 3; k++) { u8 *p = pak_data + 256 * k; u32 s = 0; for (int i = 5; i < 128; i++) { p[i * 2 + 1] = 3; s += 3; } p[1] = s; }
}
static void joybus(int port, const u8 *tx, int nt, u8 *rx, int nr, u8 *flag) {
	u8 out[36] = { 0 }; int n = 0;
	if (port < 4) {
		if (!pad[port].there) { *flag |= 0x80; return; }
		switch (tx[0]) {
		case 0: case 0xFF: out[0] = 5; out[2] = pak_kind[port] ? 1 : 0; n = 3; break;
		case 1: out[0] = pad[port].buttons >> 8; out[1] = pad[port].buttons; out[2] = pad[port].x; out[3] = pad[port].y; n = 4; break;
		case 2: {
			u32 a = (tx[1] << 8 | tx[2]) & 0xFFE0;
			if (pak_kind[port] == PAK_RUMBLE) memset(out, a >= 0x8000 && a < 0x9000 ? 0x80 : 0, 32); else if (pak_kind[port] == PAK_MEMORY && a < 0x8000) memcpy(out, pak_data + a, 32);
			out[32] = pak_crc(out); if (!pak_kind[port]) out[32] ^= 255;
			n = 33; break;
		}
		case 3: {
			u32 a = (tx[1] << 8 | tx[2]) & 0xFFE0;
			if (nt < 35) break;
			if (pak_kind[port] == PAK_RUMBLE) { if (a == 0xC000) pad[port].rumble = tx[3]; } else if (pak_kind[port] == PAK_MEMORY && a < 0x8000 && memcmp(pak_data + a, tx + 3, 32)) { memcpy(pak_data + a, tx + 3, 32); pak_dirty++; }
			out[0] = pak_crc(tx + 3); if (!pak_kind[port]) out[0] ^= 255;
			n = 1; break;
		}
		default: *flag |= 0x80; return;
		}
	} else if (port == 4) {
		if (tx[0] == 0 || tx[0] == 0xFF) { if (rom.save == SAVE_NONE) { rom.save = SAVE_EEP4; } if (rom.save > SAVE_EEP16) { *flag |= 0x80; return; } out[1] = rom.save == SAVE_EEP16 ? 0xC0 : 0x80; n = 3; }
		else if (tx[0] == 4) { memcpy(out, save_data + (tx[1] * 8 & (save_size() ? save_size() - 1 : 511)), 8); n = 8; }
		else if (tx[0] == 5 && nt >= 10) { u8 *p = save_data + (tx[1] * 8 & (save_size() ? save_size() - 1 : 511)); if (memcmp(p, tx + 2, 8)) { memcpy(p, tx + 2, 8); save_dirty++; } n = 1; }
		else { *flag |= 0x80; return; }
	} else { *flag |= 0x80; return; }
	if (nr > n) memset(rx + n, 0, nr - n);
	memcpy(rx, out, n < nr ? n : nr);
}
static u32 on_the_wire;                             /* bytes for the pads in the last command and its answers */
void pif_command(void) {
	int at = 0, port = 0; on_the_wire = 0;
	while (at < 63 && port < 6) {
		int t = pif_ram[at];
		if (t == 0xFE) break;
		if (t == 0) { at++; port++; continue; }
		if (t == 0xFF || t == 0xFD) { at++; if (t == 0xFD) port++; continue; }
		t &= 63;
		int r = pif_ram[at + 1] & 63;
		if (pif_ram[at + 1] == 0xFE || at + 2 + t + r > 64) break;
		pif_ram[at + 1] = r;
		joybus(port++, pif_ram + at + 2, t, pif_ram + at + 2 + t, r, pif_ram + at + 1); if (port < 5) on_the_wire += t + (pif_ram[at + 1] & 0x80 ? 1 : r);
		at += 2 + t + r;
	}
}
static void si_dma(int write) {
	u32 d = si.dram & 0xFFFFF8;
	if (d + 64 > rdram_size) return;
	/* A program that asks for the pads again and again while it waits (100 times for a picture) gets the time it takes on a real
	 * one: a bit is 4 us on the wire. Then it does so less often. For all others the answer comes at once */
	static u64 last; static int often; if (!write) { if (now() - last < 60000) often++; else often = 0; last = now(); }
	if (write) { for (int i = 0; i < 64; i++) pif_ram[i] = RAM8(d + i); on_the_wire = 0; }
	else { if (pif_ram[63] & 1 || 1) pif_command(); for (int i = 0; i < 64; i++) RAM8(d + i) = pif_ram[i]; }
	si.status |= 1; ev_in(EV_SI, often > 4 ? 6000 + on_the_wire * 3000 : 6000);
}

/* ---- audio */
static u32 ai_rate(void) { return (rom.pal ? 49656530u : 48681812u) / (ai.rate + 1); }
static void ai_start(void) {
	u64 t = (u64)(ai.len[0] >> 2) * 93750000u / ai_rate();
	/* When a buffer ends at a border of 8 KB the carry is only added when the next one starts: that starts 8 KB behind what the
	 * program says. Programs know that and say 8 KB less */
	if (ai.carry) ai.addr[0] = (ai.addr[0] + 0x2000) & 0xFFFFF8;
	ai.carry = !((ai.addr[0] + ai.len[0]) & 0x1FFF);
	ai_play(ai.addr[0], ai.len[0], ai_rate());
	ai.end = now() + t; ev_in(EV_AI, (u32)t);
	mi_raise(MI_AI);
}
static u32 ai_left(void) {
	if (!ai.n) return 0;
	u64 t = now(); if (t >= ai.end) return 0;
	u32 r = (u32)((ai.end - t) * ai_rate() / 93750000u) << 2 & ~7u;
	return r > ai.len[0] ? ai.len[0] : r;
}

/* ---- signal processor: registers and its DMA */
void sp_dma(int from_sp, u32 v) {
	u32 len = ((v & 0xFFF) | 7) + 1, n = (v >> 12 & 255) + 1, skip = v >> 20 & 0xFF8, m = sp.mem & 0x1FF8, d = sp.dram & 0xFFFFF8, bank = m & 0x1000;
	if (bank && !from_sp) rsp_new = 1;
	while (n--) {
		if (d + len <= rdram_size && (m & 0xFFF) + len <= 0x1000) {      /* nearly always */
			u32 *s = &spmem[(bank | (m & 0xFFC)) >> 2], *r = &RAM32(d), *from = from_sp ? s : r, *to = from_sp ? r : s;
			for (u32 i = len >> 3; i; i--) { u32 p = *from++, q = *from++; *to++ = p; *to++ = q; }
			d += len; m += len;
		} else for (u32 i = 0; i < len; i += 4, d += 4, m += 4) {
			u32 *s = &spmem[(bank | (m & 0xFFC)) >> 2];
			if (d < rdram_size) { if (from_sp) RAM32(d) = *s; else *s = RAM32(d); } else if (!from_sp) *s = 0;
		}
		d += skip;
	}
	sp.mem = bank | (m & 0xFFF); sp.dram = d;
}
void sp_status_write(u32 v) {
	u32 s = sp.status, was = s;
#define BIT(set, clear, bit) if ((v >> (set) & 1) != (v >> (clear) & 1)) s = v >> (set) & 1 ? s | (bit) : s & ~(u32)(bit)
	BIT(1, 0, 1); if (v & 4) s &= ~2u; BIT(6, 5, 0x20); BIT(8, 7, 0x40);
	for (int i = 0; i < 8; i++) BIT(10 + i * 2, 9 + i * 2, 0x80 << i);
	sp.status = s;
	if ((v >> 3 & 3) == 1) mi_drop(MI_SP); else if ((v >> 3 & 3) == 2) mi_raise(MI_SP);
	if ((was & 1 && !(s & 1)) || rsp.going == 2) ev_in(EV_SP, 40);          /* it starts a moment later: the program goes on first */
}
static void sp_start(void) {
	if (sp.status & SPS_HALT) return;
	stats.tasks++;
	if (!rsp.going && hle_task()) return;
	rsp_run();
}

/* ---- drawing processor: registers */
static int dp_held;
void dp_reg_write(int r, u32 v) {
	if (r == 0) { if (!(dp.status & 0x400)) dp.start = v & 0xFFFFF8; dp.status |= 0x400; }
	else if (r == 1) {
		dp.end = v & 0xFFFFF8;
		if (dp.status & 0x400) { dp.cur = dp.start; dp.status &= ~0x400u; }
		if (dp.status & 2) return;                  /* frozen */
	run:;
		static u32 part[64]; static u32 have;       /* a command can be in two pieces */
		int sync = 0;
		while (dp.cur < dp.end) {
			const u32 *w; u32 room = (dp.end - dp.cur) >> 2;
			if (dp.status & 1) {                    /* from the DMEM, a ring */
				static u32 ring[1024]; if (room > 1024) room = 1024;
				for (u32 i = 0; i < room; i++) ring[i] = spmem[((dp.cur >> 2) + i) & 1023];
				w = ring;
			} else { if (dp.cur >= rdram_size) break; if (dp.cur + room * 4 > rdram_size) room = (rdram_size - dp.cur) >> 2; w = &RAM32(dp.cur); }
			if (have) {
				while (room && have < 64) { part[have++] = *w++; room--; dp.cur += 4; if (!(have & 1)) { int k = rdp_run(part, have); if (k) { sync |= k < 0; have = 0; break; } } }
				continue;
			}
			int used = rdp_run(w, room);
			if (used < 0) { sync = 1; used = -used; }
			dp.cur += used * 4;
			if (!used) { if (room > 63) room = 63; memcpy(part, w, room * 4); have = room; dp.cur += room * 4; }
		}
		dp.cur = dp.end;
		if (sync) ev_in(EV_DP, 4000);
		dp.status |= 0x80;
	} else if (r == 3) {
		if (v & 1) dp.status &= ~1u; if (v & 2) dp.status |= 1; if (v & 4) { dp.status &= ~2u; if (dp_held) { dp_held = 0; ev_in(EV_DP, 400); } if (dp.cur < dp.end) goto run; } if (v & 8) dp.status |= 2;
	}
}

/* ---- display */
static u64 vi_start; static u32 vi_field;
static u32 vi_cycles(void) { return rom.pal ? 93750000 / 50 : 1564062; }
static u32 vi_current(void) {
	u32 lines = (vi.r[VI_VSYNC] & 0x3FF) + 1; if (lines < 100) lines = 525;
	u32 l = (u32)((now() - vi_start) * lines / vi_cycles()) + (vi.r[VI_INTR] & 0x3FF);
	l %= lines;
	return (l & ~1u) | (vi.r[VI_CONTROL] & 0x40 ? vi_field : 0);
}

static int framed;
void ev_do(int ev) {
	switch (ev) {
	case EV_VI: vi_start = now(); vi_field ^= 1; ev_in(EV_VI, vi_cycles()); framed = 1; if (!(vi.r[VI_INTR] & 0x200) || (vi.r[VI_VSYNC] & 0x3FF)) mi_raise(MI_VI); break;
	case EV_AI: if (ai.n && --ai.n) { ai.addr[0] = ai.addr[1]; ai.len[0] = ai.len[1]; ai_start(); } break;
	case EV_PI: pi.status = (pi.status & ~3u) | 8; mi_raise(MI_PI); break;
	case EV_SI: si.status = (si.status & ~3u) | 0x1000; mi_raise(MI_SI); break;
	case EV_SP: sp_start(); break;
	case EV_DP: if (dp.status & 2) dp_held = 1; else mi_raise(MI_DP); break;       /* frozen: it is only ready after that */
	}
}

/* ---- registers */
#ifndef DREAMCAST
#define VIEWER                                      /* text output of an IS-Viewer */
static u32 viewer[0x4000]; void viewer_text(const char *s, int n);
#endif
static u32 io_read(u32 a) {
	switch (a >> 20) {
	case 0x03F: return rdreg[a >> 2 & 15];
	case 0x040:
		if (a < 0x04040000) return spmem[(a & 0x1FFF) >> 2];
		if (a >= 0x04080000) return a & 4 ? 0 : sp.pc;
		switch (a >> 2 & 7) { case 0: return sp.mem; case 1: return sp.dram; case 2: case 3: return 0xFF8; case 4: return sp.status; case 5: case 6: return 0; default: { u32 s = sp.sema; sp.sema = 1; return s; } }
	case 0x041: switch (a >> 2 & 7) { case 0: return dp.start; case 1: return dp.end; case 2: return dp.cur; case 3: return dp.status; case 4: return (u32)now() * 2 / 3 & 0xFFFFFF; default: return 0; }
	case 0x043: switch (a >> 2 & 3) { case 0: return mi.mode; case 1: return 0x02020102; case 2: return mi.intr | (ev_at[EV_SP] <= now() ? 0 : 0); default: return mi.mask; }
	case 0x044: { int r = a >> 2 & 15; return r == VI_CURRENT ? vi_current() : vi.r[r]; }
	case 0x045: if ((a >> 2 & 7) == 3) return (ai.n > 1 ? 0x80000001u : 0) | (ai.n ? 0x40000000 : 0) | 0x01100000 | (ai.on ? 1 << 25 : 0); return ai_left();
	case 0x046: switch (a >> 2 & 15) { case 0: return pi.dram; case 1: return pi.cart; case 2: case 3: return 127; case 4: return pi.status; default: return pi.dom[a >> 2 & 7]; }
	case 0x047: return ri[a >> 2 & 7];
	case 0x048: switch (a >> 2 & 7) { case 0: return si.dram; case 6: return si.status; default: return 0; }
	}
	if (a >= 0x1FC007C0 && a < 0x1FC00800) { u8 *p = pif_ram + (a & 60); return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
#ifdef VIEWER
	if (a >= 0x13FF0000 && a < 0x14000000) return viewer[(a & 0xFFFF) >> 2];
#endif
	if (a >= 0x10000000 && a < 0x1FC00000) { if (pi.held) { pi.held = 0; return pi.open; } return rom_word(a - 0x10000000); }
	if (a >= 0x08000000 && a < 0x10000000) {
		if (rom.save == SAVE_FLASH) return flash_status[a >> 2 & 1];
		if (rom.save == SAVE_SRAM) { u8 *p = save_data + (a & 0x7FFC); return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
		return (a & 0xFFFF) << 16 | (a & 0xFFFF);
	}
	return 0;
}
static void io_write(u32 a, u32 v, u32 mask) {
	switch (a >> 20) {
	case 0x03F: rdreg[a >> 2 & 15] = v; return;
	case 0x040:
		if (a < 0x04040000) { rsp_new |= a >> 12 & 1; u32 *p = &spmem[(a & 0x1FFF) >> 2]; *p = mask == ~0u ? v : v & mask; return; }
		if (a >= 0x04080000) { if (!(a & 4)) { sp.pc = v & 0xFFC; rsp.going = 0; } return; }
		switch (a >> 2 & 7) { case 0: sp.mem = v & 0x1FF8; break; case 1: sp.dram = v & 0xFFFFF8; break; case 2: sp_dma(0, v); break; case 3: sp_dma(1, v); break; case 4: sp_status_write(v); break; case 7: sp.sema = 0; if (rsp.going == 2) ev_in(EV_SP, 40); break; }
		return;
	case 0x041: dp_reg_write(a >> 2 & 7, v); return;
	case 0x043:
		switch (a >> 2 & 3) {
		case 0: mi.mode = (mi.mode & ~127u) | (v & 127); if (v & 0x80) mi.mode &= ~128u; if (v & 0x100) mi.mode |= 128; if (v & 0x200) mi.mode &= ~256u; if (v & 0x400) mi.mode |= 256; if (v & 0x800) mi_drop(MI_DP); if (v & 0x1000) mi.mode &= ~512u; if (v & 0x2000) mi.mode |= 512; break;
		case 3: for (int i = 0; i < 6; i++) { if (v & 1 << 2 * i) mi.mask &= ~(1u << i); if (v & 2 << 2 * i) mi.mask |= 1 << i; } mi_update(); break;
		}
		return;
	case 0x044: { int r = a >> 2 & 15; if (r == VI_CURRENT) mi_drop(MI_VI); else vi.r[r] = v; return; }
	case 0x045:
		switch (a >> 2 & 7) {
		case 0: ai.addr[ai.n ? 1 : 0] = v & 0xFFFFF8; break;
		case 1: v &= 0x3FFF8; if (!v || ai.n > 1) break; ai.len[ai.n] = v; if (ai.n++ == 0) ai_start(); break;
		case 2: ai.on = v & 1; break; case 3: mi_drop(MI_AI); break; case 4: ai.rate = v & 0x3FFF; break;
		}
		return;
	case 0x046:
		switch (a >> 2 & 15) {
		case 0: pi.dram = v & 0xFFFFFE; break; case 1: pi.cart = v; break; case 2: pi_dma(0, v); break; case 3: pi_dma(1, v); break;
		case 4: if (v & 2) { mi_drop(MI_PI); pi.status &= ~8u; } if (v & 1) { ev_off(EV_PI); pi.status = 0; } break;
		default: pi.dom[a >> 2 & 7] = v & 255;
		}
		return;
	case 0x047: ri[a >> 2 & 7] = v; return;
	case 0x048: switch (a >> 2 & 7) { case 0: si.dram = v & 0xFFFFF8; break; case 1: si_dma(0); break; case 4: si_dma(1); break; case 6: mi_drop(MI_SI); si.status &= ~0x1000u; break; } return;
	}
	if (a >= 0x1FC007C0 && a < 0x1FC00800) { u8 *p = pif_ram + (a & 60); p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; if ((a & 63) >= 60 && p[3] & 0x30) p[3] = 0x80; else if ((a & 63) >= 60 && p[3] & 8) p[3] = 0; si.status |= 1; ev_in(EV_SI, 3000); return; }
#ifdef VIEWER
	if (a >= 0x13FF0000 && a < 0x14000000) {
		if ((a & 0xFFFF) == 0x14) { char t[512]; int n = 0; for (; n < (int)v && n < 511; n++) t[n] = viewer[(0x20 + n) >> 2] >> (24 - (n & 3) * 8); viewer_text(t, n); return; }
		u32 *p = &viewer[(a & 0xFFFF) >> 2]; *p = (*p & ~mask) | (v & mask); return;
	}
#endif
	if (a >= 0x10000000 && a < 0x1FC00000) { pi.open = v; pi.held = 1; return; }       /* it stays on the lines: who reads next gets it. One game lives by that */
	if (a >= 0x08000000 && a < 0x10000000) {
		if ((a & 0x1FFFF) == 0x10000) { if (rom.save == SAVE_NONE || rom.save == SAVE_FLASH) { rom.save = SAVE_FLASH; flash_command(v); } }
		else if (rom.save == SAVE_SRAM) { u8 *p = save_data + (a & 0x7FFC); if (mask & 0xFF000000) p[0] = v >> 24; if (mask & 0xFF0000) p[1] = v >> 16; if (mask & 0xFF00) p[2] = v >> 8; if (mask & 255) p[3] = v; save_dirty++; }
	}
}

u32 mem_fetch(u32 a) {
	if ((a & 0xDF800000) == 0x80000000 && (a & 0x1FFFFFFF) < rdram_size) return RAM32(a & 0x7FFFFF);
	u32 p = mem_phys(a, 0);
	if (p == ~0u) return 0;
	return p < rdram_size ? RAM32(p & ~3u) : p < 0x03F00000 ? 0 : io_read(p);
}
u32 io_count;                                       /* accesses to devices */
/* A program that waits reads the same register again and again. After some times with the same value the time goes on to
 * the next event, because nothing else can change it; some registers follow the time itself. */
static struct { u32 at, v; } polled[8]; static u32 poll_n, poll_gap; static u64 poll_time; static int poll_count, poll_period;
void mem_poll(u32 at, u32 v, int timed) {           /* up to 6 registers in turn */
	u64 t = now(); u32 g = t - poll_time < 1000 ? (u32)(t - poll_time) : 1000, was = poll_gap; poll_gap = g;
#define AGAIN(p) (polled[(poll_n - (p)) & 7].at == at && (polled[(poll_n - (p)) & 7].v == v || timed))
	int p = poll_period; if (!p || !AGAIN(p)) { for (p = 1; p < 7 && !AGAIN(p); p++) ; if (p == 7) p = 0; poll_count = 0; poll_period = p; } else poll_count++;
	if (g >= (p > 1 ? 300 : 100) && (g - was + (pace & 3 ? 1 : 0) > (pace & 3 ? 2u : 0u) || g >= 1000)) poll_count = 0;
	polled[poll_n & 7].at = at; polled[poll_n++ & 7].v = v;
	if (timed && g > 100 && poll_count > 16 && timed < (int)g * 6) timed = g * 6;       /* it calculates a lot between two looks at the clock */
	if (poll_count > 7 + p && cpu.left > 0) { if (timed) cpu.left -= timed * 4 / (4 + pace); else cpu.left = 0; t = now(); }
	poll_time = t;
}
#ifdef HIST
u32 polls[4096][3];
#endif
/* A program can put its stack right at the end of the memory and use a little more: that only stays in the cache of the processor */
static u32 over[64];
/* others look there for more memory, and must not find any */
static int stack_at_end(u32 a) { u32 sp = cpu.lo[29]; return a < 0xA0000000 && (sp & 0xE0000000) == 0x80000000 && (sp & 0x1FFFFFFF) + 32 > rdram_size; }
u32 mem_read(u32 a, int size) {
#ifdef HIST
	if ((a >> 29) == 5) { u32 h = (a * 7 ^ cpu.pc) >> 2 & 4095; polls[h][0]++; polls[h][1] = a; polls[h][2] = cpu.pc; }
#endif

	u32 p = mem_phys(a, 0);
	if (p < rdram_size) return size == 2 ? RAM32(p) : size ? RAM16(p) : RAM8(p);
	if (p - rdram_size < sizeof over && stack_at_end(a)) { u32 v = over[(p - rdram_size) >> 2]; return size == 2 ? v : size ? (u16)(v >> (16 - (p & 2) * 8)) : (u8)(v >> (24 - (p & 3) * 8)); }
	if (p == ~0u || p < 0x03F00000) return 0;
	io_count++;
	u32 v = io_read(p & ~3u);
	if (p >= 0x04040000 && p < 0x04900000 && (p != 0x04600010 || v & 3)) mem_poll(p, v, p == 0x04400010 ? 1500 : p == 0x04500004 || p == 0x04100010 ? 200 : 0);
	return size == 2 ? v : size ? (u16)(v >> (16 - (p & 2) * 8)) : (u8)(v >> (24 - (p & 3) * 8));
}
void mem_write(u32 a, u32 v, int size) {
	u32 p = mem_phys(a, 1);
	if (p < rdram_size) { if (size == 2) RAM32(p) = v; else if (size) RAM16(p) = v; else RAM8(p) = v; return; }
	int s = size == 2 ? 0 : size ? 16 - (p & 2) * 8 : 24 - (p & 3) * 8;
	if (p - rdram_size < sizeof over && stack_at_end(a)) { u32 *o = &over[(p - rdram_size) >> 2], k = (size == 2 ? ~0u : size ? 0xFFFFu : 0xFFu) << s; *o = (*o & ~k) | (v << s & k); return; }
	if (p == ~0u || p < 0x03F00000) return;
	io_count++; poll_count = 0;
	io_write(p & ~3u, v << s, size == 2 ? ~0u : (size ? 0xFFFFu : 0xFFu) << s);
}

/* ---- start */
SMALL void mem_reset(void) {
	memset(rdram, 0, rdram_size); memset(over, 0, sizeof over); dp_held = 0; memset(spmem, 0, sizeof spmem); memset(&vi, 0, sizeof vi); memset(&sp, 0, sizeof sp); memset(&dp, 0, sizeof dp);
	memset(&mi, 0, sizeof mi); memset(&ai, 0, sizeof ai); memset(&pi, 0, sizeof pi); memset(&si, 0, sizeof si); memset(tlb, 0, sizeof tlb); memset(pif_ram, 0, sizeof pif_ram);
	tlb_forget(); memset(code_page, 0, sizeof code_page); mapped = 0; fixed = 0; near_at = ~0u; faulted = 0; flash_mode = 0;
	sp.status = 1; dp.status = 0x80; vi.r[VI_INTR] = 0x3FF; mi.mode = 0;
	ri[0] = 0xE; ri[1] = 0x40; ri[3] = 0x14; ri[4] = 0x63634;      /* the memory counts as set up */
	rdreg[0] = 0xB4190010;
}
void n64_boot(void) {
	mem_reset(); cpu_reset(); rdp_reset(); gfx_reset();
	for (int i = 16; i < 1024; i++) spmem[i] = rom_word(i * 4);
	static const struct { int r; u32 v; } start[] = { { 20, 1 }, { 11, 0xA4000040 }, { 29, 0xA4001FF0 }, { 31, 0xA4001550 } };
	for (int i = 0; i < 4; i++) { cpu.lo[start[i].r] = start[i].v; cpu.hi[start[i].r] = (s32)start[i].v >> 31; }
	cpu.lo[20] = rom.pal ? 0 : 1; cpu.lo[22] = rom.cic == 6103 ? 0x78 : rom.cic == 6105 ? 0x91 : rom.cic == 6106 ? 0x85 : 0x3F;
	pif_ram[0x26] = cpu.lo[22]; pif_ram[0x27] = 0x3F;
	/* what the PIF left in the IMEM; the starter of 6105 looks at it */
	static const u32 imem[] = { 0x3C0DBFC0, 0x8DA807FC, 0x25AD07C0, 0x31080080, 0x5500FFFC, 0x3C0DBFC0, 0x8DA80024, 0x3C0BB000 };
	memcpy(spmem + 1024, imem, sizeof imem); rsp_new = 1;
	cpu.pc = 0xA4000040; cpu.npc = cpu.pc + 4;
	ev_in(EV_VI, vi_cycles());
	RAM32(0x318) = rdram_size; RAM32(0x3F0) = rdram_size;
}
void (*cpu_go)(void);
static void plain(void) { cpu_interpret(0x7FFFFFFF); }
void n64_frame(void) {
	if (!cpu_go) cpu_go = plain;
	framed = 0;
	while (!framed) { if (cpu.left > 0) cpu_go(); if (cpu.npc != cpu.pc + 4) cpu_interpret(1);
#ifdef TRACE
		static int k; if (k++ < 60) { u32 h = 0; for (int i = 0; i < 32; i++) h = h * 31 + cpu.lo[i]; for (int i = 0; i < 2048; i++) h = h * 31 + spmem[i]; say("trace %d: pc %08x hash %08x left %d, v0 %08x a0 %08x t0 %08x sp %08x", k, (unsigned)cpu.pc, (unsigned)h, (int)cpu.left, (unsigned)cpu.lo[2], (unsigned)cpu.lo[4], (unsigned)cpu.lo[8], (unsigned)cpu.lo[29]); }
#endif
		cpu_events(); }
	rdp_vi();
}
