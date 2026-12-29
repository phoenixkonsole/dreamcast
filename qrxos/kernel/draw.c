/* Drawing into RGB565 pictures, and the fonts (made by tools/assets.py, linked in). */
#include "kernel.h"
#include <string.h>

extern const uint8_t font_data[];
typedef struct __attribute__((packed)) { uint16_t off; uint8_t adv; int8_t xo; uint8_t w; } Glyph;
static struct { int h, base; const Glyph *g; const uint8_t *bits; } fonts[QFONT_N];

int draw_init(void)
{
    const uint8_t *p = font_data;
    int i;
    for (i = 0; i < QFONT_N; i++) {
        uint32_t n;
        memcpy(&n, p, 4);
        p += 4;
        fonts[i].h = p[0] | p[1] << 8;
        fonts[i].base = p[2] | p[3] << 8;
        fonts[i].g = (const Glyph *)(p + 8);
        fonts[i].bits = p + 8 + 256 * sizeof(Glyph);
        p += n;
    }
    return 1;
}
void qdraw_fill(QBitmap *b, int x, int y, int w, int h, uint16_t c)
{
    uint32_t cc = c | (uint32_t)c << 16;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > b->w) w = b->w - x;
    if (y + h > b->h) h = b->h - y;
    if (w <= 0 || !b->pix) return;
    for (; h > 0; h--, y++) {
        uint16_t *d = b->pix + y * b->pitch + x;
        int n = w;
        if ((uintptr_t)d & 2) { *d++ = c; n--; }
        for (; n >= 2; n -= 2, d += 2) *(uint32_t *)d = cc;
        if (n) *d = c;
    }
}
void qdraw_frame(QBitmap *b, int x, int y, int w, int h, uint16_t c)
{
    qdraw_fill(b, x, y, w, 1, c); qdraw_fill(b, x, y + h - 1, w, 1, c);
    qdraw_fill(b, x, y, 1, h, c); qdraw_fill(b, x + w - 1, y, 1, h, c);
}
void qdraw_round(QBitmap *b, int x, int y, int w, int h, uint16_t c)
{
    if (w < 6 || h < 6) { qdraw_fill(b, x, y, w, h, c); return; }
    qdraw_fill(b, x + 2, y, w - 4, 1, c); qdraw_fill(b, x + 1, y + 1, w - 2, 1, c);
    qdraw_fill(b, x, y + 2, w, h - 4, c);
    qdraw_fill(b, x + 1, y + h - 2, w - 2, 1, c); qdraw_fill(b, x + 2, y + h - 1, w - 4, 1, c);
}
void qdraw_line(QBitmap *b, int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int ix = x1 > x0 ? 1 : -1, iy = y1 > y0 ? 1 : -1, e = dx - dy;
    if (!b->pix) return;
    if (!dy) { qdraw_fill(b, x0 < x1 ? x0 : x1, y0, dx + 1, 1, c); return; }
    if (!dx) { qdraw_fill(b, x0, y0 < y1 ? y0 : y1, 1, dy + 1, c); return; }
    for (;;) {
        int e2 = 2 * e;
        if ((unsigned)x0 < (unsigned)b->w && (unsigned)y0 < (unsigned)b->h) b->pix[y0 * b->pitch + x0] = c;
        if (x0 == x1 && y0 == y1) return;
        if (e2 > -dy) { e -= dy; x0 += ix; }
        if (e2 < dx) { e += dx; y0 += iy; }
    }
}
/* a of 15 parts c over d, all three channels in one multiplication */
static inline uint16_t mix(uint16_t d, uint32_t cs, unsigned a)
{
    uint32_t ds = (d | (uint32_t)d << 16) & 0x07E0F81F;
    a = (a * 34 + 8) >> 4;                              /* 0..32 */
    ds = (ds + (((cs - ds) * a) >> 5)) & 0x07E0F81F;
    return ds | ds >> 16;
}
int qdraw_text(QBitmap *b, int x, int y, const char *s, int n, int font, uint16_t c)
{
    uint32_t cs = (c | (uint32_t)c << 16) & 0x07E0F81F;
    int h = fonts[font].h, i, j;
    if (n < 0) n = strlen(s);
    for (; n > 0; n--, s++) {
        const Glyph *g = &fonts[font].g[(uint8_t)*s];
        const uint8_t *p = fonts[font].bits + g->off;
        int gx = x + g->xo, row = (g->w + 1) / 2;
        if (b->pix && gx < b->w && gx + g->w > 0)
            for (j = 0; j < h; j++, p += row) {
                uint16_t *d;
                if ((unsigned)(y + j) >= (unsigned)b->h) continue;
                d = b->pix + (y + j) * b->pitch;
                for (i = 0; i < g->w; i++) {
                    unsigned a = i & 1 ? p[i >> 1] & 15 : p[i >> 1] >> 4;
                    if (a && (unsigned)(gx + i) < (unsigned)b->w) d[gx + i] = a == 15 ? c : mix(d[gx + i], cs, a);
                }
            }
        x += g->adv;
    }
    return x;
}
int qdraw_textw(const char *s, int n, int font)
{
    int w = 0;
    if (n < 0) n = strlen(s);
    while (n-- > 0) w += fonts[font].g[(uint8_t)*s++].adv;
    return w;
}
int qdraw_fonth(int font) { return fonts[font].h; }
int qdraw_baseline(int font) { return fonts[font].base; }
void qdraw_text_max(QBitmap *b, int x, int y, const char *s, int max, int font, uint16_t c)
{
    int n = strlen(s), dots = qdraw_textw("..", 2, font);
    if (qdraw_textw(s, n, font) <= max) { qdraw_text(b, x, y, s, n, font, c); return; }
    while (n > 0 && qdraw_textw(s, n, font) + dots > max) n--;
    x = qdraw_text(b, x, y, s, n, font, c);
    qdraw_text(b, x, y, "..", 2, font, c);
}
