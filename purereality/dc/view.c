/* Shows what convert/convert.py made: walk through a part of a level with the first figure, the others walk about.
   Reads /cd/SCENE.PRS. Stick: walk, L and R: turn the camera, A and B: sounds, Y: numbers. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include "view.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define PI 3.14159265f
#define CROWD 12
#define DATA(n) extern const uint8_t n[]; __asm__(".section .rodata\n.align 5\n.global _" #n "\n_" #n ":\n.incbin \"" #n ".bin\"\n.previous\n")
DATA(font);
static Scene s; static Person who[CROWD + 1]; static int people, numbers; static char line[96];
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
static void over(void) { if (numbers) { stage_box(20, 20, 40 + stage_wide(line, 95), 54, 0x90101018); stage_text(30, 24, 0xffffffff, line, 95); } }
int main(void) {
    file_t f = fs_open("/cd/SCENE.PRS", O_RDONLY); if (f < 0) fatal("no SCENE.PRS on the disc");
    size_t size = fs_total(f); uint8_t *file = memalign(32, size + 32); if (!file || fs_read(f, file, size) != (ssize_t)size) fatal("SCENE.PRS not readable"); fs_close(f);
    const char *e = scene_open(&s, file, size); if (!e) e = stage_init(&s, font); if (e) fatal(e);
    sfxhnd_t sound[2] = { SFXHND_INVALID, SFXHND_INVALID }; snd_stream_init(); for (uint32_t i = 0; i < s.nsounds && i < 2; i++) sound[i] = snd_sfx_load_raw_buf((char *)s.sound[i].data, s.sound[i].size, s.sound[i].rate, 4, 1);
    /* the first one near the start, the others anywhere */
    float yaw = 0, best = 1e30f, goal[CROWD + 1] = { 0 }, dist = 330; Person *me = &who[0]; people = 1; me->figure = s.nfigures ? 0 : -1; for (int i = 0; i < 3; i++) me->at[i] = s.start[i][3]; srand(3);
    for (uint32_t y = 0; y < s.high; y++) for (uint32_t x = 0; x < s.wide; x++) { Person q = *me; int g = s.ground[y * s.wide + x]; float a = s.x0 + (x + .5f) * s.cell, b = s.y0 + (y + .5f) * s.cell, d = (a - s.start[0][3]) * (a - s.start[0][3]) + (b - s.start[1][3]) * (b - s.start[1][3]); if (g <= LOW || d >= best) continue; q.at[2] = g; if (steps_on(&q, a, b)) { best = d; me->at[0] = a; me->at[1] = b; me->at[2] = g; } }
    for (int k = 0; k < 20000 && people <= CROWD && s.nfigures && s.wide; k++) { Person *p = &who[people]; float r = 300 + rand() % 3500, w = rand() % 628 / 100.f, x = me->at[0] + cosf(w) * r, y = me->at[1] + sinf(w) * r; int g = scene_ground(&s, x, y); if (g <= LOW) continue; p->at[0] = x; p->at[1] = y; p->at[2] = g; if (!steps_on(p, x, y)) continue; p->figure = people % s.nfigures; p->time = p->way = k * .37f; goal[people++] = w; }
    for (float b = 0, a = 0; a < 6.2f; a += .2f) { Person q = *me; float l = 0; while (l < 4000 && steps_on(&q, me->at[0] + cosf(a) * l, me->at[1] + sinf(a) * l)) { q.at[2] = scene_ground(&s, me->at[0] + cosf(a) * l, me->at[1] + sinf(a) * l); l += 25; } if (l > b) { b = l; yaw = me->turn = a; } }
    printf("[view] ready: %u textures, %u materials, %u models, %u places, %u figures, %d people, sounds %d %d, heap %d, free graphics memory %u\n", (unsigned)s.ntextures, (unsigned)s.nmaterials, (unsigned)s.nmeshes, (unsigned)s.nplaced, (unsigned)s.nfigures, people, sound[0] != SFXHND_INVALID, sound[1] != SFXHND_INVALID, mallinfo().uordblks, (unsigned)pvr_mem_available());
    uint64_t last = timer_us_gettime64(), mark = last, work = 0; uint32_t frames = 0, before = 0; int most = 0; float slow = 0, worst = 0;
#ifdef PILOT
    float run = 0;
#endif
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) / 1e6f, x = 0, y = 0; last = now; if (dt > slow) slow = dt; dt = less(dt, .1f);
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (c) { uint32_t b = c->buttons, press = b & ~before; before = b; if (abs(c->joyx) > 14) x = c->joyx / 120.f; if (abs(c->joyy) > 14) y = -c->joyy / 120.f; if (b & CONT_DPAD_LEFT) x = -1; if (b & CONT_DPAD_RIGHT) x = 1; if (b & CONT_DPAD_UP) y = 1; if (b & CONT_DPAD_DOWN) y = -1; yaw += (c->rtrig - c->ltrig) / 255.f * 2.2f * dt;
            for (int i = 0; i < 2; i++) if (press & (i ? CONT_B : CONT_A) && sound[i] != SFXHND_INVALID) snd_sfx_play(sound[i], 255, 128);
            if (press & CONT_Y) numbers ^= 1;
            if ((b & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) arch_exit(); }
#ifdef PILOT
        run += dt; y = run > 2 && run < 22; if (run > 22 && run < 34) yaw += .52f * dt; if (y && room(me->at, yaw + PI, 200) < 150) yaw += 1.2f * dt;
        static int shot; static const float when[] = { 1, 5, 9, 13, 17, 21, 25, 28, 31, 34 }; if (shot < 10 && run > when[shot]) printf("[shot] view%d\n", shot++);
        if (run > 36) { printf("[pr] done: most vertices %d, slowest drawing %d us\n", most, (int)worst); run = -1e9f; }
#endif
        float l = sqrtf(x * x + y * y), to = me->turn; if (l > .1f) { to = yaw + atan2f(x, y); go(me, to, 165 * less(l, 1), dt); float k = within(to - yaw); if (fabsf(k) < 2.6f) yaw += k * dt * .8f; } animate(me, to, l > .1f, dt);
        for (int i = 1; i < people; i++) { Person *p = &who[i]; float a = within(p->time * .13f + i) ; int walks = a > -2; if (walks && !go(p, goal[i], 150, dt)) goal[i] = within(goal[i] + PI / 2 + rand() % 314 / 100.f); animate(p, goal[i], walks, dt); }
        float free = room(me->at, yaw, 330); dist += (free - dist) * (free < dist ? less(dt * 12, 1) : less(dt * 2, 1)); if (dist < 60) dist = 60;
        float from[3] = { me->at[0] - cosf(yaw) * dist, me->at[1] - sinf(yaw) * dist, me->at[2] + 110 + dist * .25f }, at[3] = { me->at[0] + cosf(yaw) * 120, me->at[1] + sinf(yaw) * 120, me->at[2] + 105 }; stage_look(from, at);
        uint64_t t0 = timer_us_gettime64(); stage_draw(who, people, over); float took = timer_us_gettime64() - t0; work += took; if (took > worst) worst = took; if (stage_vertices > most) most = stage_vertices; frames++;
        if (now - mark > 2000000) { snprintf(line, sizeof line, "%.1f fps  %d points", frames * 1e6 / (now - mark), stage_vertices); printf("[pr] fps %.1f, slowest picture %d ms, drawing %u us, vertices %d (near %d, far %d, people %d), at %.0f %.0f %.0f\n", frames * 1e6 / (now - mark), (int)(slow * 1000), (unsigned)(work / frames), stage_vertices, stage_cost[0], stage_cost[1], stage_cost[2], me->at[0], me->at[1], me->at[2]); frames = 0; work = 0; slow = 0; mark = now; }
    }
}
