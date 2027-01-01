/* Textures in all their sharpness, for what is near: in the graphics memory each has a small version, and the larger ones stay on the disc until somebody comes
   close enough to see the difference. A thread reads them, the room is shared by what gains most from it. Part of stage.c. (c) 2026 Pascal Papara, GPL v3 */
#include <kos/thread.h>
#include <kos/sem.h>
typedef struct { pvr_ptr_t low, high; uint16_t have, trying; float need; } Fine;     /* have: the size that is there now, need: the size that would be seen */
typedef struct { float lo[3], hi[3], rate; } Spread;                          /* a part of a model, and how many centimetres its texture goes over once */
static Fine *fine_; static Spread **spread_; static int nfine, fine_over, fine_on; static uint32_t fine_most; static uint8_t *fine_room; static uint32_t fine_wide; static semaphore_t fine_go = SEM_INITIALIZER(0);
uint32_t stage_keep;                                    /* graphics memory somebody else will need */
int (*stage_more)(uint32_t at, uint32_t bytes, void *to);      /* reads from the file of the scene */
static volatile struct { int state, what, tex; uint32_t at, bytes, size; void *to; } fine_job;     /* state: 0 nothing to do, 1 reading, 2 read, 3 the disc did not want to. what: 0 a texture, 1 one for the hour, 2 a part of a house */
enum { CLOSE = 12000, NEARBY = 1200 * 1024 };            /* points of a part of a house at most, and memory for all of them */
static int day_has[2] = { 4, 3 }, day_keep, day_wait, day_next, ndays; static uint32_t near_used; static Placed **near_; static int nnear;
/* The room is cut into squares as large as a texture of 256 points. One of 512 takes four of them, one of 1024 sixteen, always from a multiple of that: so it never falls apart.
   who: 0 free, otherwise the texture + 1. wait: the chip still draws so many pictures with what was there */
enum { SQUARES = 256, KEPT = 65535 }; static uint8_t *fine_pool; static uint32_t fine_unit; static int nsquares; static uint16_t fine_who[SQUARES]; static uint8_t fine_wait[SQUARES];
static uint32_t fine_bytes(uint32_t size) { uint32_t n = 0; for (uint32_t k = size; k; k /= 2) n += k * k; return (2048 + 1 + n / 4 + 31) & ~31; }       /* the smaller sizes come first in the file */
static void *fine_reads(void *nothing) { (void)nothing; for (;;) { sem_wait(&fine_go); if (fine_over) return NULL; fine_job.state = stage_more(fine_job.at, fine_job.bytes, fine_job.to) ? 2 : 3; } }
static void fine_shows(int i, pvr_ptr_t p, uint32_t size) {
    uint32_t l = 0; while (8u << l < size) l++; for (uint32_t k = 0; k < s->nmaterials; k++) if (s->material[k].texture == i) for (int j = 0; j < 2; j++) { pvr_poly_hdr_t *h = &hdr[j][k]; h->mode2 = (h->mode2 & ~0x3fu) | l << 3 | l; h->mode3 = (h->mode3 & ~0x1fffffu) | ((uint32_t)p & 0xfffff8) >> 3; }
}
static int fine_squares(uint32_t size) { return size <= 256 ? 1 : size <= 512 ? 4 : 16; }
static void fine_drops(int i) { for (int k = 0; k < nsquares; k++) if (fine_who[k] == i + 1) { fine_who[k] = 0; fine_wait[k] = 4; } }
static void fine_back(int i) { fine_shows(i, fine_[i].low, s->texture[i].size); fine_drops(i); fine_[i].high = NULL; fine_[i].have = s->texture[i].size; }
/* where a texture could go with the least loss: the first square, or -1. worst: nothing may go that helps more than this */
static int fine_place(int n, int me, float worst) {
    int best = -1; float least = 1e9f;
    for (int k = 0; k + n <= nsquares; k += n) { float loss = 0; for (int j = k; j < k + n; j++) if (fine_who[j] == KEPT) { loss = 1e9f; break; } else if (fine_who[j]) { int i = fine_who[j] - 1; float g = i == me ? .1f : fine_[i].need / s->texture[i].size; if (g >= worst) { loss = 1e9f; break; } if (j == k || fine_who[j - 1] != fine_who[j]) loss += .2f + g; } if (loss < least) { least = loss; best = k; } }
    return best;
}
static Spread *fine_spread(const Mesh *m) {
    Spread *o = malloc((m->nparts + 1) * sizeof *o); if (!o) return NULL;
    for (uint32_t k = 0; k < m->nparts; k++) {
        Spread *q = &o[k]; for (int j = 0; j < 3; j++) { q->lo[j] = 1e30f; q->hi[j] = -1e30f; } float area = 0, on = 0; const uint16_t *w = m->part[k].w; uint32_t n = m->part[k].n;
        for (uint32_t i = 0; i < n; i++) {
            if (w[i] == 0xffff) continue; const float *p = m->pos[w[i]]; for (int j = 0; j < 3; j++) { if (p[j] < q->lo[j]) q->lo[j] = p[j]; if (p[j] > q->hi[j]) q->hi[j] = p[j]; }
            if (i + 2 >= n || w[i + 1] == 0xffff || w[i + 2] == 0xffff) continue; const float *a = m->pos[w[i + 1]], *b = m->pos[w[i + 2]], *u = m->uv[w[i]], *v = m->uv[w[i + 1]], *t = m->uv[w[i + 2]]; float e[3], f[3], c[3]; for (int j = 0; j < 3; j++) { e[j] = a[j] - p[j]; f[j] = b[j] - p[j]; } cross(c, e, f); area += sqrtf(dot(c, c)); on += fabsf((v[0] - u[0]) * (t[1] - u[1]) - (v[1] - u[1]) * (t[0] - u[0]));
        }
        q->rate = on > 1e-9f ? sqrtf(area / on) : 0;
    }
    return o;
}
static void fine_open(pvr_ptr_t *tex) {                 /* tex: where the small ones are */
    uint32_t n = 0, figures = s->nfigures, most = 0, close = 0; if (!stage_more) return;
    for (uint32_t i = 0; i < s->ntextures; i++) { const Texture *x = &s->texture[i]; if (x->day) { ndays++; if (x->size > most) most = x->size; } else if (x->fine) { n++; if (x->fine > most) most = x->fine; } }
    for (uint32_t i = 0; i < s->nplaced; i++) close += s->placed[i].more != 0;
    if (!n && !ndays && !close) return;
    fine_ = calloc(s->ntextures + 1, sizeof *fine_); near_ = calloc(close + 1, sizeof *near_); if (!fine_ || !near_) return;
    if (n) {
        fine_unit = fine_bytes(256); fine_most = pvr_mem_available(); fine_most = fine_most > stage_keep ? fine_most - stage_keep : 0; fine_most = fine_most > 64 * 1024 ? fine_most - 32 * 1024 : 0; nsquares = fine_most / fine_unit; if (nsquares > SQUARES) nsquares = SQUARES; while (most > 256 && fine_squares(most) * 3 / 2 > nsquares) most /= 2;
        if (!nsquares || !(fine_pool = pvr_mem_malloc(nsquares * fine_unit)) || !(spread_ = calloc(s->nmeshes + figures * 3 + 1, sizeof *spread_))) n = 0;
        for (uint32_t i = 0; n && i < s->nmeshes + figures * 3; i++) if (!(spread_[i] = fine_spread(i < s->nmeshes ? &s->mesh[i] : &s->figure[(i - s->nmeshes) / 3].skin[(i - s->nmeshes) % 3].mesh))) n = 0;
    }
    fine_wide = most; if (most && !(fine_room = memalign(32, (fine_bytes(most) + 2047) & ~2047))) { n = ndays = 0; if (!close) return; }
    for (uint32_t i = 0; i < s->ntextures; i++) { fine_[i].low = tex[i]; fine_[i].have = s->texture[i].size; }
    if (!thd_create(1, fine_reads, NULL)) return; nfine = n; fine_on = 1;
    printf("[fine] %u textures have larger versions, room for %u bytes, up to %u points; %d for the hours, %u parts of houses\n", (unsigned)n, (unsigned)(nsquares * fine_unit), (unsigned)most, ndays, (unsigned)close);
}
void stage_close(void) { if (fine_on) { while (fine_job.state == 1) thd_sleep(5); fine_over = 1; sem_signal(&fine_go); fine_on = 0; } }
static void fine_wish(const Spread *q, const uint32_t *use, uint32_t n, const float *e, const float *l) {     /* e: the eye as the model sees it, l: how long its directions are here */
    for (uint32_t k = 0; k < n; k++) {
        int i = s->material[use[k]].texture; if (i < 0 || !s->texture[i].fine || s->texture[i].day || !q[k].rate) continue; float d = 0; for (int j = 0; j < 3; j++) { float a = q[k].lo[j] - e[j], b = e[j] - q[k].hi[j]; a = a > b ? a : b; if (a > 0) d += a * a * l[j] * l[j]; }
        d = sqrtf(d); float need = zoom * q[k].rate * l[2] / (d < 60 ? 60 : d); if (need > fine_[i].need) fine_[i].need = need;
    }
}
static void fine_wishes(const Person *p, int n) {
    for (uint32_t i = 0; i < s->ntextures; i++) fine_[i].need = 0;
    for (int i = 0; i < nsight; i++) {
        const Placed *q = &s->placed[sight[i]]; int f = less[sight[i]]; float e[3], l[3]; for (int j = 0; j < 3; j++) { float c[3] = { q->m[0][j], q->m[1][j], q->m[2][j] }, d[3] = { eye[0] - q->m[0][3], eye[1] - q->m[1][3], eye[2] - q->m[2][3] }, w = dot(c, c); e[j] = w > 0 ? dot(c, d) / w : 0; l[j] = sqrtf(w); }
        const Close *o = f ? NULL : q->close; if (o) { if (o->spread) fine_wish(o->spread, o->use, o->nuse, e, l); } else fine_wish(spread_[q->mesh[f]], q->use[f], q->nuse[f], e, l);
    }
    for (int i = 0; i < n; i++) if (p[i].figure >= 0 && p[i].figure < (int)s->nfigures) {
        float c[3] = { p[i].at[0], p[i].at[1], p[i].at[2] + 90 }, z; if (!visible(c, 130, &z) || z > 1000) continue; const Skin *k = &s->figure[p[i].figure].skin[0]; const float one[3] = { 1, 1, 1 }; float e[3] = { z * .7f, z * .7f, 90 }; fine_wish(spread_[s->nmeshes + p[i].figure * 3], k->use, k->mesh.nparts, e, one);
    }
}
static int day_index(int turn) { return (hour_ & 1) == turn ? hour_ : hour_ + 1; }
static float day_share(int turn) {                      /* how much of the picture of this turn is seen */
    int me = day_has[turn] == day_index(turn), other = day_has[!turn] == day_index(!turn); if (!fine_on || !ndays) return turn ? 0 : 1;
    return me && other ? day_index(turn) == hour_ ? reach_[1] : reach_[2] : me || other ? me : turn == day_keep;
}
static void fine_day(void) { day_wait = 24; }           /* the hour went on: first what is replaced fades away */
static int day_step(void) {
    if (day_wait && day_wait-- > 1) return 0;
    int k = day_has[0] == day_index(0) ? 1 : day_has[1] == day_index(1) ? 0 : !day_keep, want = day_index(k); if (day_has[k] == want) return 0; static int doing = -1, of = -1; if (doing != want || of != k) { doing = want; of = k; day_next = 0; day_has[k] = -1; }
    for (; day_next < (int)s->ntextures; day_next++) { const Texture *x = &s->texture[day_next]; if (x->day != (uint32_t)k + 1) continue; fine_job.what = 1; fine_job.to = fine_room; fine_job.tex = day_next++; fine_job.bytes = (x->bytes + 31) & ~31; fine_job.at = x->more + want * ((x->bytes + 2047) & ~2047); fine_job.state = 1; sem_signal(&fine_go); return 1; }
    day_has[k] = want; day_keep = k; doing = -1; fresh = s->nmaterials; return 0;
}
static float near_far(const Placed *q) { float d[3] = { q->middle[0] - eye[0], q->middle[1] - eye[1], q->middle[2] - eye[2] }; return sqrtf(dot(d, d)) - q->reach; }
static void near_goes(int i) { Close *c = near_[i]->close; near_[i]->close = NULL; near_used -= c->bytes; free(c->mesh.part); free(c->file); free(c->spread); free(c); near_[i] = near_[--nnear]; }
static void near_came(void) {
    Placed *q = &s->placed[fine_job.tex]; Close *c = malloc(sizeof *c); fine_job.state = 0;
    if (!c || !scene_close_up(s, c, fine_job.to, q->nmore) || c->mesh.n > CLOSE) { if (c) free(c->mesh.part); free(c); free(fine_job.to); near_used -= fine_job.size; q->more = 0; return; }
    c->spread = nfine ? fine_spread(&c->mesh) : NULL; c->file = fine_job.to; c->bytes = fine_job.size; q->close = c; near_[nnear++] = q;
}
static int near_asks(void) {                            /* the nearest part that is not there yet */
    for (int j = 0; j < nsight; j++) {
        Placed *q = &s->placed[sight[j]]; float d = away[sight[j]]; if (!q->more || q->close || d > q->far * 1.15f) continue; uint32_t n = (q->nmore + 2047) & ~2047;
        while (near_used + n > NEARBY) { int worst = -1; float w = d * 1.1f + 100; for (int i = 0; i < nnear; i++) { float e = near_far(near_[i]); if (e > w) { w = e; worst = i; } } if (worst < 0) return 0; near_goes(worst); }
        void *to = memalign(32, n); if (!to) { if (nnear) near_goes(0); return 0; } near_used += n;
        fine_job.what = 2; fine_job.to = to; fine_job.tex = sight[j]; fine_job.size = n; fine_job.bytes = q->nmore; fine_job.at = q->more; fine_job.state = 1; sem_signal(&fine_go); return 1;
    }
    return 0;
}
static void fine_step(const Person *p, int n) {         /* before each picture, when the last one is with the chip */
    static int turn; if (!fine_on) return;
    for (int k = 0; k < nsquares; k++) if (fine_wait[k]) fine_wait[k]--;
    if (fine_job.state == 3) { if (fine_job.what == 2) { free(fine_job.to); near_used -= fine_job.size; s->placed[fine_job.tex].more = 0; } if (!fine_job.what) for (int k = 0; k < nsquares; k++) if (fine_who[k] == KEPT) fine_who[k] = 0; fine_job.state = 0; }
    if (fine_job.state == 2 && fine_job.what == 2) { near_came(); return; } if (fine_job.state == 2 && fine_job.what == 1) { pvr_txr_load(fine_room, fine_[fine_job.tex].low, fine_job.bytes); fine_job.state = 0; return; }
    if (fine_job.state == 2) {                          /* its squares were kept for it since it was asked for */
        int i = fine_job.tex, k = 0; while (k < nsquares && fine_who[k] != KEPT) k++; int n = fine_squares(fine_job.size); for (int j = k; j < k + n && j < nsquares; j++) if (fine_wait[j]) return;
        Fine *q = &fine_[i]; uint8_t *to = fine_pool + k * fine_unit; fine_job.state = 0; if (k >= nsquares) return; if (q->high) fine_drops(i); for (int j = k; j < k + n; j++) fine_who[j] = i + 1;
        pvr_txr_load(fine_room, to, fine_job.bytes); q->high = to; q->have = fine_job.size; fine_shows(i, to, q->have); return;
    }
    if (fine_job.state) return; turn++; if (ndays && day_step()) return; if (!(turn & 1) && near_asks()) return;
    if (!nfine || turn % 4) return;
    fine_wishes(p, n); int best = -1; float gain = 1.3f; for (uint32_t i = 0; i < s->ntextures; i++) { const Texture *x = &s->texture[i]; uint32_t most = x->fine < fine_wide ? x->fine : fine_wide; if (!x->fine || x->day || fine_[i].have >= most) continue; float g = fine_[i].need / fine_[i].have; if (g > gain) { gain = g; best = i; } } if (best < 0) return;
    Fine *q = &fine_[best]; uint32_t most = s->texture[best].fine < fine_wide ? s->texture[best].fine : fine_wide, size = q->have * 2 < 256 ? 256 : q->have * 2; while (size * 1.3f < q->need && size < most) size *= 2; if (size > most) size = most;
    int at = -1; for (;;) { at = fine_place(fine_squares(size), best, gain / 1.4f); if (at >= 0) break; if (size <= 256 || size / 2 <= q->have) return; size /= 2; }
    for (int j = at; j < at + fine_squares(size); j++) { if (fine_who[j]) fine_back(fine_who[j] - 1); fine_who[j] = KEPT; }
    fine_job.what = 0; fine_job.to = fine_room; fine_job.tex = best; fine_job.size = size; fine_job.bytes = fine_bytes(size); fine_job.at = s->texture[best].more; fine_job.state = 1; sem_signal(&fine_go);
}
