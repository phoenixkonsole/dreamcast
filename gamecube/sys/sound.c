/* The sound: what the program sends to the output goes into a ring in the sound memory, and two voices of the AICA play it. Voices of its
 * own, for sounds that are complete in memory, see voice_*(). After ps2/sys/sound.c. (c) 2027 Pascal Papara. GPL v3 or later. */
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
static u32 mem[2]; static int ch[2], on, paused, volume = 100; static u32 hz = 48000, ring_at; struct Sound sound_stats;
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
	voices_watch();
	if (!on) return;
	int left = (int)((s64)(dry - timer_us_gettime64()) * (s32)hz / 1000000) + hush, n = 6144 - left; if (left > 4608) return;
	if (left < 0) { ring_at = snd_get_pos(ch[0]) & ~15u; dry = timer_us_gettime64(); hush = 0; n = 6144; }
	n = (n + 15) & ~15; u32 from = (ring_at + hush) & (RING - 1); hush += n;
	while (n) { int k = n > (int)(RING - from) ? (int)(RING - from) : n; for (int i = 0; i < 2; i++) silence(mem[i] + from * 2, k / 16); from = (from + k) & (RING - 1); n -= k; }
}
/* 16 bits, right then left: a word for both. It is the sound of the time from now on, and the machine runs as fast as the time; so the distance to
 * what is heard stays, and only a program that is too slow comes too late */
#define LEAD 3072
void audio_out(u32 at, u32 n, u32 rate) {
	static s16 l[1024] __attribute__((aligned(32))), r[1024] __attribute__((aligned(32))); static s16 rest[2][16]; static int rests;
	if (paused || at >= RAM_SIZE || n > RAM_SIZE - at) return; int all = n / 4, took = 0;
	if (rate != hz) { stop(); hz = rate; } const int fresh = !on;
	if (fresh) { ring_at = LEAD; rests = 0; silence(mem[0], RING / 16); silence(mem[1], RING / 16); }
	else if (timer_us_gettime64() >= dry) { sound_stats.late++; ring_at = (snd_get_pos(ch[0]) + LEAD) & (RING - 1) & ~15u; rests = 0; }
	else if (ahead() + all > RING - 1024) { sound_stats.early++; return; }
	const int there = ram_there(at) || ram_there(at + n - 1); const u32 *p = &RAM32(at & ~3u);
	while (took < all) {
		int k = 0; for (; k < rests; k++) { l[k] = rest[0][k]; r[k] = rest[1][k]; } int m = all - took; if (m > 1024 - k) m = 1024 - k; if (m > (int)(RING - ring_at) - k) m = RING - ring_at - k;
		if (there) for (int i = 0; i < m; i++, k++) { const u32 v = *p++; l[k] = v; r[k] = v >> 16; } else for (int i = 0; i < m; i++, k++) l[k] = r[k] = 0;
		took += m; int whole = k & ~15; rests = k & 15; if (whole) { to_aica(mem[0] + ring_at * 2, l, whole / 16); to_aica(mem[1] + ring_at * 2, r, whole / 16); }
		for (int i = 0; i < rests; i++) { rest[0][i] = l[whole + i]; rest[1][i] = r[whole + i]; } ring_at = (ring_at + whole) & (RING - 1);
	}
	if (fresh) start();
	dry = timer_us_gettime64() + (u64)ahead() * 1000000 / hz; hush = 0;
}

/* ---- voices of the sound chip for the program's own sounds, which stay in the sound memory as long as there is room */
#define VOICES 24
#define KEPT 48
static struct { u32 at, size, sum, aica; int kind, n; u32 used; } kept[KEPT]; static u32 turn;
static struct { int chan, k, loop; u64 from, until, heard; } voice[VOICES];
static u32 sum_of(u32 at, u32 n) { u32 h = n, s = n / 256 | 1; for (u32 i = 0; i < n; i += s) h = (h ^ RAM8(at + i)) * 0x9E3779B1u; return h; }        /* is it still the same sound? */
static int playing(int k) { const u64 t = timer_us_gettime64(); for (int v = 0; v < VOICES; v++) if (voice[v].k == k && t < voice[v].until) return 1; return 0; }
static void forget(int i) { if (kept[i].aica) snd_mem_free(kept[i].aica); kept[i].aica = 0; }
static int keep(u32 at, u32 size, int kind) {
	const int n = kind & 1 ? size / 2 : size; if (n < 16 || n > 65534) return -1; int spare = -1; const u32 h = sum_of(at, size), bytes = (kind & 1 ? n * 2 : n) + 63 & ~31;
	for (int i = 0; i < KEPT; i++) { if (!kept[i].aica) { spare = i; continue; } if (kept[i].at != at || kept[i].size != size || kept[i].kind != kind) continue; if (kept[i].sum == h) { kept[i].used = ++turn; return i; } if (playing(i)) return -1; forget(i); spare = i; }
	u32 m; while (!(m = spare >= 0 ? snd_mem_malloc(bytes) : 0)) { int old = -1; for (int i = 0; i < KEPT; i++) if (kept[i].aica && !playing(i) && (old < 0 || kept[i].used < kept[old].used)) old = i; if (old < 0) return -1; forget(old); spare = old; }
	static u32 out[256] __attribute__((aligned(32))); u32 to = m, a = at, e = at + size; const u32 flip = kind & 2 && !(kind & 1) ? 0x80808080 : 0;
	while (to < m + bytes) {                        /* the chip wants the first sample in the lowest bits */
		int i = 0; for (; i < 256 && to + i * 4 < m + bytes; i++) {
			u32 v = 0; if (kind & 1) { if (a + 1 < e) v = RAM16(a); if (a + 3 < e) v |= (u32)RAM16(a + 2) << 16; if (kind & 2) v = (v & 0xFF00FF) << 8 | (v >> 8 & 0xFF00FF); }
			else for (int j = 0; j < 4; j++) v |= (u32)(a + j < e ? RAM8(a + j) ^ (flip & 255) : 0) << (j * 8);
			out[i] = v; a += 4;
		}
		to_aica(to, out, i / 8); to += i * 4;
	}
	kept[spare].at = at; kept[spare].size = size; kept[spare].sum = h; kept[spare].kind = kind; kept[spare].aica = m; kept[spare].n = n; kept[spare].used = ++turn; return spare;
}
static int loud(int l, int r, int *pan) { l = l < 0 ? 0 : l; r = r < 0 ? 0 : r; int m = l > r ? l : r; *pan = l + r ? r * 255 / (l + r) : 128; m = m * volume / 100; return m > 255 ? 255 : m; }
int voice_start(u32 at, u32 size, int kind, int loop, u32 hz, int left, int right) {
	if (paused) return -1; const u64 now = timer_us_gettime64(); int v = 0, pan; while (v < VOICES && now < voice[v].until) v++; if (v == VOICES || (voice[v].chan < 0 && (voice[v].chan = snd_sfx_chn_alloc()) < 0)) return -1;
	int k = keep(at, size, kind); if (k < 0) return -1; const int vol = loud(left, right, &pan);
	command(voice[v].chan, kept[k].aica, AICA_CH_CMD_START, kind & 1 ? AICA_SM_16BIT : AICA_SM_8BIT, kept[k].n, loop, 0, hz, vol, pan);
	voice[v].k = k; voice[v].loop = loop; voice[v].from = voice[v].heard = now; voice[v].until = loop ? ~0ull : now + (u64)kept[k].n * 1000000 / hz + 20000; sound_stats.voices++; return v;
}
void voice_change(int v, u32 hz, int left, int right) {
	voice_on(v); if (timer_us_gettime64() >= voice[v].until) return; int pan, vol = loud(left, right, &pan); command(voice[v].chan, 0, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN | AICA_CH_UPDATE_SET_FREQ, AICA_SM_16BIT, 0, 0, 0, hz, vol, pan);
}
void voice_stop(int v) { if (timer_us_gettime64() < voice[v].until) command(voice[v].chan, 0, AICA_CH_CMD_STOP, AICA_SM_16BIT, 0, 0, 0, 44100, 0, 0); voice[v].until = 0; voice[v].k = -1; }
void voice_on(int v) { voice[v].heard = timer_us_gettime64(); }
static void voices_watch(void) { const u64 t = timer_us_gettime64(); for (int v = 0; v < VOICES; v++) if (t < voice[v].until && voice[v].loop && t - voice[v].heard > 300000) voice_stop(v); }      /* the program has stopped its sound */

int sound_init(void) {
	if (snd_init() < 0) return -1; for (int v = 0; v < VOICES; v++) voice[v].chan = voice[v].k = -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; spu_memset_sq(mem[i], 0, RING * 2); }
	return 0;
}
void sound_pause(int p) { paused = p; if (p) { stop(); for (int v = 0; v < VOICES; v++) voice_stop(v); } }
