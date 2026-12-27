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
int main(int argc, char **a) {
    const CarNum *num[8]; int n = 0; uint32_t s; MUST(argc > 2);
    for (int i = 1; i < argc; i++) if (!strstr(a[i], "TRACK") && n < 8) { char *c = load(a[i], &s); num[n++] = (const void *)(c + ((CarHead *)c)->num); }
    if (!n) return 2;
    for (int i = 1; i < argc; i++) if (strstr(a[i], "TRACK")) {
        char *t = load(a[i], &s); printf("%s\n", a[i]); MUST(!town_check(t, s)); damage(t, s); town_use(t);
        for (int k = 0; k < n; k++) { Build b; memset(&b, 0, sizeof b); memset(&g, 0, sizeof g); g.dir = 1; Spec q = spec_of(num[k], &b); for (int u = 0; u < NUPGRADE; u++) b.up[u] = 3; Spec z = spec_of(num[k], &b); float p = par_time(&q), r = par_time(&z); MUST(q.top > 35 && q.top < 110); MUST(p > 10 && r > 10 && r < p); }
        if (town->closed) { race(num, n, M_CIRCUIT, 0, 1); race(num, n, M_KNOCKOUT, 1, 1); race(num, n, M_TRIAL, 0, 1); race(num, n, M_DRIFT, 0, 1); race(num, n, M_CIRCUIT, 0, 2); }
        else { race(num, n, M_DRAG, 0, 1); race(num, n, M_DRAG, 0, 2); }
        free(t);
    }
    lang = GERMAN; MUST(!strcmp(word("GARAGE"), "GARAGE")); MUST(!strcmp(word("LAP 2/3"), "RUNDE 2/3")); MUST(!strcmp(word("never heard"), "never heard"));
    puts(bad ? "FAILED" : "all right"); return bad != 0;
}
