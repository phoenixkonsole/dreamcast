/* Addresses of the Jaguar: memory, the registers of TOM and JERRY, controllers, EEPROM. GPL v3 or later. */
#include "jag.h"

u8 *jag_ram, *jag_rom; u32 jag_rom_size;
u16 tom[0x2000], jer[0x8000];
int jag_pal; static int pal_found;
static void pal_picture(void) { tom[0x3E >> 1] = 623; tom[0x40 >> 1] = 600; tom[0x42 >> 1] = 34; tom[0x44 >> 1] = 618; tom[0x46 >> 1] = 38; tom[0x48 >> 1] = 598; tom[0x4C >> 1] = 613; }
u32 jag_pad[2];
u16 eeprom[64]; int eeprom_changed;
static u32 tom_pending, tom_seen, jerry_pending, jerry_mask;
u32 i2s_period, timer_period[3]; s64 timer_left[3];
static u16 timer_reg[6];
static u32 blit_until, blit_line; static u16 gpu_high, dsp_high;      /* the two halves of a register come one after the other */

/* ---- interrupts */
static void irq_look(void) { if (tom_pending & tom[0x70] & 31) cpu_irq(2); }
void tom_irq(int bit) { if (bit != 3 || tom[0x70] & 8) tom_seen |= 1 << bit; if (tom[0x70] >> bit & 1) tom_pending |= 1 << bit, cpu_irq(2); }      /* one that is switched off is seen, but never comes later; the timer is not even seen: NBA Jam writes back what it reads */
void jerry_irq(int bit) { jerry_pending |= 1 << bit; if (jerry_mask >> bit & 1) tom_irq(4); }

/* ---- timers */
static void timer_set(int k) {
	u32 a = timer_reg[k * 2], b = timer_reg[k * 2 + 1];
	timer_period[k] = a || b ? (a + 1) * (b + 1) : 0;
	if (k == 2 && !a) timer_period[k] = 0;
	if ((a || b) && (u64)(a + 1) * (b + 1) > 0xFFFFFFFF) timer_period[k] = 0xFFFFFFFF;
	if (timer_period[k] && timer_period[k] < 200) timer_period[k] = 200;
	timer_left[k] = timer_period[k];
}
static void i2s_set(void) {
	u32 sclk = jer[0x5000 + 0x152 / 2] & 0xFF;
	i2s_period = 64 * (sclk + 1);
	if (i2s_period < 384) i2s_period = 384;      /* 69 kHz, nobody wants more */
}

/* ---- EEPROM, 64 words behind three wires */
static struct { u32 in; int n, bits, out, busy, writable; u32 data; } ee;
static void ee_select(void) { ee.in = 0; ee.n = 0; ee.bits = 0; ee.out = -1; ee.busy = 0; }
static void ee_clock_in(int bit) {
	if (ee.out >= 0) { if (ee.out < 16) ee.out++; return; }
	if (!ee.n && !bit) return;               /* waits for the start bit */
	ee.in = ee.in << 1 | bit; ee.n++;
	if (ee.n < 9) return;
	u32 cmd = ee.n == 9 ? ee.in : ee.in >> 16, op = cmd >> 6 & 3, a = cmd & 63;
	if (ee.n == 9) {
		if (op == 2) { ee.data = eeprom[a]; ee.out = 0; }
		else if (op == 3) { eeprom[a] = 0xFFFF; eeprom_changed = 1; ee.busy = 1; ee.n = 0; ee.in = 0; }
		else if (op == 0 && a >> 4 != 1) { if (a >> 4 == 2) { memset(eeprom, 0xFF, sizeof eeprom); eeprom_changed = 1; ee.busy = 1; } ee.n = 0; ee.in = 0; }
	} else if (ee.n == 25) {
		if (op == 1) eeprom[a] = ee.in; else for (int i = 0; i < 64; i++) eeprom[i] = ee.in;
		eeprom_changed = 1; ee.busy = 1; ee.n = 0; ee.in = 0;
	}
}
static int ee_out(void) { if (ee.busy) { ee.busy = 0; return 0; } if (ee.out < 0) return 1; return ee.out ? ee.data >> (16 - ee.out) & 1 : 0; }

/* ---- controllers */
static u16 joy;
static int row(int code) { return code == 14 ? 0 : code == 13 ? 1 : code == 11 ? 2 : code == 7 ? 3 : -1; }
static u32 joy_read(void) {
	u32 v = 0xFFFF;
	if (!(joy & 0x8000)) return 0xFFFE | ee_out();
	static const u8 rev[4] = { 0xE, 0xD, 0xB, 0x7 };
	int a = row(joy & 15), b = -1, c = joy >> 4 & 15;
	for (int i = 0; i < 4; i++) if (c == (((rev[i] & 1) << 3) | (rev[i] & 2) << 1 | (rev[i] & 4) >> 1 | rev[i] >> 3)) b = i;
	if (a >= 0) v &= ~((jag_pad[0] >> (a * 4) & 15) << 8);
	if (b >= 0) v &= ~((jag_pad[1] >> (b * 4) & 15) << 12);
	return (v & 0xFFFE) | ee_out();
}
static u32 joy_buttons(void) {
	u32 v = 0xFF6F | (jag_pal ? 0 : 0x10);
	if (!(joy & 0x8000)) return v;
	int a = row(joy & 15), c = joy >> 4 & 15, b = c == 7 ? 0 : c == 11 ? 1 : c == 13 ? 2 : c == 14 ? 3 : -1;
	if (a >= 0) { if (jag_pad[0] >> (PAD_A + a) & 1) v &= ~2; if (!a && jag_pad[0] >> PAD_PAUSE & 1) v &= ~1; }
	if (b >= 0) { if (jag_pad[1] >> (PAD_A + b) & 1) v &= ~8; if (!b && jag_pad[1] >> PAD_PAUSE & 1) v &= ~4; }
	return v;
}

/* the 64-bit registers of the blitter have their lower half first */
#define BL(n) ((n) >= 0x10 && (n) < 0x1C ? (n) ^ 1 : (n))

/* ---- TOM */
static u32 tom_read(u32 a, int who) {        /* 16 bits, a: offset, even */
	if (a >= 0x4000) return 0;
	if (a >= 0x3000) { if (who == CPU68) jag_meet(GPU); return mem16(gpu.ram, a & 0xFFE); }
	if (a >= 0x2100 && a < 0x2120) { u32 v = risc_reg_read(&gpu, a & 0x1C); return a & 2 ? v & 0xFFFF : v >> 16; }
	if (a >= 0x2200 && a < 0x22A0) {
		if ((a & ~3) == 0x2238) {
			/* the blitter works at once; whoever asks waits as long as it would have taken */
			u32 t = now();
			if (who == CPU68) {                     /* line by line, so that interrupts come in between */
				if (blit_line == jag_lines && t < blit_until && blit_until > LINE_CYCLES) { cpu_set(17, (LINE_CYCLES - t + 1) >> 1); blit_until -= LINE_CYCLES; blit_line++; }
				if (blit_line == jag_lines + 1) return a & 2 ? 0x0804 : 0;
			}
			if (blit_line == jag_lines && t < blit_until) { int w = blit_until - t; blit_until = 0;
				if (who == GPU) gpu.left -= w; else if (who == CPU68) cpu_set(17, w >> 1); }
			return a & 2 ? 0x0805 : 0;
		}
		return a & 2 ? blreg[BL((a & 0xFF) >> 2)] & 0xFFFF : blreg[BL((a & 0xFF) >> 2)] >> 16;
	}
	if (a >= 0x800 && a < 0x2000) return op_line_read((a & 0x7FF) >> 1);
	switch (a) {
	case 0x04: return now() % (LINE_CYCLES / 2) | (now() >= LINE_CYCLES / 2 ? 0x400 : 0);
	case 0x06: jag_vc_read = 1; return jag_vc | (now() >= LINE_CYCLES / 2);
	case 0x50: return timer_period[2] ? timer_reg[4] : 0;
	case 0x52: return timer_period[2] ? (u32)timer_left[2] / (timer_reg[4] + 1) : 0;
	case 0xE0: return tom_seen;
	}
	return tom[a >> 1];
}
/* what the GPU asks most often: where the beam is (F00004) and whether the blitter is done (F02238) */
extern int turn_end;
u32 tom_beam(void) { const int t = turn_end - gpu.left; const u32 n = t < 0 ? 0 : t >= LINE_CYCLES ? LINE_CYCLES - 1 : t, half = n >= LINE_CYCLES / 2; return (half ? n - LINE_CYCLES / 2 | 0x400 : n) << 16 | jag_vc | half; }
u32 tom_blitter(void) {
	if (blit_until && blit_line == jag_lines) { const int t = turn_end - gpu.left, n = t < 0 ? 0 : t >= LINE_CYCLES ? LINE_CYCLES - 1 : t; if (n < (int)blit_until) { gpu.left -= blit_until - n; blit_until = 0; } }
	return 0x0805;
}
static void tom_write(u32 a, u32 v, int who) {
	if (a >= 0x4000) return;
	if (a >= 0x3000) { if (who == CPU68) jag_tell(GPU); if (mem16(gpu.ram, a & 0xFFE) == (v & 0xFFFF)) { gpu.idle = 0; return; } put16(gpu.ram, a & 0xFFE, v); risc_code_changed(&gpu, a & 0xFFE, 2); return; }
	if (a >= 0x2100 && a < 0x2120) {
		if (who == CPU68) jag_tell(GPU);
		if (!(a & 2)) { gpu_high = v; if ((a & 0x1C) == 0x14 || (a & 0x1C) == 0) return; }
		u32 o = risc_reg_read(&gpu, a & 0x1C);
		risc_reg_write(&gpu, a & 0x1C, a & 2 ? ((a & 0x1C) == 0x14 || !(a & 0x1C) ? (u32)gpu_high << 16 : o & 0xFFFF0000) | v : (o & 0xFFFF) | v << 16, who == GPU);
		return;
	}
	if (a >= 0x2200 && a < 0x22A0) {
		u32 *p = &blreg[BL((a & 0xFF) >> 2)];
		bus_w32(0xF00000 | (a & ~3), (a & 2 ? (*p & 0xFFFF0000) | v : (*p & 0xFFFF) | v << 16) , a & 2 ? who : who | 16);
		return;
	}
	if (a >= 0x800 && a < 0x2000) { op_line_write((a & 0x7FF) >> 1, v, a >> 11); return; }
	if (a >= 0x400 && a < 0x800) { a &= 0x5FE; tom[a >> 1] = tom[(a + 0x200) >> 1] = v; op_palette((a & 0x1FE) >> 1); return; }
	switch (a) {
	case 0x04: return;
	case 0x26: op_release(); break;
	case 0x50: timer_reg[4] = v; timer_set(2); return;
	case 0x52: timer_reg[5] = v; timer_set(2); return;
	case 0xE0: tom_pending &= ~(v >> 8 & 31); tom_seen &= ~(v >> 8 & 31); tom[0x70] = v & 31; irq_look(); return;
	}
	if (a >= 0x30 && a <= 0x4E) v &= 0x7FF;
	if (a == 0x4E && v > 526 && v <= 625 && tom[0x3E >> 1] == 523) { jag_pal = pal_found = 1; pal_picture(); }      /* a line that only a PAL machine has */
	if (a == 0x2E || a == 0x36 || a == 0x54) v &= 0x3FF;
	tom[a >> 1] = v;
}

/* ---- JERRY */
static u32 jerry_read(u32 a, int who) {
	if (a >= 0xB000 && a < 0xD000) { if (who == CPU68) jag_meet(DSP); return mem16(dsp.ram, a - 0xB000); }
	if (a >= 0xA100 && a < 0xA120) { u32 v = risc_reg_read(&dsp, a & 0x1C); return a & 2 ? v & 0xFFFF : v >> 16; }
	switch (a) {
	case 0x0020: return jerry_pending;
	case 0x0036: case 0x0038: case 0x003A: case 0x003C: { int k = a >= 0x3A, d = timer_reg[k * 2] + 1;
		if (!timer_period[k]) return 0;
		return (a - 0x36) & 2 ? (u32)timer_left[k] / d : (u32)timer_left[k] % d; }
	case 0x4000: return joy_read();
	case 0x4002: return joy_buttons();
	case 0x4800: ee_clock_in(0); return 0xFFFF;      /* a read of the clock line */
	case 0x5000: ee_select(); return 0xFFFF;
	case 0xA148: case 0xA14C: case 0xA150: return 0;
	case 0xA14A: { s16 l, r; cd_sample(&l, &r); return (u16)l; }
	case 0xA14E: { s16 l, r; cd_sample(&l, &r); return (u16)r; }
	case 0xA152: return 0;
	case 0x0032: return 0x0100;                      /* the serial port is free */
	}
	return jer[a >> 1];
}
/* a timer as the clock of a program: how far it is is counted only when it moved */
u32 jerry_clock(void) {
	static int left, by; static u32 is; const int d = timer_reg[2] + 1; if (!timer_period[1]) return jer[0x3E >> 1];
	if (timer_left[1] != left || d != by) { left = timer_left[1]; by = d; is = ((u32)left / d & 0xFFFF) << 16; }
	return is | jer[0x3E >> 1];
}
static void jerry_write(u32 a, u32 v, int who) {
	if (a >= 0xB000 && a < 0xD000) { if (who == CPU68) jag_tell(DSP); if (mem16(dsp.ram, a - 0xB000) == (v & 0xFFFF)) { dsp.idle = 0; return; } put16(dsp.ram, a - 0xB000, v); risc_code_changed(&dsp, a - 0xB000, 2); return; }
	if (a >= 0xD000 && a < 0xE000) return;
	if (a >= 0xA100 && a < 0xA120) {
		if (!(a & 2)) { dsp_high = v; if ((a & 0x1C) == 0x14 || (a & 0x1C) == 0) return; }
		u32 o = risc_reg_read(&dsp, a & 0x1C);
		risc_reg_write(&dsp, a & 0x1C, a & 2 ? ((a & 0x1C) == 0x14 || !(a & 0x1C) ? (u32)dsp_high << 16 : o & 0xFFFF0000) | v : (o & 0xFFFF) | v << 16, who == DSP);
		return;
	}
	switch (a) {
	case 0x0000: case 0x0002: timer_reg[a >> 1] = v; timer_set(0); return;
	case 0x0004: case 0x0006: timer_reg[a >> 1] = v; timer_set(1); return;
	case 0x0020: jerry_mask = v & 0x3F; jerry_pending &= ~(v >> 8); if (jerry_pending & jerry_mask) tom_irq(4); return;
	case 0x4000: joy = v; return;
	case 0x4800: ee_clock_in(v & 1); return;
	case 0x5000: ee_select(); return;
	case 0xA148: jer[0xA14A >> 1] = v; return;       /* the sound registers take a word at either half */
	case 0xA14C: jer[0xA14E >> 1] = v; return;
	case 0xA152: jer[a >> 1] = v; i2s_set(); return;
	case 0xA156: if (v & 1 && !(jer[0xA154 >> 1] & 1)) jag_sound_starts(); jer[0xA154 >> 1] = v; return;
	}
	jer[a >> 1] = v;
}

/* ---- everything */
/* a small module is there again and again behind its end: Flip Out looks there */
#define ROM_AT(a) ((a) - 0x800000 & (jag_rom_size >= 0x100000 && !(jag_rom_size & jag_rom_size - 1) ? jag_rom_size - 1 : ~0u))
u32 bus_r16(u32 a, int who) {
	a &= 0xFFFFFE;
	if (LIKELY(a < RAM_SIZE)) return mem16(jag_ram, a & 0x1FFFFE);
	if (a < 0xDFFF00) return a >= 0x800000 && ROM_AT(a) < jag_rom_size ? mem16(jag_rom, ROM_AT(a)) : 0xFFFF;
	if (a < 0xE00000) return cd_read(a & 0xFE);
	if (a >= 0xF10000) return a < 0xF20000 ? jerry_read(a & 0xFFFE, who) : 0xFFFF;
	return a >= 0xF00000 ? tom_read(a & 0x7FFE, who) : 0;
}
u32 bus_r8(u32 a, int who) {
	a &= 0xFFFFFF;
	if (LIKELY(a < RAM_SIZE)) return jag_ram[a ^ 1];
	u32 v = bus_r16(a, who); return a & 1 ? v & 255 : v >> 8;
}
u32 bus_r32(u32 a, int who) {
	a &= 0xFFFFFE;
	if (LIKELY(a < RAM_SIZE)) return a & 2 ? mem16(jag_ram, a & 0x1FFFFE) << 16 | mem16(jag_ram, (a + 2) & 0x1FFFFE) : mem32(jag_ram, a & 0x1FFFFC);
	if (a >= 0xF00000 && !(a & 2)) {
		u32 b = a & 0xFFFF;
		if (a < 0xF10000) {
			b &= 0x7FFF;
			if (b >= 0x3000 && b < 0x4000) return mem32(gpu.ram, b & 0xFFC);
			if (b >= 0x2100 && b < 0x2120) return risc_reg_read(&gpu, b & 0x1C);
			if (b >= 0x800 && b < 0x2000) { b = (b & 0x7FF) >> 1; const u32 h = op_line_read(b); return h << 16 | op_line_read(b + 1); }
		} else {
			if (b >= 0xB000 && b < 0xD000) return mem32(dsp.ram, b - 0xB000 & ~3);
			if (b >= 0xA100 && b < 0xA120) return risc_reg_read(&dsp, b & 0x1C);
		}
	}
	u32 h = bus_r16(a, who); return h << 16 | bus_r16(a + 2, who);
}
void bus_w16(u32 a, u32 v, int who) {
	a &= 0xFFFFFE; v &= 0xFFFF;
	if (LIKELY(a < RAM_SIZE)) { a &= 0x1FFFFE; put16(jag_ram, a, v); cpu_code_changed(a, 2); return; }
	if (a < 0xDFFF00) return;
	if (a < 0xE00000) { cd_write(a & 0xFE, v); return; }
	if (a >= 0xF10000) { if (a < 0xF20000) jerry_write(a & 0xFFFE, v, who); return; }
	if (a >= 0xF00000) tom_write(a & 0x7FFE, v, who);
}
void bus_w8(u32 a, u32 v, int who) {
	a &= 0xFFFFFF; v &= 255;
	if (LIKELY(a < RAM_SIZE)) { a &= 0x1FFFFF; jag_ram[a ^ 1] = v; cpu_code_changed(a, 1); return; }
	if (a == 0xF10020) { jerry_pending &= ~v; return; }
	if (a == 0xF10021) { jerry_mask = v & 0x3F; if (jerry_pending & jerry_mask) tom_irq(4); return; }
	if (a == 0xF000E0) { tom_pending &= ~v; tom_seen &= ~v; irq_look(); return; }
	if (a == 0xF000E1) { tom[0x70] = v & 31; irq_look(); return; }
	if (a == 0xF14001) { joy = (joy & 0xFF00) | v; return; }
	if (a == 0xF14000) { joy = (joy & 0xFF) | v << 8; return; }
	if (a == 0xF14801) { ee_clock_in(v & 1); return; }
	u32 o = a >= 0xF00000 ? a >= 0xF10000 ? a < 0xF1A000 ? jer[(a & 0xFFFF) >> 1] : jerry_read(a & 0xFFFE, who) : tom_read(a & 0x7FFE, who) : bus_r16(a, who);
	bus_w16(a, a & 1 ? (o & 0xFF00) | v : (o & 0xFF) | v << 8, who);
}
void bus_w32(u32 a, u32 v, int who) {
	a &= 0xFFFFFE;
	if (LIKELY(a < RAM_SIZE)) {
		a &= 0x1FFFFE;
		if (a & 2) { put16(jag_ram, a, v >> 16); put16(jag_ram, (a + 2) & 0x1FFFFE, v); } else put32(jag_ram, a, v);
		cpu_code_changed(a, 4); return;
	}
	if (a >= 0xF00000 && !(a & 2)) {
		u32 b = a & 0xFFFF;
		if (a < 0xF10000) {
			b &= 0x7FFF;
			if (b >= 0x3000 && b < 0x4000) { if (mem32(gpu.ram, b & 0xFFC) == v) { gpu.idle = 0; return; } put32(gpu.ram, b & 0xFFC, v); risc_code_changed(&gpu, b & 0xFFC, 4); return; }       /* the same program once more: nothing to translate */
			if (b >= 0x2100 && b < 0x2120) { risc_reg_write(&gpu, b & 0x1C, v, who == GPU); return; }
			if (b >= 0x800 && b < 0x2000) { const int side = b >> 11; b = (b & 0x7FF) >> 1; op_line_write(b, v >> 16, side); op_line_write(b + 1, v & 0xFFFF, side); return; }
			if (b >= 0x2200 && b < 0x22A0) {
				int half = who & 16; who &= 15;          /* only the first word of a long so far */
				b &= 0xFF; blreg[BL(b >> 2)] = v;
				/* other names for parts of the colours and depths */
				if (b >= 0x7C && b < 0x8C) {             /* intensity 0..3: whole part and fraction, the pixel at the right first */
					int k = (b - 0x7C) >> 2, w = k < 2; u32 *p = &blreg[(0x68 >> 2) + w], *q = &blreg[(0x40 >> 2) + w];
					int s = k & 1 ? 16 : 0;
					*p = (*p & ~(0xFFu << s)) | (v >> 16 & 0xFF) << s; *q = (*q & ~(0xFFFFu << s)) | (v & 0xFFFF) << s;
				} else if (b >= 0x8C && b < 0x9C) {      /* depth 0..3 */
					int k = (b - 0x8C) >> 2, w = k < 2; u32 *p = &blreg[(0x58 >> 2) + w], *q = &blreg[(0x60 >> 2) + w];
					int s = k & 1 ? 16 : 0;
					*p = (*p & ~(0xFFFFu << s)) | (v >> 16) << s; *q = (*q & ~(0xFFFFu << s)) | (v & 0xFFFF) << s;
				} else if (b == 0x38 && !half) {
					if (who == CPU68) { const u32 to = blreg[v & 0x800 ? 0x24 >> 2 : 0] & 0xFF8000; if (to == 0xF00000 || to == 0xF08000) jag_meet(GPU); else if (to == 0xF18000) jag_meet(DSP); }      /* a program for it: the one before may have said that it is done, but not have stopped yet */
					u32 t = now(); if (blit_line == jag_lines && blit_until > t) t = blit_until;
					blit(v);
					blit_until = t + blit_cost; blit_line = jag_lines;
				}
				return;
			}
		} else {
			if (b >= 0xB000 && b < 0xD000) { if (mem32(dsp.ram, b - 0xB000 & ~3) == v) { dsp.idle = 0; return; } put32(dsp.ram, b - 0xB000 & ~3, v); risc_code_changed(&dsp, b - 0xB000 & ~3, 4); return; }
			if (b >= 0xA100 && b < 0xA120) { risc_reg_write(&dsp, b & 0x1C, v, who == DSP); return; }
		}
	}
	bus_w16(a, v >> 16, who); bus_w16(a + 2, v, who);
}

/* The wave table of JERRY: eight waves of 128 longs. Only their description is known here, not the ROM: triangle, sine, sine that
 * swells, sine with its 12th harmonic, a falling chirp, triangle with noise, a spike, noise. */
static int isin(int x) {                     /* 1/128 of a circle, 32767 is 1 */
	x &= 127; int s = x & 64 ? -1 : 1; x &= 63; if (x > 32) x = 64 - x;
	float a = x * 3.14159265f / 64, b = a * a;
	return s * (int)(32767 * a * (1 - b / 6 * (1 - b / 20 * (1 - b / 42))));
}
static void waves(void) {
	u32 seed = 1;
	for (int w = 0; w < 8; w++) for (int i = 0; i < 128; i++) {
		int tri = i < 32 ? i * 1023 : i < 96 ? (64 - i) * 1023 : (i - 128) * 1023, v;
		seed = seed * 1103515245 + 12345; int noise = (s16)(seed >> 12);
		switch (w) {
		case 0: v = tri; break;
		case 1: v = isin(i); break;
		case 2: v = isin(i * 8) * isin(i / 2) >> 15; break;
		case 3: v = (isin(i) * 3 + isin(i * 12)) / 4; break;
		case 4: v = isin(i * i / 16); break;
		case 5: v = tri / 2 + noise / 4; break;
		case 6: v = i == 64 ? 32767 : 0; break;
		default: v = noise;
		}
		u32 a = (0xD000 + w * 512 + i * 4) >> 1; jer[a] = v < 0 ? 0xFFFF : 0; jer[a + 1] = v;
	}
}
void bus_reset(void) {
	static const u16 start[][2] = { { 0x00, 0x1861 }, { 0x02, 0x35CC }, { 0x28, 0x06C1 }, { 0x2E, 844 }, { 0x30, 1713 }, { 0x32, 125 }, { 0x34, 1741 }, { 0x36, 51 }, { 0x38, 203 }, { 0x3A, 203 },
		{ 0x3C, 1665 }, { 0x3E, 523 }, { 0x40, 500 }, { 0x42, 24 }, { 0x44, 513 }, { 0x46, 38 }, { 0x48, 518 }, { 0x4A, 6 }, { 0x4C, 511 }, { 0x4E, 519 }, { 0x54, 784 } };
	if (pal_found) jag_pal = pal_found = 0;
	memset(tom, 0, sizeof tom); memset(jer, 0, sizeof jer); memset(blreg, 0, sizeof blreg);
	for (unsigned i = 0; i < sizeof start / sizeof *start; i++) tom[start[i][0] >> 1] = start[i][1];
	if (jag_pal) pal_picture();
	tom_pending = tom_seen = jerry_pending = jerry_mask = 0; memset(timer_reg, 0, sizeof timer_reg); memset(timer_period, 0, sizeof timer_period);
	blreg[0x1A] = blreg[0x1B] = 0x7FFF7FFF;      /* the pattern is not empty after the start: a Pong sets half of it and sees its bats. What stands there exactly is a guess */
	joy = 0; ee_select(); waves(); blit_until = blit_line = 0; gpu_high = dsp_high = 0; memset(timer_left, 0, sizeof timer_left);
	jer[0xA152 >> 1] = 0x13; i2s_set();
}
void bus_state(int load) {
	KEEP(tom); KEEP(jer); KEEP(tom_pending); KEEP(tom_seen); KEEP(jerry_pending); KEEP(jerry_mask); KEEP(i2s_period); KEEP(timer_period); KEEP(timer_left); KEEP(timer_reg);
	KEEP(blit_until); KEEP(blit_line); KEEP(gpu_high); KEEP(dsp_high); KEEP(ee); KEEP(joy); KEEP(pal_found);
}
