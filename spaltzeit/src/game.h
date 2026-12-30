// Spielzustand. Kein Aufruf der Dreamcast, damit Tests auf dem PC laufen.
#pragma once
#include <cstdint>
#include "city.h"
#include "ice.h"
#include "impact.h"
#include "neon.h"
#include "night.h"
#include "ring.h"
#include "shore.h"
#include "story.h"
#include "valley.h"
#include "vec.h"
#include "war.h"
#include "world.h"

struct Input {
    float turn = 0, look = 0;           // -1..1
    float forward = 0, side = 0;
    bool fire = false, aim = false, crouch = false, jump = false, reload = false, run = false, use = false;
    float turnBy = 0, lookBy = 0;       // Weg der Maus in diesem Bild, im Bogenmaß
    int dx = 0, dy = 0;                 // Menü: gerade gedrückte Richtung
    bool ok = false, back = false;      // Menü: bestätigen, zurück
};

// Einstellungen der Steuerung, gelten für Stick, Maus und Tastatur
struct Handling {
    static constexpr int MOST = 10;
    uint8_t sense = 5;                  // Empfindlichkeit 1..10, bei 5 wie vorgesehen
    bool flip = false;                  // hoch und runter vertauscht
    float rate() const { return powf(1.16f, sense - 5.f); }
    bool operator==(const Handling &) const = default;
};

// Stelle, an der es weitergeht: Kapitel und Abschnitt, wie ihn ein Neustart aufstellt
struct Mark {
    static constexpr uint8_t FRESH = 255;       // Anfang des Kapitels, mit den Karten davor
    uint8_t chapter = 0, act = 0, stage = FRESH; // chapter 0: kein Spielstand
    bool operator==(const Mark &) const = default;
};

enum Species : uint8_t { RAPTOR, LONGNECK, TYRANT, TRIKE };
enum Mood : uint8_t { ROAM, STALK, CHARGE, BITE, FLEE, SEARCH, DEAD };

struct Dino {
    Species species = RAPTOR;
    Mood mood = ROAM;
    bool active = false;
    Vec pos, home, aim;
    float yaw = 0, speed = 0, phase = 0, timer = 0, health = 0, scale = 1;
    float jaw = 0, neck = 0, dead = 0, flinch = 0, lift = 0, orbit = 1;
    bool bitten = false, onMate = false;       // hinter Whitlock her statt hinter dem Spieler
    bool tame = false;                         // Jagdtier der Krieger, ruhig bis zum Alarm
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
    // Kapitel 2
    enum Kind : uint8_t { RIFLEMAN, ARCHER, SPEAR, PRIEST, SWORD, AXE, PIKE, KING, MAGE, FOLK, MUSKET, OFFICER } kind = RIFLEMAN;
    uint8_t group = 0;
    float watch = 0;                    // Blickrichtung auf Wache
    bool fight = false, struck = false;
    float alert = 0, draw = 0, swing = 0;       // 0..1: bemerkt, Bogen oder Speer gespannt, Stoß oder Zauber
    // Kapitel 3: Nahkampf. Ausholen steht in `draw`, der Hieb läuft in `swing` von 1 nach 0.
    bool ours = false;                  // kämpft für Artus
    int8_t mark = -1;                   // Gegner: Platz in foe, sonst PLAYER, MATE oder -1
    uint8_t cut = 0, look = 0;          // Schlagrichtung 0..2, Aussehen
    float guard = 0, stun = 0, rethink = 0, wet = 0;      // Schild oben, taumelt, Zeit bis zur nächsten Wahl, steckt im Wasser
    // Kapitel 4
    bool undead = false, woman = false, rally = false;       // rally: sein Ziel ist der Spieler
    float climb = 0;                    // auf der Leiter, 1 unten bis 0 oben
    bool melee() const { return kind >= SWORD && kind <= KING; }
};
constexpr int8_t PLAYER = 100, MATE = 101;

// Reiter auf dem Eis und das Fußvolk im Hintergrund
struct Rider { Vec pos; float yaw = 0, speed = 0, phase = 0, sink = 0, side = 1; bool active = false, king = false, hit = false; };
struct Extra { Vec pos, post; float phase = 0, speed = 0, sink = 0, fall = 0; bool ours = false, active = false; uint8_t mode = 0; float wait = 0; };      // fall: liegt seit so vielen Sekunden
// Ein Pfeilhagel: jeder Pfeil fliegt seine Bahn von a nach b, gezeichnet nur aus der Zeit
struct Hail { Vec a, b; float age = 9, time = 1, wide = 8; bool fire = false; };
// Brennendes Geschoss eines Katapults
struct Stone { Vec pos, vel; float age = 0; bool live = false, ours = false; };
struct Spark { Vec pos; float age = 9; };

// Pfeile, Speere und die Blitze des Priesters. Was steckt, bleibt liegen.
struct Shaft {
    enum Kind : uint8_t { ARROW, LANCE, BOLT } kind = ARROW;
    bool live = false, stuck = false, ours = false, mate = false;
    int8_t in = -1;                             // steckt in diesem Gegner
    float age = 0, power = 1, roll = 0;
    Vec pos, vel;                               // Spitze; beim steckenden Pfeil gibt vel die Richtung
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
    bool bow = false;
    int arrows = 0;
    float draw = 0;                     // 0..1 gespannt
    // Schwert und Schild
    bool blade = false, held = false;
    uint8_t cut = 0;                    // 0 von rechts, 1 von links, 2 von oben, 3 Stoß mit dem Schild
    float swing = 0, load = 0, guard = 0, guarded = 0, stamina = 100, stagger = 0;    // swing läuft von 0 bis 1
    // Muskete und Kanone
    bool musket = false, gunner = false, pull = false;      // pull: Abzug in diesem Bild gedrückt
    uint8_t arm = 0;                    // shore::Arm: M16, Garand, Thompson
    float stab = 0;                     // Stoß mit dem Bajonett, von 0 bis 1
};

enum Sound : uint8_t { SHOT, SCREECH, BARK, ROAR, CALL, STEP, STOMP, RELOAD, HURT, WHISTLE, AK, GUN, BOOM, JET, SCREAM, AGONY, AGONY2, WHOOSH, SNAP, BOWSHOT, THUNK, SHOUT, CHANT, BOLTS, TEARING, CLASH, BLOCK, CUT, HORN, CRACK, SPLASH, GALLOP, NEIGH, CHEER, BELLS, CREAK, STEPSTONE, STEPSNOW, MUSKETSHOT, MUSKETS, RAMROD, CANNONSHOT, SHELL, GARANDSHOT, PING, TOMMYSHOT, KARSHOT, MGBURST, RAMPFALL, PLANE, HOUND, GNARL, YELP, BENEATH, RINGING, YAP, SHRIEK, GROWL, ZAP, PLASMASHOT, KLAXON, GATEHUM, HUM, FALLIN, THUNDER, RUMBLE, RAILSHOT, LASER, SERVO, BEAMSHOT, SCRAP, CHIME, CHARGE8, GROAN, HOVER, PULSESHOT, SENTRYSHOT, GONG, ALIENHORN, CHAIN, SOUNDS };
struct Heard { Sound sound; Vec at; float loud; bool world; };
struct Puff { Vec pos, vel; float age, life, size; uint32_t color; };

// Holt die Daten eines Kapitels von der Disc und kehrt zurück, wenn sie da sind.
// Bleibt auf dem PC leer, dort liegen alle Karten schon bereit.
extern void (*fetch)(int chapter);

struct Game {
    static constexpr int CHAPTERS = 9, DINOS = 16, PUFFS = 80, CRUMBS = 32;
    enum Act : uint8_t { NIGHT, BAY, VALLEY, ICE, CITY, WAR, DDAY, DOOMSDAY, NEON, RING, ACTS } act = BAY;
    int chapter = 1, pick = 1;          // pick: Auswahl auf dem Titelbild
    enum Row : uint8_t { CONTINUE, CHAPTER, LANGUAGE, CONTROLS } row = CHAPTER, begin = CHAPTER;     // Zeile auf dem Titelbild; begin: was START beginnt
    Mark saved;                         // Spielstand von der Memory Card
    enum Notice : uint8_t { NO_NOTICE, NO_CARD, WRITING, WRITTEN, CARD_FULL, WRITE_FAILED } notice = NO_NOTICE;
    float noticeTime = 0;
    bool keys = false;                  // zuletzt mit Tastatur oder Maus gespielt
    enum Choice { RESUME, SETUP, QUIT };
    int choice = RESUME;                // Zeile in der Pause
    Handling handling;
    bool panel = false;                 // Seite „Steuerung“ ist offen, vom Titelbild oder aus der Pause
    enum Slot { SLOT_SENSE, SLOT_FLIP, SLOT_BACK };
    int slot = SLOT_SENSE;
    void openPanel() { panel = true; slot = SLOT_SENSE; }
    void stepPanel(const Input &in);
    void stepPause(const Input &in);
    bool resumable() const { return saved.chapter >= 1 && saved.chapter <= CHAPTERS; }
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
    bool riding() const { return (stage >= night::FLY && stage <= night::FALL) || era == neon::RIDE; }
    bool prologue() const { return act == NIGHT || stage == night::FALL; }
    // Kapitel 2, siehe valley.cpp
    static constexpr int SHAFTS = 48, HIGH = FOES - 1;     // HIGH: Platz des Hohepriesters
    valley::Stage vale = valley::NONE;
    Shaft shaft[SHAFTS];
    int nextShaft = 0, phase = 0, arrowsOut = 0, silent = 0;
    bool alarm[4] = {};
    float shield = 0, blink = 0, cast = 0, wound = 0, chant = 0;
    int volley = 0;
    bool basket[valley::SITE_COUNT] = {};
    // Kapitel 3, siehe ice.cpp
    static constexpr int RIDERS = 8, EXTRAS = 420, HAILS = 4, STONES = 8, SPARKS = 8, ARTUS = FOES - 2, KING = HIGH;
    ice::Stage lake = ice::NONE;
    Rider rider[RIDERS];
    Extra extra[EXTRAS];
    Spark spark[SPARKS];
    float cracks = 0, crackAt[ice::SLABS] = {};     // Zeit seit dem ersten Riss, je Scholle der Bruch
    float points = 0;
    int nextSpark = 0, felled = 0, parried = 0;
    bool charging = false;
    bool broken(Vec p) const { const int k = cracks > 0 ? ice::slabAt(p) : -1; return k >= 0 && cracks > crackAt[k]; }
    Hail hail[HAILS];
    int nextHail = 0;
    // Kapitel 4, siehe city.cpp
    city::Stage town = city::NONE;
    Stone stone[STONES];
    float sling[city::TREBUCHETS] = {};             // Wurfarm: 0 gespannt, ab 1 schwingt er aus
    float dusk = 1, gate = 1, keep = 1;             // Tageslicht; Torflügel: 1 offen, 0 zu
    float ladder[city::LADDERS] = {};               // 0 liegt noch, 1 steht an der Mauer
    float merlin = 0;
    bool gateBroken = false, freed = false;
    int lead = 0, reflected = 0;
    // Kapitel 5, siehe war.cpp
    static constexpr int BANKS = 26;
    static constexpr float GUN_YAW = -2.86f, LOADING = 4.4f;
    war::Stage field = war::NONE;
    war::Company company[war::COMPANIES];
    war::Bank bank[BANKS];
    float mist = 1, gunLoad = 0, gunYaw = GUN_YAW, ruin = 0;      // Nebel 0..1; ruin: Zeit seit der Explosion der Kirche
    int nextBank = 0, breaks = 0;
    // Kapitel 6, siehe shore.cpp
    static constexpr int WAKES = 20, SHELLS_ = 3;
    shore::Stage beach = shore::NONE;
    shore::Boat boat[shore::BOATS];
    shore::Nest nest[shore::NESTS];
    shore::Fount fount[shore::FOUNTS];
    shore::Shell mortar[SHELLS_];
    Vec wakes[WAKES];                    // Spur des Spielers, der die Gruppe folgt
    bool mined[shore::MINE_COUNT] = {};
    shore::Spurt spurt[shore::SPURTS];
    shore::Trail trails[shore::TRAILS];
    shore::Chunk chunk[shore::CHUNKS];
    shore::Dog dog[shore::DOGS];
    float sunk = 0, tilt = 0, deaf = 0, cue = 0;        // sunk: Zeit seit dem Sturz über Bord; tilt: Kopf schräg; deaf: Ohren taub, 0..1
    int nextSpurt = 0, nextTrail = 0, nextChunk = 0;
    float belt = 0, aimed = 0, spray = 0, breach = 0, fuse = -1;      // belt: Takt der MG; aimed: wie nah die Garbe ist; breach: Zeit seit der Sprengung des Drahts
    int wakeCount = 0, nextFount = 0, sweep = 0;
    bool carrying = false;              // trägt die Sprengladung
    bool firing() const { return belt < 6.5f; }
    // Kapitel 7, siehe impact.cpp
    last::Stage fate = last::NONE;
    last::Imp imp[last::IMPS];
    last::Bolt bolts[last::PLASMAS];
    last::Rock rocks[last::ROCKS];
    int nextBolt = 0, nextRock = 0, leg = 0, gates = 0, frameless = 0;      // gates: offene Sperren im Schiff
    float doom = 0;                     // Sekunden bis das Schiff abhebt
    bool aboard = false;
    // Kapitel 8, siehe neon.cpp
    static constexpr int8_t RANKS = -5, TOWERING = -6;       // Ziele in Soldier::mark: Kolonne, Läufer
    neon::Stage era = neon::NONE;
    neon::Walker walker[neon::PEDS];     // gehört zu extra[0..PEDS), dahinter marschiert die Kolonne
    neon::Strider strider[neon::STRIDERS];
    neon::Drone drone[neon::DRONES];
    neon::Missile missile[neon::MISSILES];
    float relay[neon::RELAYS] = {};
    float crimson = 0, outage = 0, wakeAt = 0;      // 1: VESTA hat die Stadt übernommen; 1: alle Lichter aus
    short aimAt[FOES + 1] = {};
    int nextMissile = 0;
    // Kapitel 9, siehe ring.cpp
    ring::Stage arc = ring::NONE;
    ring::Unit soul[ring::UNITS];        // gehört zu extra
    ring::Glider glider[ring::GLIDERS];
    float held = 0, gloom = 0, blaze = 0, landed = 0;       // held: wie lange die Treppe hielt; gloom: das Schiff vor der Sonne; blaze: die Stadt brennt
    int gunpost = -1, ownClip = 0, onMe = 0, freshCiv = 0, freshUnit = 0;      // gunpost: an diesem Geschütz steht der Spieler
    int stepsAway(Vec p) const;         // Zellen bis zum Spieler
    bool walkable(Vec p) const;
    int rabble(int group) const;        // wie viele dieser Gruppe stehen noch
    bool sight(Vec a, Vec b) const;                 // freier Weg auf gleicher Höhe?
    Vec route() const;                              // nächster Punkt auf dem Weg zum Ziel, durch die Gassen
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
    void beginValley(valley::Stage s);  // Kapitel 2 ab einem Abschnitt
    void beginIce(ice::Stage s);        // Kapitel 3 ab einem Abschnitt
    void beginCity(city::Stage s);      // Kapitel 4 ab einem Abschnitt
    void beginWar(war::Stage s);        // Kapitel 5 ab einem Abschnitt
    void beginShore(shore::Stage s);    // Kapitel 6 ab einem Abschnitt
    void beginLast(last::Stage s);      // Kapitel 7 ab einem Abschnitt
    void beginNeon(neon::Stage s);      // Kapitel 8 ab einem Abschnitt
    void beginRing(ring::Stage s);      // Kapitel 9 ab einem Abschnitt
    void beginStorm();                  // ab dem Bajonettangriff auf die Brücke
    Vec onRoad(float s, float side) const;
    bool exposed(Vec from) const;       // trifft eine Kugel von dort den Spieler?
    int foesLeft() const;
    void embark(int c);                 // in ein Kapitel, mit Karten davor
    Mark mark() const;                  // wo ein Neustart jetzt beginnen würde
    bool resume(Mark m);                // dort weiterspielen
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
    // valley.cpp
    void enterValley(valley::Stage s);
    void stepValley(const Input &in, float dt);
    void post(const valley::Post &p, bool fight);
    void warriors(float dt);
    void warrior(Soldier &f, float dt);
    void priest(Soldier &f, float dt);
    void shafts(float dt);
    void bow(const Input &in, float dt);
    void escort(const Input &in, float dt);
    void raise(int group);
    void loose(Shaft::Kind kind, Vec from, Vec vel, bool ours, bool mate = false, float power = 1);
    bool sees(const Soldier &f) const;
    int standing(int group) const;
    // ice.cpp
    void enterIce(ice::Stage s);
    void stepIce(const Input &in, float dt);
    void enroll(int slot, Vec at, bool ours, Soldier::Kind kind);
    void melee(const Input &in, float dt);
    void fighter(Soldier &f, int self, float dt);
    void fighters(float dt);
    int choose(const Soldier &f, int self) const;
    bool foeAt(int8_t mark, Vec &at) const;
    void strike(Soldier &f, int self);
    void wounded(Soldier &f, float damage, bool heavy, Vec from, bool mine);
    void flash(Vec at);
    void ride(float dt);
    void crowd(float dt);
    void march(Soldier &f, Vec to, float speed, float dt);
    void comrade(const Input &in, bool fight, bool scared, float dt);
    int spare(int from, int to) const;  // freier Platz in foe, Gefallene weichen
    void rain(Vec from, Vec to, float wide, bool burning);
    // city.cpp
    void enterCity(city::Stage s);
    void stepCity(const Input &in, float dt);
    void populate();
    void folk(Soldier &f, int k, float dt);
    void mage(Soldier &f, float dt);
    void host(float dt);
    void engines(float dt);
    void climbers(float dt);
    void hurl(Vec from, Vec to);
    void shed(Vec at, float size);      // Feuer genau hier, auch auf einem Dach
    Vec steer(Vec from, Vec to, bool toPlayer) const;

    // shore.cpp
    void enterShore(shore::Stage s);
    void stepShore(const Input &in, float dt);
    void rifleman(Soldier &f, int self, float dt);
    void squad6(float dt);
    void comrade6(const Input &in, float dt);
    void boats(float dt);
    void ashore(float dt);
    void grenadiers(float dt);
    void nests(float dt);
    void mortars(float dt);
    void burst(Vec at, float size);
    void spatter(Vec at);               // eine Kugel schlägt ein
    void pierce(Vec chest);             // eine MG-Kugel geht durch einen Mann hindurch
    void fling(Vec at, int count);      // was eine Granate übrig lässt
    void mangle(Soldier &f, int lost);
    void massacre(float dt);
    void overboard(const Input &in, float dt);
    void carnage(float dt);
    void release(Vec at, float yaw);
    void dogs(float dt);
    shore::Dog *dogHit(Vec o, Vec dir, float &hit, float slack);     // Einschlag im Sand oder Wasser
    void defender(Vec p, float watch, bool guard = false);
    void turret(const Input &in, float dt);
    bool clear(Vec from, Vec to) const;
    // impact.cpp
    void enterLast(last::Stage s);
    void stepLast(const Input &in, float dt);
    void embarkShip(int opened);
    void muster(int group, bool awake);
    void rouse(int group);
    void rabbleMind(last::Imp &q, float dt);
    void felledImp(last::Imp &q, Vec from, bool mine);
    void spit(last::Imp &q, Vec at);
    void plasma(float dt);
    void embers(float dt);
    void beasts(float dt);
    void comrade7(const Input &in, float dt);
    // neon.cpp
    void enterNeon(neon::Stage s);
    void stepNeon(const Input &in, float dt);
    int machine(Vec at, bool fight);
    bool stroll(int k, bool first);
    void sparks(Vec at, int count);
    void scrap(Soldier &f, bool mine);
    void volley8(Vec o, Vec dir);
    void trooper8(Soldier &f, int self, float dt);
    void townsfolk(float dt);
    void horde8(float dt);
    void striders(float dt);
    void drones8(float dt);
    void swarm(int count);
    void comrade8(const Input &in, float dt);
    void ride8(const Input &in, float dt);
    // ring.cpp
    void enterRing(ring::Stage s);
    void stepRing(const Input &in, float dt);
    int raise9(ring::Unit::Kind kind, Vec at, Vec post);
    bool wander(int k, bool first);
    bool sees9(Vec a, Vec b) const;
    void civil9(int k, float dt);
    void fighter9(int k, float dt);
    void beast9(int k, float dt);
    void hosts9(float dt);
    void struck9(int k, float damage, Vec from, bool mine);
    void volley9(Vec o, Vec dir);
    void named9(Soldier &f, int self, float dt);
    void comrade9(const Input &in, float dt);
    void gliders(float dt);
    void invade(float rate, float south, float from, float to);
    void line9(float y0, float y1, float half);
    void column9(float dt);
    void pathfind();                    // city.cpp: Wegfelder nachführen
    void plotFields();
    // war.cpp
    void enterWar(war::Stage s);
    void stepWar(const Input &in, float dt);
    void arrange(int c, Vec at, float yaw, bool ours, int men, int files = war::FILES);
    void companies(float dt);
    void salvo(int c);
    void rout(int c);
    void musketeer(Soldier &f, int self, float dt);
    void discharge(Soldier &f, Vec at);
    void fireMusket();
    void bayonet(const Input &in, float dt);
    void gunnery(const Input &in, float dt);
    void shell(Vec from, Vec to, bool ours);
    void shells(float dt);
    void blow(Vec at, bool ours);
    void dragoons(float dt);
    void veil(Vec at, float size, float life);
    void comrade5(const Input &in, float dt);
    void follow(Soldier &w, const Input &in, float want, float gap, bool busy, float dt);
    void trail();
    void enter(story::Goal g);
    void spawn(int slot, Species s, Vec at, Mood m);
    int alive(Species s) const;
};
