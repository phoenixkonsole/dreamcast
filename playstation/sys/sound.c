/* The sound chip of the PlayStation on the AICA. Each of the 24 voices is one of the AICA, so mixing costs nothing.
 *
 * The AICA cannot read the packed samples of the PlayStation. All 512 KB of them would have 917504 samples, that is
 * 1.75 MB, and fits into its memory: every block of 16 bytes has its fixed place there and is unpacked when a voice needs it.
 * Envelopes are reckoned here, in the time of the PlayStation, and set as levels. Two voices more play what comes
 * from the disc (XA); music tracks go straight from the drive to the AICA.
 * Not there: the echo, voices that modulate each other, sweeps of the volume, reading back what was played.
 * Part of the PlayStation emulator, GPL v2 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/g2bus.h>
#include <string.h>
#include <libpcsxcore/psxcommon.h>
#include <psemu_plugin_defs.h>
#include "sound.h"

#define VOICES 24
#define BLOCKS 32768                           /* of 16 bytes, 28 samples each */
#define GROUP 4                                /* blocks unpacked together: 224 bytes, which the store queues can carry */
#define WINDOW 2336                            /* blocks that a voice of the AICA can reach: 65535 samples */
#define RING 16384                             /* samples of each side, from the disc */
#define RING_AT (BLOCKS * 56)
#define XA_L 62
#define XA_R 63
#define TICKS 768                              /* of the processor for each sample */

static uint8_t *ram;                           /* the sound memory of the PlayStation */
static uint32_t done[BLOCKS / GROUP / 32];     /* groups that are unpacked */
static int16_t tail[BLOCKS / GROUP][2];        /* the last two samples of each, the next one goes on from there */
static uint16_t regs[0x200];
static uint32_t at, endx, status; static int sound_off = 1;
static void (*irq_cb)(int); static void (*when_cb)(unsigned);
static unsigned last;                          /* cycle up to which everything is reckoned */
static uint16_t now[64][12];                   /* what the AICA holds */
struct SoundStats sound_stats;

enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };
static struct voice {
	uint8_t state, bank, own_loop, loops, touched, ended;
	int env, count;                             /* level of the envelope, samples until its next step */
	int start, loop, end;                       /* blocks; end: behind the last one */
	int window;                                 /* the block at which the voice of the AICA has begun */
	uint32_t pos;                               /* in the block "at", 20.12 samples from start of the window */
} V[VOICES];
#define REG(r) regs[((r) - 0xC00) >> 1]
#define VR(v, r) regs[(v) * 8 + ((r) >> 1)]

/* ---- the AICA */
static void put(int n, int r, uint16_t v) { if (now[n][r] == v) return; now[n][r] = v; g2_fifo_wait(); g2_write_32(0xA0700000 + n * 0x80 + r * 4, v); }
static void key(int n, uint16_t v) { now[n][0] = v; g2_fifo_wait(); g2_write_32(0xA0700000 + n * 0x80, v | 0x8000); }
static uint8_t tl_of[33];
static int level(uint32_t a) {                 /* 0 .. 32767 as steps of 0.4 dB */
	if (a < 4) return 255;
	int z = __builtin_clz(a) - 17, m = z > 10 ? a << (z - 10) : a >> (10 - z);       /* bit 14 is on top: 5 bits below it */
	(void)m; uint32_t f = (a << z) >> 9 & 31;
	int t = z * 16 + tl_of[f]; return t > 255 ? 255 : t;
}
static uint16_t pitch_of(uint32_t p) {
	if (p > 0x3FFF) p = 0x3FFF;
	if (p < 16) return 8 << 11;
	int o = 31 - __builtin_clz(p) - 12;
	return (o & 15) << 11 | ((o >= 0 ? p << 10 >> o : p << (10 - o)) >> 12 & 1023);
}
static int pan_of(uint32_t l, uint32_t r) {    /* the quieter side in steps of 3 dB */
	uint32_t hi = l > r ? l : r, lo = l > r ? r : l; int n = 0;
	if (l == r || !hi) return 0;
	while (n < 15 && lo < hi * 27 / 32) { hi = hi * 181 >> 8; n++; }
	return n ? (l > r ? 16 : 0) | n : 0;
}

/* ---- samples */
static const int8_t K0[16] = { 0, 60, 115, 98, 122 }, K1[16] = { 0, 0, -52, -55, -60 };
static void unpack_block(const uint8_t *b, int16_t *o, int *s1, int *s2) {
	int sh = b[0] & 15, f = b[0] >> 4, k0 = K0[f & 7], k1 = K1[f & 7], a = *s1, c = *s2;
	if (sh > 12) sh = 9;
	sh += 16;
	for (int i = 2; i < 16; i++) {
		int x = b[i], v = ((int32_t)((uint32_t)x << 28) >> sh) + ((a * k0 + c * k1 + 32) >> 6);
		if (v != (int16_t)v) v = v < 0 ? -32768 : 32767;
		o[0] = c = v;
		v = ((int32_t)((uint32_t)(x & 0xF0) << 24) >> sh) + ((c * k0 + a * k1 + 32) >> 6);
		if (v != (int16_t)v) v = v < 0 ? -32768 : 32767;
		o[1] = v; o += 2; a = v;
	}
	*s1 = a; *s2 = c;
}
#define DONE(g) (done[(g) >> 5] >> ((g) & 31) & 1)
/* the blocks from .. to are in the AICA after this; fresh: a voice begins at the first, the predictor starts at 0 */
static void prepare(int from, int to, int fresh) {
	static int16_t b[GROUP * 28 * 16] __attribute__((aligned(32)));
	if (to > BLOCKS) to = BLOCKS;
	int g = from / GROUP, last_g = (to + GROUP - 1) / GROUP;
	while (g < last_g) {
		if (DONE(g)) { g++; continue; }
		int first = g, n = 0, s1 = g ? tail[g - 1][0] : 0, s2 = g ? tail[g - 1][1] : 0;
		for (; g < last_g && n < 16 && !DONE(g); g++, n++) {
			for (int k = 0; k < GROUP; k++) {
				if (fresh && g * GROUP + k == from) s1 = s2 = 0;
				unpack_block(ram + (g * GROUP + k) * 16, b + (n * GROUP + k) * 28, &s1, &s2);
			}
			tail[g][0] = s1; tail[g][1] = s2; done[g >> 5] |= 1u << (g & 31);
		}
		spu_memload_sq(first * GROUP * 56, b, n * GROUP * 56);
		sound_stats.blocks += n * GROUP;
	}
}
/* where the sample ends, and where it goes on then */
static void measure(struct voice *v) {
	int b = v->start, n = 0;
	for (;; b++) {
		if (b >= BLOCKS || ++n > BLOCKS) { v->end = BLOCKS; v->loops = 0; return; }
		int f = ram[b * 16 + 1];
		if (f & 4 && !v->own_loop) v->loop = b;
		if (f & 1) { v->end = b + 1; v->loops = f >> 1 & 1; return; }
	}
}
static int channel(const struct voice *v) { return (v - V) + (v->bank ? VOICES : 0); }
static void volume(int n) {
	struct voice *v = V + n; int c = channel(v); uint32_t s[2];
	for (int i = 0; i < 2; i++) {
		int a = VR(n, i * 2), m = REG(0xD80 + i * 2);
		a = a & 0x8000 ? (a & 0x2000 ? 0 : 0x7FFF) : abs((int16_t)(a << 1)); m = m & 0x8000 ? 0x7FFF : abs((int16_t)(m << 1));
		s[i] = (uint32_t)a * m >> 15;
	}
	uint32_t hi = s[0] > s[1] ? s[0] : s[1];
	put(c, 9, 15 << 8 | pan_of(s[0], s[1])); put(c, 10, level(hi * v->env >> 15) << 8 | 0x24);
}
static int noisy(int n) { return (REG(0xD94) | (uint32_t)REG(0xD96) << 16) >> n & 1; }
/* begins with a block; the other voice of the pair is used each time, so the AICA always sees a new note */
static void strike(int n, int block, int fresh) {
	struct voice *v = V + n;
	if (now[channel(v)][0] & 0x4000) key(channel(v), now[channel(v)][0] & ~0x4000);
	v->bank ^= 1; int c = channel(v);
	v->window = block; v->pos = 0; v->touched = 0;
	int stop = v->end - block > WINDOW ? block + WINDOW : v->end, lp = v->loops && v->loop >= block && v->loop < stop && stop == v->end;
	prepare(block, block + 96 < stop ? block + 96 : stop, fresh);
	uint32_t a = block * 56;
	put(c, 1, a & 0xFFFF); put(c, 2, lp ? (v->loop - block) * 28 : 0); put(c, 3, (stop - block) * 28 - (lp ? 0 : 1));
	put(c, 4, 31); put(c, 5, 31); put(c, 6, pitch_of(VR(n, 4))); put(c, 7, 0); put(c, 8, 0);
	volume(n);
	key(c, 0x4000 | (noisy(n) ? 1 << 10 : 0) | (lp ? 0x200 : 0) | a >> 16);
}
static void silence(int n) { struct voice *v = V + n; v->state = OFF; v->env = 0; key(channel(v), now[channel(v)][0] & ~0x4000); }

/* ---- envelopes: n samples later */
static int steps(struct voice *v, int n, int every) {      /* how many steps lie in n samples */
	v->count += n; int k = v->count / every; v->count -= k * every; return k;
}
static void envelope(struct voice *v, int i, int n) {
	int ad = VR(i, 8), sr = VR(i, 10);
	while (n > 0 && v->state) {
		int rate, up, expo, add, every, goal;
		if (v->state == ATTACK) rate = ad >> 8 & 127, up = 1, expo = ad >> 15, goal = 0x7FFF;
		else if (v->state == DECAY) rate = (ad >> 4 & 15) << 2, up = 0, expo = 1, goal = ((ad & 15) + 1) << 11;
		else if (v->state == SUSTAIN) rate = sr >> 6 & 127, up = !(sr & 0x4000), expo = sr >> 15, goal = up ? 0x7FFF : 0;
		else rate = (sr & 31) << 2, up = 0, expo = sr >> 5 & 1, goal = 0;
		if (rate == 127 || (v->state == RELEASE && rate == 124) || (v->state == SUSTAIN && (up ? v->env >= 0x7FFF : !v->env))) return;
		int s = rate >> 2; every = 1 << (s > 11 ? s - 11 : 0); add = (up ? 7 - (rate & 3) : -8 + (rate & 3)) << (s < 11 ? 11 - s : 0);
		/* in pieces, as the curves bend and the next part can begin */
		int piece = every * (expo ? 1 : 1 << 20); if (up && expo && v->env >= 0x6000) piece = every *= 4;
		if (!expo) { int k = up ? (0x7FFF - v->env + add - 1) / add : (v->env - goal - add - 1) / -add; piece = k < 1 ? every : k > (1 << 20) / every ? n : k * every; }
		else if (up) { int k = ((v->env < 0x6000 ? 0x6000 : 0x7FFF) - v->env + add - 1) / add; piece = (k < 1 ? 1 : k > 4096 ? 4096 : k) * every; }
		else if (every >= 1) piece = every;
		int left = piece - v->count; if (left < 1) left = 1;
		int m = n < left ? n : left, k = steps(v, m, every); n -= m;
		if (k) v->env += up || !expo ? add * k : (add * v->env >> 15);
		if (v->env > 0x7FFF) v->env = 0x7FFF;
		if (v->env < 0) v->env = 0;
		if (v->state == ATTACK && v->env >= 0x7FFF) v->state = DECAY, v->count = 0;
		else if (v->state == DECAY && v->env <= goal) v->state = SUSTAIN, v->count = 0;
		else if (v->state == RELEASE && !v->env) v->state = OFF;
	}
}

/* ---- what comes from the disc */
static struct { int on, hz; uint32_t put; uint64_t began; uint32_t told; } xa;       /* put: samples so far; began: when the ring started */
static uint8_t cd[4] = { 128, 0, 0, 128 };
static uint32_t played(void) { return (uint32_t)((timer_us_gettime64() - xa.began) * xa.hz / 1000000); }
static void cd_volume(void) {
	uint32_t s[2]; int on = REG(0xDAA) & 1 && !sound_off;
	for (int i = 0; i < 2; i++) {
		int m = REG(0xD80 + i * 2); m = m & 0x8000 ? 0x7FFF : abs((int16_t)(m << 1));
		uint32_t a = abs((int16_t)REG(0xDB0 + i * 2)) * (i ? cd[3] + cd[1] : cd[0] + cd[2]) >> 7; if (a > 0x7FFF) a = 0x7FFF;
		s[i] = on ? a * m >> 15 : 0;
		put(i ? XA_R : XA_L, 9, 15 << 8 | (i ? 15 : 31)); put(i ? XA_R : XA_L, 10, level(s[i]) << 8 | 0x24);
	}
	static int was = -1; int v = 0;
	for (int i = 0; i < 2; i++) { int d = level(s[i]) / 8; v = v << 4 | (d > 15 ? 0 : 15 - d); }
	if (v != was) { was = v; spu_cdda_volume(v >> 4, v & 15); }
}
static void xa_stop(void) { if (!xa.on) return; xa.on = 0; key(XA_L, 0); key(XA_R, 0); }
static void xa_start(void) {
	int f = pitch_of(xa.hz * 4096 / 44100);
	for (int i = 0; i < 2; i++) {
		int c = i ? XA_R : XA_L; uint32_t a = RING_AT + i * RING * 2;
		put(c, 1, a & 0xFFFF); put(c, 2, 0); put(c, 3, RING); put(c, 4, 31); put(c, 5, 31); put(c, 6, f); put(c, 7, 0); put(c, 8, 0);
		now[c][0] = 0x4200 | a >> 16; g2_fifo_wait(); g2_write_32(0xA0700000 + c * 0x80, now[c][0] | (i ? 0x8000 : 0));
	}
	xa.on = 1; xa.began = timer_us_gettime64();
}
void SPUplayADPCMchannel(void *p, unsigned cycles, int is_start) {
	static int16_t side[2][RING / 2] __attribute__((aligned(32))); static int kept;
	const xa_decode_t *x = p; int n = x->nsamples;
	if (!x->freq || n <= 0 || sound_off) return;
	if (xa.hz != x->freq) { xa_stop(); xa.hz = x->freq; xa.put = 0; kept = 0; }
	if (xa.on && (int32_t)(xa.put - played()) < 64) { xa_stop(); sound_stats.dry++; }
	if (xa.on && (int32_t)(xa.put - played()) > RING - 5000) { sound_stats.full++; return; }
	if (!xa.on && (is_start || xa.told)) { xa.put = 0; kept = 0; xa.told = 0; }
	/* 16 samples are 32 bytes; what is left over waits for the next sector */
	const int16_t *s = x->pcm;
	while (n) {
		int k = n < RING / 2 - kept ? n : RING / 2 - kept;
		if (x->stereo) for (int i = 0; i < k; i++) side[0][kept + i] = *s++, side[1][kept + i] = *s++;
		else { memcpy(side[0] + kept, s, k * 2); memcpy(side[1] + kept, s, k * 2); s += k; }
		n -= k; kept += k; int whole = kept & ~15, from = 0;
		while (from < whole) {
			int o = xa.put & (RING - 1), m = whole - from < RING - o ? whole - from : RING - o;
			spu_memload_sq(RING_AT + o * 2, side[0] + from, m * 2); spu_memload_sq(RING_AT + RING * 2 + o * 2, side[1] + from, m * 2);
			xa.put += m; from += m;
		}
		kept -= whole; memmove(side[0], side[0] + whole, kept * 2); memmove(side[1], side[1] + whole, kept * 2);
	}
	cd_volume();
	if (!xa.on && xa.put >= (uint32_t)xa.hz / 7) xa_start();
}
int SPUplayCDDAchannel(short *pcm, int bytes, unsigned cycle, int is_start) { return 0; }
void SPUsetCDvol(unsigned char ll, unsigned char lr, unsigned char rl, unsigned char rr, unsigned cycle) { cd[0] = ll; cd[1] = lr; cd[2] = rl; cd[3] = rr; cd_volume(); }

/* ---- time goes on */
static int irq_on(void) { return (REG(0xDAA) & 0x8040) == 0x8040 && !(status & 0x40); }
static void irq(void) { if (irq_on()) { status |= 0x40; if (irq_cb) irq_cb(0); } }
static void run(unsigned cycles, int part) {
	unsigned n = (cycles - last) / TICKS;
	if ((int)(cycles - last) < 0) { last = cycles; return; }
	if (!n) return;
	last += n * TICKS;
	if (n > 4410) n = 4410;
	const int want = irq_on() ? (REG(0xDA4) >> 1) & (BLOCKS - 1) : -1; int hit = 0; uint32_t soon = 0x7FFFFFFF;
	for (int i = 0; i < VOICES; i++) {
		struct voice *v = V + i; if (!v->state) continue;
		uint32_t p = VR(i, 4); if (p > 0x3FFF) p = 0x3FFF;
		int was = v->window + (v->pos >> 12) / 28; v->pos += n * p; int is = v->window + (v->pos >> 12) / 28;
		int limit = v->end - v->window > WINDOW ? v->window + WINDOW : v->end;
		if (want >= 0 && want > was && want <= is && want < v->end) hit = 1;
		if (is >= limit) {
			if (limit < v->end) { strike(i, limit, 0); }           /* a very long sample, the next piece of it */
			else {
				endx |= 1 << i;
				if (!v->loops) { silence(i); continue; }
				int len = v->end - v->loop; if (len < 1) len = 1;
				if (v->loop < v->window || v->end - v->loop > WINDOW) strike(i, v->loop, 0);
				else { v->pos -= (uint32_t)(limit - v->window) * 28 << 12; v->pos %= (uint32_t)len * 28 << 12; v->pos += (uint32_t)(v->loop - v->window) * 28 << 12; }
				is = v->window + (v->pos >> 12) / 28;
				if (want >= v->loop && want <= is) hit = 1;
			}
		}
		if (want >= 0 && p) {                          /* when will it come by? */
			int d = want > is ? want - is : v->loops && want >= v->loop && want < v->end ? v->end - is + want - v->loop : -1;
			if (d >= 0 && want < v->end) { uint32_t t = ((uint32_t)d * 28 << 12) / p; if (t < soon) soon = t; }
		}
		envelope(v, i, n);
		if (!v->state) { silence(i); continue; }
		volume(i);
		if (v->touched) { v->touched = 0; int e = v->end; measure(v); if (e != v->end) { int c = channel(v); if (v->end - v->window <= WINDOW && v->end > v->window) put(c, 3, (v->end - v->window) * 28 - !v->loops); } }
		/* the next blocks, for a voice at the highest pitch it is two pictures' worth */
		int e = is + 220 < v->end ? is + 220 : v->end;
		prepare(is, e, 0);
		if (v->loops && e == v->end) prepare(v->loop, v->loop + 100 < v->end ? v->loop + 100 : v->end, 0);
	}
	if (want >= 0 && want < 256) { hit |= n >= 512; if (soon > 512) soon = 512; }      /* the part where the chip writes what it plays */
	if (hit) irq();
	else if (irq_on() && soon < 2000 && when_cb) when_cb((soon + 2) * TICKS);
}
void SPUasync(unsigned cycles, unsigned flags) {
	run(cycles, 0);
	if (flags) {
		cd_volume();
		if (xa.on && (int32_t)(xa.put - played()) < 200) { xa_stop(); xa.told = 1; }
		int busy = 0; for (int i = 0; i < VOICES; i++) busy |= V[i].state;
		if (busy && when_cb && !irq_on()) when_cb(33868800 / 180);          /* envelopes go in three steps for each picture */
	}
}

/* ---- the program */
static void touched(uint32_t from, uint32_t bytes) {
	int a = from / 16, b = (from + bytes + 15) / 16;
	for (int g = a / GROUP; g <= (b - 1) / GROUP && g < BLOCKS / GROUP; g++) done[g >> 5] &= ~(1u << (g & 31));
	for (int i = 0; i < VOICES; i++) if (V[i].state && V[i].start < b && V[i].end > a) V[i].touched = 1;
	uint32_t w = (uint32_t)REG(0xDA4) << 3; if (irq_on() && w >= from && w < from + bytes) irq();
}
static void keys(uint32_t on) {
	for (int i = 0; i < VOICES; i++) if (on >> i & 1) {
		struct voice *v = V + i;
		v->start = VR(i, 6) >> 1; v->own_loop = 0; v->loop = v->start; v->state = ATTACK; v->env = 0; v->count = 0; endx &= ~(1 << i);
		measure(v); sound_stats.keys++;
		envelope(v, i, 32);                          /* the fast ones are there at once */
		strike(i, v->start, 1);
	}
}
void SPUwriteRegister(unsigned long reg, unsigned short val, unsigned cycles) {
	int r = reg & 0xFFE; if (r < 0xC00) return;
	int same = regs[(r - 0xC00) >> 1] == val;
	regs[(r - 0xC00) >> 1] = val;
	if (r < 0xD80) {
		int n = (r >> 4) - 0xC0; struct voice *v = V + n;
		if ((r & 15) == 14) { v->loop = (val >> 1) & (BLOCKS - 1); v->own_loop = 1; if (v->state) { run(cycles, 1); if (v->loops && v->loop >= v->window && v->loop < v->end) put(channel(v), 2, (v->loop - v->window) * 28); } return; }
		if (same || !v->state) return;
		run(cycles, 1);
		if ((r & 15) < 4) volume(n); else if ((r & 15) == 4) put(channel(v), 6, pitch_of(val));
		return;
	}
	switch (r) {
	case 0xD80: case 0xD82: if (!same) { for (int i = 0; i < VOICES; i++) if (V[i].state) volume(i); cd_volume(); } break;
	case 0xD88: case 0xD8A: if (val) { run(cycles, 1); keys(r == 0xD88 ? val : (uint32_t)(val & 255) << 16); } break;
	case 0xD8C: case 0xD8E: if (val) { run(cycles, 1); uint32_t k = r == 0xD8C ? val : (uint32_t)(val & 255) << 16; for (int i = 0; i < VOICES; i++) if (k >> i & 1 && V[i].state) V[i].state = RELEASE, V[i].count = 0; } break;
	case 0xDA6: at = (uint32_t)val << 3; break;
	case 0xDA8: *(uint16_t *)(ram + at) = val; touched(at, 2); at = (at + 2) & 0x7FFFE; break;
	case 0xDAA: if (!(val & 0x40)) status &= ~0x40; if (irq_on() && when_cb) { run(cycles, 1); when_cb(TICKS * 32); } if (!same) cd_volume(); break;
	case 0xDA4: if (irq_on() && when_cb) when_cb(TICKS * 32); break;
	case 0xDB0: case 0xDB2: if (!same) cd_volume(); break;
	}
}
unsigned short SPUreadRegister(unsigned long reg, unsigned cycles) {
	int r = reg & 0xFFE; if (r < 0xC00) return 0;
	if (r < 0xD80) {
		struct voice *v = V + ((r >> 4) - 0xC0);
		if ((r & 15) == 12) { run(cycles, 1); return v->env; }
		if ((r & 15) == 14) return v->loop << 1;
	}
	switch (r) {
	case 0xD9C: run(cycles, 1); return endx; case 0xD9E: run(cycles, 1); return endx >> 16;
	case 0xDA6: return at >> 3;
	case 0xDA8: { uint16_t v = *(uint16_t *)(ram + at); at = (at + 2) & 0x7FFFE; return v; }
	case 0xDAE: return status | (REG(0xDAA) & 0x3F) | (REG(0xDAA) << 2 & 0x80) | (cycles / TICKS & 256 ? 0x800 : 0);
	case 0xDB8: return REG(0xD80) << 1; case 0xDBA: return REG(0xD82) << 1;
	}
	return regs[(r - 0xC00) >> 1];
}
void SPUwriteDMAMem(unsigned short *p, int size, unsigned cycles) {
	run(cycles, 1);
	for (uint32_t n = size * 2, k; n; n -= k) { k = 0x80000 - at < n ? 0x80000 - at : n; memcpy(ram + at, p, k); touched(at, k); p += k / 2; at = (at + k) & 0x7FFFF; }
}
void SPUreadDMAMem(unsigned short *p, int size, unsigned cycles) {
	for (uint32_t n = size * 2, k; n; n -= k) { k = 0x80000 - at < n ? 0x80000 - at : n; memcpy(p, ram + at, k); p += k / 2; at = (at + k) & 0x7FFFF; }
}
void SPUregisterCallback(void (*cb)(int)) { irq_cb = cb; }
void SPUregisterCDDAVolume(void (*cb)(short, short)) { }
void SPUregisterScheduleCb(void (*cb)(unsigned)) { when_cb = cb; }
long SPUfreeze(int mode, SPUFreeze_t *f, unsigned short **r, void *f2, unsigned cycles) { return 0; }

void sound_pause(int on) { sound_off = on; spu_master_mixer(on ? 0 : 15, 1); cd_volume(); }
long SPUinit(void) {
	if (!ram && !(ram = memalign(32, 0x80000))) return -1;
	/* 0.4 dB for each step: 16 steps are the half */
	static const uint8_t t[32] = { 16, 15, 15, 14, 13, 13, 12, 11, 11, 10, 10, 9, 9, 8, 8, 7, 7, 6, 6, 5, 5, 4, 4, 4, 3, 3, 2, 2, 2, 1, 1, 0 };
	memcpy(tl_of, t, 32);
	spu_disable();
	return 0;
}
long SPUshutdown(void) { return 0; }
long SPUopen(void) {
	memset(ram, 0, 0x80000); memset(done, 0, sizeof done); memset(tail, 0, sizeof tail); memset(regs, 0, sizeof regs); memset(V, 0, sizeof V); memset(&xa, 0, sizeof xa); memset(now, 0xFF, sizeof now);
	at = endx = status = 0; last = 0; cd[0] = cd[3] = 128; cd[1] = cd[2] = 0;
	for (int n = 0; n < 64; n++) {
		key(n, 0);
		for (int r = 11; r < 17; r++) { g2_fifo_wait(); g2_write_32(0xA0700000 + n * 0x80 + r * 4, r < 16 ? 0x1FFF : 0); }
	}
	spu_cdda_volume(0, 0); spu_cdda_pan(0, 31);
	sound_pause(0);
	return 0;
}
long SPUclose(void) { if (!ram) return 0; for (int n = 0; n < 64; n++) key(n, 0); spu_cdda_volume(0, 0); sound_off = 1; return 0; }
