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
typedef struct { float p[3]; uint8_t look, to[11]; } Customer;
static const uint8_t part_mesh[PARTS] = { 0, 4, 5, 6, 1, 2, 3, 7, 14, 15, 16, 8, 9, 10, 20 };
static const uint8_t looks[LOOKS] = { 0, 21, 105, 126, 147, 252 };
static const Move *move_; static const Bone *bone; static int moves;
static const Customer *customer; static const float (*goal)[3], (*zone)[4]; static const uint8_t *art; static int customers, zones;
static uint8_t wish[640], used[640];                    /* where each wants to go; has been taken */
static const float seat[MOST_GUESTS][2] = { { SEAT_X, SEAT_Z }, { SEAT_X - 5, SEAT_Z }, { SEAT_X + 5, SEAT_Z }, { 4.2f, -1 } };      /* the fourth sits beside the driver */
static int crowd_of(int c) { return (customer[c].look >> 6) + 1; }                      /* how many wait there together */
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
    customer = (const Customer *)(h + 4); goal = (const float (*)[3])(customer + customers); zone = (const float (*)[4])(goal + GOALS); art = (const uint8_t *)(zone + zones);
    if (memcmp(h, "CTF1", 4) || customers > 640 || (uint32_t)(art - (const uint8_t *)h) + GOALS * 6144 != size) stop("not customers:", "FARES.CTF");
}

const float *goal_at(int n) { return goal[n]; }
const void *goal_picture(int n) {
    static uint8_t copy[6144] __attribute__((aligned(32)));
    memcpy(copy, art + n * 6144, sizeof copy);
    return copy;
}

/* as far as signs and buildings in the city tell */
const char *goal_name(int n) {
    static const char *const names[GOALS] = { [4] = "WEDDING CHAPEL", [5] = "LOST LAGOON", [6] = "SPACE SHUTTLE", [7] = "VALHALLA", [8] = "RED TOWER", [9] = "WATERFALLS", [10] = "RAPA NUI", [11] = "GROOVY",
        [15] = "PICNIC AREA", [16] = "AUTO CAMP", [23] = "MARINA SHOP", [25] = "MARINA", [26] = "PIER", [29] = "RAFTING", [31] = "THE LODGE", [32] = "VISITOR CENTER", [34] = "HELIPORT", [35] = "HOSPITAL",
        [36] = "CANYONS RESTAURANT", [37] = "CAMP SITE", [38] = "RESORT", [39] = "LEANING TOWER" };
    return names[n] ? names[n] : "";
}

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


static uint32_t sign_colour(int c) {
    if (crowd_of(c) > 1) return 0x1840ff;
    float d = flat_(customer[c].p, goal[wish[c]]);
    return d < 8000 ? 0xff2010 : d < 13000 ? 0xff8000 : d < 19000 ? 0xfff000 : 0x20ff30;
}

void people_start(void) {
    memset(&ride, 0, sizeof ride); memset(person, 0, sizeof person); memset(used, 0, sizeof used);
    earned = 0; served = 0; now = 0;
    for (int i = 0; i < customers; i++) {
        if (crowd_of(i) > 1) { wish[i] = customer[i].to[0]; used[i] = hypotf(customer[i].p[0] - pos[0], customer[i].p[2] - pos[2]) < 300; continue; }     /* none around the start */
        int n = 255, close = hypotf(customer[i].p[0] - pos[0], customer[i].p[2] - pos[2]) < 1500;       /* those at the start want to go to places nearby */
#if defined TOUR && TOUR == 5
        n = customer[i].to[0];
#endif
        for (int k = 0; k < 60 && n == 255; k++) n = customer[i].to[rand() % (close ? 3 : 11)];
        if (n == 255) for (int k = 0; k < 11; k++) if (customer[i].to[k] != 255) n = customer[i].to[k];
        wish[i] = n;
    }
    for (int i = 0; i < 400; i++) crowd_step(0);
}

/* the next part of a ride; what is left of the time stays */
static void leg(Ride *r, const float *begin) {
    r->far_ = flat_(begin, goal[r->goal]) * .1f;
    r->fare = r->far_ * .2238f; r->limit = r->clock = fminf(99, r->clock + 9 + r->far_ * .058f);   /* 529 m: 118 dollars and 40 seconds, as in the demo */
}

static float board_time(const Ride *r) { return lasts(r->side ? M_IN_LEFT : M_IN_RIGHT) + (r->guests - 1) * .35f; }
static float leave_time(const Ride *r) { return lasts(r->side ? M_OUT_LEFT : M_OUT_RIGHT) + (r->guests - 1) * .1f; }

void ride_step(float dt) {
    Ride *r = &ride;
    r->t += dt;
    float slow = fabsf(speed);
    switch (r->state) {
    case FREE: {
        if (slow > 4 || flying) break;
        int best = -1; float d = RING;
        for (int i = 0; i < customers; i++) if (!used[i] && fabsf(customer[i].p[1] - pos[1]) < 40) { float e = flat_(customer[i].p, pos); if (e < d) { d = e; best = i; } }
        if (best < 0) break;
        *r = (Ride){ .state = BOARDS, .customer = best, .goal = wish[best], .guests = crowd_of(best), .stops = 1 };
        for (int i = 0; i < r->guests; i++) r->look[i] = ((customer[best].look & 63) + i * 2 + (i > 2)) % LOOKS;
        if (r->guests > 1) for (r->stops = 0; r->stops < 3 && customer[best].to[r->stops] != 255; r->stops++) r->to[r->stops] = customer[best].to[r->stops];
        if (r->stops > r->guests) r->stops = r->guests;
        used[best] = 1;
        leg(r, customer[best].p);
        memcpy(r->at, customer[best].p, 12); memcpy(r->from, r->at, 12);
        float side = (r->at[0] - pos[0]) * cosf(yaw) - (r->at[2] - pos[2]) * sinf(yaw);
        r->side = side > 0;                             /* 1: comes from the left */
        speed = 0;
        sound_play(S_BOARD, 200, 128); sound_say(S_HELLO); sound_say(S_GUEST);
        printf("CT3 ride of %d to %d, %d m, %d s\n", r->guests, r->goal, (int)r->far_, (int)r->limit);
        break; }
    case BOARDS: {
        float run = fmaxf(.5f, fminf(2.2f, flat_(r->from, pos) / 60));
        if (r->t > run + board_time(r)) { r->state = RIDES; r->t = 0; sound_say(S_CHAT + (rand() & 1)); }
        break; }
    case RIDES:
        r->clock -= dt;
        if (r->t > 12 && fmodf(r->t, 11) < dt) { static const uint8_t say[] = { S_GUEST2, S_CHAT, S_GUEST3, S_CHAT2, S_JOIN, S_LETS }; sound_say(say[rand() % 6]); }
        if (r->clock <= 0) { r->state = LEAVES; r->t = 0; r->rating = 0; r->done = 1; r->clock = 0; r->stop = r->stops; for (int i = 0; i < r->guests; i++) if (!r->out[i]) r->out[i] = 1; r->side = rand() & 1; sound_say(S_GUEST3); break; }
        if (slow < 4 && !flying && flat_(pos, goal[r->goal]) < 170 && fabsf(pos[1] - goal[r->goal][1]) < 80) {
            float s = r->clock / r->limit;
            r->state = LEAVES; r->t = 0; r->done = 1; r->rating = s > .4f ? 3 : s > .15f ? 1 : 2; r->side = 0;       /* speedy, normal, slow */
            earned += (long)(r->fare * 100 + .5f) + (long)(r->tip * 100 + .5f); speed = 0; r->stop++;
            for (int i = r->guests - 1; i >= 0; i--) if (!r->out[i] && (r->stop == r->stops || i == r->stop - 1)) { r->out[i] = 1; served++; }      /* one at each stop, at the last one the rest */
            printf("CT3 stop %d of %d, %d served, %d dollars\n", r->stop, r->stops, served, (int)(earned / 100));
            sound_play(S_COIN, 230, 128); sound_say(S_GO);
        }
        break;
    case LEAVES:
        if (r->t > leave_time(r) + (r->rating ? .5f : 0)) {
            r->t = 0; r->state = FREE;
            for (int i = 0; i < r->guests; i++) if (r->out[i] == 1) r->out[i] = 2;
            if (r->stop < r->stops) { r->state = RIDES; r->goal = r->to[r->stop]; r->done = 0; leg(r, pos); sound_say(S_LETS); }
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
    if (r->state == BOARDS || (r->state == LEAVES && r->rating)) {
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
        } else if (r->state == LEAVES && r->out[n] == 1) {
            seated(car, seat[n][0], 0, seat[n][1], m);
            figure(b, look, r->side ? M_OUT_LEFT : M_OUT_RIGHT, r->t, m, 1.3f);
        } else {
            float t = fmodf(r->t + n * 3.7f, 14);
            seated(car, seat[n][0], 0, seat[n][1], m);
            if (r->state == RIDES && t < lasts(M_CHEER)) figure(b, look, M_CHEER, t, m, 1.3f);
            else figure(b, look, M_SIT, fmodf(t, lasts(M_SIT)), m, 1.3f);
        }
    }
}

void people_step(float dt) { now += dt; crowd_step(dt); ride_step(dt); }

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

void people_show(void) {
    for (int i = 0; i < CROWD; i++) {
        const Person *q = &person[i];
        if (!q->state || eye_to(q->p) > 1300) continue;
        int m = q->state == 1 ? M_WAIT : q->state == 2 ? M_WALK : M_JUMP;
        walker(q->look, m, q->state == 3 ? q->t : fmodf(q->t, lasts(m) + .001f), q->p, q->a, 1);
    }
    if (ride.state == RIDES) {
        const float *g = goal[ride.goal];
        if (eye_to(g) < 4000) { ring(g, 170, 0x20ff40); ring(g, 120, 0x20ff40); }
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
        add_tinted(&things, 45, m, 1.3f, c); add_tinted(&things, sign, m, 2.4f, c);
        placed(m, at, now * 1.6f + i + M_PI); add_tinted(&things, sign, m, 2.4f, c);    /* to be read from both sides */
        for (int n = 1; n < many && d < 1200; n++) {
            float a = n * 2.1f, q[3] = { p[0] + sinf(a) * 16, p[1], p[2] + cosf(a) * 16 };
            walker((customer[i].look & 63) + n * 2 + (n > 2), n & 1 ? M_WAIT : M_HAIL, fmodf(now + n, lasts(n & 1 ? M_WAIT : M_HAIL)), q, atan2f(pos[0] - q[0], pos[2] - q[2]), 1);
        }
        if (d < 1500) walker(customer[i].look & 63, i & 1 ? M_HAIL : M_HAIL2, fmodf(now + i * .37f, lasts(i & 1 ? M_HAIL : M_HAIL2)), p, atan2f(pos[0] - p[0], pos[2] - p[2]), 1);
    }
}
