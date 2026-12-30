/* Pictures of FRONT.BIN and what is laid flat over the scene. Without a picture of the disc boxes and the console's font stand in. GPL v3 */
#include <kos.h>
#include <stdio.h>
#include <string.h>
#include "ui.h"
static pvr_poly_hdr_t heads[NPIC + NFONT][2]; static PicRec pics[NPIC + NFONT]; static LetterRec letters[NFONT][224]; static uint8_t lettered[NFONT]; static pvr_ptr_t mem;

int ui_load(const void *file, uint32_t size) {
    const FrontHead *h = file; const char *f = file; if (!file || size < sizeof *h || memcmp(h->magic, "BDP1", 4) || h->size > size || h->npic != NPIC || h->nfont != NFONT) return -1;
    if (h->pics > h->size || h->fonts > h->size || h->data > h->size || h->pics & 3 || h->fonts & 3 || h->data & 31 || h->fonts - h->pics < sizeof pics || h->data < h->fonts || h->data - h->fonts < sizeof letters) return -1;
    memcpy(pics, f + h->pics, sizeof pics); memcpy(letters, f + h->fonts, sizeof letters); const uint32_t room = h->size - h->data; if (!room || !(mem = pvr_mem_malloc(room))) { memset(pics, 0, sizeof pics); return -1; }
    pvr_txr_load(f + h->data, mem, room);
    for (int i = 0; i < NPIC + NFONT; i++) {
        PicRec *p = &pics[i]; if (!p->side) continue; uint32_t one = 2048 + 1; for (int s = p->side; s > 1; s >>= 1) one += (s / 2) * (s / 2); one = (one + 31) & ~31u;
        if (p->side < 8 || p->side > 256 || p->side & (p->side - 1) || p->tiles < 1 || p->tiles > 2 || !p->w || !p->h || p->at & 31 || p->at > room || one * p->tiles > ((room - p->at + 31) & ~31u)) { p->side = 0; continue; }
        for (int t = 0; t < p->tiles; t++) {
            pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, (p->kind == 2 ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED, p->side, p->side, (char *)mem + p->at + one * t, PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.gen.culling = PVR_CULLING_NONE; c.txr.uv_clamp = i == P_SKID || i == P_ARROW || i == P_TYRE || i == P_CRACK ? PVR_UVCLAMP_NONE : PVR_UVCLAMP_UV; c.gen.alpha = PVR_ALPHA_ENABLE; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = p->kind == 3 ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA;
            if (i >= P_CHECK && i <= P_CRACK) c.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(&heads[i][t], &c);
        }
    }
    for (int f_ = 0; f_ < NFONT; f_++) { lettered[f_] = pics[NPIC + f_].side != 0; for (int k = 0; k < 224; k++) { LetterRec *l = &letters[f_][k]; if (!(l->u0 >= 0 && l->u1 <= 1 && l->v0 >= 0 && l->v1 <= 1 && l->width >= 0 && l->width < 4 && fabsf(l->before) < 2 && fabsf(l->after) < 2)) memset(l, 0, sizeof *l); } } if (pics[P_CARBG].side) render_mirror(pics[P_CARBG].side, (char *)mem + pics[P_CARBG].at); return 0;
}
int ui_has(int p) { return p >= 0 && p < NPIC && pics[p].side; }
int ui_head(int p, int t) { if (p < 0 || p >= NPIC + NFONT || !pics[p].side || t >= pics[p].tiles) return 0; pvr_prim(&heads[p][t], sizeof heads[0][0]); return 1; }
int ui_pic(int p, float x0, float y0, float x1, float y1, uint32_t c) {
    if (!ui_has(p)) return 0; const int n = pics[p].tiles; for (int t = 0; t < n; t++) { layer(); ui_head(p, t); quad(x0 + (x1 - x0) * t / n, y0, x0 + (x1 - x0) * (t + 1) / n, y1, .002f, .002f, .998f, .998f, c, c, 0); } return 1;
}
int ui_part(int p, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t c) { if (!ui_has(p) || pics[p].tiles != 1) return 0; const float w = 1.0f / pics[p].w, h = 1.0f / pics[p].h; layer(); ui_head(p, 0); quad(x0, y0, x1, y1, u0 * w, v0 * h, u1 * w, v1 * h, c, c, 0); return 1; }

static const LetterRec *letter(int f, int ch) { const int k = (ch & 255) - 32; if (k < 0) return NULL; const LetterRec *l = &letters[f][k]; if (l->u1 > l->u0) return l; if (ch >= 'a' && ch <= 'z' && letters[f][k - 32].u1 > 0) return &letters[f][k - 32]; if (ch >= 'A' && ch <= 'Z' && letters[f][k + 32].u1 > 0) return &letters[f][k + 32]; return NULL; }
static int fit(int f, const char *s) { if (!lettered[f]) { f = F_EDGE; if (!lettered[f]) return -1; } for (const char *p = s; *p; p++) if (*p != ' ' && !letter(f, *p)) return lettered[F_EDGE] ? F_EDGE : -1; return f; }
float ui_width(int f, float size, const char *s) { f = fit(f, s); if (f < 0) return text_width(size * .8f, s); float x = 0; for (; *s; s++) { const LetterRec *l = letter(f, *s); x += l ? (l->before + l->width + l->after) * size * .82f : size * .3f; } return x; }
float ui_text(int f, float x, float y, float size, uint32_t c, const char *s, float slant) {
    f = fit(f, s); if (f < 0) return text(x, y + size * .1f, size * .8f, c, s); const float w = size * .82f, k = slant * size, x_ = x; const char *s_ = s;
    for (int pass = 0; pass < 2; pass++) { const float o = pass ? 0 : size * .07f; const uint32_t q = pass ? c : c >> 24 << 24; x = x_; layer(); ui_head(NPIC + f, 0); for (s = s_; *s; s++) { const LetterRec *l = letter(f, *s); if (!l) { x += size * .3f; continue; } x += l->before * w; quad(x + o, y + o, x + l->width * w + o, y + size + o, l->u0, l->v0, l->u1, l->v1, q, q, k); x += (l->width + l->after) * w; } } return x;
}
void ui_centre(int f, float x, float y, float size, uint32_t c, const char *s, float slant) { ui_text(f, x - ui_width(f, size, s) / 2, y, size, c, s, slant); }
void ui_right(int f, float x, float y, float size, uint32_t c, const char *s, float slant) { ui_text(f, x - ui_width(f, size, s), y, size, c, s, slant); }

static float opened = 9; static int row_;
void ui_fly(float open) { opened = open; row_ = 0; }
static float fly(void) { const float t = clampf((opened - .05f - .1f * row_++) / .2f, 0, 1), k = 1 - t; return -560 * k * k; }
void ui_frame(const char *title, int back) {
    if (back >= 0 && !ui_pic(back, 0, 60, 640, 480, 0xffffffff)) box(0, 60, 640, 480, 0xff1c3f7c, 0xff081430);
    if (ui_has(P_TYRE)) { layer(); ui_head(P_TYRE, 0); quad(0, 10, 640, 90, 0, 0, 5, 1, 0xffb0b0b0, 0xffb0b0b0, 0); box(0, 0, 640, 14, 0xff000000, 0xff000000); } else box(0, 0, 640, 90, 0xff101216, 0xff24282e);
    box(0, 88, 640, 91, 0xff000000, 0xff000000); ui_text(F_HEAD, 72 + fly(), 38, 34, 0xffd82824, title, 0);
}
void ui_title(const char *title) { ui_text(F_HEAD, 72 + fly(), 40, 36, 0xffd82824, title, 0); }
void ui_buttons(const char *b, const char *a) {
    if (b) { ui_text(F_EDGE, 96, 412, 24, 0xffffffff, b, 0); if (!ui_part(P_BUTTONS, 154, 413, 178, 437, 58, 1, 82, 25, 0xffffffff)) text(156, 414, 22, 0xffff5050, "B"); }
    if (a) { ui_right(F_EDGE, 536, 410, 24, 0xffffffff, a, 0); if (!ui_part(P_BUTTONS, 552, 406, 586, 440, 93, 1, 127, 35, 0xffffffff)) text(558, 412, 24, 0xff50e060, "A"); }
}
void ui_item(float x, float y, const char *s, int on, int open) {
    const float away = fly(); if (away < -540) return; x += away; if (on && away > -1) { const float w = ui_width(F_HEAD, 30, s); layer(); flat_head(); shade(x - 14, y - 4, x + 14, y + 32, 0x001c3cc8, 0xff1c3cc8); shade(x + 14, y - 4, x + w + 20, y + 32, 0xff1c3cc8, 0xff16309c); shade(x + w + 20, y - 4, x + w + 52, y + 32, 0xff16309c, 0x0016309c); } if (on) x += 20;
    ui_text(F_HEAD, x, y, 30, open ? 0xffffffff : 0xff7c808c, s, 0);
}
void ui_dial(float x, float y, int mph, float rpm, int gear) {
    char s[16]; const float a = clampf(rpm / 10000, 0, 1);
    if (ui_part(P_SPEEDO, x, y, x + 162, y + 128, 0, 0, 162, 128, 0xffffffff)) {      /* the needle turns about the middle of the dial, from lower left over the top to lower right */
        const float cx = x + 105, cy = y + 75, t = (225 - 270 * a) * PI / 180, dx = cosf(t), dy = -sinf(t); layer(); flat_head(); tri(cx + dx * 43, cy + dy * 43, cx - dy * 2.2f, cy + dx * 2.2f, cx + dy * 2.2f, cy - dx * 2.2f, 0xffff3818);
        snprintf(s, sizeof s, "%d", mph); ui_right(F_EDGE, x + 38, y + 98, 24, 0xffffffff, s, 0); snprintf(s, sizeof s, gear > 0 ? "%d" : "N", gear); ui_centre(F_EDGE, x + 107, y + 103, 21, 0xffffffff, s, 0); return; }
    box(x, y + 104, x + 168, y + 110, 0x80000000, 0x80000000); box(x, y + 104, x + 168 * a, y + 110, 0xffffffff, 0xffff5030); snprintf(s, sizeof s, "%d", mph); ui_right(F_EDGE, x + 120, y + 52, 52, 0xffffffff, s, 0); ui_text(F_EDGE, x + 126, y + 78, 20, 0xffd0dce4, "MPH", 0);
}
