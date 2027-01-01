/* The functions of the Super System Card, written anew in C. Nothing of the original is needed or contained:
 * a page of memory with the table of jumps at E000 leads to the instruction E2 n, which the HuC6280 does not have,
 * and the processor comes here. A function that takes time (reading from the disc) returns 0 and is asked
 * again after the next line of the picture, interrupts go on in between as on the console.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <math.h>
#include "cdu.h"
#include "disc.h"
#include "font8.h"
#include "jit.h"
u8 bios_rom[0x2000]; int bios_trace, bios_dead; u32 bios_seen[8];
void psgbios_make(void);
#define M(a) pce.ram[(a) - 0x2000]
#define W16(a) (M(a) | M((a) + 1) << 8)
static void put16(int a, int v) { M(a) = v; M(a + 1) = v >> 8; }
#define AL M(0x20F8)
#define AH M(0x20F9)
#define AX W16(0x20F8)
#define BL M(0x20FA)
#define BH M(0x20FB)
#define BX W16(0x20FA)
#define CL M(0x20FC)
#define CH M(0x20FD)
#define CX W16(0x20FC)
#define DL M(0x20FE)
#define DH M(0x20FF)
#define DX W16(0x20FE)
enum { CRL = 0x20F3, CRH, IRQVEC, SR, AR, HOOKS = 0x2200, BGX1 = 0x220C, BGX2 = 0x220E, BGY1 = 0x2210, BGY2 = 0x2212, SATB = 0x2214, SPRITE = 0x2216, COLORS = 0x221F, JOYENA = 0x2227, JOY = 0x2228, TRG = 0x222D, OLD = 0x2232, IRQCNT = 0x2241, MWR = 0x2242, DCR = 0x2243,
	RND = 0x2249, FIRST = 0x226A, OUTM = 0x226C, BASE = 0x2273, BASE0 = 0x2274, RESET = 0x2284 };

/* ---- the page. A small assembler is enough */
static u8 *put; static int here(void) { return 0xE000 + (put - bios_rom); }
static void b(int n, const u8 *p) { memcpy(put, p, n); put += n; }
#define B(...) do { static const u8 b_[] = { __VA_ARGS__ }; b(sizeof b_, b_); } while (0)
static void trap(int n) { *put++ = 0xE2; *put++ = n; }
static void vector(int at, int to) { bios_rom[at & 0x1FFF] = to; bios_rom[(at & 0x1FFF) + 1] = to >> 8; }
static int handler(int bit, int hook, int n) {
	const int at = here();
	*put++ = 0x8F + bit * 16; *put++ = 0xF5; *put++ = n == 0x60 ? 23 : 9;      /* BBS bit,F5: the program has its own */
	B(0x48, 0xDA, 0x5A); trap(n);                                                    /* PHA PHX PHY */
	if (n == 0x60) { B(0x4A, 0x90, 2, 0x44, 16); trap(0x66); B(0x4A, 0x90, 2, 0x44, 12); trap(0x61); }     /* the hooks for the picture and the line: LSR, BCC, BSR */
	B(0x7A, 0xFA, 0x68, 0x40);                                                       /* PLY PLX PLA RTI */
	*put++ = 0x6C; *put++ = hook; *put++ = hook >> 8;
	if (n == 0x60) B(0x6C, 0x08, 0x22, 0x6C, 0x0A, 0x22);
	return at;
}
void bios_make(void) {
	memset(bios_rom, 0xFF, sizeof bios_rom);
	put = bios_rom + 0x100;
	for (int n = 0; n < 0x4D; n++) { u8 *t = bios_rom + n * 3; t[0] = 0x4C; t[1] = here(); t[2] = here() >> 8; trap(n); *put++ = 0x60; }
	vector(0xFFF8, handler(1, 0x2202, 0x60)); vector(0xFFF6, handler(0, 0x2200, 0x63)); vector(0xFFFA, handler(2, 0x2204, 0x62)); vector(0xFFFC, handler(3, 0x2206, 0x64));
	bios_rom[0xF0] = 0x60; bios_rom[0xF1] = 0x40; vector(0xFFFE, 0xE000);
	bios_rom[0x1FF5] = 0x80;                          /* where the memory begins that every CD unit has: programs are started there */
	psgbios_make();
}

/* ---- ports. The programs keep a copy of the register number of the VDC for the interrupt */
static void vdc_set(int r, int v) { const u8 s = vdc[0].sel; vdc_write(0, 0, r); vdc_write(0, 2, v); vdc_write(0, 3, v >> 8); vdc_write(0, 0, s); }
static void vram_put(u32 at, const u8 *p, u32 n) {
	const u8 s = vdc[0].sel; const u16 cr = vdc[0].reg[5];
	vdc_write(0, 0, 5); vdc_write(0, 3, (cr >> 8) & 0xE7);       /* one after the other */
	vdc_write(0, 0, 0); vdc_write(0, 2, at); vdc_write(0, 3, at >> 8); vdc_write(0, 0, 2);
	for (u32 i = 0; i + 1 < n; i += 2) vdc_write(0, 2, p[i]), vdc_write(0, 3, p[i + 1]);
	vdc_write(0, 0, 5); vdc_write(0, 3, cr >> 8); vdc_write(0, 0, s);
}
static void color_put(int at, u32 from, int n) { vce_write(2, at); vce_write(3, at >> 8); while (n--) { vce_write(4, rd8(from)); vce_write(5, rd8(from + 1)); from += 2; } }
static void colors(void) {
	if (!M(COLORS)) return;
	if (M(COLORS + 3)) color_put(0, W16(COLORS + 1), M(COLORS + 3) > 16 ? 256 : M(COLORS + 3) * 16);
	if (M(COLORS + 6)) color_put(256, W16(COLORS + 4), M(COLORS + 6) > 16 ? 256 : M(COLORS + 6) * 16);
	M(COLORS) = 0; cpu.left -= 400;
}
static int joypads(void) {                    /* 1: the program shall start again */
	int again = 0;
	for (int i = 0; i < 5; i++) {
		const u8 now = i < pce.pads ? pce.joy[i] : 0, old = M(JOY + i);
		M(OLD + i) = old; M(TRG + i) = now & ~old; M(JOY + i) = now;
		if ((now & 12) == 12 && (M(TRG + i) & 12) == 4 && M(JOYENA) >> i & 1) again = 1;
	}
	cpu.left -= 600; return again;
}
static void screen_on(int bits, int on) { if (on) M(CRL) |= bits; else M(CRL) &= ~bits; }

/* ---- reading from the disc */
typedef struct { u8 on, kind, bank, step; u16 s, ret; u32 lba, left, to, since; s32 wait; } Job;      /* kind: 0 where the processor sees it, 1 banks, 2 VRAM, 3 ADPCM */
static Job job[2]; static u32 lines; static u8 buf[2048];
static struct { u32 lba, left, since; s32 wait; u8 on, rate; } stream;                       /* AD_CPLAY */
static struct { u16 at, n; u8 rate, again; } sample;
static u8 boot_step; static u16 vsync_from; static u8 vsync_on; static u32 vsync_since; static u8 mode2; static int adw;
static u16 return_to(void) { return M(0x2100 | ((cpu.s + 1) & 255)) | M(0x2100 | ((cpu.s + 2) & 255)) << 8; }
static void job_start(Job *j, u32 lba, int kind, int bank, u32 to, u32 bytes) {
	if (cdu_playing() == 1) cdu_pause();
	mode2 = 0; stream.on = 0;
	j->on = 1; j->kind = kind; j->bank = bank; j->to = to; j->left = bytes; j->lba = lba; j->s = cpu.s; j->ret = return_to();
	disc_ahead(lba); j->since = lines; j->wait = cdu_seek(lba) + 209 / cdu_fast;
}
static int job_go(Job *j) {                    /* 0: not yet, 1: done, -1: the disc cannot be read */
	while (j->left) {
		if ((s32)(lines - j->since) < j->wait) return 0;
		const int r = disc_sector(j->lba, buf);
		if (!r) return 0;
		if (r < 0) { j->on = 0; return -1; }
		const u32 n = j->left < 2048 ? j->left : 2048;
		switch (j->kind) {
		case 0: for (u32 i = 0; i < n; i++) wr8(j->to + i, buf[i]); break;
		case 1: { u8 *p = bank_for_writing((j->bank + (j->to >> 13)) & 255); if (p) memcpy(p + (j->to & 0x1FFF), buf, n); break; }
		case 2: vram_put(j->to, buf, n); j->to += 1024; break;
		case 3: for (u32 i = 0; i < n; i++) adpcm_ram[(j->to + i) & 0xFFFF] = buf[i]; adw = (j->to + n) & 0xFFFF; break;
		}
		if (j->kind != 2) j->to += n;
		j->left -= n; j->lba++; j->since += j->wait; j->wait = 209 / cdu_fast; if ((s32)(lines - j->since) > 60) j->since = lines;
		cdu_at(j->lba);
	}
	j->on = 0; return 1;
}
static u32 record(void) { const int k = M(BASE) & 1 ? BASE0 + 3 : BASE0; return (M(k) << 16 | M(k + 1) << 8 | M(k + 2)) + (CL << 16 | CH << 8 | DL); }
static int again(const Job *j) { return j->on && j->s == cpu.s && j->ret == return_to(); }

/* ---- the start: what the boot sectors of every disc do */
static int data_track(void) { for (int i = 0; i < disc.tracks; i++) if (disc.track[i].control & 4) return i; return -1; }
static void boot_begin(void) {
	memset(pce.ram, 0, 0x2000); memset(&job, 0, sizeof job); memset(&stream, 0, sizeof stream); memset(&sample, 0, sizeof sample);
	for (int i = 0; i < 6; i++) put16(HOOKS + i * 2, i < 4 ? 0xE0F1 : 0xE0F0);      /* RTI and RTS */
	put16(RESET, 0xE000); put16(SATB, 0x7F00); M(JOYENA) = 0x1F; M(MWR) = 0x10; M(DCR) = 0x10; M(RND) = 0x55;
	static const u16 start[][2] = { { 5, 0 }, { 6, 0 }, { 7, 0 }, { 8, 0 }, { 9, 0x10 }, { 10, 0x0202 }, { 11, 0x041F }, { 12, 0x0D02 }, { 13, 0xEF }, { 14, 3 }, { 15, 0x10 }, { 19, 0x7F00 } };
	for (u32 i = 0; i < sizeof start / 4; i++) vdc_set(start[i][0], start[i][1]);
	vce_write(0, 4); psgbios_reset(); M(CRL) = 8; vdc_set(5, 8);
	for (int i = 0; i < 95; i++) for (int y = 0; y < 8; y++) vdc[0].vram[0x2200 + i * 16 + y] = vdc[0].vram[0x2208 + i * 16 + y] = font8[i][y] * 0x101;      /* some programs write with the letters of the card: colour 15 on 0 */
	video_cells();
	cpu.mask = 0; cpu.slow = 0; cpu.s = 0xFF; cpu.p = 0;
	boot_step = 1; bios_dead = 0; mode2 = 0; vsync_on = 0;
}
static int boot(void) {                        /* 0: go on later */
	Job *j = job + 1; int r = 1;
	if (boot_step == 1) {
		int t = data_track(); if (t < 0) { bios_dead = 1; return 0; }
		const u32 l = disc.track[t].lba; for (int k = 0; k < 6; k += 3) M(BASE0 + k) = l >> 16, M(BASE0 + k + 1) = l >> 8, M(BASE0 + k + 2) = l;
		M(FIRST) = 1; job_start(j, l, 0, 0, 0x2800, 4096); boot_step = 2;
	}
	if (j->on) { r = job_go(j); if (!r) return 0; }
	const u32 base = M(BASE0) << 16 | M(BASE0 + 1) << 8 | M(BASE0 + 2);
#define AT24(a) (M(a) << 16 | M((a) + 1) << 8 | M((a) + 2))
	switch (boot_step) {
	case 2:
		if (r < 0 || memcmp(&M(0x3020), "PC Engine CD-ROM SYSTEM", 23)) { bios_dead = 2; boot_step = 9; return 0; }
		M(0x2000) = M(0x300D) ? M(0x300D) : 0x60;
		boot_step = 3;
		if (M(0x2000) & 1 && M(0x3011) && M(0x3011) < 0x22) { job_start(j, base + AT24(0x300E), 0, 0, 0x3800, 512); return 0; }
		boot_step = 6; break;
	case 3: color_put(0, 0x3800, 256); boot_step = 4; job_start(j, base + AT24(0x300E) + 1, 2, 0, 0, 2048); return 0;
	case 4: boot_step = 5; job_start(j, base + AT24(0x300E) + 2, 2, 0, W16(0x3012), M(0x3011) * 2048); return 0;
	case 5: boot_step = 6; break;
	}
	if (boot_step == 6) {
		boot_step = 7;
		if (M(0x2000) & 2 && M(0x3017) && M(0x3017) < 0x21) { job_start(j, base + AT24(0x3014), 3, 0, 0, M(0x3017) * 2048); return 0; }
	}
	if (boot_step == 7) {
		if (M(0x2000) & 2 && !(M(0x2000) & 0x40)) { u32 n = M(0x3017) * 2048; AL = 0; bios_sample(0, n > 0xFFFF ? 0xFFFF : n, M(0x3018), M(0x2000) & 0x80); }
		if ((M(0x2000) & 0x21) == 1) screen_on(0x80, 1), vdc_set(5, 0x88);
		cpu_map(0, 0xFF); cpu_map(1, 0xF8); for (int i = 0; i < 5; i++) cpu_map(2 + i, (M(0x3008 + i) + 0x80) & 255);
		memcpy(&M(0x2001), &M(0x3000), 8);
		boot_step = 8;
		if (M(0x2004)) { job_start(j, base + AT24(0x2001), 0, 0, W16(0x2005), M(0x2004) * 2048); return 0; }
		put16(0x2007, W16(0x2007) + 0x3000);
	}
	if (r < 0) { bios_dead = 2; boot_step = 9; }
	if (boot_step == 9) return 0;
	boot_step = 0; cpu.s = 0xFF; cpu.pc = W16(0x2007); cpu.p = 0; return 1;
}

/* ---- ADPCM */
void bios_sample(int at, int n, int rate, int loop) {
	sample.at = at; sample.n = n; sample.rate = rate; sample.again = loop; stream.on = 0;
	adpcm_set(0); adpcm_rate(rate); adpcm_address(at); adpcm_set(12); adpcm_set(0); adpcm_address(n); adpcm_set(16); adpcm_set(0x60);
}
static void stream_line(void) {
	while (stream.left && adpcm_left() < 0xF000) {
		if ((s32)(lines - stream.since) < stream.wait) return;
		const int r = disc_sector(stream.lba, buf); if (!r) return;
		if (r < 0) { stream.left = 0; break; }
		adpcm_feed(buf, 2048); stream.lba++; stream.left--; stream.since += stream.wait; stream.wait = 209 / (cdu_fast > 1 ? cdu_fast : 1); cdu_at(stream.lba);
		if (stream.on == 1 && adpcm_left() >= 0x4000) { adpcm_set(0x60); stream.on = 2; }
	}
	if (!stream.left) { if (stream.on == 1) adpcm_set(0x60); stream.on = 0; }
}
void bios_line(void) {
	lines++;
	if (stream.on) stream_line();
	else if (sample.again && !adpcm_busy()) { const int l = sample.again; bios_sample(sample.at, sample.n, sample.rate, l); }
}

/* ---- backup memory: "HUBM", end, first free; entries of size, checksum, name of 12, data */
#define BR(a) (pce.bram[(a) & 0x7FF])
#define B16(a) (BR(a) | BR((a) + 1) << 8)
static void b16(int a, int v) { BR(a) = v; BR(a + 1) = v >> 8; }
static int bram_good(void) { return !memcmp(pce.bram, "HUBM", 4); }
static void bram_format(void) { memset(pce.bram, 0, 2048); memcpy(pce.bram, "HUBM\0\x88\x10\x80", 8); pce.bram_dirty = 1; }
void bram_new(void) { if (!bram_good()) { bram_format(); pce.bram_dirty = 0; } }      /* at the start; goes to the card when a game writes */
static int bram_find(u32 name) {              /* the entry, -1: none */
	for (int e = 0x10; e < 0x7F0; e += B16(e)) {
		if (B16(e) < 16) return -1;
		int same = 1; for (int i = 0; i < 12; i++) if (BR(e + 4 + i) != rd8(name + i)) same = 0;
		if (same) return e;
	}
	return -1;
}
static int bram_sum(int e) { int s = 0; for (int i = 4; i < B16(e); i++) s += BR(e + i); return s & 0xFFFF; }
static void bram_delete(int e) {
	const int n = B16(e), end = (B16(6) & 0x7FF) + 2;
	memmove(pce.bram + e, pce.bram + e + n, end - e - n); b16(6, B16(6) - n); memset(pce.bram + end - n, 0, n); pce.bram_dirty = 1;
}
static int bram_call(int n) {
	const int end = B16(6) & 0x7FF; int e;
	if (n == 0x18) { static const char *w = "!BM FORMAT!"; int sure = 1; for (int i = 0; i < 11; i++) if (rd8(AX + i) != w[i]) sure = 0; if (!bram_good() || sure) bram_format(); return 0; }
	if (!bram_good()) return 0xFF;
	switch (n) {
	case 0x19: { int f = (B16(4) & 0xFFF) - end - 18; if (f < 0) f = 0; put16(0x20FC, f); return 0; }
	case 0x1A: {
		if ((e = bram_find(AX)) < 0) return 1;
		if ((bram_sum(e) + B16(e + 2)) & 0xFFFF) return 2;
		int have = B16(e) - 16 - DX, k = CX; if (have < 0) have = 0; if (k > have) k = have;
		for (int i = 0; i < k; i++) wr8(BX + i, BR(e + 16 + DX + i));
		put16(0x20FC, k); return 0; }
	case 0x1B: {
		const int size = CX + DX + 16;
		e = bram_find(AX);
		if (e >= 0 && size > B16(e)) { if (end - B16(e) + size + 2 > 2048) return 5; bram_delete(e); e = -1; }
		if (e < 0) {
			e = B16(6) & 0x7FF; if (e + size + 2 > 2048) return 5;
			memset(pce.bram + e, 0, size + 2); b16(e, size); for (int i = 0; i < 12; i++) BR(e + 4 + i) = rd8(AX + i);
			b16(6, B16(6) + size);
		}
		for (int i = 0; i < CX; i++) BR(e + 16 + DX + i) = rd8(BX + i);
		b16(e + 2, -bram_sum(e)); pce.bram_dirty = 1; return 0; }
	case 0x1C: if ((e = bram_find(AX)) < 0) return 1; bram_delete(e); return 0;
	case 0x1D: {
		int k = AL; for (e = 0x10; e < 0x7F0 && B16(e) >= 16; e += B16(e)) if (!--k || !AL) { for (int i = 0; i < 12; i++) wr8(BX + i, BR(e + 4 + i)); put16(0x20FC, B16(e) - 16); return 0; }
		return 1; }
	}
	return 0;
}

/* ---- letters for EX_GETFNT: free fonts of 16 and 12 dots in the order of JIS X 0208 without its empty rows, see font.S */
extern const u8 font16[], font12[];
static int letter(int sjis, u32 to, int small) {
	int h = sjis >> 8, l = sjis & 255, row, col; const int size = small ? 24 : 32;
	if (h >= 0x81 && h <= 0x9F) row = (h - 0x81) * 2; else if (h >= 0xE0 && h <= 0xEF) row = (h - 0xC1) * 2; else return 1;
	if (l < 0x40 || l == 0x7F || l > 0xFC) return 1;
	if (l >= 0x9F) row++, col = l - 0x9F; else col = l - 0x40 - (l > 0x7F);
	if (row >= 15) row -= 7; else if (row > 7) return 1;
	if (row >= 77) return 1;
	const u8 *p = (small ? font12 : font16) + (row * 94 + col) * size;
	for (int i = 0; i < 32; i++) wr8(to + i, i < size ? p[i] : 0);
	return 0;
}

/* ---- all of them */
static const char *const names[] = { "cd_boot", "cd_reset", "cd_base", "cd_read", "cd_seek", "cd_exec", "cd_play", "cd_search", "cd_pause", "cd_stat", "cd_subq", "cd_dinfo", "cd_contnts", "cd_subrd", "cd_pcmrd", "cd_fade",
	"ad_reset", "ad_trans", "ad_read", "ad_write", "ad_play", "ad_cplay", "ad_stop", "ad_stat", "bm_format", "bm_free", "bm_read", "bm_write", "bm_delete", "bm_files", "ex_getver", "ex_setvec", "ex_getfnt", "ex_joysns", "ex_joyrep", "ex_scrsiz", "ex_dotmod", "ex_scrmod",
	"ex_imode", "ex_vmode", "ex_hmode", "ex_vsync", "ex_rcron", "ex_rcroff", "ex_irqon", "ex_irqoff", "ex_bgon", "ex_bgoff", "ex_spron", "ex_sproff", "ex_dspon", "ex_dspoff", "ex_dmamod", "ex_sprdma", "ex_satclr", "ex_sprput", "ex_setrcr", "ex_setred", "ex_setwrt", "ex_setdma",
	"ex_binbcd", "ex_bcdbin", "ex_rnd", "ma_mul8u", "ma_mul8s", "ma_mul16u", "ma_div16s", "ma_div16u", "ma_sqrt", "ma_sin", "ma_cos", "ma_atni", "psg_bios", "grp_bios", "ex_memopen", "psg_driver", "ex_colorcmd" };
const char *bios_name(int n) { return n < 0x4D ? names[n] : "?"; }
static u32 unbcd(u32 v) { return (v >> 4) * 10 + (v & 15); }
static s32 place(int how, int a, int b_, int c) {      /* where music starts or ends; -1: where it is */
	switch (how & 0xC0) {
	case 0x40: { s32 l = (unbcd(a) * 60 + unbcd(b_)) * 75 + unbcd(c) - 150; return l < 0 ? 0 : l; }
	case 0x80: return cdu_track_start(unbcd(a));
	case 0xC0: return -1;
	default: { const int k = M(BASE) & 1 ? BASE0 + 3 : BASE0; return (M(k) << 16 | M(k + 1) << 8 | M(k + 2)) + (a << 16 | b_ << 8 | c); }
	}
}
static int adpcm_copy(int out) {               /* AD_READ and AD_WRITE. 1: the numbers are wrong */
	u32 a = CX, n = AX, to = BX; const int how = DH;
	if (how >= 0xFE) {
		
		if (out) { static u8 part[256]; while (n) { u32 k = n < 256 ? n : 256; for (u32 i = 0; i < k; i++) part[i] = adpcm_ram[a++ & 0xFFFF]; vram_put(to, part, k); to += k / 2; n -= k; } }
		else for (u32 i = 0; i < n; i++) { const u16 w = vdc[0].vram[(to + i / 2) & 0x7FFF]; adpcm_ram[a++ & 0xFFFF] = i & 1 ? w >> 8 : w; }
	} else if (how >= 2 && how <= 6) {
		for (u32 i = 0; i < n; i++) { const int b = (BL + (i >> 13)) & 255; u8 *p = out ? bank_for_writing(b) : pce.bank_r[b]; if (!p) continue; if (out) p[i & 0x1FFF] = adpcm_ram[a++ & 0xFFFF]; else adpcm_ram[a++ & 0xFFFF] = p[i & 0x1FFF]; }
	} else for (u32 i = 0; i < n; i++) { if (out) wr8(to + i, adpcm_ram[a++ & 0xFFFF]); else adpcm_ram[a++ & 0xFFFF] = rd8(to + i); }
	cpu.left -= AX * 20; return 0;
}
int bios_call(int n) {
	Job *j = job;
	if (n < 0x4D) {
		if (bios_trace && (!(bios_seen[n >> 5] >> (n & 31) & 1) || (bios_trace > 1 && n && n < 0x1E && n != 9 && n != 0x17 && n != 10 && !again(j)))) bios_note(names[n], AX, BX, CX, DX, cpu.a, cpu.x, cpu.y, return_to());
		bios_seen[n >> 5] |= 1u << (n & 31); cpu.left -= 30;
	}
	switch (n) {
	case 0x00: if (!boot_step) { cdu_stop_all(); boot_begin(); } return boot();
	case 0x01: cdu_stop_all(); stream.on = 0; mode2 = 0; memset(job, 0, sizeof job); cpu.a = 0; break;
	case 0x02: { s32 l = place(BH, AL, AH, BL); int k = BASE0 + (DH & 1) * 3; if (l < 0) l = cdu_track_start(1); if (!(BH & 0xC0)) l = AL << 16 | AH << 8 | BL; M(k) = l >> 16; M(k + 1) = l >> 8; M(k + 2) = l; M(BASE) = DH & 1; cpu.a = 0; break; }
	case 0x03:
		if (!again(j)) {
			const int how = DH, sectors = AL ? AL : 256; const u32 l = record();
			if (how == 0) job_start(j, l, 0, 0, BX, AX); else if (how == 1) job_start(j, l, 0, 0, BX, sectors * 2048);
			else if (how <= 6) job_start(j, l, 1, BL, 0, sectors * 2048); else if (how == 0xFE) job_start(j, l, 2, 0, BX, AX); else if (how == 0xFF) job_start(j, l, 2, 0, BX, sectors * 2048);
			else { cpu.a = 0x22; break; }
		}
		switch (job_go(j)) { case 0: return 0; case 1: cpu.a = 0; break; default: cpu.a = 0x16; } break;
	case 0x04: cdu_seek(record()); disc_ahead(record()); cpu.a = 0; break;
	case 0x05:
		if (!again(j)) job_start(j, record(), 0, 0, BX, (AL ? AL : 256) * 2048);
		switch (job_go(j)) { case 0: return 0; case 1: cpu.pc = BX; return 1; default: cpu.a = 0x16; } break;
	case 0x06: {
		s32 from = place(BH, AL, AH, BL), to = place(DH, CL, CH, DL); const int mode = DH & 0x3F; if (to < 0) to = disc.leadout;
		stream.on = 0; if (from < 0) cdu_resume_to(to, mode); else cdu_play(from, to, mode); mode2 = mode == 2; cpu.a = 0; break; }
	case 0x07: { s32 from = place(BH, AL, AH, BL); if (from >= 0) cdu_play_from(from, DH & 1); mode2 = 0; cpu.a = 0; break; }
	case 0x08: if (cdu_playing() == 1) { cdu_pause(); cpu.a = 0; } else cpu.a = cdu_playing() == 2 ? 0 : 0x2C; mode2 = 0; break;
	case 0x09: cpu.a = cpu.a ? 0 : (mode2 && cdu_playing() == 1) || stream.on ? 0x80 : 0; break;
	case 0x0A: { u8 q[10]; cdu_subq(q); for (int i = 0; i < 10; i++) wr8(BX + i, q[i]); cpu.a = 0; break; }
	case 0x0B: { u8 q[4]; int k = cdu_info(AL, AH, q); for (int i = 0; i < k; i++) wr8(BX + i, q[i]); cpu.a = 0; break; }
	case 0x0C: { u8 q[4]; cdu_info(0, 0, q); M(FIRST) = q[0]; M(FIRST + 1) = q[1]; cdu_info(1, 0, q); for (int i = 0; i < 3; i++) M(OUTM + i) = q[i];
		for (int i = 0; i < disc.tracks; i++) { int t = disc.track[i].number; cdu_info(2, t / 10 << 4 | t % 10, q); for (int k = 0; k < 4; k++) wr8(BX + i * 4 + k, q[k]); } cpu.a = 0; break; }
	case 0x0F: cdu_fade(cpu.a); break;
	case 0x10: stream.on = 0; sample.again = 0; adpcm_set(0x80); adpcm_set(0); cpu.a = 0; break;
	case 0x11:
		if (!again(j)) job_start(j, record(), 3, 0, DH ? adw : BX, (AL ? AL : 256) * 2048);
		switch (job_go(j)) { case 0: return 0; case 1: cpu.a = 0; break; default: cpu.a = 0x16; } break;
	case 0x12: cpu.a = adpcm_copy(1); break;
	case 0x13: cpu.a = adpcm_copy(0); break;
	case 0x14: if (DL & 1) bios_sample(sample.at, sample.n, sample.rate, DL & 0x80); else bios_sample(BX, AX, DH & 15, DL & 0x80); cpu.a = 0; break;
	case 0x15:
		if (cdu_playing() == 1) cdu_pause();
		sample.again = 0; adpcm_set(0x80); adpcm_set(0); adpcm_rate(DH & 15); adpcm_address(0); adpcm_set(15); adpcm_set(16); adpcm_set(0);
		stream.lba = record(); stream.left = BL << 16 | AH << 8 | AL; stream.since = lines; stream.wait = cdu_seek(stream.lba); stream.on = 1; mode2 = 0; disc_ahead(stream.lba); cpu.a = 0; break;
	case 0x16: stream.on = 0; sample.again = 0; adpcm_set(0); cpu.a = 0; break;
	case 0x17: { const int f = adpcm_flags(); cpu.a = adpcm_busy() || stream.on ? 1 : 0; cpu.x = cpu.a ? f & 1 ? 4 : 0 : f & 2 ? 8 : 0; break; }
	case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: cpu.a = bram_call(n); cpu.left -= 2000; break;
	case 0x1E: cpu.x = 3; cpu.y = 0; break;
	case 0x1F: if (cpu.a < 7) put16(HOOKS + cpu.a * 2, cpu.x | cpu.y << 8); break;
	case 0x20: cpu.a = letter(AX, BX, DH & 1); cpu.left -= 600; break;
	case 0x21: if (joypads()) goto restart; break;
	case 0x23: M(MWR) = (M(MWR) & 0x8F) | (cpu.a & 7) << 4; vdc_set(9, M(MWR)); break;
	case 0x24: M(MWR) = (M(MWR) & 0xF0) | (cpu.a & 15); vdc_set(9, M(MWR)); break;
	case 0x25: {                                   /* the kind of picture: A the clock of the dots, X and Y width and height in letters */
		const int dots = cpu.a & 3, w = cpu.x ? cpu.x : dots == 0 ? 32 : dots == 1 ? 44 : 64, h = cpu.y && cpu.y <= 30 ? cpu.y : 28; const int all = dots == 0 ? 42 : dots == 1 ? 57 : 85;
		const int hds = (all - w) / 2 + 1; vdc_set(10, hds << 8 | 2); vdc_set(11, 4 << 8 | (w - 1)); vdc_set(12, (13 + (28 - h) * 4) << 8 | 2); vdc_set(13, h * 8 - 1); vdc_set(14, 3 + (28 - h) * 4); vce_write(0, dots | 4); break; }
	case 0x26: M(CRH) = (M(CRH) & 0xE7) | (cpu.a & 3) << 3; break;
	case 0x29:
		if (!vsync_on) vsync_on = 1, vsync_from = M(IRQCNT), vsync_since = lines;
		if (M(IRQCNT) == vsync_from && lines - vsync_since < 263 * (cpu.p & 4 ? 1 : 3)) return 0;
		vsync_on = 0; cpu.a = 0; break;
	case 0x2A: screen_on(4, 1); break; case 0x2B: screen_on(4, 0); break; case 0x2C: screen_on(8, 1); vdc_set(5, M(CRL) | M(CRH) << 8); break; case 0x2D: screen_on(8, 0); vdc_set(5, M(CRL) | M(CRH) << 8); break;
	case 0x2E: screen_on(0x80, 1); break; case 0x2F: screen_on(0x80, 0); break; case 0x30: screen_on(0x40, 1); break; case 0x31: screen_on(0x40, 0); break;
	case 0x32: screen_on(0xC0, 1); break; case 0x33: screen_on(0xC0, 0); break;
	case 0x34: M(DCR) = cpu.a; vdc_set(15, cpu.a); break;
	case 0x35: vdc_set(19, W16(SATB)); break;
	case 0x36: { static const u8 z[512]; vram_put(W16(SATB), z, 512); break; }
	case 0x37: vram_put(W16(SATB) + (M(SPRITE) & 63) * 4, &M(SPRITE + 1), 8); break;
	case 0x38: vdc_set(6, cpu.a | cpu.x << 8); break;
	case 0x39: vdc_set(1, cpu.a | cpu.x << 8); M(AR) = 2; vdc_write(0, 0, 2); break;      /* the program goes on with the data */
	case 0x3A: vdc_set(0, cpu.a | cpu.x << 8); M(AR) = 2; vdc_write(0, 0, 2); break;
	case 0x3B: vdc_set(16, W16(0x20EE)); vdc_set(17, W16(0x20F0)); vdc_set(18, BX); break;
	case 0x3C: { const int v = cpu.a % 100; cpu.a = v / 10 << 4 | v % 10; break; }
	case 0x3D: cpu.a = unbcd(cpu.a); break;
	case 0x3E: { u32 r = (M(RND) | M(RND + 1) << 8 | M(RND + 2) << 16) * 1103515245u + 12345; M(RND) = r >> 8; M(RND + 1) = r >> 16; M(RND + 2) = r >> 24; cpu.a = M(RND + 1); break; }
	case 0x3F: put16(0x20FC, AL * BL); break;
	case 0x40: put16(0x20FC, (s8)AL * (s8)BL); break;
	case 0x41: { const u32 r = (u32)AX * BX; put16(0x20FC, r); put16(0x20FE, r >> 16); break; }
	case 0x42: { const s32 a = (s16)AX, d = (s16)BX; put16(0x20FC, d ? a / d : -1); put16(0x20FE, d ? a % d : a); break; }
	case 0x43: { const u32 a = AX, d = BX; put16(0x20FC, d ? a / d : 0xFFFF); put16(0x20FE, d ? a % d : a); break; }
	case 0x44: cpu.a = (int)sqrtf(AX); break;
	case 0x45: case 0x46: { int r = (int)lrintf(127 * (n == 0x45 ? sinf(cpu.a * 6.2831853f / 256) : cosf(cpu.a * 6.2831853f / 256))); cpu.a = r; cpu.x = r < 0 ? 0xFF : 0; break; }
	case 0x47: cpu.a = (int)lrintf(atan2f((s16)BX, (s16)AX) * 256 / 6.2831853f); break;
	case 0x48: psgbios_call(); break;
	case 0x4A: cpu.a = 0x68; cpu.x = 3; cpu.y = 0; cpu.p &= ~1; break;
	case 0x4B: psgbios_tick(); break;
	case 0x4C: colors(); break;
	/* the interrupts */
	case 0x60: {
		const u8 s = vdc_read(0, 0), v = M(IRQVEC); int hooks = 0; M(SR) = s;
		if (s & 0x20) {
			vdc_set(5, M(CRL) | M(CRH) << 8); M(IRQCNT)++;
			if (!(v & 0x20)) { vdc_set(7, W16(BGX1)); vdc_set(8, W16(BGY1)); colors(); M(RND)++; if (M(0x20E7) == 1) psgbios_tick(); if (joypads()) goto restart; }
			if (v & 0x10) hooks |= 1;
		}
		if (s & 4) { if (!(v & 0x80)) { vdc_set(7, W16(BGX2)); vdc_set(8, W16(BGY2)); }  }
		cpu.a = hooks; cpu.left -= 60; break; }
	case 0x66: cpu.a = M(SR) & 4 && M(IRQVEC) & 0x40 ? 1 : 0; break;
	case 0x61: vdc_write(0, 0, M(AR)); break;
	case 0x62: irq_clear(IRQT); if (!(M(0x20E7) & 0x81)) psgbios_tick(); break;
	case 0x63: M(0x20F2) = cdu_quiet(); break;
	case 0x64: break;
	}
	return 1;
restart:
	cdu_stop_all(); boot_step = 0;
	if (W16(RESET) == 0xE000 || !W16(RESET)) { cpu.s = 0xFF; cpu.pc = 0xE100; return 1; }
	cpu.pc = W16(RESET); return 1;
}
void bios_reset(void) { boot_step = 0; bios_dead = 0; lines = 0; memset(bios_seen, 0, sizeof bios_seen); }
void bios_state(void) { ST(job); ST(lines); ST(stream); ST(sample); ST(boot_step); ST(vsync_from); ST(vsync_on); ST(vsync_since); ST(mode2); ST(adw); }
