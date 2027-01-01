/* A floppy drive, which a CD32 only had with an expansion: DF0 with an ADF in memory. */
#include "cd32.h"
#define TRACK 12668u                    /* bytes of a raw track */
#define SPEED 4                         /* so many times as fast as the real one */
uint32_t dskpt, dsksync = 0x4489;
int floppy_on, floppy_dirty;
static uint8_t *adf; static uint32_t adf_size;
static int cyl, side, motor, selected, changed, last_prb;
static uint32_t dsklen; static uint8_t busy;
static uint8_t raw[TRACK + 4] __attribute__((aligned(4))); static int raw_track = -1;
static uint32_t idbits; static int idpos;

void floppy_insert(uint8_t *p, uint32_t size) { adf = p; adf_size = size; changed = 1; raw_track = -1; }
void floppy_reset(void) { cyl = side = motor = selected = 0; changed = !adf; last_prb = 0xFF; dsklen = 0; busy = 0; raw_track = -1; dsksync = 0x4489; idpos = 0; idbits = floppy_on ? 0xFFFFFFFF : 0; }
static void put_long(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t get_long(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void encode(uint8_t *p, const uint8_t *d, unsigned n)    /* odd bits, then even ones; the clock bits come later */
{
    unsigned i;
    for (i = 0; i < n; i += 4) { uint32_t v = get_long(d + i); put_long(p + i, v >> 1 & 0x55555555); put_long(p + n + i, v & 0x55555555); }
}
static uint32_t sum(const uint8_t *p, unsigned n) { uint32_t s = 0; unsigned i; for (i = 0; i < n; i += 4) s ^= get_long(p + i); return s & 0x55555555; }
static void make_track(void)
{
    int t = cyl * 2 + side, s; unsigned i;
    if (t == raw_track) return;
    raw_track = t;
    memset(raw, 0xAA, sizeof raw);
    if (!adf || (uint32_t)(t + 1) * 5632 > adf_size) return;
    for (s = 0; s < 11; s++) {
        uint8_t *p = raw + s * 1088, h[20];
        const uint8_t *d = adf + t * 5632 + s * 512;
        memset(h, 0, sizeof h);
        h[0] = 0xFF; h[1] = (uint8_t)t; h[2] = (uint8_t)s; h[3] = (uint8_t)(11 - s);
        put_long(p, 0); put_long(p + 4, 0x44894489);
        encode(p + 8, h, 4); encode(p + 16, h + 4, 16);
        put_long(h, sum(p + 8, 40)); encode(p + 48, h, 4);
        encode(p + 64, d, 512);
        put_long(h, sum(p + 64, 1024)); encode(p + 56, h, 4);
        for (i = 0; i < 1088; i++) if (i < 4 || i >= 8) {       /* a clock bit between two zeros */
            unsigned prev = p + i == raw ? 0 : p[(int)i - 1] & 1, v = p[i] & 0x55, w = v | prev << 8;
            p[i] = (uint8_t)(v | (~(w >> 1 | w << 1) & 0xAA));
        }
    }
}
static void decode_write(uint32_t from, uint32_t n)             /* the sectors in what was written */
{
    uint32_t i; int t = cyl * 2 + side;
    if (!adf) return;
    for (i = 0; i + 1084 <= n; i += 2) {
        const uint8_t *p = ram + CHIPA(from + i), *d;
        uint32_t h; int s; unsigned k;
        if (rd16(p) != 0x4489) continue;
        while (i + 1084 <= n && rd16(ram + CHIPA(from + i)) == 0x4489) i += 2;
        p = ram + CHIPA(from + i);
        h = (get_long(p) & 0x55555555) << 1 | (get_long(p + 4) & 0x55555555);
        s = (int)(h >> 8 & 255);
        if (h >> 24 != 0xFF || s > 10 || (int)(h >> 16 & 255) != t) continue;
        d = p + 56;
        for (k = 0; k < 512; k += 4) put_long(adf + t * 5632 + s * 512 + k, (get_long(d + k) & 0x55555555) << 1 | (get_long(d + 512 + k) & 0x55555555));
        i += 1080; floppy_dirty = 1;
    }
    raw_track = -1;
}
void floppy_ctl(uint32_t v)
{
    int was = last_prb;
    last_prb = (int)v;
    if (!floppy_on) return;
    if ((was & 8) && !(v & 8)) { motor = !(v & 128); selected = 1; if (motor) { idpos = 0; } else idpos = (idpos + 1) & 31; }
    if (v & 8) selected = 0;
    if (!selected) return;
    side = !(v & 4);
    if ((was & 1) && !(v & 1)) {                                /* a step */
        if (v & 2) { if (cyl) cyl--; } else if (cyl < 83) cyl++;
        if (adf) changed = 0;
    }
}
uint32_t floppy_pra(void)
{
    uint32_t v = 0x3C;
    if (!floppy_on || !selected) return v;
    if (changed || !adf) v &= ~4u;
    if (!cyl) v &= ~16u;
    if (motor ? adf != NULL : (idbits >> idpos & 1) == 0) v &= ~32u;
    return v;
}
void floppy_dsklen(uint32_t v)
{
    uint32_t was = dsklen;
    dsklen = v;
    if (!(v & 0x8000)) { if (busy) { busy = 0; ev_off(EV_DISK); } return; }
    if (!(was & 0x8000) || busy) return;
    if ((dmacon & 0x210) != 0x210) return;
    busy = 1;
    ev_set(EV_DISK, now() + ((v & 0x3FFF) * 113u + 4000) / SPEED);
}
void floppy_event(void)
{
    static uint32_t turn;
    uint32_t n = dsklen & 0x3FFF, i, at, wr = dsklen & 0x4000;
    if (!busy) return;
    busy = 0; dsklen = 0;
    if (!floppy_on || !selected || !motor || !adf) { return; }  /* no data ever comes */
    if (wr) { decode_write(dskpt, n * 2); dskpt += n * 2; intreq_set(INT_DSKBLK); return; }
    make_track();
    turn = (turn + 3 * 1088) % (11 * 1088); at = turn;          /* the disk has turned meanwhile */
    if (adkcon & 0x400) { for (i = 0; i < TRACK; i += 2) if (rd16(raw + (at + i) % TRACK) == dsksync) break; if (i >= TRACK) return; at = (at + i + 2) % TRACK; }
    for (i = 0; i < n; i++, at = (at + 2) % TRACK) wr16(ram + CHIPA(dskpt + i * 2), rd16(raw + at));
    mem_dirty(CHIPA(dskpt), n * 2 ? n * 2 : 1);
    dskpt += n * 2;
    intreq_set(INT_DSKSYN); intreq_set(INT_DSKBLK);
}
uint32_t floppy_dskbytr(void) { return (busy ? 0x4000u : 0) | 0x9000u | (raw[(now() / 57) % TRACK]); }
void floppy_state(state_fn *f)
{
    S_(dskpt); S_(dsksync); S_(cyl); S_(side); S_(motor); S_(selected); S_(changed); S_(last_prb); S_(dsklen); S_(busy); S_(idbits); S_(idpos); raw_track = -1;
}
