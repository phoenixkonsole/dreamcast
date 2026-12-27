/* Plays the small mission of tests/demo.py: shoot the enemy, walk to the goal. Then damaged files: they must be refused or do no harm. (c) 2026 Pascal Papara, GPL v3 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/demo.h"
#include "../src/keep.h"
static void *load(const char *dir, const char *name, uint32_t *n) { char p[500]; snprintf(p, sizeof p, "%s/%s", dir, name); FILE *f = fopen(p, "rb"); assert(f); fseek(f, 0, SEEK_END); *n = (uint32_t)ftell(f); rewind(f); void *b = malloc(*n); assert(fread(b, 1, *n, f) == *n); fclose(f); return b; }
static uint32_t dice = 7; static uint32_t roll(void) { dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5; return dice; }
int main(int argc, char **argv) {
    assert(argc == 2); static const char *const names[4] = { "DLAND.BIN", "DMODELS.BIN", "DFIGURE.BIN", "DEMO.BIN" }; void *b[4]; uint32_t n[4]; for (int i = 0; i < 4; i++) b[i] = load(argv[1], names[i], &n[i]);
    void *whole = malloc(n[3]); memcpy(whole, b[3], n[3]);
    assert(!island_use(b[0], n[0])); assert(!demo_models(b[1], n[1])); assert(!demo_figures(b[2], n[2])); assert(!demo_use(b[3], n[3])); demo_start(1);
    assert(d.nman == 2 && !men[0].friend_ && men[1].friend_ && fabsf(g.x - 1280) < 1 && fabsf(g.y - 6) < .1f);
    const float dt = 1 / 30.f; DemoPad none = { 0 }; int t[4]; assert(demo_goals(t, 4) == 0); for (int i = 0; i < 45; i++) demo_frame(&none, dt);
    assert(demo_goals(t, 4) == 1 && !strcmp(demo_text(demo_goal_text(t[0])), "Our goal") && d.note_t > 0 && !strcmp(demo_text(d.note), "Go there"));
    float hurt = 0; int saw = 0, i = 0; for (; i < 30 * 200 && g.state == G_PLAY; i++) {
        DemoPad p = { 0 }; const Man *m = &men[0]; const int alive = m->state != A_DEAD; const float x = alive ? m->x : 1280, z = alive ? m->z : 1200, y = m->y + 1.2f - g.y - g.eye, l = hypotf(x - g.x, z - g.z); float a = atan2f(x - g.x, -(z - g.z)) - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI;
        p.p.turn = clampf(a, -.2f, .2f); if (alive) { p.p.look = clampf(atan2f(y, l) - g.pitch, -.1f, .1f); p.p.fire = fabsf(a) < .02f && i % 6 < 3; p.p.movez = l > 40; } else { p.p.movez = 1; p.p.look = clampf(-g.pitch, -.1f, .1f); } p.p.load = !g.clip[0]; if (i == 100) p.suit = SUIT_SPEED + 1;
        demo_frame(&p, dt); hurt = fmaxf(hurt, 100 - g.hp); saw |= m->state == A_FIGHT;
    }
    printf("mission: %.0f s, state %d, enemy %d saw %d, most hurt %.0f, at %.0f %.0f\n", (double)g.t, g.state, men[0].state, saw, (double)hurt, (double)g.x, (double)g.z); fflush(stdout); assert(g.state == G_WON && men[0].state == A_DEAD && saw && d.killed >= 1 && demo_goals(t, 4) == 0 && d.suit == SUIT_SPEED);
    demo_start(2); assert(g.state == G_PLAY && demo_goals(t, 4) == 0 && men[0].state != A_DEAD); g.hp = 0; g.state = G_LOST; demo_again(); assert(g.state == G_PLAY && g.hp > 50);
    {   /* half way, saved, gone on, back again: the same place, and from there on the same way; damaged ones are refused */
        demo_start(2); for (int k = 0; k < 200; k++) { DemoPad p = { .p = { .movez = 1, .turn = .01f, .fire = k % 9 < 4 }, .mode = k == 60, .fit = k == 80, .night = k == 90, .suit = k == 100 ? SUIT_SPEED + 1 : 0 }; demo_frame(&p, dt); } assert(d.mode[0] == 1 && d.part[0] == 1 && d.night == 1);
        static uint8_t kept[100000]; const int size = keep_pack(kept, sizeof kept, 2); assert(size > 50 && keep_level(kept, (uint32_t)size) == 2); const Demo was = d; const Game gw = g; const Man mw = men[0];
        for (int k = 0; k < 100; k++) { DemoPad p = { .p = { .movex = 1, .fire = k & 2 } }; demo_frame(&p, dt); } const float x = g.x, hp = men[0].hp; const uint32_t left = d.spare[0];
        assert(!keep_unpack(kept, (uint32_t)size)); assert(!memcmp(&g, &gw, sizeof g) && !memcmp(&men[0], &mw, sizeof mw) && d.clock == was.clock && d.mode[0] == 1 && d.suit == SUIT_SPEED); for (int k = 0; k < 100; k++) { DemoPad p = { .p = { .movex = 1, .fire = k & 2 } }; demo_frame(&p, dt); } assert(fabsf(g.x - x) < .5f && fabsf(men[0].hp - hp) < 120 && d.spare[0] == (int)left);
        for (int k = 0; k < 300; k++) { static uint8_t bad[100000]; memcpy(bad, kept, (size_t)size); bad[roll() % (uint32_t)size] ^= (uint8_t)(1 + roll() % 255); if (k & 1) assert(keep_level(bad, roll() % (uint32_t)size) < 0); else if (!keep_unpack(bad, (uint32_t)size)) demo_frame(&none, dt); } printf("saved: %d bytes\n", size);
    }
    int used = 0; const uint32_t part[3] = { 4 + 8 * 23, 4 + 8 * 23 + 5 * 64, n[3] }; for (int k = 0; k < 400; k++) {
        memcpy(b[3], whole, n[3]); for (int j = 0; j < 3; j++) ((uint8_t *)b[3])[4 + roll() % (part[k % 3] - 4)] = (uint8_t)roll(); const uint32_t size = k % 7 ? n[3] : roll() % n[3]; uint8_t *cut = malloc(size); memcpy(cut, b[3], size);
        if (!demo_use(cut, size)) { used++; demo_start(k & 3); for (int j = 0; j < 90; j++) { DemoPad p = { .p = { .movez = 1, .turn = .05f, .fire = j & 4 }, .use = j == 50, .nade = j == 20 }; demo_frame(&p, dt); } } demo_free(); free(cut);
    }
    printf("damaged files: %d of 400 still ran, none did harm\n", used); for (int k = 0; k < 4; k++) free(b[k]); free(whole); return 0;
}
