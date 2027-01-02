/* The sound: a stream plays from a ring, and the voices of the PS2 are voices of the AICA. Their samples are unpacked once and stay in the
 * sound memory. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"
#define RING 16384                                  /* samples of each side */
#define VOICES 48
static u32 mem[2]; static int ch[2], on, paused, volume = 100; static u32 hz, bits, sides, ring_at; struct Sound sound_stats;
static u64 dry; static int hush;                    /* when everything will have been played; so many samples of silence lie behind it */
static void command(int c, u32 base, int what, int type, u32 length, int loop, u32 from, u32 freq, int vol, int pan) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = c;
	chan->cmd = what; chan->base = base; chan->type = type; chan->length = length; chan->loop = loop; chan->loopstart = from; chan->loopend = length; chan->freq = freq; chan->vol = vol; chan->pan = pan;
	snd_sh4_to_aica(tmp, cmd->size);
}
static void start(void) { const int v = volume * 255 / 100; snd_sh4_to_aica_stop(); for (int i = 0; i < 2; i++) command(ch[i], mem[i], AICA_CH_CMD_START, AICA_SM_16BIT, RING, 1, 0, hz, v, i * 255); snd_sh4_to_aica_start(); on = 1; }
static void stop(void) { if (!on) return; for (int i = 0; i < 2; i++) command(ch[i], mem[i], AICA_CH_CMD_STOP, AICA_SM_16BIT, RING, 1, 0, hz, 0, 0); on = 0; }
static void to_aica(u32 to, const void *s, int blocks) {     /* of 32 bytes */
	u32 *d = sq_open(0x00800000 + to); g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_fast_cpy(d, s, blocks); sq_wait(); g2_unlock(c); sq_close();
}
static void silence(u32 to, int blocks) { static const u32 none[512] __attribute__((aligned(32))); for (; blocks > 0; blocks -= 64, to += sizeof none) to_aica(to, none, blocks > 64 ? 64 : blocks); }
static int ahead(void) { return (int)(ring_at - snd_get_pos(ch[0])) & (RING - 1); }
/* for every picture: when nothing new comes there is silence, and not the old sound once more */
static void voices_watch(void);
void sound_watch(void) {
	voices_watch(); if (!on) return;
	int left = (int)((s64)(dry - timer_us_gettime64()) * (s32)hz / 1000000) + hush, n = 4608 - left; if (left > 3072) return;
	if (left < 0) { ring_at = snd_get_pos(ch[0]) & ~15u; dry = timer_us_gettime64(); hush = 0; n = 4608; }
	n = (n + 15) & ~15; u32 from = (ring_at + hush) & (RING - 1); hush += n;
	while (n) { int k = n > (int)(RING - from) ? (int)(RING - from) : n; for (int i = 0; i < 2; i++) silence(mem[i] + from * 2, k / 16); from = (from + k) & (RING - 1); n -= k; }
}
#define UNIT (bits / 8 * sides)
#define HELD 20480                                  /* what the driver of the PS2 keeps, in bytes */
int snd_stream(int h, int b, int c) { if (h < 4000 || h > 48000) return -1; stop(); hz = h; bits = b == 8 ? 8 : 16; sides = c == 1 ? 1 : 2; say("sound: %d Hz, %d bits, %d channels", h, b, c); return 0; }
int snd_queued(void) { return on && timer_us_gettime64() < dry ? ahead() * UNIT : 0; }
int snd_room(void) { int n = HELD - snd_queued(); return n < 0 ? 0 : n; }
void snd_stop(void) { stop(); }
void snd_volume(int p) { volume = p < 0 ? 0 : p > 100 ? 100 : p; if (on) for (int i = 0; i < 2; i++) command(ch[i], mem[i], AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL, AICA_SM_16BIT, RING, 1, 0, hz, volume * 255 / 100, i * 255); }
int snd_write(const void *s, int n) {
	static s16 l[1024] __attribute__((aligned(32))), r[1024] __attribute__((aligned(32))); static s16 rest[2][16]; static int rests;      /* steps of 16 samples: the remainder waits */
	if (!hz) return n; if (paused) return n; int all = n / UNIT, room = snd_room() / UNIT, took = 0; if (all > room) all = room; if (!all) return 0;
	const int fresh = !on; if (fresh) { ring_at = 2048; rests = 0; silence(mem[0], RING / 16); silence(mem[1], RING / 16); }
	else if (timer_us_gettime64() >= dry) { sound_stats.late++; ring_at = (snd_get_pos(ch[0]) + 1024) & (RING - 1) & ~15u; }
	while (took < all) {
		int k = 0; for (; k < rests; k++) { l[k] = rest[0][k]; r[k] = rest[1][k]; } int m = all - took; if (m > 1024 - k) m = 1024 - k; if (m > (int)(RING - ring_at) - k) m = RING - ring_at - k;
		if (bits == 16) { const s16 *p = (const s16 *)s + took * sides; if (sides == 2) for (int i = 0; i < m; i++, k++) { l[k] = p[i * 2]; r[k] = p[i * 2 + 1]; } else for (int i = 0; i < m; i++, k++) l[k] = r[k] = p[i]; }
		else { const s8 *p = (const s8 *)s + took * sides; for (int i = 0; i < m; i++, k++) { l[k] = p[i * sides] * 256; r[k] = p[i * sides + sides - 1] * 256; } }
		took += m; int whole = k & ~15; rests = k & 15; if (whole) { to_aica(mem[0] + ring_at * 2, l, whole / 16); to_aica(mem[1] + ring_at * 2, r, whole / 16); }
		for (int i = 0; i < rests; i++) { rest[0][i] = l[whole + i]; rest[1][i] = r[whole + i]; } ring_at = (ring_at + whole) & (RING - 1);
	}
	if (fresh) start();
	dry = timer_us_gettime64() + (u64)ahead() * 1000000 / hz; hush = 0; return took * UNIT;
}

/* ---- voices: 28 samples in 16 bytes */
#define KEPT 160
static struct Kept { u32 addr, size, aica; int n, step; u32 used; } kept[KEPT]; static u32 turn;
static struct { int chan; u64 from, until; Voice v; int k; } voice[VOICES];
u8 *spu_mem(void) { return (u8 *)0x50000000; }       /* pages that are there when they are touched, see main.c */
static void forget(int i) { if (kept[i].aica) { snd_mem_free(kept[i].aica); kept[i].aica = 0; } }
static int playing(int k) { const u64 t = timer_us_gettime64(); for (int v = 0; v < VOICES; v++) if (voice[v].k == k && t < voice[v].until) return 1; return 0; }
/* unpacks the blocks first to last, which begin at a multiple of 4 * step, so that what comes out begins at 32 bytes; before them some that
 * are only needed for what the filter remembers */
static void unpack(u32 addr, u32 to, int step, int first, int last, int before) {
	static s16 out[1024] __attribute__((aligned(32))); static const s8 f0[5] = { 0, 60, 115, 98, 122 }, f1[5] = { 0, 0, -52, -55, -60 }; s32 a = 0, b = 0; int n = 0, skip = 0;
	const u8 *s = spu_mem() + addr + (first - before) * 16; to += first * 28 / step * 2;
	for (int i = -before; i < last - first; i++, s += 16) {
		const int sh = s[0] & 15, k = s[0] >> 4 > 4 ? 0 : s[0] >> 4, x = f0[k], y = f1[k];
		for (int j = 0; j < 28; j++) {
			s32 v = (s32)(s16)((s[2 + j / 2] >> (j & 1) * 4) << 12) >> sh; v += (a * x + b * y) >> 6; v = v > 32767 ? 32767 : v < -32768 ? -32768 : v; b = a; a = v;
			if (i < 0 || ++skip < step) continue; skip = 0; out[n++] = v; if (n == 1024) { to_aica(to, out, 64); to += 2048; n = 0; }
		}
	}
	if (n) { memset(out + n, 0, 32); to_aica(to, out, (n + 15) / 16); }
}
/* the program has written there. What is playing goes on with the new sound: music comes in this way, half a ring at a time */
void spu_written(u32 from, u32 n) {
	for (int i = 0; i < KEPT; i++) {
		struct Kept *k = &kept[i]; if (!k->aica || k->addr >= from + n || k->addr + k->size <= from) continue; if (!playing(i)) { forget(i); continue; }
		const int group = 4 * k->step, blocks = k->size / 16; int first = from > k->addr ? (from - k->addr) / 16 : 0, last = (from + n - k->addr + 15) / 16; first -= first % group; last += group - 1; last -= last % group; if (last > blocks) last = blocks;
		unpack(k->addr, k->aica, k->step, first, last, first > 8 ? 8 : first);
	}
}
static int sample(u32 addr, u32 size) {
	int free_ = -1; for (int i = 0; i < KEPT; i++) { if (kept[i].aica && kept[i].addr == addr && kept[i].size == size) { kept[i].used = ++turn; return i; } if (!kept[i].aica) free_ = i; }
	const int blocks = size / 16, all = blocks * 28; int step = (all + 65533) / 65534; if (step < 1) step = 1; u32 m;
	for (;;) {                                      /* room, by leaving out those that were not heard for the longest time, or every second sample */
		const int n = all / step; m = free_ >= 0 ? snd_mem_malloc((n * 2 + 63) & ~31) : 0; if (m) break;
		int old = -1; for (int i = 0; i < KEPT; i++) if (kept[i].aica && !playing(i) && (old < 0 || kept[i].used < kept[old].used)) old = i;
		if (old >= 0) { forget(old); free_ = old; } else if (free_ >= 0 && step < 8) step *= 2; else return -1;
	}
	unpack(addr, m, step, 0, blocks, 0);
	kept[free_] = (struct Kept){ addr, size, m, all / step, step, ++turn }; sound_stats.voices++; return free_;
}
static int loud(const Voice *p, int *pan) { int l = abs(p->left), r = abs(p->right), m = l > r ? l : r; *pan = l + r ? r * 255 / (l + r) : 128; m = m * 255 / 0x3FFF; return m > 255 ? 255 : m; }
void voice_off(int v) { if (voice[v].chan >= 0 && timer_us_gettime64() < voice[v].until) command(voice[v].chan, 0, AICA_CH_CMD_STOP, AICA_SM_16BIT, 0, 0, 0, 44100, 0, 0); voice[v].until = 0; voice[v].k = -1; }
void voice_play(int v, const Voice *p) {
	if ((unsigned)v >= VOICES || p->hz < 0 || p->size < 16 || p->addr + p->size > 0x200000) return;
	if (voice[v].chan < 0 && (voice[v].chan = snd_sfx_chn_alloc()) < 0) return; voice_off(v);
	if (!p->hz) { voice[v].v = *p; voice[v].until = ~0ull; return; }        /* stands at its beginning until it gets a pitch, see voice_set() */
	int k = sample(p->addr, p->size), pan; if (k < 0) return; const int vol = loud(p, &pan), loop = p->loop != ~0u;
	u32 from = loop ? (p->loop >= p->addr ? p->loop - p->addr : p->loop) / 16 * 28 / kept[k].step : 0; if (from >= (u32)kept[k].n) from = 0;
	voice[v].k = k; voice[v].v = *p; voice[v].from = timer_us_gettime64(); voice[v].until = loop ? ~0ull : voice[v].from + (u64)(p->size / 16 * 28) * 1000000 / p->hz;
	if (!paused) command(voice[v].chan, kept[k].aica, AICA_CH_CMD_START, AICA_SM_16BIT, kept[k].n, loop, from, p->hz / kept[k].step, vol, pan);
}
void voice_set(int v, const Voice *p) {
	if ((unsigned)v >= VOICES || !voice_busy(v)) return; Voice *o = &voice[v].v; if (o->hz == p->hz && o->left == p->left && o->right == p->right) return; int pan, vol = loud(p, &pan); if (p->hz > 0) o->hz = p->hz; o->left = p->left; o->right = p->right;
	if (voice[v].k < 0) { if (o->hz) { const Voice now_ = *o; voice_play(v, &now_); } return; }
	command(voice[v].chan, 0, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN | AICA_CH_UPDATE_SET_FREQ, AICA_SM_16BIT, 0, 0, 0, o->hz / kept[voice[v].k].step, vol, pan);
}
int voice_busy(int v) { return timer_us_gettime64() < voice[v].until; }
u32 voice_at(int v) { if (!voice_busy(v)) return voice[v].v.addr + voice[v].v.size; u64 b = (timer_us_gettime64() - voice[v].from) * voice[v].v.hz / 1000000 / 28 * 16; return voice[v].v.addr + (u32)(b % voice[v].v.size); }
static void voices_watch(void) { }
int sound_init(void) {
	if (snd_init() < 0) return -1; for (int v = 0; v < VOICES; v++) voice[v].chan = voice[v].k = -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; spu_memset_sq(mem[i], 0, RING * 2); }
	return 0;
}
void sound_pause(int p);
void sound_film(int film) {
	static u32 h, b, s; static int v; if (film) { sound_pause(1); paused = 0; h = hz; b = bits; s = sides; v = volume; volume = 100; hz = 0; } else { stop(); hz = h; bits = b; sides = s; volume = v; dry = 0; }
}
void sound_pause(int p) { paused = p; if (p) { stop(); for (int v = 0; v < VOICES; v++) if (voice_busy(v)) voice_off(v); } }
