/* Flat pictures that move: title, menus, what is shown over the game. Part of viewer.c. (c) 2026 Pascal Papara, GPL v3. The format: tools/shdata/screens.py */
typedef struct { uint32_t place; uint16_t w, h; uint32_t flags; } FlatRec;
typedef struct { char name[12]; uint32_t label, labels, thing, things, key, keys, ticks; } SceneRec;
typedef struct { char name[12]; uint16_t from, to; } LabelRec;
typedef struct { uint32_t face, faces; } SetRec;
typedef struct { uint16_t pic, count; uint32_t first; } FaceRec;
typedef struct { float x, y, u, v; uint32_t c; } DotRec;
typedef struct { uint16_t tick, thing; float m[6]; uint32_t times, plus; } StepRec;
typedef struct {
    void *file; uint32_t pics, scenes, labels, things; const SceneRec *scene; const LabelRec *label; const SetRec *set; const FaceRec *face; const DotRec *dot; const StepRec *key;
    const StepRec **now; struct { uint32_t next; int tick; } *at; pvr_poly_hdr_t *head; pvr_ptr_t memory;
} Screens;
static Screens title_, over_, stage_;
static float screen_z;                                  /* what comes later lies over what was before */

static void close_screens(Screens *s) {
    if (!s->file) return;
    pvr_wait_ready(); pvr_wait_render_done();
    if (s->memory) pvr_mem_free(s->memory);
    free(s->file); free(s->now); free(s->at); free(s->head); memset(s, 0, sizeof *s);
}

static void open_screens(Screens *s, const char *n) {
    uint32_t size, *h;
    close_screens(s);
    if (!(s->file = h = load(n, &size, 0))) return;
    const FlatRec *pic = (const FlatRec *)(h + 12);
    s->pics = h[1]; s->scenes = h[2]; s->labels = h[3]; s->things = h[4];
    s->scene = (const SceneRec *)(pic + s->pics); s->label = (const LabelRec *)(s->scene + s->scenes); s->set = (const SetRec *)(s->label + s->labels);
    s->face = (const FaceRec *)(s->set + s->things); s->dot = (const DotRec *)(s->face + h[5]); s->key = (const StepRec *)(s->dot + h[6]);
    uint32_t models = ((uint32_t)((const uint8_t *)(s->key + h[7]) - (uint8_t *)h) + 31) & ~31;
    if (memcmp(h, "SHD1", 4) || models + h[8] != size) stop("wrong file:", n);
    s->memory = pvr_mem_malloc(h[8] ? h[8] : 32); s->head = memalign(32, (s->pics + 1) * sizeof *s->head); s->now = calloc(s->things + 1, sizeof *s->now); s->at = calloc(s->scenes + 1, sizeof *s->at);
    if (!s->memory || !s->head || !s->now || !s->at) { printf("SHV no memory for %s\n", n); close_screens(s); return; }        /* it goes without */
    pvr_txr_load((uint8_t *)h + models, s->memory, h[8]);
    for (uint32_t i = 0; i <= s->pics; i++) {
        pvr_poly_cxt_t c;
        if (i < s->pics) pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, (pic[i].flags & 2 ? PVR_TXRFMT_RGB565 : PVR_TXRFMT_ARGB4444) | PVR_TXRFMT_TWIDDLED | (pic[i].flags & 1 ? PVR_TXRFMT_VQ_ENABLE : 0), pic[i].w, pic[i].h, (uint8_t *)s->memory + pic[i].place, PVR_FILTER_BILINEAR);
        else pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
        c.gen.culling = PVR_CULLING_NONE; c.gen.specular = PVR_SPECULAR_ENABLE; c.txr.uv_clamp = PVR_UVCLAMP_UV; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.alpha = PVR_TXRALPHA_ENABLE;
        pvr_poly_compile(&s->head[i], &c);
    }
    for (uint32_t i = 0; i < s->scenes; i++) s->at[i].tick = -1;
    printf("SHV %s: %lu pictures, %lu KB, %lu KB video memory free\n", n, (unsigned long)s->pics, (unsigned long)h[8] >> 10, (unsigned long)pvr_mem_available() >> 10);
}

static int scene_of(const Screens *s, const char *n) { for (uint32_t i = 0; i < s->scenes; i++) if (!strcmp(s->scene[i].name, n)) return i; return -1; }

/* the ticks of a part of a scene; 0: there is none */
static int part_of(const Screens *s, int scene, const char *n, int *from, int *to) {
    *from = *to = 0;
    if (scene < 0) return 0;
    for (uint32_t i = s->scene[scene].label; i < s->scene[scene].label + s->scene[scene].labels; i++) if (!strcmp(s->label[i].name, n)) { *from = s->label[i].from; *to = s->label[i].to; return 1; }
    return 0;
}

static inline uint32_t times_(uint32_t a, uint32_t b) {
    if (a == ~0u) return b;
    uint32_t o = 0; for (int i = 0; i < 32; i += 8) o |= ((a >> i & 255) * (b >> i & 255) + 127) / 255 << i;
    return o;
}

/* a scene as it is at a tick */
static void draw_scene(Screens *s, int scene, int tick, float dx, float dy) {
    if (!s->file || scene < 0) return;
    const SceneRec *c = &s->scene[scene];
    if (tick >= (int)c->ticks) tick = c->ticks - 1;
    if (tick < 0) tick = 0;
    if (s->at[scene].tick < 0 || tick < s->at[scene].tick) { s->at[scene].next = c->key; for (uint32_t i = 0; i < c->things; i++) s->now[c->thing + i] = NULL; }
    s->at[scene].tick = tick;
    for (uint32_t *k = &s->at[scene].next; *k < c->key + c->keys && s->key[*k].tick <= tick; ++*k) s->now[c->thing + (s->key[*k].thing & 0x7fff)] = &s->key[*k];
    for (uint32_t i = 0; i < c->things; i++) {
        const StepRec *k = s->now[c->thing + i]; const SetRec *g = &s->set[c->thing + i];
        if (!k || k->thing & 0x8000 || !(k->times >> 24)) continue;
        for (uint32_t f = g->face; f < g->face + g->faces; f++) {
            const FaceRec *e = &s->face[f]; const DotRec *d = &s->dot[e->first];
            header(&s->head[e->pic < s->pics ? e->pic : s->pics]); screen_z += .0002f;
            for (int j = 0; j < e->count; j++, d++) {
                pvr_vertex_t *o = pvr_dr_target();
                o->flags = j == e->count - 1 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = k->m[0] * d->x + k->m[2] * d->y + k->m[4] + dx; o->y = k->m[1] * d->x + k->m[3] * d->y + k->m[5] + dy; o->z = screen_z;
                o->u = d->u; o->v = d->v; o->argb = times_(d->c, k->times); o->oargb = k->plus; pvr_dr_commit(o);
            }
        }
    }
}

/* figures of the game, as far as the file has them: the first picture is 8 x 2 of them. x: where the first place begins, low: what they stand on, size: how high; places: how many there are, the figures take the last ones */
static void draw_figures(float x, float low, float size, int places, const uint32_t *c, const char *form, ...) {
    static const char all[] = "0123456789:/*!"; char n[24]; va_list v;
    if (!over_.file) return;
    va_start(v, form); vsnprintf(n, sizeof n, form, v); va_end(v);
    float step = size * 1.0435f, y = low - size * 42 / 41; if (places) x += step * (places - (int)strlen(n));
    for (const char *p = n; *p; p++, x += step) {
        const char *q = strchr(all, *p); if (!q) continue;
        int k = q - all; float a = (k & 7) / 8.f, b = (k >> 3) / 2.f; header(&over_.head[0]); screen_z += .0002f;
        for (int i = 0; i < 4; i++) {
            pvr_vertex_t *o = pvr_dr_target();
            o->flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = x + (i & 1) * step; o->y = y + (i >> 1) * size; o->z = screen_z; o->u = a + .002f + (i & 1) * .121f; o->v = b + .008f + (i >> 1) * .484f; o->argb = c[i]; o->oargb = 0;
            pvr_dr_commit(o);
        }
    }
}
