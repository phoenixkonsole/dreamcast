/* Paula's sound: two voices of the AICA play a ring. (c) 2026 Pascal Papara. GPL v3 or later. */
#include "dc.h"
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#define RING 16384
static u32 mem[2], at; static int ch[2], on, paused; struct sound_stats sound_stats;
static s16 l[2][1024] __attribute__((aligned(32))); static int have;    /* what does not fill 32 bytes yet */
static u64 dry;
static void command(int c, int what)
{
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch[c];
	chan->cmd = what; chan->base = mem[c]; chan->type = AICA_SM_16BIT; chan->length = RING; chan->loop = 1; chan->loopstart = 0; chan->loopend = RING;
	chan->freq = SOUND_HZ; chan->vol = 255; chan->pan = c ? 255 : 0;
	snd_sh4_to_aica(tmp, cmd->size);
}
static void start(void) { snd_sh4_to_aica_stop(); command(0, AICA_CH_CMD_START); command(1, AICA_CH_CMD_START); snd_sh4_to_aica_start(); on = 1; }
static void stop(void) { if (on) { command(0, AICA_CH_CMD_STOP); command(1, AICA_CH_CMD_STOP); on = 0; } }
int sound_init(void)
{
	if (snd_init() < 0) return -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; spu_memset_sq(mem[i], 0, RING * 2); }
	return 0;
}
void sound_pause(int p) { paused = p; if (p) { stop(); have = 0; } }
void sound_frame(void)
{
	static s16 b[1024 * 2]; int n; const int first = 2560;      /* so much sound lies ready: 58 ms */
	while ((n = paula_out(b, 1008))) {
		if (paused) continue;
		for (int i = 0; i < n; i++) { l[0][have + i] = b[i * 2]; l[1][have + i] = b[i * 2 + 1]; }
		have += n; n = have & ~15;
		if (!n) continue;
		if (!on) { at = first; for (int i = 0; i < 2; i++) spu_memset_sq(mem[i], 0, first * 2); }
		else {
			u32 pos = snd_get_pos(ch[0]); int lead = (int)(at - pos) & (RING - 1); sound_stats.lead = lead;
			if (timer_us_gettime64() > dry) { sound_stats.late++; at = (pos + first) & (RING - 1) & ~15u; }
			else if (lead > 6144) { sound_stats.early++; have &= 15; continue; }
		}
		for (int k = 0; k < n; ) {
			int m = n - k > (int)(RING - at) ? (int)(RING - at) : n - k;
			for (int i = 0; i < 2; i++) spu_memload_sq(mem[i] + at * 2, l[i] + k, m * 2);
			at = (at + m) & (RING - 1); k += m;
		}
		for (int i = 0; i < 2; i++) memcpy(l[i], l[i] + n, (have - n) * 2);
		have -= n;
		if (!on) start();
		dry = timer_us_gettime64() + (u64)((at - snd_get_pos(ch[0])) & (RING - 1)) * 1000000 / SOUND_HZ;
	}
	/* nothing new comes: silence, and not the old sound once more */
	if (on && timer_us_gettime64() + 12000 > dry) { static int quiet; if (++quiet > 3) { for (int i = 0; i < 2; i++) spu_memset_sq(mem[i], 0, RING * 2); quiet = 0; } }
}
