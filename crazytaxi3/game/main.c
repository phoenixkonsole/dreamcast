/* The way through the demo: logos, title, menus, cabbie, loading, three minutes of work, time up.
   Everything to be seen comes from the files of tools/convert.py; places and times were measured on the screen of the demo.
   Stick: steer; R: gas; L: brake; A: gear D; B: gear R; Start. In the menus: up, down, A and B. TOUR: goes by itself, for tests (2: at once to work, 3: and to its end, 4: things, a group, cars passed closely, 5: shows all of it).
   (c) 2026 Pascal Papara, GPL v3 */
#include <dc/fmath.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "car.h"

KOS_INIT_FLAGS(INIT_DEFAULT);
#define WHITE 0xffffffff
#define NIGHT 0x060b1c
#define WHEEL_X (-4.2f)                                 /* the seat behind the wheel, seen as a figure in the car does */
#define WHEEL_Z (-1.f)
#define ASKEW .105f                                     /* the board with the money */
enum { LOGOS, TITLE, MODES, WORKS, CABBIE, LOADING, PLAY, TIMEUP, OVER, RESULT_ };
enum { BODY = 11, SIGN = 15, GEAR = 16, GEAR_D, GEAR_R, GEAR_RIM, EARNED = 26, EARNED_RIM, FARE = 20, FARE_RIM, ARROW = 164 };            /* models of bank 80 and 00 */

static Bank city, sky, cab; Bank things; static Pack page, hud, place_[4]; static uint8_t in_slot[4];
static float start[6], from[3], left, clock_, dt; static int state, item, reverse, fresh, shown_goal;
static uint32_t held, down; static float steer, gas, brake;
#define INTRO 9.5f                                      /* seconds until the clock runs */

/* ------------------------------------------------------------------ writing */
typedef struct { const char *set; uint8_t y, h; const uint16_t *x; } Row;
static const uint16_t row0[] = { 0,18, 18,36, 36,53, 52,69, 69,86, 85,100, 99,118, 117,135, 135,143, 142,158, 157,176, 175,191, 190,211, 210,228, 227,246 };
static const uint16_t row1[] = { 1,17, 16,35, 34,52, 51,67, 66,84, 83,102, 101,120, 119,143, 142,162, 161,180, 179,197 };
static const uint16_t row2[] = { 64,79, 79,91, 90,105, 105,120, 121,136, 135,150, 149,164, 163,178, 177,192, 191,206 };
static const uint16_t thin0[] = { 1,14, 15,27, 28,40, 41,53, 54,66, 67,78, 79,92, 93,106, 107,113, 114,125, 126,139, 140,150, 151,166, 167,180, 181,194, 196,207, 208,221, 222,234, 235,247 };
static const uint16_t thin1[] = { 1,13, 14,27, 28,41, 42,58, 59,72, 73,86, 87,99, 100,110, 111,122, 123,134, 135,146, 147,158, 159,167, 168,179, 180,190, 192,198, 199,206, 209,219, 221,227, 228,243, 245,255 }, thin2[] = { 2,12, 13,24, 26,36, 38,46, 48,57, 58,66, 67,77, 78,88, 89,104, 105,116, 117,128, 129,139, 140,151, 152,161, 162,173, 174,185, 186,197, 198,209, 210,221, 222,232, 233,244, 245,256 }, thin3[] = { 1,6, 7,13, 14,21, 22,28, 108,113 };
static const Row wide[] = { { "ABCDEFGHIJKLMNO", 0, 19, row0 }, { "PQRSTUVWXYZ", 20, 19, row1 }, { "0123456789", 60, 19, row2 }, { "", 0, 0, NULL } };
static const Row thin[] = { { "ABCDEFGHIJKLMNOPQRS", 4, 14, thin0 }, { "TUVWXYZabcdefghijklmn", 22, 16, thin1 }, { "opqrstuvwxyz0123456789", 42, 15, thin2 }, { ",.-!'", 61, 14, thin3 } };

static float write_at(const Pack *p, int n, const char *s, float x, float y, float size, uint32_t c) {
    const Row *set = p == &hud ? thin : wide;       /* c 0: only measure */
    for (; *s; s++) {
        if (*s == ' ') { x += 9 * size; continue; }
        for (int i = 0; i < 4; i++) {
            const char *q = strchr(set[i].set, *s);
            if (!q) continue;
            const uint16_t *u = &set[i].x[(q - set[i].set) * 2];
            float w = (u[1] - u[0]) * size, h = set[i].h * size, xy[8] = { x, y, x + w, y, x, y + h, x + w, y + h };
            if (c) piece(p, n, xy, u[0], set[i].y, u[1], set[i].y + set[i].h, c);
            x += w - size;
        }
    }
    return x;
}

static float write_(const Pack *p, int n, const char *s, float x, float y, uint32_t c) { return write_at(p, n, s, x, y, 1, c); }
static void center(const char *s, float y, uint32_t c) { write_(&page, 4, s, 320 - write_(&page, 4, s, 0, 0, 0) * .5f, y, c); }

/* the lamps of the city as the demo has them in a table: around a middle, x z, as far as r all of it, less from r * inner on. The light from
   everywhere and that of a lamp from one side; where grounds overlap, what each adds to the night outside comes together */
static struct { float at[3], other[3], night[6]; struct { float x, z, r, inner, light[6]; } lamp[]; } *start_; static int lamps_n;
static const float *district(const float at[3]) {
    static float sum[6];
    memcpy(sum, start_->night, sizeof sum);
    for (int i = 0; i < lamps_n; i++) {
        const float r = start_->lamp[i].r, w = fminf(1, (r - hypotf(at[0] - start_->lamp[i].x, at[2] - start_->lamp[i].z)) / (r - r * start_->lamp[i].inner));
        if (w > 0) for (int k = 0; k < 6; k++) sum[k] += w * (start_->lamp[i].light[k] - start_->night[k]);
    }
    return sum;
}

/* the clock: silver side, red face, orange below, yellow at the bottom */
static const uint16_t big[] = { 1,47, 48,82, 83,133, 134,179, 180,226, 227,274, 275,328, 329,378, 379,431, 432,480, 481,504, 505,543 };
static const uint16_t small[] = { 1,32, 33,56, 57,90, 91,122, 123,154, 155,186, 187,220, 221,255, 256,292, 293,326 };
static float digit(int large, int n, float x, float y, float size, int hot) {
    const uint16_t *u = &(large ? big : small)[n * 2];
    float w = (u[1] - u[0]) * size, h = 64 * size, xy[8] = { x, y, x + w, y, x, y + h, x + w, y + h };
    piece(&hud, large ? 0 : 4, xy, u[0], 0, u[1], 64, WHITE);
    piece(&hud, large ? 1 : 5, xy, u[0], 0, u[1], 64, hot ? 0xffff0000 : 0xffffb020);
    if (!hot) piece(&hud, large ? 3 : 6, xy, u[0], 0, u[1], 64, 0xffff1800);
    return w;
}

/* the seconds a customer has left: blue, green, yellow, red */
static void digit_of(int n, float x, float y, float size, float t) {
    const uint16_t *u = &small[n * 2];
    float w = (u[1] - u[0]) * size, h = 64 * size, xy[8] = { x, y, x + w, y, x, y + h, x + w, y + h };
    uint32_t c = t > 25 ? 0xff2080ff : t > 5 ? 0xff20d040 : t > 2.5f ? 0xffffd020 : 0xffff2010;
    piece(&hud, 4, xy, u[0], 0, u[1], 64, WHITE); piece(&hud, 6, xy, u[0], 0, u[1], 64, c);
}

static void clock_show(float t) {
    int c = (int)(t * 100), m = c / 6000, s = c / 100 % 60, hot = t < 10;
    if (hot && fmodf(t, .5f) < .12f) return;
    float x = m ? 63 : 68, y = 32;
    if (m) { digit(1, m, x, y, 1, hot); digit(1, 10, x + 39, y - 1, 1, hot); x += 51; }
    digit(1, s / 10, x, y, 1, hot); digit(1, s % 10, x + 40, y, 1, hot); digit(1, 11, x + 80, y - 1, 1, hot);
    digit(0, c / 10 % 10, x + 85, y + 30, .8f, hot); digit(0, c % 10, x + 109, y + 29, .8f, hot);
}

/* drums with figures on the board, which hangs a little askew */
static void drums(long c, float below) {       /* c: cents */
    char s[12]; snprintf(s, sizeof s, "%8ld", c < 0 ? 0 : c);
    const float roll = ASKEW;
    static const float column[8] = { -31, -18, -5, 13, 26, 39, 59, 72 };                 /* pixels from the middle of the board */
    for (int i = 0; i < 8; i++) {
        int n = s[i] == ' ' ? (i > 4 ? 0 : -1) : s[i] - '0';
        if (below > 0 && !i && n < 0) continue;          /* the sign for dollars is there */
        float xy[8], cx = 476 + 15 + column[i] * .98f + below * roll, cy = 63 - (15 + column[i]) * roll - 1 + below;
        for (int k = 0; k < 4; k++) {
            float a = k & 1 ? 6.4f : -6.4f, b = k & 2 ? 8 : -8;
            xy[k * 2] = cx + a + b * roll * .2f; xy[k * 2 + 1] = cy + b - a * roll;
        }
        piece(&hud, 9, xy, 0, (n + 1) * 32 + 1, 31, (n + 2) * 32 - 1, WHITE);
    }
}

/* chrome letters of bank 00 */
static void letters(const char *s, float x, float y, float size, float step) {
    static const char set[] = "ADEGHI!MOPRTUVWY";
    for (; *s; s++, x += step) {
        const char *q = strchr(set, *s);
        if (*s != ' ' && q) add_screen(&things, q - set, x, y, size, 0, -.12f, .12f, 0xffffff);
    }
}

/* ------------------------------------------------------------------ */
static void go(int next) { printf("CT3 state %d\n", next); state = next; clock_ = 0; fresh = 1; }

static void menu(int header, const char *const *names, int n, uint32_t open) {
    sprite(&page, 0, 0, 0, 512, 512, WHITE); sprite(&page, 1, 512, 0, 128, 512, WHITE); sprite(&page, header, 81, 0, 512, 128, WHITE);
    if (clock_ > .4f) for (int i = 0; i < n; i++) {
        float y = 143 + i * 28;
        if (i == item) {
            int g = 48 + (int)(48 * fsin(clock_ * 4));
            float w = write_(&page, 4, names[i], 0, 0, 0) + 30;
            box(320 - w * .5f, y - 11, w, 22, 0xff000000 | g << 16 | g << 8 | g * 7 / 8);
        }
        center(names[i], y - 10, i == item ? WHITE : open >> i & 1 ? 0xff000000 : 0xff9c9890);
    }
    box(28, 411, 512, 25, 0xc0000000);
    sprite(&page, 5, 53, 408, 512, 32, WHITE);
    int move = down & CONT_DPAD_DOWN ? 1 : down & CONT_DPAD_UP ? -1 : 0;
    if (move) do item = (item + n + move) % n; while (!(open >> item & 1));
}

/* the way of the camera until work begins: seconds, from where, to where; left, up and ahead of the taxi */
static const float flight[][7] = {
    { 0, -12, 5, 52, 10, 90, -60 }, { .9f, -13, 5, 50, 8, 40, -20 }, { 1.3f, -13, 5.5f, 48, 7, 9, 18 }, { 2.3f, -12, 6.5f, 47, 8, 9, 14 }, { 3, 2, 22, 44, 4, 11, 0 }, { 3.9f, 0, 21, 24, 1, 13, -8 }, { 3.91f, -2, 27, -40, 7, 11, 8 },
    { 5.2f, -7, 27, -38, 5, 10, 6 }, { 5.7f, -24, 28, -26, 2, 11, 2 }, { 7.2f, -22, 25, -14, 4, 11, 0 }, { 8, 0, 17.2f, -58.4f, 0, 5.4f, 41.6f } };

static int flies(float *a, float *b) {
    const int n = sizeof flight / sizeof *flight;
    if (state != PLAY || clock_ >= flight[n - 1][0]) return 0;
    int i = 0; while (clock_ >= flight[i + 1][0]) i++;
    float t = (clock_ - flight[i][0]) / (flight[i + 1][0] - flight[i][0]), s = sinf(yaw), c = cosf(yaw), v[6];
    t = t * t * (3 - 2 * t);
    for (int k = 0; k < 6; k++) v[k] = flight[i][k + 1] + (flight[i + 1][k + 1] - flight[i][k + 1]) * t;
    for (int k = 0; k < 2; k++) { float *o = k ? b : a, *q = v + k * 3; o[0] = pos[0] + c * q[0] + s * q[2]; o[1] = pos[1] + q[1]; o[2] = pos[2] - s * q[0] + c * q[2]; }
    return 1;
}

#define MARKS 48
static float mark[MARKS][4][3], mark_age[MARKS]; static int marks;
static void tyres(void) {                               /* black lines of sliding tyres */
    static float last[2][2][3]; static int on;
    float s = sinf(yaw), c = cosf(yaw);
    int now = state == PLAY && !flying && (drifting || dashing || (brake > .6f && speed > 90));
    static float gone; gone += fabsf(speed) * dt;
    if (now && (!on || gone > 14)) {
        for (int w = 0; w < 2; w++) {
            float x = w ? -8.7f : 8.7f, e[2][3];
            for (int k = 0; k < 2; k++) { float q = x + (k ? -1.6f : 1.6f); e[k][0] = pos[0] + c * q - s * 16; e[k][1] = pos[1] + .4f; e[k][2] = pos[2] - s * q - c * 16; }
            if (on) { memcpy(mark[marks][0], last[w], 24); memcpy(mark[marks][2], e, 24); mark_age[marks] = 6; marks = (marks + 1) % MARKS; }
            memcpy(last[w], e, 24);
        }
        gone = 0;
    }
    on = now;
    for (int i = 0; i < MARKS; i++) if (mark_age[i] > 0) { mark_age[i] -= dt; add_patch(mark[i], (uint32_t)(fminf(1, mark_age[i] / 2) * 150) << 24 | 0x0a0a0c); }
}

/* the lights stand high in the west: the taxi's outline on the ground, and as far to the east as each part is high */
static void taxi_shadow(matrix_t m) {
    static const float edge[9][3] = { { 27, 8.2f, .8f }, { 21, 10, 1.6f }, { 8, 10.2f, 2.6f }, { 2, 10.2f, 4.2f }, { -8, 10.2f, 4 }, { -14, 10.2f, 2.4f }, { -22, 10.2f, 2.2f }, { -29, 9, 1.6f }, { -31, 6, 1.4f } };
    float low = ground(pos[0], pos[2], pos[1] + 12, NULL), sink = low < -1e5f ? 0 : pos[1] - low;
    for (int i = 0; i < 8; i++) {
        float q[4][3];
        for (int k = 0; k < 4; k++) {
            const float *e = edge[i + (k > 1)];
            const float left_ = m[0][0] * 2 - m[0][2] * .35f, on = m[2][0] * 2 - m[2][2] * .35f;      /* east, seen from the taxi */
            const int far = (k & 1) == (left_ < 0);
            float x = (k & 1 ? -e[1] : e[1]) + (far ? e[2] * left_ : 0) + sink * left_ * .3f, z = e[0] + (far ? e[2] : e[2] * .5f) * on;
            for (int a = 0; a < 3; a++) q[k][a] = m[3][a] + m[0][a] * x + m[2][a] * z;
            float under = ground(q[k][0], q[k][2], low + 9, NULL);
            q[k][1] += .35f - sink;
            if (under > low - 6) q[k][1] = fmaxf(q[k][1], under + .35f);          /* kerbs */
        }
        add_patch(q, 0xb8000004);
    }
}

static void city_show(void) {
    matrix_t m __attribute__((aligned(32))), p __attribute__((aligned(32)));
    float a[3], b[3];
    stand(m);
    int ride_ = 0;
    if (flies(a, b) || (ride_ = ride_camera(a, b))) {
        if (ride_) before_walls(a, b);
        if (ride_ && fabsf(a[0] - b[0]) + fabsf(a[2] - b[2]) < 24) { a[0] = b[0] - fsin(yaw) * 30; a[1] = b[1] + 34; a[2] = b[2] - fcos(yaw) * 30; }     /* no room beside it: from above */
        look(a, b, 540); fresh = 1; }
    else {
        /* measured in the demo: 58 units behind the taxi when it stands, 1.85 more for each unit a step; it turns a little later than the taxi */
        static float after, away; float a_ = yaw - after, back = 58.4f + fabsf(speed) * (1.85f / 60);
        while (a_ > M_PI) a_ -= 2 * M_PI;
        while (a_ < -M_PI) a_ += 2 * M_PI;
        if (fresh) { after = yaw; away = back; } else { after += a_ * fminf(1, dt * 12); away += (back - away) * fminf(1, dt * 6); }
        float s = fsin(after), c = fcos(after), want[3] = { pos[0] - s * away, pos[1] + 17.2f, pos[2] - c * away };
        for (int i = 0; i < 3; i++) from[i] = fresh || i != 1 ? want[i] : from[i] + (want[i] - from[i]) * fminf(1, dt * 7);
        float low = ground(from[0], from[2], from[1] + 40, NULL) + 6;
        if (from[1] < low) from[1] = low;
        float to[3] = { from[0] + s * 100, from[1] - 11.8f + (pos[1] + 17.2f - from[1]), from[2] + c * 100 };
        look(from, to, 540);
        fresh = 0;
    }
    lamps_colour(&city, district(pos));
    add_sky(&sky, 70);
    tyres(); taxi_shadow(m);
    add_lamps();
    add_model(&cab, BODY, m, 1);
    add_model(&cab, SIGN, m, ride.state == FREE ? 1 : .15f);
    add_model(&cab, brake > .1f || fabsf(speed) < 3 ? 9 : 8, m, 1);       /* its lamps at night */
    for (int w = 0; w < 4; w++) {
        matrix_t q __attribute__((aligned(32)));
        float x = w & 1 ? -8.7f : 8.7f, z = w & 2 ? -16 : 16, a = w & 2 ? 0 : -turn * .4f;
        static float spin; if (!w) spin = fmodf(spin + speed / 3.7f * dt, 6.2831853f);
        memcpy(q, m, sizeof q);
        for (int i = 0; i < 3; i++) q[3][i] = m[3][i] + m[0][i] * x + m[1][i] * 3.6f + m[2][i] * z;
        mat_load(&q); mat_rotate_y(a); mat_rotate_x(spin); mat_store(&q);
        add_model(&cab, w & 1, q, 1);
    }
    /* the cabbie: greets, jumps in, drives */
    const float jump = 3.9f, wave = jump - lasts(M_WAVE), in = jump + lasts(M_VAULT);
    if (state == PLAY && clock_ < in) {
        float e[3]; end_of(M_VAULT, e);
        seated(m, WHEEL_X - e[0], 0, WHEEL_Z - e[2], p);
        if (clock_ < jump) figure(&angel, 0, M_WAVE, clock_ - wave, p, 1.3f); else figure(&angel, 0, M_VAULT, clock_ - jump, p, 1.3f);
    } else { seated(m, WHEEL_X, 0, WHEEL_Z, p); figure(&angel, 0, M_STEER, (turn + 1) * .5f * lasts(M_STEER), p, 1.3f); }
    ride_show(m); people_show(); traffic_show(); things_show();
    if (state == PLAY) plane_show(clock_ - 7.4f);
    static float water; water = fmodf(water + dt * 20, 30);     /* 30 pictures of falling water, 30 of a river, and a lake */
    add_part(&sky, (int)water); add_part(&sky, 38); add_part(&sky, 39); add_part(&sky, 40 + (int)water);
    add_city(&city);
}

static void board(void) {
    float in = state == PLAY ? clock_ - 2.7f : 9;                                        /* spins in */
    if (in < 0) return;
    float k = in < .8f ? (1 - in / .8f) : 0, side = k * 9.4f, off = k * k * 220;
    add_screen(&things, EARNED, 476 + off, 63, 17.2f, ASKEW, side, 0, 0xffffff); add_screen(&things, EARNED_RIM, 476 + off, 63, 17.2f, ASKEW, side, 0, 0xffffff);
    add_screen(&things, GEAR, 561 + off, 389, 17.2f, 0, side, 0, 0xffffff); add_screen(&things, reverse ? GEAR_R : GEAR_D, 561 + off, 389, 17.2f, 0, side, 0, 0xffffff);
    add_screen(&things, GEAR_RIM, 561 + off, 389, 17.2f, 0, side, 0, 0xffffff);
    if (k == 0) drums(earned, 0);
    const Ride *r = &ride;
    if (r->state == BOARDS || r->state == RIDES || (r->state == LEAVES && r->rating)) {
        float fold = r->state == BOARDS && r->t < .4f ? (1 - r->t / .4f) * 1.5f : 0;
        add_screen(&things, FARE, 476, 63, 17.2f, ASKEW, 0, fold, 0xffffff); add_screen(&things, FARE_RIM, 476, 63, 17.2f, ASKEW, 0, fold, 0xffffff);
        if (fold == 0) drums((r->state == BOARDS && r->t < .9f ? r->fare * (r->t - .4f) * 2 : r->fare) * 100 + .5f, 28);
        if (shown_goal != r->customer) { shown_goal = r->customer; memset(in_slot, 255, sizeof in_slot); }
        for (int i = r->stop; i < r->stops; i++) if (in_slot[i] != r->to[i]) { slot_set(&place_[i], goal_picture(r->to[i])); in_slot[i] = r->to[i]; }
        if (state == PLAY && (r->state == BOARDS || r->t < 7)) {                         /* where to: large for one guest, a list for a tour */
            for (int i = r->stop; i < r->stops; i++) {
                const float *g = goal_at(r->to[i]); char s[24];
                const int tour = r->stops > 1; const float y = tour ? 127 + 77.5f * (i - r->stop) : 139, w = tour ? 61 : 127;
                const float on = hypotf(g[0] - pos[0], g[2] - pos[2]) * .1f;
                box(52, y, w + 2, w + 2, goal_colour(r->to[i])); sprite(&place_[i], 0, 53, y + 1, w, w, WHITE);
                if (on < 1000) snprintf(s, sizeof s, "%dm", (int)on); else snprintf(s, sizeof s, "%d.%02dkm", (int)on / 1000, (int)on / 10 % 100);
                write_at(&hud, 10, goal_name(r->to[i]), 53, y + w + (tour ? -5 : 2), 1, 0xffc8e020);
                if (tour) write_(&hud, 10, s, 173 - write_(&hud, 10, s, 0, 0, 0), y + w - 19, 0xffd0d0d0); else write_(&hud, 10, s, 73, y + w + 17, 0xffd0d0d0);
            }
        }
        if (r->state == RIDES) {
            const float *g = goal_at(r->goal);
            float x = g[0] - pos[0], z = g[2] - pos[2];
            add_before(&things, ARROW, 325, 62, 6.4f, 7, atan2f(x, z) + M_PI, ride_there() ? 0xff1810 : 0x20ff60); bright();
            matrix_t m; stand(m);
            float p[3], u, v; int n = (int)r->clock + 1;
            for (int i = 0; i < 3; i++) p[i] = m[3][i] + m[1][i] * 23 - m[2][i] * 7;
            if (project(p, &u, &v)) { u += 34; if (n > 9) digit_of(n / 10, u - 22, v - 14, .8f, r->clock); digit_of(n % 10, u + (n > 9 ? 2 : -10), v - 14, .8f, r->clock); }
        }
    }
    if (near_shown > 0) {
        char s[24]; near_shown -= dt;
        write_(&hud, 10, "Crazy Through!", 459, 126, 0xfff0d820);
        if (near_count > 1) { snprintf(s, sizeof s, "COMBO %d", near_count); write_(&hud, 10, s, 485, 150, 0xfff0d820); }
    }
    if (r->stop && r->t < 2.6f && (r->state == LEAVES || r->state == FREE) && (r->rating || !r->done)) {    /* where one has arrived */
        const char *s = goal_name(r->to[r->stop - 1]);
        write_at(&hud, 10, s, 325 - write_at(&hud, 10, s, 0, 0, 1.3f, 0) * .5f, 384, 1.3f, 0xffc8e020);
    }
    if (r->done && r->t < 2.6f && (r->state == LEAVES || r->state == FREE)) {
        float s = r->t < .25f ? 2 - r->t * 4 : 1;
        sprite(&hud, 11 + r->rating, 330 - 103 * s, 336 - 32 * s, 256 * s, 64 * s, WHITE);
    }
}

static void city_load(void) {
    uint32_t size; start_ = load("START.CTG", &size);
    lamps_n = ((int)size - (int)sizeof *start_) / (int)sizeof *start_->lamp;
    if (lamps_n < 0 || size != sizeof *start_ + lamps_n * sizeof *start_->lamp) stop("not a start:", "START.CTG");
    memcpy(start, start_, sizeof start);
    bank_load(&city, "BANK11.CTM", 1); bank_load(&sky, "BANK21.CTM", 0); bank_load(&cab, "BANK80.CTM", 0); bank_load(&things, "BANK00.CTM", 0);
    bank_load(&people, "BANK51.CTM", 0); traffic_load(); for (int i = 0; i < 4; i++) slot_make(&place_[i]);
    printf("CT3 loaded; %d KB used, %d KB of video memory free\n", (int)(mallinfo().uordblks >> 10), (int)(pvr_mem_available() >> 10));
}

#ifndef TOUR
#define STILL 0
#endif
static void pad(void) {
    uint32_t before = held; held = 0; steer = gas = brake = 0;
    maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *s = dev ? maple_dev_status(dev) : NULL;
    if (s) {
        held = s->buttons;
        if (s->joyy < -64) held |= CONT_DPAD_UP;
        if (s->joyy > 64) held |= CONT_DPAD_DOWN;
        steer = abs(s->joyx) > 12 ? s->joyx / 128.f : held & CONT_DPAD_LEFT ? -1 : held & CONT_DPAD_RIGHT ? 1 : 0;
        gas = s->rtrig / 255.f; brake = s->ltrig / 255.f;
    }
    down = held & ~before;
#ifdef TOUR                                             /* 2: at once to work */
#define STILL (TOUR == 6 && clock_ > INTRO)
#define HALT (speed * speed / 430)
    if (TOUR > 1 && TOUR != 5 && state < PLAY) { clock_ = 9; if (state == LOGOS) down = CONT_A; }
    if (TOUR == 1 || TOUR == 5 || state >= PLAY) down = held = 0;
    steer = gas = brake = 0;
    if ((state == TITLE || state == MODES || state == WORKS || state == CABBIE) && clock_ > 3) down = state == TITLE ? CONT_START : CONT_A;
    if (TOUR == 3 && (state == RESULT_ || state == OVER) && clock_ > 4) down = CONT_A;
    if (TOUR < 4 && state == PLAY && clock_ > INTRO) {   /* to the first customer, a ride, then beside the goal */
        static int far_, stage; static float wait;
        if (clock_ < INTRO + .1f) stage = far_ = 0;
        float g[3] = { 271.7f, 0, -2555 };
        if (ride.state == RIDES) {
            memcpy(g, goal_at(ride.goal), 12); wait += dt;
            if (wait > 7 && !far_) { far_ = 1; pos[0] = g[0]; pos[1] = g[1] + 5; pos[2] = g[2] - 600; yaw = 0; speed = 200; }
        } else { if (ride.done && !stage) { stage = 1; wait = 0; } if (stage) { wait += dt; g[0] = pos[0] + sinf(yaw) * 900; g[2] = pos[2] + cosf(yaw) * 900; } else wait = 0; }
        float x = g[0] - pos[0], z = g[2] - pos[2], a = atan2f(x, z) - yaw, d = hypotf(x, z);
        while (a > M_PI) a -= 2 * M_PI;
        while (a < -M_PI) a += 2 * M_PI;
        steer = a > .5f ? -1 : a < -.5f ? 1 : -a * 2;
        gas = d > 60 + HALT * 1.2f; brake = !gas && d < 45 + HALT;
        if (stage && wait > 4 && wait < 4 + dt * 1.5f) { hop(); }
        if (stage && wait > 6 && wait < 6 + dt * 1.5f) { dash(); }
        if (stage && wait > 8 && wait < 8 + dt * 1.5f) { drift(1); }
        if (stage && wait > 8 && wait < 9) steer = 1;
        if (stage && wait > 14 && left > 14) left = 14;
        if (left > 60 && clock_ > 70) left = 14;
        if (TOUR == 3 && left > 11) { left = 11; earned = 123456; served = 4; }       /* at once to the end */
    }
    if (TOUR == 5 && state == PLAY && clock_ > INTRO) {  /* shows everything */
        static const float run[3][5] = { { 2044, -12076, 4.29f, 8, 4.4f }, { 671, -12692, 1.15f, 9, 4.8f }, { 592, -3956, 1.88f, 10, 4 } };        /* x, z, direction, height, seconds */
        static int part, stop_, n_, trick; static float wait, turn_;
        if (clock_ < INTRO + .1f) { part = n_ = trick = 0; wait = 0; stop_ = -1; }
        wait += dt; steer = brake = 0; gas = 1;
        float to[3] = { pos[0] + sinf(yaw) * 100, 0, pos[2] + cosf(yaw) * 100 };
        if (part == 0) {                                 /* the first customer */
            float d = hypotf(271.7f - pos[0], -2555 - pos[2]);
            to[0] = 271.7f; to[2] = -2555; gas = d > 60 + HALT * 1.2f; brake = !gas && d < 45 + HALT;
            if (ride.state == RIDES) { part = 1; wait = 0; lanes_ahead(100, 1, to); printf("CT3 scene ride\n"); }
        } else if (part == 1) {                          /* to the lagoon */
            const float *g = goal_at(ride.goal); float d = hypotf(g[0] - pos[0], g[2] - pos[2]);
            lanes_ahead(90 + fabsf(speed) * .35f, 0, to); if (speed > 300) gas = 0;
            if (wait > 1 && !trick) { trick = 1; dash(); }
            if (wait > 9 && trick == 1) { trick = 2; dash(); }
            if (d < 900) { to[0] = g[0]; to[2] = g[2]; }
            if (d < 60 + HALT) { gas = 0; brake = 1; }
            float at[4];
            if (ride.state == RIDES && wait > 13 && trick == 2 && lanes_toward(g, at)) { trick = 3; memcpy(pos, at, 12); pos[1] = ground(pos[0], pos[2], at[1] + 40, NULL); yaw = at[3]; speed = 200; slide = 0; fresh = 1; printf("CT3 scene arrive\n"); }
            if (ride.state == FREE && ride.done) { part = 2; wait = 0; }
        } else if (part == 2 && wait > 1) {              /* two go to different places */
            part = 3; pos[0] = -270; pos[2] = -2570; pos[1] = ground(pos[0], pos[2], 30, NULL); yaw = M_PI; speed = 0; fresh = 1; wait = 0; stop_ = -1; printf("CT3 scene group\n");
        } else if (part == 3) {
            gas = 0; brake = 1;
            if (ride.state == RIDES && ride.t > 2.4f && stop_ != ride.stop) {
                stop_ = ride.stop; const float *g = goal_at(ride.goal);
                pos[0] = g[0]; pos[2] = g[2]; pos[1] = ground(pos[0], pos[2], g[1] + 40, NULL); fresh = 1; if (pos[1] < -1e5f) memcpy(pos, g, 12);
            }
            if (ride.state == FREE && ride.done && stop_ >= 0) { part = 4; wait = 9; }
        } else if (part == 4) {                          /* things in the way */
            static float line[4];
            if (wait > (n_ ? run[n_ - 1][4] : 0)) {
                if (n_ == 3) { part = 5; wait = 9; n_ = 0; printf("CT3 scene cars\n"); }
                else {
                    const float *r = run[n_++]; wait = 0; yaw = r[2]; speed = 200; slide = 0; line[0] = r[0]; line[1] = r[1]; line[2] = sinf(yaw); line[3] = cosf(yaw);
                    pos[0] = r[0] - line[2] * 260; pos[2] = r[1] - line[3] * 260; pos[1] = ground(pos[0], pos[2], r[3] + 25, NULL); fresh = 1; printf("CT3 scene things\n");
                }
            }
            if (part == 4) { float l = (pos[0] - line[0]) * line[2] + (pos[2] - line[1]) * line[3] + 130; to[0] = line[0] + line[2] * l; to[2] = line[1] + line[3] * l; }
        } else if (part == 5) {                          /* cars passed closely, then a drift */
            if (wait > 2.8f && n_ < 5 && traffic_beside()) { wait = 0; n_++; fresh = 1; turn_ = yaw; }
            to[0] = pos[0] + sinf(turn_) * 100; to[2] = pos[2] + cosf(turn_) * 100;
            if (n_ == 5 && wait > 1.6f) { part = 6; wait = 0; pos[0] = 260; pos[2] = -5200; pos[1] = ground(pos[0], pos[2], 20, NULL); yaw = 0; speed = 280; fresh = 1; printf("CT3 scene drift\n"); }
        } else if (part == 6) {
            if (wait < .8f) trick = 3;
            if (wait > .8f && trick == 3) { trick = 4; hop(); }
            if (wait > 2.4f && trick == 4) { trick = 5; dash(); }
            if (wait > 3.4f && trick == 5) { trick = 6; drift(1); }
            if (wait > 3.4f && wait < 4.6f) { to[0] = pos[0] + sinf(yaw - .7f) * 100; to[2] = pos[2] + cosf(yaw - .7f) * 100; }
            if (wait > 6 && left > 1.5f) left = 1.5f;
        }
        float a = atan2f(to[0] - pos[0], to[2] - pos[2]) - yaw;
        while (a > M_PI) a -= 2 * M_PI;
        while (a < -M_PI) a += 2 * M_PI;
        steer = a > .5f ? -1 : a < -.5f ? 1 : -a * 2.4f;
    }
    if (TOUR == 6 && state == PLAY && clock_ > INTRO) {  /* the same places as in a film of the demo, to compare */
        static const float pose[][5] = {
#include "poses.h"
        };
        static float wait; static int n = -1; wait += dt;
        if (n < 0 || wait > 2) { wait = 0; n = (n + 1) % (int)(sizeof pose / sizeof *pose); fresh = 1; printf("CT3 pose %d\n", n); }
        pos[0] = pose[n][0]; pos[2] = pose[n][1]; pos[1] = ground(pos[0], pos[2], pose[n][4] + 12, NULL); yaw = pose[n][2]; speed = pose[n][3]; slide = 0; left = 170;
    }
    if (TOUR == 4 && state == PLAY && clock_ > INTRO) {  /* things in the way, a group with its stops, cars passed closely */
        static int part, stop_; static float wait;
        if (clock_ < INTRO + .1f) { part = 0; wait = 0; stop_ = -1; }
        wait += dt; steer = brake = 0; gas = 1;
        if (part == 0) { part = 1; pos[0] = 271; pos[2] = -2420; yaw = M_PI; speed = 0; }
        else if (part == 1 && wait > 3) { part = 2; pos[0] = -270; pos[2] = -2570; pos[1] = ground(pos[0], pos[2], 20, NULL); speed = 0; }
        else if (part == 2) {
            gas = 0; brake = 1;
            if (ride.state == FREE && ride.done && ride.stop) { part = 3; wait = 0; }
            if (ride.state == RIDES && ride.t > 4 && stop_ != ride.stop * 2 + (ride.t > 7)) {    /* look at the ground of a goal, then onto it */
                stop_ = ride.stop * 2 + (ride.t > 7); const float *g = goal_at(ride.goal);
for (int k = 0; k < 8; k++) {
                    yaw = k * M_PI / 4; pos[0] = g[0] - (ride.t > 7 ? 0 : sinf(yaw) * 850); pos[2] = g[2] - (ride.t > 7 ? 0 : cosf(yaw) * 850);
                    pos[1] = ground(pos[0], pos[2], g[1] + 40, NULL); if (fabsf(pos[1] - g[1]) < 30) break;
                    pos[1] = g[1];
                }
            }
            if (wait > 50) { part = 3; wait = 0; }
        } else if (part == 3 && wait > 2.5f && traffic_beside()) wait = 0;
        if (clock_ > 75 && left > 5) left = 5;
    }
#endif
}

/* large worn figures and letters */
static float stamp(char ch, float x, float y, float size, uint32_t c) {
    static const char set[] = "SABCDE012345678";
    static const uint16_t u[][3] = { { 0,62,0 }, { 67,139,0 }, { 139,203,0 }, { 203,269,0 }, { 269,332,0 }, { 332,390,0 }, { 0,56,1 }, { 56,97,1 }, { 97,154,1 }, { 154,209,1 }, { 209,269,1 }, { 269,325,1 }, { 325,381,1 }, { 381,437,1 }, { 437,493,1 }, { 0,56,2 } };
    const char *q = strchr(set, ch);
    int n = ch == '9' ? 15 : q && ch ? q - set : -1;
    if (n < 0) return x;
    float w = (u[n][1] - u[n][0]) * size, h = 62 * size, xy[8] = { x, y, x + w, y, x, y + h, x + w, y + h };
    piece(&page, 3, xy, u[n][0], u[n][2] * 64, u[n][1], u[n][2] * 64 + 62, c);
    return x + w;
}

static void result(void) {
    static const int least[] = { 5000, 3000, 2000, 1000, 500 };                         /* dollars for the classes S to D */
    char s[16]; float x = 112;
    sprite(&page, 0, 0, 0, 512, 480, WHITE); sprite(&page, 1, 512, 0, 128, 480, WHITE); sprite(&page, 2, 0, 0, 640, 128, WHITE);
    long c = clock_ >= 1.5f ? earned : earned / 1000 * (long)(clock_ * (1000 / 1.5f));
    snprintf(s, sizeof s, "%ld", c / 100);
    for (const char *q = s; *q; q++) x = stamp(*q, x, 208, .6f, 0xff101010);
    box(x + 3, 238, 6, 6, 0xff101010); x += 12;
    snprintf(s, sizeof s, "%02ld", c % 100);
    for (const char *q = s; *q; q++) x = stamp(*q, x, 208, .6f, 0xff101010);
    box(112, 254, 200, 3, 0xff707070);
    snprintf(s, sizeof s, "%d", served); x = 556;
    for (const char *q = s; *q; q++) x = stamp(*q, x, 36, .55f, WHITE);
    if (clock_ > .5f) sprite(&page, 4, 332, 196, 226, 128, WHITE);                      /* the licence */
    if (clock_ > 2.2f) {                                                                 /* and the class stamped on it */
        float z = clock_ < 2.4f ? 1 + (2.4f - clock_) * 6 : 1; int n = 0; while (n < 5 && earned < least[n] * 100) n++;
        if (earned < 100) sprite(&page, 5, 150 - 128 * (z - 1), 290 - 64 * (z - 1), 256 * z, 128 * z, WHITE);
        else stamp("SABCDE"[n], 200 - 40 * (z - 1), 284 - 40 * (z - 1), 1.9f * z, 0xffc01010);
    }
}

int main(void) {
    static const char *const modes[] = { "WEST COAST", "GLITTER OASIS", "SMALL APPLE", "CRAZY X", "REPLAY", "OPTIONS", "RECORDS", "EXIT" };
    static const char *const works[] = { "PLAY BY NORMAL RULES", "WORK FOR 3 MINUTES", "WORK FOR 5 MINUTES", "WORK FOR 10 MINUTES", "EXIT" };
    draw_init();
    sound_init(); moves_load(); fares_load(); lanes_load(); world_load(); things_load();                 /* what stays; the rest comes and goes above it */
    bank_load(&angel, "BANK60.CTM", 0);
    pack_load(&page, "LOGO.CTS");
    int step = 0, frames = 0, work = 0, worst = 0; uint64_t last = timer_us_gettime64(), told = last;
    go(LOGOS);
    for (;;) {
        uint64_t now = timer_us_gettime64();
        dt = fminf((now - last) * 1e-6f, .05f); last = now; clock_ += dt;
        pad(); sound_poll();
        sound_music(state == MODES || state == WORKS || state == CABBIE || state == RESULT_ ? 0 : state == PLAY || state == TIMEUP || state == OVER ? 1 : -1);
        const int yes = down & (CONT_A | CONT_START);
        static float chosen;                            /* since when the cabbie is chosen */
        if (yes && state > LOGOS && state < LOADING && !(state == CABBIE && chosen > 0)) sound_play(S_YES, NEWS, 128);
        uint32_t back = 0; const int was = state;
        switch (state) {
        case LOGOS: {
            static const float at[3][4] = { { 134, 160, 372, 126 }, { 134, 156, 360, 152 }, { 41, 150, 560, 94 } };
            float t = clock_ < .8f ? clock_ / .8f : clock_ > 3.4f ? (4.2f - clock_) / .8f : 1; if (t < 0) t = 0;
            if (step < 2) back = WHITE;
            sprite(&page, step, at[step][0], at[step][1], page.rec[step].uw * (step == 2 ? at[2][2] / 512 : 1), page.rec[step].uh, WHITE);
            box(0, 0, 640, 480, (uint32_t)((1 - t) * 255) << 24);
            if (clock_ > 4.2f || yes) { clock_ = 0; if (++step == 3) { pack_free(&page); pack_load(&page, "TITLE.CTS"); go(TITLE); } }
            break; }
        case TITLE:
            sprite(&page, 0, 0, 0, 640, 480, WHITE); sprite(&page, 1, 421, 314, 96, 48, WHITE);
            { const char *line = "DREAMCAST PORT BY PASCAL PAPARA"; write_(&page, 3, line, 320 - write_(&page, 3, line, 0, 0, 0) * .5f, 444, 0xff701000); }
            if (fmodf(clock_, 1) > .4f) {
                static const uint16_t x[][2] = { { 294,314 }, { 334,354 }, { 82,101 }, { 355,374 }, { 355,374 }, { 0,0 }, { 355,374 }, { 374,392 }, { 0,20 }, { 334,354 }, { 374,392 } };
                float at = 267;
                for (int i = 0; i < 11; i++) {
                    float w = (x[i][1] - x[i][0]) * .53f, xy[8] = { at, 383, at + w, 383, at, 402, at + w, 402 };
                    if (w > 0) piece(&page, 2, xy, x[i][0], 0, x[i][1], 28, WHITE);
                    at += w > 0 ? w : 6;
                }
            }
            if (yes || clock_ > 5.6f) { pack_free(&page); pack_load(&page, "MENU.CTS"); item = 1; go(MODES); }
            break;
        case MODES:
            menu(2, modes, 8, 1 << 1 | 1 << 7);
            if (yes) { if (item == 1) go(WORKS); else { pack_free(&page); pack_load(&page, "LOGO.CTS"); step = 0; go(LOGOS); } }
            break;
        case WORKS:
            menu(3, works, 5, 1 << 1 | 1 << 4);
            if (down & CONT_B || (yes && item == 4)) { item = 1; go(MODES); }
            else if (yes) { pack_free(&page); pack_load(&page, "DRIVER.CTS"); go(CABBIE); }
            break;
        case CABBIE: {
            back = WHITE;
            if (clock_ < .1f) chosen = 0;
            float in = clock_ < .3f ? (1 - clock_ / .3f) * 640 : 0;                                     /* the taxi comes from the right, the name last */
            if (in <= 0) sprite(&page, 4, 0, 18, 512, 128, WHITE);                               /* white around the name: below the taxi */
            for (int i = 0; i < 4; i++) sprite(&page, i, (i ? 0 : 64) + in, 64 + i * 128, 512, i == 3 ? 32 : 128, WHITE);
            sprite(&page, 5, 41, 119, 256, 64, WHITE);
            sprite(&page, 6, 397, 56, 64, 64, WHITE);
            for (int i = 0; i < 3; i++) sprite(&page, 7 + i, 446 + i * 47, 53 - i * 6, 64, 64, WHITE);
            box(12, 411, 526, 25, 0xc0000000); sprite(&page, 10, 18, 408, 512, 32, WHITE);
            under();
            {                                           /* the cabbie dances beside the taxi and is glad when chosen */
                static const float a[3] = { 0, 9, 30 }, b[3] = { 0, 9, 0 }, at[3] = { 10.4f, .3f, 0 };
                matrix_t w __attribute__((aligned(32))), f __attribute__((aligned(32)));
                int m = chosen > 0 ? M_CHOSEN : M_DANCE; float t = chosen > 0 ? chosen : fmodf(clock_, lasts(M_DANCE));
                look(a, b, 540); placed(w, at, M_PI); memcpy(f, w, sizeof f);
                f[1][0] = .1f; f[1][1] = 0; f[1][2] = .45f;                                             /* flat on the floor: the shadow */
                figure(&angel, 0, m, t, f, 0); figure(&angel, 0, m, t, w, 3.2f);
            }
            if (chosen > 0) { chosen += dt; if (chosen > lasts(M_CHOSEN) + .8f) { pack_free(&page); pack_load(&page, "LOAD.CTS"); go(LOADING); } }
            else if (down & CONT_B) { pack_free(&page); pack_load(&page, "MENU.CTS"); item = 1; go(WORKS); }
            else if (yes) chosen = dt;
            break; }
        case LOADING: {
            int n = (int)(clock_ * 15) % (page.count - 3);
            sprite(&page, 3 + n, 251, 181, 128, 128, WHITE);
            if (fmodf(clock_, 1.2f) > .4f) sprite(&page, 0, 261, 257, 128, 32, WHITE);
            sprite(&page, 1, 101, 100, 640, 20, WHITE); sprite(&page, 2, 100, 373, 640, 20, WHITE);
            if (clock_ > 3) {
                pack_free(&page);
                if (!city.file) city_load();
                pack_load(&hud, "HUD.CTS");
                world_start(start); left = 180; reverse = 0; shown_goal = -1; people_start(); traffic_start(); things_start(); last = timer_us_gettime64();
                frame(0); go(PLAY); continue;
            }
            break; }
        case PLAY: case TIMEUP:
            back = NIGHT;
            if (state == PLAY) {
                static float d_at = -9, r_at = -9, gas_at = -9, gas_was;
                if (clock_ < dt * 2) d_at = r_at = gas_at = -9;
                if (gas > .6f && gas_was <= .6f) gas_at = clock_;
                gas_was = gas;
                if (down & CONT_B) { reverse = 1; r_at = clock_; }
                if (down & CONT_A) {
                    if (reverse) {
                        if (clock_ - r_at < .4f && speed > 120 && fabsf(steer) > .35f) drift(steer);
                        if (gas > .5f) shift();
                        d_at = clock_;                  /* the dash wants the gear changed, not only pressed */
                    }
                    reverse = 0;
                }
                if (clock_ > INTRO && fabsf(d_at - gas_at) < DASH_WINDOW + dt && !reverse && (down & CONT_A || gas_at == clock_)) { dash(); sound_play(S_SKID, EFFECT, 128); d_at = -9; }
                if (down & (CONT_X | CONT_Y) && clock_ > INTRO && ride.state != BOARDS) hop();
                if (clock_ > INTRO && !(ride.state == LEAVES && (ride.rating || !ride.done))) left -= dt;       /* it stands still while guests get out */
                if (clock_ > 8.3f && clock_ < 8.95f) for (int i = 0; i < 4; i++) {        /* they drop in one after the other */
                    static const char here[] = "H\0E\0R\0E"; float q = fmaxf(0, .3f - (clock_ - 8.3f - i * .06f));
                    letters(&here[i * 2], 220 + i * 65, (i & 1 ? 285 : 196) - q * 900, 26, 0);
                } else if (clock_ > 8.95f && clock_ < 9.5f) { float q = fmaxf(0, 9.15f - clock_); letters("W", 280 - q * 900, 165, 26, 0); letters("E", 330 + q * 900, 310, 26, 0); }
                else if (clock_ > 9.5f && clock_ < 10.5f) { float q = clock_ < 9.7f ? 2 - (clock_ - 9.5f) * 5 : 1; letters("GO", 320 - 90 * q, 240, 62 * q, 180 * q); }
                static float before; if (clock_ < before) before = 0;
                if (before < 2.7f && clock_ >= 2.7f) sound_play(S_BOARD, NEWS, 128);
                if (before < 9.2f && clock_ >= 9.2f) sound_say(S_LETS);
                before = clock_;
                if (left <= 0) { left = 0; go(TIMEUP); fresh = 0; }
            } else {
                letters("TIME UP", 105, 240, 28, 73);
                gas = 0; brake = 1; if (clock_ > 4) {
                    sound_engine(0, 0, 0, 0); pvr_wait_ready(); pvr_wait_render_done(); forget(); pack_free(&hud); bank_free(&city); bank_free(&sky); bank_free(&cab);
                    bank_free(&people); traffic_free(); for (int i = 0; i < 4; i++) pack_free(&place_[i]);
                    pack_load(&page, "RESULT.CTS"); go(RESULT_); continue;
                }
            }
            if (ride.state == BOARDS || (ride.state == LEAVES && (ride.rating || !ride.done))) { gas = steer = 0; brake = 1; }
            {
                static int skids; int now_ = (drifting || (brake > .6f && speed > 120)) && !flying;
                if (now_ && !skids) sound_play(S_SKID, EFFECT, 128);
                skids = now_;
            }
            CLOCK(0);
            if (!STILL) drive(dt, steer, clock_ > INTRO || state == TIMEUP ? gas : 0, brake, reverse);
            CLOCK(1);
            if (state == PLAY) { traffic_step(dt); people_step(dt, left); }
            things_step(dt, clock_ > INTRO ? gas : 0, brake);
            CLOCK(2);
            sound_engine(clock_ > 6 || state == TIMEUP, dt, gas, speed);
            city_show(); board();
            if (left > 0 && (state != PLAY || clock_ > .2f)) { clock_show(left); sprite(&hud, 7, 84, 97, 128, 32, WHITE); }
            if (state == PLAY && ride.state == FREE && clock_ > INTRO + 6 && fmodf(clock_ - INTRO, 14) > 11.5f && fmodf(clock_, .5f) < .4f) sprite(&hud, 8, 210, 242, 256 * hud.rec[8].uw / 256.f, 32, WHITE);
            break;
        case OVER:
            { float s = fminf(1, .35f + clock_ * .16f); letters("GAME", 320 - 268 * s, 240, 28 * s, 73 * s); letters("OVER", 320 + 48 * s, 240, 28 * s, 73 * s); }
            if (clock_ > 5 || yes) {
                pvr_wait_ready(); pvr_wait_render_done(); bank_free(&things);
                pack_load(&page, "MENU.CTS"); item = 1; printf("CT3 tour complete\n"); go(MODES); continue;
            }
            break;
        case RESULT_:
            result();
            if (clock_ > 10 || (yes && clock_ > 3)) { pack_free(&page); go(OVER); }
        }
        if (state != was && state != TIMEUP) { forget(); continue; }
        frame(back);
        int took = (int)(timer_us_gettime64() - now);
        work += took; frames++; if (took > worst) worst = took;
        if (now - told > 2000000) {
            printf("CT3 at %d %d %d: %d frames in %d ms, %d us (most %d), %d corners, %d batches, %d left out, %d km/h, %d bumps, %d knocked, sight %d m\n", (int)pos[0], (int)pos[1], (int)pos[2],
                   frames, (int)((now - told) / 1000), work / frames, worst, corners, shown, lost, (int)(speed * .36f), bumps, knocked, (int)(range / 10));
#ifdef TOUR
            printf("CT3 us: drive %d, others %d, show and find %d, wait %d, near %d, city %d, end %d\n", spent[1] / frames, spent[2] / frames, spent[3] / frames, spent[4] / frames, spent[5] / frames, spent[6] / frames, spent[7] / frames);
            memset(spent, 0, sizeof spent);
#endif
            told = now; frames = work = worst = 0;
        }
    }
}
