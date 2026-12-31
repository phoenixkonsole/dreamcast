/* What a game shows above the picture: its widgets, as convert/panes.py packs them. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
enum { W_CANVAS, W_V, W_H, W_OVER, W_BUTTON, W_BORDER, W_TEXT, W_IMAGE, W_BAR, W_SPACER, W_SIZE, W_USER, W_SWITCH };
#define UNSET -1e9f                                       /* the compiler is told that there are no NANs */
enum { L_FILL, L_LEFT, L_MIDDLE, L_RIGHT };
#define SCALE (480 / 1080.f)                                /* games think of pictures 1080 lines high */
typedef struct Pane Pane;
typedef struct {
    Obj *o; Pane *in, *sub; int16_t up, look; uint8_t kind, automatic, across, down, just, wrap, nfill, gone; const uint8_t *fill; float place[10], colour[4], second[4], font, wide[2];
    float want[2], box[4], last, alpha, move[2], tint[4], fade;          /* tint and fade: what animations say */
} Leaf;
typedef struct { Obj *o; Pane *in; const uint8_t *data; float at, length, rate; int loops; uint8_t on, back, turns; } Clip;
struct Pane { Obj *o; Leaf *leaf; int n; Clip *clip; int nclip; Piece *of; float draw[2]; };
static Obj *panes[32]; static int npanes; static Leaf *chosen;
#define PANE(x) ((x) && (x)->kind == K_WIDGET && (x)->thing && !(x)->gone && is_a(x, ID("UserWidget")) ? (Pane *)(x)->thing : NULL)
#define LEAF(x) ((x) && (x)->kind == K_LEAF && !(x)->gone ? (Leaf *)(x)->thing : NULL)

static const uint8_t *skipwidget(const uint8_t *p) { p += 9 + 43 + 48; int n = *p++; p += 3 * n; const uint8_t *h = here; here = p; setvars(NULL); p = here; here = h; return p; }
static const uint8_t *skipclip(const uint8_t *p) { p += 6; int n = *p++; while (n--) { p += 3; int c = *p++; while (c--) p = skipkeys(p); } return p; }
static const uint8_t *skippanes(const uint8_t *p) { int n = g2(&p); while (n--) p = skipwidget(p); n = g2(&p); while (n--) p = skipclip(p); return p; }
/* fills an object of a widget class with its tree. deep: widgets can hold others */
static Pane *unfold(Obj *o, int deep) {
    Pane *w = get(sizeof *w); if (!w) return NULL; o->thing = w; w->o = o; const uint8_t *p = ways[o->cls].pane; if (!p) return w; w->n = g2(&p); if (!(w->leaf = get((w->n + 1) * sizeof(Leaf)))) { w->n = 0; return w; }
    for (int i = 0; i < w->n; i++) {
        Leaf *l = &w->leaf[i]; l->in = w; l->kind = *p++; l->up = (int16_t)g2(&p); int var_ = g2(&p), cls = g2(&p), name = g2(&p); for (int k = 0; k < 10; k++) l->place[k] = gf(&p); l->automatic = *p++; l->across = *p++; l->down = *p++;
        for (int k = 0; k < 4; k++) l->colour[k] = gf(&p); for (int k = 0; k < 4; k++) l->second[k] = gf(&p); l->font = gf(&p); l->wide[0] = gf(&p); l->wide[1] = gf(&p); l->just = *p++; l->wrap = *p++; l->look = (int16_t)g2(&p); l->nfill = *p++; l->fill = p; p += 3 * l->nfill;
        for (int k = 0; k < 4; k++) l->tint[k] = UNSET; l->fade = UNSET; int user = l->kind == W_USER && deep < 6; if (cls >= pr.ncls || !(l->o = thing(cls, name, user ? K_WIDGET : K_LEAF, user ? NULL : l))) { w->n = i; return w; }
        if (user) l->sub = unfold(l->o, deep + 1); const uint8_t *h = here; here = p; setvars(l->o); p = here; here = h; set(o, var_, obj(l->o));
    }
    w->nclip = g2(&p); if (!(w->clip = get((w->nclip + 1) * sizeof(Clip)))) { w->nclip = 0; return w; }
    for (int i = 0; i < w->nclip; i++) { Clip *c = &w->clip[i]; c->data = p; int name = g2(&p); c->length = gf(&p); c->in = w; c->o = thing(class_(ID("WidgetAnimation")), name, K_CLIP, c); if (c->o) set(o, name, obj(c->o)); p = skipclip(c->data); }
    const uint8_t *k = ways[o->cls].ears; int m = g2(&k); while (m--) { int c = g2(&k), l = g2(&k), f = g2(&k); Val *v = var(geto(o, c), l); Arr *x = v ? arr(v) : NULL; Val d = zero(T_DELEGATE), *z; d.o = o; d.h = f; if (x && (z = room(x))) *z = d; }
    return w;
}
static Obj *newpane(int cls) { Obj *o = thing(cls, pr.cls[cls].name, K_WIDGET, NULL); if (!o || !unfold(o, 0)) return NULL; happen(o, ID("OnInitialized"), NULL, 0); return o; }
static void construct(Obj *o) { Pane *w = PANE(o); if (!w) return; for (int i = 0; i < w->n; i++) if (w->leaf[i].sub) construct(w->leaf[i].o); if (!o->begun) { o->begun = 1; happen(o, ID("PreConstruct"), &(Val){ .t = T_BOOL }, 1); } happen(o, ID("Construct"), NULL, 0); }
/* widgets that hang in the level: made with the actor, and seen where they are */
static Pane *hanging(Piece *p) { return p->board ? PANE(p->board) : NULL; }
static void board(Piece *p) { Val *c = var(p->o, ID("WidgetClass")); if (!c || c->t != T_CLASS || p->board) return; p->board = newpane(c->i); Pane *w = hanging(p); if (!w) return; w->of = p; Val *d = var(p->o, ID("DrawSize")); w->draw[0] = d ? field(d, ID("X"), 500) : 500; w->draw[1] = d ? field(d, ID("Y"), 500) : 500; construct(p->board); }

static const char *said_(const Leaf *l) { Val *v = var(l->o, ID("Text")); return v ? chars(v) : ""; }
static float tall(const Leaf *l) { float s = l->font * 1.56f * SCALE; return s < 15 ? 15 : s; }
/* one line after the other: how many letters the next has. wide: 0: only where the text itself breaks */
static int nextline(const char *s, float size, float wide) {
    int n = 0, gap = 0; while (s[n] && s[n] != '\n') { if (s[n] == ' ') gap = n; if (wide > 0 && n && live_wide(s, n + 1) * size / 26 > wide + 1) return gap ? gap : n; n++; } return n;
}
static int seen_(const Leaf *l) { int v = geti(l->o, ID("Visibility"), 0); return v == 1 ? 0 : v == 2 ? 2 : 1; }      /* 0: not there, 2: only its room */
static void inner(const Leaf *l, const Leaf *k, float *pad) { for (int i = 0; i < 4; i++) pad[i] = k->place[i] * SCALE; (void)l; }
static void wants(Pane *w) {
    for (int i = 0; i < w->n; i++) { Leaf *l = &w->leaf[i]; l->want[0] = l->want[1] = 0; l->gone = !seen_(l) || (l->up >= 0 && w->leaf[l->up].gone); if (l->up >= 0 && w->leaf[l->up].kind == W_SWITCH) { int k = 0; for (int j = 0; j < i; j++) k += w->leaf[j].up == l->up; if (k != geti(w->leaf[l->up].o, ID("ActiveWidgetIndex"), (int)w->leaf[l->up].wide[0])) l->gone = 1; } }
    for (int i = w->n; i--;) {
        Leaf *l = &w->leaf[i]; if (l->gone) continue; float *q = l->want;
        if (l->kind == W_TEXT) { const char *s = said_(l); float size = tall(l), most = l->wrap ? l->last : 0; while (*s) { int n = nextline(s, size, most); float x = live_wide(s, n) * size / 26; if (x > q[0]) q[0] = x; q[1] += size; s += n; if (*s) s++; } if (!q[1]) q[1] = size; }
        else if (l->kind == W_IMAGE || l->kind == W_SPACER) { q[0] = l->wide[0] * SCALE; q[1] = l->wide[1] * SCALE; }
        else if (l->kind == W_BAR) { if (q[1] < 10 * SCALE) q[1] = 10 * SCALE; }
        else if (l->kind == W_SIZE) { if (l->wide[0]) q[0] = l->wide[0] * SCALE; if (l->wide[1]) q[1] = l->wide[1] * SCALE; }
        else if (l->kind == W_USER && l->sub) { wants(l->sub); if (l->sub->n) memcpy(q, l->sub->leaf[0].want, 8); }
        else if (l->kind == W_BUTTON) { q[0] += 24 * SCALE; q[1] += 3 * SCALE; }
        if (l->up < 0) continue;
        Leaf *u = &w->leaf[l->up]; if (u->kind == W_CANVAS) continue; float pad[4]; inner(u, l, pad); float x = q[0] + pad[0] + pad[2], y = q[1] + pad[1] + pad[3];
        if (u->kind == W_V) { u->want[0] = fmaxf(u->want[0], x); u->want[1] += y; } else if (u->kind == W_H) { u->want[0] += x; u->want[1] = fmaxf(u->want[1], y); } else { u->want[0] = fmaxf(u->want[0], x); u->want[1] = fmaxf(u->want[1], y); }
    }
}
static void within(float *a, float *b, float want, int how) { float w = *b - *a; if (how == L_FILL || (want > w && w > 0)) return; if (how == L_LEFT) *b = *a + want; else if (how == L_RIGHT) *a = *b - want; else { *a += (w - want) / 2; *b = *a + want; } }
static void places(Pane *w, const float *box) {
    if (w->n) memcpy(w->leaf[0].box, box, 16);
    for (int i = 0; i < w->n; i++) {
        Leaf *u = &w->leaf[i]; if (u->gone) continue; if (u->kind != W_TEXT || i == 0 || w->leaf[u->up].kind == W_CANVAS) u->last = u->box[2] - u->box[0]; if (u->sub) { places(u->sub, u->box); continue; } if (u->kind == W_TEXT) continue; int along = u->kind == W_H ? 0 : 1; float fixed = 0, shares = 0, at = u->box[along];
        if (u->kind == W_V || u->kind == W_H) { for (int j = i + 1; j < w->n; j++) { Leaf *l = &w->leaf[j]; if (l->up != i || l->gone) continue; shares += l->place[4]; fixed += (l->place[along] + l->place[along + 2]) * SCALE + (l->place[4] ? 0 : l->want[along]); } }
        float spare_ = fmaxf(0, u->box[along + 2] - u->box[along] - fixed);
        for (int j = i + 1; j < w->n; j++) {
            Leaf *l = &w->leaf[j]; if (l->up != i || l->gone) continue; float *b = l->box; const float *p = l->place;
            if (u->kind == W_CANVAS) for (int k = 0; k < 2; k++) {
                float s = u->box[k + 2] - u->box[k], a = u->box[k] + p[4 + k] * s, e = u->box[k] + p[6 + k] * s; if (e - a > .5f) { b[k] = a + p[k] * SCALE; b[k + 2] = e - p[k + 2] * SCALE; continue; }
                float size = l->automatic ? l->want[k] : p[k + 2] * SCALE; b[k] = a + p[k] * SCALE - p[8 + k] * size; b[k + 2] = b[k] + size; }
            else {
                float pad[4]; inner(u, l, pad); memcpy(b, u->box, 16); int kind = u->kind; if (kind == W_V || kind == W_H) { float size = l->place[4] ? spare_ * l->place[4] / shares : l->want[along]; b[along] = at; b[along + 2] = at + size + pad[along] + pad[along + 2]; at = b[along + 2]; }
                for (int k = 0; k < 2; k++) { b[k] += pad[k]; b[k + 2] -= pad[k + 2]; if (!k && l->kind == W_TEXT) l->last = b[2] - b[0]; within(&b[k], &b[k + 2], l->want[k], k ? l->down : l->across); }
            }
        }
    }
}
static uint32_t ink(const float *c, float alpha) { uint32_t o = 0; for (int i = 0; i < 4; i++) { int k = i == 0 ? 3 : i - 1; float v = c[k]; v = v < 0 ? 0 : v > 1 ? 1 : v; if (k < 3) v = powf(v, 1 / 2.2f); else v *= alpha; o = o << 8 | (uint32_t)(v * 255 + .5f); } return o; }
static void paint(Pane *w, float alpha, float zoom_, const float *at) {      /* at: where the middle comes to lie, NULL: as it is */
    for (int i = 0; i < w->n; i++) {
        Leaf *l = &w->leaf[i]; Leaf *u = l->up >= 0 ? &w->leaf[l->up] : NULL; if (l->gone) continue; float own = (l->fade < -9e8f) ? getf(l->o, ID("RenderOpacity"), 1) : l->fade; l->alpha = seen_(l) == 2 ? 0 : own * (u ? u->alpha : alpha); if (l->alpha < .004f) { l->alpha = 0; continue; }
        float b[4], c[4], mx = 0, my = 0; for (Leaf *q = l; q; q = q->up >= 0 ? &w->leaf[q->up] : NULL) { mx += q->move[0]; my += q->move[1]; } for (int k = 0; k < 4; k++) { b[k] = l->box[k] + (k & 1 ? my : mx) * SCALE; if (at) b[k] = at[k & 1] + (b[k] - (k & 1 ? 240 : 320)) * zoom_; c[k] = (l->tint[k] < -9e8f) ? l->colour[k] : l->tint[k]; }
        int on = geti(l->o, ID("bIsEnabled"), 1); float a = l->alpha * (on ? 1 : .5f), fat = 1; if (!at && (b[2] < 0 || b[0] > 640 || b[3] < 0 || b[1] > 480)) continue;
        if (l->sub) paint(l->sub, l->alpha, zoom_, at);
        else if (l->kind == W_TEXT) {
            const char *s = said_(l); float size = tall(l), most = l->wrap ? l->box[2] - l->box[0] : 0, y = b[1]; if (at) fat = zoom_; if (c[3] * a < .004f) continue;
            while (*s) { int n = nextline(s, size, most); float x = b[0], k = live_wide(s, n) * size * fat / 26; if (l->just == L_MIDDLE) x += (b[2] - b[0] - k) / 2; else if (l->just == L_RIGHT) x = b[2] - k; live_text(x, y, size * fat, ink(c, a), s, n); y += size * fat; s += n; if (*s) s++; }
        } else if (l->kind == W_IMAGE || l->kind == W_BORDER) { if (l->look >= 0) live_picture(b[0], b[1], b[2], b[3], ink(c, a), l->look); else live_box(b[0], b[1], b[2], b[3], ink(c, a)); }
        else if (l->kind == W_BUTTON) { float q[4] = { c[0] * .5f, c[1] * .5f, c[2] * .5f, c[3] }; if (l == chosen) { q[0] = q[0] * .5f + .4f; q[1] = q[1] * .5f + .28f; q[2] *= .4f; q[3] = fmaxf(q[3], .8f); } if (l->look >= 0) live_picture(b[0], b[1], b[2], b[3], ink(q, a), l->look); else live_box(b[0], b[1], b[2], b[3], ink(q, a)); }
        else if (l->kind == W_BAR) { static const float back[4] = { .02f, .02f, .03f, .7f }; float k = getf(l->o, ID("Percent"), 0); k = k < 0 ? 0 : k > 1 ? 1 : k; live_box(b[0], b[1], b[2], b[3], ink(back, a)); if (k > 0) { if (l->look >= 0) live_picture(b[0], b[1], b[0] + (b[2] - b[0]) * k, b[3], ink(c, a), l->look); else live_box(b[0], b[1], b[0] + (b[2] - b[0]) * k, b[3], ink(c, a)); } }
    }
}
static void lay(Pane *w, float x, float y) { float b[4] = { 320 - x / 2, 240 - y / 2, 320 + x / 2, 240 + y / 2 }; wants(w); places(w, b); }
/* the games' own functions that say what is to be read there */
static void fills(Pane *w) {
    for (int i = 0; i < w->n; i++) { Leaf *l = &w->leaf[i]; if (l->sub) fills(l->sub); const uint8_t *p = l->fill; for (int k = 0; k < l->nfill; k++) { int what = *p++, f = g2(&p); static const char *const names[] = { "Text", "Percent", "Visibility", "", "bIsEnabled" };
        Val r = zero(T_NONE); if (what & 16) { what &= 15; const Val *s = var(w->o, f); if (s) r = copy(s); } else event(w->o, f, NULL, 0, &r); if (pr.err[0]) { printf("PR in %s.%s: %s\n", w->o->name, pr_name(f), pr.err); pr.err[0] = 0; pr.warnings++; } else if (what == 3) { Val *s = part(&r, ID("SpecifiedColor")); if (!s) s = &r; l->colour[0] = field(s, ID("R"), 1); l->colour[1] = field(s, ID("G"), 1); l->colour[2] = field(s, ID("B"), 1); l->colour[3] = field(s, ID("A"), 1); }
        else if (what == 5) { Val *s = part(&r, ID("ResourceObject")); typeof(things) t = s && s->t == T_OBJ && s->o && s->o->kind == K_ASSET ? s->o->thing : NULL; if (t && t->what == 5) l->look = t->i; } else if (what < 5 && r.t != T_NONE) set(l->o, name_id(names[what]), copy(&r)); drop(&r); } }
}
static void cliptick(Clip *c, float dt) {
    if (!c->on) return; Pane *w = c->in; c->at += dt * c->rate; int over = 0; if (c->at >= c->length) { if (c->turns) c->back ^= 1; if (c->loops == 1) { c->at = c->length; over = 1; } else { if (c->loops) c->loops--; c->at = c->length > 0 ? fmodf(c->at, c->length) : 0; } }
    float t = c->back && !over ? c->length - c->at : c->back != (over && c->turns) ? 0 : c->at; const uint8_t *p = c->data + 6; int n = *p++;
    while (n--) { Leaf *l = &w->leaf[g2(&p) % (w->n ? w->n : 1)]; int what = *p++, m = *p++; for (int k = 0; k < m; k++) { const uint8_t *q = p; if (g2(&q)) { float v = curve(p, t); if (what == 0) l->tint[k & 3] = v; else if (what == 1) l->fade = v; else if (what == 2) l->move[k & 1] = v; else set(l->o, ID("Percent"), num(v)); } p = skipkeys(p); } }
    if (over) { c->on = 0; tell(c->o, ID("OnAnimationFinished"), NULL, 0); Val v = obj(c->o); happen(w->o, ID("OnAnimationFinished"), &v, 1); }
}
static void panetick(Pane *w, float dt, int fresh) { for (int i = 0; i < w->n; i++) if (w->leaf[i].sub) panetick(w->leaf[i].sub, dt, 0); for (int i = 0; i < w->nclip; i++) cliptick(&w->clip[i], dt); Val v[2] = { zero(T_OTHER), num(dt) }; happen(w->o, ID("Tick"), v, 2); if (fresh) fills(w); }
static int buttons_(Pane *w, Leaf **o, int n) { for (int i = 0; i < w->n; i++) { Leaf *l = &w->leaf[i]; if (l->gone || seen_(l) != 1) continue; if (l->sub) n = buttons_(l->sub, o, n); else if (l->kind == W_BUTTON && n < 32 && geti(l->o, ID("bIsEnabled"), 1) && geti(l->o, ID("Visibility"), 0) != 3) o[n++] = l; } return n; }
static int shown_(const Pane *w) { return w && geti(w->o, ID("Visibility"), 0) != 1 && geti(w->o, ID("Visibility"), 0) != 2; }
static void hovered(Leaf *l) { if (l == chosen) return; if (chosen) tell(chosen->o, ID("OnUnhovered"), NULL, 0); chosen = l; if (l) tell(l->o, ID("OnHovered"), NULL, 0); }
/* a menu: the stick or the digital pad goes from button to button, A presses */
static void menu(const Pad *pad, uint32_t down) {
    static int held; Leaf *b[32]; int n = 0; for (int i = 0; i < npanes; i++) { Pane *w = PANE(panes[npanes - 1 - i]); if (shown_(w) && !n) n = buttons_(w, b, n); }       /* only what lies on top */ int open = uionly || (boss && geti(boss, ID("bShowMouseCursor"), 0)); if (!open || !n) { if (chosen) hovered(NULL); held = 1; return; }
    int k = 0; while (k < n && b[k] != chosen) k++; if (k == n) { hovered(b[k = 0]); held = 1; } int x = (pad->axis[0] > .5f) - (pad->axis[0] < -.5f), y = (pad->axis[1] < -.5f) - (pad->axis[1] > .5f); if (down & 1 << B_UP) y = -1; if (down & 1 << B_DOWN) y = 1; if (down & 1 << B_LEFT) x = -1; if (down & 1 << B_RIGHT) x = 1; int pushed = x || y;
    if (pushed && (!held || down)) { float best = 1e9f; Leaf *to = NULL; const float *a = b[k]->box; for (int i = 0; i < n; i++) { if (i == k) continue; const float *q = b[i]->box; float dx = (q[0] + q[2] - a[0] - a[2]) / 2, dy = (q[1] + q[3] - a[1] - a[3]) / 2, go = dx * x + dy * y, by = fabsf(dx * y) + fabsf(dy * x); if (go > 1 && go + 2 * by < best) { best = go + 2 * by; to = b[i]; } } if (to) hovered(to); } held = pushed;
    if (down & 1 << B_A && chosen) { Obj *o = chosen->o; tell(o, ID("OnPressed"), NULL, 0); tell(o, ID("OnClicked"), NULL, 0); tell(o, ID("OnReleased"), NULL, 0); }
}
static void widgets(float dt, const Pad *pad, uint32_t down) {
    int many = npanes; for (int i = 0; i < npanes && i < many; i++) { Pane *w = PANE(panes[i]); if (!w) continue; if (!shown_(w)) continue; panetick(w, dt, (frame_ + i) % 5 == 0 || !w->draw[0]); if (!w->draw[0]) w->draw[0] = 640, w->draw[1] = 480; lay(w, 640, 480); }
    for (int i = 0; i < nparts; i++) { Piece *p = parts_[i]; if (!p || !p->board || p->dark || p->a->dark) continue; Pane *w = PANE(p->board); if (!w) continue; panetick(w, dt, (frame_ + i) % 5 == 0); lay(w, w->draw[0] * SCALE, w->draw[1] * SCALE); }
    menu(pad, down);
}
void live_panes(void) {
    for (int i = 0; i < nparts; i++) { Piece *p = parts_[i]; if (!p || !p->board || p->dark || p->a->dark) continue; Pane *w = PANE(p->board); float at[3]; if (!shown_(w) || !w->n) continue; where(p); float q[3] = { p->w[0][3], p->w[1][3], p->w[2][3] }; if (!live_where(q, at)) continue; int screen = geti(p->o, ID("Space"), 0); if (!screen && (game.eye[0] - q[0]) * p->w[0][0] + (game.eye[1] - q[1]) * p->w[1][0] + (game.eye[2] - q[2]) * p->w[2][0] <= 0) continue; float z = screen ? 1 : at[2] * p->size[2] / SCALE; if (z < .12f) continue; paint(w, 1, z > 3 ? 3 : z, at); }
    for (int i = 0; i < npanes; i++) { Pane *w = PANE(panes[i]); if (shown_(w)) paint(w, getf(w->o, ID("RenderOpacity"), 1), 1, NULL); }
}
/* what the games ask for */
G(Create, 2) OBJ(NULL) if (a[1]->t != T_CLASS) return; OBJ(newpane(a[1]->i)) }
G(AddToViewport, 0) if (!me || npanes == 32) return; for (int i = 0; i < npanes; i++) if (panes[i] == me) return; panes[npanes++] = me; construct(me); }
G(RemoveFromParent, 0) for (int i = 0; i < npanes; i++) if (panes[i] == me) { memmove(&panes[i], &panes[i + 1], (--npanes - i) * sizeof *panes); Pane *w = PANE(me); if (chosen && w && chosen->in == w) chosen = NULL; happen(me, ID("Destruct"), NULL, 0); return; } Leaf *l = LEAF(me); if (l) set(me, ID("Visibility"), whole(1)); }
G(RemoveAllWidgets, 0) npanes = 0; chosen = NULL; }
G(IsInViewport, 0) int k = 0; for (int i = 0; i < npanes; i++) k |= panes[i] == me; BOOL(k) }
G(GetAllWidgetsOfClass, 3) Arr *x = arr(a[1]); if (!x) return; Val none_ = zero(T_ARR); none_.a = NULL; assign(a[1], &none_); if (a[2]->t != T_CLASS || !(x = arr(a[1]))) return; for (int i = 0; i < npanes; i++) if (is_a(panes[i], pr.cls[a[2]->i].name)) { Val *z = room(x); if (z) *z = obj(panes[i]); } }
G(SetInputMode_UIOnlyEx, 0) uionly = 1; } G(SetInputMode_GameAndUIEx, 0) uionly = 0; } G(SetInputMode_GameOnly, 0) uionly = 0; }
G(GetViewportSize, 0) if (n == 1) { Val v = make(ID("Vector2D")); put(&v, ID("X"), num(640 / SCALE)); put(&v, ID("Y"), num(480 / SCALE)); *r = v; } else if (n > 1) { give(a[0], whole(640 / SCALE)); give(a[1], whole(480 / SCALE)); } }
G(SetPositionInViewport, 1) Pane *w = PANE(me); if (!w || !w->n || w->of) return; w->leaf[0].move[0] = field(a[0], ID("X"), 0); w->leaf[0].move[1] = field(a[0], ID("Y"), 0); }
G(GetUserWidgetObject, 0) Piece *p = PART(me); OBJ(p ? p->board : NULL) }
G(PlayAnimation, 1) Clip *c = a[0]->t == T_OBJ && a[0]->o && a[0]->o->kind == K_CLIP ? a[0]->o->thing : NULL; if (!c) return; c->at = n > 1 ? F(1) : 0; c->loops = n > 2 ? a[2]->i : 1; int m = n > 3 ? a[3]->i : 0; c->back = m == 1; c->turns = m == 2; c->rate = n > 4 && a[4]->t == T_FLOAT && F(4) > 0 ? F(4) : 1; c->on = 1; cliptick(c, 0); }
G(StopAnimation, 1) if (a[0]->t == T_OBJ && a[0]->o && a[0]->o->kind == K_CLIP) ((Clip *)a[0]->o->thing)->on = 0; } G(IsAnimationPlaying, 1) BOOL(a[0]->t == T_OBJ && a[0]->o && a[0]->o->kind == K_CLIP && ((Clip *)a[0]->o->thing)->on) }
G(SetText, 1) set(me, ID("Text"), copy(a[0])); } G(GetText, 0) Val *v = var(me, ID("Text")); if (v) *r = copy(v); } G(SetPercent, 1) set(me, ID("Percent"), num(F(0))); } G(SetIsEnabled, 1) set(me, ID("bIsEnabled"), yes(a[0]->i)); } G(SetRenderOpacity, 1) set(me, ID("RenderOpacity"), num(F(0))); Leaf *l = LEAF(me); if (l) l->fade = UNSET; }
static void colour_(Obj *me, Val *v) { Leaf *l = LEAF(me); Val *s = part(v, ID("SpecifiedColor")); if (!s) s = v; if (l) { static const char *const c[] = { "R", "G", "B", "A" }; for (int i = 0; i < 4; i++) { l->colour[i] = field(s, name_id(c[i]), 1); l->tint[i] = UNSET; } } }
G(SetColorAndOpacity, 1) colour_(me, a[0]); } G(SetFillColorAndOpacity, 1) colour_(me, a[0]); } G(SetBackgroundColor, 1) colour_(me, a[0]); } G(SetBrushColor, 1) colour_(me, a[0]); } G(SetActiveWidgetIndex, 1) set(me, ID("ActiveWidgetIndex"), whole(a[0]->i)); }
G(IsHovered, 0) BOOL(chosen && chosen->o == me) }
