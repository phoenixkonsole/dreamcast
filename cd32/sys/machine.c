/* The clock of the machine, the memory map and what happens when. */
#include "cd32.h"
uint32_t clk, clk_end, frames, bus_unknown;
cpu_state cs;
int fast_on = 1, ntsc;
uint32_t ev_at[EV_N], ev_on;
static int stop_frame;
static uint8_t board_done, overlay_seen;

void ev_set(int ev, uint32_t at)
{
    ev_at[ev] = at; ev_on |= 1u << ev;
    if (cpu_left > 0 && (int32_t)(at - clk_end) < 0) {          /* in the midst of a slice of the CPU: it gets shorter */
        int32_t d = (int32_t)(clk_end - at), l = cpu_left >> 2;
        if (d > l) d = l;
        clk_end -= (uint32_t)d; cpu_left -= d << 2;
    }
}
void cpu_cut(void) { if (cpu_left > 0) { clk_end = now(); cpu_left &= 3; if (cpu_left) cpu_left = 0; } }

void machine_frame(void)
{
    stop_frame = 0;
    while (!stop_frame) {
        uint32_t t = 0x7FFFFFFF, m, due;
        int i;
        for (m = ev_on; m; m &= m - 1) { uint32_t d = ev_at[i = __builtin_ctz(m)] - clk; if ((int32_t)d < 0) d = 0; if (d < t) t = d; }
        if (t) {
            int over = cpu_left;                                /* what the last block took too much */
            clk_end = clk + t; cpu_left = (int)(t << 2) + over;
            if (cpu_left > 0) cpu_run();
            clk = clk_end;
        }
        for (due = 0, m = ev_on; m; m &= m - 1) { i = __builtin_ctz(m); if ((int32_t)(ev_at[i] - clk) <= 0) due |= 1u << i; }
        ev_on &= ~due;
        for (; due; due &= due - 1) switch (i = __builtin_ctz(due)) {
            case EV_LINE: chip_line(); if (!vpos) { frames++; stop_frame = 1; } break;
            case EV_COP: copper_event(); break;
            case EV_BLT: blit_event(); break;
            case EV_CIAA: cia_event(0); break;
            case EV_CIAB: cia_event(1); break;
            case EV_AKIKO: akiko_event(); break;
            case EV_DISK: floppy_event(); break;
            case EV_KEY: key_event(); break;
            case EV_IRQ: irq_update(); break;
            default: paula_event(i - EV_AUD);
        }
    }
}

/* ---- the board with the fast memory: it is found by AutoConfig at E80000 */
static const uint8_t *board(void)
{
    static uint8_t b[64];
    /* type: Zorro II memory, free for the system; size code 6: 2 MB, 7: 4 MB, 0: 8 MB */
    unsigned size = FAST_SIZE == 0x200000 ? 6 : FAST_SIZE == 0x400000 ? 7 : 0;
    static const uint8_t head[14] = { 0, 1, 0xC0, 0, 0x07, 0xDB, 0, 0, 0, 1 };
    int i;
    for (i = 0; i < 16; i++) {
        uint8_t v = i < 14 ? head[i] : 0;
        if (!i) v = (uint8_t)(0xE0 | size); else v = (uint8_t)~v;
        b[i * 4] = v & 0xF0; b[i * 4 + 2] = (uint8_t)(v << 4);
    }
    return b;
}
static uint32_t acia_r(uint32_t a) { return fast_on && !board_done && (a & 0xFFFF) < 0x40 ? board()[a & 0x3E] : (a & 0xFFFF) < 0x40 ? 0xFF : 0; }

uint32_t bus_r(uint32_t a, int z)
{
    a &= 0xFFFFFF;
    if (a < RAM_SIZE && (a < CHIP_SIZE || board_done)) {    /* an odd address, or a long one on half */
        const uint8_t *p = ram + a;
        return z == 2 ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3] : z ? (uint32_t)p[0] << 8 | p[1] : p[0];
    }
    if (a >= 0xF80000 || (a >= 0xE00000 && a < 0xE80000)) {
        const uint8_t *p = (a >= 0xF80000 ? rom : ext) + (a & (ROM_SIZE - 1));
        return z == 2 ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3] : z ? (uint32_t)p[0] << 8 | p[1] : p[0];
    }
    cpu_left -= 4;
    if (a >= 0xDFF000 && a < 0xE00000) {
        cpu_left -= 4;
        if (z == 2) { uint32_t v = custom_r(a & 0x1FE) << 16; return v | custom_r((a + 2) & 0x1FE); }
        { uint32_t v = custom_r(a & 0x1FE); return z ? v : a & 1 ? v & 255 : v >> 8; }
    }
    if (a >= 0xB80000 && a < 0xB90000) return akiko_r(a & 0xFFFF, z);
    if ((a >> 16) == 0xBF) {
        cpu_left -= 12;
        if (z == 2) return bus_r(a, 1) << 16 | bus_r(a + 2, 1);
        if (z == 1) return cia_r(a & ~1u) << 8 | cia_r(a | 1);
        return cia_r(a);
    }
    if ((a >> 16) == 0xE8) { uint32_t v = acia_r(a); return z == 2 ? v << 24 | acia_r(a + 1) << 16 | acia_r(a + 2) << 8 : z ? v << 8 : v; }
    if (a < 0x200000 + 0x800000 && a >= 0x200000) return 0;
    bus_unknown++;
    return 0;
}
void bus_w(uint32_t a, uint32_t v, int z)
{
    a &= 0xFFFFFF;
    if (a < RAM_SIZE && (a < CHIP_SIZE || board_done)) {
        uint8_t *p = ram + a;
        mem_dirty(a, 1u << z);
        if (z == 2) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
        else if (z) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; } else *p = (uint8_t)v;
        return;
    }
    cpu_left -= 4;
    if (a >= 0xDFF000 && a < 0xE00000) {
        cpu_left -= 4;
        if (z == 2) { custom_w(a & 0x1FE, v >> 16); custom_w((a + 2) & 0x1FE, v & 0xFFFF); }
        else custom_w(a & 0x1FE, z ? v & 0xFFFF : (v & 255) * 0x101);
        return;
    }
    if (a >= 0xB80000 && a < 0xB90000) { akiko_w(a & 0xFFFF, v, z); return; }
    if ((a >> 16) == 0xBF) {
        cpu_left -= 12;
        if (z == 2) { bus_w(a, v >> 16, 1); bus_w(a + 2, v, 1); }
        else if (z) { cia_w(a & ~1u, v >> 8 & 255); cia_w(a | 1, v & 255); }
        else cia_w(a, v & 255);
        return;
    }
    if ((a >> 16) == 0xE8) { unsigned r = a & 0xFF; if (fast_on && !board_done && (r == 0x48 || r == 0x4C)) { board_done = 1; if (r == 0x48) cpu_top(RAM_SIZE); } return; }
    bus_unknown++;
}
int board_ready(void) { return board_done; }

void machine_reset(void)
{
    clk = clk_end = 0; cpu_left = 0; ev_on = 0; board_done = 0; overlay_seen = 0;
    chip_reset(); paula_reset(); cia_reset(); floppy_reset(); akiko_reset();
    cpu_reset();
}
