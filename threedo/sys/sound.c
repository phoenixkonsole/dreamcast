/* The sound: two voices of the AICA play a ring into which each field's samples are written. The pitch follows by a hair, so that
 * the ring neither runs dry nor fills up, whatever the two clocks do. */
#include "dc.h"
#include <dc/g2bus.h>
#include <dc/sound/aica_comm.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/sound.h>
#include <dc/spu.h>
#include <dc/sq.h>
#include <kos.h>
#include <string.h>
#define RING 16384
#define AHEAD 3200
struct sound_stats sound_stats;
static uint32_t mem[2]; static int ch[2], on, n, hz; static uint32_t at;
static uint32_t half[2][1024] __attribute__((aligned(32)));

static void command(int c, int what) {
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch[c];
    chan->cmd = what; chan->base = mem[c]; chan->type = AICA_SM_16BIT; chan->length = RING; chan->loop = 1; chan->loopstart = 0; chan->loopend = RING;
    chan->freq = hz; chan->vol = 255; chan->pan = c ? 255 : 0;
    snd_sh4_to_aica(tmp, cmd->size);
}
static void both(int what) { snd_sh4_to_aica_stop(); command(0, what); command(1, what); snd_sh4_to_aica_start(); }
static void put(int c, uint32_t to, const uint32_t *s, int blocks) {
    uint32_t *d = sq_lock((void *)(0x00800000 + mem[c] + to * 2)); g2_ctx_t g = g2_lock();
    for(; blocks > 0; blocks--, s += 8, d += 8) { if(!(blocks & 1)) g2_fifo_wait(); for(int i = 0; i < 8; i++) d[i] = s[i]; sq_flush(d); }
    sq_wait(); g2_unlock(g); sq_unlock();
}
static void ring(uint32_t to, const uint32_t *l, const uint32_t *r, int blocks) {       /* of 16 samples; may go past the end */
    int k = (RING - to) / 16; if(k > blocks) k = blocks;
    put(0, to, l, k); put(1, to, r, k);
    if(k < blocks) { put(0, 0, l + k * 8, blocks - k); put(1, 0, r + k * 8, blocks - k); }
}
int sound_init(void) {
    if(snd_init() < 0) return -1;
    for(int i = 0; i < 2; i++) { mem[i] = snd_mem_malloc(RING * 2); ch[i] = snd_sfx_chn_alloc(); if(!mem[i] || ch[i] < 0) return -1; }
    return 0;
}
void sound_pause(void) { if(on) both(AICA_CH_CMD_STOP); on = 0; n = 0; }
void sound_sample(uint32_t v) {
    if(n >= 2048) return;
    ((uint16_t *)half[0])[n] = v; ((uint16_t *)half[1])[n++] = v >> 16;
}
void sound_field(void) {
    static const uint32_t none[512] __attribute__((aligned(32)));
    int k = n & ~15;
    if(!on) {
        for(uint32_t p = 0; p < RING; p += 1024) ring(p, none, none, 64);
        at = AHEAD; hz = 44100; both(AICA_CH_CMD_START); on = 1;
    } else {
        uint32_t pos = snd_get_pos(ch[0]); int lead = (at - pos) & (RING - 1), f;
        if(lead > RING - 2048 || lead < 64) { sound_stats.late++; at = (pos + 1600) & (RING - 1) & ~15u; lead = 1600; }      /* it ran dry */
        else if(lead > RING * 5 / 8) k = 0;            /* far too much */
        sound_stats.lead = lead;
        f = 44100 + (lead - AHEAD) / 8; f = f < 43900 ? 43900 : f > 44300 ? 44300 : f; f &= ~15;
        if(f != hz) { hz = f; both(AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ); }
    }
    if(k) {
        ring(at, half[0], half[1], k / 16); at = (at + k) & (RING - 1);
        ring(at, none, none, 1024 / 16);              /* if nothing follows in time there is silence, not old sound */
        /* the rest waits for the next field */
        for(int i = 0; i < 2; i++) memmove(half[i], (uint16_t *)half[i] + k, (n - k) * 2);
        n -= k;
    } else n = 0;
}
