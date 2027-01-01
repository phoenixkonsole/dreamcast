/* Memory pages, ports, controllers, HuCards and the course of a picture.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <stdlib.h>
#include "pce.h"
#include "disc.h"
#include "jit.h"
Pce pce;
static u8 nothing[0x2000], sink[0x2000];      /* where no memory is: reads as FF, writes go nowhere */

static void banks(void) {
	for (int b = 0; b < 256; b++) { pce.bank_r[b] = nothing; pce.bank_w[b] = sink; }
	for (int b = 0; b < 4; b++) pce.bank_r[0xF8 + b] = pce.bank_w[0xF8 + b] = pce.ram + (pce.sgx ? b * 0x2000 : 0);
	pce.bank_r[0xFF] = pce.bank_w[0xFF] = NULL;
	if (pce.cd) {
		pce.bank_r[0] = bios_rom;
		for (int b = 0; b < 32; b++) pce.bank_r[0x68 + b] = pce.bank_w[0x68 + b] = pce.cdram + b * 0x2000;
		if (arcade_ram) for (int b = 0x40; b < 0x44; b++) pce.bank_r[b] = pce.bank_w[b] = NULL;
	}
	if (pce.rom) {
		u32 n = pce.rom_size >> 13;
		for (u32 b = 0; b < 128; b++) {
			u32 k;
			if (n == 48) k = b < 64 ? b & 31 : (b & 15) + 32;                      /* 384 K: 256 and 128 */
			else if (n == 64) k = b < 64 ? b : (b & 31) + 32;                       /* 512 K: the upper half once more */
			else if (n == 96) k = b < 64 ? b & 63 : (b & 31) + 64;                  /* 768 K */
			else { u32 m = 1; while (m < n) m <<= 1; k = b & (m - 1); if (k >= n) k %= n; }
			pce.bank_r[b] = pce.rom + k * 0x2000;
		}
		if (pce.mapper == 1) {
			for (u32 b = 64; b < 128; b++) pce.bank_r[b] = pce.rom + (((b & 63) + 64 + pce.latch * 64) * 0x2000) % pce.rom_size;
			pce.bank_w[0] = NULL;
		}
		if (pce.mapper == 2) for (int b = 0x40; b < 0x44; b++) pce.bank_r[b] = pce.bank_w[b] = pce.cdram + (b & 3) * 0x2000;     /* Populous: 32 K of memory */
	}
	pce.bank_r[0xF7] = pce.bram_open ? NULL : nothing; pce.bank_w[0xF7] = pce.bram_open ? NULL : sink;
#ifdef DREAMCAST
	jit_banks();
#endif
}

/* ---- controllers. Five of them behind the adapter, with two or six buttons */
static void pad_write(u8 v) {
	const int sel = v & 1, clr = v & 2;
	if (sel && !(pce.pad_sel & 1) && !clr) pce.pad_at++;
	if (clr) { pce.pad_at = 0; }
	if (clr && !(pce.pad_sel & 2)) pce.pad_page ^= 1;            /* the pads with six buttons show the others every second time */
	pce.pad_sel = v & 3;
}
static u8 pad_read(void) {
	int n = pce.pad_at; u8 r = 15;
	if (!(pce.pad_sel & 2) && n < pce.pads && n < 5) {
		if (pce.six >> n & 1 && pce.pad_page) r = pce.pad_sel & 1 ? 0 : ~pce.joy_wide[n] & 15;
		else r = ~(pce.pad_sel & 1 ? pce.joy[n] >> 4 : pce.joy[n]) & 15;
	} else if (pce.pad_sel & 2) r = 0;
	return r | 0x30 | (pce.cd ? 0 : 0x80) ;                      /* 40 would lock out the games of the TurboGrafx, those of the PC Engine do not look; 80: no CD unit */
}

u8 slow_read(u32 a) {
	int b = cpu.mpr[a >> 13]; a &= 0x1FFF;
	if (unlikely(b != 0xFF)) return b >= 0x40 && b < 0x44 ? arcade_port_read(b & 3) : b == 0xF7 && a < 0x800 ? pce.bram[a] : 0xFF;
	switch (a >> 10) {
	case 0:
		cpu.left--;
		if (pce.sgx) { if ((a & 0x18) == 8) { switch (a & 7) { case 0: return vce.prio[0]; case 1: return vce.prio[1]; case 2: return vce.win[0]; case 3: return vce.win[0] >> 8; case 4: return vce.win[1]; case 5: return vce.win[1] >> 8; default: return 0; } }
			if ((a & 0x18) == 0x18) return 0xFF; return vdc_read((a & 0x10) >> 4, a & 3); }
		return vdc_read(0, a & 3);
	case 1: cpu.left--; return vce_read(a & 7);
	case 2: return 0xFF;
	case 3: { s32 t = cpu.timer - (cpu.part - ((cpu.left + cpu.owed) << cpu.slow)); if (!cpu.timer_on) t = cpu.timer; return t <= 0 ? cpu.timer_load : (t - 1) >> 10 & 0x7F; }
	case 4: return pad_read();
	case 5: return (a & 3) == 2 ? cpu.mask : (a & 3) == 3 ? cpu.irq : 0;
	case 6: if (!pce.cd) { if ((a & 15) == 3) pce_bram(0); return 0xFF; } if (a >= 0x1A00) return arcade_read(a); return cdu_read(a);
	}
	return 0xFF;
}
void slow_write(u32 a, u8 v) {
	int b = cpu.mpr[a >> 13]; a &= 0x1FFF;
#ifdef DREAMCAST
	if (jit_ram[b]) { jit_write(b, a, v); return; }
#endif
	if (b >= 0x40 && b < 0x44) { arcade_port_write(b & 3, v); return; }
	if (b == 0xF7) { if (a < 0x800) { if (pce.bram[a] != v) pce.bram[a] = v, pce.bram_dirty = 1; } return; }
	if (b == 0) { if (a >= 0x1FF0 && pce.mapper == 1 && pce.latch != (a & 3)) { pce.latch = a & 3; banks(); cpu_remap(); } return; }
	if (b != 0xFF) return;
	switch (a >> 10) {
	case 0:
		cpu.left--;
		if (pce.sgx && a & 0x18) {
			if ((a & 0x18) == 8) switch (a & 7) { case 0: vce.prio[0] = v; break; case 1: vce.prio[1] = v; break;
				case 2: vce.win[0] = (vce.win[0] & 0x300) | v; break; case 3: vce.win[0] = (vce.win[0] & 0xFF) | (v & 3) << 8; break;
				case 4: vce.win[1] = (vce.win[1] & 0x300) | v; break; case 5: vce.win[1] = (vce.win[1] & 0xFF) | (v & 3) << 8; break;
				case 6: vce.st = v & 1; break; }
			else if ((a & 0x18) == 0x10) vdc_write(1, a & 3, v);
			return;
		}
		vdc_write(0, a & 3, v); return;
	case 1: cpu.left--; vce_write(a & 7, v); return;
	case 2: psg_write(a & 15, v); return;
	case 3:
		if (a & 1) { if (v & 1 && !cpu.timer_on) { cpu.timer = (cpu.timer_load + 1) * 1024 + cpu.part - ((cpu.left + cpu.owed) << cpu.slow); cpu.timer_on = 1; cpu_look(); cpu.recut = 1; } else if (!(v & 1)) cpu.timer_on = 0; }
		else cpu.timer_load = v & 0x7F;
		return;
	case 4: pad_write(v); return;
	case 5: if ((a & 3) == 2) { cpu.mask = v & 7; cpu_look(); } else if ((a & 3) == 3) irq_clear(IRQT); return;
	case 6: if (pce.cd) { if (a >= 0x1A00) arcade_write(a, v); else cdu_write(a, v); } else if ((a & 15) == 7 && v & 0x80) pce_bram(1); return;      /* a card has the memory for saved games too, as with the backup units */
	}
}
void pce_bram(int open) {
	if (pce.bram_open == open) return;
	pce.bram_open = open;
	pce.bank_r[0xF7] = open ? NULL : nothing; pce.bank_w[0xF7] = open ? NULL : sink;
	for (int i = 0; i < 8; i++) if (cpu.mpr[i] == 0xF7) cpu_map(i, 0xF7);
}

void pce_reset(void) {
	jit_new();
	memset(nothing, 0xFF, sizeof nothing);
	memset(pce.ram, 0, sizeof pce.ram); memset(pce.cdram, 0, sizeof pce.cdram);
	pce.bram_open = 0; pce.latch = 0; pce.pad_at = pce.pad_sel = pce.pad_page = 0;
	if (!pce.pads) pce.pads = 1;
	video_reset(); psg_reset(); cdu_reset();
	bram_new();
	if (pce.cd) bios_make();
	banks(); cpu_reset();
	if (pce.cd) bios_reset();
}
int pce_card(u8 *rom, u32 size, int sgx) {
	if ((size & 0x1FFF) == 512) rom += 512, size -= 512;      /* the header of a copier */
	if (size < 0x2000) return -1;
	size &= ~0x1FFFu;
	/* cards for the TurboGrafx have the bits of each byte the other way round. The start of the program tells: an address in page 7 */
	if (rom[0x1FFF] < 0xE0) {
		u8 t = rom[0x1FFF], r = 0; for (int i = 0; i < 8; i++) r |= (t >> i & 1) << (7 - i);
		if (r >= 0xE0) for (u32 k = 0; k < size; k++) { t = rom[k]; r = 0; for (int i = 0; i < 8; i++) r |= (t >> i & 1) << (7 - i); rom[k] = r; }
	}
	pce.rom = rom; pce.rom_size = size; pce.cd = 0; pce.sgx = sgx;
	pce.mapper = size > 0x100000 ? 1 : 0;
	if (size > 0x2000 && !memcmp(rom + 0x1F26, "POPULOUS", 8)) pce.mapper = 2;
	pce_reset();
	return 0;
}
int pce_disc(void) {
	pce.rom = NULL; pce.rom_size = 0; pce.cd = 1; pce.mapper = 0; pce.sgx = disc.sgx;
	pce_reset();
	return 0;
}
void pce_frame(int draw) {
	cpu.line_at = 0;
	sound_frame_start();
	video_frame(draw);
	pce.frame++;
}

/* ---- saved states */
void (*st_io)(void *p, u32 n);
void psg_state(void); void cdu_state(void); void bios_state(void); void psgbios_state(void);
void pce_state(void (*io)(void *p, u32 n)) {
	jit_flush();
	st_io = io;
	ST(cpu); st_io(pce.ram, pce.sgx ? 0x8000 : 0x2000);
	if (pce.cd || pce.mapper == 2) st_io(pce.cdram, sizeof pce.cdram);
	ST(pce.bram); ST(pce.latch); ST(pce.bram_open); ST(pce.pad_at); ST(pce.pad_sel); ST(pce.pad_page); ST(pce.frame);
	video_state(); psg_state();
	if (pce.cd) { cdu_state(); bios_state(); psgbios_state(); if (arcade_ram) st_io(arcade_ram, 0x200000); }
}
void pce_state_done(void) { banks(); cpu_remap(); video_cells(); video_colors(); }
