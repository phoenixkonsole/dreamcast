// Spielzustand. Kein Aufruf der Dreamcast, damit Tests auf dem PC laufen.
#pragma once
#include <cstdint>
#include "night.h"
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

// Kameraden und Gegner. In der Bucht sitzt Ruiz verletzt am Funkgerät, Whitlock zieht mit.
enum Trooper : uint8_t { WHITLOCK, RUIZ, KOWALSKI, DALE, MILLER, SQUAD, ENEMY = SQUAD };
struct Soldier {
    Trooper who = WHITLOCK;
    Vec pos;
    float yaw = 0, pitch = 0, speed = 0, phase = 0;
    float ready = 0, crouch = 0, flash = 0;     // 0..1: Gewehr im Anschlag, geduckt
    float health = 60, down = 0, cool = 0, warn = 0, stuck = 0;
    // Vorspiel
    bool active = false, sitting = false, ride = false;   // ride: `pos` gilt im Hubschrauber
    bool pinned = false;                // in den Spießen der Bambusfalle
    uint8_t lost = 0;                   // 1 rechter Unterschenkel, 2 linker, 4 linker Unterarm
    float fall = 0, pain = 0, burnt = 0;        // 0..1: liegt, krümmt sich, verbrannt
    float side = 1;                     // fällt nach hinten (1) oder vorn (-1)
    Vec aim;                            // Gegner: Feuerstellung
    int burst = 0;
};

struct Heli {
    Vec pos, vel, f{1, 0, 0}, l{0, 1, 0}, u{0, 0, 1};
    float yaw = 0, roll = 0, pitch = 0, rotor = 0, way = 0, hull = 100;
    bool here = false;
    void turn() {                       // Achsen aus den Winkeln
        float c = cosf(yaw), s = sinf(yaw), k = cosf(pitch), q = sinf(pitch), a = cosf(roll), b = sinf(roll);
        f = {c * k, s * k, q};
        Vec l0{-s, c, 0}, u0 = cross(f, l0);
        l = l0 * a + u0 * b;
        u = u0 * a - l0 * b;
    }
    Vec at(Vec p) const { return pos + f * p.x + l * p.y + u * p.z; }
};
constexpr Vec SEAT{.36f, .42f, 1.42f};  // Auge des Schützen im Hubschrauber

struct Fire { Vec pos; float size, age; };
struct Blast { Vec pos; float age, size; };
struct Tracer { Vec a, b; float age; bool ours; };
struct Rocket { Vec pos, vel; float age = 0; bool live = false, fatal = false, near = false; };
enum TrapKind : uint8_t { WHIP, MINE, WIRE };
struct Trap { TrapKind kind; float s, side; Trooper victim; bool sprung = false; float t = 0; Vec pos{}; float yaw = 0; };
struct Jet { Vec pos, vel; bool live = false; };

struct Player {
    Vec pos;
    float yaw = 0, pitch = 0, eye = 1.7f, fall = 0, bob = 0, health = 100, hurt = 0, kick = 0, reload = 0, cool = 0, flash = 0;
    int clip = 0, spare = 0;
    bool armed = false, grounded = true, crouched = false, hidden = false;
    float zoom = 0, sway = 0;
};

enum Sound : uint8_t { SHOT, SCREECH, BARK, ROAR, CALL, STEP, STOMP, RELOAD, HURT, WHISTLE, AK, GUN, BOOM, JET, SCREAM, AGONY, AGONY2, WHOOSH, SNAP, SOUNDS };
struct Heard { Sound sound; Vec at; float loud; bool world; };
struct Puff { Vec pos, vel; float age, life, size; uint32_t color; };

// Holt die Daten eines Kapitels von der Disc und kehrt zurück, wenn sie da sind.
// Bleibt auf dem PC leer, dort liegen alle Karten schon bereit.
extern void (*fetch)(int chapter);

struct Game {
    static constexpr int DINOS = 16, PUFFS = 80, CRUMBS = 32;
    enum Act : uint8_t { NIGHT, BAY, VALLEY, ACTS } act = BAY;
    int chapter = 1;
    enum Screen { TITLE, INTRO, PLAY, FALLEN, OUTRO } screen = TITLE;
    story::Goal goal = story::WAKE;
    Player me;
    Dino dino[DINOS];
    Soldier squad[SQUAD];
    Vec crumb[CRUMBS];                  // Spur des Spielers, der Whitlock folgt
    int crumbs = 0;
    Puff puff[PUFFS];
    float time = 0, screenTime = 0, goalTime = 0, noise = 0, white = 0;
    int card = 0, kills = 0, helped = 0, warnings = 0, deaths = 0, nextPuff = 0;
    story::Line line{};
    float lineTime = 0;
    bool paused = false, sawHerd = false, sawTyrant = false;
    // Vorspiel, siehe night.cpp
    static constexpr int FOES = 18, FIRES = 120, BLASTS = 6, TRACERS = 24, ROCKETS = 4, TRAPS = 8;
    night::Stage stage = night::MUSTER;
    float stageTime = 0, way = 0, front = -40, shake = 0, black = 0, flare = 0, heat = 0, nextRocket = 0;
    Soldier foe[FOES];
    Fire fire[FIRES];
    Blast blast[BLASTS];
    Tracer tracer[TRACERS];
    Rocket rocket[ROCKETS];
    Trap trap[TRAPS];
    Jet jet[2];
    Heli heli;
    Vec tear;                           // Spalt am Nachthimmel
    float tearSize = 0;
    int fires = 0, nextBlast = 0, nextTracer = 0, wave = 0, camp = 0, saidLines = 0, shots = 0, foesDown = 0, mateHits = 0;
    bool riding() const { return stage >= night::FLY && stage <= night::FALL; }
    bool prologue() const { return act == NIGHT || stage == night::FALL; }
    Heard heard[24];
    int heardCount = 0;

    void title();
    void reset();
    void start();                       // vom Titel zur Geschichte
    void step(const Input &in, float dt);
    Vec eye() const { return riding() ? heli.at(SEAT) : me.pos + Vec{0, 0, me.eye + sinf(me.bob * 2) * .035f}; }
    Vec forward() const {
        if (riding()) return unit(heli.l * (cosf(me.yaw) * cosf(me.pitch)) - heli.f * (sinf(me.yaw) * cosf(me.pitch)) + heli.u * sinf(me.pitch));
        float c = cosf(me.pitch); return {cosf(me.yaw) * c, sinf(me.yaw) * c, sinf(me.pitch)};
    }
    Vec target() const;                 // Ort des nächsten Ziels
    void sound(Sound s, Vec at, float loud = 1, bool inWorld = true);
    void smoke(Vec at, Vec vel, float life, float size, uint32_t color);
    void say(story::Line l) { line = l; lineTime = 5.5f; }
    void checkpoint();                  // an den Anfang des Abschnitts
    void travel(Act a);                 // Karte wechseln
    void skip(night::Stage s) { enterNight(s); }     // für Tests und Bilder
    void beginNight(night::Stage s);    // Vorspiel ab einem Abschnitt neu aufstellen
    void explode(Vec at, float size);
    void ignite(Vec at, float size);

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
    // night.cpp
    void enterNight(night::Stage s);
    void settle();                      // Bucht: alles auf Anfang von Kapitel 1
    void stepNight(const Input &in, float dt);
    void villageFight(float dt);
    void escape(float dt);
    void flight(const Input &in, float dt);
    void crash(float dt);
    void foes(float dt);
    void mates(float dt);
    void traps(float dt);
    void rockets(float dt);
    void effects(float dt);
    void spring(Trap &t);
    void hurt(float damage);
    void enlist(Vec at, Vec aim);       // neuer Gegner
    void shootGun();
    void streak(Vec a, Vec b, bool ours);
    void launch(Vec from, Vec to, float speed, bool fatal);
    void once(int bit, story::Line l) { if (!(saidLines >> bit & 1)) { saidLines |= 1 << bit; say(l); } }
    void enter(story::Goal g);
    void spawn(int slot, Species s, Vec at, Mood m);
    int alive(Species s) const;
};
