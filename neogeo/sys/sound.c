/* The sound: two voices of the AICA play a ring, which gets what the YM2610 has played in each picture.
 *
 * The Neo Geo makes 59.19 pictures a second and the Dreamcast 59.94 or a little less: the sound goes as much faster as the pictures. How much
 * is found by looking at what is left in the ring.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <dc/g2bus.h>
#include <stdlib.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include "dc.h"
#define RING 16384                                  /* samples of each side */
#define LEAD 4096                                   /* that much is in it: four pictures and a half */
static u32 mem[2]; static int ch[2], on, paused, hz = 56264; static u32 at; int sound_lead, sound_late;
static s16 heard[2][1024 + 32] __attribute__((aligned(32))); static int have;
static void command(int c, int what) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch[c];
	chan->cmd = what; chan->base = mem[c]; chan->type = AICA_SM_16BIT; chan->length = RING; chan->loop = 1; chan->loopstart = 0; chan->loopend = RING; chan->freq = hz; chan->vol = 255; chan->pan = c ? 255 : 0;
	snd_sh4_to_aica(tmp, cmd->size);
}
static void both(int what) { snd_sh4_to_aica_stop(); command(0, what); command(1, what); snd_sh4_to_aica_start(); }
int sound_init(void) {
	if (snd_init() < 0) return -1;
	for (int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if (!mem[i] || ch[i] < 0) return -1; spu_memset_sq(mem[i], 0, RING * 2); }
	spu_cdda_volume(15, 15); spu_cdda_pan(0, 31);
	return 0;
}
void sound_pause(int p) { paused = p; if (p && on) { both(AICA_CH_CMD_STOP); on = 0; } }
static void to_aica(u32 to, const s16 *s, int blocks) {      /* of 32 bytes */
	u32 *d = sq_lock((void *)(SPU_RAM_UNCACHED_BASE + to)); g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_fast_cpy(d, s, blocks); sq_wait(); g2_unlock(c); sq_unlock();
}
/* what the chip has played up to this line is worked out before one of its registers changes */
void sound_catch_up(void) {
	int n = (neo.line + 1) * (LINE_CYCLES / 2) * 25 / 2700 - have; if (n <= 0) return;
	ym_samples(heard[0] + have, heard[1] + have, n); have += n;
}
void sound_out(int unused) {
	static int rest;                                /* of a block of 16 samples, waits for the next picture */
	sound_catch_up(); if (paused) { have = rest = 0; return; }
	static s16 out[2][1024 + 64] __attribute__((aligned(32)));
	for (int i = 0; i < 2; i++) memcpy(out[i] + rest, heard[i], have * 2);
	int all = rest + have, n = all & ~15; have = 0;
	if (!on) { for (int i = 0; i < 2; i++) spu_memset_sq(mem[i], 0, RING * 2); at = LEAD & ~15; }
	else {
		int lead = (int)(at - snd_get_pos(ch[0])) & (RING - 1); static int slow, count;
		if (lead < 32 || lead > RING * 3 / 4) { sound_late++; at = (snd_get_pos(ch[0]) + LEAD) & (RING - 1) & ~15u; lead = LEAD; for (int i = 0; i < 2; i++) spu_memset_sq(mem[i], 0, RING * 2); }     /* a gap: the machine has been late; nothing old is heard again */
		slow += (lead - slow) / 16; sound_lead = lead;
		if (++count % 32 == 0) { int f = 56264 + (slow - LEAD) / 4; if (f < 55400) f = 55400; if (f > 57200) f = 57200; if (abs(f - hz) > 20) { hz = f; both(AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ); } }
		else if (count == 1) slow = lead;
	}
	for (int done = 0; done < n; ) {
		int k = n - done; if (k > (int)(RING - at)) k = RING - at;
		if (done & 15) break;
		for (int i = 0; i < 2; i++) to_aica(mem[i] + at * 2, out[i] + done, k / 16);
		at = (at + k) & (RING - 1); done += k;
	}
	rest = all - n; for (int i = 0; i < 2; i++) memmove(out[i], out[i] + n, rest * 2);
	if (!on) { both(AICA_CH_CMD_START); on = 1; }
}
