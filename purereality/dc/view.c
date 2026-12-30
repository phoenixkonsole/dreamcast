/* Shows what convert/convert.py made: a level and a figure that walks. Reads /cd/SCENE.PRS.
   Stick: walk, L and R: turn the camera, A and B: sounds. x forward, y right, z up, as in the Unreal Engine.
   (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include "view.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define PI 3.14159265f
#define NEAR 8.f
static Scene s; static uint8_t *file; static pvr_poly_hdr_t *hdr, sky_hdr; static int nvert, most;
typedef struct { float x, y, z, w; uint32_t c; } T; static T *t; static float (*moved)[3], (*turned)[3];
static float eye[3], ax[3], ay[3], az[3]; static const float zoom = 520;
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm(float *a) { float l = sqrtf(dot(a, a)); if (l > 0) for (int i = 0; i < 3; i++) a[i] /= l; }
static void cross(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static void look(const float *from, const float *at) { const float up[3] = { 0, 0, 1 }; for (int i = 0; i < 3; i++) { eye[i] = from[i]; az[i] = at[i] - from[i]; } norm(az); cross(ax, up, az); norm(ax); cross(ay, az, ax); for (int i = 0; i < 3; i++) { ax[i] *= zoom; ay[i] *= zoom; } }
static uint32_t shade(const float *n, uint32_t col, int unlit) {
    if (unlit) return col;
    float d = -dot(n, s.light), k = d > 0 ? d : 0, up = .36f + .1f * n[2]; int r = (col >> 16 & 255) * (up + .72f * k * s.light_colour[0]), g = (col >> 8 & 255) * (up + .72f * k * s.light_colour[1]), b = (col & 255) * (up * 1.12f + .7f * k * s.light_colour[2]);
    return (col & 0xff000000) | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}
static inline void put(float x, float y, float z, float u, float v, uint32_t c, int last) { pvr_vertex_t *o = pvr_dr_target(); o->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = 0; pvr_dr_commit(o); nvert++; }
static void clipped(const T *const *p, const float (*uv)[2], const uint16_t *i) {       /* one triangle that reaches behind the camera; colours of the first point */
    float q[4][5]; int m = 0;
    for (int k = 0; k < 3; k++) { const T *a = p[k], *b = p[(k + 1) % 3]; const float *u = uv[i[k]], *v = uv[i[(k + 1) % 3]]; if (a->z >= NEAR) { q[m][0] = a->x; q[m][1] = a->y; q[m][2] = a->z; q[m][3] = u[0]; q[m++][4] = u[1]; }
        if ((a->z >= NEAR) != (b->z >= NEAR)) { float f = (NEAR - a->z) / (b->z - a->z); q[m][0] = a->x + (b->x - a->x) * f; q[m][1] = a->y + (b->y - a->y) * f; q[m][2] = NEAR; q[m][3] = u[0] + (v[0] - u[0]) * f; q[m++][4] = u[1] + (v[1] - u[1]) * f; } }
    static const int order[2][4] = { { 0, 1, 2, 0 }, { 0, 1, 3, 2 } }; for (int k = 0; k < m; k++) { float *a = q[order[m == 4][k]], w = 1 / a[2]; put(320 + a[0] * w, 240 - a[1] * w, w, a[3], a[4], p[0]->c, k == m - 1); }
}
/* pos, nrm: in the world. Bands end with ffff */
static void surface(const Mesh *m, const float (*pos)[3], const float (*nrm)[3], const uint32_t *use, int list) {
    int any = 0; for (uint32_t k = 0; k < m->nparts; k++) any |= (s.material[use[k]].flags & (ALPHA | ADD) ? 1 : 0) == list;
    if (!any) return;
    int in = 0, l = 1, r = 1, a = 1, b = 1;
    for (uint32_t i = 0; i < m->n; i++) { float d[3] = { pos[i][0] - eye[0], pos[i][1] - eye[1], pos[i][2] - eye[2] }; T *o = &t[i]; o->x = dot(d, ax); o->y = dot(d, ay); o->z = dot(d, az); if (o->z >= NEAR) { in = 1; o->w = 1 / o->z; } l &= o->x < -322 * o->z; r &= o->x > 322 * o->z; a &= o->y > 242 * o->z; b &= o->y < -242 * o->z; }
    if (!in || l || r || a || b) return;
    for (uint32_t k = 0; k < m->nparts; k++) {
        const Material *mat = &s.material[use[k]]; if ((mat->flags & (ALPHA | ADD) ? 1 : 0) != list) continue;
        uint32_t col = (mat->flags & (ALPHA | ADD) && mat->texture < 0 ? 0x90000000 : 0xff000000) | mat->colour; pvr_prim(&hdr[use[k]], sizeof *hdr); const uint16_t *w = m->part[k].w, *end = w + m->part[k].n;
        /* light only the points of this part: they lie together in the file, so a range is enough */
        uint32_t low = 0xffff, high = 0; for (const uint16_t *q = w; q < end; q++) if (*q != 0xffff) { if (*q < low) low = *q; if (*q > high) high = *q; }
        for (uint32_t i = low; i <= high && i < m->n; i++) t[i].c = shade(nrm[i], col, mat->flags & UNLIT);
        while (w < end && *w != 0xffff) {
            const uint16_t *e = w; int whole = 1; while (e < end && *e != 0xffff) whole &= t[*e++].z >= NEAR;
            if (whole) for (; w < e; w++) { const T *p = &t[*w]; put(320 + p->x * p->w, 240 - p->y * p->w, p->w, m->uv[*w][0], m->uv[*w][1], p->c, w == e - 1); }
            else for (; w < e - 2; w++) { const T *p[3] = { &t[w[0]], &t[w[1]], &t[w[2]] }; int n = (p[0]->z >= NEAR) + (p[1]->z >= NEAR) + (p[2]->z >= NEAR); if (n == 3) for (int i = 0; i < 3; i++) put(320 + p[i]->x * p[i]->w, 240 - p[i]->y * p[i]->w, p[i]->w, m->uv[w[i]][0], m->uv[w[i]][1], p[i]->c, i == 2); else if (n) clipped(p, (const float (*)[2])m->uv, w); }
            w = e + 1;
        }
    }
}
static void place(const Placed *p, int list) {
    const Mesh *m = &s.mesh[p->mesh]; const float (*k)[4] = p->m; float size[3]; for (int i = 0; i < 3; i++) { size[i] = k[0][i] * k[0][i] + k[1][i] * k[1][i] + k[2][i] * k[2][i]; if (size[i] <= 0) size[i] = 1; }
    for (uint32_t i = 0; i < m->n; i++) { const float *v = m->pos[i]; const int8_t *n = m->nrm[i]; for (int j = 0; j < 3; j++) { moved[i][j] = k[j][0] * v[0] + k[j][1] * v[1] + k[j][2] * v[2] + k[j][3]; turned[i][j] = k[j][0] * n[0] / size[0] + k[j][1] * n[1] / size[1] + k[j][2] * n[2] / size[2]; } norm(turned[i]); }
    surface(m, (const float (*)[3])moved, (const float (*)[3])turned, p->use, list);
}
static uint32_t rgb(float r, float g, float b) { return 0xff000000 | (int)(r * 255) << 16 | (int)(g * 255) << 8 | (int)(b * 255); }
static void sky(void) {
    static const float el[5] = { -1.5f, .0f, .12f, .5f, 1.5f }; static const float c[5][3] = { { .30f, .32f, .36f }, { .72f, .80f, .86f }, { .60f, .74f, .88f }, { .30f, .50f, .80f }, { .18f, .36f, .70f } }; pvr_prim(&sky_hdr, sizeof sky_hdr);
    for (int j = 0; j < 4; j++) for (int i = 0; i < 24; i++) { float o[4][3]; int ok = 1; for (int k = 0; k < 4; k++) { float a = (i + (k & 1)) * PI / 12, e = el[j + (k > 1)], d[3] = { 9000 * cosf(a) * cosf(e), 9000 * sinf(a) * cosf(e), 9000 * sinf(e) }; o[k][0] = dot(d, ax); o[k][1] = dot(d, ay); o[k][2] = dot(d, az); ok &= o[k][2] > 200; } if (ok) for (int k = 0; k < 4; k++) { float w = 1 / o[k][2]; const float *q = c[j + (k > 1)]; put(320 + o[k][0] * w, 240 - o[k][1] * w, w, 0, 0, rgb(q[0], q[1], q[2]), k == 3); } }
}
static void fatal(const char *e) { printf("[view] error: %s\n", e); vid_set_mode(DM_640x480, PM_RGB565); vid_clear(60, 0, 0); bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, e); for (;;) thd_sleep(100); }
static void graphics(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_0 }, 1024 * 1024, 0, 0, 0, 3, 0 }; pvr_init(&p); pvr_poly_cxt_t c; pvr_ptr_t *tex = calloc(s.ntextures + 1, sizeof *tex); hdr = memalign(32, (s.nmaterials + 1) * sizeof *hdr); if (!tex || !hdr) fatal("out of memory");
    for (uint32_t i = 0; i < s.ntextures; i++) { uint32_t n = 0; for (uint32_t k = s.texture[i].size; k; k /= 2) n += k * k * 2; n = (n + 6 + 31) & ~31; tex[i] = pvr_mem_malloc(n); if (!tex[i]) fatal("the textures do not fit"); pvr_txr_load(s.texture[i].data, tex[i], n); }
    static const uint32_t form[3] = { PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444, PVR_TXRFMT_ARGB1555 };
    for (uint32_t i = 0; i < s.nmaterials; i++) {
        const Material *m = &s.material[i]; int tr = m->flags & (ALPHA | ADD), list = tr ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY;
        if (m->texture >= 0) { const Texture *x = &s.texture[m->texture]; pvr_poly_cxt_txr(&c, list, form[x->form] | PVR_TXRFMT_TWIDDLED, x->size, x->size, tex[m->texture], PVR_FILTER_BILINEAR); c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = tr ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; } else pvr_poly_cxt_col(&c, list);
        c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; if (m->flags & ADD) c.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&hdr[i], &c);
    }
    pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; pvr_poly_compile(&sky_hdr, &c); free(tex);
}
int main(void) {
    file_t f = fs_open("/cd/SCENE.PRS", O_RDONLY); if (f < 0) fatal("no SCENE.PRS on the disc");
    size_t size = fs_total(f); file = memalign(32, size + 32); if (!file || fs_read(f, file, size) != (ssize_t)size) fatal("SCENE.PRS not readable"); fs_close(f);
    const char *e = scene_open(&s, file, size); if (e) fatal(e);
    uint32_t n = s.figure.mesh.n; for (uint32_t i = 0; i < s.nmeshes; i++) if (s.mesh[i].n > n) n = s.mesh[i].n;
    t = malloc((n + 1) * sizeof *t); moved = malloc((n + 1) * 12); turned = malloc((n + 1) * 12); if (!t || !moved || !turned) fatal("out of memory");
    graphics(); sfxhnd_t sound[2] = { SFXHND_INVALID, SFXHND_INVALID }; snd_stream_init(); for (uint32_t i = 0; i < s.nsounds && i < 2; i++) sound[i] = snd_sfx_load_raw_buf((char *)s.sound[i].data, s.sound[i].size, s.sound[i].rate, 4, 1);
    printf("[view] ready: %u textures, %u materials, %u models, %u places, figure with %u points and %u bones, sounds %d %d, heap %d\n", (unsigned)s.ntextures, (unsigned)s.nmaterials, (unsigned)s.nmeshes, (unsigned)s.nplaced, (unsigned)s.figure.mesh.n, (unsigned)s.figure.nbones, sound[0] != SFXHND_INVALID, sound[1] != SFXHND_INVALID, mallinfo().uordblks);
    float at[3] = { s.start[0][3], s.start[1][3], 0 }, yaw = 0, face = 0, walk = 0, time = 0; uint64_t last = timer_us_gettime64(), mark = last, skin = 0, work = 0; uint32_t frames = 0, before = 0; float run = 0;
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) / 1e6f, x = 0, y = 0; last = now; if (dt > .1f) dt = .1f; run += dt;
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (c) { uint32_t b = c->buttons, press = b & ~before; before = b; if (abs(c->joyx) > 14) x = c->joyx / 120.f; if (abs(c->joyy) > 14) y = -c->joyy / 120.f; if (b & CONT_DPAD_LEFT) x = -1; if (b & CONT_DPAD_RIGHT) x = 1; if (b & CONT_DPAD_UP) y = 1; if (b & CONT_DPAD_DOWN) y = -1; yaw += (c->rtrig - c->ltrig) / 255.f * 2.2f * dt;
            if (press & CONT_A && sound[0] != SFXHND_INVALID) snd_sfx_play(sound[0], 255, 128);
            if (press & CONT_B && sound[1] != SFXHND_INVALID) snd_sfx_play(sound[1], 255, 128);
            if ((b & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) arch_exit(); }
#ifdef PILOT
        if (run > 1.5f && run < 4) y = 1; else if (run > 4 && run < 6.2f) { y = .7f; x = -.7f; } else if (run > 7) yaw += .5f * dt;
        static int shot; static const float when[] = { 1, 3, 5.6f, 9, 12, 15 }; if (shot < 6 && run > when[shot]) printf("[shot] view%d\n", shot++);
        if (run > 17) { printf("[pr] done: most vertices %d\n", most); run = -1e9f; }
#endif
        float l = sqrtf(x * x + y * y); if (l > 1) { x /= l; y /= l; l = 1; }
        if (l > .1f) { float to = yaw + atan2f(x, y), k = to - face; k -= 2 * PI * floorf((k + PI) / (2 * PI)); face += k * (dt * 9 > 1 ? 1 : dt * 9); at[0] += cosf(to) * l * 160 * dt; at[1] += sinf(to) * l * 160 * dt; }
        walk += ((l > .1f) - walk) * (dt * 7 > 1 ? 1 : dt * 7); time += dt;
        uint64_t t0 = timer_us_gettime64(); if (s.figure.nbones) figure_pose(&s, time, walk, at, face - PI / 2, moved, turned); uint64_t t1 = timer_us_gettime64(); skin += t1 - t0;
        float from[3] = { at[0] - cosf(yaw) * 330, at[1] - sinf(yaw) * 330, 190 }, to[3] = { at[0] + cosf(yaw) * 60, at[1] + sinf(yaw) * 60, 95 }; look(from, to);
        pvr_wait_ready(); uint64_t t2 = timer_us_gettime64(); nvert = 0; pvr_scene_begin();
        for (int list = 0; list < 2; list++) {
            pvr_list_begin(list ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY); if (!list) sky();
            if (s.figure.nbones) surface(&s.figure.mesh, (const float (*)[3])moved, (const float (*)[3])turned, s.figure.use, list);
            for (uint32_t i = 0; i < s.nplaced; i++) { place(&s.placed[i], list); }
            if (!list && s.figure.nbones) { for (uint32_t i = 0; i < s.nmaterials; i++) if (s.material[i].flags & (ALPHA | ADD)) { figure_pose(&s, time, walk, at, face - PI / 2, moved, turned); break; } }
            pvr_list_finish();
        }
        pvr_scene_finish(); work += timer_us_gettime64() - t2; if (nvert > most) most = nvert; frames++;
        if (now - mark > 3000000) { printf("[pr] fps %.1f, figure %u us, drawing %u us, vertices %d, at %.0f %.0f\n", frames * 1e6 / (now - mark), (unsigned)(skin / frames), (unsigned)(work / frames), nvert, at[0], at[1]); frames = 0; skin = work = 0; mark = now; }
    }
}
