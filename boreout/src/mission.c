/* Boreout DC: missions of our own, spread over whatever roads and cars are on the disc. GPL v3 */
#include <stdio.h>
#include <string.h>
#include "mission.h"
static const struct { uint8_t goal, laps; float want; } plan[NMISSION] = {
    { G_PLACE, 1, 3 }, { G_CLOSE, 1, 3 }, { G_TIME, 1, 78 }, { G_CLEAN, 1, 2 }, { G_PLACE, 2, 2 },
    { G_CLOSE, 1, 6 }, { G_TIME, 2, 86 }, { G_PLACE, 1, 1 }, { G_CLEAN, 2, 1 }, { G_CLOSE, 2, 14 },
    { G_TIME, 1, 94 }, { G_PLACE, 3, 1 }, { G_CLEAN, 1, 0 }, { G_TIME, 2, 100 }, { G_CLOSE, 2, 20 } };     /* time: km/h on average */
void mission_get(int i, int roads, int cars, Mission *m) {
    i = i < 0 ? 0 : i >= NMISSION ? NMISSION - 1 : i; *m = (Mission){ .goal = plan[i].goal, .laps = plan[i].laps, .want = plan[i].want, .road = roads > 0 ? (i * 5 + i / 3) % roads : 0, .car = cars > 0 ? i * 3 % cars : 0 }; const int n = (int)m->want;
    if (m->goal == G_PLACE) snprintf(m->text, sizeof m->text, n == 1 ? "Win the race" : "Finish among the first %d", n);
    else if (m->goal == G_TIME) snprintf(m->text, sizeof m->text, "A lap at %d km/h on average", n);
    else if (m->goal == G_CLOSE) snprintf(m->text, sizeof m->text, "%d close passes", n);
    else snprintf(m->text, sizeof m->text, n ? "At most %d wreck%s" : "Not a single wreck", n, n > 1 ? "s" : "");
}
void mission_par(const Mission *m, Mission *out) { if (out != m) *out = *m; if (m->goal == G_TIME) out->want = lap_len * 3.6f / m->want; }
int mission_won(const Mission *m, const Tally *t) {
    const Car *c = &cars[0]; if (!c->finish) return 0;
    return m->goal == G_PLACE ? c->place <= (int)m->want : m->goal == G_TIME ? c->best > 0 && c->best <= m->want : m->goal == G_CLOSE ? t->close >= (int)m->want : t->wrecks <= (int)m->want;
}
int mission_open(const Save *s, int i) { int n = 0; for (int k = 0; k < NMISSION; k++) n += s->done >> k & 1; return i >= 0 && i < NMISSION && i < n + 3; }
void save_fit(Save *s, int roads, int cars_) {
    const uint32_t disc = roads * 1000 + cars_; int bad = memcmp(s->magic, "BDS2", 4) || s->disc != disc || s->music > 10 || s->effects > 10 || s->view > 2 || !(s->score >= 0 && s->score < 1e9f); for (int i = 0; i < NBEST && !bad; i++) bad = !(s->best[i] >= 0 && s->best[i] < 36000);
    if (bad) { memset(s, 0, sizeof *s); s->music = s->effects = 8; } memcpy(s->magic, "BDS2", 4); s->disc = disc; s->done &= (1u << NMISSION) - 1;
}
