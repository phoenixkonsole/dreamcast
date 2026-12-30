#include "game.h"
#include "text.h"

using namespace story;

void (*fetch)(int) = nullptr;

static float eyeHeight(const Player &p) { return p.crouched ? .95f : 1.7f; }

void Game::sound(Sound s, Vec at, float loud, bool inWorld) {
    if (heardCount < 24) heard[heardCount++] = {s, at, loud, inWorld};
}

void Game::smoke(Vec at, Vec vel, float life, float size, uint32_t color) {
    puff[nextPuff] = {at, vel, 0, life, size, color};
    nextPuff = (nextPuff + 1) % PUFFS;
}

void Game::spawn(int slot, Species s, Vec at, Mood m) {
    Dino &d = dino[slot];
    d = Dino{};
    d.species = s;
    d.mood = m;
    d.active = true;
    at.z = world.height(at.x, at.y);
    d.pos = d.home = d.aim = at;
    d.yaw = random() * 6.28f - PI;
    d.phase = random();
    d.orbit = random() < .5f ? -1 : 1;
    d.timer = random() * 3;
    d.health = s == RAPTOR ? 60 : s == TYRANT ? 900 : 5000;
    d.scale = s == RAPTOR ? .92f + random() * .2f : s == TYRANT ? 1 : s == TRIKE ? .9f + random() * .25f : .8f + random() * .35f;
}

int Game::alive(Species s) const {
    int n = 0;
    for (const Dino &d : dino) n += d.active && d.species == s && d.mood != DEAD;
    return n;
}

// Feste Bauten als Kästen: im Vorspiel Hütten und Hausrat, in der Bucht das Wrack
void Game::travel(Act a) {
    static Block block[RING + 1][valley::SITE_COUNT + night::SITE_COUNT + ice::SITE_COUNT > war::SITE_COUNT + 8 ? valley::SITE_COUNT + night::SITE_COUNT + ice::SITE_COUNT : war::SITE_COUNT + 8];
    act = a;
    world = maps[a];
    int n = 0;
    auto add = [&](float x, float y, float yaw, float along, float across, float h) { block[a][n++] = {x, y, cosf(yaw), sinf(yaw), along, across, h}; };
    if (a == NIGHT) {
        static constexpr float half[][3] = {{3.0f, 3.6f, 5}, {2.4f, 2.6f, 3.4f}, {1.8f, 1.6f, 1.7f}, {.22f, .62f, .3f}, {1.0f, .6f, .7f}};
        for (const night::Site &s : night::SITES) add(s.x, s.y, s.yaw, half[s.kind][0], half[s.kind][1], half[s.kind][2]);
        add(night::LZ.x, night::LZ.y, PI, 2.4f, 1.0f, 2.4f);
    } else if (a == VALLEY) {
        static constexpr float half[][3] = {{2.3f, 1.4f, 2.0f}, {.35f, .35f, 3.2f}, {.7f, .7f, .4f}, {.3f, .3f, .6f}, {.5f, .5f, 1.5f}, {.75f, .75f, 1.5f}, {.8f, .8f, .6f}, {.6f, .6f, 3.4f}};
        for (const valley::Site &s : valley::SITES) add(s.x, s.y, s.yaw, half[s.kind][0], half[s.kind][1], half[s.kind][2]);
        for (float x : {-3.5f, 3.5f}) add(valley::RIFT.x + x, valley::RIFT.y, 0, .8f, .85f, 8);       // Tor auf der Spitze
        world.mound = &valley::PYRAMID;
    } else if (a == ICE) {
        static constexpr float half[][3] = {{2.6f, 2.6f, 3}, {2.3f, 2.3f, 2.6f}, {.12f, .12f, 5}, {.12f, .12f, 5}, {2.0f, .9f, 1.4f}, {1.9f, 1.6f, 2.4f}, {.9f, .4f, 1.2f}, {.6f, .6f, .4f}};
        for (const ice::Site &s : ice::SITES) add(s.x, s.y, s.yaw, half[s.kind][0], half[s.kind][1], half[s.kind][2]);
    } else if (a == CITY || a == NEON || a == RING) {
        const city::Plan &p = city::plan = city::plans[a == RING ? 2 : a == NEON];
        world.blocks = p.block;
        world.blockCount = p.blocks;
        world.blockFirst = p.first;
        world.blockList = p.list;
        world.decks = p.deck;
        world.deckCount = p.decks;
        return;
    } else if (a == WAR) {
        // halbe Seiten und Höhe je Art; 0: hält niemanden auf
        static constexpr float half[war::KINDS][3] = {{4.7f, 7.0f, 7}, {7.6f, 5.7f, 7}, {2.7f, 3.7f, 7}, {7.4f, 4.4f, 9}, {}, {3.05f, .38f, 1.12f}, {1.6f, .09f, 1.0f}, {.75f, .65f, 1.1f}, {1.5f, .8f, 1.3f},
                                                         {1.0f, 1.0f, 1.2f}, {.75f, .6f, .85f}, {.08f, .08f, 5}, {.08f, .08f, 5}, {.6f, .6f, .4f}, {1.6f, .45f, .7f}};
        for (const war::Site &q : war::SITES) {
            const float *h = half[q.kind];
            if (h[0] > 0 && q.kind != war::CHURCH_) add(q.x, q.y, q.yaw, h[0], h[1], h[2]);
        }
        for (float x : {-1.75f, 1.75f}) add(war::BRIDGE.x + x, war::BRIDGE.y, PI / 2, 8.4f, .08f, 1.0f);          // Geländer
        for (const war::Site &q : war::SITES) if (q.kind == war::CHURCH_) add(q.x, q.y, q.yaw, half[q.kind][0], half[q.kind][1], half[q.kind][2]);      // zuletzt: sie fliegt in die Luft
        static Deck bridge{war::BRIDGE.x, war::BRIDGE.y, 0, 1, 8.6f, 1.75f, 0, 0};
        bridge.z0 = maps[a].land(war::BRIDGE.x, war::BRIDGE.y - 8.6f) + .12f;
        bridge.z1 = maps[a].land(war::BRIDGE.x, war::BRIDGE.y + 8.6f) + .12f;
        world.decks = &bridge;
        world.deckCount = 1;
    } else if (a == DDAY) {
        using namespace shore;
        static Block built[SITE_COUNT + 16];
        static constexpr float half[KINDS][3] = {{.8f, .8f, 1.3f}, {}, {3.1f, 1.35f, 2.3f}, {.95f, .36f, .85f}, {2.5f, .35f, 1.35f}, {2.5f, .5f, .3f}, {3.4f, 2.2f, 3.5f}, {2.5f, 1.2f, .75f}, {}, {.6f, .4f, .5f}, {1.3f, 1.0f, 1.6f}, {5.4f, 1.7f, 1.7f}, {}, {}, {1.5f, .45f, 2.4f}};
        auto put = [&](float x, float y, float yaw, float along, float across, float h, float top = 1e9f) { built[n++] = {x, y, cosf(yaw), sinf(yaw), along, across, h, top}; };
        const Site *last = nullptr;
        for (const Site &q : SITES) {
            const float *h = half[q.kind];
            if (h[0] <= 0) continue;
            if (q.kind == shore::WIRE && fabsf(q.x - BREACH.x) < 1) { last = &q; continue; }
            if (q.kind == REVET) put(q.x - sinf(q.yaw) * 1.25f, q.y + cosf(q.yaw) * 1.25f, q.yaw, h[0], h[1], h[2], maps[a].land(MG.x, MG.y) + .3f);
            else put(q.x, q.y, q.yaw, h[0], h[1], h[2]);
        }
        // Geschützbunker: vier Wände, vorn die Scharte, hinten die Tür
        put(188.8f, 318, PI / 2, 7, .8f, 5); put(203.2f, 318, PI / 2, 7, .8f, 5);
        put(192.95f, 324.2f, 0, 4.95f, .8f, 5); put(202.05f, 324.2f, 0, 1.95f, .8f, 5);
        put(191.15f, 311.8f, 0, 3.15f, .8f, 5); put(200.85f, 311.8f, 0, 3.15f, .8f, 5); put(196, 311.8f, 0, 1.7f, .8f, .95f);
        // das Boot des Spielers am Strand
        for (float x : {-1.45f, 1.45f}) put(BEACHED.x + x, BEACHED.y, PI / 2, HALF, .2f, 3.0f, FLOOR + 1.5f);
        put(BEACHED.x, BEACHED.y - 4.3f, 0, 1.6f, 1.1f, 3.0f, FLOOR + 1.5f);
        put(last->x, last->y, last->yaw, half[shore::WIRE][0], half[shore::WIRE][1], half[shore::WIRE][2]);      // zuletzt: diesen Draht sprengt der Spieler
        static constexpr Deck hull{BEACHED.x, BEACHED.y, 0, 1, HALF, 1.25f, FLOOR, FLOOR};
        world.decks = &hull;
        world.deckCount = 1;
        world.blocks = built;
        world.blockCount = n;
        return;
    } else if (a == DOOMSDAY) {
        static constexpr float half[last::KINDS][3] = {{1.5f, 1.5f, 2.6f}, {4.4f, 3.4f, 5}, {.2f, .2f, 4}, {.62f, .5f, .95f}, {}, {5.2f, 3.0f, 3.2f}, {}};
        for (const last::Site &q : last::SITES) add(q.x, q.y, q.yaw, half[q.kind][0], half[q.kind][1], half[q.kind][2]);
        aboard = false;
    } else add(WRECK.x, WRECK.y, WRECK_YAW, 2.9f, 1.2f, 2.3f);
    world.blocks = block[a];
    world.blockCount = n;
}

void Game::reset() {
    const Mark was = saved;             // gehört wie die Meldung zum Programm, nicht zum Durchgang
    const Notice told = notice;
    const float since = noticeTime;
    const bool typed = keys;
    const Handling hands = handling;
    *this = Game{};
    saved = was;
    notice = told;
    noticeTime = since;
    keys = typed;
    handling = hands;
    travel(BAY);
    settle();
}

void Game::title() {                    // das Spiel verrät am Anfang nichts von der Bucht
    const int last = pick;
    if (fetch) fetch(1);
    reset();
    pick = last;
    beginNight(night::MUSTER);
    screen = TITLE;
    row = begin = resumable() ? CONTINUE : CHAPTER;
    lineTime = 0;
}

void Game::settle() {
    me = Player{};
    goal = WAKE;
    goalTime = 0;
    crumbs = 0;
    me.pos = START;
    me.pos.z = world.height(START.x, START.y);
    me.yaw = atan2f(SERGEANT.y - START.y, SERGEANT.x - START.x);
    // Die Herde am See
    spawn(0, LONGNECK, {282, 262}, ROAM);
    spawn(1, LONGNECK, {318, 274}, ROAM);
    spawn(2, LONGNECK, {276, 300}, ROAM);
    dino[2].scale = .5f;                // ein Jungtier
    auto post = [&](Trooper who, Vec at, Vec to) {
        at.z = world.height(at.x, at.y);
        squad[who] = Soldier{};
        squad[who].who = who;
        squad[who].active = true;
        squad[who].pos = at;
        squad[who].yaw = atan2f(to.y - at.y, to.x - at.x);
    };
    post(WHITLOCK, SERGEANT, START);
    post(RUIZ, OPERATOR, {178, 222});
    squad[RUIZ].sitting = true;
    for (Trooper t : {KOWALSKI, DALE, MILLER}) squad[t].active = false;
}

void Game::start() {
    screen = INTRO;
    screenTime = 0;
    card = 0;
    beginNight(night::MUSTER);          // hinter den schwarzen Tafeln
}

void Game::embark(int c) {
    if (c == 1) { start(); return; }
    if (fetch) fetch(c);
    chapter = pick = c;
    if (c == 9) beginRing(ring::ARRIVE); else if (c == 8) beginNeon(neon::ARRIVE); else if (c == 7) beginLast(last::ARRIVE); else if (c == 6) beginShore(shore::BOAT); else if (c == 5) beginWar(war::WAKE); else if (c == 4) beginCity(city::ARRIVE); else if (c == 3) beginIce(ice::LANDING); else beginValley(valley::ARRIVE);
    screen = INTRO;
    screenTime = 0;
    card = 0;
}

void Game::enter(Goal g) {
    goal = g;
    goalTime = 0;
    switch (g) {
        case GET_RIFLE: say(WAKE_UP); break;
        case FIND_OPERATOR: say(ARMED); break;
        case DEFEND:
            say(AMBUSH);
            for (int i = 0; i < 5; ++i) {
                float a = 1.1f + i * 1.05f;
                spawn(4 + i, RAPTOR, OPERATOR + Vec{cosf(a), sinf(a)} * (24.f + i * 3), STALK);
            }
            sound(SCREECH, OPERATOR + Vec{14, 10}, 1);
            break;
        case CLIMB: say(SAVED); break;
        case SIGNAL:
            say(TUNING);
            for (int i = 0; i < 4; ++i) {
                float a = -.6f + i * .55f;
                spawn(4 + i, RAPTOR, LOOKOUT + Vec{cosf(a), sinf(a)} * (46.f + i * 5), STALK);
            }
            break;
        case REACH_RIFT:
            say(FOUND);
            spawn(12, TYRANT, {214, 338}, ROAM);
            sound(ROAR, {214, 338}, 1);
            break;
        case DONE: screen = OUTRO; screenTime = 0; card = 0; break;
        default: break;
    }
}

Vec Game::target() const {
    if (act == RING) switch (arc) {
        case ring::ARRIVE: return ring::KEEPER;
        case ring::FRONT: return phase & 1 ? phase & 2 ? ring::BRIDGE : Vec{66, 90} : Vec{66, 177};
        case ring::LINE1: return ring::BARRICADE + Vec{0, 5};
        case ring::LINE2: return ring::SECOND;
        case ring::STEPS: return ring::STAND;
        default: return me.pos;
    }
    if (act == NEON) switch (era) {
        case neon::ARRIVE: return neon::STOOL;
        case neon::ALLEYS: return {160.5f, 130};
        case neon::WALKERS: return phase ? neon::PAD : strider[0].pos;
        case neon::FALLOUT: return neon::RIFT;
        case neon::SUMMIT: {
            int best = -1;
            for (int k = 0; k < neon::RELAYS; ++k) if (relay[k] > 0 && (best < 0 || flat(neon::RELAY[k], me.pos) < flat(neon::RELAY[best], me.pos))) best = k;
            return best < 0 ? me.pos : neon::RELAY[best];
        }
        case neon::TURN: {
            int best = -1;
            for (int k = 0; k < FOES; ++k) if (foe[k].active && foe[k].health > 0 && !foe[k].ours && (best < 0 || flat(foe[k].pos, me.pos) < flat(foe[best].pos, me.pos))) best = k;
            return best < 0 ? me.pos : foe[best].pos;
        }
        default: return me.pos;
    }
    if (act == DOOMSDAY) switch (fate) {
        case last::WEAPON: return last::ARMS_AT;
        case last::LANDING_FIELD: return last::LEVER;
        case last::LOOSE: case last::LIFT: case last::IMPACT: case last::DONE: return me.pos;
        case last::CARGO: case last::BROOD: case last::ENGINES: case last::BRIDGE: {       // wer noch steht, sonst die Tür
            const last::Imp *best = nullptr;
            const int group = 3 + fate - last::CARGO;
            for (const last::Imp &q : imp) if (q.active && q.health > 0 && q.group == group && (!best || flat(q.pos, me.pos) < flat(best->pos, me.pos))) best = &q;
            const float door = last::ROOMS[group * 2 - 6].y0 + 3;
            return best && me.pos.y > door - 3 ? best->pos : Vec{410, door, last::DECK};
        }
        default: return last::PATH[leg < last::PATHS ? leg : last::PATHS - 1];
    }
    if (act == DDAY) switch (beach) {
        case shore::LANDING: return shore::RAMP + Vec{0, 4};
        case shore::BEACH: return Vec{234, 212.4f};
        case shore::WALL: return carrying ? shore::BREACH + Vec{0, -3.4f} : shore::TORPEDO;
        case shore::BLOW: return Vec{227, 212.6f};
        case shore::GAP: {
            if (me.arm != shore::THOMPSON && me.pos.y > 234 && me.pos.y < 247) return shore::DROP;
            for (int k = 1; k < shore::PATHS; ++k) if (me.pos.y < shore::PATH[k].y - 1.6f) return shore::PATH[k];
            return shore::PATH[shore::PATHS - 1];
        }
        case shore::TRENCHES_: {                        // der nächste Verteidiger im Graben
            int best = -1;
            for (int k = 0; k < FOES; ++k) if (foe[k].active && foe[k].health > 0 && !foe[k].ours && (best < 0 || flat(foe[k].pos, me.pos) < flat(foe[best].pos, me.pos))) best = k;
            return best < 0 ? me.pos : foe[best].pos;
        }
        case shore::BUNKER: return fuse >= 0 ? Vec{272, 306.25f} : me.pos.x < 283 ? Vec{284.5f, 306.25f} : shore::NEST_BACK;
        case shore::BATTERY: {
            if (foe[HIGH].active && foe[HIGH].health > 0 && flat(me.pos, shore::DOOR) < 7) return foe[HIGH].pos;
            if (me.pos.x < 204 && me.pos.y < 324) return shore::CHARGE;
            int k = 0;                                  // das Stück Graben, in dem er steht, bis zu dessen Ende
            float least = 1e9f;
            for (int i = 0; i + 1 < shore::TRENCHES; ++i) {
                const Vec a = shore::TRENCH[i], d = shore::TRENCH[i + 1] - a;
                const float t = clamp(((me.pos.x - a.x) * d.x + (me.pos.y - a.y) * d.y) / (d.x * d.x + d.y * d.y), 0, 1), r = flat(me.pos, a + d * t);
                if (r < least - .01f) { least = r; k = i; }
            }
            if (flat(me.pos, shore::TRENCH[k + 1]) < 1.6f) ++k;
            return k + 1 < shore::TRENCHES ? shore::TRENCH[k + 1] : shore::CHARGE;
        }
        case shore::FUSE: return me.pos.y < 325 ? shore::DOOR : shore::MG;
        case shore::HOLD: return shore::MG;
        case shore::OPEN: return me.pos.y > 327.4f ? shore::DOOR : me.pos.y > 323 ? Vec{199, 322} : shore::RIFT;
        default: return me.pos;
    }
    if (act == WAR) switch (field) {
        case war::WAKE: {                               // von Punkt zu Punkt durch den Mais
            constexpr int n = sizeof war::PATH / sizeof *war::PATH;
            for (int k = 1; k < n; ++k) if (me.pos.y < war::PATH[k].y - 3) return war::PATH[k];
            return war::CHEST;
        }
        case war::MUSTER: return war::CHEST;
        case war::WOODS: case war::BATTERY: {
            int k = 0;
            for (int i = 0; i < war::FLANKS; ++i) if (flat(war::FLANK[i], me.pos) < flat(war::FLANK[k], me.pos)) k = i;
            return k + 1 < war::FLANKS ? war::FLANK[k + 1] : war::PIECE;
        }
        case war::GUNS: return war::PIECE;
        case war::ADVANCE: return phase >= 3 ? me.pos.y < 340 ? war::BRIDGE + Vec{0, -9} : Vec{182, 366} : Vec{182, company[4].pos.y + 2};
        case war::VILLAGE: return foe[HIGH].pos;
        case war::POWDER: return ruin > 4 ? war::RIFT : ruin > 0 ? me.pos : Vec{184, 362};
        default: return me.pos;
    }
    if (act == CITY) switch (town) {
        case city::ARRIVE: return city::TABLE + Vec{4.6f, 0};
        case city::ALARM: return Vec{me.pos.x < 144 ? 137.5f : 150.5f, 98, 8};
        case city::RAMPART: return Vec{clamp(me.pos.x, 100, 190), 98, 8};
        case city::BREACH: return city::MARKET + Vec{0, -3};
        case city::STREET: return city::KEEP_GATE + Vec{2, 9};
        case city::COURT: return foe[HIGH].pos;
        case city::MERLIN: return city::RIFT;
        default: return me.pos;
    }
    if (act == ICE) switch (lake) {
        case ice::CHOOSE: return ice::SWORD;
        case ice::RETREAT: return ice::SHORE;
        case ice::DUEL: return foe[KING].pos;
        case ice::ROAD: {
            // der nächste Punkt des Wegs, der noch vor dem Spieler liegt
            int k = 0;
            for (int i = 0; i < ice::TRAILS; ++i) if (flat(ice::TRAIL[i], me.pos) < flat(ice::TRAIL[k], me.pos)) k = i;
            return ice::TRAIL[k + 1 < ice::TRAILS ? k + 1 : k];
        }
        default: return me.pos;
    }
    if (act == VALLEY) switch (vale) {
        case valley::ARRIVE: return valley::CAMP;
        case valley::TAKE_BOW: return valley::BOW;
        case valley::SNEAK: return me.pos.y < valley::GATE.y - 4 ? valley::GATE : Vec{valley::PYRAMID.x, valley::PYRAMID.foot};
        case valley::CLIMB: return valley::TOP;
        case valley::PRIEST: return foe[HIGH].pos;
        case valley::RIFT_OPEN: return valley::RIFT;
        default: return me.pos;
    }
    switch (goal) {
        case GET_RIFLE: return RIFLE;
        case FIND_OPERATOR: case DEFEND: return OPERATOR;
        case CLIMB: case SIGNAL: return LOOKOUT;
        case REACH_RIFT: return flat(me.pos, RIFT) < 60 || me.pos.x > 285 ? RIFT : GORGE;
        default: return me.pos;
    }
}

void Game::checkpoint() {
    ++deaths;
    if (act == RING) { screen = PLAY; beginRing(arc == ring::COUNCIL ? ring::ARRIVE : arc == ring::TORN ? ring::FRONT : arc == ring::ARENA ? ring::CHAINS : arc); return; }
    if (act == NEON) { screen = PLAY; beginNeon(era); return; }
    if (act == DOOMSDAY) {
        screen = PLAY;
        beginLast(fate == last::WEAPON ? last::STRANGERS : fate == last::LOOSE ? last::LANDING_FIELD : fate == last::LIFT ? last::RUN : fate);
        return;
    }
    if (act == DDAY) {
        using namespace shore;
        screen = PLAY;
        const int now = wave;
        const Stage at = beach == BLOW ? WALL : beach == FUSE ? BATTERY : beach;
        beginShore(at);
        if (at == HOLD && now > 0) wave = now;          // das MG hält ab der laufenden Welle
        return;
    }
    if (act == WAR) {
        screen = PLAY;
        if (field == war::ADVANCE && phase >= 3) beginStorm();
        else if (field == war::HOLD && wave > 0) {          // an der Mauer geht es mit der laufenden Welle weiter
            const int now = wave;
            beginWar(war::HOLD);
            wave = now;
            if (wave >= 3) phase = 3;
        }
        else beginWar(field <= war::MUSTER ? war::WAKE : field == war::POWDER ? war::VILLAGE : field);
        return;
    }
    if (act == CITY) { screen = PLAY; beginCity(town); return; }
    if (act == ICE) {
        screen = PLAY;
        beginIce(lake <= ice::CHOOSE ? ice::LANDING : lake == ice::BREAKING ? ice::RETREAT : lake);
        return;
    }
    if (act == VALLEY) {
        screen = PLAY;
        beginValley(vale <= valley::HUNTERS ? valley::ARRIVE : vale >= valley::PRIEST ? valley::PRIEST : vale);
        return;
    }
    if (prologue()) {
        screen = PLAY;
        beginNight(stage <= night::STRIKE ? night::MUSTER : stage < night::FLY ? night::TRAIL_RUN : night::FLY);
        return;
    }
    Goal g = goal;
    bool armed = me.armed;
    int spare = me.spare > 60 ? me.spare : 60;
    me = Player{};
    me.armed = armed;
    me.clip = armed ? 20 : 0;
    me.spare = armed ? spare : 0;
    Vec at = g <= FIND_OPERATOR ? START : g == DEFEND ? Vec{176, 222} : g == CLIMB ? RADIO : LOOKOUT;
    at.z = world.height(at.x, at.y);
    me.pos = at;
    for (int i = 4; i < DINOS; ++i) dino[i].active = false;
    if (g > GET_RIFLE) gather();
    screen = PLAY;
    enter(g);
    Vec to = target() - me.pos;
    me.yaw = atan2f(to.y, to.x);
}

Mark Game::mark() const {
    if (screen == OUTRO) return {uint8_t(chapter + 1), 0, Mark::FRESH};         // nach dem letzten Kapitel wartet das nächste
    Mark m{uint8_t(chapter), uint8_t(act), Mark::FRESH};
    switch (act) {
        case NIGHT: if (stage >= night::TRAIL_RUN) m.stage = stage < night::FLY ? night::TRAIL_RUN : night::FLY; break;
        case BAY: m.stage = goal <= GET_RIFLE ? GET_RIFLE : goal; break;
        case VALLEY: if (vale > valley::HUNTERS) m.stage = vale >= valley::PRIEST ? valley::PRIEST : vale; break;
        case ICE: if (lake > ice::CHOOSE) m.stage = lake == ice::BREAKING ? ice::RETREAT : lake; break;
        case CITY: if (town > city::FEAST) m.stage = town; break;
        case WAR: if (field > war::MUSTER) m.stage = field == war::POWDER ? war::VILLAGE : field; break;
        case DDAY: if (beach > shore::BOAT) m.stage = beach == shore::BLOW ? shore::WALL : beach == shore::FUSE ? shore::BATTERY : beach; break;
        case NEON: if (era > neon::ARRIVE) m.stage = era; break;
        case RING: if (arc > ring::COUNCIL) m.stage = arc == ring::TORN ? ring::FRONT : arc == ring::ARENA ? ring::CHAINS : arc; break;
        case DOOMSDAY: if (fate > last::ARRIVE) m.stage = fate == last::WEAPON ? last::STRANGERS : fate == last::LOOSE ? last::LANDING_FIELD : fate == last::LIFT ? last::RUN : fate; break;
        default: break;
    }
    return m;
}

bool Game::resume(Mark m) {
    if (m.chapter < 1 || m.chapter > CHAPTERS) return false;
    if (m.stage == Mark::FRESH) { embark(m.chapter); return true; }
    // Nur was es gibt: Die Karte kann beschädigt oder von einer anderen Fassung sein
    const bool good = m.chapter == 1 ? (m.act == NIGHT && (m.stage == night::TRAIL_RUN || m.stage == night::FLY)) || (m.act == BAY && m.stage >= GET_RIFLE && m.stage < story::DONE)
                    : m.chapter == 2 ? m.act == VALLEY && m.stage > valley::HUNTERS && m.stage <= valley::PRIEST
                    : m.chapter == 3 ? m.act == ICE && m.stage > ice::CHOOSE && m.stage < ice::DONE && m.stage != ice::BREAKING
                    : m.chapter == 4 ? m.act == CITY && m.stage > city::FEAST && m.stage < city::DONE
                    : m.chapter == 5 ? m.act == WAR && m.stage > war::MUSTER && m.stage < war::POWDER
                    : m.chapter == 9 ? m.act == RING && m.stage > ring::COUNCIL && m.stage < ring::ARENA && m.stage != ring::TORN
                    : m.chapter == 8 ? m.act == NEON && m.stage > neon::ARRIVE && m.stage < neon::DONE
                    : m.chapter == 7 ? m.act == DOOMSDAY && m.stage > last::ARRIVE && m.stage < last::DONE && m.stage != last::WEAPON && m.stage != last::LOOSE && m.stage != last::LIFT
                                     : m.act == DDAY && m.stage > shore::BOAT && m.stage < shore::DONE && m.stage != shore::BLOW && m.stage != shore::FUSE;
    if (!good) return false;
    if (fetch) fetch(m.chapter);
    reset();
    chapter = pick = m.chapter;
    if (m.act == NIGHT) stage = night::Stage(m.stage);
    if (m.act == VALLEY) vale = valley::Stage(m.stage);
    if (m.act == ICE) lake = ice::Stage(m.stage);
    if (m.act == CITY) town = city::Stage(m.stage);
    if (m.act == WAR) field = war::Stage(m.stage);
    if (m.act == DDAY) beach = shore::Stage(m.stage);
    if (m.act == DOOMSDAY) fate = last::Stage(m.stage);
    if (m.act == NEON) era = neon::Stage(m.stage);
    if (m.act == RING) arc = ring::Stage(m.stage);
    act = Act(m.act);
    if (act == BAY) {
        stage = night::OVER;
        goal = Goal(m.stage);
        me.armed = goal > GET_RIFLE;
        me.spare = 100;
    }
    checkpoint();
    deaths = 0;
    black = 1;
    return true;
}

// ------------------------------------------------------------------ Spieler

void Game::movePlayer(const Input &in, float dt) {
    me.zoom = approach(me.zoom, in.aim && me.armed && me.reload <= 0 ? 1 : 0, dt * 6);
    float rate = mix(2.6f, 1.2f, me.zoom);
    me.yaw = wrap(me.yaw - in.turn * rate * dt - in.turnBy * rate / 2.6f);
    me.pitch = clamp(me.pitch + in.look * rate * .7f * dt + in.lookBy * rate / 2.6f, -1.3f, 1.3f);
    me.sway = mix(me.sway, clamp(in.turn + in.turnBy * 8, -1, 1), clamp(dt * 8, 0, 1));
    me.crouched = in.crouch && me.grounded;
    me.eye = approach(me.eye, eyeHeight(me), dt * 4);

    float wade = clamp(-me.pos.z / 1.2f, 0, 1);
    bool running = in.run && in.forward > .5f && !me.crouched && !in.aim;
    float speed = (me.crouched ? 1.7f : me.musket && me.reload > 0 ? 2.6f : running ? 6.4f : in.aim ? 2.2f : 4.0f) * (1 - .55f * wade);
    float c = cosf(me.yaw), s = sinf(me.yaw), l = sqrtf(in.forward * in.forward + in.side * in.side);
    if (l > 1) l = 1 / l; else l = 1;
    Vec move{(c * in.forward + s * in.side) * l * speed * dt, (s * in.forward - c * in.side) * l * speed * dt};
    Vec next = me.pos + move;
    next.x = clamp(next.x, 8, world.n * world.cell - 8);
    next.y = clamp(next.y, 8, world.n * world.cell - 8);
    // Steile Wände halten auf: erst ganz, dann je Achse
    auto blocked = [&](Vec p) { return !world.passable(me.pos, p); };
    if (blocked(next)) {
        Vec a{next.x, me.pos.y}, b{me.pos.x, next.y};
        next = !blocked(a) ? a : !blocked(b) ? b : me.pos;
    }
    world.push(next, .4f);
    float moved = flat(next, me.pos), floor = world.height(next.x, next.y);
    if (act == DDAY) floor = fmaxf(floor, -1.2f);      // im tiefen Wasser schwimmt er
    me.pos.x = next.x;
    me.pos.y = next.y;
    if (me.grounded && in.jump) { me.fall = 4.6f; me.grounded = false; }
    if (me.grounded && floor > me.pos.z - .5f) me.pos.z = floor;
    else {
        me.grounded = false;
        me.fall -= 12.5f * dt;
        me.pos.z += me.fall * dt;
        if (me.pos.z <= floor) { me.pos.z = floor; me.fall = 0; me.grounded = true; sound(STEP, me.pos, .7f, false); }
    }
    if (me.grounded) {
        float before = floorf(me.bob / PI);
        me.bob += moved * (running ? 1.35f : 1.75f);
        if (floorf(me.bob / PI) != before && !me.crouched) sound(STEP, me.pos, running ? .5f : .3f, false);
    }
    me.hidden = me.crouched && world.cover(me.pos);
    float made = me.crouched ? 2 : running ? 26 : moved > .001f ? 13 : 5;
    noise = fmaxf(noise - 40 * dt, made);

    me.hurt = fmaxf(me.hurt - dt * 1.4f, 0);
    me.kick = fmaxf(me.kick - dt * 7, 0);
    me.flash = fmaxf(me.flash - dt, 0);
    me.cool -= dt;
    if (act == DDAY || act == DOOMSDAY || act == NEON || act == RING) { if (me.hurt <= 0 && me.health < 80) me.health += 7 * dt; }
    else if (me.hurt <= 0 && me.health < 60) me.health += 4 * dt;      // erholt sich nur teilweise
    if (me.reload > 0 && (me.reload -= dt) <= 0) {
        const int full = me.musket ? 1 : shore::ARMS[me.arm].clip, take = full - me.clip < me.spare ? full - me.clip : me.spare;
        me.clip += take;
        me.spare -= take;
    }
    bool empty = me.clip == 0 && in.fire;
    if (me.musket) {                                    // Pulver, Kugel, Ladestock: dauert, und wer rennt, lädt nicht
        if (me.armed && me.reload <= 0 && me.clip < 1 && me.spare > 0 && me.stab <= 0 && me.cool <= 0) { me.reload = war::RELOAD_TIME; sound(RAMROD, me.pos, .8f, false); }
        if (me.armed && me.pull && me.clip > 0 && me.stab <= 0 && me.cool <= 0) fireMusket();
        return;
    }
    if (me.armed && me.reload <= 0 && me.clip < shore::ARMS[me.arm].clip && me.spare > 0 && (in.reload || empty)) {
        me.reload = shore::ARMS[me.arm].reload;
        sound(RELOAD, me.pos, .8f, false);
    }
    if (me.armed && !me.bow && in.fire && me.clip > 0 && me.reload <= 0 && me.cool <= 0) shoot();
}

void Game::shoot() {
    const shore::Gun &gun = shore::ARMS[me.arm];
    --me.clip;
    me.cool = gun.pace;
    me.kick = 1;
    me.flash = .05f;
    noise = 95;
    sound(me.arm == shore::GARAND ? GARANDSHOT : me.arm == shore::THOMPSON ? TOMMYSHOT : me.arm == shore::SENTRY ? SENTRYSHOT : me.arm == shore::PULSE ? PULSESHOT : me.arm == shore::RAIL ? RAILSHOT : me.arm == shore::PLASMA ? PLASMASHOT : SHOT, me.pos, .9f, false);
    if (me.arm == shore::GARAND && !me.clip) sound(PING, me.pos, .7f, false);
    float wide = mix(gun.wide, gun.wide * .18f, me.zoom);
    Vec dir = forward(), right{sinf(me.yaw), -cosf(me.yaw), 0}, o = eye();
    dir = unit(dir + right * ((random() - .5f) * wide) + Vec{0, 0, (random() - .5f) * wide});
    me.pitch = clamp(me.pitch + (me.arm == shore::GARAND ? .02f : .012f), -1.3f, 1.3f);
    if (act == NEON) { volley8(o, dir); return; }
    if (act == RING) { volley9(o, dir); return; }
    float hit = world.trace(o, dir, 140);
    Dino *struck = nullptr;
    bool head = false;
    for (Dino &d : dino) {
        if (!d.active || d.mood == DEAD) continue;
        // drei Kugeln: Hüfte, Brust, Kopf
        float s = d.scale * (d.species == RAPTOR ? 1 : d.species == TYRANT ? 3.4f : d.species == TRIKE ? 1.7f : 4.2f);
        Vec f{cosf(d.yaw), sinf(d.yaw), 0};
        struct { float along, up, r; } ball[3] = {{0, .85f, .34f}, {.42f, .98f, .30f}, {.95f, 1.52f, .24f}};
        if (d.species == TYRANT) ball[2] = {1.15f, .90f, .24f};
        for (int k = 0; k < 3; ++k) {
            Vec c = d.pos + f * (ball[k].along * s) + Vec{0, 0, ball[k].up * s};
            float along = dot(c - o, dir);
            if (along < 0 || along > hit) continue;
            if (length(c - o - dir * along) < ball[k].r * s) { hit = along; struck = &d; head = k == 2; }
        }
    }
    Soldier *man = nullptr;
    for (Soldier &f : foe) if (f.active && f.health > 0 && !(act == DDAY && f.ours)) {
        float tall = 1.62f - f.crouch * .55f;
        struct { float up, r; } ball[3] = {{.55f, .34f}, {tall - .45f, .36f}, {tall, .17f}};
        for (int k = 0; k < 3; ++k) {
            Vec c = f.pos + Vec{0, 0, ball[k].up};
            float along = dot(c - o, dir);
            if (along > 0 && along < hit && length(c - o - dir * along) < ball[k].r) { hit = along; man = &f; head = k == 2; }
        }
    }
    Extra *far = nullptr;
    if (act == DDAY) for (int k = shore::GIS; k < shore::GIS + shore::GRENADIERS; ++k) {
        Extra &e = extra[k];
        if (!e.active || e.fall > 0) continue;
        const Vec c = e.pos + Vec{0, 0, e.mode == 2 ? .4f : .95f};
        const float along = dot(c - o, dir);
        if (along > 0 && along < hit && length(c - o - dir * along) < .45f) { hit = along; far = &e; man = nullptr; }
    }
    shore::Dog *beast = act == DDAY ? dogHit(o, dir, hit, 0) : nullptr;
    last::Imp *small = nullptr;
    if (act == DOOMSDAY) for (last::Imp &q : imp) if (q.active && q.health > 0 && q.mode != last::Imp::SERVE) {
        struct { float up, r; } ball[3] = {{.45f, .30f}, {.82f, .30f}, {1.12f, .22f}};
        if (q.big) { ball[0] = {.7f, .40f}; ball[1] = {1.35f, .46f}; ball[2] = {1.95f, .26f}; }
        if (q.trip > 0) ball[0] = ball[1] = ball[2] = {.25f, .5f};
        for (int k = 0; k < 3; ++k) {
            const Vec c = q.pos + Vec{0, 0, ball[k].up};
            const float along = dot(c - o, dir);
            if (along > 0 && along < hit && length(c - o - dir * along) < ball[k].r) { hit = along; small = &q; struck = nullptr; head = k == 2; }
        }
    }
    Vec at = o + dir * hit;
    if (act == DOOMSDAY && (me.arm == shore::PLASMA || ++shots % 3 == 0)) streak(o + dir * 2, at, true);
    if (small) {
        const bool held = shield > .4f && small == &imp[last::CHIEF];
        smoke(at, {0, 0, .4f}, .35f, .35f, held ? 0xff70c8f0 : 0xff5a3a78);
        if (held) return;
        small->health -= head ? gun.power * 1.8f : gun.power;
        if (!small->awake) rouse(small->group);
        if (small->health <= 0) felledImp(*small, me.pos, true);
        return;
    }
    if (beast) { beast->health -= gun.power; smoke(at, {0, 0, .4f}, .35f, .3f, 0xff8a2418); return; }
    if (far) { far->fall = .01f; ++foesDown; smoke(at, {0, 0, .4f}, .35f, .3f, 0xff8a2418); return; }
    if (act == DDAY && ++shots % 3 == 0) streak(o + dir * 2, at, true);
    if (act == NIGHT && ++shots % 3 == 0) streak(o + dir * 2, at, true);
    if (man) {
        smoke(at, {0, 0, .4f}, .35f, .3f, 0xff8a2418);
        man->health -= head ? gun.power * 60 / 34 : gun.power;
        if (man->health <= 0) { ++foesDown; man->side = dot(dir, {cosf(man->yaw), sinf(man->yaw)}) < 0 ? 1 : -1; }
        return;
    }
    if (!struck) {
        if (hit < 139) smoke(at, {0, 0, .8f}, .5f, .35f, 0xffb0a080);
        return;
    }
    smoke(at, {0, 0, .4f}, .35f, .3f, 0xff8a2418);
    struck->health -= head ? 60 : 26;
    struck->flinch = 1;
    if (act == DOOMSDAY) return;                          // hier flieht ohnehin alles
    if (struck->species == LONGNECK) { struck->mood = FLEE; struck->timer = 8; struck->aim = struck->pos + dir * 60; return; }
    if (struck->health <= 0) {
        struck->mood = DEAD;
        ++kills;
        sound(struck->species == TYRANT ? ROAR : SCREECH, struck->pos, .8f);
    } else if (struck->species == RAPTOR && struck->health < 25) { struck->mood = FLEE; struck->timer = 5; }
    else if (struck->mood == ROAM || struck->mood == SEARCH) { struck->mood = CHARGE; struck->timer = 0; }
}

// -------------------------------------------------------------- Dinosaurier

void Game::walk(Dino &d, Vec to, float speed, float turn, float dt) {
    float want = atan2f(to.y - d.pos.y, to.x - d.pos.x);
    // Fühler nach vorn: an Wänden und im Wasser zur freieren Seite ausweichen
    float reach = d.species == RAPTOR ? 2.5f : 7;
    auto open = [&](float a) {
        Vec p = d.pos + Vec{cosf(a), sinf(a)} * reach;
        float h = world.height(p.x, p.y);
        return h > (d.species == LONGNECK ? -1.4f : -.7f) && h - d.pos.z < reach * .95f;
    };
    if (!open(want)) for (float a = .5f; a < 2.7f; a += .5f) {
        if (open(want + a * d.orbit)) { want += a * d.orbit; break; }
        if (open(want - a * d.orbit)) { want -= a * d.orbit; break; }
    }
    float diff = wrap(want - d.yaw);
    d.yaw = wrap(d.yaw + clamp(diff, -turn * dt, turn * dt));
    d.neck = mix(d.neck, clamp(diff, -.8f, .8f), clamp(dt * 4, 0, 1));
    d.speed = approach(d.speed, speed * (fabsf(diff) > 1.3f ? .45f : 1), dt * (d.species == RAPTOR ? 16 : 5));
    Vec next = d.pos + Vec{cosf(d.yaw), sinf(d.yaw)} * (d.speed * dt);
    float before = d.phase;
    float stride = (d.species == RAPTOR ? 1.7f : d.species == TYRANT ? 5.2f : 5.6f) * d.scale;
    d.phase += d.speed * dt / stride;
    if (d.species != RAPTOR && int(d.phase * 2) != int(before * 2)) sound(STOMP, d.pos, d.species == TYRANT ? 1 : .5f);
    d.phase -= floorf(d.phase);
    if (d.species != LONGNECK) world.push(next, d.species == RAPTOR ? .45f : 1);
    next.x = clamp(next.x, 12, world.n * world.cell - 12);
    next.y = clamp(next.y, 12, world.n * world.cell - 12);
    d.pos.x = next.x;
    d.pos.y = next.y;
}

void Game::bite(Dino &d, float reach, float damage) {
    if (d.bitten || flat(d.pos, prey(d)) > reach) return;
    d.bitten = true;
    if (d.onMate) {
        Soldier &w = squad[WHITLOCK];
        if (w.down > 0) return;
        w.health -= damage;
        if (w.health <= 0) { w.down = 9; say(DOWNED); }
        return;
    }
    me.health -= damage;
    me.hurt = 1;
    sound(HURT, me.pos, 1, false);
}

void Game::think(Dino &d, float dt) {
    if (!d.active) return;
    float ground = world.height(d.pos.x, d.pos.y);
    d.pos.z = mix(d.pos.z, ground, clamp(dt * 14, 0, 1));
    d.flinch = fmaxf(d.flinch - dt * 4, 0);
    if (d.mood == DEAD) {
        d.dead = fminf(d.dead + dt * (d.species == RAPTOR ? 2.6f : 1), 1);
        d.jaw = .5f * d.dead;
        d.lift = fmaxf(d.lift - dt * 6, 0);
        return;
    }
    float dist = flat(d.pos, me.pos);
    d.timer -= dt;
    bool attack = d.mood == BITE || d.mood == CHARGE;
    d.jaw = approach(d.jaw, attack ? .75f : 0, dt * 5);

    if (d.species == LONGNECK) {
        bool fled = d.mood == FLEE;
        if (fled && d.timer <= 0) d.mood = ROAM;
        if (!fled && (d.timer <= 0 || flat(d.pos, d.aim) < 6)) {
            float a = random() * 6.28f, r = 12 + random() * 22;
            d.aim = LAKE + Vec{cosf(a) * r * 1.2f, sinf(a) * r};
            d.timer = 14 + random() * 12;
            if (random() < .5f) sound(CALL, d.pos, 1);
        }
        walk(d, d.aim, (fled ? 3.6f : 1.25f) * d.scale, .32f, dt);
        return;
    }

    if (d.species == TYRANT) {
        float sense = me.hidden ? 5 : me.crouched ? 17 : 38;
        bool aware = dist < sense || (noise > dist && !me.hidden);
        switch (d.mood) {
            case ROAM:
                if (d.timer <= 0 || flat(d.pos, d.aim) < 7) {
                    // zieht zwischen Anhöhe und Schlucht hin und her
                    static const Vec route[] = {{205, 345}, {252, 360}, {275, 378}, {235, 330}};
                    d.aim = route[int(random() * 4) & 3];
                    d.timer = 16;
                }
                walk(d, d.aim, 2.6f, .9f, dt);
                if (noise > 60 && dist < 140) { d.mood = SEARCH; d.aim = me.pos; d.timer = 14; }
                if (aware) { d.mood = CHARGE; d.timer = 9; sound(ROAR, d.pos, 1); }
                break;
            case SEARCH:
                walk(d, d.aim, 4.2f, 1.1f, dt);
                if (aware) { d.mood = CHARGE; d.timer = 9; sound(ROAR, d.pos, 1); }
                else if (d.timer <= 0 || flat(d.pos, d.aim) < 6) { d.mood = ROAM; d.timer = 0; }
                break;
            case CHARGE:
                if (aware) d.aim = me.pos;
                walk(d, d.aim, 5.7f, 1.25f, dt);
                if (dist < 6.2f && aware) { d.mood = BITE; d.timer = 1.1f; d.bitten = false; }
                else if (!aware && (d.timer <= 0 || flat(d.pos, d.aim) < 5)) { d.mood = SEARCH; d.timer = 6; }
                break;
            default:
                walk(d, me.pos, 1.2f, 1.6f, dt);
                if (d.timer < .65f && d.timer > .4f) bite(d, 6.2f, 48);
                if (d.timer <= 0) { d.mood = CHARGE; d.timer = 7; }
        }
        return;
    }

    // Räuber im Rudel: umkreisen, einzeln zustoßen, wieder lösen
    const Soldier &mate = squad[WHITLOCK];
    if (d.mood == ROAM || d.mood == SEARCH || (d.onMate && mate.down > 0)) d.onMate = false;
    const Vec at = prey(d);
    float near = flat(d.pos, at);
    int attackers = 0;
    for (const Dino &o : dino) attackers += o.active && &o != &d && o.species == RAPTOR && (o.mood == CHARGE || o.mood == BITE);
    d.lift = 0;
    switch (d.mood) {
        case ROAM: case SEARCH:
            if (d.timer <= 0) { float a = random() * 6.28f; d.aim = d.home + Vec{cosf(a), sinf(a)} * 12; d.timer = 5; }
            walk(d, d.aim, d.tame ? .9f : 1.6f, 3, dt);
            if (dist < (me.hidden ? 4 : d.tame && !alarm[1] ? 9 : 32) || noise > dist || (d.tame && alarm[1])) { d.mood = STALK; d.timer = 2; }
            break;
        case STALK: {
            float a = atan2f(d.pos.y - at.y, d.pos.x - at.x) + .5f * d.orbit;
            float r = near > 18 ? near - 6 : 11;
            walk(d, at + Vec{cosf(a), sinf(a)} * r, near > 18 ? 6.6f : 4.2f, 5, dt);
            if (random() < dt * .12f) sound(BARK, d.pos, .8f);
            if (d.timer <= 0 && attackers < 2 && near < 22) {
                // jeder dritte Angriff gilt Whitlock, wenn er näher steht
                d.onMate = me.armed && mate.down <= 0 && flat(d.pos, mate.pos) < dist && random() < .6f;
                d.mood = CHARGE; d.timer = 4; d.bitten = false;
                sound(SCREECH, d.pos, .9f);
            }
            break;
        }
        case CHARGE:
            walk(d, at, 8.2f, 6, dt);
            if (near < 3.4f) { d.mood = BITE; d.timer = .55f; }
            else if (d.timer <= 0) { d.mood = STALK; d.timer = 1.5f; }
            break;
        case BITE:
            d.lift = sinf(clamp(1 - d.timer / .55f, 0, 1) * PI) * .7f;
            if (near > 1.1f) walk(d, at, 7, 4, dt); else d.speed = 0;
            bite(d, 1.7f, 11);
            if (d.timer <= 0) { d.mood = STALK; d.timer = 2.2f + random() * 2; d.orbit = -d.orbit; d.onMate = false; }
            break;
        default:
            walk(d, d.pos * 2 - me.pos, 8, 5, dt);
            if (d.timer <= 0) { d.mood = STALK; d.timer = 3; }
    }
    for (const Dino &o : dino) if (o.active && &o != &d && o.mood != DEAD && o.species == RAPTOR) {
        float g = flat(o.pos, d.pos);
        if (g > .01f && g < 1.5f) { d.pos.x += (d.pos.x - o.pos.x) / g * dt * 2.5f; d.pos.y += (d.pos.y - o.pos.y) / g * dt * 2.5f; }
    }
}

// ---------------------------------------------------------------- Whitlock

void Game::gather() {
    Soldier &w = squad[WHITLOCK];
    // auf der Spur des Spielers, sonst einfach hinter ihm
    Vec at = me.pos - Vec{cosf(me.yaw), sinf(me.yaw)} * 3;
    for (int k = 0; k < crumbs; ++k) if (flat(crumb[k], me.pos) > 7 && flat(crumb[k], me.pos) < 16) at = crumb[k];
    if (world.deckCount ? fabsf(at.z - world.height(at.x, at.y)) > .6f : world.onMound(at.x, at.y) ? fabsf(world.height(at.x, at.y) - me.pos.z) > 3 : world.normal(at.x, at.y).z < .74f || world.height(at.x, at.y) < -.3f) at = me.pos;
    at.z = world.height(at.x, at.y);
    w.pos = at;
    w.yaw = me.yaw;
    w.stuck = w.speed = 0;
    crumbs = 0;
}

void Game::trail() {
    // Spur des Spielers merken; Whitlock läuft sie nach und bleibt so auf begehbarem Boden
    if (crumbs && flat(crumb[crumbs - 1], me.pos) <= 1.6f) return;
    if (crumbs == CRUMBS) { for (int k = 1; k < CRUMBS; ++k) crumb[k - 1] = crumb[k]; --crumbs; }
    crumb[crumbs++] = me.pos;
}

void Game::follow(Soldier &w, const Input &in, float want, float gap, bool busy, float dt) {
    auto face = [&](float want, float rate) { w.yaw = wrap(w.yaw + clamp(wrap(want - w.yaw), -rate * dt, rate * dt)); };
    while (crumbs > 1 && flat(crumb[0], w.pos) < 1.4f) { for (int k = 1; k < crumbs; ++k) crumb[k - 1] = crumb[k]; --crumbs; }
    w.speed = approach(w.speed, want, dt * 9);
    if (w.speed > .05f) {
        // auf den nächsten Punkt der Spur, bei freier Sicht direkt zum Spieler
        Vec to = gap < 9 || !crumbs ? me.pos : crumb[0];
        float a = atan2f(to.y - w.pos.y, to.x - w.pos.x);
        Vec next = w.pos + Vec{cosf(a), sinf(a)} * (w.speed * dt);
        world.push(next, .4f);
        float moved = flat(next, w.pos);
        bool wall = world.mound || world.deckCount ? !world.passable(w.pos, next) : world.normal(next.x, next.y).z < .66f && world.height(next.x, next.y) > w.pos.z;
        if (!wall) { w.pos.x = next.x; w.pos.y = next.y; }
        w.stuck = wall || moved < w.speed * dt * .3f ? w.stuck + dt : 0;
        w.phase += w.speed * dt / mix(1.4f, 2.5f, clamp((w.speed - 1.8f) / 3, 0, 1));
        w.phase -= floorf(w.phase);
        if (!busy) face(a, 7);
    } else if (!busy) face(me.yaw + sinf(time * .23f) * 1.1f, 1.5f);
    if (gap > 48 || w.stuck > 2.5f) gather();
    w.pos.z = mix(w.pos.z, world.height(w.pos.x, w.pos.y), clamp(dt * 16, 0, 1));
    (void)in;
}

void Game::companion(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    w.flash = fmaxf(w.flash - dt, 0);
    w.cool -= dt;
    w.warn -= dt;
    auto face = [&](float want, float rate) { w.yaw = wrap(w.yaw + clamp(wrap(want - w.yaw), -rate * dt, rate * dt)); };
    if (!me.armed) {                                // wartet am Wrack
        if (goal <= GET_RIFLE) face(atan2f(me.pos.y - w.pos.y, me.pos.x - w.pos.x), 2);
        return;
    }
    if (w.down > 0) {                               // kniet verletzt, steht aber wieder auf
        w.crouch = approach(w.crouch, 1, dt * 5);
        w.ready = approach(w.ready, 0, dt * 4);
        w.speed = 0;
        if ((w.down -= dt) <= 0) { w.health = 60; if (lineTime <= 0) say(BACK); }
        return;
    }
    if (w.health < 60) w.health += 3 * dt;

    trail();

    // Nächster Räuber, auf den er schießen kann, und der gefährlichste, den der Spieler nicht sieht
    const Vec eye = w.pos + Vec{0, 0, 1.5f - w.crouch * .5f};
    Dino *mark = nullptr, *lurk = nullptr;
    float best = 34, close = 26;
    for (Dino &d : dino) {
        if (!d.active || d.species != RAPTOR || d.mood == DEAD) continue;
        float r = flat(d.pos, w.pos), mine = flat(d.pos, me.pos);
        if (r < best) {
            Vec to = d.pos + Vec{0, 0, .9f} - eye;
            float l = length(to);
            Vec dir = to * (1 / l), him = me.pos + Vec{0, 0, 1.2f} - eye;
            float along = dot(him, dir);
            bool blocks = along > 0 && along < l && length(him - dir * along) < .8f;
            if (!blocks && world.trace(eye, dir, l) > l - 1) { best = r; mark = &d; }
        }
        if (mine < close && (d.mood == STALK || d.mood == CHARGE) &&
            fabsf(wrap(atan2f(d.pos.y - me.pos.y, d.pos.x - me.pos.x) - me.yaw)) > .75f) { close = mine; lurk = &d; }
    }
    if (lurk && w.warn <= 0 && goalTime > 2) {
        float a = wrap(atan2f(lurk->pos.y - me.pos.y, lurk->pos.x - me.pos.x) - me.yaw);
        say(fabsf(a) > 2.2f ? BEHIND : a > 0 ? LEFT : RIGHT);
        sound(WHISTLE, w.pos, 1);
        w.warn = 7;
        ++warnings;
    }

    const Dino &big = dino[12];
    bool hush = big.active && big.species == TYRANT && big.mood != DEAD && flat(big.pos, w.pos) < 80;   // beim großen Räuber leise sein
    if (hush) mark = nullptr;
    w.crouch = approach(w.crouch, in.crouch || (hush && flat(big.pos, w.pos) < 30) ? 1 : 0, dt * 3);
    w.ready = approach(w.ready, mark ? 1 : 0, dt * 4);

    // Abstand halten: erst wenn der Spieler weit genug weg ist, geht es weiter
    float gap = flat(w.pos, me.pos), want = 0;
    if (gap > (w.speed > .1f ? 4.2f : 6.5f)) want = gap > 13 ? 6.6f : gap > 8 ? 4.4f : 2.6f;
    if (mark && gap < 16) want = gap > 9 ? 2.2f : 0;
    if (w.crouch > .5f) want = fminf(want, 2);
    follow(w, in, want, gap, mark, dt);

    if (!mark) { w.pitch = approach(w.pitch, 0, dt * 2); return; }
    Vec to = mark->pos + Vec{0, 0, .9f + mark->lift} - eye;
    float yaw = atan2f(to.y, to.x);
    face(yaw, 6);
    w.pitch = approach(w.pitch, atan2f(to.z, flat(mark->pos, w.pos)), dt * 3);
    if (w.ready < 1 || w.cool > 0 || fabsf(wrap(yaw - w.yaw)) > .12f) return;
    // Er trifft ordentlich, aber die Arbeit bleibt beim Spieler
    w.cool = .55f + random() * .7f;
    w.flash = .06f;
    sound(SHOT, w.pos, .7f);
    if (random() > clamp(.85f - best * .02f, .2f, .75f)) return;
    mark->health -= 15;
    mark->flinch = 1;
    smoke(mark->pos + Vec{0, 0, 1}, {0, 0, .4f}, .35f, .3f, 0xff8a2418);
    if (mark->health <= 0) { mark->mood = DEAD; ++helped; sound(SCREECH, mark->pos, .8f); }
    else if (mark->health < 20) { mark->mood = FLEE; mark->timer = 4; }
}

// ---------------------------------------------------------------- Handlung

void Game::mission(const Input &in, float dt) {
    goalTime += dt;
    switch (goal) {
        case WAKE: if (goalTime > 1.5f) enter(GET_RIFLE); break;
        case GET_RIFLE:
            if (flat(me.pos, RIFLE) < 1.9f) { me.armed = true; me.clip = 20; me.spare = 100; sound(RELOAD, me.pos, .8f, false); enter(FIND_OPERATOR); }
            break;
        case FIND_OPERATOR: if (flat(me.pos, OPERATOR) < 13) enter(DEFEND); break;
        case DEFEND: if (goalTime > 3 && alive(RAPTOR) == 0) { me.spare += 60; me.health = fmaxf(me.health, 80); enter(CLIMB); } break;
        case CLIMB: if (flat(me.pos, LOOKOUT) < 5) enter(SIGNAL); break;
        case SIGNAL: if (goalTime > 12 && alive(RAPTOR) == 0) { me.spare += 40; enter(REACH_RIFT); } break;
        case REACH_RIFT: {
            const Dino &t = dino[12];
            if (!sawTyrant && t.active && flat(t.pos, me.pos) < 75) { sawTyrant = true; say(HUNTED); }
            white = clamp(1 - (flat(me.pos, RIFT) - 3) / 14, 0, 1);
            if (flat(me.pos, RIFT) < 3.2f) enter(DONE);
            break;
        }
        default: break;
    }
    if (!sawHerd && flat(me.pos, dino[0].pos) < 75) { sawHerd = true; if (lineTime <= 0) say(HERD); }
    // Rauch am Wrack und die rote Rauchpatrone
    static_assert(PUFFS > 40, "Rauch braucht Platz");
    if (int(time * 3) != int((time - dt) * 3)) {
        if (flat(me.pos, WRECK) < 150)
            smoke({WRECK.x + random() - .5f, WRECK.y + random() - .5f, world.height(WRECK.x, WRECK.y) + 3.2f}, {.35f, .2f, 1.5f}, 5, 1.7f, 0xff2a2826);
        if (goal <= DEFEND && flat(me.pos, RADIO) < 170)
            smoke({RADIO.x, RADIO.y, world.height(RADIO.x, RADIO.y) + .3f}, {.3f, .25f, 2.3f}, 6, 1.8f, 0xffc8281e);
    }
    (void)in;
}

// Tastenbelegung und Einstellungen. START schließt die Seite, in der Pause geht damit das Spiel weiter.
void Game::stepPanel(const Input &in) {
    if (in.back || in.use || (in.ok && slot == SLOT_BACK)) { panel = false; if (in.use && !in.back) paused = false; return; }
    slot = int(clamp(float(slot + in.dy), SLOT_SENSE, SLOT_BACK));
    if (slot == SLOT_SENSE) {
        if (in.dx) handling.sense = uint8_t(clamp(float(handling.sense + in.dx), 1, Handling::MOST));
        else if (in.ok) handling.sense = uint8_t(handling.sense % Handling::MOST + 1);
    }
    if (slot == SLOT_FLIP && (in.dx || in.ok)) handling.flip = !handling.flip;
}

void Game::stepPause(const Input &in) {
    if (panel) { stepPanel(in); return; }
    choice = int(clamp(float(choice + in.dy), RESUME, QUIT));
    if (in.use || in.back || (in.ok && choice == RESUME)) paused = false;
    else if (in.ok && choice == SETUP) openPanel();
    else if (in.ok) { paused = false; title(); }
}

void Game::step(const Input &in, float dt) {
    time += dt;
    screenTime += dt;
    heardCount = 0;
    if (screen == INTRO || screen == OUTRO) {
        const int cards = chapter == 9 ? screen == INTRO ? int(sizeof ring::INTRO / sizeof *ring::INTRO) : int(sizeof ring::OUTRO / sizeof *ring::OUTRO)
                        : chapter == 8 ? screen == INTRO ? int(sizeof neon::INTRO / sizeof *neon::INTRO) : int(sizeof neon::OUTRO / sizeof *neon::OUTRO)
                        : chapter == 7 ? screen == INTRO ? int(sizeof last::INTRO / sizeof *last::INTRO) : int(sizeof last::OUTRO / sizeof *last::OUTRO)
                        : chapter == 6 ? screen == INTRO ? int(sizeof shore::INTRO / sizeof *shore::INTRO) : int(sizeof shore::OUTRO / sizeof *shore::OUTRO)
                        : chapter == 5 ? screen == INTRO ? int(sizeof war::INTRO / sizeof *war::INTRO) : int(sizeof war::OUTRO / sizeof *war::OUTRO)
                        : chapter == 4 ? screen == INTRO ? int(sizeof city::INTRO / sizeof *city::INTRO) : int(sizeof city::OUTRO / sizeof *city::OUTRO)
                        : chapter == 3 ? screen == INTRO ? int(sizeof ice::INTRO / sizeof *ice::INTRO) : int(sizeof ice::OUTRO / sizeof *ice::OUTRO)
                        : screen == INTRO ? (chapter == 2 ? int(sizeof valley::INTRO / sizeof *valley::INTRO) : int(sizeof night::INTRO / sizeof *night::INTRO))
                                          : chapter == 2 ? int(sizeof valley::OUTRO / sizeof *valley::OUTRO) : int(sizeof story::OUTRO / sizeof *story::OUTRO);
        if (screenTime > 4.2f || ((in.use || in.ok) && screenTime > .4f)) {
            if (screen == OUTRO && card == cards - 1) {
                if (chapter < CHAPTERS) embark(chapter + 1); else if (in.use || in.ok) { pick = 1; title(); }
                return;
            }
            screenTime = 0;
            if (++card == cards && screen == INTRO) { screen = PLAY; black = 1; }
        }
        return;
    }
    if (screen == TITLE) {
        if (panel) { stepPanel(in); return; }
        const int top = resumable() ? CONTINUE : CHAPTER;
        if (in.dy) row = Row(int(clamp(float(row + in.dy), float(top), float(CONTROLS))));
        if (row == CONTINUE || (row == CHAPTER && in.dx)) begin = row;         // nur vorbeigehen wählt kein Kapitel
        if (row == CHAPTER && in.dx) pick = int(clamp(float(pick + in.dx), 1, CHAPTERS));
        if (in.use && !in.back) { if ((row <= CHAPTER ? row : begin) != CONTINUE || !resume(saved)) embark(pick); }     // START beginnt aus jeder Zeile
        else if (row == LANGUAGE) { if (in.dx || in.ok) text::english = !text::english; }
        else if (row == CONTROLS) { if (in.ok) openPanel(); }
        else if (in.ok) { if (row != CONTINUE || !resume(saved)) embark(pick); }
        return;
    }
    lineTime -= dt;
    for (Puff &p : puff) if (p.age < p.life) {
        p.age += dt;
        p.pos = p.pos + p.vel * dt;
    }
    if (screen == FALLEN) {
        me.eye = approach(me.eye, .35f, dt * 2);
        if (screenTime > 1.5f && (in.use || in.ok)) checkpoint();
        return;
    }
    if (!riding()) black = fmaxf(black - dt * .7f, 0);
    if (prologue()) {
        stepNight(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    effects(dt);
    if (act == ICE) {
        stepIce(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (act == CITY) {
        stepCity(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (act == NEON) {
        stepNeon(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (act == RING) {
        stepRing(in, dt);
        if (me.health <= 0 && screen == PLAY) {
            me.health = 0;
            if (arc == ring::STEPS && stageTime > ring::LAST_WORDS) enterRing(ring::CHAINS);       // wer so lange hält, wird nicht erschossen
            else { screen = FALLEN; screenTime = 0; }
        }
        return;
    }
    if (act == DOOMSDAY) {
        stepLast(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (act == DDAY) {
        stepShore(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (act == WAR) {
        stepWar(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (act == VALLEY) {
        stepValley(in, dt);
        if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
        return;
    }
    if (goal != REACH_RIFT) white = fmaxf(white - dt * .5f, 0);
    movePlayer(in, dt);
    for (Dino &d : dino) think(d, dt);
    companion(in, dt);
    mission(in, dt);
    if (me.health <= 0 && screen == PLAY) { me.health = 0; screen = FALLEN; screenTime = 0; }
}
