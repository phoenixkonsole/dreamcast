// Spielzustand. Kein Aufruf der Dreamcast, damit Tests auf dem PC laufen.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"
#include "world.h"

struct Input {
    float turn = 0, look = 0;           // -1..1
    float forward = 0, side = 0;
    bool fire = false, aim = false, crouch = false, jump = false, reload = false, run = false, use = false;
};

enum Species : uint8_t { RAPTOR, LONGNECK, TYRANT };
enum Mood : uint8_t { ROAM, STALK, CHARGE, BITE, FLEE, SEARCH, DEAD };

struct Dino {
    Species species = RAPTOR;
    Mood mood = ROAM;
    bool active = false;
    Vec pos, home, aim;
    float yaw = 0, speed = 0, phase = 0, timer = 0, health = 0, scale = 1;
    float jaw = 0, neck = 0, dead = 0, flinch = 0, lift = 0, orbit = 1;
    bool bitten = false, onMate = false;       // hinter Whitlock her statt hinter dem Spieler
};

// Kameraden. Ruiz sitzt verletzt am Funkgerät, Whitlock zieht mit.
enum Trooper : uint8_t { WHITLOCK, RUIZ };
struct Soldier {
    Trooper who = WHITLOCK;
    Vec pos;
    float yaw = 0, pitch = 0, speed = 0, phase = 0;
    float ready = 0, crouch = 0, flash = 0;     // 0..1: Gewehr im Anschlag, geduckt
    float health = 60, down = 0, cool = 0, warn = 0, stuck = 0;
};

struct Player {
    Vec pos;
    float yaw = 0, pitch = 0, eye = 1.7f, fall = 0, bob = 0, health = 100, hurt = 0, kick = 0, reload = 0, cool = 0, flash = 0;
    int clip = 0, spare = 0;
    bool armed = false, grounded = true, crouched = false, hidden = false;
    float zoom = 0, sway = 0;
};

enum Sound : uint8_t { SHOT, SCREECH, BARK, ROAR, CALL, STEP, STOMP, RELOAD, HURT, WHISTLE, SOUNDS };
struct Heard { Sound sound; Vec at; float loud; bool world; };
struct Puff { Vec pos, vel; float age, life, size; uint32_t color; };

struct Game {
    static constexpr int DINOS = 16, PUFFS = 48, CRUMBS = 32;
    enum Screen { TITLE, INTRO, PLAY, FALLEN, OUTRO } screen = TITLE;
    story::Goal goal = story::WAKE;
    Player me;
    Dino dino[DINOS];
    Soldier squad[2];
    Vec crumb[CRUMBS];                  // Spur des Spielers, der Whitlock folgt
    int crumbs = 0;
    Puff puff[PUFFS];
    float time = 0, screenTime = 0, goalTime = 0, noise = 0, white = 0;
    int card = 0, kills = 0, helped = 0, warnings = 0, deaths = 0, nextPuff = 0;
    story::Line line{};
    float lineTime = 0;
    bool paused = false, sawHerd = false, sawTyrant = false;
    Heard heard[24];
    int heardCount = 0;

    void reset();
    void start();                       // vom Titel zur Geschichte
    void step(const Input &in, float dt);
    Vec eye() const { return me.pos + Vec{0, 0, me.eye + sinf(me.bob * 2) * .035f}; }
    Vec forward() const { float c = cosf(me.pitch); return {cosf(me.yaw) * c, sinf(me.yaw) * c, sinf(me.pitch)}; }
    Vec target() const;                 // Ort des nächsten Ziels
    void sound(Sound s, Vec at, float loud = 1, bool inWorld = true);
    void smoke(Vec at, Vec vel, float life, float size, uint32_t color);
    void say(story::Line l) { line = l; lineTime = 5.5f; }
    void checkpoint();                  // an den Anfang des Abschnitts

private:
    uint32_t seed = 1968;
    float random() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) * (1 / 16777216.f); }
    void movePlayer(const Input &in, float dt);
    void shoot();
    void think(Dino &d, float dt);
    void walk(Dino &d, Vec to, float speed, float turn, float dt);
    void bite(Dino &d, float reach, float damage);
    void mission(const Input &in, float dt);
    void companion(const Input &in, float dt);
    void gather();                      // Whitlock in die Nähe des Spielers holen
    Vec prey(const Dino &d) const { return d.onMate ? squad[WHITLOCK].pos : me.pos; }
    void enter(story::Goal g);
    void spawn(int slot, Species s, Vec at, Mood m);
    int alive(Species s) const;
};
