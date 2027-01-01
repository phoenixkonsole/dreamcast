/* The sound: voices of the AICA play rings that each picture adds to. Every chip of the machine has its own ring at its
 * own rate, the AICA does the mixing. (c) 2026 Pascal Papara, GPL v2 or later */
#include <kos.h>
#include <stdlib.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include "dc.h"
#include "cd.h"
#include "mars.h"
#define RING 8192                                /* samples of each side */
typedef struct { u32 mem[2]; int ch[2], on, hz, at, lead, turn, vol; } Stream;
static Stream fm, pcm, pwm; static int paused; struct SoundStats sound_stats;
static void command(Stream *s, int c, int what) {
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = s->ch[c];
	chan->cmd = what; chan->base = s->mem[c]; chan->type = AICA_SM_16BIT; chan->length = RING; chan->loop = 1; chan->loopstart = 0; chan->loopend = RING;
	chan->freq = s->hz + s->turn; chan->vol = s->vol; chan->pan = c ? 255 : 0;
	snd_sh4_to_aica(tmp, cmd->size);
}
static int stream_init(Stream *s, int vol) {
	for (int i = 0; i < 2; i++) { s->mem[i] = snd_mem_malloc(RING * 2); s->ch[i] = snd_sfx_chn_alloc(); if (!s->mem[i] || s->ch[i] < 0) return -1; spu_memset(s->mem[i], 0, RING * 2); }
	s->vol = vol; return 0;
}
static void stream_stop(Stream *s) { if (!s->on) return; command(s, 0, AICA_CH_CMD_STOP); command(s, 1, AICA_CH_CMD_STOP); s->on = 0; }
static void put(Stream *s, const s16 *b, int n) {
	static s16 l[1024] __attribute__((aligned(32))), r[1024] __attribute__((aligned(32)));
	for (int i = 0; i < n; i++) { u32 v = ((const u32 *)b)[i]; l[i] = v; r[i] = v >> 16; }
	int at = s->at, k = n > RING - at ? RING - at : n;
	spu_memload(s->mem[0] + at * 2, l, k * 2); spu_memload(s->mem[1] + at * 2, r, k * 2);
	if (n > k) { spu_memload(s->mem[0], l + k, (n - k) * 2); spu_memload(s->mem[1], r + k, (n - k) * 2); }
	s->at = (at + n) & (RING - 1);
}
/* the ring must keep some three pictures ahead: the clocks of picture and sound differ a little, so the pitch follows, by 0.4 % at most */
static void add(Stream *s, const s16 *b, int n, int hz) {
	static const s16 none[2048] __attribute__((aligned(4)));
	if (n < 2) return;
	n &= ~1;                                        /* spu_memload moves 4 bytes at a time */
	if (s->on && hz != s->hz) stream_stop(s);
	s->hz = hz; int want = hz / 18;
	if (!s->on) {
		s->at = 0; s->turn = 0; s->lead = want; for (int k = want & ~1; k > 0; k -= 1024) put(s, none, k > 1024 ? 1024 : k);
		put(s, b, n); snd_sh4_to_aica_stop(); command(s, 0, AICA_CH_CMD_START); command(s, 1, AICA_CH_CMD_START); snd_sh4_to_aica_start(); s->on = 1; return;
	}
	int lead = (int)(s->at - snd_get_pos(s->ch[0])) & (RING - 1);
	if (lead > RING - 1200 || lead < 32) {          /* it has overtaken: a gap */
		sound_stats.late++; s->at = (snd_get_pos(s->ch[0]) + 64) & (RING - 1) & ~1; for (int k = want & ~1; k > 0; k -= 1024) put(s, none, k > 1024 ? 1024 : k); lead = want; s->lead = want;
	} else if (lead > want * 2 + 1400) return;      /* far too much: leave this one out */
	put(s, b, n);
	s->lead += (lead - s->lead) >> 3; int turn = (s->lead - want) * (hz / 256) / want; if (turn > hz / 256) turn = hz / 256; if (turn < -hz / 256) turn = -hz / 256;
	if (abs(turn - s->turn) > hz / 2048) {
		s->turn = turn; for (int c = 0; c < 2; c++) { AICA_CMDSTR_CHANNEL(tmp, cmd, chan); cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = s->ch[c]; chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ; chan->freq = hz + turn; snd_sh4_to_aica(tmp, cmd->size); }
	}
	if (s == &fm) sound_stats.lead = lead;
}
int sound_init(void) {
	if (snd_init() < 0 || stream_init(&fm, 230)) return -1;
	spu_cdda_volume(15, 15); spu_cdda_pan(0, 31); return 0;
}
static void frame(int count) {
	if (paused) return;
	add(&fm, sound_buf, count, md.pal ? 26400 : 26613);
	if (md.kind & MD_CD) { if (!pcm.mem[0] && stream_init(&pcm, 230)) return; add(&pcm, pcm_buf, pcm_count, md.pal ? 32552 : 32520); }
	if (md.kind & MD_32X && pwm_count) { if (!pwm.mem[0] && stream_init(&pwm, 230)) return; add(&pwm, pwm_buf, pwm_count, pwm_rate); }
}
void sound_frame(int count) { frame(count); pwm_count = 0; }
void sound_pause(int on) { paused = on; if (on) { stream_stop(&fm); stream_stop(&pcm); stream_stop(&pwm); } }
