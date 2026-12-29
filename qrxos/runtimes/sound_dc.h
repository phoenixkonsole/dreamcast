/* DirectSound and waveOut: sound_ec64.c mixes the voices on the program's thread, the desktop's
 * mixer takes them out of this ring. */
#include <qrx/qrx.h>
#define RING 4096u
static uint32_t dcs_ring[RING];
static volatile uint32_t dcs_w, dcs_r;
static int dcs_fn(void *u, int16_t *out, int frames)
{
    int i;
    (void)u;
    for (i = 0; i < frames; i++) {
        uint32_t v = 0;
        if (dcs_r != dcs_w) { v = dcs_ring[dcs_r % RING]; dcs_r++; }
        out[i * 2] = (int16_t)(v >> 16); out[i * 2 + 1] = (int16_t)v;
    }
    return frames;
}
static int dcs_open(void) { return qsnd_open(22050, 2, dcs_fn, NULL) != NULL; }
static uint32_t dcs_queued(void) { return dcs_w - dcs_r; }
static void dcs_put(const uint32_t *p, uint32_t n) { while (n--) { dcs_ring[dcs_w % RING] = *p++; dcs_w++; } }
