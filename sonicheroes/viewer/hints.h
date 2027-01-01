/* What the team says on its way, as text in the letters of the game (Snn.SHT, see hints.py). Part of viewer.c. (c) 2026 Pascal Papara, GPL v3 */
typedef struct { uint8_t c, x, y, wide; } LetterRec;
typedef struct { uint16_t group; uint8_t who, zero; uint16_t ticks, at; } ToldRec;
typedef struct { float p[3], s[3], turn; uint16_t group, all; } HintRec;
static struct { void *file; uint32_t letters, texts, places, high; const LetterRec *letter; const ToldRec *told; const HintRec *place; const char *text; pvr_ptr_t dots; pvr_poly_hdr_t head; uint8_t of[256]; } hints;
static struct { int text, left, done[64]; uint8_t next[8], count; } said_;      /* what is shown; whose texts are still to come; which places are past */

static void open_hints(const char *n) {
    uint32_t size, *h;
    if (hints.dots) pvr_mem_free(hints.dots);
    free(hints.file); memset(&hints, 0, sizeof hints); memset(&said_, 0, sizeof said_);
    if (!n || !(hints.file = h = load(n, &size, 0))) return;
    hints.letters = h[1]; hints.texts = h[2]; hints.places = h[3]; hints.high = h[5];
    hints.letter = (const LetterRec *)(h + 6); hints.told = (const ToldRec *)(hints.letter + h[1]); hints.place = (const HintRec *)(hints.told + h[2]); hints.text = (const char *)(hints.place + h[3]);
    const uint8_t *dots = (const uint8_t *)hints.text + h[4];
    if (memcmp(h, "SHT1", 4) || dots - (uint8_t *)h + 512 * (int)h[5] != (int)size) stop("wrong file:", n);
    for (uint32_t i = 0; i < h[1]; i++) hints.of[hints.letter[i].c] = i + 1;
    if (!(hints.dots = pvr_mem_malloc(512 * h[5]))) return;
    pvr_txr_load(dots, hints.dots, 512 * h[5]);
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 256, h[5], hints.dots, PVR_FILTER_BILINEAR);
    c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&hints.head, &c);
}

static void next_text(void) {
    said_.text = 0;
    if (!said_.count) return;
    said_.text = said_.next[0] + 1; said_.left = hints.told[said_.next[0]].ticks;
    memmove(said_.next, said_.next + 1, --said_.count);
}

/* one place is reached: one of them speaks, or all do one after the other */
static void tell_hint(const HintRec *r) {
    int who_[3] = { 0, 2, 1 }, n = 3;                    /* in this order they speak in the game */
    if (!r->all) {                                      /* any of them who has something to say */
        int can[3]; n = 0;
        for (int i = 0; i < 3; i++) for (uint32_t k = 0; k < hints.texts; k++) if (hints.told[k].group == r->group && hints.told[k].who == i) { can[n++] = i; break; }
        if (!n) return;
        who_[0] = can[(int)(chance() * n) % n]; n = 1;
    }
    said_.count = 0;
    for (int i = 0; i < n; i++) for (uint32_t k = 0; k < hints.texts && k < 256 && said_.count < 8; k++) if (hints.told[k].group == r->group && hints.told[k].who == who_[i]) said_.next[said_.count++] = k;
    next_text();
}

static void hint_tick(const float *p) {
    if (said_.text && --said_.left <= 0) next_text();
    for (uint32_t i = 0; i < hints.places && i < 64; i++) {
        const HintRec *r = &hints.place[i]; if (said_.done[i]) continue;
        float d[3] = { p[0] - r->p[0], p[1] + 5 - r->p[1], p[2] - r->p[2] }; int in;
        if (!r->s[1]) in = dot3(d, d) < r->s[0] * r->s[0];
        else { float c = fcos(r->turn), s = fsin(r->turn); in = fabsf(d[0] * c - d[2] * s) < r->s[0] && fabsf(d[1]) < r->s[1] && fabsf(d[0] * s + d[2] * c) < r->s[2]; }
        if (in) { said_.done[i] = 1; tell_hint(r); return; }
    }
}

#define NARROW .755f                                     /* so much narrower are they in the game than in their picture */
static int width_of(const char *s) { int w = 0; for (; *s && *s != '\n'; s++) { int k = hints.of[(uint8_t)*s]; w += k ? hints.letter[k - 1].wide : 8; } return w; }

static void draw_hint(void) {
    if (!said_.text || !hints.dots) return;
    const char *s = hints.text + hints.told[said_.text - 1].at; int wide = 0, lines = 0;
    for (const char *a = s; ; a++) { int w = width_of(a); if (w > wide) wide = w; lines++; if (!(a = strchr(a, '\n'))) break; }
    float x0 = (int)(320 - wide * NARROW / 2), x = x0, y = 404 - 14 * lines + 14;
    header(&hints.head);
    for (; *s; s++) {
        if (*s == '\n') { x = x0; y += 28; continue; }
        int k = hints.of[(uint8_t)*s]; if (!k) { x += 8 * NARROW; continue; }
        const LetterRec *l = &hints.letter[k - 1];
        for (int i = 0; i < 4; i++) {
            pvr_vertex_t *o = pvr_dr_target(); o->flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            o->x = x + (i & 1) * l->wide * NARROW; o->y = y + (i >> 1) * 26; o->z = 1.21f; o->u = (l->x + (i & 1) * l->wide) / 256.f; o->v = (l->y + (i >> 1) * 26) / (float)hints.high; o->argb = ~0u; o->oargb = 0; pvr_dr_commit(o);
        }
        x += l->wide * NARROW;
    }
}
