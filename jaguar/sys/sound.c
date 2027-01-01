/* The sound: two voices of the AICA play a ring at a fixed rate; what the DSP delivers is brought to that rate, a little faster or slower
 * so that the ring stays half full. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include "dc.h"
#define RING 16384                       /* samples of each side */
#define RATE 44100
#define LEAD 3072                        /* so many are to be waiting: 70 ms */
static u32 mem[2], at, taken; static int ch[2], on, paused; static u64 filled; static int have;
static float place;                      /* where the next one lies between two samples of the Jaguar */
static s16 was[2], left[1024 * 4] __attribute__((aligned(32))), right[1024 * 4] __attribute__((aligned(32))); static int rest;
static void command(int c, int what, int pan) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch[c];
	chan->cmd = what; chan->base = mem[c]; chan->type = AICA_SM_16BIT; chan->length = RING; chan->loop = 1; chan->loopstart = 0; chan->loopend = RING; chan->freq = RATE; chan->vol = 255; chan->pan = pan;
	snd_sh4_to_aica(tmp, cmd->size);
}
int sound_init(void) {
	if (snd_init() < 0) return -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; }
	return 0;
}
static void clear(void) { for (int i = 0; i < 2; i++) spu_memset_sq(mem[i], 0, RING * 2); }
static void stop(void) { if (on) { command(0, AICA_CH_CMD_STOP, 0); command(1, AICA_CH_CMD_STOP, 255); on = 0; } }
static void start(void) {
	clear(); at = LEAD; have = LEAD; rest = 0; place = 0; filled = timer_us_gettime64();
	snd_sh4_to_aica_stop(); command(0, AICA_CH_CMD_START, 0); command(1, AICA_CH_CMD_START, 255); snd_sh4_to_aica_start(); on = 1;
}
void sound_pause(int p) { paused = p; if (p) stop(); taken = sound_w; }
static void give(u32 to, const s16 *s, int n) {      /* a multiple of 16 */
	g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_cpy((void *)(0x00800000 + to), s, n * 2); g2_unlock(c);
}
void sound_frame(void) {
	u32 n = sound_w - taken; if (n > SOUND_RING / 2) { taken = sound_w - SOUND_RING / 2; n = SOUND_RING / 2; }
	if (paused || !i2s_period) { taken = sound_w; if (!i2s_period) stop(); return; }
	if (!on) start();
	/* what is left of it, after the clock: the place that the sound chip tells would do as well, but is slow to read */
	u64 t = timer_us_gettime64(); have -= (int)((t - filled) * RATE / 1000000); filled = t;
	if (have < 256 || have > RING - 5000) { have = LEAD; at = (snd_get_pos(ch[0]) + LEAD) & (RING - 1) & ~15; rest = 0; }
	float step = 26593900.f / i2s_period / RATE, off = (LEAD - have) / (float)LEAD;      /* samples of the Jaguar for one of ours */
	step *= off > 0 ? 1 - .5f * off * off - .02f * off : 1 - .1f * off;
	int k = rest, l = was[0], r = was[1]; float p = place;
	while (n--) {
		const s16 *s = sound_ring + (taken++ & (SOUND_RING - 1)) * 2; int l2 = s[0], r2 = s[1];
		for (; p < 1 && k < 4000; p += step) { int f = p * 256; left[k] = l + ((l2 - l) * f >> 8); right[k++] = r + ((r2 - r) * f >> 8); }
		p -= 1; if (p < 0) p = 0; l = l2; r = r2;
	}
	place = p; was[0] = l; was[1] = r;
	have += k - rest; int whole = k & ~15, first = RING - at < (u32)whole ? RING - at : whole;
	if (first) { give(mem[0] + at * 2, left, first); give(mem[1] + at * 2, right, first); }
	if (whole > first) { give(mem[0], left + first, whole - first); give(mem[1], right + first, whole - first); }
	at = (at + whole) & (RING - 1); rest = k - whole;
	memcpy(left, left + whole, rest * 2); memcpy(right, right + whole, rest * 2);
	static u32 calm; if (++calm % 300 == 0) { int d = (at - snd_get_pos(ch[0])) & (RING - 1); if (d < RING - 4000) have = d + rest; }      /* the two clocks are not the same */
}
