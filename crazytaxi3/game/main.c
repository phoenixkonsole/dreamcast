/* The way through the demo: logos, title, menus, cabbie, loading, three minutes of work, time up.
   Everything to be seen comes from the files of tools/convert.py; places and times were measured on the screen of the demo.
   Stick: steer; R: gas; L: brake; A: gear D; B: gear R; Start. In the menus: up, down, A and B. TOUR: goes by itself, for tests.
   (c) 2026 Pascal Papara, GPL v3 */
#include <dc/fmath.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

KOS_INIT_FLAGS(INIT_DEFAULT);
#define WHITE 0xffffffff
#define NIGHT 0x060b1c
#define ASKEW .105f                                     /* the board with the money */
enum { LOGOS, TITLE, MODES, WORKS, CABBIE, LOADING, PLAY, TIMEUP, OVER };
enum { SHADOW = 10, BODY, SIGN = 15, GEAR = 16, GEAR_D, GEAR_R, GEAR_RIM, EARNED = 26, EARNED_RIM };            /* models of bank 80 and 00 */

static Bank city, sky, cab, things; static Pack page, hud;
static float start[6], from[3], left, clock_, dt; static int state, item, reverse, fresh, moved; static double earned;
static uint32_t held, down; static float steer, gas, brake;

/* ------------------------------------------------------------------ writing */
typedef struct { const char *set; uint8_t y, h; const uint16_t *x; } Row;
static const uint16_t row0[] = { 0,18, 18,36, 36,53, 52,69, 69,86, 85,100, 99,118, 117,135, 135,143, 142,158, 157,176, 175,191, 190,211, 210,228, 227,246 };
static const uint16_t row1[] = { 1,17, 16,35, 34,52, 51,67, 66,84, 83,102, 101,120, 119,143, 142,162, 161,180, 179,197 };
static const uint16_t row2[] = { 64,79, 79,91, 90,105, 105,120, 121,136, 135,150, 149,164, 163,178, 177,192, 191,206 };
static const Row wide[] = { { "ABCDEFGHIJKLMNO", 0, 19, row0 }, { "PQRSTUVWXYZ", 20, 19, row1 }, { "0123456789", 60, 19, row2 } };

static float write_(const Pack *p, int n, const char *s, float x, float y, uint32_t c) {       /* c 0: only measure */
    for (; *s; s++) {
        if (*s == ' ') { x += 9; continue; }
        for (int i = 0; i < 3; i++) {
            const char *q = strchr(wide[i].set, *s);
            if (!q) continue;
            const uint16_t *u = &wide[i].x[(q - wide[i].set) * 2];
            float w = u[1] - u[0], xy[8] = { x, y, x + w, y, x, y + wide[i].h, x + w, y + wide[i].h };
            if (c) piece(p, n, xy, u[0], wide[i].y, u[1], wide[i].y + wide[i].h, c);
            x += w - 1;
        }
    }
    return x;
}

static void center(const char *s, float y, uint32_t c) { write_(&page, 4, s, 320 - write_(&page, 4, s, 0, 0, 0) * .5f, y, c); }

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

static void clock_show(float t) {
    int c = (int)(t * 100), m = c / 6000, s = c / 100 % 60, hot = t < 10;
    if (hot && fmodf(t, .5f) < .12f) return;
    float x = m ? 63 : 68, y = 32;
    if (m) { digit(1, m, x, y, 1, hot); digit(1, 10, x + 39, y - 1, 1, hot); x += 51; }
    digit(1, s / 10, x, y, 1, hot); digit(1, s % 10, x + 40, y, 1, hot); digit(1, 11, x + 80, y - 1, 1, hot);
    digit(0, c / 10 % 10, x + 85, y + 30, .8f, hot); digit(0, c % 10, x + 109, y + 29, .8f, hot);
}

/* drums with figures on the board, which hangs a little askew */
static void drums(double money) {
    long c = (long)(money * 100 + .5);
    char s[12]; snprintf(s, sizeof s, "%8ld", c < 0 ? 0 : c);
    const float roll = ASKEW;
    static const float place_[8] = { -31, -18, -5, 13, 26, 39, 59, 72 };                 /* pixels from the middle of the board */
    for (int i = 0; i < 8; i++) {
        int n = s[i] == ' ' ? (i > 4 ? 0 : -1) : s[i] - '0';
        float xy[8], cx = 476 + 15 + place_[i] * .98f, cy = 63 - (15 + place_[i]) * roll - 1;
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
        if (*s != ' ' && q) add_screen(&things, q - set, x, y, size, 0, -.12f, .12f);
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

static void city_show(void) {
    matrix_t m __attribute__((aligned(32)));
    stand(m);
    float s = fsin(yaw), c = fcos(yaw), want[3] = { pos[0] - s * 58.4f, pos[1] + 17.2f, pos[2] - c * 58.4f };
    for (int i = 0; i < 3; i++) from[i] = fresh ? want[i] : from[i] + (want[i] - from[i]) * fminf(1, dt * (i == 1 ? 7 : 11));
    float low = ground(from[0], from[2], from[1] + 40, NULL) + 6;
    if (from[1] < low) from[1] = low;
    float to[3] = { from[0] + s * 100, from[1] - 11.8f + (pos[1] + 17.2f - from[1]), from[2] + c * 100 };
    look(from, to, 540);
    add_sky(&sky, 70);
    add_model(&cab, SHADOW, m, 1);
    add_lamps();
    add_model(&cab, BODY, m, 1);
    add_model(&cab, SIGN, m, 1);
    add_model(&cab, brake > .1f || fabsf(speed) < 3 ? 7 : 6, m, 1);
    for (int w = 0; w < 4; w++) {
        matrix_t q __attribute__((aligned(32)));
        float x = w & 1 ? -8.7f : 8.7f, z = w & 2 ? -16 : 16, a = w & 2 ? 0 : -turn * .4f;
        static float spin; if (!w) spin = fmodf(spin + speed / 3.7f * dt, 6.2831853f);
        memcpy(q, m, sizeof q);
        for (int i = 0; i < 3; i++) q[3][i] = m[3][i] + m[0][i] * x + m[1][i] * 3.6f + m[2][i] * z;
        mat_load(&q); mat_rotate_y(a); mat_rotate_x(spin); mat_store(&q);
        add_model(&cab, w & 1, q, 1);
    }
    add_city(&city);
    fresh = 0;
}

static void board(void) {
    add_screen(&things, EARNED, 476, 63, 17.2f, ASKEW, 0, 0); add_screen(&things, EARNED_RIM, 476, 63, 17.2f, ASKEW, 0, 0);
    add_screen(&things, GEAR, 561, 389, 17.2f, 0, 0, 0); add_screen(&things, reverse ? GEAR_R : GEAR_D, 561, 389, 17.2f, 0, 0, 0);
    add_screen(&things, GEAR_RIM, 561, 389, 17.2f, 0, 0, 0);
    drums(earned);
}

static void city_load(void) {
    uint32_t size; float *p = load("START.CTG", &size);
    if (size != sizeof start) stop("not a start:", "START.CTG");
    memcpy(start, p, size); free(p);
    bank_load(&city, "BANK11.CTM", 1); bank_load(&sky, "BANK21.CTM", 0); bank_load(&cab, "BANK80.CTM", 0); bank_load(&things, "BANK00.CTM", 0);
    world_load();
    printf("CT3 loaded; %d KB used, %d KB of video memory free\n", (int)(mallinfo().uordblks >> 10), (int)(pvr_mem_available() >> 10));
}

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
    if (TOUR == 2 && state < PLAY) { clock_ = 9; if (state == LOGOS) down = CONT_A; }
    if (TOUR != 2 || state >= PLAY) down = held = 0;
    steer = gas = brake = 0;
    if ((state == TITLE || state == MODES || state == WORKS || state == CABBIE) && clock_ > 3) down = state == TITLE ? CONT_START : CONT_A;
    if (state == PLAY) { gas = clock_ > 4 && left > 20; steer = clock_ > 9 && clock_ < 9.6f ? -.5f : 0; if (clock_ > 11 && left > 14) left = 14; }
#endif
}

int main(void) {
    static const char *const modes[] = { "WEST COAST", "GLITTER OASIS", "SMALL APPLE", "CRAZY X", "REPLAY", "OPTIONS", "RECORDS", "EXIT" };
    static const char *const works[] = { "PLAY BY NORMAL RULES", "WORK FOR 3 MINUTES", "WORK FOR 5 MINUTES", "WORK FOR 10 MINUTES", "EXIT" };
    draw_init();
    pack_load(&page, "LOGO.CTS");
    int step = 0, frames = 0, work = 0, worst = 0; uint64_t last = timer_us_gettime64(), told = last;
    go(LOGOS);
    for (;;) {
        uint64_t now = timer_us_gettime64();
        dt = fminf((now - last) * 1e-6f, .05f); last = now; clock_ += dt;
        pad();
        const int yes = down & (CONT_A | CONT_START);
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
            float in = clock_ < .3f ? (1 - clock_ / .3f) * 640 : 0;
            sprite(&page, 4, -in, 18, 512, 128, WHITE);
            for (int i = 0; i < 4; i++) sprite(&page, i, (i ? 0 : 64) - in, 64 + i * 128, 512, i == 3 ? 32 : 128, WHITE);
            sprite(&page, 5, 41 - in, 119, 256, 64, WHITE);
            sprite(&page, 6, 397, 56, 64, 64, WHITE);
            for (int i = 0; i < 3; i++) sprite(&page, 7 + i, 446 + i * 47, 53 - i * 6, 64, 64, WHITE);
            box(12, 411, 526, 25, 0xc0000000); sprite(&page, 10, 18, 408, 512, 32, WHITE);
            if (down & CONT_B) { pack_free(&page); pack_load(&page, "MENU.CTS"); item = 1; go(WORKS); }
            else if (yes) { pack_free(&page); pack_load(&page, "LOAD.CTS"); go(LOADING); }
            break; }
        case LOADING: {
            int n = (int)(clock_ * 15) % (page.count - 3);
            sprite(&page, 3 + n, 251, 181, 128, 128, WHITE);
            if (fmodf(clock_, 1.2f) > .4f) sprite(&page, 0, 261, 257, 128, 32, WHITE);
            sprite(&page, 1, 101, 100, 640, 20, WHITE); sprite(&page, 2, 100, 373, 640, 20, WHITE);
            if (clock_ > 3) {
                pvr_wait_ready(); pvr_wait_render_done(); pack_free(&page);
                if (!city.file) city_load();
                pack_load(&hud, "HUD.CTS");
                world_start(start); left = 180; earned = 0; reverse = moved = 0; last = timer_us_gettime64();
                frame(0); go(PLAY); continue;
            }
            break; }
        case PLAY: case TIMEUP:
            back = NIGHT;
            if (state == PLAY) {
                if (down & CONT_A) reverse = 0;
                if (down & CONT_B) reverse = 1;
                if (clock_ > 3) left -= dt;
                if (clock_ < 1.4f) letters("HERE", 210, 240, 28, 73);
                else if (clock_ < 3) letters("WE GO!", 140, 240, 28, 73);
                if (left <= 0) { left = 0; go(TIMEUP); fresh = 0; }
            } else {
                letters("TIME UP", 105, 240, 28, 73);
                gas = 0; brake = 1; if (clock_ > 4) { go(OVER); break; }
            }
            drive(dt, steer, clock_ > 3 || state == TIMEUP ? gas : 0, brake, reverse);
            city_show(); board();
            if (left > 0) { clock_show(left); sprite(&hud, 7, 84, 97, 128, 32, WHITE); }
            if (state == PLAY && clock_ > 14 && fmodf(clock_, 12) < 2 && fmodf(clock_, .5f) < .4f) sprite(&hud, 8, 210, 242, 256 * hud.rec[8].uw / 256.f, 32, WHITE);
            break;
        case OVER:
            letters("GAME", 52, 240, 28, 73); letters("OVER", 368, 240, 28, 73);
            if (clock_ > 5 || yes) {
                pvr_wait_ready(); pvr_wait_render_done(); pack_free(&hud); bank_free(&city); bank_free(&sky); bank_free(&cab); bank_free(&things);
                pack_load(&page, "MENU.CTS"); item = 1; printf("CT3 tour complete\n"); go(MODES); continue;
            }
        }
        if (state != was && state != TIMEUP) { forget(); continue; }
        frame(back);
        int took = (int)(timer_us_gettime64() - now);
        work += took; frames++; if (took > worst) worst = took;
        if (now - told > 2000000) {
            printf("CT3 at %d %d %d: %d frames in %d ms, %d us (most %d), %d corners, %d batches, %d left out, %d km/h, %d bumps, sight %d m\n", (int)pos[0], (int)pos[1], (int)pos[2],
                   frames, (int)((now - told) / 1000), work / frames, worst, corners, shown, lost, (int)(speed * .36f), bumps, (int)(range / 10));
            told = now; frames = work = worst = 0;
        }
    }
}
