/* The machine around the chips: memory, controllers, cartridge, the time. (c) 2026 Pascal Papara, GPL v2 or later */
#include <stdlib.h>
#include <string.h>
#include "md.h"
#include "state.h"
#ifdef M68K_JIT
#include "m68kjit.h"
#endif
struct Md md; u8 md_memory[MEMORY] __attribute__((aligned(4096)));
void sound_finish(int count);
static struct { u8 data[3], ctrl[3], phase[3]; int time[3]; u8 bank[8]; } io;
static int samples;
static s64 frames_done;

static int in_z80;
int md_now(void) { return in_z80 ? md.z80_at - z80.left * 15 / 7 : md.line_start + m68k_done(&cpu_main); }      /* of the processor that is running */
int sound_now(void) {
	static int of, for_; static u32 k; int all = md.cycles * vdp.total; if (of != samples || for_ != all) { of = samples; for_ = all; k = (u32)(((u64)samples << 32) / all) + 1; }
	int t = md_now(), n = t < 0 ? 0 : (int)((u64)(u32)t * k >> 32); return n < 0 ? 0 : n > samples ? samples : n;
}
/* ---- controllers with three or six buttons */
static u32 pad_read(int n) {
	if (n == 2) return 0x7F;
	u32 p = ~md.pad[n], th = (io.data[n] | ~io.ctrl[n]) & 0x40, v; int k = io.phase[n];
	if (!md.six || k < 5) v = th ? (p & 0x3F) : (p & 3) | (p >> 2 & 0x30);
	else if (k == 5) v = p >> 2 & 0x30;
	else if (k == 6) v = (p & 0x30) | (p >> 8 & 15);
	else v = (p >> 2 & 0x30) | 15;
	return (v | th) & ~io.ctrl[n] & 0x7F | (io.data[n] & (io.ctrl[n] | 0x80));
}
static void pad_write(int n, u32 v) {
	if (n < 2 && ((v ^ io.data[n]) & 0x40)) {
		int now = md_now() + md.frame * md.cycles * vdp.total; if (now - io.time[n] > 11500) io.phase[n] = 0;
		io.time[n] = now; if (io.phase[n] < 8) io.phase[n]++;
	}
	io.data[n] = v;
}
static u32 io_read(u32 a) {
	switch (a >> 1 & 15) {
	case 0: return (md.overseas ? 0x80 : 0) | (md.pal ? 0x40 : 0) | (md.kind & MD_CD ? 0 : 0x20);
	case 1: case 2: case 3: return pad_read((a >> 1 & 15) - 1);
	case 4: case 5: case 6: return io.ctrl[(a >> 1 & 15) - 4];
	case 7: case 10: case 13: return 0xFF;
	}
	return 0;
}
static void io_write(u32 a, u32 v) {
	int r = a >> 1 & 15;
	if (r >= 1 && r < 4) pad_write(r - 1, v & 255); else if (r >= 4 && r < 7) io.ctrl[r - 4] = v;
}
/* ---- the Z80 and its memory */
void md_sync_z80(void) {
	int now = md_now(), n = (now - md.z80_at) * 7; if (n < 105) return;
	n /= 15; md.z80_at += n * 15 / 7;
	if (md.z80_bus || md.z80_reset) return;
	in_z80 = 1; z80_run(n); in_z80 = 0;
}
static u32 md_read8(u32 a); static void md_write8(u32 a, u32 v);
u32 z80_read(u32 a) {
	if (a >= 0x8000) { a = md.z80_bank | (a & 0x7FFF); z80.left -= 3; m68k_take(&cpu_main, 8); z80.quiet = 0; return a >= 0xE00000 && a < 0xE00000 ? 0xFF : m68k_read8(&cpu_main, a); }
	if (a < 0x6000) { u32 v = fm_read(); z80.quiet = fm_quiet(); return v; }
	z80.quiet = 0; if ((a & 0xFF00) == 0x7F00) { u32 v = vdp_read(a & 0x1E); return a & 1 ? v & 255 : v >> 8; }
	return 0xFF;
}
void z80_write(u32 a, u32 v) {
	if (a >= 0x8000) { a = md.z80_bank | (a & 0x7FFF); z80.left -= 3; m68k_write8(&cpu_main, a, v); return; }
	if (a < 0x6000) { fm_write(a & 3, v); return; }
	if ((a & 0xFF00) == 0x6000) { md.z80_bank = (md.z80_bank >> 1 & 0x7F8000) | (v & 1) << 23; return; }
	if ((a & 0xFF00) == 0x7F00) { if ((a & 0x1C) == 0x10) psg_write(v); else vdp_write(a & 0x1E, v | v << 8); }
}
/* ---- cartridge */
/* A small memory on two wires (24C02 to 24C16), as in some sports games: bit 0 at 200000 is the clock, bit 0 at 200001 the data.
 * Two changes of the data while the clock is up are start and stop, everything else goes bit by bit, the ninth is the answer */
static struct { u8 scl, sda, out, bits, in, step; u16 at; } wire;      /* step: 0 nothing, 1 which one, 2 where, 3 write, 4 read */
static void wires(int scl, int sda) {
	if (scl && wire.scl) { if (wire.sda && !sda) { wire.step = 1; wire.bits = 0; wire.out = 1; } else if (!wire.sda && sda) { wire.step = 0; wire.out = 1; } }
	else if (scl && wire.step) { if (wire.bits < 8 && wire.step != 4) wire.in = wire.in << 1 | sda; if (wire.bits == 8 && wire.step == 4 && sda) wire.step = 0; wire.bits++; }      /* up: a bit is taken */
	else if (!scl && wire.scl && wire.step) {          /* down: the next one is put there */
		if (wire.bits == 9) wire.bits = 0;
		if (wire.step == 4) { if (wire.bits < 8) wire.out = md.sram[wire.at] >> (7 - wire.bits) & 1; else { wire.out = 1; wire.at = (wire.at & 0x700) | (wire.at + 1 & 255); } }
		else if (wire.bits < 8) { wire.out = 1; if (!wire.bits && wire.step == 5) { wire.step = 4; wire.out = md.sram[wire.at] >> 7; } }
		else {
			wire.out = 0;
			if (wire.step == 1) { if (wire.in >> 4 != 10) { wire.step = 0; wire.out = 1; } else { wire.at = (wire.in & 14) << 7 | (wire.at & 255); wire.step = wire.in & 1 ? 5 : 2; } }
			else if (wire.step == 2) { wire.at = (wire.at & 0x700) | wire.in; wire.step = 3; }
			else if (wire.step == 3) { if (md.sram[wire.at] != wire.in) { md.sram[wire.at] = wire.in; md.sram_dirty = 1; } wire.at = (wire.at & 0x7F8) | (wire.at + 1 & 7); }
		}
	}
	wire.scl = scl; wire.sda = sda;
}
static void map_rom(void) {
	int pages = md.kind & MD_CD ? 0 : 64;
	for (int i = 0; i < pages; i++) {
		u32 at = md.rom_size > 0x400000 ? (u32)io.bank[i >> 3] << 19 | (i & 7) << 16 : (u32)i << 16;
		int sram = md.sram && md.sram_on && (u32)i >= md.sram_start >> 16 && (u32)i <= md.sram_end >> 16;
		if (md.eeprom && i == 0x20) sram = 1;
		m68k_map(&cpu_main, i, i, at < md.rom_size && !sram ? md.rom + at : NULL, 1); m68k_map(&cpu_main, i, i, NULL, 2);
	}
	if (md.kind & MD_32X) mars_vectors();
}
static u32 cart_read(u32 a) {                     /* a byte where no page is mapped */
	if (md.eeprom) return (a & ~1) == 0x200000 ? a & 1 ? wire.out & wire.sda : wire.scl : a < md.rom_size ? md.rom[a ^ 1] : 0xFF;
	if (md.sram && a >= md.sram_start && a <= md.sram_end && (md.sram_on || md.rom_size <= md.sram_start)) return md.sram[a - md.sram_start];
	return a < md.rom_size ? md.rom[a ^ 1] : 0xFF;
}
static u32 md_read16(u32 a) {
	switch (a >> 20) {
	case 0xA:
		if (a < 0xA10000) { u32 v; md_sync_z80(); if (!md.z80_bus) return 0xFFFF; if ((a & 0xFFFF) < 0x4000) v = z80_ram[a & 0x1FFF]; else v = z80_read(a & 0x7FFF); return v << 8 | v; }
		if (a < 0xA11000) { u32 v = io_read(a); return v << 8 | v; }
		if ((a & 0xFFFF00) == 0xA11100) return (md.z80_bus && !md.z80_reset ? 0 : 0x100) | 0x4EFF & 0xFEFF;
		if (a >= 0xA12000 && a < 0xA13000 && md.kind & MD_CD) return cd_main_read(a) << 8 | cd_main_read(a + 1);
		if (a >= 0xA15000 && a < 0xA15400 && md.kind & MD_32X || (a & 0xFFFFFC) == 0xA130EC) return mars_main_read(a, 2);
		return 0xFFFF;
	case 0xC: case 0xD: if ((a & 0xE700E0) == 0xC00000) { u32 k = a & 0x1C; if (k == 4 || k == 8) {} return vdp_read(a); } return 0xFFFF;
	}
	if (md.kind & MD_CD && a < 0x800000) return cd_main_read(a) << 8 | cd_main_read(a + 1);
	if (md.kind & MD_32X && a >= 0x840000 && a < 0xA00000) return mars_main_read(a, 2);
	if (a < 0x400000) return cart_read(a) << 8 | cart_read(a + 1);
	return 0xFFFF;
}
static u32 md_read8(u32 a) {
	if (a < 0x400000 && !(md.kind & MD_CD)) return cart_read(a);
	if (a >= 0xA00000 && a < 0xA10000) { md_sync_z80(); if (!md.z80_bus) return 0xFF; return (a & 0xFFFF) < 0x4000 ? z80_ram[a & 0x1FFF] : z80_read(a & 0x7FFF); }
	if (md.kind & MD_CD && ((a >= 0xA12000 && a < 0xA13000) || a < 0x800000)) return cd_main_read(a);
	if (md.kind & MD_32X && ((a >= 0xA15000 && a < 0xA15400) || (a >= 0x840000 && a < 0xA00000))) return mars_main_read(a, 1);
	u32 v = md_read16(a & ~1); return a & 1 ? v & 255 : v >> 8;
}
static void md_write8(u32 a, u32 v) {
	switch (a >> 20) {
	case 0xA:
		if (a < 0xA10000) { md_sync_z80(); if (!md.z80_bus) return; if ((a & 0xFFFF) < 0x4000) z80_ram[a & 0x1FFF] = v; else z80_write(a & 0x7FFF, v); return; }
		if (a < 0xA11000) { if (a & 1) io_write(a, v); return; }
		if ((a & 0xFFFFFF) == 0xA11100) { md_sync_z80(); md.z80_bus = v & 1; return; }
		if ((a & 0xFFFFFF) == 0xA11200) { md_sync_z80(); int r = !(v & 1); if (r && !md.z80_reset) { z80_reset(); fm_reset(); } md.z80_reset = r; return; }
		if (a >= 0xA12000 && a < 0xA13000 && md.kind & MD_CD) { cd_main_write(a, v, 1); return; }
		if (a >= 0xA15000 && a < 0xA15400) { mars_main_write(a, v, 1); return; }
		if (a >= 0xA130F0 && a < 0xA13100) {
			if (a == 0xA130F1) { md.sram_on = v & 1; if (md.sram) map_rom(); }
			else if (a & 1 && md.rom_size > 0x400000) { io.bank[(a & 15) >> 1] = v & 63; map_rom(); }
		}
		return;
	case 0xC: case 0xD: if ((a & 0xE700E0) == 0xC00000) { if ((a & 0x1C) == 0x10) { if (a & 1) psg_write(v); } else vdp_write(a & 0x1E, v | v << 8); } return;
	}
	if (md.kind & MD_CD && a < 0x800000) { cd_main_write(a, v, 1); return; }
	if (md.kind & MD_32X && (a >= 0x840000 && a < 0xA00000 || a < 0x400000 && mars_main_write(a, v, 1))) { if (a >= 0x840000) mars_main_write(a, v, 1); return; }
	if (md.eeprom) { if ((a & ~1) == 0x200000) { if (a & 1) wires(wire.scl, v & 1); else wires(v & 1, wire.sda); } return; }
	if (md.sram && a >= md.sram_start && a <= md.sram_end) { if (md.sram[a - md.sram_start] != (u8)v) { md.sram[a - md.sram_start] = v; md.sram_dirty = 1; } }
}
static void md_write16(u32 a, u32 v) {
	if ((a & 0xE700E0) == 0xC00000) { vdp_write(a, v); return; }
	if (a >= 0xA10000 && a < 0xA11000) { md_write8(a | 1, v & 255); return; }
	if (a >= 0xA11100 && a < 0xA11300 || a >= 0xA00000 && a < 0xA10000) { md_write8(a, v >> 8); return; }
	if (a >= 0xA15000 && a < 0xA15400 || (md.kind & MD_32X && a >= 0x840000 && a < 0xA00000)) { mars_main_write(a, v, 2); return; }
	if (md.kind & MD_CD && ((a >= 0xA12000 && a < 0xA13000) || a < 0x800000)) { cd_main_write(a, v, 2); return; }
	md_write8(a, v >> 8); md_write8(a + 1, v & 255);
}
u16 vdp_dma_word(u32 a) { return md_read16(a); }

/* ---- the time */
static int over;                                 /* cycles the last line was too long */
void md_frame(void) {
	samples = md.pal ? (sound_step == 2 ? 528 : 1056) : (sound_step == 2 ? 444 : 888);
	vdp.total = md.pal ? 313 : 262; md.cycles = 488;
	sound_begin(samples); md.line_start = 0; md.z80_at -= md.cycles * vdp.total; if (md.z80_at < -2000) md.z80_at = 0;
	vdp.busy_until = 0; vdp_begin();
	int hint = vdp.reg[10];
	for (int line = 0; line < vdp.total; line++) {
		vdp.line = line; md.line = line;
#ifdef M68K_JIT
		m68k_time++;
#endif
		if (line < vdp.lines) {
			vdp_render(line);
			if (--hint < 0) { hint = vdp.reg[10]; vdp.hint_pending = 1; vdp_irq(); }
		} else if (line == vdp.lines) {
			vdp.status |= 8; if (--hint < 0) { vdp.hint_pending = 1; vdp_irq(); }
			if (md.kind & MD_32X) mars_vblank(1);
			/* who has waited for the picture's end goes on now, and is interrupted right after: one by one here, a whole translated block would
			 * bring a program much further than it ever gets */
			over += cpu_main.hle ? m68k_run(&cpu_main, 100) : m68k_interpret(&cpu_main, 100); vdp.status |= 0x80; if (!mars_late()) { vdp.vint_pending = 1; vdp_irq(); } over -= 0;
			md.line_start += 0; md_sync_z80(); z80.irq = 1;
			int n = 388 - (over - 100); md.line_start += over; over = 0; if (n > 0) { int d = m68k_run(&cpu_main, n); over = d - n; md.line_start += n; } else { over = -n; md.line_start = (line + 1) * md.cycles; }
			if (md.kind & MD_CD) cd_line(md.cycles);
			if (md.kind & MD_32X) mars_line(line);
			md_sync_z80(); z80.irq = 0; continue;
		} else if (line == vdp.total - 1) { vdp.status &= ~8; hint = vdp.reg[10]; if (md.kind & MD_32X) mars_vblank(0); }
		else hint = vdp.reg[10];
		int n = md.cycles - over; if (n > 0) over = m68k_run(&cpu_main, n) - n; else over = -n;
		md.line_start += md.cycles;
		if (md.kind & MD_CD) cd_line(md.cycles);
		if (md.kind & MD_32X) { if (line == vdp.total - 1) md_sync_z80(); mars_line(line); }      /* the 32X begins its next picture there: who asks it after that with the old time is a whole picture ahead (T-Mek) */
		md_sync_z80();
	}
	sound_finish(samples); md.frame++;
}
void md_reset(void) {
	memset(&io, 0, sizeof io); io.data[0] = io.data[1] = 0x40;
	for (int i = 0; i < 8; i++) io.bank[i] = i;
	md.z80_bus = 0; md.z80_reset = 1; md.z80_bank = 0; md.line_start = md.frame = md.z80_at = 0;
	z80_reset(); vdp_reset(); fm_reset(); psg_reset(); memset(z80_ram, 0, sizeof z80_ram); memset(md_ram, 0, 0x10000); m68k_touch(md_ram, 0x10000);
	md.sram_on = md.sram && md.rom_size <= md.sram_start;
	if (md.kind & MD_CD) cd_reset(); else map_rom();
	if (md.kind & MD_32X) mars_reset();
	m68k_reset(&cpu_main);
}
static void region(void) {                       /* what the cartridge wants: the console obeys */
	char s[17]; for (int i = 0; i < 16; i++) s[i] = md.rom[(0x1F0 + i) ^ 1]; s[16] = 0;
	int j = 0, u = 0, e = 0;
	if (!strncmp(s, "EUROPE", 6)) e = 1;
	else for (int i = 0; i < 4; i++) { if (s[i] == 'J') j = 1; if (s[i] == 'U') u = 1; if (s[i] == 'E') e = 1; }
	if (!j && !u && !e && ((s[0] >= '0' && s[0] <= '9') || (s[0] >= 'A' && s[0] <= 'F'))) { int v = s[0] <= '9' ? s[0] - '0' : s[0] - 'A' + 10; j = v & 1; u = v >> 2 & 1; e = v >> 3 & 1; }
	md.pal = !u && !j && e; md.overseas = u || e || !j;
}
int md_start(u8 *rom, u32 size, int kind) {
	md.rom = rom; md.rom_size = size; md.kind = kind;
	m68k_init(&cpu_main);
#ifdef M68K_JIT
	m68k_moving = size > 0x400000;
#endif
	cpu_main.Read_Byte = md_read8; cpu_main.Read_Word = md_read16; cpu_main.Write_Byte = md_write8; cpu_main.Write_Word = md_write16;
	cpu_main.Interrupt_CallBack = vdp_ack;
	for (int i = 0xE0; i < 0x100; i++) m68k_map(&cpu_main, i, i, md_ram, 3);
	free(md.sram); md.sram = NULL; md.sram_dirty = md.eeprom = 0; memset(&wire, 0, sizeof wire); wire.out = 1;
	if (rom) {
		if (size < 0x200) return -1;
		region();
		if (rom[0x1B0 ^ 1] == 'R' && rom[0x1B1 ^ 1] == 'A') {
			md.sram_start = rom32(rom, 0x1B4) & 0xFFFFFF; md.sram_end = (rom32(rom, 0x1B8) & 0xFFFFFF) | 1;
			if (rom[0x1B2 ^ 1] == 0xE8 && md.sram_start == 0x200000 && md.sram_end == 0x200001) { md.eeprom = 1; md.sram_end = 0x2007FF; }
			if (md.sram_end > md.sram_start && md.sram_end - md.sram_start < 0x20000) { md.sram = malloc(md.sram_end - md.sram_start + 1); memset(md.sram, 0xFF, md.sram_end - md.sram_start + 1); }
		}
	}
	if (kind & MD_CD && cd_init()) return -2;
	if (kind & MD_32X && mars_init()) return -3;
	md_reset(); return 0;
}
/* ---- saved states */
static void cpu_state(State *s, c68k_struc *c) {
	u32 pc = m68k_pc(c), status = c->Status & ~C68K_RUNNING; state(s, c, 16 * 4 + 8 * 4); STATE(s, pc); STATE(s, status); STATE(s, c->IRQLine);
	if (s->mode == STATE_LOAD) { c->Status = status; c->nap = 0; c->before = c->CycleToDo = c->CycleIO = c->CycleSup = 0; m68k_set_pc(c, pc); }
}
void md_state(State *s) {
	int load = s->mode == STATE_LOAD; state(s, md_memory, md.kind & MD_CD ? MEMORY : 0x10000); if (md.sram) state(s, md.sram, md.sram_end - md.sram_start + 1); state(s, z80_ram, 0x2000);
	if (load) { m68k_touch(md_memory, MEMORY); md.sram_dirty = md.sram != NULL; }
	STATE(s, io); STATE(s, wire); STATE(s, over); STATE(s, md.sram_on); STATE(s, md.frame); STATE(s, md.line); STATE(s, md.line_start); STATE(s, md.cycles); STATE(s, md.z80_bus); STATE(s, md.z80_reset); STATE(s, md.z80_at); STATE(s, md.z80_bank);
	STATE(s, z80); vdp_state(s); fm_state(s); psg_state(s);
	if (!(md.kind & MD_CD) && load) map_rom();
	if (md.kind & MD_CD) cd_state(s);
	if (md.kind & MD_32X) mars_state(s);
	cpu_state(s, &cpu_main); if (md.kind & MD_CD) cpu_state(s, &cpu_sub);
}
