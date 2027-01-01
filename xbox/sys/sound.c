/* The sound. Every voice of the Xbox gets one channel of the AICA, or two in stereo, with its own speed and loudness: the sound chip does the mixing.
 * What a voice plays is brought into a ring for each channel, a little ahead of where the AICA is. So it may be as long as it wants, and a program can write into its
 * samples while they play. The stream that programs mix themselves (AC97) has a ring of its own.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/aica_comm.h>
#include "dc.h"
#include "voice.h"
#define RING 8192                                   /* samples of a channel */
#define CHANNELS 56
static struct { u32 mem; int ch; } chan[CHANNELS]; static u8 idle_[CHANNELS]; static int idles; static int muted;
static void command(int ch, u32 base, int what, u32 length, u32 hz, int vol, int pan) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, c);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch;
	c->cmd = what; c->base = base; c->type = AICA_SM_16BIT; c->length = length; c->loop = 1; c->loopstart = 0; c->loopend = length; c->freq = hz; c->vol = vol; c->pan = pan;
	snd_sh4_to_aica(tmp, cmd->size);
}
static void to_aica(u32 to, const void *s, int blocks) { u32 *d = sq_open(0x00800000 + to); g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_fast_cpy(d, s, blocks); sq_wait(); g2_unlock(c); sq_close(); }       /* of 32 bytes; s must not be memory of the Xbox */

/* ---- voices */
typedef struct { s8 c[2]; u8 n, on, ended; u16 number; u32 fed, wr, expect, base; s16 head[2][16] __attribute__((aligned(32))); } Out;
static Out out[VOICES]; static u32 since;
static struct { int v; u32 block; s16 s[2][64]; } ad = { -1 };
static void adpcm(int n, u32 b) {
	Voice *v = &voice[n]; if (ad.v == n && ad.block == b) return; ad.v = n; ad.block = b;
	static const int step[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
	static const s8 add[8] = { -1, -1, -1, -1, 2, 4, 6, 8 }; u8 raw[72]; int c = v->channels; u32 at = v->base + b * 36 * c; for (int i = 0; i < 36 * c; i++) raw[i] = G8(voice_page(at + i));
	for (int ch = 0; ch < c; ch++) {
		int p = (s16)(raw[ch * 4] | raw[ch * 4 + 1] << 8), x = raw[ch * 4 + 2] & 127; if (x > 88) x = 88;
		for (int s = 0; s < 64; s++) { int q = raw[4 * c + (s / 8 * c + ch) * 4 + s % 8 / 2] >> (s & 1) * 4 & 15, st = step[x], d = st >> 3; if (q & 4) d += st; if (q & 2) d += st >> 1; if (q & 1) d += st >> 2; p += q & 8 ? -d : d; p = p < -32768 ? -32768 : p > 32767 ? 32767 : p; x += add[q & 7]; x = x < 0 ? 0 : x > 88 ? 88 : x; ad.s[ch][s] = p; }
	}
}
static void samples(int n, u32 i, int c, s16 *to, int count) {       /* count samples of one side from number i on */
	Voice *v = &voice[n]; static const u8 size[5] = { 1, 2, 4, 4, 0 }; int w = size[v->format], step = w * v->channels;
	if (!w) { for (; count--; i++) { adpcm(n, i / 64); *to++ = ad.s[c][i & 63]; } return; }
	u32 a = v->base + i * step + c * w + (w == 4 ? 2 : 0);
	while (count) {
		const u8 *p = GP(voice_page(a)); int k = (4096 - (a & 4095) + step - 1) / step; if (k > count) k = count; count -= k; a += k * step;
		if (w == 1) for (; k--; p += step) *to++ = (*p - 128) << 8; else for (; k--; p += step) *to++ = *(const s16 *)p;
	}
}
static u32 hz_of(const Voice *v) { u32 h = (u64)v->step * 48000 >> 16; return h < 100 ? 100 : h > 176000 ? 176000 : h; }
static void level(const Voice *v, int k, int *vol, int *pan) {
	int l = v->left > 255 ? 255 : v->left, r = v->right > 255 ? 255 : v->right;
	if (v->channels == 2) { *vol = k ? r : l; *pan = k ? 255 : 0; } else { int m = l > r ? l : r; *vol = m; *pan = !m || l == r ? 128 : l > r ? 128 * r / l : 255 - 127 * l / r; }
}
static void feed(int n, int first) {
	Voice *v = &voice[n]; Out *o = &out[n]; static s16 part[1024 + 32] __attribute__((aligned(32))); u32 want = hz_of(v) * 80 / 1000; want = want < 1024 ? 1024 : want > RING - 1024 ? RING - 1024 : want;
	u32 lead = first ? o->wr : (o->wr - snd_get_pos(chan[o->c[0]].ch)) & (RING - 1);
	if (!first && lead > want + 1100) { o->wr = (snd_get_pos(chan[o->c[0]].ch) + 256) & (RING - 1); lead = 256; }       /* it was late */
	while (lead < want) {
		u32 k = want - lead > 1024 ? 1024 : want - lead, quiet = 0; if (k > RING - o->wr) k = RING - o->wr;
		u32 end = v->to + 1;
		if (o->fed >= end) { if (v->loop && !v->stream && v->from <= v->to) o->fed = v->from; else quiet = 1; }
		if (!quiet && k > end - o->fed) k = end - o->fed; if (!k) break;
		u32 from = o->wr & ~15u, lie = o->wr & 15, all = (lie + k + 15) & ~15u;
		for (int c = 0; c < o->n; c++) {
			memcpy(part, o->head[c], lie * 2); if (quiet) memset(part + lie, 0, k * 2); else samples(n, o->fed, c, part + lie, k); for (u32 i = lie + k; i < all; i++) part[i] = 0;
			to_aica(chan[o->c[c]].mem + from * 2, part, all / 16); if ((lie + k) & 15) memcpy(o->head[c], part + all - 16, 32);
		}
		if (!quiet) o->fed += k; o->wr = (o->wr + k) & (RING - 1); lead += k;
	}
}
static void quiet(int n) { Out *o = &out[n]; if (!o->on) return; for (int i = 0; i < o->n; i++) { command(chan[o->c[i]].ch, 0, AICA_CH_CMD_STOP, 0, 0, 0, 0); idle_[idles++] = o->c[i]; } o->on = 0; }
static void begin(int n) {
	Voice *v = &voice[n]; Out *o = &out[n]; quiet(n); if (v->paused || muted || idles < v->channels) return;
	o->n = v->channels; for (int i = 0; i < o->n; i++) o->c[i] = idle_[--idles]; o->on = 1; o->number = v->number; o->base = v->base; o->fed = v->at; o->wr = 0; o->expect = v->at;
	if (v->stream) { static const s16 none[1024] __attribute__((aligned(32))); for (int i = 0; i < o->n; i++) to_aica(chan[o->c[i]].mem, none, 64); o->wr = 1024; }       /* a little time until the next piece has to be there */
	feed(n, 1); snd_sh4_to_aica_stop();
	for (int i = 0; i < o->n; i++) { int vol, pan; level(v, i, &vol, &pan); command(chan[o->c[i]].ch, chan[o->c[i]].mem, AICA_CH_CMD_START, RING, hz_of(v), vol, pan); } snd_sh4_to_aica_start();
}
void voice_start(int n) {
	Voice *v = &voice[n]; Out *o = &out[n]; if (ad.v == n) ad.v = -1;
	if (o->on && o->number == v->number && o->n == v->channels) {
		if (v->stream) { o->fed = v->at; o->base = v->base; feed(n, 0); return; }        /* its next piece */
		if (o->base == v->base && o->expect == v->at) return;            /* only its end or its loop is somewhere else */
	}
	begin(n);
}
void voice_change(int n) {
	Voice *v = &voice[n]; Out *o = &out[n]; if (v->paused) { quiet(n); return; } if (!o->on) { begin(n); return; } if (o->n != v->channels) { begin(n); return; }
	for (int i = 0; i < o->n; i++) { int vol, pan; level(v, i, &vol, &pan); command(chan[o->c[i]].ch, 0, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN, RING, hz_of(v), vol, pan); }
}
void voice_stop(int n) { quiet(n); }
void voice_mix(u32 passed) {
	since += passed; int now = since >= 480; if (now) since = 0;
	for (int i = 0; i < VOICES; i++) { Out *o = &out[i]; Voice *v = &voice[i]; if (!o->on) continue; if (now) feed(i, 0); u32 e = v->at + (u32)(((u64)v->step * passed + v->rest) >> 16); if (e > v->to && v->loop && v->to >= v->from) e = v->from + (e - v->to - 1) % (v->to - v->from + 1); o->expect = e; }
}

/* ---- the stream of the program */
#define LONG 16384
static u32 mem[2]; static int ch[2], on; static u32 hz, at; static u64 dry;
static void stop(void) { if (!on) return; for (int i = 0; i < 2; i++) command(ch[i], 0, AICA_CH_CMD_STOP, 0, 0, 0, 0); on = 0; }
void sound_out(u32 a, u32 n, u32 rate) {
	static s16 l[1040] __attribute__((aligned(32))), r[1040] __attribute__((aligned(32))), hl[16], hr[16]; u64 now = timer_us_gettime64(); if (muted || !n) return; if (rate != hz) { stop(); hz = rate; }
	int fresh = !on; if (fresh) { at = 1024; memset(l, 0, 2048); to_aica(mem[0], l, 64); to_aica(mem[1], l, 64); }
	else if (now >= dry) { at = (snd_get_pos(ch[0]) + 1024) & (LONG - 1); }
	else if (((at - snd_get_pos(ch[0])) & (LONG - 1)) > LONG * 3 / 4) return;
	while (n) {
		u32 k = n > 1024 ? 1024 : n, lie = at & 15, from = at & ~15u; if (k > LONG - at) k = LONG - at; u32 all = (lie + k + 15) & ~15u; memcpy(l, hl, lie * 2); memcpy(r, hr, lie * 2);
		for (u32 i = 0; i < k; i++) { u32 v = G32(a + i * 4); l[lie + i] = v; r[lie + i] = v >> 16; } for (u32 i = lie + k; i < all; i++) l[i] = r[i] = 0;
		to_aica(mem[0] + from * 2, l, all / 16); to_aica(mem[1] + from * 2, r, all / 16); if ((lie + k) & 15) { memcpy(hl, l + all - 16, 32); memcpy(hr, r + all - 16, 32); }
		a += k * 4; n -= k; at = (at + k) & (LONG - 1);
	}
	if (fresh) { snd_sh4_to_aica_stop(); command(ch[0], mem[0], AICA_CH_CMD_START, LONG, hz, 255, 0); command(ch[1], mem[1], AICA_CH_CMD_START, LONG, hz, 255, 255); snd_sh4_to_aica_start(); on = 1; dry = now + (u64)at * 1000000 / hz; }
	else dry = now + (u64)((at - snd_get_pos(ch[0])) & (LONG - 1)) * 1000000 / hz;
}
int sound_left(void) {
	if (!on) return 0; u64 now = timer_us_gettime64(); if (now < dry) return (dry - now) * hz / 1000000; stop(); return 0;      /* nothing new came: silence */
}
void sound_pause(int p) { muted = p; if (p) { stop(); for (int i = 0; i < VOICES; i++) quiet(i); } else for (int i = 0; i < VOICES; i++) if (voice[i].on) begin(i); }
int sound_init(void) {
	if (snd_init() < 0) return -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(LONG * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; }
	for (int i = 0; i < CHANNELS; i++) { chan[i].mem = snd_mem_malloc(RING * 2); chan[i].ch = snd_sfx_chn_alloc(); if (!chan[i].mem || chan[i].ch < 0) break; idle_[idles++] = i; }
	return idles ? 0 : -1;
}
