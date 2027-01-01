/* The music player of the System Card (PSG BIOS), written anew: it reads the same songs, but the waves, envelopes
 * and tables that are part of it are our own. Its variables are where programs look for them.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <math.h>
#include "pce.h"
#define M(a) pce.ram[(a) - 0x2000]
#define FLAGS M(0x20E7)                       /* 80: stands still, 1: driven by the picture, 0: by the timer */
#define RUNNING M(0x20E6)
#define W16(a) (M(a) | M((a) + 1) << 8)
static void put16(int a, int v) { M(a) = v; M(a + 1) = v >> 8; }
enum { TRACKS = 0x22D0, WAVES = 0x22D2, TIMER = 0x22D4, ENVS = 0x22D5, FMS = 0x22D7, PES = 0x22D9, DRUMS = 0x22DB, DELAY = 0x22DD, CTRL = 0x22DE, SYS = 0x22DF, SONG = 0x22E1, DEBUG = 0x22E2, BANK = 0x22EB };
static int D, E;                              /* the sub track has its variables behind those of the main track */
/* for each voice x; those from MODE on lie nearer together in the sub track, it has smaller stacks */
#define A(n) M(0x22EE + 6 * (n) + D + x)
#define B(a) M((a) + E + x)
#define PTRL A(0)
#define PTRH A(1)
#define OCTAVE A(2)
#define TONEL A(3)
#define TONEH A(4)
#define LENGTH A(5)
#define VOLUME A(6)
#define OFFTIME A(7)
#define ONTIME A(8)
#define SEGL A(9)
#define SEGH A(10)
#define TRANS A(11)
#define BASE A(12)
#define ENVL A(13)
#define ENVH A(14)
#define ENVAT A(15)
#define LEVL A(16)
#define LEVH A(17)
#define STEPL A(18)
#define STEPH A(19)
#define RELL A(20)
#define RELH A(21)
#define ENVTIME A(22)
#define FML A(23)
#define FMH A(24)
#define FMAT A(25)
#define FMDELAY A(26)
#define FMWAIT A(27)
#define CORRECT A(28)
#define PEL A(29)
#define PEH A(30)
#define PEAT A(31)
#define PEDELAY A(32)
#define PEWAIT A(33)
#define DETUNE A(34)
#define VSTEP A(35)
#define VPART A(36)
#define RSTEP A(37)
#define RPART A(38)
#define LSTEP A(39)
#define LPART A(40)
#define SWEEP A(41)
#define SWEEPL A(42)
#define SWEEPH A(43)
#define SWTIME A(44)
#define SWWAIT A(45)
#define DRUML A(46)
#define DRUMH A(47)
#define MODE B(0x2456)                        /* high: 0 tones, 1 drums, 2 noise. low: how much is on the stack */
#define FREQL B(0x245C)
#define FREQH B(0x2462)
#define LOUD B(0x2468)
#define PAN B(0x246E)
#define WAVE B(0x2474)                        /* 80: it is in the voice already */
#define NOISE M(0x247A + E + x - 4)           /* 80: no noise */
#define STATUS B(0x247C)
#define TIE B(0x2482)                         /* 0 off, 1 on, 2 struck, 3 tied, 80 let go */
#define FADE M(0x2488 + E)
#define FADEN M(0x2489 + E)
#define FADEV M(0x248A + E)
#define SUB_STATUS(x) M(0x2607 + (x))
#define MAIN_WAVE(x) M(0x2474 + (x))
#define MAIN_STATUS(x) M(0x247C + (x))

/* ---- our own sounds */
static u8 waves[45][32]; static u16 tones[128];
#define ENV_AT 0xF000                         /* in the memory of the card, songs keep the address */
void psgbios_make(void) {
	for (int i = 0; i < 128; i++) { double p = 3579545.45 / 32 / (32.7032 * pow(2, i / 12.0)); tones[i] = p > 4095 ? 4095 : (int)(p + .5); }
	/* harmonics 1 to 8 in 1/8, the first ones are the plain forms */
	static const u8 tone[45][8] = { { 8 }, { 8,0,3,0,1 }, { 8,4,3,2,2,1,1,1 }, { 8,0,3,0,2,0,1 }, { 4,8 }, { 8,8 }, { 8,4,2,1 }, { 8,2,6,1,3 }, { 6,8,4,2 }, { 8,0,8 }, { 8,0,0,8 }, { 8,6,4,8 }, { 4,4,8,4 }, { 8,0,0,0,6 }, { 8,8,8,8 }, { 2,8,2,8 },
		{ 8,4,0,4 }, { 8,0,4,0,4,0,4 }, { 8,6,5,4,3,2,1 }, { 8,1,1,6 }, { 6,0,8,0,6 }, { 8,3,0,0,3 }, { 3,8,8,3 }, { 8,0,0,4,0,0,4 }, { 8,8,0,0,4,4 }, { 8,2,2,2,2,2,2,2 }, { 1,8,1,4 }, { 8,5 }, { 8,0,5 }, { 8,0,0,5 } };
	for (int w = 0; w < 45; w++) for (int i = 0; i < 32; i++) {
		double s = 0, top = 0;
		if (w >= 30) {                          /* pulses of all widths, saw, triangle */
			if (w < 41) s = i < 2 + (w - 30) * 1.5 ? 1 : -1; else if (w == 41) s = i / 15.5 - 1; else if (w == 42) s = 1 - i / 15.5; else if (w == 43) s = i < 16 ? i / 7.5 - 1 : (31 - i) / 7.5 - 1; else s = (i * 13 % 32) / 15.5 - 1;
			top = 1;
		} else for (int k = 0; k < 8; k++) { s += tone[w][k] * sin(6.2831853 * (i + .5) * (k + 1) / 32); top += tone[w][k] * (k ? .8 : 1); }
		s = 15.5 + 15.5 * s / top; waves[w][i] = s < 0 ? 0 : s > 31 ? 31 : (int)s;
	}
	/* level at the start, fall in a time, fall afterwards, let go; in 1/256 a tick */
	static const struct { u16 start; u8 time; s16 step, then, go; } e[16] = {
		{ 0x7C00, 1, 0, 0, -0x0800 }, { 0x7C00, 8, -0x0200, -0x0080, -0x0600 }, { 0x7C00, 16, -0x0300, -0x0060, -0x0400 }, { 0x7C00, 24, -0x0400, -0x0100, -0x0800 },
		{ 0x4000, 8, 0x0780, -0x0020, -0x0400 }, { 0x2000, 24, 0x03C0, 0, -0x0300 }, { 0x1000, 48, 0x0230, 0, -0x0200 }, { 0x7C00, 6, -0x0800, 0, -0x0800 },
		{ 0x7C00, 12, -0x0600, -0x0040, -0x0400 }, { 0x7C00, 255, -0x0040, 0, -0x0200 }, { 0x7C00, 255, -0x0080, 0, -0x0400 }, { 0x7C00, 124, -0x0100, 0, -0x0400 },
		{ 0x7C00, 62, -0x0200, 0, -0x0800 }, { 0x7C00, 31, -0x0400, 0, -0x1000 }, { 0x7C00, 15, -0x0800, -0x0100, -0x2000 }, { 0x7C00, 4, -0x1000, -0x0200, -0x1000 } };
	u8 *r = bios_rom + (ENV_AT & 0x1FFF), *p = r + 32;
	for (int i = 0; i < 16; i++) {
		int at = 0xE000 + (p - bios_rom); r[i * 2] = at; r[i * 2 + 1] = at >> 8;
		*p++ = 0xFB; *p++ = e[i].go; *p++ = e[i].go >> 8;
		*p++ = 0xFC; *p++ = e[i].start; *p++ = e[i].start >> 8; *p++ = e[i].time; *p++ = e[i].step; *p++ = e[i].step >> 8;
		*p++ = 0; *p++ = e[i].then; *p++ = e[i].then >> 8; *p++ = 0xFF;
	}
}
static void reg(int a, int v) { psg_write(a, v); }
static u32 at;                                /* where the song is read */
static u8 next(void) { u8 v = rd8(at); at = (at + 1) & 0xFFFF; return v; }
static u32 word(u32 a) { return rd8(a) | rd8(a + 1) << 8; }
static void tempo(int t) { if (t < 35) t = 35; M(TIMER) = (int)(6991.3 / 1.6 / t + .5); }
static void set_timer(void) { if (!(FLAGS & 1)) slow_write(0x0C00, M(TIMER) - 1); }

/* ---- the start of a song */
static void song(void) {
	const u32 h = word(W16(TRACKS) + M(SONG) * 2); const u8 head = rd8(h); u32 p = h + 1;
	if (!(head & 0x80) != !D) return;
	for (int x = 0; x < 6; x++) if (head >> x & 1) {
		STATUS = 1; LENGTH = 1; TIE = OFFTIME = VOLUME = FMDELAY = PEDELAY = CORRECT = DETUNE = SWEEP = SWTIME = MODE = TRANS = VSTEP = RSTEP = LSTEP = BASE = 0;
		const u32 e = word(ENV_AT); ENVL = e; ENVH = e >> 8; RELH = 0x84; OCTAVE = 4;
		PTRL = SEGL = rd8(p); PTRH = SEGH = rd8(p + 1); p += 2;
		if (x > 3) NOISE = 0x80;
		WAVE = head & 0x40 ? M(DEBUG) : 0;
		if (D && MAIN_STATUS(x)) MAIN_WAVE(x) &= 0x7F;
	}
	FADE = 0; FADEV = 0; M(SONG) |= 0x80;
	M(CTRL) = (M(CTRL) & 0x70) | M(DELAY);
}

/* ---- a voice reads on */
static u8 *stack(int x) { return D ? &M(0x25AB + x * 9) : &M(0x240E + x * 12); }
static void push(int x, int v) { int n = MODE & 15; if (n < 12) stack(x)[n] = v; MODE = (MODE & 0xF0) | ((n + 1) & 15); }
static u32 envelope(int n) { return n < 16 ? word(ENV_AT + n * 2) : word(W16(ENVS) + (n - 16) * 2); }
static void set_envelope(int x, int n, int all) {
	u32 e = envelope(n);
	if (all) {
		RELL = RELH = 0;
		if (rd8(e) == 0xFB) { RELL = rd8(e + 1); RELH = rd8(e + 2); e += 3; }
		ENVTIME = LEVH = STEPL = STEPH = 0;
	}
	ENVL = e; ENVH = e >> 8;
}
static void fade_out(int v) { if (!(v & 0x7F)) return; FADE = v & 0x80 ? -v : v; FADEN = FADEV = 0; }
static void parse(int x) {
	if (--LENGTH) return;
	at = PTRL | PTRH << 8;
	for (int guard = 0; guard < 2000; guard++) {
		const u8 c = next();
		if (c < 0xD0) {
			int n, mode = MODE & 0xF0;
			if (BASE) { n = (c & 15) + 1; n = n * BASE; } else n = next();
			LENGTH = n;
			if (rd8(at) == 0xDA) ONTIME = n;
			else ONTIME = n - (n >> 3) * OFFTIME;
			if (!(c & 0xF0)) TIE = 0;
			else {
				const int k = ((c >> 4) - 1) * 2;
				if (mode == 0x10) { u32 d = word(W16(DRUMS) + k); DRUML = d; DRUMH = d >> 8; }
				else if (mode && x > 3) NOISE = ((k + TRANS) & 0xFF) >> 1;
				else { int i = (((OCTAVE - 1) & 7) * 24 + k + TRANS) & 0xFF; TONEL = tones[i >> 1]; TONEH = tones[i >> 1] >> 8; if (x > 3) NOISE = 0x80; }
				if (TIE == 3) TIE = 1;
				else { FMAT = PEAT = SWEEPL = SWEEPH = 0; FMWAIT = FMDELAY; PEWAIT = PEDELAY; SWWAIT = SWTIME; TIE = 2; }
			}
			PTRL = at; PTRH = at >> 8;
			return;
		}
		switch (c) {
		case 0xD0: BASE = next() & 15; break;
		case 0xD1: case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6: case 0xD7: OCTAVE = c & 7; break;
		case 0xD8: OCTAVE++; break;
		case 0xD9: OCTAVE--; break;
		case 0xDA: TIE = 3; break;
		case 0xDB: { int t = next(); if (!D) tempo(t); break; }
		case 0xDC: VOLUME = (next() & 31) - 31; VSTEP = 0; break;
		case 0xDD: PAN = next(); RSTEP = LSTEP = 0; break;
		case 0xDE: OFFTIME = 7 - ((next() - 1) & 7); break;
		case 0xDF: { int v = (s8)VOLUME + (s8)next(); VOLUME = v > 0 ? 0 : v < -31 ? -31 : v; break; }
		case 0xE1: at = SEGL | SEGH << 8; break;
		case 0xE2: SEGL = at; SEGH = at >> 8; break;
		case 0xE3: { int n = next(); if (!n) n = 2; push(x, at); push(x, at >> 8); push(x, n); break; }
		case 0xE4: { int n = MODE & 15; u8 *s = stack(x); if (n < 3) break; if (--s[n - 1]) at = s[n - 3] | s[n - 2] << 8; else MODE -= 3; break; }
		case 0xE5: WAVE = next(); break;
		case 0xE6: set_envelope(x, next(), 1); break;
		case 0xE7: { u32 f = word(W16(FMS) + (next() & 127) * 2); FML = f; FMH = f >> 8; FMAT = 0; break; }
		case 0xE8: FMDELAY = next(); break;
		case 0xE9: CORRECT = next() & 7; break;
		case 0xEA: { u32 f = word(W16(PES) + (next() & 127) * 2); PEL = f; PEH = f >> 8; PEAT = 0; break; }
		case 0xEB: PEDELAY = next(); break;
		case 0xEC: DETUNE = next(); break;
		case 0xED: SWEEP = next(); break;
		case 0xEE: SWTIME = next(); break;
		case 0xEF: at = word(at); break;
		case 0xF0: push(x, at); push(x, at >> 8); at = word(at); break;
		case 0xF1: { int n = MODE & 15; u8 *s = stack(x); if (n < 2) break; at = ((s[n - 2] | s[n - 1] << 8) + 2) & 0xFFFF; MODE -= 2; break; }
		case 0xF2: TRANS = next() * 2; break;
		case 0xF3: TRANS += next() * 2; break;
		case 0xF4: { int t = next() * 2, me = x; for (x = 0; x < 6; x++) if (STATUS) TRANS = t; x = me; break; }
		case 0xF5: VSTEP = next(); VPART = 0; break;
		case 0xF6: RSTEP = next(); RPART = 0; break;
		case 0xF7: LSTEP = next(); LPART = 0; break;
		case 0xF8: { int m = next(); MODE = (MODE & 15) | m << 4; if (m == 1) RELL = RELH = 0; break; }
		case 0xFE: fade_out(next()); break;
		case 0xFF: STATUS = 2; return;
		default: break;
		}
	}
	STATUS = 2;
}

/* ---- what goes on between the notes */
static int slide(u8 *step, u8 *part) {        /* steps of 1/128 */
	const int s = (s8)*step, n = *part + (s < 0 ? -s : s); *part = n & 0x7F;
	return n & 0x80 ? s < 0 ? -1 : 1 : 0;
}
static void slides(int x) {
	if (VSTEP) { int v = (s8)VOLUME + slide(&VSTEP, &VPART); if (v > 0) v = 0, VSTEP = 0; if (v < -31) v = -31, VSTEP = 0; VOLUME = v; }
	if (RSTEP) { int v = (PAN & 15) + slide(&RSTEP, &RPART); if (v > 15) v = 15, RSTEP = 0; if (v < 0) v = 0, RSTEP = 0; PAN = (PAN & 0xF0) | v; }
	if (LSTEP) { int v = (PAN >> 4) + slide(&LSTEP, &LPART); if (v > 15) v = 15, LSTEP = 0; if (v < 0) v = 0, LSTEP = 0; PAN = (PAN & 15) | v << 4; }
}
static void drum(int x) {
	if (MODE >> 4 != 1 || !TIE) return;
	at = DRUML | DRUMH << 8;
	for (int guard = 0; guard < 64; guard++) {
		const u8 c = next();
		if (c < 0xB0) { if (x > 3) NOISE = c & 31; break; }
		if (c < 0xC0) { FREQH = c & 15; FREQL = next(); if (x > 3) NOISE = 0x80; break; }
		if (c < 0xD0) set_envelope(x, next(), 0);
		else if (c < 0xE0) PAN = next();
		else if (c < 0xF0) WAVE = next();
		else { TIE = 0; at--; break; }
	}
	DRUML = at; DRUMH = at >> 8;
}
static void add_level(int x, int step) {
	int l = (LEVL | LEVH << 8) + (s16)step; if (l < 0) l = 0; if (l > 0x7FFF) l = 0x7C00;
	LEVL = l; LEVH = l >> 8;
}
static void envelopes(int x) {
	int read = 0;
	if (!TIE) { LOUD = 0; return; }
	if (TIE & 0x80) add_level(x, RELL | RELH << 8);
	else {
		if (TIE == 2) { TIE = 1; ENVAT = 0; read = 1; }
		else {
			if (!--ONTIME) TIE |= 0x80;
			if (ENVTIME) { add_level(x, STEPL | STEPH << 8); if (ENVTIME != 0xFF) ENVTIME--; } else read = 1;
		}
		if (read) for (int guard = 0; guard < 16; guard++) {
			const u32 e = ENVL | ENVH << 8; const u8 c = rd8(e + ENVAT);
			if (c == 0xFB) { ENVAT += 3; continue; }
			if (c == 0xFC) { LEVL = rd8(e + ENVAT + 1); LEVH = rd8(e + ENVAT + 2); ENVAT += 3; if (rd8(e + ENVAT) < 0xFB) continue; ENVTIME = 0; break; }
			if (c > 0xFC) { ENVTIME = 0xFF; STEPL = STEPH = 0; break; }
			ENVTIME = c ? c : 0xFF; STEPL = rd8(e + ENVAT + 1); STEPH = rd8(e + ENVAT + 2); ENVAT += 3; break;
		}
	}
	{ int v = (LEVH >> 2) + (s8)VOLUME; LOUD = v < 0 ? 0 : v; }
}
static int octaves(int x, int v) {            /* the same interval in every octave */
	const int k = CORRECT ? CORRECT - OCTAVE : 0;
	return !CORRECT ? v : k >= 0 ? v * (1 << k) : v >> -k;
}
static void frequency(int x) {
	if (MODE & 0xF0) return;
	int f = TONEL | TONEH << 8;
	if (SWEEP) {
		int s = (s16)(SWEEPL | SWEEPH << 8);
		if (SWTIME && !--SWWAIT) SWWAIT = 1;
		else { s += octaves(x, (s8)SWEEP); SWEEPL = s; SWEEPH = s >> 8; }
		f += s;
	}
	if (DETUNE) f += octaves(x, (s8)DETUNE);
	if (PEDELAY && !--PEWAIT) {
		PEWAIT = 1; const u32 p = PEL | PEH << 8; u8 v = rd8(p + PEAT);
		if (v != 0x80 || PEAT) { if (v == 0x80) v = rd8(p + --PEAT); f += octaves(x, (s8)v); if (PEAT != 0xFF) PEAT++; }
	}
	if (FMDELAY && !--FMWAIT) {
		FMWAIT = 1; const u32 p = FML | FMH << 8; u8 v = rd8(p + FMAT);
		if (v == 0x80 && FMAT) FMAT = 0, v = rd8(p);
		if (v != 0x80) { f += octaves(x, (s8)v); FMAT++; }
	}
	FREQL = f; FREQH = f >> 8;
}
static void quiet(int x) { reg(0, x); reg(4, 0); }
static void output(void) {
	for (int x = 5; x >= 0; x--) {
		if (!STATUS || STATUS & 0x80) continue;
		if (STATUS != 1) {
			STATUS = 0;
			if (D && M(SYS) != 1 && MAIN_STATUS(x)) { MAIN_WAVE(x) &= 0x7F; if (!(M(CTRL) & 0x80)) continue; }
			if (D || !M(SYS) || SUB_STATUS(x) != 1) quiet(x);
			continue;
		}
		if (!D && M(SYS) && SUB_STATUS(x) == 1) continue;
		reg(0, x);
		if (!(WAVE & 0x80)) {
			const int w = WAVE; WAVE |= 0x80; reg(4, 0x40); reg(4, 0);
			const u32 u = W16(WAVES) + (w - 45) * 32;
			for (int i = 0; i < 32; i++) reg(6, w < 45 ? waves[w][i] : rd8(u + i));
		}
		if (x > 3 && !(NOISE & 0x80)) reg(7, NOISE | 0x80);
		else { reg(7, 0); reg(2, FREQL); reg(3, FREQH); }
		reg(5, PAN);
		const int v = LOUD - FADEV; reg(4, v > 0 ? v | 0x80 : 0);
	}
}
static void drive(int sub) {
	D = sub ? 0x19D : 0; E = sub ? 0x18B : 0;
	if (!(M(SONG) & 0x80)) song();
	if (sub) { if (M(CTRL) & 0x40) return; }
	else {
		const u8 c = M(CTRL); if (c & 0x80) return;
		M(CTRL)++; if ((c & 15) < M(DELAY)) return; M(CTRL) &= 0xF0;
	}
	for (int x = 5; x >= 0; x--) if (STATUS && !(STATUS & 0x80)) { parse(x); slides(x); drum(x); envelopes(x); frequency(x); }
	if (FADE) { int n = FADEN + FADE; if (n & 0x80) FADEV++; FADEN = n & 0x7F; if (FADEV >= 30) for (int x = 0; x < 6; x++) if (STATUS) STATUS = 2; }
	output();
}
void psgbios_tick(void) {                     /* PSG_DRIVER */
	if (FLAGS & 0x80 || RUNNING) return;
	const u8 b2 = cpu.mpr[2], b3 = cpu.mpr[3];
	if (M(BANK) | M(BANK + 1)) { cpu_map(2, M(BANK)); cpu_map(3, M(BANK + 1)); }
	if (M(SYS) != 1) drive(0);
	if (M(SYS)) drive(1);
	set_timer();
	if (cpu.mpr[2] != b2) cpu_map(2, b2);
	if (cpu.mpr[3] != b3) cpu_map(3, b3);
	cpu.left -= 900;                            /* about what the original took */
}

/* ---- the calls. Function in DH, values in AL and AH */
static int stat_of(int sub) {
	int r = 0; if (sub ? !M(SYS) : M(SYS) == 1) return 0x80;
	for (int x = 0; x < 6; x++) if (sub ? SUB_STATUS(x) : MAIN_STATUS(x)) r |= 1 << x;
	return r;
}
static void all_stop(void) { FLAGS |= 0x80; M(CTRL) = 0xC0; for (int x = 0; x < 6; x++) { if (M(SYS) != 1) MAIN_STATUS(x) = 0; if (M(SYS)) SUB_STATUS(x) = 0; quiet(x); } }
static void timer_run(int on) { slow_write(0x0C01, on); }
void psgbios_call(void) {
	const int fn = M(0x20FF), al = M(0x20F8), ah = M(0x20F9); const u16 ax = al | ah << 8;
	static const u16 table[] = { [4] = TRACKS, WAVES, ENVS, FMS, PES, DRUMS };
	const u8 b7 = cpu.mpr[0]; int back = al;
	if (b7 != 0xFF) cpu_map(0, 0xFF);           /* the ports */
	switch (fn) {
	case 0: if (FLAGS & 0x80) all_stop(); FLAGS = (al & 1) | 0x80; if (!(al & 1)) { set_timer(); timer_run(1); } break;
	case 1: if (FLAGS & 0x80) all_stop(); if (!(FLAGS & 1)) timer_run(0); break;
	case 2: {
		const int sys = al > 5 ? 2 : al;
		for (int x = 0; x < 6; x++) { reg(0, x); reg(4, 0x40); reg(4, 0); for (int i = 0; i < 32; i++) reg(6, waves[0][i]); }
		reg(1, 0xFF); reg(8, 1); reg(9, 0);
		memset(&M(0x22D0), 0, 19); M(0x22EB) = M(0x22EC) = M(0x22ED) = 0; M(SYS) = sys;
		if (sys != 1) memset(&M(0x22EE), 0, 0x19D);
		if (sys) memset(&M(0x248B), 0, 0x18B);
		RUNNING = 0; FLAGS |= 0x80; M(SONG) = 0x80; M(CTRL) = 0xC0;
		static const u8 delay[] = { 0, 0, 0, 1, 3, 4 }, speed[] = { 38, 38, 38, 77, 155, 195 };
		M(DELAY) = delay[sys]; tempo(speed[sys]); set_timer(); break; }
	case 3: M(BANK) = al; M(BANK + 1) = ah; break;
	case 4: case 5: case 6: case 7: case 8: case 9: put16(table[fn], ax); break;
	case 10: tempo(al); set_timer(); break;
	case 11: M(SONG) = al; M(DEBUG) = ah; break;
	case 12: back = stat_of(0); break;
	case 13: back = stat_of(1); break;
	case 14:
		if (M(SYS) == 1) break;
		if (al & 0x80) M(CTRL) |= 0x80;
		for (int x = 0; x < 6; x++) if (MAIN_STATUS(x) && (al & 0x80 || al >> x & 1)) { if (!(al & 0x80)) MAIN_STATUS(x) = 0; if (!M(SYS) || SUB_STATUS(x) != 1) quiet(x); }
		break;
	case 15:
		if (!M(SYS)) break;
		if (al & 0x80) M(CTRL) |= 0x40;
		for (int x = 0; x < 6; x++) if (SUB_STATUS(x) && (al & 0x80 || al >> x & 1)) {
			SUB_STATUS(x) = al & 0x80 ? 0xFF : 0;
			if (M(SYS) != 1 && MAIN_STATUS(x)) { MAIN_WAVE(x) &= 0x7F; if (!(M(CTRL) & 0x80)) continue; }
			quiet(x);
		}
		break;
	case 16: all_stop(); break;
	case 17: if (M(SYS) != 1) for (int x = 0; x < 6; x++) if (al >> x & 1 && MAIN_STATUS(x)) { MAIN_STATUS(x) = 0xFF; if (!M(SYS) || SUB_STATUS(x) != 1) quiet(x); } break;
	case 18:
		if (M(SYS) != 1 && al != 1) { for (int x = 0; x < 6; x++) if (MAIN_STATUS(x)) MAIN_STATUS(x) = 1; M(CTRL) &= 0x7F; }
		if (M(SYS) && al) { for (int x = 0; x < 6; x++) if (SUB_STATUS(x)) SUB_STATUS(x) = 1, M(0x25FF + x) &= 0x7F; M(CTRL) &= 0xBF; }
		FLAGS &= 0x7F; break;
	case 19: D = E = 0; if (M(SYS) != 1) fade_out(al); break;
	case 20: M(DELAY) = al & 7; break;
	}
	if (b7 != 0xFF) cpu_map(0, b7);
	cpu.a = back; cpu.left -= 80;
}
void psgbios_reset(void) { FLAGS = 0x80; RUNNING = 0; }
void psgbios_state(void) { }
