/* The sound chip: each channel of the PSP is two of its voices, which play a ring that the program fills; each voice of the synthesizer is
 * one, with its samples in the memory of the chip. The chip does all the mixing. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <math.h>
#include <string.h>
#include "dc.h"
#define RING 8192                                   /* samples of each side */
#define START 1024
struct Sound sound_stats; static int paused;
static struct Ch { u32 mem[2]; int v[2], on, open; u32 rate, at; u64 dry, begun; int hush; } ch[9];
static struct Vo { u32 mem, room; int v, n, loop, rate, on, vol, pan; u64 begun; int step; } vo[32];
static void to_aica(u32 to, const void *s, int blocks) { u32 *d = sq_open(0x00800000 + to); g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_fast_cpy(d, s, blocks); sq_wait(); g2_unlock(c); sq_close(); }      /* of 32 bytes */
static void silence(u32 to, int blocks) { static const u32 none[512] __attribute__((aligned(32))); for (; blocks > 0; blocks -= 64, to += sizeof none) to_aica(to, none, blocks > 64 ? 64 : blocks); }
static void command(int v, int what, u32 base, int n, int loop, u32 rate, int vol, int pan) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan); memset(tmp, 0, sizeof tmp); cmd->cmd = AICA_CMD_CHAN; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = v;
	chan->cmd = what; chan->base = base; chan->type = AICA_SM_16BIT; chan->length = n; chan->loop = loop >= 0; chan->loopstart = loop < 0 ? 0 : loop; chan->loopend = n; chan->freq = rate; chan->vol = vol; chan->pan = pan; snd_sh4_to_aica(tmp, cmd->size);
}
int sound_init(void) {
	if (snd_init() < 0) return -1;
	for (int i = 0; i < 9; i++) for (int k = 0; k < 2; k++) { ch[i].mem[k] = snd_mem_malloc(RING * 2); ch[i].v[k] = snd_sfx_chn_alloc(); if (!ch[i].mem[k] || ch[i].v[k] < 0) return -1; }
	for (int i = 0; i < 32; i++) if ((vo[i].v = snd_sfx_chn_alloc()) < 0) return -1; return 0;
}
static void stop(struct Ch *c) { if (!c->on) return; for (int k = 0; k < 2; k++) command(c->v[k], AICA_CH_CMD_STOP, c->mem[k], RING, 0, c->rate, 0, 128); c->on = 0; }
void snd_open(int i) { ch[i].open = 1; ch[i].dry = 0; }
void snd_close(int i) { ch[i].open = 0; }           /* what is in the ring is still played: snd_watch() ends it */
void snd_reset(void) { for (int i = 0; i < 9; i++) { stop(&ch[i]); ch[i].open = 0; } for (int i = 0; i < 32; i++) voice_stop(i); }
int snd_rest(int i) { struct Ch *c = &ch[i]; u64 t = timer_us_gettime64(); return !c->on || t >= c->dry ? 0 : (int)((c->dry - t) * c->rate / 1000000); }
static int ahead(const struct Ch *c) { return (int)(c->at - snd_get_pos(c->v[0])) & (RING - 1); }
void snd_play(int i, const s16 *s, int n, int stereo, int l, int r, u32 rate) {
	struct Ch *c = &ch[i]; static s16 a[2][512] __attribute__((aligned(32))); if (paused || n <= 0) return; u64 now = timer_us_gettime64();
	if (c->on && c->rate != rate) stop(c); int fresh = !c->on; if (fresh) { c->at = START; c->rate = rate; for (int k = 0; k < 2; k++) silence(c->mem[k], RING / 16); }
	else if (now >= c->dry) { c->at = (snd_get_pos(c->v[0]) + START) & (RING - 1) & ~15u; sound_stats.late++; }
	int lead = fresh ? START : ahead(c); if (n + lead > RING - 256) { n = RING - 256 - lead; sound_stats.full++; if (n <= 0) return; }
	int k, whole = l == 0x8000 && r == 0x8000;
	for (; n > 0; n -= k, s += k * (1 + stereo)) {
		k = n > 512 ? 512 : n; if (k > (int)(RING - c->at)) k = RING - c->at; s16 *x = a[0], *y = a[1];
		/* the ring goes on at a whole 16 samples: the last of an odd number are said twice */
		if (stereo) { if (whole) for (int j = 0; j < k; j++) { x[j] = s[j * 2]; y[j] = s[j * 2 + 1]; } else for (int j = 0; j < k; j++) { x[j] = s[j * 2] * l >> 15; y[j] = s[j * 2 + 1] * r >> 15; } } else for (int j = 0; j < k; j++) { x[j] = s[j] * l >> 15; y[j] = s[j] * r >> 15; }
		int w = (k + 15) & ~15; for (int j = k; j < w; j++) { x[j] = x[k - 1]; y[j] = y[k - 1]; } to_aica(c->mem[0] + c->at * 2, x, w / 16); to_aica(c->mem[1] + c->at * 2, y, w / 16); c->at = (c->at + w) & (RING - 1);
	}
	if (fresh) { snd_sh4_to_aica_stop(); for (int j = 0; j < 2; j++) command(c->v[j], AICA_CH_CMD_START, c->mem[j], RING, 0, rate, 230, j ? 255 : 0); snd_sh4_to_aica_start(); c->on = 1; c->dry = now + (u64)c->at * 1000000 / rate; } else c->dry = now + (u64)ahead(c) * 1000000 / rate; c->hush = 0;
}
/* for every picture: when nothing new comes there is silence, and not the old sound once more */
void sound_watch(void) {
	u64 now = timer_us_gettime64();
	for (int i = 0; i < 9; i++) { struct Ch *c = &ch[i]; if (!c->on) continue; if (now > c->dry + 20000) { stop(c); continue; } int left = (int)((s64)(c->dry - now) * (s32)c->rate / 1000000) + c->hush; if (left > 2400) continue; int n = (3200 - left + 15) & ~15; u32 at = (c->at + c->hush) & (RING - 1); c->hush += n; while (n > 0) { int k = n > (int)(RING - at) ? (int)(RING - at) : n; for (int j = 0; j < 2; j++) silence(c->mem[j] + at * 2, k / 16); at = (at + k) & (RING - 1); n -= k; } }
}
void sound_pause(int p) { paused = p; if (p) { for (int i = 0; i < 9; i++) stop(&ch[i]); for (int i = 0; i < 32; i++) voice_stop(i); } }

/* ---- voices of the synthesizer */
void voice_data(int i, const s16 *s, int n, int loop) {      /* more than 65534 samples do not go: every second one then, and so on */
	struct Vo *v = &vo[i]; voice_stop(i); int step = 1; while (n / step > 65534) step *= 2; n /= step; if (loop >= 0) loop /= step; v->step = step; v->n = n; v->loop = loop; u32 need = (n * 2 + 4 + 31) & ~31; if (!n) return;
	if (need > v->room) { if (v->mem) snd_mem_free(v->mem); v->room = 0; u32 room = need < 4096 ? 4096 : (need + 4095) & ~4095; if (!(v->mem = snd_mem_malloc(room))) { v->n = 0; return; } v->room = room; }
	static s16 b[512] __attribute__((aligned(32))); for (int at = 0; at < (int)need / 2; at += 512) { int k = need / 2 - at > 512 ? 512 : need / 2 - at; for (int j = 0; j < k; j++) b[j] = at + j < n ? s[(at + j) * step] : 0; to_aica(v->mem + at * 2, b, k / 16); }
}
static void tell_voice(struct Vo *v, int what) { command(v->v, what, v->mem, v->n, v->loop, v->rate / v->step, v->vol, v->pan); }
void voice_set(int i, int pitch, int l, int r) {
	struct Vo *v = &vo[i]; int m = l > r ? l : r, o = l > r ? r : l, vol = m >> 7, rate = (u64)(u32)pitch * 44100 >> 12, s = 15; if (vol > 255) vol = 255;
	if (o * 180 > m) { s = 0; for (int q = m; q * 7 > o * 10 && s < 15; s++) q = q * 181 >> 8; } int pan = m == 0 ? 128 : l > r ? 127 - 8 * s : 128 + 8 * s; if (pan < 0) pan = 0; if (pan > 255) pan = 255; if (!v->step) v->step = 1;
	int what = (vol != v->vol ? AICA_CH_UPDATE_SET_VOL : 0) | (pan != v->pan ? AICA_CH_UPDATE_SET_PAN : 0) | (rate != v->rate ? AICA_CH_UPDATE_SET_FREQ : 0); v->vol = vol; v->pan = pan; v->rate = rate; if (v->on && what) tell_voice(v, AICA_CH_CMD_UPDATE | what);
}
void voice_start(int i) { struct Vo *v = &vo[i]; if (!v->n || paused) return; tell_voice(v, AICA_CH_CMD_START); v->on = 1; v->begun = timer_us_gettime64(); }
void voice_stop(int i) { struct Vo *v = &vo[i]; if (!v->on) return; tell_voice(v, AICA_CH_CMD_STOP); v->on = 0; }
int voice_at(int i) { return vo[i].on ? (timer_us_gettime64() - vo[i].begun) * vo[i].rate / 1000000 : 0; }
