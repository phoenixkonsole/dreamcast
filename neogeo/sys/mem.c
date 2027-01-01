/* The addresses of the 68000, the registers of the video chip and what happens in the course of a picture.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <stdlib.h>
#include "neo.h"
#include "c68k/c68k.h"
#ifdef DREAMCAST
#include "m68kjit.h"
#endif
u8 gfx_touched[512]; struct Neo neo; struct NeoStats neo_stats; u16 pal_version[2][256];

/* ---- pictures. Programs that change something while the beam is on its way get their picture in parts: what has been
 * passed is drawn before the change. Only with the timer or the position of the beam a program can do that on purpose. */
void lspc_catch_up(int s, int f) {
	if (s > BOTTOM) s = BOTTOM;
	if (f > BOTTOM) f = BOTTOM;
	if (neo.skip) { if (s > neo.sprites_y) neo.sprites_y = s; if (f > neo.fix_y) neo.fix_y = f; return; }
	if (s < f) s = f;
	if (s > neo.sprites_y) { gfx_sprites(neo.sprites_y, s); neo.sprites_y = s; neo_stats.bands++; }
	if (f > neo.fix_y && !neo.skip) { gfx_fix(neo.fix_y, f); neo.fix_y = f; }
}
/* Many programs still write the next picture while this one is shown. The console shows such a picture half done; here it is drawn at the end
 * and whole, that also saves much time. Only where the same value changes twice within one picture, some lines apart, it is an effect
 * that needs the picture in bands */
static u16 seen[0x600 + 256 + 0x7500]; static u8 period; static int split[3];      /* places and sizes of sprites; colours; maps of tiles and letters */
static inline void change(int i) {
	int l = neo.line >> 1, was = seen[i]; if (was >> 8 == period && neo.line > TOP && neo.line < BOTTOM && (l - (was & 255) > 2 || l < (was & 255))) split[i < 0x600 ? 0 : i < 0x700 ? 1 : 2] = 90; seen[i] = period << 8 | l;
}
#define SPRITES_CHANGE() do { if (neo.raster && neo.line - 6 > neo.sprites_y && neo.line < 248) lspc_catch_up(neo.line - 6, neo.fix_y); } while (0)
#define ALL_CHANGE() do { if (neo.raster && neo.line - 8 > neo.fix_y && neo.line < 248) lspc_catch_up(neo.line - 8, neo.line - 8); } while (0)

void vram_write(u32 v) {
	u32 a = neo.at; v &= 0xFFFF;
	if (a < 0x8800 && neo.vram[a] != v) {
		if (a >= 0x8000) {
			if (split[0] && neo.raster && a < 0x8600 && neo.line - 6 > neo.sprites_y && neo.line < 248 && (((neo.vram[a] ^ v) & 0x40 && a >> 9 == 0x41) || !gfx_keep_sprite(a & 511, neo.line - 6))) SPRITES_CHANGE();
			if (a < 0x8600) change(a - 0x8000);
		} else if (a < 0x7500) { if (split[2]) { if (a < 0x7000) SPRITES_CHANGE(); else ALL_CHANGE(); } if (neo.raster) change(0x700 + a); }
		else if (split[2]) ALL_CHANGE();
		if (a < 0x7000) gfx_touched[a >> 6] = 1; else if (a >= 0x8200 && a < 0x8400 && (neo.vram[a] ^ v) & 0x7F) gfx_touched[a & 511] = 1;
		neo.vram[a] = v;
	}
	neo.at = ((a + neo.mod) & 0x7FFF) | (a & 0x8000);
}
static u32 mode_read(void) {
	if (neo.line >= 8 && neo.line < 248) neo.raster = 2;
	return ((neo.line + 0xF8) << 7 & 0xFF80) | neo.aa;
}
static void lspc_write(u32 a, u32 v) {
	switch (a >> 1 & 7) {
	case 0: neo.at = v; break;
	case 1: vram_write(v); break;
	case 2: neo.mod = v; break;
	case 3: {
		int was = neo.timer_on; neo.aa_speed = v >> 8; if (neo.aa_off != (v & 8)) { SPRITES_CHANGE(); neo.aa_off = v & 8; } neo.timer_on = v & 0xF0;
		if (v & 0x10) neo.raster = 2;
		if (!(was & 0x40) && v & 0x40 && neo.line >= 248) neo.timer = neo.timer_set;
		break; }
	case 4: neo.timer_set = (neo.timer_set & 0xFFFF) | v << 16; break;
	case 5: neo.timer_set = (neo.timer_set & 0xFFFF0000) | v; if (neo.timer_on & 0x20) neo.timer = neo.timer_set; break;
	case 6: neo.irq &= ~v; cpu_irq(-1); break;
	}
}
static u32 lspc_read(u32 a) {
	switch (a >> 1 & 3) {
	case 2: return neo.mod;
	case 3: return mode_read();
	}
	return neo.at < 0x8800 ? neo.vram[neo.at] : 0xFFFF;
}
static void pal_write(u32 i, u32 v) {
	u16 *p = &neo.pal[neo.palbank][i & 4095];
	if (*p == (u16)v) return;
	change(0x600 + (i >> 4 & 255)); if (split[1] && neo.raster && neo.line - 8 > neo.fix_y && neo.line < 248 && !gfx_keep_colours(i >> 4 & 255, neo.line - 8)) ALL_CHANGE();
	*p = v; neo_stats.pal++; pal_version[neo.palbank][i >> 4 & 255]++;
}

/* ---- the window to the other memories of the CD console */
static u32 window_read(u32 a) {
	a &= 0xFFFFE;
	switch (neo.area) {
	case 0: { u8 b[2]; gfx_spr_read(neo.spr_bank << 20 | a, b, 2); return b[0] << 8 | b[1]; }
	case 1: return 0xFF00 | neo.pcm[0][neo.pcm_bank << 19 | a >> 1];
	case 4: return 0xFF00 | neo.z80[a >> 1 & 0xFFFF];
	case 5: return 0xFF00 | neo.fix[a >> 1 & 0x1FFFF];
	}
	return 0xFFFF;
}
static void window_write(u32 a, u32 v, int bytes) {   /* bytes: 1 the low, 2 the high, 3 both */
	a &= 0xFFFFE;
	if (!neo.area) { u8 b[2] = { v >> 8, v }; a |= neo.spr_bank << 20; if (bytes == 3) gfx_spr_write(a, b, 2); else gfx_spr_write(a + (bytes & 1), b + (bytes & 1), 1); return; }
	if (!(bytes & 1)) return;
	switch (neo.area) {
	case 1: ((u8 *)neo.pcm[0])[neo.pcm_bank << 19 | a >> 1] = v; break;
	case 4: neo.z80[a >> 1 & 0xFFFF] = v; break;
	case 5: a = a >> 1 & 0x1FFFF; if (neo.fix[a] != (u8)v) { neo.fix[a] = v; gfx_fix_changed(a, 1); } break;
	}
}
static void any_write(u32 a, u32 v) {
	if (a < 0x200000) wr16(a, v); else if (a >= 0x400000 && a < 0x800000) pal_write(a >> 1, v); else if (a >= 0xE00000 && a < 0xF00000) window_write(a, v, 3);
}
u32 neo_dma(void) {
	u32 a = neo.dma.a & 0xFFFFFE, b = neo.dma.b & 0xFFFFFE, n = neo.dma.len; if (n > 0x100000) return 0;
	switch (neo.dma.mode) {
	case 0xFE3D: case 0xFE6D: {
		int blank = b < 0x80; for (u32 i = 0; i < n && blank; i++) if (rd16(a + 2 * i)) blank = 0;
		if (!blank) for (u32 i = 0; i < n; i++, a += 2, b += 2) any_write(b, rd16(a));
		break; }
	case 0xFEF5: for (u32 i = 0; i < n; i++, a += 4) { any_write(a, a >> 16); any_write(a + 2, a); } break;
	case 0xFFCD: case 0xFFDD: for (u32 i = 0; i < n; i++, a += 2) any_write(a, neo.dma.val); break;
	case 0xE2DD: case 0xF2DD: for (u32 i = 0; i < n; i++, a += 2, b += 4) { u32 v = rd16(a); any_write(b, v >> 8 | (v & 255) << 8); any_write(b + 2, v); } break;
	case 0xCFFD: for (u32 i = 0; i < n; i++, a += 8) for (int k = 0; k < 4; k++) any_write(a + 2 * k, a >> (24 - 8 * k)); break;
	default: neo_say("DMA %04x\n", neo.dma.mode);
	}
	return n;
}
static void cd_write(u32 a, u32 v, int bytes) {
	a &= 0x1FE;
	switch (a) {
	case 0x60: if (v & 0x40 && bytes & 1) neo_dma(); break;
	case 0x64: neo.dma.a = (neo.dma.a & 0xFFFF) | v << 16; break;
	case 0x66: neo.dma.a = (neo.dma.a & 0xFFFF0000) | v; break;
	case 0x68: neo.dma.b = (neo.dma.b & 0xFFFF) | v << 16; break;
	case 0x6A: neo.dma.b = (neo.dma.b & 0xFFFF0000) | v; break;
	case 0x6C: neo.dma.val = v; break;
	case 0x70: neo.dma.len = (neo.dma.len & 0xFFFF) | v << 16; break;
	case 0x72: neo.dma.len = (neo.dma.len & 0xFFFF0000) | v; break;
	case 0x7E: neo.dma.mode = v; break;
	}
	if (!(bytes & 1)) return;
	v &= 255;
	switch (a) {
	case 0x104: neo.area = v & 7; break;
	case 0x110: ALL_CHANGE(); neo.no_sprites = v; break;
	case 0x114: ALL_CHANGE(); neo.no_fix = v; break;
	case 0x118: neo.dark = !v; break;
	case 0x126: neo.z80_stop |= 1; break;
	case 0x146: neo.z80_stop &= ~1; break;
	case 0x182: if (!v) neo.z80_stop |= 2; else if (neo.z80_stop & 2) { neo.z80_stop &= ~2; z80_reset(); ym_reset(); } break;
	case 0x1A0: neo.spr_bank = v & 3; break;
	case 0x1A2: neo.pcm_bank = v & 1; break;
	}
}
static u32 cd_read(u32 a) {
	a &= 0x1FE;
	if (a == 0x11C) return 0xD000 | (0xF ^ (neo.country == 1 ? 1 : neo.country == 2 ? 2 : 0)) << 8;
	return 0;
}

/* ---- registers, everything that is not memory */
static u32 io_read(u32 a) {                        /* a word */
	if (a >= 0x3C0000) return lspc_read(a);
	switch (a & 0xFE0000) {
	case 0x300000: return a & 0x80 ? 0xBFBF | (~neo.pad[0] << 8 & 0xFF00) : (~neo.pad[0] << 8 & 0xFF00) | (neo.mvs ? 0xBF : 0xFF);
	case 0x320000: return neo.sound_reply << 8 | (neo.mvs ? 0x3F : 0xFF);
	case 0x340000: return (~neo.pad[1] << 8 & 0xFF00) | 0xFF;
	case 0x380000: return (((~neo.start & 15) | (neo.mvs ? 0x80 : 0)) << 8) | 0xFF;       /* a card is in and may be written */
	}
	return 0xFFFF;
}
void neo_program(int bank) {
	u32 at = (u32)(bank & 7) << 20; if (at + 0x100000 > neo.prog_size) at = neo.prog_size > at ? at : 0;
	if (at == neo.bank) return;
	neo.bank = at; neo_fetch();
#ifdef DREAMCAST
	m68k_map();
#endif
}
static void sound_code(u32 v) {
	sound_catch_up(); if (neo.nmi) z80_run(200);      /* the last one has not been fetched yet */
	neo.sound_code = v; neo.nmi = 1;
}
static void switch_write(u32 a) {
	switch (a & 0x1F) {
	case 0x01: case 0x11: if (neo.shadow != (a >> 4 & 1)) { ALL_CHANGE(); neo.shadow = a >> 4 & 1; } break;
	case 0x0B: case 0x1B: if (neo.use_board != !(a & 16) && !neo.cd) { ALL_CHANGE(); neo.use_board = !(a & 16); } break;
	case 0x0F: case 0x1F: if (neo.palbank != !(a & 16)) { ALL_CHANGE(); neo.palbank = !(a & 16); } break;
	}
}
static void io_write(u32 a, u32 v, int bytes) {
	if (a >= 0x3C0000) { if (bytes != 3) v = bytes == 1 ? (v & 255) * 257 : (v >> 8) * 257; lspc_write(a, v & 0xFFFF); return; }
	switch (a & 0xFE0000) {
	case 0x320000: if (bytes & 2) sound_code(v >> 8 & 255); break;
	case 0x3A0000: if (bytes & 1) switch_write(a | 1); break;
	}
}

/* ---- by address */
#define SWAPPED(p, a) (p)[(a) ^ 1]
u32 rd16(u32 a) {
	a &= 0xFFFFFE;
	if (a < 0x200000) { if (!neo.cd && a >= 0x110000) a = 0x100000 | (a & 0xFFFF); return *(u16 *)(neo.ram + a); }
	switch (a >> 20) {
	case 2: return neo.prog ? *(u16 *)(neo.prog + neo.bank + (a & 0xFFFFE)) : 0xFFFF;
	case 3: return io_read(a);
	case 4: case 5: case 6: case 7: return neo.pal[neo.palbank][a >> 1 & 4095];
	case 8: case 9: case 10: case 11: return 0xFF00 | neo.card[a >> 1 & 8191];
	case 12: return bios_rom[a >> 1 & 0x7FFF];
	case 13: return neo.sram ? *(u16 *)(neo.sram + (a & 0xFFFE)) : 0xFFFF;
	case 14: return neo.cd ? window_read(a) : 0xFFFF;
	case 15: return neo.cd && a >= 0xFF0000 ? cd_read(a) : 0xFFFF;
	}
	return 0xFFFF;
}
u32 rd8(u32 a) { return a & 1 ? rd16(a) & 255 : rd16(a) >> 8; }
static void put(u32 a, u32 v, int bytes) {         /* anywhere but in RAM */
	switch (a >> 20) {
	case 2: if (neo.prog_size > 0x100000 && bytes & 1) neo_program(v & 7); break;
	case 3: io_write(a, v, bytes); break;
	case 4: case 5: case 6: case 7: if (bytes != 3) v = bytes == 1 ? (v & 255) * 257 : (v >> 8 & 255) * 257; pal_write(a >> 1, v); break;
	case 8: case 9: case 10: case 11: if (bytes & 1 && neo.card[a >> 1 & 8191] != (u8)v) { neo.card[a >> 1 & 8191] = v; neo.card_dirty = 1; } break;
	case 12: bios_call(v); break;
	case 13: if (neo.sram) { u16 *p = (u16 *)(neo.sram + (a & 0xFFFE)); *p = bytes == 3 ? v : bytes == 1 ? (*p & 0xFF00) | (v & 255) : (*p & 255) | (v & 0xFF00); } break;
	case 14: if (neo.cd) window_write(a, v, bytes); break;
	case 15: if (neo.cd && a >= 0xFF0000) cd_write(a, v, bytes); break;
	}
}
#ifdef DREAMCAST
#define CODE(a) if (m68k_code[(a) >> 4] >> ((a) >> 1 & 7) & 1) m68k_code_written(a)
#else
#define CODE(a)
#endif
void wr16(u32 a, u32 v) {
	a &= 0xFFFFFE;
	if (a < 0x200000) {
		if (!neo.cd) { if (a < 0x100000) return; a = 0x100000 | (a & 0xFFFF); }
		*(u16 *)(neo.ram + a) = v; CODE(a); return;
	}
	put(a, v & 0xFFFF, 3);
}
void wr8(u32 a, u32 v) {
	a &= 0xFFFFFF;
	if (a < 0x200000) {
		if (!neo.cd) { if (a < 0x100000) return; a = 0x100000 | (a & 0xFFFF); }
		neo.ram[a ^ 1] = v; CODE(a); return;
	}
	put(a & ~1, (v & 255) * 257, a & 1 ? 1 : 2);
}
u32 rd32(u32 a) { return rd16(a) << 16 | rd16(a + 2); }
void wr32(u32 a, u32 v) { wr16(a, v >> 16); wr16(a + 2, v); }

/* ---- the 68000 */
static u32 FASTCALL r8(const u32 a) { return rd8(a); }
static u32 FASTCALL r16(const u32 a) { return rd16(a); }
static void FASTCALL w8(const u32 a, u32 v) { wr8(a, v); }
static void FASTCALL w16(const u32 a, u32 v) { wr16(a, v); }
/* 4: the picture, 2: the timer. On the disc console both have changed their places */
static s32 FASTCALL irq_taken(s32 level) { return neo.cd ? level == 1 ? 0x68 / 4 : 0x64 / 4 : 24 + level; }
void cpu_irq(int wake) { C68K.IRQLine = neo.irq & 2 ? 2 : neo.irq & 4 ? 1 : 0; if (wake >= 0) C68K.Status &= ~C68K_HALTED; }
void neo_fetch(void) {
	C68k_Set_Fetch(&C68K, 0, 0x1FFFFF, (pointer)neo.ram);
	if (neo.prog) C68k_Set_Fetch(&C68K, 0x200000, 0x2FFFFF, (pointer)(neo.prog + neo.bank));
	for (int i = 0xC0; i < 0xD0; i++) C68k_Set_Fetch(&C68K, i << 16, (i << 16) + 0xFFFF, (pointer)bios_rom);
}
void cpu_reset(u32 sp, u32 pc) {
	C68K.Status = 0; C68K.IRQLine = 0; C68K.flag_I = 7; C68K.flag_S = C68K_SR_S; C68K.A[7] = sp; C68k_Set_PC(&C68K, pc);
}

/* ---- */
int neo_init(void) {
	C68k_Init(&C68K, irq_taken);
	C68k_Set_ReadB(&C68K, r8); C68k_Set_ReadW(&C68K, r16); C68k_Set_WriteB(&C68K, w8); C68k_Set_WriteW(&C68K, w16);
	bios_init(); neo_fetch();
	return 0;
}
void neo_reset(void) {
	neo.irq = neo.nmi = neo.nmi_on = neo.sound_code = neo.sound_reply = neo.palbank = neo.shadow = neo.timer_on = 0;
	neo.at = neo.mod = 0; neo.aa = neo.aa_off = neo.aa_speed = neo.aa_timer = 0; neo.timer = neo.timer_set = 0; neo.bank = 0;
	neo.no_sprites = neo.no_fix = neo.dark = 0; neo.use_board = 0; neo.area = 0; neo.z80_stop = 0; neo.raster = 0;
	memset(neo.vram, 0, sizeof neo.vram); memset(neo.pal, 0, sizeof neo.pal); for (int i = 0; i < 512; i++) pal_version[i >> 8][i & 255]++;
	if (!neo.cd) memset(neo.ram + RAM_AT, 0, 0x10000);
	neo_fetch(); z80_banks(); z80_reset(); ym_reset();
	cpu_reset(0x10F300, 0xC00402);
}
static void run(int cycles) {
	static int ahead;                              /* the last instruction takes longer than asked for */
	int n = cycles - ahead;
	if (n > 0) ahead = cpu_run(n) - n; else ahead = -n;
}
void neo_frame(void) {
	gfx_begin(); neo.sprites_y = neo.fix_y = TOP; if (neo.raster) neo.raster--;
	if (neo.timer_on & 0x10) neo.raster = 2;
	for (int s = 0; s < LINES; s++) {
		neo.line = s;
		if (s == 8 && neo.aa_timer-- == 0) { neo.aa = (neo.aa + 1) & 7; neo.aa_timer = neo.aa_speed; }
		if (s == 248) { period++; for (int i = 0; i < 3; i++) if (split[i]) split[i]--; lspc_catch_up(BOTTOM, BOTTOM); gfx_end(); if (neo.timer_on & 0x40) neo.timer = neo.timer_set; }
		if (s == 249) { neo.irq |= 4; cpu_irq(0); }
		int left = LINE_CYCLES;
		while (neo.timer > 0 && neo.timer * 2 <= left) {
			int n = neo.timer * 2; run(n); left -= n; neo.timer = 0;
			if (neo.timer_on & 0x80) neo.timer = neo.timer_set;
			if (neo.timer_on & 0x10) { neo.irq |= 2; cpu_irq(0); }
			if (!left) break;
		}
		if (left) { run(left); if (neo.timer > 0) neo.timer -= left / 2; }
		z80_run(LINE_CYCLES / 3); ym_line(LINE_CYCLES / 3);
	}
	sound_out(0); neo.frame++;
}
