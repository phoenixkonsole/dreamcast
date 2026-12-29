/* The sound: two voices of the AICA play a ring that is filled as the program of the N64 delivers.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include "dc.h"
#define RING 16384                                  /* samples of each side */
static u32 mem[2]; static int ch[2], on, paused; static u32 hz, at; struct Sound sound_stats;
static u64 dry; static int hush;                    /* when everything will have been played; so many samples of silence lie behind it */
static void command(int c, u32 base, int what, int pan) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch[c];
	chan->cmd = what; chan->base = base; chan->type = AICA_SM_16BIT; chan->length = RING; chan->loop = 1; chan->loopstart = 0; chan->loopend = RING; chan->freq = hz; chan->vol = 255; chan->pan = pan;
	snd_sh4_to_aica(tmp, cmd->size);
}
static void start(void) { snd_sh4_to_aica_stop(); command(0, mem[0], AICA_CH_CMD_START, 0); command(1, mem[1], AICA_CH_CMD_START, 255); snd_sh4_to_aica_start(); at = 2048; on = 1; }
static void stop(void) { if (!on) return; command(0, mem[0], AICA_CH_CMD_STOP, 0); command(1, mem[1], AICA_CH_CMD_STOP, 255); on = 0; }
int sound_init(void) {
	if (snd_init() < 0) return -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; spu_memset_sq(mem[i], 0, RING * 2); }
	return 0;
}
void sound_pause(int p) { paused = p; if (p) stop(); }
static void to_aica(u32 to, const u32 *s, int blocks) {      /* of 32 bytes */
	u32 *d = sq_open(0x00800000 + to); g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_fast_cpy(d, s, blocks); sq_wait(); g2_unlock(c); sq_close();
}
static void silence(u32 to, int blocks) { static const u32 none[512] __attribute__((aligned(32))); for (; blocks > 0; blocks -= 64, to += sizeof none) to_aica(to, none, blocks > 64 ? 64 : blocks); }     /* not with spu_memset_sq(): see __wrap_mmu_set_sq_addr() */
static int ahead(void) { return (int)(at - snd_get_pos(ch[0])) & (RING - 1); }
/* for every picture: when nothing new comes there is silence, and not the old sound once more */
void sound_watch(void) {
	if (!on) return;
	int left = (int)((s64)(dry - timer_us_gettime64()) * (s32)hz / 1000000) + hush, n = 4608 - left; if (left > 3072) return;
	if (left < 0) { at = snd_get_pos(ch[0]) & ~15u; dry = timer_us_gettime64(); hush = 0; n = 4608; }
	n = (n + 15) & ~15; u32 from = (at + hush) & (RING - 1); hush += n;
	while (n) { int k = n > (int)(RING - from) ? (int)(RING - from) : n; for (int i = 0; i < 2; i++) silence(mem[i] + from * 2, k / 16); from = (from + k) & (RING - 1); n -= k; }
}
void ai_play(u32 a, u32 n, u32 rate) {
	static u32 l[512] __attribute__((aligned(32))), r[512] __attribute__((aligned(32)));
	if (paused || a + n > rdram_size || n < 64) return;
	if (rate != hz) { stop(); hz = rate; }
	n >>= 2; const u32 *s = &RAM32(a & ~3u);
	int fresh = !on; if (fresh) at = 2048;
	else {
		int lead = ahead(); sound_stats.lead = lead;
		if (timer_us_gettime64() >= dry || lead > RING - 3000 || lead < 16) { sound_stats.late++; at = (snd_get_pos(ch[0]) + 1536) & (RING - 1) & ~15u; }           /* it was late: a gap */
		else if (lead > RING * 5 / 8) { sound_stats.early++; return; }   /* too much of it */
	}
	while (n) {                                     /* steps of 32 bytes for the way to the sound memory */
		u32 k = n > 1024 ? 1024 : n; if (k > RING - at) k = RING - at; u32 whole = (k + 15) & ~15u;
		for (u32 i = 0; i < whole / 2; i++) { u32 x = s[i * 2], y = s[i * 2 + 1]; l[i] = x >> 16 | (y & 0xFFFF0000); r[i] = (x & 0xFFFF) | y << 16; }
		to_aica(mem[0] + at * 2, l, whole / 16); to_aica(mem[1] + at * 2, r, whole / 16);
		s += k; n -= k; at = (at + k) & (RING - 1); if (k & 15) { at &= ~15u; break; }
	}
	if (fresh) start();
	dry = timer_us_gettime64() + (u64)ahead() * 1000000 / hz; hush = 0;
}
