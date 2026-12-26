/* What Direct3D, OpenGL and Glide of the Windows programs need on the Dreamcast: pictures out of the
 * program's memory as 16-bit textures without a copy where possible, and pictures the program draws
 * itself over the 3D frame. Included by the adapted qrx_hostapi_*.c. */
#ifndef HOSTAPI_DC_H
#define HOSTAPI_DC_H
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
static bool (*const qrx_hg_render_target)(uint32_t) = NULL;     /* no drawing into textures */
/* n bytes at a when they lie in one piece */
static const uint8_t *dc_piece(x86cpu *c, uint32_t a, uint32_t n)
{
    uint8_t *p = x86_host_ptr(c, a);
    uint32_t k;
    if (!p) return NULL;
    for (k = X86_PAGE_SIZE - (a & X86_PAGE_MASK); k < n; k += X86_PAGE_SIZE) if (x86_host_ptr(c, a + k) != p + k) return NULL;
    return p;
}
/* rows of the program's memory, one after the other */
typedef struct { x86cpu *c; uint32_t a, pitch; const uint8_t *p; uint32_t row[1024]; } DcRows;
static void dc_rows(DcRows *r, x86cpu *c, uint32_t a, uint32_t pitch, uint32_t h, uint32_t bytes)
{
    r->c = c; r->a = a; r->pitch = pitch;
    r->p = dc_piece(c, a, pitch * (h - 1) + bytes);
}
static const uint8_t *dc_row(DcRows *r, uint32_t y, uint32_t bytes)
{
    if (r->p) return r->p + y * r->pitch;
    if (bytes > sizeof r->row) bytes = sizeof r->row;
    x86_read_mem(r->c, r->a + y * r->pitch, r->row, bytes);
    return (const uint8_t *)r->row;
}
/* A surface the program locks to draw on the 3D frame is filled with a colour nobody uses; what has another
 * one afterwards was drawn. */
#define DC_KEY16 0x0841u
static void dc_overlay_open(x86cpu *c, uint32_t mem, uint32_t w, uint32_t h, uint32_t pitch, int wide)
{
    uint32_t row[640], x, y;
    for (x = 0; x < 640; x++) row[x] = wide ? 0x00080808u : DC_KEY16 | DC_KEY16 << 16;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x += 640) x86_write_mem(c, mem + y * pitch + x * (wide ? 4 : 2), row, (w - x < 640 ? w - x : 640) * (wide ? 4 : 2));
}
/* fmt 0 RGB565, 1 RGB555, 2 XRGB8888. The part that was drawn on, as a texture over the frame; flip: rows from below */
static void dc_overlay_close(x86cpu *c, uint32_t mem, uint32_t w, uint32_t h, uint32_t pitch, int fmt, int flip)
{
    static uint32_t tex[16];
    static DcRows r;
    uint32_t bytes = w * (fmt == 2 ? 4 : 2), x, y, x0 = w, x1 = 0, y0 = h, y1 = 0, holes = 0, bottom, k;
    uint16_t *px;
    QRXHGState q;
    QRXHGVertex v[4];
    dc_rows(&r, c, mem, pitch, h, bytes);
    for (y = 0; y < h; y++) {
        const uint8_t *s = dc_row(&r, y, bytes);
        uint32_t a = 0, b = w;
        if (fmt == 2) { while (a < w && (((const uint32_t *)s)[a] & 0xFFFFFF) == 0x080808) a++; if (a == w) continue; while ((((const uint32_t *)s)[b - 1] & 0xFFFFFF) == 0x080808) b--; }
        else { while (a < w && ((const uint16_t *)s)[a] == DC_KEY16) a++; if (a == w) continue; while (((const uint16_t *)s)[b - 1] == DC_KEY16) b--; }
        if (a < x0) x0 = a;
        if (b > x1) x1 = b;
        if (y < y0) y0 = y;
        y1 = y + 1;
    }
    if (x1 <= x0) return;
    x0 &= ~1u; w = w ? w : 1;
    for (bottom = y1, k = 0; y0 < bottom && k < 16; y0 = y1, k++) {          /* in strips: a whole screen would be 600 KB once more */
        uint32_t pw = x1 - x0, ph;
        y1 = bottom - y0 > 64 ? y0 + 64 : bottom; ph = y1 - y0; holes = 0;
        if (!(px = malloc(pw * ph * 2))) return;
        for (y = 0; y < ph; y++) {
            const uint8_t *s = dc_row(&r, y0 + y, bytes);
            uint16_t *d = px + y * pw;
            for (x = 0; x < pw; x++) {
                if (fmt == 2) {
                    uint32_t p = ((const uint32_t *)s)[x0 + x];
                    if ((p & 0xFFFFFF) == 0x080808) { d[x] = 0; holes = 1; } else d[x] = 0x8000 | (p >> 9 & 0x7C00) | (p >> 6 & 0x3E0) | (p >> 3 & 31);
                } else {
                    uint32_t p = ((const uint16_t *)s)[x0 + x];
                    if (p == DC_KEY16) { d[x] = 0; holes = 1; } else d[x] = 0x8000 | (fmt == 1 ? p : (p >> 1 & 0x7FE0) | (p & 31));
                }
            }
        }
        if (!holes && fmt == 0)
            for (y = 0; y < ph; y++) memcpy(px + y * pw, dc_row(&r, y0 + y, bytes) + x0 * 2, pw * 2);
        tex[k] = qrx_hg_texture16(tex[k], pw, ph, px, pw * 2, !holes && fmt == 0 ? 0 : 1, NULL, false, false, false);
        free(px);
        qrx_hg_state_default(&q);
        q.depth_test = false; q.depth_write = false; q.texture = tex[k]; q.env = HG_ENV_REPLACE; q.cull = HG_CULL_NONE;
        if (holes) { q.alpha_test = true; q.alpha_func = HG_CMP_GREATER; q.alpha_ref = 0.5f; }
        for (x = 0; x < 4; x++) {
            float u = x == 1 || x == 2, t = x > 1;
            v[x] = (QRXHGVertex){ 2.0f * (x0 + u * (x1 - x0)) / w - 1, 1 - 2.0f * (y0 + t * (y1 - y0)) / h, 0, 1, u, t, 1, 1, 1, 1 };
            if (flip) v[x].y = -v[x].y;
        }
        qrx_hg_draw(&q, v, 4, HG_FAN);
    }
}
#endif
