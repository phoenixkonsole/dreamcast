// The program on the Dreamcast.
//
//   stick        look              Y A X B    forwards, back, left, right
//   R            fire              L          crouch (sniper: telescope)
//   d-pad up     jump              d-pad down reload
//   d-pad left   refill at home    d-pad right next weapon
//   START        purchase terminal, menu
// In a vehicle: Y A X B drive, stick aims, R fires, L the second weapon, d-pad left gets in and out.
//
// A disc with tour.txt plays for itself (tools/tour.sh).
// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_sound.h"
#include "ren_view.h"
#define Vec KosVec
#include <kos.h>
#undef Vec
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

KOS_INIT_FLAGS(INIT_DEFAULT);

namespace {
bool picture(const char *path) {
    FILE *f = openLarge(path);
    if (!f) return false;
    bool good = true;
    static uint16_t line[640 * 16];
    for (int y = 0; y < 480 && good; y += 16) {
        good = fread(line, 1, sizeof(line), f) == sizeof(line);
        memcpy(vram_s + y * 640, line, sizeof(line));
    }
    fclose(f);
    return good;
}

void loaded(int percent) {
    for (int y = 456; y < 466; ++y)
        for (int x = 0; x < 260; ++x) vram_s[y * 640 + 190 + x] = y < 458 || y > 463 || x < 2 || x > 257 ? 0x4208 : (x - 2) * 100 < percent * 256 ? 0xfd80 : 0;
}

[[noreturn]] void stop(const char *why) {
    printf("[ren] Error: %s\n", why);
    vid_set_mode(DM_640x480, PM_RGB565);
    vid_clear(40, 0, 0);
    bfont_draw_str(vram_s + 640 * 200 + 40, 640, true, why);
    bfont_draw_str(vram_s + 640 * 230 + 40, 640, true, "Disc without data? See renegade/README.md");
    for (;;) thd_sleep(1000);
}

// Any socket will do: the controller that was touched last is the player's.
cont_state_t *controller() {
    static int port = -1, unit;
    cont_state_t *first = nullptr, *last = nullptr;
    maple_device_t *device;
    for (int i = 0; (device = maple_enum_type(i, MAPLE_FUNC_CONTROLLER)); ++i) {
        cont_state_t *s = static_cast<cont_state_t *>(maple_dev_status(device));
        if (!s) continue;
        if (!first) first = s;
        const bool own = device->port == port && device->unit == unit;
        if (own) last = s;
        if (s->buttons || s->ltrig > 64 || s->rtrig > 64 || abs(s->joyx) > 48 || abs(s->joyy) > 48) {
            if (own) return s;
            if (!last || !(last->buttons || last->ltrig > 64 || last->rtrig > 64 || abs(last->joyx) > 48 || abs(last->joyy) > 48)) {
                port = device->port;
                unit = device->unit;
                last = s;
            }
        }
    }
    return last ? last : first;
}

uint32_t stale;                             // still held from a menu: does nothing in the match until let go

unsigned pressed() {
    static uint32_t before;
    cont_state_t *s = controller();
    uint32_t now = s ? s->buttons : 0;
    if (s && s->joyy < -64) now |= CONT_DPAD_UP;            // the stick moves through the menus, too
    if (s && s->joyy > 64) now |= CONT_DPAD_DOWN;
    if (s && s->joyx < -64) now |= CONT_DPAD_LEFT;
    if (s && s->joyx > 64) now |= CONT_DPAD_RIGHT;
    const uint32_t fresh = now & ~before;
    before = now;
    static const struct { uint32_t from; unsigned to; } keys[] = {{CONT_START, KEY_START}, {CONT_DPAD_UP, KEY_UP}, {CONT_DPAD_DOWN, KEY_DOWN},
        {CONT_DPAD_LEFT, KEY_LEFT}, {CONT_DPAD_RIGHT, KEY_RIGHT}, {CONT_A, KEY_YES}, {CONT_B, KEY_NO}};
    unsigned out = 0;
    for (auto &k : keys) if (fresh & k.from) out |= k.to;
    return out;
}

float stick(int v) {
    float a = fabsf(float(v)) - 12;
    if (a <= 0) return 0;
    a /= 116;
    return (v < 0 ? -1 : 1) * a * (.4f + .6f * a);          // fine in the middle
}

void pad(Input &in, float dt) {
    static bool nextBefore, useBefore;
    cont_state_t *s = controller();
    float yaw = in.yaw, pitch = in.pitch;
    in = {0, 0, yaw, pitch, false, false, false, false, false, false};
    if (!s) return;
    stale &= s->buttons;
    auto held = [&](uint32_t b) { return (s->buttons & ~stale & b) != 0; };
    const Actor &a = match.actors[0];
    float speed = options.speed * .2f * (a.ride < 0 && a.weapons[a.hand] == SNIPER && s->ltrig > 64 ? .3f : 1);
    in.yaw = turned(yaw - stick(s->joyx) * 2.9f * speed * dt);
    in.pitch = clamp(pitch + stick(s->joyy) * (options.inverted ? 1.8f : -1.8f) * speed * dt, -1.4f, 1.4f);
    in.forward = float(held(CONT_Y)) - float(held(CONT_A));
    in.side = float(held(CONT_B)) - float(held(CONT_X));
    in.fire = s->rtrig > 64;
    in.crouch = s->ltrig > 64;
    in.jump = held(CONT_DPAD_UP);
    in.reload = held(CONT_DPAD_DOWN);
    in.use = held(CONT_DPAD_LEFT) && !useBefore;
    useBefore = held(CONT_DPAD_LEFT);
    in.next = held(CONT_DPAD_RIGHT) && !nextBefore;
    nextBefore = held(CONT_DPAD_RIGHT);
}

unsigned long freeMemory() {
    struct mallinfo m = mallinfo();
    return (unsigned long)(0x8d000000 - reinterpret_cast<uintptr_t>(sbrk(0))) + m.fordblks;
}

// tour.txt: "ride n" buys and boards vehicle n, "beside n" stands next to it, "terminal", "team n", "harvester team degrees",
// "music n" sets its loudness, "fight" and "skip seconds" go on without pictures,
// "at x y z yaw pitch" shows a place, "play seconds" lets a bot play for the player, "menu", "buy"
struct Tour { FILE *file; float left; bool camera, bot; int hold; Camera view; int menu; } tour;

bool tourNext() {
    char line[96];
    while (fgets(line, sizeof(line), tour.file)) {
        float x, y, z, yaw, pitch;
        if (sscanf(line, "at %f %f %f %f %f", &x, &y, &z, &yaw, &pitch) == 5) {
            tour.view = {{x, y, z}, yaw * kPi / 180, pitch * kPi / 180, 0, 75 * kPi / 180};
            tour.camera = true;
            tour.hold = 8;
            return true;
        }
        if (sscanf(line, "look %f %f", &x, &y) == 2) {      // at soldier x, from the direction y
            const Actor &a = match.actors[int(x)];
            float to = (a.ride >= 0 ? match.rides[a.ride].hull.yaw : a.yaw) + y * kPi / 180, far = a.ride >= 0 ? 8.5f : 2.4f;
            const Vec at = a.ride >= 0 ? match.rides[a.ride].hull.at + Vec{0, 0, 3.2f} : a.body.at + Vec{0, 0, 1.3f};
            tour.view = {at + Vec{cosf(to) * far, sinf(to) * far, 0}, turned(to + kPi), a.ride >= 0 ? -.27f : -.1f, 0, 60 * kPi / 180};
            tour.camera = true;
            tour.hold = 8;
            return true;
        }
        if (sscanf(line, "skip %f", &x) == 1) {             // seconds of the match without pictures
            match.actors[0].bot = tour.file != nullptr;     // afterwards the pad
            for (int i = 0; i < int(x * 30); ++i) { Input none = {}; gameTick(none, 1 / 30.f); match.eventCount = 0; }
        }
        if (!strncmp(line, "fight", 5)) {                   // on until the player shoots, at most two minutes
            match.actors[0].bot = tour.file != nullptr;     // afterwards the pad
            for (int i = 0; i < 3600; ++i) {
                Input none = {};
                gameTick(none, 1 / 30.f);
                match.eventCount = 0;
                if (match.actors[0].dead <= 0 && match.actors[0].sinceFire < .05f) break;
            }
        }
        if (sscanf(line, "harvester %f %f", &x, &y) == 2) {  // of team x, from the direction y
            for (const Ride &r : match.rides) {
                if (!r.used || r.kind != GDI_HARVESTER + int(x)) continue;
                float to = r.hull.yaw + y * kPi / 180;
                tour.view = {r.hull.at + Vec{cosf(to) * 10, sinf(to) * 10, 4}, turned(to + kPi), -.27f, 0, 60 * kPi / 180};
                tour.camera = true;
                tour.hold = 8;
                return true;
            }
        }
        if (sscanf(line, "ride %f", &x) == 1) {             // buys a vehicle and waits for it
            Actor &a = match.actors[0];
            a.bot = true;
            a.dead = 0;
            if (a.ride >= 0) rideLeave(a);
            a.body.at = placeAt(placeOf(game.buildings[a.team == GDI ? 4 : 9].console));
            a.credits += 2000;
            match.factories[a.team].kind = -1;
            rideBuy(a, int(x) + (a.team == GDI ? HUMVEE : BUGGY));
            for (int i = 0; i < 1200 && (a.ride < 0 || match.rides[a.ride].leaving > 0); ++i) { Input none = {}; gameTick(none, 1 / 30.f); match.eventCount = 0; }
        }
        if (!strncmp(line, "along", 5)) {                   // into a carrier that waits for soldiers
            Actor &a = match.actors[0];
            a.bot = true;
            for (int i = 0; i < 18000 && !a.guest; ++i) {
                Input none = {};
                gameTick(none, 1 / 30.f);
                match.eventCount = 0;
                if (a.dead > 0 || a.ride >= 0) continue;
                for (int k = 0; k < kRides && !a.guest; ++k) if (rideWaits(match.rides[k]) && match.rides[k].team == a.team) rideEnter(a, k);
            }
        }
        if (sscanf(line, "play %f", &x) == 1) { tour.camera = false; tour.left = x; tour.hold = 0; return true; }
        if (!strncmp(line, "menu", 4) || !strncmp(line, "buy", 3)) { tour.menu = line[0] == 'm' ? 1 : 2; tour.camera = false; tour.hold = 6; return true; }
        if (sscanf(line, "team %f", &x) == 1) { options.team = int(x); gameStart(options.team, options.soldiers, options.skill, options.minutes); viewStart(); }
        if (sscanf(line, "music %f", &x) == 1) options.music = int(x);
        if (!strncmp(line, "terminal", 8)) {               // in front of the factory's terminal with enough for everything
            Actor &a = match.actors[0];
            a.body.at = placeAt(placeOf(game.buildings[a.team == GDI ? 4 : 9].console));
            a.credits += 5000;
        }
        if (sscanf(line, "beside %f", &x) == 1) {           // next to a new vehicle
            Actor &a = match.actors[0];
            rideBuy(a, int(x) + (a.team == GDI ? HUMVEE : BUGGY));
            const Ride *r = nullptr;
            for (int i = 0; i < 1200 && !r; ++i) {
                Input none = {};
                a.bot = false;
                gameTick(none, 1 / 30.f);
                match.eventCount = 0;
                for (const Ride &o : match.rides) if (o.used && o.team == a.team && o.driver < 0 && !o.harvester() && o.leaving <= 0) r = &o;
            }
            if (r) a.body.at = r->hull.at + Vec{-sinf(r->hull.yaw), cosf(r->hull.yaw), 0} * (r->hull.wide + 1) + Vec{0, 0, .5f};
        }
        if (sscanf(line, "soldier %f", &x) == 1) { Actor &a = match.actors[0]; a.credits += 1000; a.wanted = int(x) + (a.team == GDI ? 0 : 7); gameBuy(a, a.wanted); }
    }
    return false;
}

struct Timing { uint32_t frames, game, view, slowest; uint64_t since; } timing;

void measured(uint64_t a, uint64_t b, uint64_t c) {
    timing.game += b - a;
    timing.view += c - b - drawStats.waited;
    uint32_t all = c - a - drawStats.waited;
    if (all > timing.slowest) timing.slowest = all;
    if (++timing.frames < 300) return;
    const Vec &p = match.actors[0].body.at;
    printf("[ren] 300 frames in %lu ms (game %lu, picture %lu, slowest %lu us), %d surfaces, %d models, %d corners, %d dropped, at %d %d %d, %lu bytes free\n",
           (unsigned long)((c - timing.since) / 1000), (unsigned long)(timing.game / 300), (unsigned long)(timing.view / 300), (unsigned long)timing.slowest,
           drawStats.surfaces, drawStats.models, drawStats.corners, drawStats.dropped, int(p.x), int(p.y), int(p.z), freeMemory());
    timing = {0, 0, 0, 0, c};
}

void playMatch() {
    if (!tour.file) randomStart(unsigned(timer_us_gettime64()));        // no two matches are alike
    gameStart(options.team, options.soldiers, options.skill, options.minutes);
    viewStart();
    Input in = {};
    in.yaw = match.actors[0].yaw;
    uint64_t before = timer_us_gettime64();
    timing = {0, 0, 0, 0, before};
    float health = 0;
    int rode = -1;
    bool menu = false;
    stale = ~0u;
    for (;;) {
        uint64_t now = timer_us_gettime64();
        float dt = clamp((now - before) * 1e-6f, .001f, .1f);
        before = now;
        unsigned keys = pressed();
        bool still = false;
        if (tour.file) {
            keys = 0;
            if (tour.hold > 0 && --tour.hold == 0) {
                printf("[ren] place\n");
                thd_sleep(700);
                before = timer_us_gettime64();
                tour.left = 0;
                tour.menu = 0;
            }
            if (tour.hold == 0 && (tour.left -= dt) <= 0) {
                if (!tour.camera && !tour.menu && tour.bot) { printf("[ren] place\n"); thd_sleep(700); before = timer_us_gettime64(); }
                if (!tourNext()) { printf("[ren] tour complete\n"); fclose(tour.file); tour.file = nullptr; }
                tour.bot = !tour.camera && !tour.menu;
                now = before = timer_us_gettime64();
            }
            match.actors[0].bot = tour.file != nullptr;     // afterwards the pad
            still = tour.camera || tour.menu;
        } else if (menu || match.winner >= 0) {
            still = menu;
            stale = ~0u;
            if (!menu && match.over > 2 && keys & (KEY_START | KEY_YES)) break;
            float yaw = in.yaw, pitch = in.pitch;
            in = {0, 0, yaw, pitch, false, false, false, false, false, false};
        } else {
            if (keys & KEY_START) { menu = true; keys = 0; }
            pad(in, dt);
        }
        if (!still) {                       // steps of at most 1/30 s
            int steps = 1 + int(dt / .034f);
            for (int i = 0; i < steps; ++i) { gameTick(in, dt / steps); in.next = in.jump = in.use = false; }
        }
        const Actor &a = match.actors[0];
        if (a.bot) { in.yaw = a.yaw; in.pitch = a.pitch; }
        else if (health <= 0 && a.health > 0) { in.yaw = a.yaw; in.pitch = 0; }     // a new start
        else if (a.ride != rode) { in.yaw = a.yaw; in.pitch = a.pitch; }            // got in or out
        rode = a.ride;
        health = a.dead > 0 ? 0 : a.health;
        viewEvents();
        uint64_t middle = timer_us_gettime64();
        viewFrame(in, dt, still, tour.file && tour.camera ? &tour.view : nullptr);
        if (tour.menu == 1) menuMain(0);
        else if (tour.menu == 2) menuMatch(0);
        else if (menu) {
            int what = menuMatch(keys);
            if (what != MENU_STAY) menu = false;
            if (what == MENU_END) { drawEnd(match.time); break; }
        }
        drawEnd(match.time);
        soundFrame(dt, false, options.music);
        measured(now, middle, timer_us_gettime64());
        if (match.winner >= 0 && match.over > 8) break;
    }
    soundLoop(-1, 0);
    for (int i = 0; i < 4; ++i) soundEngine(i, -1, 0, {}, 0, 1);
}
}

int main() {
    uint64_t begin = timer_ms_gettime64();
    vid_set_mode(DM_640x480, PM_RGB565);
    picture("/cd/title.565");
    loaded(5);
    if (const char *bad = dataLoad("/cd")) stop(bad);
    loaded(45);
    if (!drawInit("/cd", [] { picture("/cd/title.565"); loaded(50); })) stop("the textures do not fit");
    if (!soundInit("/cd")) printf("[ren] no sound\n");
    printf("[ren] loaded in %lu ms, %lu bytes free\n", (unsigned long)(timer_ms_gettime64() - begin), freeMemory());
    tour.file = fopen("/cd/tour.txt", "r");
    for (;;) {
        float time = 0;
        while (!tour.file) {
            menuBackground(time += 1 / 60.f);
            bool go = menuMain(pressed());
            drawEnd(time);
            soundFrame(1 / 60.f, true, options.music);
            if (go) break;
        }
        playMatch();
    }
}
