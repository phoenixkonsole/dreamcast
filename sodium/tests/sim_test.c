/* Drives every car over every track in every mode, on this PC: does each race come to an end, do damaged files get turned away?
   usage: sim_test CAR*.BIN TRACK*.BIN    (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/game.h"
#include "../src/lang.h"
static int bad;
#define MUST(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); bad++; } } while (0)
static void *load(const char *n, uint32_t *s) { FILE *f = fopen(n, "rb"); if (!f) exit(2); fseek(f, 0, SEEK_END); *s = (uint32_t)ftell(f); rewind(f); void *b = malloc(*s); if (fread(b, 1, *s, f) != *s) exit(2); fclose(f); return b; }
static void damage(const char *file, uint32_t size) {   /* cut off, or with other bytes in its head: no reading outside of it */
    char *c = malloc(size); MUST(town_check(file, size / 2)); MUST(town_check(file, 40));
    srand(1); int turned = 0;
    for (int i = 0; i < 300; i++) { memcpy(c, file, size); for (int k = 0; k < 3; k++) c[4 + rand() % (int)(sizeof(TownHead) - 4)] = (char)rand(); turned += town_check(c, size) != 0; }
    MUST(turned > 100); free(c);
}
static void race(const CarNum *const *num, int n, int mode, int reverse, int party) {
    Build b[NRACER]; memset(b, 0, sizeof b); const CarNum *use[NRACER];
    for (int i = 0; i < NRACER; i++) { use[i] = num[i % n]; for (int k = 0; k < NUPGRADE; k++) b[i].up[k] = i; b[i].manual = 0; }
    memset(&g, 0, sizeof g); g.mode = mode; g.laps = 2; g.reverse = reverse; g.party = party; g.traffic = mode != M_DRAG; g.level = 1;
    const int cars_ = mode == M_TRIAL || mode == M_DRIFT ? party : NRACER; game_start(b, use, cars_, num, 2); Input in[NHUMAN]; float most = 0, t = 0;
    while (g.state != S_FINISH && t < 900) {
        memset(in, 0, sizeof in); for (int h = 0; h < party; h++) { autopilot(&cars[h], &in[h]); if (mode == M_DRIFT) in[h].hand = fmodf(t, 5) > 4.2f; }
        game_drive(in, 1 / 60.0f); t += 1 / 60.0f; most = fmaxf(most, cars[0].vf);
        for (int i = 0; i < NCAR; i++) if (cars[i].on && !(isfinite(cars[i].x) && isfinite(cars[i].y) && isfinite(cars[i].vf) && fabsf(cars[i].vf) < 140)) { MUST(!"a car is nowhere"); return; }
    }
    int seen = 0; for (int i = 0; i < cars_; i++) seen |= 1 << g.order[i];
    MUST(g.state == S_FINISH); MUST(seen == (1 << cars_) - 1); MUST(most > 25); if (mode == M_DRIFT) MUST(cars[0].style > 0);
    printf("  mode %d%s, %d player: %5.1f s, most %3.0f km/h, place %d, style %.0f\n", mode, reverse ? " reverse" : "", party, t, most * 3.6f, cars[0].place, cars[0].style);
}
static void signs(const CarNum *const *num) {            /* a car that drives into a sign knocks it over, the sign comes to rest on the ground, the next race it stands again */
    MUST(nprop > 0); Build b; memset(&b, 0, sizeof b); g.mode = M_TRIAL; g.party = 1; g.laps = 2; g.attract = 0; g.reverse = 0; int fell = 0, tried = 0;
    for (int k = 0; k < nprop; k += 1 + nprop / 24) {
        Prop *p = &props[k]; if (p->half[1] <= 0) continue;
        game_start(&b, num, 1, NULL, 0); MUST(!p->hit); g.count = .5f; Input in[NHUMAN]; memset(in, 0, sizeof in); game_drive(in, TICK * 1.01f); Car *c = &cars[0]; put_on_road(c, p->seg, 0, 1);
        const float fx = sinf(c->yaw), fz = cosf(c->yaw); c->x = p->x - fx * 5; c->z = p->z - fz * 5; c->vx = fx * 22; c->vz = fz * 22; c->vf = 22; g.events = 0; tried++;
        for (int n = 0; n < 60 && !p->hit; n++) { c->x += c->vx * TICK; c->z += c->vz * TICK; float w[3], q = ground_at(c->x, c->z, &c->seg, &w[0], &w[1], NULL); c->y = q; game_drive(in, TICK * 1.001f); }
        if (!p->hit) continue;
        fell++; MUST(g.events & E_KNOCK); for (int n = 0; n < 2400 && !p->still; n++) game_drive(in, TICK * 1.001f);
        MUST(p->still); int s = p->seg; float q[2], y = ground_at(p->x, p->z, &s, &q[0], &q[1], NULL); MUST(fabsf(p->y - y) < 1.5f && fabsf(p->x - p->at[0]) + fabsf(p->z - p->at[2]) < 90 && isfinite(p->yaw));
    }
    printf("  signs: %d, knocked over %d of %d tried\n", nprop, fell, tried); MUST(fell * 3 >= tried * 2);
}
int main(int argc, char **a) {
    static const CarNum *num[8]; int n = 0; uint32_t s; MUST(argc > 2);
    for (int i = 1; i < argc; i++) if (!strstr(a[i], "TRACK") && n < 8) { char *c = load(a[i], &s); num[n++] = (const void *)(c + ((CarHead *)c)->num); }
    if (!n) return 2;
    for (int i = 1; i < argc; i++) if (strstr(a[i], "TRACK")) {
        char *t = load(a[i], &s); printf("%s\n", a[i]); MUST(!town_check(t, s)); damage(t, s); town_use(t);
        for (int k = 0; k < n; k++) { Build b; memset(&b, 0, sizeof b); memset(&g, 0, sizeof g); g.dir = 1; Spec q = spec_of(num[k], &b); for (int u = 0; u < NUPGRADE; u++) b.up[u] = 3; Spec z = spec_of(num[k], &b); float p = par_time(&q), r = par_time(&z); MUST(q.top > 35 && q.top < 110); MUST(p > 10 && r > 10 && r < p); }
        if (town->closed) { race(num, n, M_CIRCUIT, 0, 1); race(num, n, M_KNOCKOUT, 1, 1); race(num, n, M_TRIAL, 0, 1); race(num, n, M_DRIFT, 0, 1); race(num, n, M_CIRCUIT, 0, 2); }
        else { race(num, n, M_DRAG, 0, 1); race(num, n, M_DRAG, 0, 2); }
        signs(num); free(t);
    }
    lang = GERMAN; MUST(!strcmp(word("GARAGE"), "GARAGE")); MUST(!strcmp(word("LAP 2/3"), "RUNDE 2/3")); MUST(!strcmp(word("never heard"), "never heard"));
    puts(bad ? "FAILED" : "all right"); return bad != 0;
}
