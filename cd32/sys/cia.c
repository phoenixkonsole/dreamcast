/* The two CIAs with what hangs on them: keyboard, joypads, mouse, and the wires of the floppy drive (floppy.c). */
#include "cd32.h"
typedef struct { uint16_t latch, count; uint8_t cr; uint32_t at; } timer;       /* at: when count was right */
static struct {
    timer t[2];
    uint8_t pra, prb, ddra, ddrb, icr, mask, sdr, irq;
    uint32_t tod, alarm, latched; uint8_t tod_on, tod_latch;
} K[2];
uint32_t pad[2], mouse_buttons;
int8_t pad_is_mouse;
static uint16_t potgo;
static uint8_t shift[2] = { 8, 8 };
static uint16_t mouse_xy;

static void flag(int c, int bits)
{
    K[c].icr |= (uint8_t)bits;
    if ((K[c].icr & K[c].mask & 31) && !K[c].irq) { K[c].irq = 1; intreq_set(c ? INT_EXTER : INT_PORTS); }
}
static void sync(int c)
{
    uint32_t t = now();
    int i, under = 0;
    for (i = 0; i < 2; i++) {
        timer *x = &K[c].t[i];
        uint32_t n;
        if (!(x->cr & 1)) { x->at = t; continue; }
        if (i && (x->cr & 0x60)) {                              /* counts the other one's underflows (or CNT: nothing does) */
            n = (x->cr & 0x60) >= 0x40 ? (uint32_t)under : 0; x->at = t;
        } else if (x->cr & 0x20) { x->at = t; continue; }       /* the first one counts CNT: nothing does */
        else { n = (t - x->at) / 5; x->at += n * 5; }
        if (n <= x->count) { x->count = (uint16_t)(x->count - n); continue; }
        n -= x->count + 1u;
        if (!i) under = 1 + (int)(x->cr & 8 ? 0 : n / (x->latch + 1u));
        if (x->cr & 8) { x->cr &= 0xFE; x->count = x->latch; } else x->count = (uint16_t)(x->latch - n % (x->latch + 1u));
        flag(c, 1 << i);
    }
}
static void plan(int c)                                         /* the next underflow that somebody notices */
{
    uint32_t best = 0; int any = 0, i;
    for (i = 0; i < 2; i++) {
        timer *x = &K[c].t[i];
        uint32_t at;
        if (!(x->cr & 1) || (x->cr & (i ? 0x60 : 0x20))) continue;
        if (!(K[c].mask >> i & 1) && !(!i && (K[c].t[1].cr & 0x41) == 0x41 && (K[c].mask & 2)) && !(x->cr & 8)) continue;
        if (!(K[c].mask >> i & 1) && (x->cr & 8) && !(!i && (K[c].t[1].cr & 0x41) == 0x41)) continue;
        at = x->at + (x->count + 1u) * 5;
        if (!any || (int32_t)(at - best) < 0) best = at;
        any = 1;
    }
    if (any) ev_set(EV_CIAA + c, best); else ev_off(EV_CIAA + c);
}
void cia_event(int c) { sync(c); plan(c); }
void cia_tod(int c)
{
    if (!K[c].tod_on) return;
    K[c].tod = (K[c].tod + 1) & 0xFFFFFF;
    if (K[c].tod == K[c].alarm) flag(c, 4);
}

/* ---- keyboard: one key at a time, the next when the computer has shaken hands */
static uint8_t keys[32]; static unsigned kput, kget; static uint8_t kwait;
void key_send(int code) { if (kput - kget < 32) keys[kput++ & 31] = (uint8_t)code; if (!kwait && !(ev_on >> EV_KEY & 1)) ev_set(EV_KEY, now() + 500); }
void key_event(void)
{
    if (kwait) { if (++kwait > 8) kwait = 0; else { ev_set(EV_KEY, clk + 35000); return; } }
    if (kput == kget) return;
    { uint8_t k = keys[kget++ & 31]; K[0].sdr = (uint8_t)~(k << 1 | k >> 7); }
    kwait = 1; flag(0, 8);
    ev_set(EV_KEY, clk + 35000);
}

/* ---- controllers */
static int pad_shifts(int p) { return (potgo >> (p ? 12 : 8) & 3) == 2; }        /* pin 5 is held low: the pad gives its buttons one by one */
static int red(int p) { return !p && pad_is_mouse ? (int)(mouse_buttons & 1) : (pad[p] & P_RED) != 0; }
void mouse_move(int dx, int dy)
{ mouse_xy = (uint16_t)(((mouse_xy + (unsigned)dy * 256) & 0xFF00) | ((mouse_xy + (unsigned)dx) & 0xFF)); }
uint32_t joydat_r(int p)
{
    uint32_t b, v = 0;
    if (!p && pad_is_mouse) return mouse_xy;
    b = pad[p];
    if (b & P_RIGHT) v |= 2; if (b & P_LEFT) v |= 0x200;
    if (!!(b & P_DOWN) ^ !!(b & P_RIGHT)) v |= 1;
    if (!!(b & P_UP) ^ !!(b & P_LEFT)) v |= 0x100;
    return v;
}
uint32_t potgor_r(void)
{
    static const uint16_t order[7] = { P_BLUE, P_RED, P_YELLOW, P_GREEN, P_FFW, P_REW, P_PLAY };
    uint32_t v = 0; int p;
    for (p = 0; p < 2; p++) {
        int s = p ? 12 : 8, g = potgo >> s & 15, y, x;
        if (!p && pad_is_mouse) { y = !(mouse_buttons & 2); x = 1; }
        else if (pad_shifts(p)) { y = shift[p] >= 2 ? !(pad[p] & order[8 - shift[p]]) : shift[p]; x = 0; }
        else { y = !(pad[p] & P_BLUE); x = 1; }
        if ((g & 8) && !(g & 4)) y = 0;                         /* the computer holds the line down */
        if ((g & 2) && !(g & 1)) x = 0;
        v |= (uint32_t)(y << 2 | x) << s;
    }
    return v | (potgo & 0xAA00 ? 0 : 0);
}
void potgo_w(uint32_t v)
{
    int p;
    potgo = (uint16_t)v;
    for (p = 0; p < 2; p++) if (!pad_shifts(p)) shift[p] = 8;
}
static void fire_lines(uint8_t was, uint8_t is, uint8_t ddr)
{ int p; for (p = 0; p < 2; p++) if ((ddr >> (6 + p) & 1) && pad_shifts(p) && !(was >> (6 + p) & 1) && (is >> (6 + p) & 1) && shift[p]) shift[p]--; }

/* ---- registers. CIA-A lies on the odd addresses, CIA-B on the even ones */
uint32_t cia_r(uint32_t a)
{
    int c, r = a >> 8 & 15;
    uint32_t v;
    if ((a & 1) && !(a & 0x1000)) c = 0; else if (!(a & 1) && !(a & 0x2000)) c = 1; else return 0xFF;
    switch (r) {
    case 0:
        if (c) return (K[1].pra & K[1].ddra) | (0xFF & ~K[1].ddra);
        v = floppy_pra() | 0xC3; if (red(0)) v &= ~0x40u; if (red(1)) v &= ~0x80u;
        return (v & ~K[0].ddra) | (K[0].pra & K[0].ddra);
    case 1: return c ? K[1].prb : (K[0].prb & K[0].ddrb) | (0xFF & ~K[0].ddrb);
    case 2: return K[c].ddra;
    case 3: return K[c].ddrb;
    case 4: sync(c); return K[c].t[0].count & 255;
    case 5: sync(c); return K[c].t[0].count >> 8;
    case 6: sync(c); return K[c].t[1].count & 255;
    case 7: sync(c); return K[c].t[1].count >> 8;
    case 8: v = K[c].tod_latch ? K[c].latched : K[c].tod; K[c].tod_latch = 0; return v & 255;
    case 9: return (K[c].tod_latch ? K[c].latched : K[c].tod) >> 8 & 255;
    case 10: if (!(K[c].t[1].cr & 128)) { K[c].tod_latch = 1; K[c].latched = K[c].tod; } return (K[c].tod_latch ? K[c].latched : K[c].tod) >> 16;
    case 11: return 0;
    case 12: return K[c].sdr;
    case 13:
        sync(c);
        v = K[c].icr | (K[c].irq ? 128u : 0); K[c].icr = 0; K[c].irq = 0; plan(c);
        return v;
    case 14: sync(c); return K[c].t[0].cr;
    default: sync(c); return K[c].t[1].cr;
    }
}
void cia_w(uint32_t a, uint32_t v)
{
    int c, r = a >> 8 & 15, i;
    if ((a & 1) && !(a & 0x1000)) c = 0; else if (!(a & 1) && !(a & 0x2000)) c = 1; else return;
    switch (r) {
    case 0: if (!c) { fire_lines(K[0].pra | (uint8_t)~K[0].ddra, (uint8_t)v, K[0].ddra); if ((K[0].pra ^ v) & 1) cd_mute(!(v & 1)); } K[c].pra = (uint8_t)v; return;
    case 1: K[c].prb = (uint8_t)v; if (c) floppy_ctl(v); return;
    case 2: K[c].ddra = (uint8_t)v; return;
    case 3: K[c].ddrb = (uint8_t)v; return;
    case 4: case 6: K[c].t[(r - 4) >> 1].latch = (uint16_t)((K[c].t[(r - 4) >> 1].latch & 0xFF00) | v); return;
    case 5: case 7:
        i = (r - 5) >> 1; sync(c);
        K[c].t[i].latch = (uint16_t)((K[c].t[i].latch & 255) | v << 8);
        if (!(K[c].t[i].cr & 1)) { K[c].t[i].count = K[c].t[i].latch; if (K[c].t[i].cr & 8) { K[c].t[i].cr |= 1; K[c].t[i].at = now(); } }
        plan(c); return;
    case 8: case 9: case 10: {
        uint32_t *t = K[c].t[1].cr & 128 ? &K[c].alarm : &K[c].tod; int s = (r - 8) * 8;
        *t = (*t & ~(255u << s)) | v << s;
        if (t == &K[c].tod) K[c].tod_on = r == 8;
        return; }
    case 12: K[c].sdr = (uint8_t)v; return;
    case 13:
        sync(c);
        if (v & 128) K[c].mask |= v & 31; else K[c].mask &= (uint8_t)~(v & 31);
        flag(c, 0); plan(c); return;
    case 14: case 15:
        i = r - 14; sync(c);
        if (!c && !i && (K[0].t[0].cr & 0x40) && !(v & 0x40) && kwait) { kwait = 0; if (kput != kget) ev_set(EV_KEY, now() + 2000); }
        if (v & 16) K[c].t[i].count = K[c].t[i].latch;
        if ((v & 1) && !(K[c].t[i].cr & 1)) K[c].t[i].at = now();
        K[c].t[i].cr = (uint8_t)(v & 0xEF);
        plan(c); return;
    }
}
int cia_line(int c) { return K[c].irq; }
void cia_index(void) { flag(1, 16); }                           /* the floppy's index hole */
void cia_reset(void)
{
    int c;
    memset(K, 0, sizeof K);
    for (c = 0; c < 2; c++) { K[c].t[0].latch = K[c].t[1].latch = K[c].t[0].count = K[c].t[1].count = 0xFFFF; K[c].tod_on = 1; K[c].prb = 0xFF; }
    K[1].pra = 0xFF; kput = kget = 0; kwait = 0; potgo = 0; shift[0] = shift[1] = 8;
}
void cia_state(state_fn *f) { S_(K); S_(potgo); S_(shift); S_(mouse_xy); S_(keys); S_(kput); S_(kget); S_(kwait); }
