/* Plays what convert/convert.py made of a level, and the world of Blueprints inside it, if there is one.
   Reads /cd/SCENE.PRS and /cd/WORLD.PRB (vm/bundle.py). Actors with a number called Figure are shown as that figure.
   Stick: walk, B: run, L and R: turn the camera, L and Y: numbers. The world hears A as Use, B Back, X Eat, Y Other, Start Bag, up and
   down Up and Down, R held as the axis Hold. Without a world A and B play the sounds and the figures walk about. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "act.h"
#include "hud.h"
#include "noise.h"
#include "pr.h"
#include "view.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define PI 3.14159265f
#define CROWD 12
#define DATA(n) extern const uint8_t n[]; __asm__(".section .rodata\n.align 5\n.global _" #n "\n_" #n ":\n.incbin \"" #n ".bin\"\n.previous\n")
DATA(font);
static int viewing; static Scene s; static Person who[CROWD + 1]; static int people, numbers; static char line[96];
static Obj *actor[CROWD + 1], *me_o; static int strikes[CROWD + 1], busy_before[CROWD + 1]; static float ready[CROWD + 1], talks[CROWD + 1], bend; static Box boxes[80];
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
static uint8_t *load(const char *name, size_t *size) { file_t f = fs_open(name, O_RDONLY); if (f < 0) return NULL; *size = fs_total(f); uint8_t *b = memalign(32, *size + 32); if (!b || fs_read(f, b, *size) != (ssize_t)*size) fatal("a file on the disc is not readable"); fs_close(f); return b; }
#include "tail.h"
#ifdef PILOT                                            /* finds a way over the ground, so that it plays by itself */
static uint8_t *step_;
static int path(const float *a, const float *b, float *to) {
    int w = s.wide, n = 0, from = (int)((a[1] - s.y0) / s.cell) * w + (int)((a[0] - s.x0) / s.cell), at = (int)((b[1] - s.y0) / s.cell) * w + (int)((b[0] - s.x0) / s.cell); static uint32_t *q; if (!step_) { step_ = malloc(w * s.high); q = malloc(w * s.high * 4); } if (!step_ || !q) return 0;
    memset(step_, 0, w * s.high); q[n++] = at; step_[at] = 5; const int d[4] = { 1, -1, w, -w };
    for (int i = 0; i < n && !step_[from]; i++) for (int k = 0; k < 4; k++) { int c = q[i] + d[k]; if (c < w || c >= w * (int)s.high - w || step_[c] || c % w < 1 || c % w > w - 2) continue; int ok = 1; for (int e = 0; e < 5; e++) { int g = s.ground[c + (e ? d[e - 1] : 0)]; ok &= g > LOW && abs(g - s.ground[q[i]]) <= 45; } if (ok || c == from) { step_[c] = (k ^ 1) + 1; q[n++] = c; } }
    if (!step_[from]) return 0; int c = from; for (int i = 0; i < 2 && step_[c] != 5; i++) c += d[step_[c] - 1]; to[0] = s.x0 + (c % w + .5f) * s.cell; to[1] = s.y0 + (c / w + .5f) * s.cell; return 1;
}
typedef struct { char what; float x; const char *name; } Act;     /* p picture, t go there and use, k key, r rest, w wait for the hour, s until the film is over, q keys in time, f fight */
static const Act day[] = { { 'r', 2.5f, 0 }, { 'p', 0, "film1" }, { 'r', 3.4f, 0 }, { 'p', 0, "film2" }, { 's', 0, 0 }, { 'r', 1, 0 }, { 'p', 0, "street" }, { 't', 0, "Juri" }, { 'r', .6f, 0 }, { 'p', 0, "work" }, { 't', 0, "Kommode" }, { 'r', .7f, 0 }, { 'k', 0, "Use" }, { 'r', .8f, 0 }, { 'p', 0, "drawer1" }, { 'k', 0, "Use" }, { 'k', 0, "Down" }, { 'k', 0, "Use" }, { 'r', 2.5f, 0 }, { 'p', 0, "drawer2" }, { 'k', 0, "Use" }, { 'k', 0, "Back" },
    { 't', 0, "Frau Okafor" }, { 'r', .7f, 0 }, { 'p', 0, "pay" }, { 't', 0, "Ines" }, { 'r', .7f, 0 }, { 'p', 0, "shop" }, { 'k', 0, "Use" }, { 'r', .5f, 0 }, { 'p', 0, "bought" }, { 'r', 3, 0 }, { 'k', 0, "Bag" }, { 'r', .4f, 0 }, { 'p', 0, "bag" }, { 'k', 0, "Back" }, { '.', 0, 0 } };
static const Act rest_of_it[] = { { 'r', .5f, 0 }, { 'k', 0, "Bag" }, { 't', 0, "Lena" }, { 'r', 1, 0 }, { 'p', 0, "crates" }, { 'r', 1.4f, 0 }, { 'q', 0, "keys" }, { 'r', 1, 0 }, { 'p', 0, "caught" }, { 't', 0, "Mira" }, { 'r', 3, 0 }, { 'f', 0, "fight" }, { 'r', .5f, 0 }, { 'p', 0, "won" }, { '.', 0, 0 } };
static const Act hours[] = { { 'r', .5f, 0 }, { 'k', 0, "Bag" }, { 'w', 12.5f, 0 }, { 'p', 0, "noon" }, { 'w', 18.9f, 0 }, { 'p', 0, "dusk" }, { 'w', 21.5f, 0 }, { 'r', 1, 0 }, { 'p', 0, "night" }, { 't', 0, "Juri" }, { 'r', 1, 0 }, { 'p', 0, "nightface" }, { '.', 0, 0 } };
static const Act *acts = day;
static int act, held;
#endif
static void over(void) { if (me_o) hud(me_o); if (numbers) { stage_box(20, 20, 40 + stage_wide(line, 95), 54, 0x90101018); stage_text(30, 24, 0xffffffff, line, 95); } }
int main(void) {
    size_t size, more = 0; stage_fetch = tail_fetch; uint8_t *file = scene_load("/cd/SCENE.PRS", &size), *world = load("/cd/WORLD.PRB", &more); if (!file) fatal("no SCENE.PRS on the disc");
    const char *e = scene_open(&s, file, size); if (!e) e = stage_init(&s, font); if (e) fatal(e);
    if (world) { pr.output = output; pr.sound = noise_effect; pr.ground = ground; if (!pr_load(world, more)) fatal(pr.err); if (pr.player < 0) fatal("the world has no player"); pr_begin(); me_o = pr.actor[pr.player]; }
    sfxhnd_t sound[2] = { SFXHND_INVALID, SFXHND_INVALID }; noise_init(); for (uint32_t i = 0; i < s.nsounds && i < 2; i++) sound[i] = tail_sound(&s.sound[i]); tail_done();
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
    int runs = 0; float hour = -9, guard = 0;
#ifdef PILOT
    { size_t n; if (load("/cd/PART", &n)) acts = *load("/cd/PART", &n) == '1' ? rest_of_it : hours; }
#endif
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) / 1e6f, x = 0, y = 0; last = now; if (dt > slow) slow = dt; dt = less(dt, .1f);
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (c) { uint32_t b = c->buttons, press = b & ~before; before = b; if (abs(c->joyx) > 14) x = c->joyx / 120.f; if (abs(c->joyy) > 14) y = -c->joyy / 120.f; if (b & CONT_DPAD_LEFT) x = -1; if (b & CONT_DPAD_RIGHT) x = 1; if (b & CONT_DPAD_UP) y = 1; if (b & CONT_DPAD_DOWN) y = -1; yaw += (c->rtrig - c->ltrig) / 255.f * 2.2f * dt;
            for (int i = 0; i < 2 && !me_o; i++) if (press & (i ? CONT_B : CONT_A) && sound[i] != SFXHND_INVALID) snd_sfx_play(sound[i], 255, 128);
            if (press & CONT_Y && c->ltrig > 128) numbers ^= 1;
            if (me_o) {
                static const struct { uint32_t bit; const char *name; } keys[7] = { { CONT_A, "Use" }, { CONT_B, "Back" }, { CONT_X, "Eat" }, { CONT_Y, "Other" }, { CONT_START, "Bag" }, { CONT_DPAD_UP, "Up" }, { CONT_DPAD_DOWN, "Down" } }; for (int i = 0; i < 7; i++) if (press & keys[i].bit) pr_press(keys[i].name);
                static int tilt; int t = c->joyy < -60 ? -1 : c->joyy > 60 ? 1 : 0; if (t && t != tilt) pr_press(t < 0 ? "Up" : "Down"); tilt = t; runs = b & CONT_B; if (v_obj(me_o, "Foe")) yaw -= (c->rtrig - c->ltrig) / 255.f * 2.2f * dt; guard = c->rtrig > 60;
            }
            if ((b & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) arch_exit(); }
#ifdef PILOT
        run += dt; float fast = 0; if (me_o) {
            const Act *a = &acts[act]; x = y = 0; runs = 1; Val *h = pr_var(pr_find("Clock"), "Hour"); static float go_x, go_y;
            Obj *foe = v_obj(me_o, "Foe"); Arr *quick = v_list(me_o, "Quick"); guard = 0;
            if (rest > 0) rest -= dt;
            else if (a->what == 't') { Obj *o = pr_find(a->name); if (!o) fatal("the pilot does not find somebody"); static float tries; tries += dt; float to[2], gx = o->pos[0] - me_o->pos[0], gy = o->pos[1] - me_o->pos[1]; if (sqrtf(gx * gx + gy * gy) < 125 && !v_int(me_o, "Scene")) { pr_press("Use"); act++; rest = .4f; tries = 0; } else if (tries > 40) { printf("[pilot] no way to %s\n", a->name); act++; tries = 0; } else if (path(me_o->pos, o->pos, to)) { gx = to[0] - me_o->pos[0]; gy = to[1] - me_o->pos[1]; float l = sqrtf(gx * gx + gy * gy) + .01f; go_x = gx / l; go_y = gy / l; fast = 1; } }
            else if (a->what == 'w') { if (h->f >= a->x) act++; else for (int i = 0; i < 30; i++) pr_step(1 / 15.f, 0, 0); }
            else if (a->what == 's') { if (!v_int(me_o, "Scene")) act++; }
            else if (a->what == 'q') { if (!quick) act++; else { int i = v_int(me_o, "QuickAt"); if (i == 2 && !held) { held = 1; printf("[shot] keys\n"); rest = .3f; } else if (i < quick->n) { static const char names[5] = "ABXY"; static const char *const does[4] = { "Use", "Back", "Eat", "Other" }; const char *f = strchr(names, *pr_name(quick->v[i].i)); pr_press(does[f && *f ? f - names : 0]); rest = .25f; } if (i > 2) held = 0; } }
            else if (a->what == 'f') {
                static int n, shot; static float took; took += dt; if (!foe || took > 60) { act++; }
                else { float gx = foe->pos[0] - me_o->pos[0], gy = foe->pos[1] - me_o->pos[1], l = sqrtf(gx * gx + gy * gy) + .01f; const char *his = v_name(foe, "Act"), *mine = v_name(me_o, "Act"); int danger = (!strcasecmp(his, "Punch") || !strcasecmp(his, "Kick")) && v_num(foe, "ActTime") < .5f, idle = !strcasecmp(mine, "None"); guard = danger && (idle || !strcasecmp(mine, "Block"));
                    static const char *const wanted[6] = { "Punch", "Kick", "Block", "Whirl", "Hit", "Throw" }; for (int i = 0; i < 6; i++) if (!(shot & 1 << i) && !strcasecmp(mine, wanted[i]) && (v_num(me_o, "ActTime") > .4f || i == 2)) { shot |= 1 << i; printf("[shot] fight_%s\n", wanted[i]); break; }
                    if (l > 100 && !guard) { go_x = gx / l; go_y = gy / l; fast = 1; } if (!danger && l < 130 && idle && strcasecmp(his, "Down")) { if (!strcasecmp(his, "Block") || n == 7) pr_press("Other"), n = 8; else pr_press(n % 3 == 2 ? "Eat" : "Use"), n++; } } }
            else if (a->what == 'k') { pr_press(a->name); act++; rest = .15f; } else if (a->what == 'r') { rest = a->x; act++; }
            else if (a->what == 'p') { if (held == 3) printf("[shot] %s\n", a->name); if (++held > 16) { held = 0; act++; } }
            else { printf("[pr] done: warnings %d missing %d most vertices %d, slowest drawing %d us\n", pr.warnings, pr.missing, most, (int)worst); act--; held = 0; }
            if (fast > 0) { x = go_x * -sinf(yaw) + go_y * cosf(yaw); y = go_x * cosf(yaw) + go_y * sinf(yaw); }
        } else { y = run > 2 && run < 22; if (run > 22 && run < 34) yaw += .52f * dt; if (y && room(me->at, yaw + PI, 200) < 150) yaw += 1.2f * dt;
        static int shot; static const float when[] = { 1, 5, 9, 13, 17, 21, 25, 28, 31, 34 }; if (shot < 10 && run > when[shot]) printf("[shot] view%d\n", shot++);
        if (run > 36) { printf("[pr] done: most vertices %d, slowest drawing %d us\n", most, (int)worst); run = -1e9f; } }
#endif
        float l = sqrtf(x * x + y * y), to = me->turn; uint64_t v0 = timer_us_gettime64();
        if (me_o) {                             /* the Blueprints say what happens, here it only gets its looks */
            if (l > 1) { x /= l; y /= l; } Val *st = pr_var(me_o, "Strength"), *h = pr_var(pr_find("Clock"), "Hour"); Obj *clock_ = pr_find("Clock"); float k = runs && (!st || st->f > 0) ? 1 : .5f, f = cosf(yaw), g = sinf(yaw), wx = (f * y - g * x) * k, wy = (g * y + f * x) * k;
            if (v_obj(me_o, "Search") || !v_is(me_o, "Mode", "None")) wx = wy = 0; pr_axis("Hold", guard); pr_step(dt, -wy, wx); if (pr.err[0]) fatal(pr.err); said_for -= dt; if (h && fabsf(h->f - hour) > .05f) stage_hour(hour = h->f);
            if (l > .1f) { float a = within(yaw + atan2f(x, y) - yaw); if (fabsf(a) < 2.6f) yaw += a * dt * .8f; }
            noise_music(v_is(clock_, "Music", "None") ? "" : v_name(clock_, "Music")); Obj *foe = v_obj(me_o, "Foe"), *chest = v_obj(me_o, "Search"); static Obj *foe_; if ((foe && !foe_) || (chest && speaker != me_o && bend < .1f)) said_for = 0; foe_ = foe; bend += ((chest != NULL) - bend) * less(dt * 5, 1); stage_boxes(boxes, hud_boxes(boxes, 80));
            for (int i = 0; i < people; i++) {
                Person *p = &who[i]; Obj *o = actor[i]; if (o->gone) { p->figure = -1; continue; } float a = o->pos[0] - p->at[0], b = o->pos[1] - p->at[1], v = sqrtf(a * a + b * b) / dt; p->at[0] = o->pos[0]; p->at[1] = o->pos[1]; p->at[2] += (o->pos[2] - p->at[2]) * less(dt * 10, 1);
                p->turn += within(o->rot[1] * PI / 180 - p->turn) * less(dt * 9, 1); p->walk += ((v > 15) - p->walk) * less(dt * 7, 1); p->time += dt; p->way += dt * (v > 15 ? less(v / 140, 2.2f) : 1);
                const char *does = v_name(o, "Act"); float t = v_num(o, "ActTime"); int idle = !strcasecmp(does, "None"); if (!idle && !busy_before[i]) strikes[i]++; busy_before[i] = !idle; ready[i] += (((foe && (o == me_o || o == foe)) ? 1 : 0) - ready[i]) * less(dt * 6, 1);
                talks[i] += ((o == speaker && said_for > .4f && idle && v < 15 && ready[i] < .1f) - talks[i]) * less(dt * 5, 1); if (idle && !i && bend > .02f) does = "Search", t = bend; else if (idle && talks[i] > .02f) does = "Speak", t = talks[i];
                p->posed = strcasecmp(does, "None") || ready[i] > .02f; if (p->posed) act_pose(&p->pose, does, t, ready[i], p->time, strikes[i]);
            }
            brain += timer_us_gettime64() - v0;
        } else { if (l > .1f) { to = yaw + atan2f(x, y); go(me, to, 165 * less(l, 1), dt); float k = within(to - yaw); if (fabsf(k) < 2.6f) yaw += k * dt * .8f; } animate(me, to, l > .1f, dt);
        if (!viewing) for (int i = 1; i < people; i++) { Person *p = &who[i]; float a = within(p->time * .13f + i) ; int walks = a > -2; if (walks && !go(p, goal[i], 150, dt)) goal[i] = within(goal[i] + PI / 2 + rand() % 314 / 100.f); animate(p, goal[i], walks, dt); }
        }
        float free = room(me->at, yaw, 330); dist += (free - dist) * (free < dist ? less(dt * 12, 1) : less(dt * 2, 1)); if (dist < 60) dist = 60;
        float from[3] = { me->at[0] - cosf(yaw) * dist, me->at[1] - sinf(yaw) * dist, me->at[2] + 110 + dist * .25f }, at[3] = { me->at[0] + cosf(yaw) * 120, me->at[1] + sinf(yaw) * 120, me->at[2] + 105 }; static float eye[3], aim[3]; static int set; float quick = 16;
        Obj *with = me_o ? v_obj(me_o, "Partner") : NULL, *foe = me_o ? v_obj(me_o, "Foe") : NULL, *chest = me_o ? v_obj(me_o, "Search") : NULL; static int film; int cut = 0; if (!with && said_for > 0 && speaker != me_o && !foe) with = speaker;
        if (me_o && v_int(me_o, "Scene")) { Val *e = pr_var(me_o, "Eye"), *f = pr_var(me_o, "Aim"); if (e && f) { float d = 0; for (int i = 0; i < 3; i++) d += fabsf(e->v[i] - eye[i]); memcpy(from, e->v, 12); memcpy(at, f->v, 12); int g = scene_ground(&s, from[0], from[1]); if (g > LOW && from[2] < g + 60) from[2] = g + 60; cut = d > 260 || !film; film = 1; quick = 30; } }
        else if (film) { film = 0; cut = 1; }
        else if (foe) {                          /* from the side, where there is more room */
            float a = foe->pos[0] - me->at[0], b = foe->pos[1] - me->at[1], d = sqrtf(a * a + b * b) + .01f, best_ = -1; static float side = 1; a /= d; b /= d; float mid[3] = { (me->at[0] + foe->pos[0]) / 2, (me->at[1] + foe->pos[1]) / 2, (me->at[2] + foe->pos[2]) / 2 }; d = d > 180 ? 180 : d;
            for (int k = 0; k < 2; k++) { float w = k ? -side : side, l = 60, want = 170 + d * .8f; for (; l < want; l += 20) { float p[3] = { mid[0] - b * w * l, mid[1] + a * w * l, mid[2] + 125 }; if (high(p)) break; } l -= 20; if (l > best_ + (k ? 60 : 0)) { best_ = l; if (k) side = -side; } }
            from[0] = mid[0] - b * side * best_ - a * 40; from[1] = mid[1] + a * side * best_ - b * 40; from[2] = mid[2] + 135; at[0] = mid[0]; at[1] = mid[1]; at[2] = mid[2] + 92; quick = 4; yaw = atan2f(at[1] - from[1], at[0] - from[0]);
        } else if (chest) { float t = chest->rot[1] * PI / 180, a = cosf(t), b = sinf(t); from[0] = chest->pos[0] + a * 135 - b * 85; from[1] = chest->pos[1] + b * 135 + a * 85; from[2] = chest->pos[2] + 185; at[0] = chest->pos[0] + a * 22; at[1] = chest->pos[1] + b * 22; at[2] = chest->pos[2] + 52; quick = 5; }
        else if (with && l < .2f) {             /* a talk: over the shoulder, at the one who speaks */
            float a = with->pos[0] - me->at[0], b = with->pos[1] - me->at[1], d = sqrtf(a * a + b * b) + .01f, off = d < 120 ? 120 - d : 0; a /= d; b /= d;
            for (int k = 1; k > -2 && d < 260; k -= 2) { float p[3] = { me->at[0] - a * (45 + off) - b * (58 + off * .3f) * k, me->at[1] - b * (45 + off) + a * (58 + off * .3f) * k, me->at[2] + 162 }; if (high(p)) continue; memcpy(from, p, 12); at[0] = with->pos[0]; at[1] = with->pos[1]; at[2] = with->pos[2] + 140; quick = 5; break; }
        }
        static int fought; if (fought && !foe) cut = 1; fought = foe != NULL; if (cut) set = 0;     /* not through somebody */
        for (int i = 0; i < 3; i++) { float k = set ? less(dt * quick, 1) : 1; eye[i] += (from[i] - eye[i]) * k; aim[i] += (at[i] - aim[i]) * k; } set = 1; stage_look(eye, aim);
#ifdef PILOT                                            /* /cd/VIEW.TXT: fixed places for the camera, to compare with pictures of the original. Lines "NAME x y z yaw pitch wideness hour", degrees */
        static char *view; static int looked; if (!looked) { looked = 1; size_t n; char *v = (char *)load("/cd/VIEW.TXT", &n); if (v) { view = malloc(n + 1); viewing = 1; memcpy(view, v, n); view[n] = 0; } }
        if (view) {
            static char name[24]; static float v[7]; static int left; static uint64_t since; static uint32_t shown;
            if (!left) { int used = 0; if (sscanf(view, "%23s %f %f %f %f %f %f %f %n", name, v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, &used) < 8) { printf("[pr] done\n"); for (;;) thd_sleep(100); } view += used; left = 150; since = now; shown = 0; people = 0; if (!strncmp(name, "who", 3)) for (; people < (int)s.nfigures && people < 3; people++) { Person *p = &who[people]; float a = v[3] * PI / 180 + (people - .5f) * .35f; memset(p, 0, sizeof *p); p->figure = people; p->at[0] = v[0] + cosf(a) * v[4]; p->at[1] = v[1] + sinf(a) * v[4]; p->at[2] = v[2]; p->turn = a + PI; } if (people) { v[2] += 150; v[4] = -4; }    /* who...: the people of the level, as far away as the fifth number says; the third is the ground */
                stage_wideness(v[5]); stage_hour(v[6]); }
            float a = v[3] * PI / 180, b = v[4] * PI / 180, to_[3] = { v[0] + cosf(a) * cosf(b) * 100, v[1] + sinf(a) * cosf(b) * 100, v[2] + sinf(b) * 100 }; stage_look(v, to_); shown++;
            if (left == 60) printf("[pr] %s: %.1f ms a picture, %d vertices\n", name, (now - since) / 1e3f / (shown - 1), stage_vertices);
            if (left == 60) printf("[shot] %s\n", name);
            left--; run = 0;
        }
#endif
        uint64_t t0 = timer_us_gettime64(); stage_draw(who, people, over); float took = timer_us_gettime64() - t0; work += took; if (took > worst) worst = took; if (stage_vertices > most) most = stage_vertices; frames++;
        if (now - mark > 2000000) { snprintf(line, sizeof line, "%.1f fps  %d points", frames * 1e6 / (now - mark), stage_vertices); printf("[pr] fps %.1f, slowest picture %d ms, drawing %u us, world %u us, vertices %d (near %d, far %d, people %d), at %.0f %.0f %.0f\n", frames * 1e6 / (now - mark), (int)(slow * 1000), (unsigned)(work / frames), (unsigned)(brain / frames), stage_vertices, stage_cost[0], stage_cost[1], stage_cost[2], me->at[0], me->at[1], me->at[2]); frames = 0; work = brain = 0; slow = 0; mark = now; }
    }
}
