/* Akiko, the chip only the CD32 has: chunky to planar, the 1 KB for saved games, and the CD drive.
 * What the drive answers was looked up in WinUAE's akiko.cpp (Toni Wilen, GPL v2 or later) and AROS' cd32.c. */
#include "cd32.h"
enum { I_SUB = 1u << 31, I_XMIT = 1 << 30, I_RECV = 1 << 29, I_RXDONE = 1 << 28, I_TXDONE = 1 << 27, I_PBX = 1 << 26, I_OVER = 1 << 25 };
enum { F_SUB = 1u << 31, F_TXD = 1 << 30, F_RXD = 1 << 29, F_CAS = 1 << 28, F_PBX = 1 << 27, F_ENABLE = 1 << 26 };
#define TICK (LINE_CCK * 2)
uint8_t nvram[1024]; int nvram_dirty, cd_read_sector;

/* ---- chunky to planar */
static uint32_t c2p_in[8], c2p_out[8]; static int c2p_w, c2p_r;
static void c2p(void)                                           /* eight long words of pixels to eight planes of 32 */
{
    int p, i;
    memset(c2p_out, 0, sizeof c2p_out);
    for (i = 0; i < 4; i++) {                                   /* eight pixels: a matrix of bits, turned over */
        uint32_t x = c2p_in[i * 2], y = c2p_in[i * 2 + 1], t;
        t = (x ^ x >> 7) & 0x00AA00AA; x ^= t ^ t << 7; t = (y ^ y >> 7) & 0x00AA00AA; y ^= t ^ t << 7;
        t = (x ^ x >> 14) & 0x0000CCCC; x ^= t ^ t << 14; t = (y ^ y >> 14) & 0x0000CCCC; y ^= t ^ t << 14;
        t = (x & 0xF0F0F0F0) | (y >> 4 & 0x0F0F0F0F); y = (x << 4 & 0xF0F0F0F0) | (y & 0x0F0F0F0F); x = t;
        for (p = 0; p < 4; p++) { c2p_out[7 - p] |= (x >> (24 - p * 8) & 255) << (24 - i * 8); c2p_out[3 - p] |= (y >> (24 - p * 8) & 255) << (24 - i * 8); }
    }
}

/* ---- the EEPROM on its two wires: a 24C08 */
static struct { uint8_t scl, sda, dir, lines, out, state, bits, byte, dev; uint16_t addr; } E;
enum { S_IDLE, S_DEV, S_ADDR, S_WRITE, S_READ };
static void i2c(int scl, int sda)
{
    if (E.scl && scl && E.sda != sda) {                         /* start or stop */
        E.state = sda ? S_IDLE : S_DEV; E.bits = 0; E.byte = 0; E.out = 1;
    } else if (!E.scl && scl && E.state != S_IDLE) {            /* a bit is taken with the rising clock */
        if (E.bits < 8) { if (E.state != S_READ) E.byte = (uint8_t)(E.byte << 1 | sda); E.bits++; }
        else {                                                  /* the ninth: who got the byte says so */
            if (E.state == S_READ && sda) E.state = S_IDLE;
            E.bits = 9;
        }
    } else if (E.scl && !scl) {
        if (E.bits == 8) {
            switch (E.state) {
            case S_DEV: E.dev = E.byte; E.out = (E.byte & 0xF0) != 0xA0; if (E.out) E.state = S_IDLE; else E.addr = (uint16_t)((E.addr & 0xFF) | (E.byte & 6) << 7); break;
            case S_ADDR: E.addr = (uint16_t)((E.addr & 0x300) | E.byte); E.out = 0; break;
            case S_WRITE: if (nvram[E.addr] != E.byte) { nvram[E.addr] = E.byte; nvram_dirty = 1; } E.addr = (uint16_t)((E.addr & 0x3F0) | ((E.addr + 1) & 15)); E.out = 0; break;
            case S_READ: E.out = 1; break;
            }
        } else if (E.bits == 9) {
            E.bits = 0; E.out = 1;
            if (E.state == S_DEV) E.state = E.dev & 1 ? S_READ : S_ADDR; else if (E.state == S_ADDR) E.state = S_WRITE;
            if (E.state == S_READ) { E.byte = nvram[E.addr]; E.addr = (E.addr + 1) & 1023; E.out = E.byte >> 7; }
            else E.byte = 0;
        } else if (E.state == S_READ && E.bits) E.out = E.byte >> (7 - E.bits) & 1;
    }
    E.scl = (uint8_t)scl; E.sda = (uint8_t)sda;
}

/* ---- the drive */
static struct {
    uint32_t req, ena, data, misc, flags, pbx;
    uint8_t subofs, tx, rx, txcmp, rxcmp, last, door, playing, paused, started, media, speed;
    uint8_t cmd[16], res[32]; int ncmd, nres, ires, active, wait_tx, wait_rx;
    int32_t pos, count, toc_at, audio;                          /* audio: >0 soon playing, -1 over, -3 did not start */
    uint32_t next_sector, next_frame, seek; uint32_t play_end;
} D;
int akiko_irq(void) { return (D.req & D.ena) != 0; }
#ifdef CD32_TRACE
#include <stdio.h>
#include <stdlib.h>
#define CDLOG(...) do { if (getenv("CDLOG")) fprintf(stderr, __VA_ARGS__); } while (0)
#else
#define CDLOG(...) (void)0
#endif
static void status(uint32_t b) { D.req |= b; if (D.req & D.ena) intreq_set(INT_PORTS); }
static uint8_t bcd(unsigned v) { return (uint8_t)(v / 10 << 4 | v % 10); }
static unsigned unbcd(unsigned v) { return (v >> 4) * 10 + (v & 15); }
static void put_msf(uint8_t *p, uint32_t f) { p[0] = bcd(f / 4500); p[1] = bcd(f / 75 % 60); p[2] = bcd(f % 75); }
static int32_t get_msf(const uint8_t *p) { return (int32_t)((unbcd(p[0]) * 60 + unbcd(p[1])) * 75 + unbcd(p[2])) - 150; }
static void answer(int n)
{
    uint8_t s = 0xFF; int i;
    if (n <= 0) { status(I_XMIT); return; }
    for (i = 0; i < n; i++) s = (uint8_t)(s - D.res[i]);
    CDLOG("%u -> %02x %02x %02x (%d) rx %02x cmp %02x flags %08x ena %08x\n", clk, D.res[0], D.res[1], D.res[2], n, D.rx, D.rxcmp, D.flags, D.ena);
    D.res[n] = s; D.nres = n + 1; D.ires = 0; status(I_RECV);
}
static void toc_entry(int e, uint8_t *d)                        /* A0, the tracks, A1, A2: who waits for A2 has the tracks by then */
{
    memset(d, 0, 13);
    e = !e ? 0 : e <= toc.n ? e + 2 : e - toc.n;
    if (e < 3) {
        d[1] = (uint8_t)(1 | (toc.t[e == 1 ? toc.n - 1 : 0].ctl << 4)); d[3] = (uint8_t)(0xA0 + e);
        if (e == 2) put_msf(d + 8, toc.leadout + 150); else d[8] = bcd((unsigned)toc.t[e ? toc.n - 1 : 0].track);
    } else { const cd_track *t = &toc.t[e - 3]; d[1] = (uint8_t)(1 | t->ctl << 4); d[3] = bcd((unsigned)t->track); put_msf(d + 8, t->lba + 150); }
}
static const cd_track *track_at(uint32_t lba) { int i; for (i = toc.n; i--; ) if (lba >= toc.t[i].lba) return &toc.t[i]; return &toc.t[0]; }
static int subq(uint8_t *d)
{
    uint32_t at = 0; const cd_track *t;
    memset(d, 0, 13);
    if (!cd_present || !D.playing || !cd_playing(&at)) return 0;
    t = track_at(at);
    d[1] = (uint8_t)(1 | t->ctl << 4); d[2] = bcd((unsigned)t->track); d[3] = 1; put_msf(d + 4, at - t->lba); put_msf(d + 8, at + 150);
    return 1;
}
static void stop_audio(void) { cd_stop(); D.playing = D.paused = 0; }
static void command(void)
{
    static const char firm[18] = "CHINON  O-658-2 24";
    uint8_t c = D.cmd[0], sum = 0; int i, n = D.ncmd;
    for (i = 0; i < n; i++) sum = (uint8_t)(sum + D.cmd[i]);
    CDLOG("%u <- %02x %02x %02x (%d) sum %02x flags %08x\n", clk, D.cmd[0], D.cmd[1], D.cmd[2], n, sum, D.flags);
    D.ncmd = 0; memset(D.res, 0, sizeof D.res); D.res[0] = c;
    if (sum != 0xFF) { D.res[0] = (c & 0xF0) | 5; D.res[1] = 0x88 | D.door; answer(2); return; }
    switch (c & 15) {
    case 0: answer(1); return;
    case 1: D.audio = 0; D.res[1] = cd_present ? 0 : 0xF8 | D.door; if (cd_present) stop_audio(); answer(2); return;
    case 2: case 3:
        if ((c & 15) == 2) { D.audio = 0; D.toc_at = -1; }
        if (!cd_present) { D.res[1] = 0xF8 | D.door; answer(2); return; }
        D.res[1] = (D.playing ? 8 : 0) | D.door;
        if (D.paused != ((c & 15) == 2)) { D.paused = (c & 15) == 2; if (D.playing) cd_pause(D.paused); }
        answer(2); return;
    case 4: {
        int32_t from = get_msf(D.cmd + 1), to = get_msf(D.cmd + 4);
        if (D.playing) stop_audio();
        D.paused = 0; D.speed = D.cmd[8] & 0x40 ? 2 : 1;
        if (!cd_present) { D.res[1] = 1; answer(2); return; }
        if (D.cmd[7] & 0x80) {
            int32_t far_ = from - (D.pos + D.count); if (far_ < 0) far_ = -far_;
            D.pos = from; D.count = 0; D.res[1] = 2;
            D.seek = clk + (far_ < 100 ? LINE_CCK * 20u : LINE_CCK * (300u + (uint32_t)far_ / 100));
            cd_ahead((uint32_t)from);
        } else if (from < 0) D.toc_at = 0;
        else {
            D.toc_at = -1; D.res[1] = 0x42; D.playing = 1;
            if (track_at((uint32_t)from)->ctl & 4 && track_at((uint32_t)from + 150)->ctl & 4) D.audio = -3;
            else { if (track_at((uint32_t)from)->ctl & 4) from = (int32_t)track_at((uint32_t)from + 150)->lba; D.play_end = (uint32_t)to; cd_play((uint32_t)from, (uint32_t)to); D.audio = 40; }
        }
        answer(2); return; }
    case 5: if (D.cmd[1] & 0x80) { D.res[1] = D.cmd[1] & 1; answer(2); } else answer(0); return;
    case 6: subq(D.res + 2); answer(15); return;
    case 7: D.res[1] = D.door; memcpy(D.res + 2, firm, 18); D.started = 2; answer(20); return;
    }
    answer(0);
}
static void work(void)
{
    static const int8_t len[16] = { 1, 2, 1, 1, 12, 2, 1, 1, 4, 1, 2, -1, -1, -1, -1, -1 };
    /* answers to memory */
    if (D.nres && (D.flags & F_RXD) && D.rx != D.rxcmp && D.wait_rx <= 0) {
        while (D.ires < D.nres) {
            uint32_t q = (D.misc + D.rx) & (RAM_SIZE - 1);
            ram[q] = D.last = D.res[D.ires++]; mem_dirty(q, 1); D.rx++;
            if (D.rx == D.rxcmp) { status(I_RXDONE); break; }
        }
        if (D.ires == D.nres) { D.nres = 0; D.req &= ~(uint32_t)I_RECV; status(I_XMIT); }
    }
    /* commands from memory */
    while ((D.flags & F_TXD) && !(D.flags & F_ENABLE) && D.tx != D.txcmp && D.wait_tx <= 0 && D.started && !D.active && !D.nres) {
        int n;
        D.cmd[D.ncmd++ & 15] = ram[(D.misc + 0x200 + D.tx) & (RAM_SIZE - 1)]; D.tx++;
        n = len[D.cmd[0] & 15];
        if ((D.cmd[0] & 15) == 1) n = 1;
        if (n < 0 || D.ncmd > n) { if (n < 0) D.ncmd = 1; D.active = 2; }
        if (D.tx == D.txcmp) status(I_TXDONE);
    }
    if (D.active && !--D.active) command();
}
static void sub_out(uint32_t lba)
{
    uint8_t q[13], sub[96]; int i; uint32_t a; const cd_track *t = track_at(lba); unsigned crc = 0;
    memset(q, 0, sizeof q); memset(sub, 0, sizeof sub);
    q[0] = (uint8_t)(1 | t->ctl << 4); q[1] = bcd((unsigned)t->track); q[2] = 1; put_msf(q + 3, lba - t->lba); put_msf(q + 7, lba + 150);
    for (i = 0; i < 80; i++) { unsigned b = (q[i >> 3] >> (7 - (i & 7)) & 1) ^ crc >> 15; crc = (crc << 1 ^ (b ? 0x1021 : 0)) & 0xFFFF; }
    crc ^= 0xFFFF; q[10] = (uint8_t)(crc >> 8); q[11] = (uint8_t)crc;
    for (i = 0; i < 96; i++) sub[i] = (uint8_t)((q[i >> 3] >> (7 - (i & 7)) & 1) << 6);
    D.subofs = D.subofs >= 128 ? 0 : 128;
    a = (D.misc + 0x100 + D.subofs) & (RAM_SIZE - 1) & ~3u;
    memcpy(ram + a, sub, 96); wr32(ram + a + 96, 0xFFFF0000); mem_dirty(a, 100);
    D.subofs = (uint8_t)(D.subofs + 100); status(I_SUB);
}
static void read_sector(void)
{
    static uint8_t raw[2352] __attribute__((aligned(32)));
    int slot, r; uint32_t a, lba = (uint32_t)(D.pos + D.count);
    if (!(D.flags & F_ENABLE) || !(D.flags & F_PBX) || !D.pbx || D.pos < 0) return;
    r = cd_sector(lba, raw);
    if (r <= 0) return;
    slot = 31 - __builtin_clz(D.pbx);
    cd_read_sector = (int)lba;
    raw[0] = raw[1] = raw[2] = 0; raw[3] = D.count & 31;
    a = (D.data + (uint32_t)slot * 4096) & (RAM_SIZE - 1);
    memcpy(ram + a, raw, 2352); memset(ram + a + 0xC00, 0, 146); mem_dirty(a, 0xC92);
    D.pbx &= ~(1u << slot); D.count++;
    status(I_PBX);
    if (D.flags & F_SUB) sub_out(lba);
}
void akiko_event(void)
{
    uint32_t t = clk, sector = 3546895 / 75 / (D.speed == 2 ? 2 : 1);
    int frame = 0;
    ev_set(EV_AKIKO, clk + TICK);
    if (D.wait_tx > 0) D.wait_tx -= 2; if (D.wait_rx > 0) D.wait_rx -= 2;
    if ((int32_t)(t - D.next_sector) >= 0 && (int32_t)(t - D.seek) >= 0) { read_sector(); D.next_sector += sector; if ((int32_t)(t - D.next_sector) > (int32_t)sector) D.next_sector = t + sector; }
    if ((int32_t)(t - D.next_frame) >= 0) {
        D.next_frame = t + sector; frame = 1;
        if (D.playing == 2 && !D.paused) { uint32_t at; if (!cd_playing(&at)) D.audio = -1; else if (D.flags & F_SUB) sub_out(at); }
    }
    work();
    if (D.nres) return;
    if (!D.started) { D.started = 1; if (cd_present) { memset(D.res, 0, sizeof D.res); D.res[0] = 0x0A; D.res[1] = 0x83; answer(2); } return; }
    if (D.started < 2 || D.active || D.ncmd) return;
    memset(D.res, 0, sizeof D.res);
    if (D.media) { D.media = 0; D.res[0] = 0x0A; D.res[1] = cd_present ? 0x83 : 0x80; answer(2); return; }
    if (D.audio > 1) D.audio--;
    if (D.audio == 1) { if (D.playing == 1) { D.res[0] = 4; D.res[1] = 8 | 2 | D.door; answer(2); } D.playing = 2; D.audio = 0; return; }
    if (D.audio == -1) { stop_audio(); D.audio = 0; D.res[0] = 4; D.res[1] = D.door; answer(2); return; }
    if (D.audio == -3) { D.audio = 0; D.playing = 0; D.res[0] = 4; D.res[1] = 0x80 | D.door; answer(2); return; }
    if (D.toc_at >= 0 && frame) {                               /* each entry three times, one a frame */
        D.res[0] = 6; D.res[1] = 0x0A;
        if (!cd_present || !toc.n) { D.res[1] = 0x80 | D.door; D.toc_at = -1; answer(15); return; }
        toc_entry(D.toc_at / 3, D.res + 2);
        D.res[6] = 0x99; D.res[7] = bcd(24 + (unsigned)D.toc_at / 75 % 60); D.res[8] = bcd((unsigned)D.toc_at % 75);
        if (++D.toc_at / 3 >= toc.n + 3) D.toc_at = -1;
        answer(15);
    }
}
void akiko_media(int present) { cd_present = present; D.media = 1; D.pos = -1; D.count = 0; D.toc_at = -1; if (D.playing) stop_audio(); D.audio = 0; }

/* ---- registers */
static uint32_t rb(uint32_t a)
{
    a &= 0x3F;
    switch (a & 0x3C) {
    case 0x00: return 0xC0CACAFE >> (24 - (a & 3) * 8) & 255;
    case 0x04: return D.req >> (24 - (a & 3) * 8) & 255;
    case 0x08: case 0x0C: return D.ena >> (24 - (a & 3) * 8) & 255;
    case 0x10: case 0x14: case 0x18: case 0x1C: return (a & 3) == 0 ? D.subofs : (a & 3) == 1 ? D.tx : (a & 3) == 2 ? D.rx : 0;
    case 0x20: return a & 2 ? 0 : D.pbx >> (a & 1 ? 0 : 8) & 255;
    case 0x24: return D.flags >> (24 - (a & 3) * 8) & 255;
    case 0x28:
        if (a & 3) return 0;
        if (!(D.flags & F_RXD) && D.ires < D.nres) { D.last = D.res[D.ires++]; if (D.ires == D.nres) { D.nres = 0; D.req &= ~(uint32_t)I_RECV; status(I_XMIT); } }
        else D.req &= ~(uint32_t)I_RECV;
        return D.last;
    case 0x30: if (a == 0x30) return (E.scl ? 0x80 : 0) | (E.sda & E.out ? 0x40 : 0); return a == 0x32 ? E.dir : 0;
    }
    return 0;
}
static void put(uint32_t *p, unsigned o, uint32_t v) { *p = (*p & ~(255u << (24 - o * 8))) | v << (24 - o * 8); }
static void wb(uint32_t a, uint32_t v)
{
    a &= 0x3F; v &= 255;
    switch (a & 0x3C) {
    case 0x08: put(&D.ena, a & 3, v); D.ena &= 0xFF000000; if (akiko_irq()) intreq_set(INT_PORTS); return;
    case 0x10: put(&D.data, a & 3, v); D.data &= 0xFFF000; return;
    case 0x14: put(&D.misc, a & 3, v); D.misc &= 0xFFFC00; return;
    case 0x18: if (a == 0x18) D.req &= ~I_SUB; return;
    case 0x1C:
        if (a == 0x1D) { D.req &= ~(uint32_t)I_TXDONE; D.txcmp = (uint8_t)v; D.wait_tx = 3; }
        else if (a == 0x1F) { D.req &= ~(uint32_t)I_RXDONE; D.rxcmp = (uint8_t)v; D.wait_rx = 3; }
        return;
    case 0x20: if (a & 2) return; D.pbx |= v << (a & 1 ? 0 : 8); if (!(D.flags & F_PBX)) D.pbx = 0; D.req &= ~(uint32_t)I_PBX; return;
    case 0x24: {
        uint32_t was = D.flags;
        put(&D.flags, a & 3, v);
        if ((D.flags & F_ENABLE) && !(was & F_ENABLE)) { D.count = 0; D.req &= ~(uint32_t)I_OVER; }
        if (!(D.flags & F_PBX)) D.pbx = 0;
        D.flags &= 0xFF800000; return; }
    case 0x28: if (a == 0x28 && !(D.flags & F_TXD)) { D.req &= ~(uint32_t)I_XMIT; if (D.started && !D.active && !D.nres) { static const int8_t len[16] = { 1, 2, 1, 1, 12, 2, 1, 1, 4, 1, 2, -1, -1, -1, -1, -1 }; int n; D.cmd[D.ncmd++ & 15] = (uint8_t)v; n = len[D.cmd[0] & 15]; if (n < 0 || D.ncmd > n) D.active = 2; else status(I_XMIT); } } return;
    case 0x30:
        if (a == 0x30) E.lines = (uint8_t)v; else if (a == 0x32) E.dir = (uint8_t)v; else break;     /* a line that is no output is pulled up */
        i2c(E.dir & 0x80 ? E.lines >> 7 : 1, E.dir & 0x40 ? E.lines >> 6 & 1 : 1);
        return;
    }
}
uint32_t akiko_r(uint32_t a, int z)
{
    uint32_t v = 0; int i;
    if (a >= 0x8000) return 0;
    if ((a & 0x3C) == 0x38) {
        if (c2p_r < 0) { c2p(); c2p_r = 0; }
        c2p_w = 0; v = c2p_out[c2p_r];
        if (z == 2) { c2p_r = (c2p_r + 1) & 7; return v; }
        v = z ? (a & 2 ? v & 0xFFFF : v >> 16) : v >> (24 - (a & 3) * 8) & 255;
        if ((a & 3) + (1u << z) == 4) c2p_r = (c2p_r + 1) & 7;
        return v;
    }
    for (i = 0; i < 1 << z; i++) v = v << 8 | rb(a + (uint32_t)i);
    return v;
}
void akiko_w(uint32_t a, uint32_t v, int z)
{
    int i;
    if (a >= 0x8000) return;
    if ((a & 0x3C) == 0x38) {
        c2p_r = -1;
        if (z == 2) { c2p_in[c2p_w] = v; c2p_w = (c2p_w + 1) & 7; return; }
        { int s = (int)(4 - (a & 3) - (1u << z)) * 8; uint32_t m = (z ? 0xFFFFu : 255u) << s; c2p_in[c2p_w] = (c2p_in[c2p_w] & ~m) | (v << s & m); if (!s) c2p_w = (c2p_w + 1) & 7; }
        return;
    }
    for (i = 0; i < 1 << z; i++) wb(a + (uint32_t)i, v >> ((1 << z) - 1 - i) * 8);
}
void akiko_reset(void)
{
    memset(&D, 0, sizeof D); memset(&E, 0, sizeof E);
    E.scl = E.sda = E.out = 1; D.door = 1; D.toc_at = -1; D.pos = -1; D.speed = 1; c2p_r = -1; c2p_w = 0;
    cd_stop();
    ev_set(EV_AKIKO, TICK);
}
/* not the 1 KB itself: what was saved there stays saved */
void akiko_state(state_fn *f, int load)
{
    uint32_t at = 0; int p = cd_playing(&at);
    S_(c2p_in); S_(c2p_out); S_(c2p_w); S_(c2p_r); S_(E); S_(D); S_(cd_read_sector); S_(cd_present); S_(p); S_(at);
    if (load == 2) { cd_stop(); if (p) { cd_play(at, D.play_end); if (p == 2) cd_pause(1); } }
}
