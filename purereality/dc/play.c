/* Plays what convert/convert.py made of a level, and the world of Blueprints inside it, if there is one.
   Reads /cd/SCENE.PRS and /cd/WORLD.PRB (vm/bundle.py). Actors with a number called Figure are shown as that figure.
   Stick: walk, B: run, A: speak ("Use"), X: "Eat", L and R: turn the camera, Y: numbers. Without a world A and B play the sounds and
   the figures walk about. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "pr.h"
#include "view.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define PI 3.14159265f
#define CROWD 12
#define DATA(n) extern const uint8_t n[]; __asm__(".section .rodata\n.align 5\n.global _" #n "\n_" #n ":\n.incbin \"" #n ".bin\"\n.previous\n")
DATA(font);
static Scene s; static Person who[CROWD + 1]; static int people, numbers; static char line[96];
static Obj *actor[CROWD + 1], *me_o, *speaker, *near_o; static char said[256]; static float said_for; static const char *words[6] = { "Day", "Coins", "Strength", "Talk", "Eat", "Run" };
static void fatal(const char *e) { printf("[pr] error: %s\n", e); vid_set_mode(DM_640x480, PM_RGB565); vid_clear(60, 0, 0); bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, e); for (;;) thd_sleep(100); }
static float within(float a) { return a - 2 * PI * floorf((a + PI) / (2 * PI)); }
static float less(float a, float most) { return a > most ? most : a; }
static int steps_on(const Person *p, float x, float y) {       /* may somebody 30 wide go there? */
    static const float side[5][2] = { { 0, 0 }, { 30, 0 }, { -30, 0 }, { 0, 30 }, { 0, -30 } };
    for (int i = 0; i < 5; i++) { int g = scene_ground(&s, x + side[i][0], y + side[i][1]); if (g <= LOW || fabsf(g - p->at[2]) > 60) return 0; } return 1;
}
static int go(Person *p, float to, float speed, float dt) {     /* 0: something is in the way */
    float x = p->at[0] + cosf(to) * speed * dt, y = p->at[1] + sinf(to) * speed * dt; int ok = 1;
    if (steps_on(p, x, y)) { p->at[0] = x; p->at[1] = y; } else if (steps_on(p, x, p->at[1])) p->at[0] = x, ok = fabsf(cosf(to)) > .5f; else if (steps_on(p, p->at[0], y)) p->at[1] = y, ok = fabsf(sinf(to)) > .5f; else ok = 0;
    int g = scene_ground(&s, p->at[0], p->at[1]); if (g > LOW) p->at[2] += (g - p->at[2]) * less(dt * 10, 1);
    return ok;
}
static void animate(Person *p, float to, int walks, float dt) { p->turn += within(to - p->turn) * less(dt * 8, 1); p->walk += (walks - p->walk) * less(dt * 7, 1); p->time += dt; p->way += dt; }
static int high(const float *p) { int g = scene_ground(&s, p[0], p[1]); return g == BLOCKED || (g > LOW && p[2] < g + 25); }
static float room(const float *at, float yaw, float most) { float r = 40; for (; r < most; r += 15) { float p[3] = { at[0] - cosf(yaw) * r, at[1] - sinf(yaw) * r, at[2] + 110 + r * .25f }; if (high(p)) break; } return r - 15; }
static int ground(float x, float y) { return scene_ground(&s, x, y); }
static void output(Obj *o, const char *t) { snprintf(said, sizeof said, "%s", t); speaker = o; said_for = 2.5f + strlen(t) * .055f; printf("[say] %.2f %s: %s\n", pr.time, o ? o->name : "", t); }
static int whole(Obj *o, const char *n) { Val *v = o ? pr_var(o, n) : NULL; return !v ? 0 : v->t == T_FLOAT ? (int)v->f : v->i; }
static void put(float x, float y, uint32_t c, const char *t) { stage_text(x, y, c, t, 200); }
static void hud(void) {
    Obj *clock = pr_find("Clock"); Val *h = clock ? pr_var(clock, "Hour") : NULL, *w = clock ? pr_var(clock, "Words") : NULL, *c = pr_var(me_o, "Carries"), *f = pr_var(me_o, "Food"), *st = pr_var(me_o, "Strength"); char a[16] = "", b[96];
    if (w && w->t == T_ARR && w->a) for (int i = 0; i < 6 && i < w->a->n; i++) if (w->a->v[i].t == T_STR && w->a->v[i].s) words[i] = w->a->v[i].s->c;
    if (h) { int m = (int)(h->f * 60); snprintf(a, sizeof a, "%02d:%02d", m / 60, m % 60); }
    const char *has = c ? pr_name(c->i) : "None"; int none = !strcasecmp(has, "None"); snprintf(b, sizeof b, "%s %d    %s %d%s%s", words[0], clock ? whole(clock, "Day") : 1, words[1], whole(me_o, "Coins"), none ? "" : "    ", none ? "" : has);
    int x = 40 + stage_wide(a, 9) + 14, wide = x + stage_wide(b, 95) + 14; stage_box(28, 22, wide, st ? 68 : 56, 0x90101018); put(40, 26, 0xffffe0a0, a); put(x, 26, 0xffffffff, b);
    if (st) { float k = st->f / 100; k = k < 0 ? 0 : k > 1 ? 1 : k; stage_box(40, 56, wide - 12, 61, 0x80404048); stage_box(40, 56, 40 + (wide - 52) * k, 61, k < .2f ? 0xffd06040 : 0xff80b060); }
    if (said_for > 0) {
        int cut[6] = { 0 }, n = 0; const char *p = said; while (*p && n < 4) { int i = 0, k = 0; while (p[i]) { while (p[i] && p[i] != ' ') i++; if (stage_wide(p, i) > 500) break; k = i; if (p[i]) i++; } if (!k) k = i; p += k; while (*p == ' ') p++; cut[++n] = p - said; }
        float y = 392 - n * 26; stage_box(48, y, 592, 444, 0xb0101018); stage_box(48, y, 592, y + 2, 0xffd8b070); put(66, y + 6, 0xffffd080, speaker ? speaker->name : ""); for (int i = 0; i < n; i++) stage_text(66, y + 32 + i * 26, 0xffffffff, said + cut[i], cut[i + 1] - cut[i]);
    } else {
        *b = 0; if (near_o) snprintf(b, sizeof b, "A  %s: %s", words[3], near_o->name); else if (!none && f && c && f->i == c->i) snprintf(b, sizeof b, "X  %s: %s", words[4], has);
        if (*b) { int k = stage_wide(b, 95) / 2; stage_box(308 - k, 404, 332 + k, 438, 0x90101018); put(320 - k, 408, 0xffffffff, b); }
    }
}
static uint8_t *load(const char *name, size_t *size) { file_t f = fs_open(name, O_RDONLY); if (f < 0) return NULL; *size = fs_total(f); uint8_t *b = memalign(32, *size + 32); if (!b || fs_read(f, b, *size) != (ssize_t)*size) fatal("a file on the disc is not readable"); fs_close(f); return b; }
#ifdef PILOT                                            /* finds a way over the ground, so that it plays by itself */
static uint8_t *step_;
static int path(const float *a, const float *b, float *to) {
    int w = s.wide, n = 0, from = (int)((a[1] - s.y0) / s.cell) * w + (int)((a[0] - s.x0) / s.cell), at = (int)((b[1] - s.y0) / s.cell) * w + (int)((b[0] - s.x0) / s.cell); static uint32_t *q; if (!step_) { step_ = malloc(w * s.high); q = malloc(w * s.high * 4); } if (!step_ || !q) return 0;
    memset(step_, 0, w * s.high); q[n++] = at; step_[at] = 5; const int d[4] = { 1, -1, w, -w };
    for (int i = 0; i < n && !step_[from]; i++) for (int k = 0; k < 4; k++) { int c = q[i] + d[k]; if (c < w || c >= w * (int)s.high - w || step_[c] || c % w < 1 || c % w > w - 2) continue; int ok = 1; for (int e = 0; e < 5; e++) { int g = s.ground[c + (e ? d[e - 1] : 0)]; ok &= g > LOW && abs(g - s.ground[q[i]]) <= 45; } if (ok || c == from) { step_[c] = (k ^ 1) + 1; q[n++] = c; } }
    if (!step_[from]) return 0; int c = from; for (int i = 0; i < 2 && step_[c] != 5; i++) c += d[step_[c] - 1]; to[0] = s.x0 + (c % w + .5f) * s.cell; to[1] = s.y0 + (c / w + .5f) * s.cell; return 1;
}
typedef struct { char what; float x; const char *name; } Act;
static const Act acts[] = { { 'p', 0, "start" }, { 't', 0, "Juri" }, { 'p', 0, "work" }, { 't', 0, "Frau Okafor" }, { 'p', 0, "pay" }, { 't', 0, "Ines" }, { 'p', 0, "shop" }, { 'r', 4.5f, 0 }, { 'e', 0, 0 }, { 'p', 0, "eat" }, { 'w', 12.5f, 0 }, { 'p', 0, "noon" }, { 'w', 18.6f, 0 }, { 'p', 0, "dusk" }, { 'w', 21.5f, 0 }, { 'p', 0, "night" }, { '.', 0, 0 } };
static int act, held;
#endif
static void over(void) { if (me_o) hud(); if (numbers) { stage_box(20, 20, 40 + stage_wide(line, 95), 54, 0x90101018); stage_text(30, 24, 0xffffffff, line, 95); } }
int main(void) {
    size_t size, more = 0; uint8_t *file = load("/cd/SCENE.PRS", &size), *world = load("/cd/WORLD.PRB", &more); if (!file) fatal("no SCENE.PRS on the disc");
    const char *e = scene_open(&s, file, size); if (!e) e = stage_init(&s, font); if (e) fatal(e);
    if (world) { pr.output = output; pr.ground = ground; if (!pr_load(world, more)) fatal(pr.err); if (pr.player < 0) fatal("the world has no player"); pr_begin(); me_o = pr.actor[pr.player]; }
    sfxhnd_t sound[2] = { SFXHND_INVALID, SFXHND_INVALID }; snd_stream_init(); for (uint32_t i = 0; i < s.nsounds && i < 2; i++) sound[i] = snd_sfx_load_raw_buf((char *)s.sound[i].data, s.sound[i].size, s.sound[i].rate, 4, 1);
    /* the first one near the start, the others anywhere */
    float yaw = 0, best = 1e30f, goal[CROWD + 1] = { 0 }, dist = 330; Person *me = &who[0]; people = 1; me->figure = s.nfigures ? 0 : -1; for (int i = 0; i < 3; i++) me->at[i] = s.start[i][3]; srand(3);
    for (uint32_t y = 0; y < s.high; y++) for (uint32_t x = 0; x < s.wide; x++) { Person q = *me; int g = s.ground[y * s.wide + x]; float a = s.x0 + (x + .5f) * s.cell, b = s.y0 + (y + .5f) * s.cell, d = (a - s.start[0][3]) * (a - s.start[0][3]) + (b - s.start[1][3]) * (b - s.start[1][3]); if (g <= LOW || d >= best) continue; q.at[2] = g; if (steps_on(&q, a, b)) { best = d; me->at[0] = a; me->at[1] = b; me->at[2] = g; } }
    if (me_o) { actor[0] = me_o; for (int i = 0; i < pr.nactor; i++) { Obj *o = pr.actor[i]; Val *f = pr_var(o, "Figure"); if (!f || (o != me_o && people > CROWD)) continue; int k = o == me_o ? 0 : people++; actor[k] = o; who[k].figure = s.nfigures ? f->i % (int)s.nfigures : -1; memcpy(who[k].at, o->pos, 12); who[k].turn = o->rot[1] * PI / 180; who[k].time = who[k].way = k * .37f; } }
    else for (int k = 0; k < 20000 && people <= CROWD && s.nfigures && s.wide; k++) { Person *p = &who[people]; float r = 300 + rand() % 3500, w = rand() % 628 / 100.f, x = me->at[0] + cosf(w) * r, y = me->at[1] + sinf(w) * r; int g = scene_ground(&s, x, y); if (g <= LOW) continue; p->at[0] = x; p->at[1] = y; p->at[2] = g; if (!steps_on(p, x, y)) continue; p->figure = people % s.nfigures; p->time = p->way = k * .37f; goal[people++] = w; }
    for (float b = 0, a = 0; a < 6.2f; a += .2f) { Person q = *me; float l = 0; while (l < 4000 && steps_on(&q, me->at[0] + cosf(a) * l, me->at[1] + sinf(a) * l)) { q.at[2] = scene_ground(&s, me->at[0] + cosf(a) * l, me->at[1] + sinf(a) * l); l += 25; } if (l > b) { b = l; yaw = me->turn = a; } }
    printf("[view] ready: %u textures, %u materials, %u models, %u places, %u figures, %d people, sounds %d %d, heap %d, free graphics memory %u\n", (unsigned)s.ntextures, (unsigned)s.nmaterials, (unsigned)s.nmeshes, (unsigned)s.nplaced, (unsigned)s.nfigures, people, sound[0] != SFXHND_INVALID, sound[1] != SFXHND_INVALID, mallinfo().uordblks, (unsigned)pvr_mem_available());
    uint64_t last = timer_us_gettime64(), mark = last, work = 0, brain = 0; uint32_t frames = 0, before = 0; int most = 0; float slow = 0, worst = 0;
#ifdef PILOT
    float run = 0, rest = 0;
#endif
    int runs = 0; float hour = -9;
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) / 1e6f, x = 0, y = 0; last = now; if (dt > slow) slow = dt; dt = less(dt, .1f);
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (c) { uint32_t b = c->buttons, press = b & ~before; before = b; if (abs(c->joyx) > 14) x = c->joyx / 120.f; if (abs(c->joyy) > 14) y = -c->joyy / 120.f; if (b & CONT_DPAD_LEFT) x = -1; if (b & CONT_DPAD_RIGHT) x = 1; if (b & CONT_DPAD_UP) y = 1; if (b & CONT_DPAD_DOWN) y = -1; yaw += (c->rtrig - c->ltrig) / 255.f * 2.2f * dt;
            for (int i = 0; i < 2 && !me_o; i++) if (press & (i ? CONT_B : CONT_A) && sound[i] != SFXHND_INVALID) snd_sfx_play(sound[i], 255, 128);
            if (press & CONT_Y) numbers ^= 1;
            if (me_o) { runs = b & CONT_B; if (press & CONT_A) pr_press("Use"); if (press & CONT_X) pr_press("Eat"); }
            if ((b & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) arch_exit(); }
#ifdef PILOT
        run += dt; float fast = 0; if (me_o) {
            const Act *a = &acts[act]; x = y = 0; runs = 1; Val *h = pr_var(pr_find("Clock"), "Hour"); static float go_x, go_y;
            if (rest > 0) rest -= dt;
            else if (a->what == 't') { Obj *o = pr_find(a->name); float to[2]; float gx = o->pos[0] - me_o->pos[0], gy = o->pos[1] - me_o->pos[1]; if (sqrtf(gx * gx + gy * gy) < 125) { pr_press("Use"); act++; rest = 1.6f; } else if (path(me_o->pos, o->pos, to)) { gx = to[0] - me_o->pos[0]; gy = to[1] - me_o->pos[1]; float l = sqrtf(gx * gx + gy * gy) + .01f; go_x = gx / l; go_y = gy / l; fast = 1; } }
            else if (a->what == 'w') { if (h->f >= a->x) act++; else for (int i = 0; i < 30; i++) pr_step(1 / 15.f, 0, 0); }
            else if (a->what == 'e') { pr_press("Eat"); act++; rest = 1; } else if (a->what == 'r') { rest = a->x; act++; }
            else if (a->what == 'p') { if (held == 6) printf("[shot] %s\n", a->name); if (++held > 30) { held = 0; act++; } }
            else { printf("[pr] done: warnings %d missing %d most vertices %d, slowest drawing %d us\n", pr.warnings, pr.missing, most, (int)worst); act--; held = 0; }
            if (fast > 0) { x = go_x * -sinf(yaw) + go_y * cosf(yaw); y = go_x * cosf(yaw) + go_y * sinf(yaw); }
        } else { y = run > 2 && run < 22; if (run > 22 && run < 34) yaw += .52f * dt; if (y && room(me->at, yaw + PI, 200) < 150) yaw += 1.2f * dt;
        static int shot; static const float when[] = { 1, 5, 9, 13, 17, 21, 25, 28, 31, 34 }; if (shot < 10 && run > when[shot]) printf("[shot] view%d\n", shot++);
        if (run > 36) { printf("[pr] done: most vertices %d, slowest drawing %d us\n", most, (int)worst); run = -1e9f; } }
#endif
        float l = sqrtf(x * x + y * y), to = me->turn; uint64_t v0 = timer_us_gettime64();
        if (me_o) {                             /* the Blueprints say what happens, here it only gets its looks */
            if (l > 1) { x /= l; y /= l; } Val *st = pr_var(me_o, "Strength"), *h = pr_var(pr_find("Clock"), "Hour"); float k = runs && (!st || st->f > 0) ? 1 : .5f, f = cosf(yaw), g = sinf(yaw), wx = (f * y - g * x) * k, wy = (g * y + f * x) * k;
            pr_step(dt, -wy, wx); if (pr.err[0]) fatal(pr.err); said_for -= dt; if (h && fabsf(h->f - hour) > .05f) stage_hour(hour = h->f);
            if (l > .1f) { float a = within(yaw + atan2f(x, y) - yaw); if (fabsf(a) < 2.6f) yaw += a * dt * .8f; }
            near_o = NULL; float best = 170;
            for (int i = 0; i < people; i++) {
                Person *p = &who[i]; Obj *o = actor[i]; if (o->gone) { p->figure = -1; continue; } float a = o->pos[0] - p->at[0], b = o->pos[1] - p->at[1], v = sqrtf(a * a + b * b) / dt; p->at[0] = o->pos[0]; p->at[1] = o->pos[1]; p->at[2] += (o->pos[2] - p->at[2]) * less(dt * 10, 1);
                p->turn += within(o->rot[1] * PI / 180 - p->turn) * less(dt * 9, 1); p->walk += ((v > 15) - p->walk) * less(dt * 7, 1); p->time += dt; p->way += dt * (v > 15 ? less(v / 140, 2.2f) : 1);
                float d = sqrtf((o->pos[0] - me_o->pos[0]) * (o->pos[0] - me_o->pos[0]) + (o->pos[1] - me_o->pos[1]) * (o->pos[1] - me_o->pos[1])); if (i && d < best) { best = d; near_o = o; }
            }
            brain += timer_us_gettime64() - v0;
        } else { if (l > .1f) { to = yaw + atan2f(x, y); go(me, to, 165 * less(l, 1), dt); float k = within(to - yaw); if (fabsf(k) < 2.6f) yaw += k * dt * .8f; } animate(me, to, l > .1f, dt);
        for (int i = 1; i < people; i++) { Person *p = &who[i]; float a = within(p->time * .13f + i) ; int walks = a > -2; if (walks && !go(p, goal[i], 150, dt)) goal[i] = within(goal[i] + PI / 2 + rand() % 314 / 100.f); animate(p, goal[i], walks, dt); }
        }
        float free = room(me->at, yaw, 330); dist += (free - dist) * (free < dist ? less(dt * 12, 1) : less(dt * 2, 1)); if (dist < 60) dist = 60;
        float from[3] = { me->at[0] - cosf(yaw) * dist, me->at[1] - sinf(yaw) * dist, me->at[2] + 110 + dist * .25f }, at[3] = { me->at[0] + cosf(yaw) * 120, me->at[1] + sinf(yaw) * 120, me->at[2] + 105 }; static float eye[3], aim[3]; static int set; float quick = 16;
        if (me_o && said_for > 0 && speaker && speaker != me_o && l < .2f) {        /* a talk: over the shoulder, at the one who speaks */
            float a = speaker->pos[0] - me->at[0], b = speaker->pos[1] - me->at[1], d = sqrtf(a * a + b * b) + .01f; a /= d; b /= d;
            for (int k = 1; k > -2 && d < 260; k -= 2) { float p[3] = { me->at[0] - a * 75 - b * 62 * k, me->at[1] - b * 75 + a * 62 * k, me->at[2] + 165 }; if (high(p)) continue; memcpy(from, p, 12); at[0] = speaker->pos[0]; at[1] = speaker->pos[1]; at[2] = speaker->pos[2] + 135; quick = 5; break; }
        }
        for (int i = 0; i < 3; i++) { float k = set ? less(dt * quick, 1) : 1; eye[i] += (from[i] - eye[i]) * k; aim[i] += (at[i] - aim[i]) * k; } set = 1; stage_look(eye, aim);
        uint64_t t0 = timer_us_gettime64(); stage_draw(who, people, over); float took = timer_us_gettime64() - t0; work += took; if (took > worst) worst = took; if (stage_vertices > most) most = stage_vertices; frames++;
        if (now - mark > 2000000) { snprintf(line, sizeof line, "%.1f fps  %d points", frames * 1e6 / (now - mark), stage_vertices); printf("[pr] fps %.1f, slowest picture %d ms, drawing %u us, world %u us, vertices %d (near %d, far %d, people %d), at %.0f %.0f %.0f\n", frames * 1e6 / (now - mark), (int)(slow * 1000), (unsigned)(work / frames), (unsigned)(brain / frames), stage_vertices, stage_cost[0], stage_cost[1], stage_cost[2], me->at[0], me->at[1], me->at[2]); frames = 0; work = brain = 0; slow = 0; mark = now; }
    }
}
