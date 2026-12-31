/* Figures, people on the pavement, customers and their rides. (c) 2026 Pascal Papara, GPL v3 */
#include <dc/fmath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#define PARTS 15
#define GOALS 40
#define RING 90.f                                       /* where the taxi has to stop */
#define SEAT_X 0.f                                      /* the back seat in the car, seen as its figures do */
#define SEAT_Z 7.f
typedef struct { uint32_t at; uint16_t frames, rate; } Move;
typedef struct { int16_t q[4], p[3]; } Bone;
typedef struct { float p[3]; uint32_t cents[3]; uint8_t look, tour, to[3][4]; uint16_t none; } Customer;     /* three choices; a group goes to all places of one, a single guest to the first */
static const uint8_t part_mesh[PARTS] = { 0, 4, 5, 6, 1, 2, 3, 7, 14, 15, 16, 8, 9, 10, 20 };
static const uint8_t looks[LOOKS] = { 0, 21, 105, 126, 147, 252 };
static const Move *move_; static const Bone *bone; static int moves;
static const Customer *customer; static const float (*goal)[4], (*zone)[4], (*corner)[3]; static const uint8_t *sides_of; static const uint8_t *art; static int customers, zones;
static uint8_t wish[640], used[640];                    /* which choice each has made; has been taken */
static const float seat[MOST_GUESTS][2] = { { SEAT_X, SEAT_Z }, { SEAT_X - 5, SEAT_Z }, { SEAT_X + 5, SEAT_Z }, { 4.2f, -1 } };      /* the fourth sits beside the driver */
/* how many wait there together: one for each place on their tour */
static int crowd_of(int c) { int n = 1; while (customer[c].tour && n < 4 && customer[c].to[wish[c]][n] != 255) n++; return n; }
Bank people, angel; Ride ride; long earned; int served; static float now;

static float rnd(void) { return (rand() & 0x7fff) / 32768.f; }

void moves_load(void) {
    uint32_t size, *h = load("MOVES.CTV", &size), all = 0;
    if (memcmp(h, "CTV1", 4) || h[1] < M_CHEER4 + 1) stop("not movements:", "MOVES.CTV");
    moves = h[1]; move_ = (const Move *)(h + 2); bone = (const Bone *)(move_ + moves);
    for (int i = 0; i < moves; i++) all += move_[i].frames;
    if (8 + moves * sizeof(Move) + all * PARTS * sizeof(Bone) != size) stop("wrong size:", "MOVES.CTV");
}

void fares_load(void) {
    uint32_t size, *h = load("FARES.CTF", &size);
    customers = h[1]; zones = h[2];
    customer = (const Customer *)(h + 4); goal = (const float (*)[4])(customer + customers); sides_of = (const uint8_t *)(goal + GOALS); corner = (const float (*)[3])(sides_of + GOALS); zone = (const float (*)[4])(corner + h[3]); art = (const uint8_t *)(zone + zones);
    if (memcmp(h, "CTF2", 4) || customers > 640 || (uint32_t)(art - (const uint8_t *)h) + GOALS * 6144 != size) stop("not customers:", "FARES.CTF");
}

const float *goal_at(int n) { return goal[n]; }
const void *goal_picture(int n) {
    static uint8_t copy[6144] __attribute__((aligned(32)));
    memcpy(copy, art + n * 6144, sizeof copy);
    return copy;
}

const char *goal_name(int n) {                          /* as the demo writes them when one arrives; "" was not seen */
    static const char *const names[GOALS] = { "", "", "the gift shop", "City's Restaurant", "the church", "LOST LAGOON", "GALAXY", "VALHALLA", "SWEETS SWEETS", "NIAGARA", "RAPA NUI", "LET'S GROOVE", "the outlet mall", "North Station",
        "Rock's Restaurant", "Rock's Picnic Area", "Rock's Autocamp Site", "Elephant Rock", "Rock's View", "Rock's Visitor Center", "the north gate", "the south gate",
        "the tackle shop", "Lake's Beach", "Lake's Camp Site", "Lake Marina", "the pleasure boat stop", "the dam", "Dam's Visitor Center", "the rafting point",
        "Canyon's Picnic Site", "", "Canyon's Visitor Center", "", "", "", "Canyon's Restaurant", "Canyon's Campground", "Canyon's Overlook", "PAX ROMANA" };
    return names[n];
}
uint32_t goal_colour(int n) { return n < 14 || n == 39 ? 0xff20d020 : n < 22 ? 0xffff1010 : n < 30 ? 0xff1010ff : 0xffffe820; }     /* city, rocks, lake, canyon */

/* ------------------------------------------------------------------ figures */
float lasts(int m) { return (move_[m].frames - 1) / (float)move_[m].rate; }

void end_of(int m, float *p) {
    const Bone *b = &bone[(move_[m].at + move_[m].frames - 1) * PARTS];
    for (int i = 0; i < 3; i++) p[i] = b->p[i] * (1 / 256.f);
}

void placed(matrix_t m, const float *at, float a) {
    float s = sinf(a), c = cosf(a);
    memset(m, 0, sizeof(matrix_t));
    m[0][0] = c; m[0][2] = -s; m[1][1] = 1; m[2][0] = s; m[2][2] = c; m[3][3] = 1;
    memcpy(m[3], at, 12);
}

void seated(matrix_t car, float x, float y, float z, matrix_t out) {
    for (int i = 0; i < 3; i++) {
        out[0][i] = -car[0][i]; out[1][i] = car[1][i]; out[2][i] = -car[2][i];
        out[3][i] = car[3][i] + out[0][i] * x + out[1][i] * y + out[2][i] * z;
    }
    out[0][3] = out[1][3] = out[2][3] = 0; out[3][3] = 1;
}

/* a figure of its own looks to -z of the matrix */
void figure(const Bank *b, int first, int m, float t, matrix_t where, float light) {
    const Move *v = &move_[m];
    float f = t * v->rate; if (f < 0) f = 0;
    int i = (int)f; if (i > v->frames - 2) { i = v->frames - 2; f = i + 1; }
    f -= i;
    const Bone *a = &bone[(v->at + i) * PARTS], *n = a + PARTS;
    for (int k = 0; k < PARTS; k++, a++, n++) {
        float q[4], l = 0;
        for (int j = 0; j < 4; j++) { q[j] = a->q[j] + (n->q[j] - a->q[j]) * f; l += q[j] * q[j]; }
        l = 2 / l;
        float x = q[0], y = q[1], z = q[2], w = q[3];
        matrix_t o __attribute__((aligned(32)));
        o[0][0] = 1 - (y * y + z * z) * l; o[0][1] = (x * y + z * w) * l; o[0][2] = (x * z - y * w) * l; o[0][3] = 0;
        o[1][0] = (x * y - z * w) * l; o[1][1] = 1 - (x * x + z * z) * l; o[1][2] = (y * z + x * w) * l; o[1][3] = 0;
        o[2][0] = (x * z + y * w) * l; o[2][1] = (y * z - x * w) * l; o[2][2] = 1 - (x * x + y * y) * l; o[2][3] = 0;
        for (int j = 0; j < 3; j++) o[3][j] = (a->p[j] + (n->p[j] - a->p[j]) * f) * (1 / 256.f);
        o[3][3] = 1;
        mat_load((matrix_t *)where); mat_apply(&o); mat_store(&o);
        add_model(b, first + part_mesh[k], o, light);
    }
}

static void blob(const float *p, float r, uint32_t c) {
    float q[4][3] = { { p[0] - r, p[1] + .5f, p[2] }, { p[0], p[1] + .5f, p[2] - r }, { p[0], p[1] + .5f, p[2] + r }, { p[0] + r, p[1] + .5f, p[2] } };
    add_patch(q, c);
}

/* on foot, looking along a */
static void walker(int look, int m, float t, const float *at, float a, float light) {
    matrix_t w __attribute__((aligned(32)));
    placed(w, at, a + M_PI);
    figure(&people, looks[look % LOOKS], m, t, w, light);
    blob(at, 5, 0xa0000000);
}

/* ------------------------------------------------------------------ on the pavement */
#define CROWD 12
typedef struct { int zone, look, state; float p[3], a, t, wait; } Person;               /* state 0: none, 1: stands, 2: walks, 3: jumps aside, 4: calls */
static Person person[CROWD];

static void crowd_step(float dt) {
    for (int i = 0; i < CROWD; i++) {
        Person *q = &person[i];
        if (!q->state) {
            int n = rand() % zones, taken = 0;
            float x = zone[n][0] - pos[0], z = zone[n][2] - pos[2], d = x * x + z * z;
            if (d > 1500.f * 1500 || (d < 500.f * 500 && now > 1)) continue;
            for (int k = 0; k < CROWD; k++) taken += person[k].state && person[k].zone == n;
            if (taken > 2) continue;
            float a = rnd() * 6.28f, r = sqrtf(rnd()) * zone[n][3];
            *q = (Person){ n, rand() % LOOKS, 1, { zone[n][0] + sinf(a) * r, 0, zone[n][2] + cosf(a) * r }, rnd() * 6.28f, rnd() * 3, 1 + rnd() * 5 };
            q->p[1] = ground(q->p[0], q->p[2], zone[n][1] + 20, NULL);
            if (q->p[1] < zone[n][1] - 60) q->state = 0;
            continue;
        }
        float x = pos[0] - q->p[0], z = pos[2] - q->p[2], d = x * x + z * z, v = fabsf(speed);
        q->t += dt; q->wait -= dt;
        if (d > 1800.f * 1800) { q->state = 0; continue; }
        if (q->state != 3 && v > 60 && d < 75.f * 75) {                                 /* runs from the taxi, to the side it does not go to */
            float side = x * cosf(yaw) - z * sinf(yaw);                                 /* > 0: the taxi is on its left */
            q->state = 3; q->t = 0; q->a = yaw + (side > 0 ? M_PI : 0);                 /* the movement goes to one side of who does it */
            continue;
        }
        if (q->state == 3) {
            if (q->t > lasts(M_JUMP)) {
                float e[3]; end_of(M_JUMP, e);
                float a = q->a + M_PI, s = sinf(a), c = cosf(a);
                q->p[0] += c * e[0] + s * e[2]; q->p[2] += c * e[2] - s * e[0];
                float y = ground(q->p[0], q->p[2], q->p[1] + 20, NULL); if (y > -1e5f) q->p[1] = y;
                q->state = 1; q->t = 0; q->wait = 3;
            }
            continue;
        }
        if (q->state == 2) {
            float s = sinf(q->a), c = cosf(q->a), y = ground(q->p[0] + s * 15 * dt, q->p[2] + c * 15 * dt, q->p[1] + 8, NULL);
            float zx = zone[q->zone][0] - q->p[0], zz = zone[q->zone][2] - q->p[2];
            if (y > q->p[1] - 8) { q->p[0] += s * 15 * dt; q->p[2] += c * 15 * dt; q->p[1] = y; } else q->a += 2;
            if (zx * zx + zz * zz > zone[q->zone][3] * zone[q->zone][3]) q->a = atan2f(zx, zz) + rnd() - .5f;
        }
        if (q->wait < 0) { q->state = rand() % 5 ? 2 : 1; q->wait = 3 + rnd() * 6; q->t = 0; if (q->state == 1) q->a = atan2f(x, z); }
    }
}

/* ------------------------------------------------------------------ customers */
static float flat_(const float *a, const float *b) { return hypotf(a[0] - b[0], a[2] - b[2]); }


static float way_of(int c) { return customer[c].cents[wish[c]] / 2.5f; }                /* along the roads; the fare is 2.5 cents for each unit */

static uint32_t sign_colour(int c) {
    static const struct { float way; uint8_t c[3]; } mark[] = { { 5000, { 255, 32, 16 } }, { 7500, { 255, 112, 16 } }, { 14300, { 232, 224, 0 } }, { 16500, { 160, 232, 32 } }, { 19500, { 16, 255, 64 } } };
    int n = crowd_of(c), i = 0; float d = way_of(c);
    if (n > 1) return n == 2 ? 0x2030ff : n == 3 ? 0x1870ff : 0x30b8ff;
    while (i < 3 && d > mark[i + 1].way) i++;
    float f = fminf(1, fmaxf(0, (d - mark[i].way) / (mark[i + 1].way - mark[i].way))); uint32_t out = 0;
    for (int k = 0; k < 3; k++) out = out << 8 | (uint32_t)(mark[i].c[k] + (mark[i + 1].c[k] - mark[i].c[k]) * f);
    return out;
}

void people_start(void) {
    memset(&ride, 0, sizeof ride); memset(person, 0, sizeof person); memset(used, 0, sizeof used);
    earned = 0; served = 0; now = 0;
    for (int i = 0; i < customers; i++) {
        do wish[i] = rand() % 3; while (customer[i].to[wish[i]][0] == 255);
#if defined TOUR && (TOUR == 5 || TOUR == 4)
        if (customer[i].to[0][0] != 255) wish[i] = 0;   /* always the same */
#endif
    }
    for (int i = 0; i < 400; i++) crowd_step(0);
}

static float board_time(const Ride *r) { return lasts(r->side ? M_IN_LEFT : M_IN_RIGHT) + (r->guests - 1) * .35f; }
static float angry(const Ride *r) { return r->done && !r->rating ? 3.4f : 0; }           /* time is up: they take a while to get out, and one may drive on */
static float leave_time(const Ride *r) { return lasts(r->side ? M_OUT_LEFT : M_OUT_RIGHT) + (r->guests - 1) * .1f + angry(r); }

static const float (*ground_of(int n))[3] { const float (*p)[3] = corner; for (int i = 0; i < n; i++) p += sides_of[i]; return p; }

/* is the taxi on the ground of a goal? */
static int here(int n) {
    const float (*p)[3] = ground_of(n); int in = 0;
    if (fabsf(pos[1] - goal[n][1]) > 80) return 0;
    for (int i = 0, k = sides_of[n] - 1; i < sides_of[n]; k = i++)
        if ((p[i][2] > pos[2]) != (p[k][2] > pos[2]) && pos[0] < (p[k][0] - p[i][0]) * (pos[2] - p[i][2]) / (p[k][2] - p[i][2]) + p[i][0]) in = !in;
    return in;
}

int ride_there(void) { return ride.state == RIDES && here(ride.goal); }

void ride_step(float dt, float game) {
    Ride *r = &ride;
    r->t += dt;
    float slow = fabsf(speed);
    if (r->state == BOARDS || r->state == RIDES) {
        for (int i = r->stop; i < r->stops; i++)        /* the nearest one first; they may be brought in any order */
            for (int k = i; k > r->stop && flat_(goal[r->to[k]], pos) < flat_(goal[r->to[k - 1]], pos); k--) { const uint8_t q = r->to[k]; r->to[k] = r->to[k - 1]; r->to[k - 1] = q; }
        r->goal = r->to[r->stop];
    }
    switch (r->state) {
    case FREE: {
        if (slow > 4 || flying) break;
        int best = -1; float d = RING;
        for (int i = 0; i < customers; i++) if (!used[i] && fabsf(customer[i].p[1] - pos[1]) < 40) { float e = flat_(customer[i].p, pos); if (e < d) { d = e; best = i; } }
        if (best < 0) break;
        *r = (Ride){ .state = BOARDS, .customer = best, .guests = crowd_of(best) };
        for (int i = 0; i < r->guests; i++) r->look[i] = customer[best].look % LOOKS;      /* a group is dressed alike */
        r->stops = r->guests; r->goal = customer[best].to[wish[best]][0];
        memcpy(r->to, customer[best].to[wish[best]], sizeof r->to);
        used[best] = 1;
        r->way = way_of(best); r->fare = customer[best].cents[wish[best]] * .01f;
        r->limit = r->clock = fminf(game, 34 + r->way * (.11f / 60));                   /* for the whole tour */
        r->quick = fminf(25, r->limit * (2 / 3.f));
        memcpy(r->at, customer[best].p, 12); memcpy(r->from, r->at, 12);
        float side = (r->at[0] - pos[0]) * cosf(yaw) - (r->at[2] - pos[2]) * sinf(yaw);
        r->side = side > 0;                             /* 1: comes from the left */
        speed = 0;
        sound_play(S_BOARD, NEWS, 128); sound_say(S_HELLO); sound_say(S_GUEST);
        printf("CT3 ride of %d to %d, %d m, %d s\n", r->guests, r->goal, (int)(r->way * .1f), (int)r->limit);
        break; }
    case BOARDS: {
        r->clock = fmaxf(.02f, r->clock - dt);          /* it runs from the stop on */
        float run = fmaxf(.5f, fminf(2.2f, flat_(r->from, pos) / 60));
        if (r->t > run + board_time(r)) { r->state = RIDES; r->t = 0; sound_say(S_CHAT + (rand() & 1)); }
        break; }
    case RIDES:
        r->clock -= dt;
        if (r->t > 12 && fmodf(r->t, 11) < dt) { static const uint8_t say[] = { S_GUEST2, S_CHAT, S_GUEST3, S_CHAT2, S_JOIN, S_LETS }; sound_say(say[rand() % 6]); }
        if (r->clock <= 0) { r->state = LEAVES; r->t = 0; r->rating = 0; r->done = 1; r->clock = 0; r->stop = r->stops; for (int i = 0; i < r->guests; i++) if (!r->out[i]) r->out[i] = 1; r->side = rand() & 1; sound_say(S_GUEST3); break; }
        for (int i = r->stop; i < r->stops && slow < 4 && !flying; i++) if (here(r->to[i])) {
            const uint8_t q = r->to[i]; for (int k = i; k > r->stop; k--) r->to[k] = r->to[k - 1];
            r->to[r->stop] = r->goal = q;
            r->state = LEAVES; r->t = 0; r->side = 0; speed = 0; r->stop++;
            if (r->stop == r->stops) {                  /* paid and judged at the end of the tour: 10 cents for each 1/60 s left */
                r->done = 1; r->rating = r->clock >= r->quick ? 3 : r->clock >= 5 ? 1 : 2;       /* speedy, normal, slow */
                r->fare += r->clock * 6; earned += (long)(r->fare * 100 + .5f);
            }
            for (int i = r->guests - 1; i >= 0; i--) if (!r->out[i] && (r->stop == r->stops || i == r->stop - 1)) { r->out[i] = 1; served++; }      /* one at each stop, at the last one the rest */
            printf("CT3 stop %d of %d, %d served, %d dollars\n", r->stop, r->stops, served, (int)(earned / 100));
            if (r->done) { sound_play(S_PAID, NEWS, 128); sound_play(S_PAID2, NEWS, 128); sound_later(S_COUNT, 1.05f); sound_later(S_EARNED, 2.05f); sound_later(S_EARNED2, 2.05f); sound_later(S_NEXT, 3.25f); }
            sound_say(S_GO);
            break;
        }
        break;
    case LEAVES:
        if (r->t > leave_time(r) + (r->done ? .5f : 0)) {
            r->t = 0; r->state = FREE;
            for (int i = 0; i < r->guests; i++) if (r->out[i] == 1) r->out[i] = 2;
            if (r->stop < r->stops) { r->state = RIDES; r->goal = r->to[r->stop]; sound_say(S_LETS); }
        }
        break;
    }
}

/* the camera at a stop; 0: the usual one */
int ride_camera(float *from, float *to) {
    const Ride *r = &ride;
    float s = sinf(yaw), c = cosf(yaw);
    if (r->state == BOARDS && r->t < fmaxf(.5f, fminf(2.2f, flat_(r->from, pos) / 60)) - .2f) {
        float x = r->from[0] - pos[0], z = r->from[2] - pos[2], l = 1 / fmaxf(1, sqrtf(x * x + z * z));
        x *= l; z *= l;
        from[0] = pos[0] - x * 58 - z * 14; from[1] = pos[1] + 46 + r->t * 3; from[2] = pos[2] - z * 58 + x * 14;
        to[0] = pos[0] + x * 40; to[1] = pos[1] + 6; to[2] = pos[2] + z * 40;
        return 1;
    }
    if (r->state == BOARDS || (r->state == LEAVES && (r->rating || !r->done))) {
        float k = r->side ? -1 : 1, x = 36 * k, z = 3;  /* x: to the left of the car */
        from[0] = pos[0] + c * x + s * z; from[1] = pos[1] + 18; from[2] = pos[2] - s * x + c * z;
        x = -10 * k; z = -2;
        to[0] = pos[0] + c * x + s * z; to[1] = pos[1] + 10; to[2] = pos[2] - s * x + c * z;
        return 1;
    }
    return 0;
}

/* the driver and who rides */
void ride_show(matrix_t car) {
    const Ride *r = &ride;
    matrix_t m __attribute__((aligned(32)));
    if (r->state == FREE) return;
    int in = r->side ? M_IN_LEFT : M_IN_RIGHT;
    float run = fmaxf(.5f, fminf(2.2f, flat_(r->from, pos) / 60)), e[3];
    end_of(in, e);
    for (int n = 0; n < r->guests; n++) {
        const Bank *b = &people; int look = looks[r->look[n]];
        if (r->out[n] == 2) continue;
        if (r->state == BOARDS) {
            float t = r->t - run - n * .35f;            /* one after the other */
            seated(car, seat[n][0] - e[0], 0, seat[n][1] - e[2], m);
            if (t < 0) {
                float wait = n * .35f, k = fmaxf(0, r->t - wait) / run, p[3], a = n * 2.1f, off = n ? 16 : 0;
                for (int i = 0; i < 3; i++) { float f = r->from[i] + (i == 0 ? sinf(a) : i == 2 ? cosf(a) : 0) * off; p[i] = f + (m[3][i] - f) * k; }
                float y = ground(p[0], p[2], fmaxf(r->from[1], pos[1]) + 15, NULL); if (y > -1e5f) p[1] = y;
                walker(r->look[n], M_RUN, fmodf(r->t * 1.3f + n * .2f, lasts(M_RUN)), p, atan2f(m[3][0] - r->from[0], m[3][2] - r->from[2]), 1);
            } else figure(b, look, in, t, m, 1.3f);
        } else if (r->state == LEAVES && r->out[n] == 1 && r->t >= angry(r)) {
            seated(car, seat[n][0], 0, seat[n][1], m);
            figure(b, look, r->side ? M_OUT_LEFT : M_OUT_RIGHT, r->t - angry(r), m, 1.3f);
        } else {
            float t = fmodf(r->t + n * 3.7f, 14);
            seated(car, seat[n][0], 0, seat[n][1], m);
            if (r->state == RIDES && t < lasts(M_CHEER)) figure(b, look, M_CHEER, t, m, 1.3f);
            else figure(b, look, M_SIT, fmodf(t, lasts(M_SIT)), m, 1.3f);
        }
    }
}

void people_step(float dt, float game) { now += dt; crowd_step(dt); ride_step(dt, game); }

/* a line with eight corners on the ground */
static void ring(const float *at, float r, uint32_t c) {
    float q[4][3], w = 2 + eye_to(at) * .002f;
    for (int i = 0; i <= 8; i++) {
        float s = sinf((i + .5f) * (float)M_PI / 4), k = cosf((i + .5f) * (float)M_PI / 4);
        memcpy(q[0], q[2], 24);
        for (int n = 0; n < 2; n++) { float f = n ? r + w : r - w; q[2 + n][0] = at[0] + s * f; q[2 + n][1] = at[1] + 1.5f; q[2 + n][2] = at[2] + k * f; }
        if (i) add_patch(q, c | 0xff000000);
    }
}

/* what stands round the ground of a goal: a broad line on the road and thin ones above it, in short pieces so that none ends behind the eye */
static void border(int g, uint32_t c) {
    const float (*p)[3] = ground_of(g);
    for (int i = 0, k = sides_of[g] - 1; i < sides_of[g]; k = i++) {
        const float x = p[i][0] - p[k][0], z = p[i][2] - p[k][2], l = sqrtf(x * x + z * z);
        for (int h = 0; h <= 6; h++) {
            const int n = 1 + (int)(l / (h ? 240 : 100)); float q[4][3];
            for (int j = 0; j <= n; j++) {
                const float f = (float)j / n, at[3] = { p[k][0] + x * f, p[k][1] + (p[i][1] - p[k][1]) * f + 1.5f + h * 13, p[k][2] + z * f };
                memcpy(q[0], q[2], 24);
                for (int s = 0; s < 2; s++) {
                    const float w = h ? (s ? .5f : -.5f) * (.5f + eye_to(at) * .0016f) : s ? 3.5f : -3.5f;
                    q[2 + s][0] = at[0] - (h ? 0 : z / l * w); q[2 + s][1] = at[1] + (h ? w : 0); q[2 + s][2] = at[2] + (h ? 0 : x / l * w);
                }
                if (j) add_patch(q, c | 0xff000000);
            }
        }
    }
}

void people_show(void) {
    for (int i = 0; i < CROWD; i++) {
        const Person *q = &person[i];
        if (!q->state || eye_to(q->p) > 1300) continue;
        int m = q->state == 1 ? M_WAIT : q->state == 2 ? M_WALK : M_JUMP;
        walker(q->look, m, q->state == 3 ? q->t : fmodf(q->t, lasts(m) + .001f), q->p, q->a, 1);
    }
    if (ride.state == RIDES) {
        for (int i = ride.stop; i < ride.stops; i++) if (eye_to(goal[ride.to[i]]) < 3000) border(ride.to[i], 0x10e010);
        return;
    }
    if (ride.state != FREE) return;
    int shown_ = 0;
    for (int i = 0; i < customers && shown_ < 14; i++) {
        if (used[i]) continue;
        const float *p = customer[i].p;
        float d = eye_to(p);
        if (d > 2600) continue;
        shown_++;
        uint32_t c = sign_colour(i);
        float at[3] = { p[0], p[1], p[2] };
        ring(at, RING, c);
        matrix_t m __attribute__((aligned(32)));
        at[1] += 44 + 2 * fsin(now * 3);
        placed(m, at, now * 1.6f + i);
        const int many = crowd_of(i), sign = many > 1 ? 44 + many : 49;                 /* a figure for a group, else the sign for dollars */
        add_tinted(&things, 45, m, 1.3f, c); bright(); add_tinted(&things, sign, m, 2.4f, c); bright();
        placed(m, at, now * 1.6f + i + M_PI); add_tinted(&things, sign, m, 2.4f, c); bright();    /* to be read from both sides */
        for (int n = 1; n < many && d < 1200; n++) {
            float a = n * 2.1f, q[3] = { p[0] + sinf(a) * 16, p[1], p[2] + cosf(a) * 16 };
            walker(customer[i].look, n & 1 ? M_WAIT : M_HAIL, fmodf(now + n, lasts(n & 1 ? M_WAIT : M_HAIL)), q, atan2f(pos[0] - q[0], pos[2] - q[2]), 1);
        }
        if (d < 1500) walker(customer[i].look, i & 1 ? M_HAIL : M_HAIL2, fmodf(now + i * .37f, lasts(i & 1 ? M_HAIL : M_HAIL2)), p, atan2f(pos[0] - p[0], pos[2] - p[2]), 1);
    }
}
