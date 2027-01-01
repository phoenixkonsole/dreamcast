/* Paula's four voices, mixed to 44.1 kHz at the time something about them changes. */
#include "cd32.h"
#define RING 8192
typedef struct {
    uint32_t lc, ptr; uint16_t len, per, dat, words, attper;
    uint8_t vol, attvol, on, manual;                            /* on: a block plays; manual: the CPU gives the words */
    int32_t phase;                                              /* until the next sample, in 1/256 CCK */
    uint32_t pos, bytes;                                        /* in the block, and what it has */
    int8_t cur, own[2];
} voice;
static voice V[4];
static int16_t ring[RING * 2] __attribute__((aligned(32)));
static uint32_t rput, rget, mixed_to, frac;
#define STEP (ntsc ? (uint32_t)(3579545ull * 256 / SOUND_HZ) : (uint32_t)(3546895ull * 256 / SOUND_HZ))

static inline int period(const voice *v) { int p = v->attper ? v->attper : v->per; return p < 113 ? (p ? 113 : 65536) : p; }
static void sample(voice *v, int n)                             /* number pos of the block */
{
    if (v->manual) { v->cur = v->own[v->pos & 1]; return; }
    v->cur = (int8_t)ram[(v->ptr + v->pos) & (CHIP_SIZE - 1)];
    if (adkcon >> n & 0x11 && n < 3 && !(v->pos & 1)) {         /* it plays on the next voice */
        unsigned w = rd16(ram + CHIPA(v->ptr + v->pos));
        if (adkcon >> n & 0x10 && (!(adkcon >> n & 1) || (v->pos & 2))) V[n + 1].attper = (uint16_t)w;
        else if (adkcon >> n & 1) V[n + 1].attvol = (uint8_t)((w & 127) > 64 ? 65 : (w & 127) + 1);
    }
}
static void mix(uint32_t t)
{
    uint32_t step = STEP, n;
    int32_t have = (int32_t)(t - mixed_to);
    int i;
    if (have <= 0) return;
    if (have > LINE_CCK * 700) { mixed_to = t; return; }
    frac += (uint32_t)have << 8; mixed_to = t;
    n = frac / step; frac -= n * step;
    while (n) {
        const uint32_t at = rput & (RING - 1), k = RING - at < n ? RING - at : n; uint32_t j, *const o = (uint32_t *)(void *)&ring[at * 2];
        /* both sides in one word, the left one below; two voices of 128 * 64 a side just fit */
        memset(o, 0, k * 4);
        for (i = 0; i < 4; i++) {
            voice *v = &V[i];
            const int up = i == 1 || i == 2 ? 17 : 1, vol = v->attvol ? v->attvol - 1 : v->vol, drives = adkcon >> i & 0x11 && i < 3;       /* 0 and 3 are left */
            int32_t ph = v->phase, per; uint32_t val, *q = o;
            if (!v->on) continue;
            per = period(v) << 8; val = (uint32_t)(v->cur * vol) << up;
            if (!drives && !v->manual && !v->attper && ((v->ptr + v->pos) & (CHIP_SIZE - 1)) + 65536 < CHIP_SIZE && k < 32768) {    /* as nearly always */
                const int8_t *m = (const int8_t *)ram + ((v->ptr + v->pos) & (CHIP_SIZE - 1)), *const m0 = m, *const last = m + (v->bytes - v->pos - 1); int cur = v->cur;
                for (j = k; j; ) {
                    do { *q++ += val; ph -= (int32_t)step; } while (--j && ph > 0);
                    while (ph <= 0) {
                        ph += per;
                        if (m < last) { cur = *++m; val = (uint32_t)(cur * vol) << up; } else { if (ph < 0) ph = 0; break; }        /* the event brings the next block */
                    }
                }
                v->pos += (uint32_t)(m - m0); v->cur = (int8_t)cur;
            } else for (j = 0; j < k; j++) {
                if (!drives) *q++ += val;
                ph -= (int32_t)step;
                while (ph <= 0) {
                    ph += per;
                    if (v->pos + 1 < v->bytes) { v->pos++; sample(v, i); val = (uint32_t)(v->cur * vol) << up; }
                    else { if (ph < 0) ph = 0; break; }
                }
                if (v->attper) per = period(v) << 8;
            }
            v->phase = ph;
        }
        for (j = 0; j < k; j++) o[j] += (o[j] & 0x8000) << 1;   /* what a left one below 0 took from the right */
        rput += k; n -= k;
    }
    if (rput - rget > RING) rget = rput - RING;
}
int paula_out(int16_t *out, int max)
{
    int n;
    mix(clk);
    n = (int)(rput - rget); if (n > max) n = max;
    for (max = 0; max < n; max++, rget++) { out[max * 2] = ring[(rget & (RING - 1)) * 2]; out[max * 2 + 1] = ring[(rget & (RING - 1)) * 2 + 1]; }
    return n;
}
/* the end of the block. The longest one takes 2^33 clocks: then the event only looks again */
static uint8_t far_[4];
static void ends(int c, uint32_t t, uint64_t d) { far_[c] = d > 0x3FFFFFFF; ev_set(EV_AUD + c, t + (far_[c] ? 0x3FFFFFFF : (uint32_t)d)); }
static void block(int c, uint32_t t)
{
    voice *v = &V[c];
    v->ptr = v->lc; v->words = v->len; v->bytes = v->len ? v->len * 2u : 131072u; v->pos = 0; v->on = 1; v->manual = 0;
    v->phase = period(v) << 8;
    sample(v, c);
    ends(c, t, (uint64_t)v->bytes * (uint32_t)period(v));
}
/* the rest of the block takes longer or shorter from now on */
static void again(int c)
{
    voice *v = &V[c];
    int32_t p = period(v) << 8;
    if (!v->on) return;
    if (v->phase > p) v->phase = p;
    ends(c, now(), (uint64_t)(uint32_t)(v->phase >> 8) + (uint64_t)(v->bytes - v->pos - 1) * (uint32_t)period(v));
}
void paula_event(int c)
{
    voice *v = &V[c];
    mix(clk);
    if (far_[c]) { again(c); return; }
    if (dmacon >> c & 1 && dmacon & 0x200) { block(c, clk); intreq_set(INT_AUD0 + c); return; }
    if (v->manual && v->dat != 0xFFFF && !(intreq >> (INT_AUD0 + c) & 1)) { v->on = 0; return; }
    v->on = 0; v->cur = 0;
}
void paula_dma(uint16_t was)
{
    int c;
    mix(now());
    for (c = 0; c < 4; c++) {
        int o = (was & 0x200) && (was >> c & 1), n = (dmacon & 0x200) && (dmacon >> c & 1);
        if (n && !o) { V[c].attvol = 0; V[c].attper = 0; block(c, now()); intreq_set(INT_AUD0 + c); }
        else if (o && !n) { V[c].on = 0; V[c].cur = 0; ev_off(EV_AUD + c); }
    }
}
void paula_w(uint32_t r, uint32_t v)
{
    int c = (int)(r - 0xA0) >> 4;
    voice *x = &V[c];
    switch (r & 15) {
    case 0: x->lc = (x->lc & 0xFFFF) | (v & 31) << 16; break;
    case 2: x->lc = (x->lc & 0xFFFF0000) | (v & 0xFFFE); break;
    case 4: x->len = (uint16_t)v; break;
    case 6: if (x->per != v) { mix(now()); x->per = (uint16_t)v; again(c); } break;
    case 8: v = v & 64 ? 64 : v & 63; if (x->vol != v) { mix(now()); x->vol = (uint8_t)v; } break;
    case 10:
        x->dat = (uint16_t)v;
        if (!((dmacon >> c & 1) && (dmacon & 0x200))) {         /* two samples by the CPU, then it is asked for more */
            mix(now());
            x->own[0] = (int8_t)(v >> 8); x->own[1] = (int8_t)v; x->manual = 1; x->on = 1; x->bytes = 2; x->pos = 0; far_[c] = 0; x->phase = period(x) << 8; x->cur = x->own[0];
            ev_set(EV_AUD + c, now() + 2u * (uint32_t)period(x));
            intreq_set(INT_AUD0 + c);
        }
        break;
    }
}
void paula_reset(void) { memset(V, 0, sizeof V); rput = rget = mixed_to = frac = 0; }
void paula_state(state_fn *f) { S_(V); S_(far_); S_(mixed_to); S_(frac); }
