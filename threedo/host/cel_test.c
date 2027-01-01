/* Draws random cels twice, with Opera's functions and with sys/cel.h, and compares the memory. cel_test COUNT [SEED] */
#include "../engine/opera/opera_madam.c"
#include <stdio.h>
#include <stdlib.h>
static uint32_t rs; static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static int one(int n) { return rnd() % n == 0; }
static uint8_t before[PORT_RAM_BLOCK], first[PORT_RAM_BLOCK];
/* Only the frame buffers are kept and compared, the rest every now and then: quicker by far under qemu. */
#define KEEP(to, from) (n % 64 ? memcpy((to) + 0x1F0000, (from) + 0x1F0000, 0x60000) : memcpy(to, from, sizeof before))
static void put(uint32_t at, uint32_t v) { *(uint32_t *)(DRAM + at) = v; }
#define PACKED_AT 0x80000
static void row_make(uint32_t at, int bpp, int width, uint32_t *next) {      /* a sensible packed row */
    uint8_t b[4096] = { 0 }; int p = bpp < 8 ? 8 : 16, x = 0, i;
    #define BITS(v, n) for(i = (n) - 1; i >= 0; i--, p++) b[p >> 3] |= ((v) >> i & 1) << (7 - (p & 7))
    while(x < width) {
        int t = 1 + rnd() % 3, k = 1 + rnd() % (one(3) ? 64 : 9); if(k > width - x) k = width - x;
        BITS(t << 6 | (k - 1), 8);
        for(int j = 0; j < (t == 1 ? k : t == 3); j++) { uint32_t v = rnd(); BITS(v, bpp); }
        x += k;
    }
    if(one(2)) BITS(0, 8);
    int words = (p + 31) / 32; if(words < 2) words = 2;
    if(bpp < 8) b[0] = words - 2; else b[0] = (words - 2) >> 8, b[1] = words - 2;
    if(bpp < 8 && words - 2 > 255) words = 2, b[0] = 0;
    for(i = 0; i < words * 4; i++) DRAM[(at + i) ^ 3] = b[i];
    *next = at + words * 4;
}
#ifdef __sh__
int picture_late; int picture_left_out(uint32_t base, int x0, int y0, int x1, int y1) { return 0; }
void picture_page(uint32_t page, int from, int whole) { }
#endif
int main(int argc, char **argv) {
    int count = argc > 1 ? atoi(argv[1]) : 1000, seed = argc > 2 ? atoi(argv[2]) : 1, bad = 0, i, k; long drawn = 0, kinds[3] = { 0 };
    opera_mem_init(DRAM_VRAM_STOCK); opera_madam_init(); rs = 12345;
    for(i = 0; i < PORT_RAM_BLOCK / 4; i++) put(i * 4, rnd());
    for(i = 0; i < 20000; i++) put(rnd() % (PORT_RAM_BLOCK / 4) * 4, one(2) ? 0 : 0x80008000);
    for(i = 0xA0000; i < 0x120000; i += 4) { uint32_t v = *(uint32_t *)(DRAM + i) & 0x7FFF7FFF; if(one(12)) v = one(2) ? (v & 0xFFFF) | 0x80000000 : (v & 0xFFFF0000) | 0x8000; put(i, v); }   /* bit 15 only where the rest is black */
    for(int n = seed; n < seed + count; n++) {
        rs = n * 2654435761u + 1; rnd(); rnd();
        uint32_t at = 0x1000, fl, bpp = 1 + rnd() % 6, bits, pre0, pre1, src = 0x20000 + rnd() % 0x40000 * 4; int packed = one(3), w = 1 + rnd() % (one(4) ? 400 : 40), h = 1 + rnd() % (one(4) ? 100 : 20), shape = rnd() % 4;
        static const uint8_t b[] = { 1, 1, 2, 4, 6, 8, 16 }; bits = b[bpp];
        static const uint32_t usual[] = { 0x1F001F00, 0x1F811F81, 0x1F801F80, 0x1F001F81, 0x9F009F00, 0x81818181, 0x3F003F00, 0x1F401F41, 0x1C001C00, 0x9D809D80, 0x9F001F00, 0x1F811F00 };
        fl = CCB_LAST | CCB_NPABS | CCB_SPABS | CCB_PPABS | CCB_LDSIZE | CCB_LDPRS | CCB_LDPPMP | CCB_CCBPRE | CCB_YOXY | CCB_LDPLUT | (rnd() & 0x7F) | (rnd() & CCB_POVER_MASK);
        fl |= one(3) ? CCB_ACW : one(2) ? CCB_ACCW : CCB_ACW | CCB_ACCW; if(one(6)) fl |= CCB_MARIA; if(one(5)) fl |= CCB_USEAV; if(one(12)) fl |= CCB_PXOR; if(packed) fl |= CCB_PACKED;
        pre0 = bpp | (h - 1) << 6 | (one(4) ? (rnd() & 15) << 24 : 0) | (rnd() & PRE0_LINEAR);
        pre1 = (w - 1) | (rnd() & (PRE1_NOSWAP | PRE1_TLLSB_MASK)) | (one(5) ? PRE1_LRFORM : 0); k = (w * bits + 31) / 32; k = k < 2 ? 0 : k - 2; pre1 |= bits < 8 ? (k & 255) << 24 : k << 16;
        int screen = one(8);                                   /* pictures copied in the layout of the frame buffer */
        if(screen) { bpp = 6; bits = 16; packed = 0; shape = 0; fl = (fl & ~(CCB_PACKED | CCB_PXOR | (one(2) ? CCB_POVER_MASK : 0))) | CCB_PLUTPOS; pre0 = 0x16 | (h - 1) << 6; pre1 = (w - 1) | PRE1_LRFORM | (one(4) ? rnd() & PRE1_TLLSB_MASK : 0) | (w < 2 ? 0 : w - 2) << 16; }
        if(packed) { uint32_t p = src = PACKED_AT; for(k = 0; k < h; k++) row_make(p, bits, w, &p); }
        put(at, fl); put(at + 4, 0); put(at + 8, src); put(at + 12, 0x90000 + rnd() % 1000 * 4);
        int32_t x = (int)(rnd() % 360 - 20) << 16, y = (int)(rnd() % 280 - 20) << 16, hx, hy, vx, vy, hdx = 0, hdy = 0, s1 = one(2) ? 1 : -1, s2 = one(2) ? 1 : -1;
        if(shape == 0) { hx = s1 << 20; hy = 0; vx = 0; vy = s2 << 16; if(one(3)) { hy = hx; hx = 0; vx = vy; vy = 0; } }
        else if(shape == 1) { hx = s1 * (int)(rnd() % (4 << 20)); hy = 0; vx = 0; vy = s2 * (int)(rnd() % (4 << 16)); if(one(4)) hx = 1 << 20; x += rnd() & 0xFFFF; y += rnd() & 0xFFFF; if(one(3)) { hy = hx; hx = 0; vx = vy; vy = 0; } }
        else { int r = one(3) ? 22 : 20; hx = (int)(rnd() << 8 >> 8 << 8) >> (32 - r); hy = (int)rnd() >> (32 - r); vx = (int)rnd() >> (36 - r); vy = (int)rnd() >> (36 - r); hx = (int)rnd() >> (32 - r);
            if(shape == 3) hdx = (int)rnd() >> 16, hdy = (int)rnd() >> 16; if(shape == 3 && one(2)) hy = hdy = 0, hx = one(2) ? hx >> 2 : hx; x += rnd() & 0xFFFF; y += rnd() & 0xFFFF; }
        if(screen && one(2)) { hx = 1 << 20; hy = vx = 0; vy = 1 << 16; }
        put(at + 16, x); put(at + 20, y); put(at + 24, hx); put(at + 28, hy); put(at + 32, vx); put(at + 36, vy); put(at + 40, hdx); put(at + 44, hdy);
        put(at + 48, screen && one(2) ? 0x1F001F00 : one(3) ? rnd() : usual[rnd() % 12]); put(at + 52, pre0); put(at + 56, pre1);
        CECONTROL = one(3) ? rnd() : 0xF0000000 >> (one(2) ? 2 : 0) << (one(2) ? 2 : 0);
        opera_madam_poke(0x130, 0x1414 | (one(2) ? 0x101 : 0)); opera_madam_poke(0x134, 239 << 16 | 319); opera_madam_poke(0x138, 0x200000 + (one(4) ? 0x40000 : 0)); opera_madam_poke(0x13C, 0x200000);
        if(one(20)) opera_madam_poke(0x134, (100 + rnd() % 100) << 16 | (100 + rnd() % 100));
        uint32_t st[2][8]; uint64_t px[2];
        KEEP(before, DRAM); madam_t keep = MADAM;
        for(int fast = 0; fast < 2; fast++) {
            opera_madam_plain_cels = !fast; if(fast) { KEEP(first, DRAM); KEEP(DRAM, before); uint16_t plut[32]; memcpy(plut, MADAM.PLUT, 64); MADAM = keep; }
            NEXTCCB = at; opera_madam_cel_handle();
            st[fast][0] = XYPOSH; st[fast][1] = XYPOSL; st[fast][2] = HDX1616; st[fast][3] = HDY1616; st[fast][4] = MADAM.PLUT[3]; px[fast] = g_CEL_PIXELS_DRAWN;
        }
        drawn += px[0]; kinds[TEXEL_DRAW_FUNC] += px[0];
        int diff = n % 64 ? memcmp(first + 0x1F0000, DRAM + 0x1F0000, 0x60000) : memcmp(first, DRAM, sizeof first), state = memcmp(st[0], st[1], 20);
        if(diff || state || px[0] != px[1]) {
            if(bad++ < 12) {
                for(k = n % 64 ? 0xF8000 : 0; k < PORT_RAM_BLOCK / 2 && ((uint16_t *)first)[k] == ((uint16_t *)DRAM)[k]; k++);
                printf("cel %d: flags %08x bpp %d linear %d %s%s w %d h %d shape %d/%d pixc %08x cecontrol %08x pre0 %08x pre1 %08x hd %x,%x vd %x,%x: %s at %x: %04x, not %04x (was %04x); %d pixels, not %d\n", n, fl, bits, !!(pre0 & 16), packed ? "packed" : "", pre1 & PRE1_LRFORM ? " lr" : "", w, h, shape, TEXEL_DRAW_FUNC,
                    PIXC, CECONTROL, pre0, pre1, hx, hy, vx, vy, diff ? "memory" : state ? "state" : "count", k * 2, ((uint16_t *)DRAM)[k], ((uint16_t *)first)[k], ((uint16_t *)before)[k], (int)px[1], (int)px[0]);
            }
        }
        KEEP(DRAM, before);
    }
    printf("%d cels, %ld pixels (%ld straight, %ld scaled, %ld free), %d differ\n", count, drawn, kinds[0], kinds[1], kinds[2], bad);
    return bad != 0;
}
