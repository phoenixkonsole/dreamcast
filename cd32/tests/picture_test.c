/* What AGA shows, without a program and without the system: a copper list makes the picture, the lines that come out are looked at. */
#include <stdio.h>
#include "../sys/cd32.h"
static uint8_t mem[RAM_SIZE + 64] __attribute__((aligned(64))), r0[ROM_SIZE], r1[ROM_SIZE];
uint8_t *ram = mem, *rom = r0, *ext = r1;
static uint16_t pic[FB_H][FB_W]; static int bad;
void video_line(int y, int r, const uint16_t *p) { memcpy(pic[y], p, (size_t)r * 736); }
int video_known(int y, uint32_t a, uint32_t b) { (void)y; (void)a; (void)b; return 0; }
void video_frame(void) { }
void serial_out(int c) { (void)c; }
static uint8_t *cop; static unsigned from = 0x2C81, to = 0x2CC1;
static void put(unsigned a, unsigned b) { wr16(cop, a); wr16(cop + 2, b); cop += 4; }
static void begin(void)
{
    static const uint16_t R[] = { 0x1FC, 0, 0x092, 0x38, 0x094, 0xD0, 0x100, 0x2201, 0x102, 0, 0x104, 0, 0x106, 0xC00, 0x108, 0, 0x10A, 0, 0x10C, 0x11, 0x180, 0, 0x182, 0xF00, 0x184, 0x0F0, 0x186, 0x00F, 0 };
    int i; cop = ram + 0x1000; memset(ram + 0x1000, 0, 0x100000);
    put(0x08E, from); put(0x090, to);                                   /* before the first line fetches something */
    put(0x0E0, 1); put(0x0E2, 0); put(0x0E4, 2); put(0x0E6, 0);         /* two planes: 10000, 20000 */
    for (i = 0; R[i]; i += 2) put(R[i], R[i + 1]);
    for (i = 0; i < 8; i++) { put(0x120 + (unsigned)i * 4, 0); put(0x122 + (unsigned)i * 4, 0x800); }
}
static void show(void)
{
    int i; put(0xFFFF, 0xFFFE);
    bus_w(0xDFF080, 0x1000, 2); bus_w(0xDFF096, 0x83A0, 1); for (i = 0; i < 4; i++) machine_frame();
}
static void is(const char *what, long got, long want) { if (got != want) { printf("%s: %ld, not %ld\n", what, got, want); bad++; } }
/* the first line with something in it */
static int top(int x) { int y; for (y = 0; y < FB_H && !pic[y][x]; y++) ; return y; }
int main(void)
{
    enum { RED = 0xF800, GREEN = 0x7E0, BLUE = 0x1F }; int i, y0, y1, x, x0 = 0;
    for (i = 0; i < (int)ROM_SIZE; i += 2) wr16(rom + i, 0x60FE);
    wr32(rom, 0x1000); wr32(rom + 4, 0xF80100); machine_reset();
    begin(); memset(ram + 0x10000, 0xFF, 0x4000); show(); y0 = top(180);
    is("a usual window", pic[y0 + 100][180], RED); is("its end", pic[y0 + 256][180], 0); is("before it", y0 > 0, 1);

    /* a window from line 0 to one that never comes */
    from = 0x0081; to = 0x70C1; begin(); memset(ram + 0x10000, 0xFF, 0x4000); show();
    y1 = top(180); is("a window from line 0", y1 < y0 && pic[y0 + 100][180] == RED, 1); from = 0x2C81; to = 0x2CC1;

    /* BSCAN2: every line twice, with both planes */
    begin(); put(0x1FC, 0x4000); put(0x108, 0xFFD8); put(0x10A, 0);
    for (i = 0; i < 128; i++) { memset(ram + 0x10000 + i * 40, i & 1 ? 0xFF : 0, 40); memset(ram + 0x20000 + i * 40, i & 2 ? 0xFF : 0, 40); }
    show(); for (i = 0; i < 200; i++) { static const uint16_t c[4] = { 0, RED, GREEN, BLUE }; if (pic[y0 + i][180] != c[i / 2 & 3]) { is("BSCAN2, line", i, -1); break; } }

    /* the first pixel of a line is at the same place, however many are fetched at a time */
    for (i = 0; i < 6; i++) {
        static const struct { const char *what; unsigned con0, fmode, ddf, end; } D[6] = { { "320 pixels", 0x2201, 0, 0x38, 0xD0 }, { "640 pixels", 0xA201, 0, 0x3C, 0xD4 }, { "640 pixels, 32 bits", 0xA201, 1, 0x38, 0xD0 },
            { "640 pixels, 64 bits", 0xA201, 3, 0x38, 0xC8 }, { "320 pixels, 64 bits", 0x2201, 3, 0x38, 0xB8 }, { "1280 pixels", 0x2241, 0, 0x3E, 0xD6 } };
        begin(); put(0x1FC, D[i].fmode); put(0x100, D[i].con0); put(0x092, D[i].ddf); put(0x094, D[i].end); put(0x108, 0xFF00); put(0x10A, 0xFF00);
        memset(ram + 0x10000 - 0x8000, 0, 0x10000); wr16(ram + 0x10000, 0xE000);
        show(); for (x = 0; x < FB_W && !pic[y0][x]; x++) ;
        is(D[i].what, D[i].con0 & 0x8040 ? x / 2 : x, x0 ? x0 : (x0 = x));
    }

    /* SSCAN2: a sprite is there twice, 256 pixels apart; with the highest bit of its place every line of it is, too */
    for (x = 0; x < 2; x++) {
        int at, n = 0, first = -1, second = -1, rows = 0;
        begin(); put(0x1FC, 0x8000); put(0x100, 0x0201); put(0x1A2, 0xF0F); put(0x120, 0); put(0x122, 0x900);
        wr16(ram + 0x900, 0x5048u | (unsigned)x << 7); wr16(ram + 0x902, x ? 0x5800 : 0x5800); for (i = 0; i < 8; i++) { wr16(ram + 0x904 + i * 4, 0x8000); wr16(ram + 0x906 + i * 4, 0); }
        show(); for (at = 0; at < 368; at++) if (pic[y0 + 0x50 - 0x2C][at]) { if (n++) second = at; else first = at; }
        is("SSCAN2, how often", n, 2); is("SSCAN2, how far", second - first, 256);
        for (i = 0; i < 40; i++) rows += pic[y0 + 0x50 - 0x2C + i][first] != 0;
        is("SSCAN2, lines", rows, 8);
    }

    /* a colour written and read back within a line, as programs do that ask for AGA */
    begin(); show(); bus_w(0xDFF104, 0x100, 1); bus_w(0xDFF106, 0, 1); bus_w(0xDFF180, 0x123, 1); bus_w(0xDFF182, 0x56A, 1);
    is("a colour", (long)bus_r(0xDFF180, 1), 0x123); is("a colour", (long)bus_r(0xDFF182, 1), 0x56A);
    bus_w(0xDFF106, 0x200, 1); bus_w(0xDFF182, 0x987, 1); is("its low half", (long)bus_r(0xDFF182, 1), 0x987);
    bus_w(0xDFF106, 0, 1); is("its high half", (long)bus_r(0xDFF182, 1), 0x56A);
    bus_w(0xDFF104, 0, 1); is("without RDRAM", (long)bus_r(0xDFF182, 1), 0xFFFF);
    printf(bad ? "%d wrong\n" : "the pictures are right\n", bad); return bad != 0;
}
