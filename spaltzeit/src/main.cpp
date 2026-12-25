// SPALTZEIT, Kapitel 1. Start, Eingabe, Ton und Zeitmessung.
#include <cstdio>
#include <cstring>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/sound.h>
#include <kos.h>

#include "assets.h"
#include "render.h"
#ifdef PILOT
#include "../tests/pilot.h"
#endif

const uint8_t *asset(const char *name, size_t &size) {
    char path[48];
    snprintf(path, sizeof path, "/rd/%s", name);
    file_t f = fs_open(path, O_RDONLY);
    if (f == FILEHND_INVALID) return nullptr;
    size = fs_total(f);
    const uint8_t *d = static_cast<const uint8_t *>(fs_mmap(f));
    fs_close(f);
    return d;
}

namespace {
Game game;
sfxhnd_t sfx[SOUNDS], ambient, hum;
int ambientChannel = -1, humChannel = -1;

void initSound() {
    static const char *const names[SOUNDS] = {"shot", "screech", "bark", "roar", "call", "step", "stomp", "reload", "hurt", "whistle"};
    snd_stream_init();
    char path[32];
    for (int k = 0; k < SOUNDS; ++k) {
        snprintf(path, sizeof path, "/rd/%s.wav", names[k]);
        if ((sfx[k] = snd_sfx_load(path)) == SFXHND_INVALID) printf("[spaltzeit] Ton fehlt: %s\n", path);
    }
    ambient = snd_sfx_load("/rd/ambient.wav");
    hum = snd_sfx_load("/rd/rift.wav");
}

void loopSound(int &channel, sfxhnd_t h, int volume) {
    if (h == SFXHND_INVALID) return;
    if (channel < 0) {
        if ((channel = snd_sfx_chn_alloc()) < 0) return;
        sfx_play_data_t d{};
        d.chn = channel;
        d.idx = h;
        d.vol = volume;
        d.pan = 128;
        d.loop = 1;
        snd_sfx_play_ex(&d);
    }
}

void playSounds() {
    loopSound(ambientChannel, ambient, 105);
    float near = flat(game.me.pos, story::RIFT);
    if (game.goal == story::REACH_RIFT && near < 60) loopSound(humChannel, hum, 150);
    else if (humChannel >= 0) { snd_sfx_stop(humChannel); snd_sfx_chn_free(humChannel); humChannel = -1; }
    for (int k = 0; k < game.heardCount; ++k) {
        const Heard &h = game.heard[k];
        float volume = h.loud, pan = 128;
        if (h.world) {
            Vec to = h.at - game.me.pos;
            float d = sqrtf(to.x * to.x + to.y * to.y);
            volume *= clamp(1.15f - d / (h.sound == ROAR || h.sound == CALL ? 230.f : 75.f), 0, 1);
            if (d > 1) pan += 105 * (to.x * sinf(game.me.yaw) - to.y * cosf(game.me.yaw)) / d;
        }
        if (volume > .02f && sfx[h.sound] != SFXHND_INVALID) snd_sfx_play(sfx[h.sound], int(volume * 250), int(pan));
    }
}

float axis(int v) {                     // Totzone, dann weich ansteigend
    float a = fabsf(v / 128.f);
    if (a < .12f) return 0;
    a = (a - .12f) / .88f;
    a = a * a * .7f + a * .3f;
    return v < 0 ? -a : a;
}

Input readInput() {
    static uint32_t before;
    static bool crouch, run;
    Input in;
    maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    const cont_state_t *s = pad ? static_cast<const cont_state_t *>(maple_dev_status(pad)) : nullptr;
    if (!s) return in;
    uint32_t pressed = s->buttons & ~before;
    before = s->buttons;
    in.turn = axis(s->joyx);
    in.look = -axis(s->joyy);
    in.forward = float(!!(s->buttons & CONT_Y)) - !!(s->buttons & CONT_A);
    in.side = float(!!(s->buttons & CONT_B)) - !!(s->buttons & CONT_X);
    in.fire = s->rtrig > 90;
    in.aim = s->ltrig > 90;
    if (pressed & CONT_DPAD_DOWN) crouch = !crouch;
    if (pressed & CONT_DPAD_LEFT) run = !run;
    if (in.forward <= 0) run = false;
    if (pressed & CONT_DPAD_UP) { in.jump = !crouch; crouch = false; }
    in.reload = pressed & CONT_DPAD_RIGHT;
    in.crouch = crouch;
    in.run = run;
    in.use = pressed & CONT_START;
    if (game.screen == Game::PLAY && in.use) game.paused = !game.paused;
    return in;
}

#ifdef TOUR
// Feste Ansichten für Bildschirmfotos und Messungen, ohne Controller
struct Stop { const char *name; Game::Screen screen; story::Goal goal; Vec at; float yaw, pitch; };
const Stop STOPS[] = {
    {"titel", Game::TITLE, story::WAKE, story::START, 0, 0},
    {"wrack", Game::PLAY, story::GET_RIFLE, {212, 141}, .75f, -.02f},
    {"strand", Game::PLAY, story::FIND_OPERATOR, {238, 134}, 3.5f, -.02f},
    {"dschungel", Game::PLAY, story::FIND_OPERATOR, {200, 194}, 2.5f, 0},
    {"rudel", Game::PLAY, story::DEFEND, {164, 226}, 1.0f, -.05f},
    {"see", Game::PLAY, story::CLIMB, {262, 246}, .75f, .10f},
    {"anhoehe", Game::PLAY, story::REACH_RIFT, {134, 330}, .45f, -.04f},
    {"jaeger", Game::PLAY, story::REACH_RIFT, {236, 371}, .45f, .10f},
    {"whitlock", Game::PLAY, story::WAKE, {217.9f, 153.9f}, 2.25f, -.10f},
    {"ruiz", Game::PLAY, story::GET_RIFLE, {168.5f, 232.1f}, 2.2f, -.52f},
    {"gewehr", Game::PLAY, story::GET_RIFLE, {219.5f, 146}, .65f, -.5f},
    {"zielen", Game::PLAY, story::DEFEND, {164, 226}, 1.0f, -.03f},
    {"feder", Game::PLAY, story::GET_RIFLE, {166, 228}, 1.0f, -.22f},
    {"zahn", Game::PLAY, story::REACH_RIFT, {238, 371.5f}, .45f, .24f},
    {"hals", Game::PLAY, story::CLIMB, {262, 246}, .75f, .22f},
    {"geschichte", Game::INTRO, story::WAKE, story::START, 0, 0},
    {"gefallen", Game::FALLEN, story::DEFEND, {164, 226}, 1.0f, -.05f},
    {"trupp", Game::PLAY, story::DEFEND, {164, 226}, 1.0f, -.04f},
    {"marsch", Game::PLAY, story::FIND_OPERATOR, {205, 190}, 2.4f, -.08f},
    {"spalt", Game::PLAY, story::REACH_RIFT, {303, 432}, 1.28f, .02f},
};
constexpr int STOP_COUNT = sizeof STOPS / sizeof *STOPS;

void visit(const Stop &s) {
    game.reset();
    game.screen = s.screen;
    game.goal = s.goal;
    game.goalTime = 1;
    game.time = 20;
    game.me.pos = s.at;
    game.me.pos.z = world.height(s.at.x, s.at.y);
    game.me.yaw = s.yaw;
    game.me.pitch = s.pitch;
    game.me.armed = s.goal > story::GET_RIFLE;
    game.me.clip = 20;
    game.me.spare = 100;
    auto put = [&](int k, Species kind, float ahead, float side, float turn, Mood m) {
        Dino &d = game.dino[k];
        d = Dino{};
        d.species = kind; d.active = true; d.mood = m; d.health = 60; d.phase = k * .23f; d.scale = 1;
        d.speed = kind == RAPTOR ? 5 : 2.5f;
        d.pos = s.at + Vec{cosf(s.yaw) * ahead + sinf(s.yaw) * side, sinf(s.yaw) * ahead - cosf(s.yaw) * side};
        d.pos.z = world.height(d.pos.x, d.pos.y);
        d.yaw = s.yaw + turn;
        d.aim = d.home = d.pos + Vec{cosf(d.yaw), sinf(d.yaw)} * 40;
        d.timer = 20;
    };
    if (!strcmp(s.name, "geschichte")) game.card = 2;
    if (!strcmp(s.name, "zielen")) game.me.zoom = 1;
    if (!strcmp(s.name, "rudel") || !strcmp(s.name, "zielen") || !strcmp(s.name, "gefallen")) {
        put(4, RAPTOR, 4.2f, -.9f, 2.5f, CHARGE); put(5, RAPTOR, 7.5f, 2.6f, 2.0f, STALK);
        put(6, RAPTOR, 11, -4.5f, -1.8f, STALK); put(7, RAPTOR, 14, 1, 1.7f, STALK);
    }
    Soldier &w = game.squad[WHITLOCK];
    auto mate = [&](float ahead, float side, float turn, float speed) {
        w.pos = s.at + Vec{cosf(s.yaw) * ahead + sinf(s.yaw) * side, sinf(s.yaw) * ahead - cosf(s.yaw) * side};
        w.pos.z = world.height(w.pos.x, w.pos.y);
        w.yaw = s.yaw + turn;
        w.speed = speed;
    };
    if (!strcmp(s.name, "trupp")) {
        mate(2.6f, -.9f, 0, 0);
        put(4, RAPTOR, 9, 1.5f, 2.6f, CHARGE); put(5, RAPTOR, 13, -2, -2.4f, STALK); put(6, RAPTOR, 16, 4, 2, STALK);
    }
    if (!strcmp(s.name, "marsch")) mate(4.2f, -.4f, -1.3f, 4.4f);
    if (!strcmp(s.name, "feder")) { put(4, RAPTOR, 2.5f, -.25f, 2.2f, CHARGE); game.dino[4].speed = 2; }
    if (!strcmp(s.name, "zahn")) put(12, TYRANT, 7.5f, .8f, 2.5f, CHARGE);
    if (!strcmp(s.name, "hals")) put(0, LONGNECK, 13, 2, 2.0f, ROAM);
    if (!strcmp(s.name, "see")) { put(0, LONGNECK, 24, 5, 1.9f, ROAM); put(1, LONGNECK, 44, -10, -1.2f, ROAM); }
    if (!strcmp(s.name, "jaeger")) { put(12, TYRANT, 11, 0, 2.3f, CHARGE); }
}

void tour() {
#ifdef OFFEN
    gfx::culling = false;
#endif
    for (;;) for (const Stop &s : STOPS) {
        visit(s);
        unsigned build = 0, worst = 0, vertices = 0, dropped = 0;
        uint64_t begin = timer_us_gettime64();
        constexpr int FRAMES = 30;
        for (int f = 0; f < FRAMES; ++f) {
            // Rauch und Gang laufen weiter, der Spieler steht
            for (int k = 0; k < (f ? 1 : 60); ++k) {
                Player keep = game.me;
                Dino dinos[Game::DINOS];
                memcpy(static_cast<void *>(dinos), game.dino, sizeof dinos);
                Soldier mate = game.squad[WHITLOCK];
                game.step(Input{}, 1 / 30.f);
                if (mate.speed > 0 || !strcmp(s.name, "trupp")) {
                    mate.ready = game.squad[WHITLOCK].ready;
                    mate.flash = f == FRAMES - 1 && !mate.speed ? .06f : 0;
                    mate.pitch = game.squad[WHITLOCK].pitch;
                    if (!mate.speed) mate.yaw = game.squad[WHITLOCK].yaw;
                    mate.phase += mate.speed / 30 / 2.4f;
                    mate.phase -= floorf(mate.phase);
                    game.squad[WHITLOCK] = mate;
                }
                game.me = keep;
                for (int q = 0; q < Game::DINOS; ++q) {
                    float ph = dinos[q].phase + dinos[q].speed / 30 / (dinos[q].species == RAPTOR ? 1.7f : 5.4f);
                    dinos[q].phase = ph - floorf(ph);
                    dinos[q].jaw = dinos[q].mood == CHARGE ? .6f : 0;
                }
                memcpy(static_cast<void *>(game.dino), dinos, sizeof dinos);
                game.screen = s.screen;
                if (s.screen == Game::INTRO) { game.card = 2; game.screenTime = 2; }
            }
            gfx::frame(game);
            build += gfx::stats.buildUs;
            if (gfx::stats.buildUs > worst) worst = gfx::stats.buildUs;
            if (gfx::stats.vertices > vertices) vertices = gfx::stats.vertices;
            dropped += gfx::stats.dropped;
        }
        printf("[tour] %s cpu_us=%u max_us=%u bild_us=%u eckpunkte=%u verworfen=%u verdeckt=%u\n", s.name, build / FRAMES, worst,
               unsigned((timer_us_gettime64() - begin) / FRAMES), vertices, dropped, gfx::stats.hidden);
        printf("[tour] bereit %s\n", s.name);
        for (int f = 0; f < 25; ++f) gfx::frame(game);
    }
}
#endif
}  // namespace

int main() {
    size_t size;
    const uint8_t *data = asset("world.bin", size);
    if (!data || !world.load(data, size)) { printf("[spaltzeit] Insel fehlt oder ist beschädigt\n"); return 1; }
    if (!gfx::init()) { printf("[spaltzeit] Grafik nicht bereit\n"); return 1; }
    initSound();
    game.reset();
    struct mallinfo mem = mallinfo();
    printf("[spaltzeit] bereit, Heap %d KB, Texturspeicher frei %u KB\n", mem.uordblks / 1024, unsigned(pvr_mem_available() / 1024));
#ifdef TOUR
    tour();
#endif
    uint64_t last = timer_us_gettime64();
    unsigned frames = 0, cpu = 0, worst = 0, logic = 0;
    uint64_t since = last;
    for (;;) {
        uint64_t now = timer_us_gettime64();
        float dt = clamp((now - last) * 1e-6f, .001f, .1f);
        last = now;
        Input in = readInput();
#ifdef PILOT
        in = play(game);
        static int goal = -1;
        if (game.goal != goal) printf("[pilot] Ziel %d, Leben %d\n", goal = game.goal, int(game.me.health));
        if (game.screen == Game::OUTRO && game.card == 5) { printf("[pilot] Kapitel geschafft, %d Neustarts\n", game.deaths); return 0; }
#endif
        if (!game.paused) {
            // höchstens 1/30 s je Schritt, damit niemand durch Wände läuft
            int steps = dt > 1 / 30.f ? 1 + int(dt * 30) : 1;
            for (int k = 0; k < steps; ++k) {
                game.step(in, dt / steps);
                playSounds();
                in.use = in.jump = in.reload = false;
            }
        }
        logic += unsigned(timer_us_gettime64() - now);
        gfx::frame(game);
        cpu += gfx::stats.buildUs;
        if (gfx::stats.buildUs > worst) worst = gfx::stats.buildUs;
        if (++frames == 300) {
            printf("[spaltzeit] %u us je Bild, Zeichnen %u (max %u), Logik %u, %u Eckpunkte\n", unsigned((now - since) / 300), cpu / 300, worst, logic / 300, gfx::stats.vertices);
            frames = cpu = worst = logic = 0;
            since = now;
        }
    }
}
