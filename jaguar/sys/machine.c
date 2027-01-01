/* The machine: who runs when, sound, loading of modules and programs. GPL v3 or later. */
#include "jag.h"
#include <stdlib.h>
#include <malloc.h>
#include <strings.h>
#include <stddef.h>

int jag_vc, jag_line; u32 jag_frames, run_address;
s16 sound_ring[SOUND_RING * 2]; volatile u32 sound_w;
int turn_end; static int turn;               /* who runs, and when its slice ends */

static u8 boot_code[640]; static u32 boot_size;
#define BOOT_LIST 0x37000
static int boot_waits;                   /* the 68000 stands still until the GPU has let it go */
int jag_booted;                          /* it began in the boot sector: such programs look at what is left of their object */
static u32 stage;                        /* where a module of 42Bastian's kind starts the GPU */
static int cpu_pos, gpu_pos, dsp_pos, i2s_next;

u32 now(void) {
	int t = turn == CPU68 ? turn_end - cpu_left() * 2 : turn_end - (turn == GPU ? gpu.left : dsp.left);
	return t < 0 ? 0 : t >= LINE_CYCLES ? LINE_CYCLES - 1 : t;
}
void jag_sound_starts(void) { i2s_next = now() + i2s_period; }      /* the first interrupt comes a whole sample later: Fight for Life gets ready meanwhile */
void jag_dsp_starts(void) { const int t = now() + 400; if (i2s_next < t) i2s_next = t; }          /* nor does one come while a program is getting ready, where only chance kept it away */
void jag_sync(int who) { if (turn == CPU68 && cpu_running()) cpu_break(); }

static void dsp_to(int end) {
	turn = DSP;
	while (dsp_pos < end) {
		int next = end, k;
		if (i2s_next < next) next = i2s_next;
		for (k = 0; k < 2; k++) if (timer_period[k] && dsp_pos + timer_left[k] < next) next = dsp_pos + timer_left[k];
		if (next < dsp_pos) next = dsp_pos;
		int n = next - dsp_pos;
		if (RUNS(&dsp)) { turn_end = next; if (dsp.idle && dsp.ctrl & 0x1F7C0) dsp.idle = 0; risc_run(&dsp, n); }
		dsp_pos = next;
		if (i2s_next <= next) {
			i2s_next += i2s_period; if (cd_inside) cd_tick();
			u32 w = sound_w & (SOUND_RING - 1);
			sound_ring[w * 2] = jer[0xA14A >> 1]; sound_ring[w * 2 + 1] = jer[0xA14E >> 1]; sound_w++;
			if (jer[0xA154 >> 1] & 1) { risc_irq(&dsp, 1); jerry_irq(5); }
		}
		for (k = 0; k < 2; k++) if (timer_period[k]) {
			timer_left[k] -= n;
			if (timer_left[k] <= 0) { timer_left[k] += timer_period[k]; if (timer_left[k] <= 0) timer_left[k] = timer_period[k]; risc_irq(&dsp, 2 + k); jerry_irq(2 + k); }
		}
	}
}
static void gpu_to(int end) {
	turn = GPU; turn_end = end;
	if (gpu_pos < end) { risc_run(&gpu, end - gpu_pos); gpu_pos = end; }
}
/* the 68000 looks at the memory of one of the two: let that one catch up first, it may be about to answer */
void jag_meet(int who) {
	if (turn != CPU68 || !cpu_running()) return;
	int t = now(), e = turn_end;
	if (who == DSP) { if (!RUNS(&dsp) || dsp_pos + 50 > t) return; dsp_to(t); }
	else { if (!RUNS(&gpu) || gpu_pos + 50 > t) return; gpu_to(t); }
	turn = CPU68; turn_end = e;
}
/* the 68000 is about to write there: what ran before may have said that it is done, but not have stopped yet; and one that waits for a word
 * looks at it at once, so the 68000 must not run far ahead with what it has on its stack */
static int answer;
void jag_tell(int who) {
	if (turn != CPU68 || !cpu_running()) return;
	jag_meet(who);
	/* not into the middle of an interrupt routine of the DSP: it would put back what it has read before (Zoop! stays without music) */
	if (who == DSP && RUNS(&dsp) && IN_IRQ(&dsp)) {
		const int e = turn_end, t = now() + 200, to = t < LINE_CYCLES ? t : LINE_CYCLES;
		while (dsp_pos < to && RUNS(&dsp) && IN_IRQ(&dsp)) dsp_to(dsp_pos + 20 < to ? dsp_pos + 20 : to);
		turn = CPU68; turn_end = e;
	}
	if (RUNS(who == DSP ? &dsp : &gpu) && (who == DSP ? dsp.idle : gpu.idle)) { answer = 1; cpu_break(); }
}
int jag_vc_read;                         /* somebody has looked at the line counter */
u32 jag_lines;                           /* all of them, for the blitter */
static void line(void) {
	jag_lines++;
	cpu_pos -= LINE_CYCLES; if (cpu_pos < 0) cpu_pos = 0;
	gpu_pos = 0; dsp_pos = 0; i2s_next -= LINE_CYCLES; if (i2s_next < 0) i2s_next = 0;
	for (int turns = 0; cpu_pos < LINE_CYCLES; turns++) {
		if (boot_waits) {
			gpu_to(LINE_CYCLES); dsp_to(LINE_CYCLES); cpu_pos = LINE_CYCLES;
			if (!RUNS(&gpu) && mem32(gpu.ram, 0) == 0x03D0DEAD) boot_waits = 0;
			break;
		}
		int from = cpu_pos, want = (LINE_CYCLES - cpu_pos + 1) >> 1;
		turn = CPU68; turn_end = LINE_CYCLES; cpu_waited = jag_vc_read = 0;
		if (answer) { answer = 0; if (want > 30) { want = 30; turn_end = cpu_pos + 60; } }
		if (cd_inside) { u32 pc = cpu_get(16); if (pc - 0x3000 < 0x80 && cd_call(pc)) { cpu_pos += 200; continue; } }
		int ran = cpu_run(want);
		cpu_pos += ran * 2;
		if (cd_inside && cpu_waited && cpu_get(16) - 0x3000 < 0x80) { cpu_pos -= cpu_waited * 2; if (cpu_pos < from + 8) cpu_pos = from + 8; dsp_to(cpu_pos < LINE_CYCLES ? cpu_pos : LINE_CYCLES); gpu_to(cpu_pos < LINE_CYCLES ? cpu_pos : LINE_CYCLES); continue; }
		if (cpu_waited && jag_vc_read && cpu_pos - cpu_waited * 2 < LINE_CYCLES / 2) { cpu_pos = LINE_CYCLES / 2 + 8; gpu_to(cpu_pos); dsp_to(cpu_pos); continue; }      /* perhaps for the second half of a line */
		if (cpu_waited && RUNS(&gpu) && turns < 30) {
			/* it waits, most likely for the GPU: go on where that one stops or waits itself */
			int at = cpu_pos - cpu_waited * 2, start = gpu_pos; if (at < from) at = from;
			gpu_to(LINE_CYCLES);
			int stop = LINE_CYCLES - gpu.spare;
			if (gpu.spare > 20 && (stop - start > 40 || at - from > 100)) { gpu_pos = stop; cpu_pos = stop > at ? stop : at; }
		} else gpu_to(cpu_pos < LINE_CYCLES ? cpu_pos : LINE_CYCLES);
		dsp_to(cpu_pos < LINE_CYCLES ? cpu_pos : LINE_CYCLES);
	}
}
/* Programs in the boot block find the picture of the boot ROM still running: 320 x 240 points of 16 bits, at 100000 and 125800 in turn,
 * from a list at 37000. It is set up anew for each picture, as its interrupt did, as long as they leave the list alone. */
#define BOOT_SHOWN 0x3720C                  /* where the picture is that the boot ROM shows from the next frame on */
static void boot_picture(void) {
	u32 y = tom[0x46 >> 1], to = BOOT_LIST + 0x60, x = 0, at = mem32(jag_ram, BOOT_SHOWN) & 0x1FFFF8;
	for (u32 a = 0x4700; a < 0x4900; a += 2) if (mem16(jag_ram, a) == 0x4CFA && mem16(jag_ram, a + 2) == 11 && mem16(jag_ram, a + 8) == 0x48D1) {   /* a program has put its own object into the routine of the 68000 */
		u16 *o = (u16 *)(jag_ram + a + 14); put32(jag_ram, BOOT_LIST - 32, o[0] << 16 | o[1]); put32(jag_ram, BOOT_LIST, o[0] << 16 | o[1]); put32(jag_ram, BOOT_LIST + 4, o[2] << 16 | o[3]); put32(jag_ram, BOOT_LIST + 8, 1 << 15 | 5); put32(jag_ram, BOOT_LIST + 12, o[4] << 16 | o[5]);
		const u32 link = ((o[1] & 0x7FF) << 8 | o[2] >> 8) << 3; put32(jag_ram, link, 0); put32(jag_ram, link + 4, 4); return; }
	put32(jag_ram, BOOT_LIST - 32, at << 8);
	put32(jag_ram, BOOT_LIST, at >> 3 << 11 | to >> 11); put32(jag_ram, BOOT_LIST + 4, (u32)(BOOT_LIST + 32 >> 3) << 24 | y << 3);      /* programs look at either of these two */
	put32(jag_ram, BOOT_LIST + 32, at >> 3 << 11 | to >> 11); put32(jag_ram, BOOT_LIST + 36, (u32)(to >> 3) << 24 | 240 << 14 | y << 3);
	put32(jag_ram, BOOT_LIST + 40, 1 << 15 | 80 >> 4); put32(jag_ram, BOOT_LIST + 44, (80u & 15) << 28 | 80 << 18 | 1 << 15 | 4 << 12 | x);
	put32(jag_ram, to, 0); put32(jag_ram, to + 4, 4);
}
/* the object processor moves the address in the first object on with every line, and only the interrupt puts it back: programs wait for that */
static void boot_picture_runs(void) {
	u32 at = mem32(jag_ram, BOOT_SHOWN) & 0x1FFFF8, w = mem32(jag_ram, BOOT_LIST);
	if ((w ^ at << 8) >> 11 || mem32(jag_ram, BOOT_LIST + 4) >> 14 & 0x3FF) return;          /* a list of its own */
	w += 320 * 240 * 2 << 8; put32(jag_ram, BOOT_LIST, w); put32(jag_ram, BOOT_LIST - 32, w & ~0x7FFu);
}
static int first_line;                   /* a program does not begin with the picture but somewhere in it: some count on it, if only by luck */
void jag_frame(void) {
	if (boot_waits && mem32(jag_ram, 0x3721C) == jag_frames) put32(jag_ram, 0x3721C, jag_frames + 1);          /* the boot ROM counts its pictures there, until the program uses the place itself */
	if (boot_waits && tom[0x20 >> 1] == (BOOT_LIST & 0xFFFF) && tom[0x22 >> 1] == BOOT_LIST >> 16) boot_picture();
	for (jag_line = first_line, first_line = 0; jag_line < (jag_pal ? 312 : 262); jag_line++) {
		jag_vc = jag_line * 2;
		int vi = tom[0x4E >> 1];
		if (vi ? (vi | 1) == (jag_vc | 1) : !jag_vc && !(tom[0x3E >> 1] & 1)) tom_irq(0);      /* line 0 exists only in pictures of two halves */
		turn = GPU; turn_end = 0;
		op_line(jag_vc);
		if (boot_waits && jag_vc == (tom[0x46 >> 1] & ~1) && tom[0x20 >> 1] == (BOOT_LIST & 0xFFFF) && tom[0x22 >> 1] == BOOT_LIST >> 16) boot_picture_runs();
		line();
		if (cd_inside) cd_line();
		if (timer_period[2]) { timer_left[2] -= LINE_CYCLES; if (timer_left[2] <= 0) { timer_left[2] += timer_period[2]; if (timer_left[2] <= 0) timer_left[2] = timer_period[2]; tom_irq(3); } }
	}
	jag_frames++;
}

/* ---- memory and start */
int jag_init(void) {
	if (!jag_ram && !(jag_ram = memalign(4096, RAM_SIZE + 64))) return -1;
#ifdef JIT
	extern u8 gpu_ram[], dsp_ram[]; gpu.ram = gpu_ram; dsp.ram = dsp_ram;
#else
	gpu.ram = memalign(4096, 4096); dsp.ram = memalign(8192, 8192);
#endif
	gpu.base = 0xF03000; gpu.mask = 0xFFF; dsp.base = 0xF1B000; dsp.mask = 0x1FFF; dsp.dsp = 1;
	op_reset();
	return gpu.ram && dsp.ram ? 0 : -1;
}
static void risc_reset(Risc *p) {
	u8 *ram = p->ram; u32 base = p->base, mask = p->mask; int is = p->dsp;
	memset(p, 0, sizeof *p); p->ram = ram; p->base = base; p->mask = mask; p->dsp = is; p->fz = 1; p->pc = base; p->mod = 0xFFFFFFFF;
	memset(ram, 0, mask + 1); risc_code_changed(p, 0, mask + 1);
}
void vectors(void);
void jag_reset(void) {
	bus_reset(); op_reset(); risc_reset(&gpu); risc_reset(&dsp);
	cpu_reset(run_address, RAM_SIZE); cpu_pos = gpu_pos = dsp_pos = 0; i2s_next = 0; jag_vc = jag_line = 0; turn = turn_end = 0;
	jag_frames = 0; boot_waits = 0; jag_booted = !!stage; first_line = stage || cd_inside ? 0 : 40;
	if (stage) { for (u32 i = 0; i < boot_size; i++) gpu.ram[(0x5AC + i) ^ 1] = boot_code[i]; gpu.pc = stage; gpu.ctrl = 1; boot_waits = 1; for (int i = 0; i < 64; i++) gpu.r[i] = 0xF035A8;     /* some count down from what is there */
		 tom[0x20 >> 1] = BOOT_LIST & 0xFFFF; tom[0x22 >> 1] = BOOT_LIST >> 16;
		put32(jag_ram, BOOT_SHOWN, 0x100000); gpu.r[3] = gpu.r[4] = gpu.r[35] = gpu.r[36] = 0; gpu.r[22] = gpu.r[54] = 0x400; for (u32 i = 0; i < 64; i += 2) { const u32 v = boot_code[i] << 8 | boot_code[i + 1]; if ((v & 0xFC1F) == (24 << 10 | 22)) { gpu.r[22] = gpu.r[54] = 0x100000 >> (32 - (v >> 5 & 31)); break; } }      /* the picture's address, moved up by another amount in each version of the boot ROM */ gpu.r[11] = gpu.r[43] = 0xF03C00; gpu.r[13] = gpu.r[45] = 576; gpu.r[14] = gpu.r[46] = 0xF035A8 + boot_size;
		if (boot_size > 24 && mem32(gpu.ram, 0x5AC) == 0x62068E7C) { gpu.r[6] = 0xFFFF; gpu.r[9] = 64; gpu.r[17] = 0x8005; gpu.r[22] = 0xFF; put32(jag_ram, BOOT_SHOWN, 0x125800); } }      /* BootMona counts on more of them, and on the other of the two pictures */         /* what programs expect to be there */
}
void jag_no_module(void) { vectors(); jag_rom = NULL; jag_rom_size = 0; stage = 0; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void swap_words(u8 *p, u32 n) { a32 *w = (a32 *)p; for (n = (n + 3) >> 2; n--; w++) { u32 v = *w; *w = (v & 0xFF00FF) << 8 | (v >> 8 & 0xFF00FF); } }
static void put(u32 to, const u8 *from, u32 n) { for (u32 i = 0; i < n && to + i < RAM_SIZE; i++) jag_ram[(to + i) ^ 1] = from[i]; }
void vectors(void) {                     /* where nothing is set: go on */
	memset(jag_ram, 0, RAM_SIZE);
	for (u32 a = 0; a < 0x400; a += 4) put32(jag_ram, a, 0x400);
	put16(jag_ram, 0x400, 0x4E73);
	put32(jag_ram, 0x1F0004, 4); put32(jag_ram, 0x101004, 4);          /* on the real one there always is the end of some list; one program looks for it before it has its own */
	put32(jag_ram, 0x10, 0x402); put16(jag_ram, 0x402, 0x54AF); put16(jag_ram, 0x404, 2); put16(jag_ram, 0x406, 0x4E73);     /* illegal: skip it */
}

/* The beginning of a module: up to ten blocks of 65 bytes, code for the GPU signed with RSA (exponent 3). The boot ROM runs it at F035AC
 * before anything else. That of Atari only checks the module and is not needed here; but there are programs that fit into it completely.
 * The modulus is the public half of the key, after "budboot" (MIT). */
static const u32 modulus[17] = { 0x33100DF9, 0xDD17EE42, 0xB4E84EA6, 0x0A1540B4, 0xEA35D98A, 0xBE3045F9, 0x2279A3D5, 0xB71CE8E7, 0x0241FE75, 0x5B93F503, 0xB981805E, 0xC794C008, 0xF01DAFC5, 0xEA46ABA1, 0x961B10A2, 0xC50F79B7, 0x0000002F };
static void reduce(u32 *a) {
	for (int i = 16; i >= 0; i--) if (a[i] != modulus[i]) { if (a[i] < modulus[i]) return; break; }
	u64 b = 0; for (int i = 0; i < 17; i++) { b = (u64)a[i] - modulus[i] - b; a[i] = b; b = b >> 63; }
}
static void times(u32 *to, const u32 *x, const u32 *y) {
	u32 t[17] = { 0 };
	for (int i = 519; i >= 0; i--) {
		for (int k = 16; k; k--) t[k] = t[k] << 1 | t[k - 1] >> 31;
		t[0] <<= 1; reduce(t);
		if (y[i >> 5] >> (i & 31) & 1) { u64 c = 0; for (int k = 0; k < 17; k++) { c += (u64)t[k] + x[k]; t[k] = c; c >>= 32; } reduce(t); }
	}
	memcpy(to, t, sizeof t);
}
static void boot_block(const u8 *f) {
	int n = -f[0] & 255; u8 sum = 0; boot_size = 0;
	if (!n || n > 10) return;
	for (int i = 0; i < n; i++) {
		const u8 *c = f + 1 + 65 * i; u32 x[17] = { 0 }, m[17];
		for (int k = 0; k < 65; k++) x[k >> 2] |= (u32)c[k] << (k & 3) * 8;
		reduce(x); times(m, x, x); times(m, m, x);
		if (m[16] != 0x15) return;               /* not signed */
		if (!i && m[15] == 0x040506E9 && m[14] == 0xC1C4301A) return;      /* Atari's own */
		for (int k = 0; k < 64; k++) boot_code[boot_size++] = sum += m[k >> 2] >> (k & 3) * 8;
	}
	stage = 0xF035AC;
}
static int entry(u32 a, u32 size) { return a >= 0x800000 && a < 0x800000 + size && !(a & 1); }
/* n bytes from f + from belong at load: into memory, or as a module */
static int place(u8 *f, u32 from, u32 n, u32 load, u32 run, u32 size) {
	if (n > size - from) n = size - from;
	if (load < RAM_SIZE) { put(load, f + from, n); run_address = run; return 0; }
	u32 at = load - 0x800000; if (at > 0x2000) return -1;
	memmove(f + at, f + from, n); if (at) memset(f, 0xFF, at); jag_rom = f; jag_rom_size = n + at; swap_words(f, jag_rom_size); run_address = run;
	return 0;
}
static int load_any(u8 *f, u32 size, const char *name) {
	const char *e = strrchr(name, '.'); e = e ? e + 1 : "";
	int rom = !strcasecmp(e, "j64") || !strcasecmp(e, "rom") || !strcasecmp(e, "jag") || !strcasecmp(e, "bin");
	jag_no_module();
	if (size < 64) return -1;
	u32 m = f[0] << 8 | f[1], load, run;
	/* a module made with a tool that would copy it to address 0, where it does not belong */
	if (size > 0x2100 && (f[0x2016] << 8 | f[0x2017]) == 0x43F9 && !be32(f + 0x2018) && (f[0x2022] << 8 | f[0x2023]) == 0x4EF9 && !be32(f + 0x2024)) return place(f, 0x2028, size - 0x2028, 0x802000, 0x802000, size);
	if (size > 0x2600 && (size & 0x1FFF) == 0x200 && be32(f + 0x400) != 0x04040404 && be32(f + 0x600) == 0x04040404) { f += 0x200; size -= 0x200; }      /* the header of a copier */
	if (size > 0x2600 && be32(f + 0x400) != 0x04040404 && be32(f + 0x2400) == 0x04040404 && !entry(be32(f + 0x404), size)) { f += 0x2000; size -= 0x2000; }      /* a header in front */
	if (size >= 0x2000 && (be32(f + 0x400) == 0x04040404 || !(size & 0xFFFFF) || (rom && entry(be32(f + 0x404), size)))) {
		run = be32(f + 0x404); if (!entry(run, size)) run = be32(f + 0x2000) && be32(f + 0x2000) != 0xFFFFFFFF ? 0x802000 : 0x800000;
		jag_rom = f; jag_rom_size = size;
		boot_block(f);
		swap_words(f, size); run_address = run; return 0;
	}
	if (m == 0x601B) return place(f, 0x24, be32(f + 2) + be32(f + 6), be32(f + 0x16), be32(f + 0x16), size);
	/* a module without a frame: it empties the memory first and then puts itself there */
	if (m == 0x601A && be32(f + 0x1C) == 0x60040000 && be32(f + 0x20) >> 16 && !(be32(f + 0x1E) >> 16)) return place(f, 0x1C, size - 0x1C, 0x802000, 0x802000, size);
	if (m == 0x601A) {
		if (!memcmp(f + 0x1C, "JAGR", 4)) { load = be32(f + 0x22); run = be32(f + 0x2A); put(load, f + 0x2E, size - 0x2E); }
		else {
			u32 text = be32(f + 2), data = be32(f + 6), sym = be32(f + 14), body = text + data, le = f[0x1C] | f[0x1D] << 8 | f[0x1E] << 16 | (u32)f[0x1F] << 24;
			if (le && le < RAM_SIZE && text + data == 0) { load = run = le; put(load, f + 0x20, size - 0x20); }
			else {                               /* as for the ST: goes where we like, with a list of what to adjust */
				load = run = 0x4000; if (body > size - 0x1C) body = size - 0x1C;
				put(load, f + 0x1C, body);
				u32 at = 0x1C + body + sym;
				if (!(f[0x1A] | f[0x1B]) && at + 4 <= size && be32(f + at)) {
					u32 o = be32(f + at); at += 4;
					while (o + 4 <= body) {
						u32 a = load + o, v = mem16(jag_ram, a) << 16 | mem16(jag_ram, a + 2); v += load; put16(jag_ram, a, v >> 16); put16(jag_ram, a + 2, v);
						int k = 0; while (at < size && (k = f[at++]) == 1) o += 254;
						if (at > size || !k) break;
						o += k;
					}
				}
			}
		}
	} else if (m == 0x0150) {
		load = be32(f + 0x28); run = be32(f + 0x24); if (load == run && load & 1) load = run = 0x4000;      /* nonsense from the linker */
		return place(f, 0xA8, be32(f + 0x18) + be32(f + 0x1C), load, run, size);
	} else if (rom && size > 0x8000 && strcasecmp(e, "bin")) {           /* without the first 8 KB */
		return place(f, 0, size, 0x802000, 0x802000, size);
	} else {
		/* bare code: jumps and addresses at its beginning tell where it wants to be */
		static const u32 places[] = { 0x4000, 0x5000, 0x6000, 0x8000, 0x2000, 0x3000, 0x7000, 0x10000, 0x20000, 0x80000, 0x100000, 0x802000 }; int best = 0, most = -1;
		for (int k = 0; k < 12; k++) {
			int hits = 0;
			for (u32 i = 0; i + 6 < size && i < 0x8000; i += 2) {
				u32 op = f[i] << 8 | f[i + 1], v = be32(f + i + 2) - places[k];
				if (op != 0x4EB9 && op != 0x4EF9 || v & 1 || v < 2 || v + 2 > size) continue;
				u32 w = f[v - 2] << 8 | f[v - 1], two = v > 6 ? f[v - 6] << 8 | f[v - 5] : 0;     /* a routine begins behind the end of another */
				hits += w == 0x4E75 || w == 0x4E73 || w == 0x4E71 || two == 0x4EF9 || (v > 4 && (f[v - 4] << 8 | f[v - 3]) == 0x6000) ? 4 : 0;
				w = f[v] << 8 | f[v + 1]; hits += w == 0x48E7 || w == 0x2F00 || w == 0x4E56 || w == 0x41F9 || w == 0x33FC || w == 0x23FC || w == 0x207C;
			}
			for (u32 i = 0; i + 10 < size && i < 0x8000; i += 2) {             /* where it says that its interrupt is: a routine too */
				const u32 v = be32(f + i + 2) - places[k];
				if ((f[i] << 8 | f[i + 1]) == 0x23FC && be32(f + i + 6) == 0x100 && !(v & 1) && v > 2 && v + 2 < size && (f[v - 2] << 8 | f[v - 1]) == 0x4E75) hits += 4;
			}
			if (hits > most) { most = hits; best = k; }
		}
		return place(f, 0, size, places[best], places[best], size);
	}
	if (load >= RAM_SIZE || run >= RAM_SIZE) return -1;
	run_address = run; return 0;
}
int jag_load(u8 *f, u32 size, const char *name) {
	state_file = NULL; if (load_any(f, size, name)) return -1;
	if (!jag_rom) swap_words(f, size & ~3u);         /* so that it looks like the memory: state.c finds the program in it */
	state_file = f; state_file_size = size & ~3u; return 0;
}

/* ---- for state.c */
#ifdef JIT
void risc_jit_reset(void);
#endif
static void risc_state(Risc *p) { state_io(p, offsetof(Risc, ram)); state_io(&p->dsp, offsetof(Risc, ran) - offsetof(Risc, dsp)); state_io(p->ram, p->mask + 1); }
void machine_state(int load) {
	KEEP(jag_pal); KEEP(jag_vc); KEEP(jag_line); KEEP(jag_lines); KEEP(jag_frames); KEEP(run_address); KEEP(boot_waits); KEEP(jag_booted); KEEP(first_line); KEEP(cpu_pos); KEEP(gpu_pos); KEEP(dsp_pos); KEEP(i2s_next);
	risc_state(&gpu); risc_state(&dsp);
#ifdef JIT
	if (load) risc_jit_reset();
#endif
}
