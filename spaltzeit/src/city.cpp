// Ablauf von Kapitel 4: Einzug in Camelot, Tafelrunde, Belagerung, Straßenkampf,
// der Hofzauberer Mabon und Merlin.
#include "game.h"
#include <cstring>

using namespace city;

namespace city {
Plan plan, plans[3];

bool Plan::load(const uint8_t *d, size_t size) {
    int h[8];
    if (size < 32 || memcmp(d, "SPC1", 4)) return false;
    memcpy(h, d, 32);
    static_assert(sizeof(Block) == 32 && sizeof(Deck) == 32, "Dateiformat");
    blocks = h[1];
    decks = h[2];
    const int tiles = h[7] / World::CHUNK * (h[7] / World::CHUNK) + 1;
    block = reinterpret_cast<const Block *>(d + 32);
    deck = reinterpret_cast<const Deck *>(block + blocks);
    first = reinterpret_cast<const uint16_t *>(deck + decks);
    list = first + tiles + tiles % 2;
    open = reinterpret_cast<const uint8_t *>(list + h[3]);
    return h[7] == SIDE && size > 32u + (blocks + decks) * 32u + SIDE * SIDE * 2u;
}
}  // namespace city

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
constexpr int OURS = 7, BRIDGE = 2;             // Plätze 0..6 für Artus' Leute; die Fläche über dem Tor
constexpr float LEVEL = 2 + WALK, FALLING = 12.5f, RUN = 12;      // Höhe des Wehrgangs, Schwere der Geschosse, Länge der Treppen

// ------------------------------------------------------------ Wege durch die Gassen
//
// Je Ziel ein Feld mit dem Abstand jeder Zelle. Das Feld zum Spieler entsteht
// immer wieder neu, je Bild nur ein Stück; die anderen stehen lange fest.

namespace {
constexpr uint16_t FAR_AWAY = 0xffff;
struct Field {
    uint16_t d[SIDE * SIDE];
    int from = -1;
};
Field toPlayer[2], toGoal, toStair[2];
int current;                                    // welches der beiden Spielerfelder gilt
uint16_t queue[SIDE * SIDE];
int head, tail;

int cellOf(Vec p) { return int(clamp(p.y / CELLS, 0, SIDE - 1)) * SIDE + int(clamp(p.x / CELLS, 0, SIDE - 1)); }
bool openAt(Vec p) { return plan.open[cellOf(p)]; }
Vec middle(int c) { return {(c % SIDE + .5f) * CELLS, (c / SIDE + .5f) * CELLS}; }
int nearOpen(Vec p) {                           // nächste begehbare Zelle
    const int c = cellOf(p);
    if (plan.open[c]) return c;
    int best = c;
    float least = 1e9f;
    for (int j = -4; j <= 4; ++j) for (int i = -4; i <= 4; ++i) {
        const int q = c + j * SIDE + i;
        if (q < 0 || q >= SIDE * SIDE || !plan.open[q]) continue;
        const float d = flat(middle(q), p);
        if (d < least) { least = d; best = q; }
    }
    return best;
}
void sow(Field &f, Vec at) {
    memset(f.d, 0xff, sizeof f.d);
    head = tail = 0;
    f.from = nearOpen(at);
    f.d[f.from] = 0;
    queue[tail++] = f.from;
}
bool grow(Field &f, int steps) {                // fertig?
    while (head < tail && steps-- > 0) {
        const int c = queue[head++];
        const uint16_t next = f.d[c] + 1;
        for (int o : {1, -1, SIDE, -SIDE}) {
            const int q = c + o;
            if (q >= 0 && q < SIDE * SIDE && plan.open[q] && f.d[q] == FAR_AWAY) { f.d[q] = next; queue[tail++] = q; }
        }
    }
    return head == tail;
}
bool clearWay(Vec a, Vec b) {
    const float l = flat(a, b);
    const int n = int(l / .7f) + 1;
    for (int k = 1; k < n; ++k) if (!openAt(mix(a, b, float(k) / n))) return false;
    return true;
}
Vec follow(const Field &f, Vec from) {          // ein paar Zellen voraus, solange der Weg gerade frei ist
    int c = nearOpen(from);
    if (f.d[c] == FAR_AWAY) return from;
    Vec best = middle(c);
    for (int k = 0; k < 7 && f.d[c]; ++k) {
        int next = c;
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            const int q = c + j * SIDE + i;
            if (q < 0 || q >= SIDE * SIDE || f.d[q] >= f.d[next]) continue;
            if (i && j && (!plan.open[c + i] || !plan.open[c + j * SIDE])) continue;
            next = q;
        }
        if (next == c) break;
        c = next;
        if (k && !clearWay(from, middle(c))) break;
        best = middle(c);
    }
    return best;
}
bool upstairs(Vec p) { return p.y < 103 && p.y > 96 && p.z > LEVEL - .7f; }
bool onStair(Vec p, int k) {
    const float s = STAIR[k].x < GATE.x ? 1 : -1, u = (p.x - STAIR[k].x) * s;
    return u > -.2f && u < RUN + .3f && fabsf(p.y - STAIR[k].y) < 1.3f && p.z > 2.3f;
}
Vec landing(int k) { return {STAIR[k].x + (STAIR[k].x < GATE.x ? 1 : -1) * (RUN + 1.5f), 100.6f, LEVEL}; }
Vec foot(int k) { return {STAIR[k].x - (STAIR[k].x < GATE.x ? 1 : -1) * .9f, STAIR[k].y + .3f, 2}; }
}  // namespace

bool Game::sight(Vec a, Vec b) const {
    if (fabsf(a.z - b.z) > 2.2f) return false;
    if (act == CITY && upstairs(a) && upstairs(b)) return true;
    return clearWay(a, b);
}

// Nächster Punkt auf dem Weg von `from` nach `to`; über die Treppen, wenn die Höhe wechselt
Vec Game::steer(Vec from, Vec to, bool toPlayer_) const {
    if (act != CITY) return flat(from, to) < 14 && clearWay(from, to) ? to : ::follow(toPlayer_ ? toPlayer[current] : toGoal, from);
    const bool high = upstairs(from), up = upstairs(to) || (to.z > 6 && to.y < 103);
    for (int k = 0; k < 2; ++k) if (onStair(from, k)) return up ? landing(k) : foot(k);
    if (high && up) return {to.x, clamp(to.y, 97.2f, 99), LEVEL};
    if (high) {                                                             // hinunter
        const int k = fabsf(from.x - landing(0).x) < fabsf(from.x - landing(1).x) ? 0 : 1;
        const Vec l = landing(k);
        if (flat(from, l) > 1.1f && from.y < 99.9f) return fabsf(from.x - l.x) > .8f ? Vec{l.x, clamp(from.y, 97.4f, 98.8f), LEVEL} : l;
        return foot(k);
    }
    if (up) {                                                               // hinauf
        const int k = toStair[0].d[nearOpen(from)] < toStair[1].d[nearOpen(from)] ? 0 : 1;
        if (flat(from, foot(k)) < 1.3f) return landing(k);
        return clearWay(from, foot(k)) && flat(from, foot(k)) < 8 ? foot(k) : ::follow(toStair[k], from);
    }
    if (flat(from, to) < 14 && clearWay(from, to)) return to;
    const Field &f = toPlayer_ ? toPlayer[current] : toGoal;
    return ::follow(f, from);
}

// Wegfelder nachführen: das Ziel, wenn es wechselt, der Spieler immer wieder
void Game::pathfind() {
    static bool growing;
    Field &next = toPlayer[current ^ 1];
    if (toPlayer[current].from < 0 || next.from < 0) growing = false;
    if (!growing) {
        const Vec goal = target();
        if (toGoal.from != nearOpen(goal)) { sow(toGoal, goal); grow(toGoal, SIDE * SIDE); }
        else if (toPlayer[current].from != nearOpen(me.pos)) { sow(next, me.pos); growing = true; }
    } else if (grow(next, 1500)) { growing = false; current ^= 1; }
}

void Game::plotFields() {
    sow(toPlayer[0], me.pos); grow(toPlayer[0], SIDE * SIDE);
    toPlayer[1].from = -1;
    current = 0;
    toGoal.from = -1;
}

int Game::stepsAway(Vec p) const { return toPlayer[current].d[nearOpen(p)]; }
bool Game::walkable(Vec p) const { return openAt(p); }

Vec Game::route() const { return steer(me.pos, target(), false); }

// ------------------------------------------------------------------ Aufstellung

void Game::populate() {
    for (int k = 0; k < FOLKS && k < ARTUS; ++k) {
        Soldier &f = foe[k];
        f = Soldier{};
        f.who = ENEMY;
        f.kind = Soldier::FOLK;
        f.active = f.ours = true;
        f.woman = city::FOLK[k].woman;
        f.health = 100;
        f.pos = grounded(mix(Vec{city::FOLK[k].x, city::FOLK[k].y}, Vec{city::FOLK[k].u, city::FOLK[k].v}, random()));
        f.aim = {city::FOLK[k].u, city::FOLK[k].v};
        f.yaw = angle(f.pos, f.aim);
        f.phase = random();
        f.look = uint8_t(random() * 4);
        f.cool = random() * 5;
    }
}

void Game::beginCity(Stage s) {
    if (s == FEAST) s = ARRIVE;
    travel(CITY);
    stage = night::OVER;
    vale = valley::NONE;
    lake = ice::NONE;
    field = war::NONE;
    chapter = 4;
    for (Soldier &f : foe) f = Soldier{};
    for (Shaft &a : shaft) a = Shaft{};
    for (Fire &f : fire) f = Fire{};
    for (Blast &b : blast) b = {{}, 9, 0};
    for (Tracer &t : tracer) t = {{}, {}, 9, false};
    for (Rocket &r : rocket) r = Rocket{};
    for (Jet &j : jet) j = Jet{};
    for (Puff &p : puff) p = Puff{};
    for (Trap &t : trap) t = Trap{};
    for (Dino &d : dino) d.active = false;
    for (Soldier &w : squad) w = Soldier{};
    for (Rider &r : rider) r = Rider{};
    for (Extra &e : extra) e = Extra{};
    for (Hail &h : hail) h = Hail{};
    for (Spark &q : spark) q = Spark{};
    for (Stone &q : stone) q = Stone{};
    heli = Heli{};
    fires = nextBlast = nextTracer = nextShaft = crumbs = felled = parried = phase = lead = reflected = volley = 0;
    shake = flare = heat = white = tearSize = shield = cracks = points = merlin = wound = 0;
    charging = freed = false;
    black = 1;
    if (s == ARRIVE) saidLines = 0;
    world.lid = {};
    dusk = s == ARRIVE ? 1 : 0;
    gateBroken = s > BREACH;
    gate = s == ARRIVE || gateBroken ? 1 : 0;
    keep = s == COURT || s == MERLIN ? 0 : 1;
    for (int k = 0; k < TREBUCHETS; ++k) sling[k] = -1 - k * 1.7f;
    for (float &l : ladder) l = 0;

    me = Player{};
    me.blade = s > ARRIVE;
    const Vec at = s == ARRIVE ? Vec{144, 78} : s == ALARM ? Vec{128, 230} : s == RAMPART ? Vec{136, 98} : s == BREACH ? Vec{137, 98.2f} : s == STREET ? Vec{145, 151} : Vec{147, 212};
    me.pos = grounded(at);
    me.yaw = s == ARRIVE || s >= STREET ? PI / 2 : s == ALARM ? 0 : -PI / 2;
    for (int k = 0; k < 2; ++k) { sow(toStair[k], foot(k)); grow(toStair[k], SIDE * SIDE); }
    plotFields();
    Soldier &w = squad[WHITLOCK];
    w.active = true;
    w.kind = Soldier::AXE;
    w.ours = true;
    w.pos = grounded(at + (s == RAMPART || s == BREACH ? Vec{-1.6f, 0} : Vec{1.7f, -1.4f}));
    w.yaw = me.yaw;
    enroll(ARTUS, at + (s == RAMPART || s == BREACH ? Vec{2.2f, .1f} : s == ARRIVE ? Vec{-1.5f, 4} : Vec{-1.8f, 1}), true, Soldier::KING);
    if (s == ARRIVE) populate();
    // Das Heer steht in Blöcken auf dem Feld
    if (s >= ALARM && s < COURT) for (int k = 0; k < EXTRAS; ++k) {
        Extra &e = extra[k];
        const int block = k / 60, i = k % 60;
        e.active = true;
        e.post = {88.f + (block % 7) * 17 + (i % 10) * 1.45f + random() * .7f, 76.f - (i / 10) * 2.2f + random() * .8f - (block % 2) * 3};
        if (fabsf(e.post.x - 144) < 3.5f) e.post.x += e.post.x < 144 ? -4 : 4;
        e.phase = random();
        e.pos = grounded(s == ALARM ? Vec{e.post.x, e.post.y - 48} : e.post);
    }
    if (s >= STREET && s < COURT) for (int k = 0; k < 14; ++k) {        // was schon brennt
        const Lamp &q = BURNT[k % BURNTS];
        shed({q.x, q.y, world.land(q.x, q.y) + q.z}, 1.4f + k % 3 * .4f);
    }
    if (s >= ALARM && s <= STREET) for (int k = 0; k < 5; ++k) {
        const Vec p = s == ALARM ? Vec{134.f + k * 2.2f, 224.f + (k & 1) * 3} : s <= BREACH ? Vec{112.f + k * 15 + (k == 2 ? 3 : 0), 98.2f} : Vec{139.f + k * 2.6f, 148};
        enroll(k, p, true, k == 3 ? Soldier::PIKE : Soldier::SWORD);
        foe[k].yaw = -PI / 2;
    }
    enterCity(s);
}

void Game::enterCity(Stage s) {
    town = s;
    stageTime = goalTime = points = 0;
    switch (s) {
        case ARRIVE: say(WELCOME); sound(HORN, {144, 98}, .8f); break;
        case FEAST: break;
        case ALARM:
            say(BELL);
            me.blade = true;
            dusk = 0;
            gate = 0;
            sound(BELLS, CHURCH, 1);
            sound(HORN, {144, 60}, 1);
            for (int k = OURS; k < ARTUS; ++k) if (foe[k].active && foe[k].kind != Soldier::FOLK) foe[k].active = false;
            break;
        case RAMPART:
            say(SEEN);
            me.health = fmaxf(me.health, 80);
            sound(CHEER, {144, 60}, 1);
            break;
        case BREACH:
            say(VOICE);
            sound(CHANT, {144, 90}, 1);
            break;
        case STREET:
            say(FALL_BACK);
            felled = 0;
            me.health = fmaxf(me.health, 70);
            break;
        case COURT: {
            keep = 0;
            for (int k = 0; k < FOES; ++k) if (k != ARTUS) foe[k] = Soldier{};
            for (Extra &e : extra) e.active = false;
            enroll(HIGH, YARD, false, Soldier::MAGE);
            foe[HIGH].health = 820;
            foe[HIGH].ready = 1;
            foe[HIGH].fight = true;
            cast = 4.5f;
            blink = 9;
            volley = 0;
            me.health = 100;
            say(GREETING);
            sound(STOMP, KEEP_GATE, 1);
            sound(TEARING, YARD, 1);
            blast[nextBlast++ % BLASTS] = {foe[HIGH].pos + Vec{0, 0, 1.2f}, 0, 1.6f};
            break;
        }
        case MERLIN:
            for (int k = 0; k < ARTUS; ++k) if (living(foe[k]) && !foe[k].ours) foe[k].health = 0;
            for (Shaft &q : shaft) q.live = false;
            say(ENOUGH);
            sound(CHANT, foe[HIGH].pos, 1);
            break;
        case DONE: screen = OUTRO; screenTime = 0; card = 0; break;
        default: break;
    }
}

// ------------------------------------------------------------------ Bürger und Heer

void Game::folk(Soldier &f, int k, float dt) {
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    if (town >= ALARM) {                                    // sie rennen zur Burg
        const Vec to = steer(f.pos, KEEP_GATE + Vec{(k % 3 - 1) * 1.2f, 14}, false);
        march(f, town == ALARM ? ::follow(toStair[0], f.pos) * -1 + f.pos * 2 : to, 5.2f, dt);
        if (f.speed > .3f) face(angle(f.pos, f.pos * 2 - ::follow(toStair[0], f.pos)), 7);
        if (f.pos.y > 214 || stageTime > 22) f.active = false;
        if (random() < dt * .10f) sound(SCREAM, f.pos, .5f);
        return;
    }
    const Walker &p = city::FOLK[k];
    const Vec a{p.x, p.y}, b{p.u, p.v};
    const float near = flat(f.pos, me.pos);
    f.cool -= dt;
    if (near < 3.2f && f.cool < 6) { face(angle(f.pos, me.pos), 4); f.speed = approach(f.speed, 0, dt * 6); if (f.cool < 1) f.cool = 2; return; }      // sieht den Fremden nach
    if (f.cool > 0 || flat(a, b) < 1) {
        f.speed = approach(f.speed, 0, dt * 6);
        if (flat(a, b) < 1) face(k == 6 ? .3f : -PI / 2, 2);
        return;
    }
    const Vec to = steer(f.pos, f.aim, false);
    const Vec go = clearWay(f.pos, f.aim) ? f.aim : to;
    march(f, go, 1.35f, dt);
    face(angle(f.pos, go), 4);
    if (flat(f.pos, f.aim) < .8f) { f.aim = flat(f.aim, a) < .5f ? b : a; f.cool = 2 + random() * 7; }
}

void Game::host(float dt) {
    const Field &f = toPlayer[current];
    for (int k = 0; k < EXTRAS; ++k) {
        Extra &e = extra[k];
        if (!e.active) continue;
        if (e.fall > 0) { if ((e.fall += dt) > 30 && town < BREACH) { e.fall = 0; e.pos = grounded({e.post.x, 16 + random() * 8}); } continue; }
        const bool flood = town >= BREACH && gateBroken && k < 90;
        Vec to = e.post;
        float speed = town == ALARM ? 2.1f : 4.6f;
        if (flood) {                                        // die Flut durch das Tor; jeder hält seinen Rang in der Schlange
            const int c = cellOf(e.pos);
            const float rank = 13 + k * .42f;
            const bool in = e.pos.y > 60;
            const uint16_t d = in ? f.d[nearOpen(e.pos)] : 200;
            to = d * CELLS < rank ? e.pos : e.pos.y < 86 ? Vec{144 + (k % 5 - 2) * .8f, 90} : ::follow(f, e.pos) + Vec{sinf(k * 2.4f), cosf(k * 2.4f)} * .55f;
            speed = 5.4f;
            (void)c;
        }
        const float gap = flat(e.pos, to);
        e.speed = approach(e.speed, gap > .5f ? speed : 0, dt * 8);
        if (e.speed > .1f && gap > .3f) {
            const Vec next = e.pos + (to - e.pos) * (fminf(e.speed * dt, gap) / gap);
            if (!flood || next.y < 88 || openAt(next) || !openAt(e.pos)) { e.pos.x = next.x; e.pos.y = next.y; }
            e.phase += e.speed * dt / 2.4f;
        } else e.phase += dt * (.4f + .1f * (k % 5));
        e.phase -= floorf(e.phase);
        e.pos.z = flood ? world.land(e.pos.x, e.pos.y) : world.height(e.pos.x, e.pos.y);
    }
    for (Hail &h : hail) h.age += dt;
}

// ------------------------------------------------------------------ Belagerung

void Game::shed(Vec at, float size) { fire[fires++ % FIRES] = {at, size, 0}; }

void Game::hurl(Vec from, Vec to) {
    for (Stone &s : stone) if (!s.live) {
        const float t = flat(from, to) / 34;
        s = {from, (to - from) * (1 / t) + Vec{0, 0, .5f * FALLING * t}, 0, true};
        return;
    }
}

void Game::engines(float dt) {
    const bool working = town >= ALARM && town <= STREET;
    for (int k = 0; k < TREBUCHETS; ++k) {
        float &s = sling[k];
        if (!working) { s = 0; continue; }
        const float was = s;
        s += dt * (s < 0 ? 1 : 1.3f);                       // unter 0 wird gespannt, 0 bis 2 schwingt der Arm
        if (was < 0 && s >= 0) sound(CREAK, {TREBUCHET[k].x, TREBUCHET[k].y, 8}, 1);
        if (was < .62f && s >= .62f) {
            // Wohin: in die Stadt, an die Mauer oder in die Nähe des Spielers, nie genau auf ihn
            const float r = random();
            Vec to;
            if (r < .45f) {
                const float a = random() * 6.28f, d = town == RAMPART ? 9 + random() * 14 : 8 + random() * 12;
                to = me.pos + heading(a) * d;
                if (town == RAMPART) to.y = fmaxf(to.y, 100);
            } else if (r < .7f) to = {92 + random() * 104, 96};
            else to = {96 + random() * 96, 112 + random() * 60};
            to.z = world.land(to.x, to.y) + 1;
            if (r >= .45f && r < .7f) to.z = 4 + random() * 4;
            hurl({TREBUCHET[k].x, TREBUCHET[k].y + 3, 15}, to);
            sound(WHOOSH, {TREBUCHET[k].x, TREBUCHET[k].y, 12}, 1);
        }
        if (s > 2) s = -3.2f - random() * 3.5f;
    }
    for (Stone &s : stone) if (s.live) {
        s.age += dt;
        s.vel.z -= FALLING * dt;
        const Vec next = s.pos + s.vel * dt;
        const bool falling = s.vel.z < 0;
        if (falling && s.age > 1 && int(s.age * 2) != int((s.age - dt) * 2) && flat(s.pos, me.pos) < 46) sound(WHOOSH, s.pos, 1);
        if (falling && (s.age > 9 || world.solid(next))) {
            s.live = false;
            explode(s.pos, 2.1f);
            const float d = length(s.pos - me.pos);
            if (d < 4.5f) hurt(34 * (1 - d / 5));
            for (Soldier &f : foe) if (living(f) && f.kind != Soldier::KING && f.kind != Soldier::MAGE && length(f.pos - s.pos) < 3.2f) { f.health = 0; f.side = 1; if (!f.ours) ++felled; }
            for (Extra &e : extra) if (e.active && e.fall <= 0 && flat(e.pos, s.pos) < 4) e.fall = .01f;
            shed(s.pos - Vec{0, 0, .2f}, 1.1f + random() * .9f);
            if (s.pos.y > 97) shed(s.pos + Vec{random() * 3 - 1.5f, random() * 3 - 1.5f, -.3f}, .8f);
            continue;
        }
        s.pos = next;
        if (int(s.age * 14) != int((s.age - dt) * 14)) smoke(s.pos, {0, 0, .5f}, 1.8f, 1.1f, 0xff2a2420);
    }
}

void Game::climbers(float dt) {
    for (int k = 0; k < LADDERS; ++k) if (town == RAMPART && stageTime > 3 + k * 5) ladder[k] = approach(ladder[k], 1, dt * .8f);
    else if (town > BREACH) ladder[k] = approach(ladder[k], 0, dt);
    for (Soldier &f : foe) if (f.climb > 0) {
        if (!living(f)) { f.climb = 0; continue; }
        f.climb -= dt * .42f;
        f.phase += dt * 1.1f;
        f.phase -= floorf(f.phase);
        const float t = 1 - fmaxf(f.climb, 0);
        f.yaw = PI / 2;
        f.pos.y = t < .85f ? mix(93.2f, 95.7f, t / .85f) : mix(95.7f, 97.6f, (t - .85f) / .15f);
        f.pos.z = t < .85f ? mix(world.land(f.pos.x, 93), LEVEL + 1.3f, t / .85f) : mix(LEVEL + 1.3f, LEVEL, (t - .85f) / .15f);
        if (f.climb <= 0) { f.climb = 0; f.fight = true; f.pos.z = LEVEL; sound(SHOUT, f.pos, .6f); }
    }
}

// ------------------------------------------------------------------ Mabon

void Game::mage(Soldier &f, float dt) {
    if (f.ours) {                                           // Merlin: steht, hebt den Stab
        f.yaw = wrap(f.yaw + clamp(wrap(angle(f.pos, stageTime > 7 ? me.pos : foe[HIGH].pos) - f.yaw), -2 * dt, 2 * dt));
        f.draw = approach(f.draw, stageTime < 6.5f || (freed && stageTime < 25) ? 1 : 0, dt * 2);
        f.ready = 1;
        return;
    }
    const Vec chest = me.pos + Vec{0, 0, me.eye * .72f}, hand = f.pos + heading(f.yaw) * .7f + Vec{0, 0, 2};
    f.yaw = wrap(f.yaw + clamp(wrap(angle(f.pos, me.pos) - f.yaw), -4 * dt, 4 * dt));
    f.ready = 1;
    f.warn = fmaxf(f.warn - dt * 3, 0);
    f.swing = fmaxf(f.swing - dt * 1.4f, 0);
    if (town != COURT) { f.draw = approach(f.draw, 1, dt * 2); return; }
    const int now = f.health < 370 ? 2 : f.health < 610 ? 1 : 0;
    if (now > phase) {                                      // er ruft die Ertrunkenen
        phase = now;
        say(RISE);
        sound(CHANT, f.pos, 1);
        flare = .5f;
        f.swing = 1;
        for (int k = 0; k < 2 + phase; ++k) {
            const int q = spare(OURS, ARTUS);
            if (q < 0) break;
            const float a = k * 2.1f + time;
            Vec at = YARD + heading(a) * (9.f + k);
            world.push(at, .5f);
            enroll(q, at, false, k == 1 ? Soldier::AXE : Soldier::SWORD);
            foe[q].undead = foe[q].rally = true;
            foe[q].health = 50;
            foe[q].stun = .8f;
            blast[nextBlast++ % BLASTS] = {foe[q].pos + Vec{0, 0, .8f}, 0, 1.1f};
        }
        cast = fmaxf(cast, 2);
    }
    // Kugeln aus violettem Feuer: einzeln, später in Salven
    if ((cast -= dt) <= 0) {
        if (volley <= 0) { volley = phase == 0 ? 1 : phase == 1 ? 2 : 3; f.draw = 1; f.swing = 1; cast = .8f; sound(BOLTS, f.pos, .9f); return; }
        --volley;
        Vec to = chest;
        if (volley % 2) to = to + Vec{random() * 2 - 1, random() * 2 - 1, 0};
        loose(Shaft::BOLT, hand, unit(to - hand) * (12.5f + phase * 1.5f), false);
        cast = volley > 0 ? .75f : 2.5f - phase * .4f;
        f.draw = volley > 0;
    }
    if ((blink -= dt) <= 0 || wound > 100) {
        wound = 0;
        blink = 7 - phase + random() * 2;
        static constexpr Vec spot[] = {{160, 226}, {150, 232}, {168, 218}, {172, 234}, {156, 240}, {148, 220}, {180, 224}};
        int k = int(random() * 7) % 7;
        while (flat(spot[k], f.pos) < 4 || flat(spot[k], me.pos) < 7) k = (k + 1) % 7;
        for (int turn = 0; turn < 2; ++turn) {
            blast[nextBlast++ % BLASTS] = {f.pos + Vec{0, 0, 1.2f}, 0, 1};
            for (int n = 0; n < 4; ++n) smoke(f.pos + Vec{random() - .5f, random() - .5f, random() * 2}, {0, 0, .6f}, .8f, .8f, 0xff7a30c8);
            f.pos = grounded(spot[k]);
        }
        sound(TEARING, f.pos, .9f);
        cast = fmaxf(cast, .7f);
    }
}

// ------------------------------------------------------------------ Ablauf

void Game::stepCity(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    if (town == ARRIVE || town == FEAST) dusk = fmaxf(dusk - dt * .004f, .55f);
    // Über dem Tor liegt eine Brücke; ist das Tor offen, gilt der Boden darunter
    const bool above = me.pos.z > LEVEL - .6f && fabsf(me.pos.x - GATE.x) < 6.6f && me.pos.y < 100.4f;
    world.bridge = town == RAMPART || above ? -1 : BRIDGE;
    static Block door[2];
    int doors = 0;
    if (gate < .5f && !gateBroken) door[doors++] = {GATE.x, GATE.y - .9f, 1, 0, 2.6f, .3f, 5, LEVEL};
    if (keep < .5f) door[doors++] = {KEEP_GATE.x, KEEP_GATE.y, 1, 0, 2.6f, .3f, 5};
    world.doors = door;
    world.doorCount = doors;

    pathfind();

    const Vec before = me.pos;
    const bool held = town == MERLIN && !freed && stageTime < 9;
    Input still = in;
    if (held) { still.forward = still.side = 0; still.jump = still.run = false; still.crouch = true; }
    movePlayer(still, dt);
    if (flat(before, me.pos) > 1.5f) me.pos = before;
    if (me.blade && !held) melee(in, dt); else me.guard = approach(me.guard, 0, dt * 4);
    fighters(dt);
    host(dt);
    engines(dt);
    climbers(dt);
    if (town == COURT || town == MERLIN) shafts(dt);
    for (Spark &q : spark) q.age += dt;
    trail();
    comrade(in, town >= RAMPART && town < MERLIN, false, dt);

    Soldier &art = foe[ARTUS];
    // Wer zu weit zurückbleibt, holt auf der Spur des Spielers auf
    if (town > FEAST && art.active && flat(art.pos, me.pos) > 34 && crumbs > 4 && flat(crumb[0], me.pos) > 9) { art.pos = grounded(crumb[0]); art.speed = 5; }
    art.rally = town > FEAST;
    auto enemy = [&](Vec at, Soldier::Kind kind) {
        const int k = spare(OURS, ARTUS);
        if (k < 0) return -1;
        enroll(k, at, false, kind);
        foe[k].undead = foe[k].rally = true;
        return k;
    };
    auto kindOf = [&] { const float r = random(); return r < .18f ? Soldier::PIKE : r < .42f ? Soldier::AXE : Soldier::SWORD; };
    int us = 0, them = 0;
    for (int k = 0; k < ARTUS; ++k) if (living(foe[k]) && foe[k].kind != Soldier::FOLK) ++(foe[k].ours ? us : them);
    if (town >= RAMPART && town < MERLIN && stageTime > 2 && random() < dt * 2.6f)
        sound(random() < .6f ? CLASH : random() < .5f ? SHOUT : AGONY2, me.pos + heading(random() * 6.28f) * (24 + random() * 14), .5f);
    // Asche und Glut in der Luft, solange die Stadt brennt
    if (town >= ALARM && town <= COURT && random() < dt * 6) smoke(me.pos + Vec{random() * 24 - 12, random() * 24 - 12, 6 + random() * 3}, {.5f, .3f, -.8f}, 5, .05f, random() < .5f ? 0xffff9040 : 0xff909090);

    switch (town) {
        case ARRIVE: {
            me.health = 100;
            if (stageTime > 1) keep = 1;
            if (me.pos.y > 101) once(0, WOW);
            if (me.pos.y > 118) once(1, LEAD);
            // Artus geht voraus und wartet am nächsten Punkt
            if (flat(art.pos, PATH[lead]) < 1.6f && lead + 1 < PATHS && flat(me.pos, art.pos) < 11) ++lead;
            const float gap = flat(me.pos, art.pos);
            art.fight = false;
            art.aim = gap > 15 && flat(me.pos, PATH[PATHS - 1]) > flat(art.pos, PATH[PATHS - 1]) ? art.pos : grounded(PATH[lead]);
            if (art.speed < .2f) art.yaw = wrap(art.yaw + clamp(wrap(angle(art.pos, me.pos) - art.yaw), -3 * dt, 3 * dt));
            if (lineTime <= 0) for (int k = 0; k < TALK_COUNT; ++k) if (flat(me.pos, {TALKS[k].x, TALKS[k].y}) < TALKS[k].reach) once(16 + k, TALK[k]);
            if (random() < dt * .10f) sound(random() < .5f ? CLASH : CREAK, {SMITHY.x, SMITHY.y, 6}, .7f);
            if (flat(me.pos, TABLE) < 10.2f) enterCity(FEAST);
            break;
        }
        case FEAST: {
            me.health = 100;
            art.aim = grounded(TABLE + Vec{-3.9f, .5f});
            art.fight = false;
            if (art.speed < .2f) art.yaw = wrap(art.yaw + clamp(wrap(angle(art.pos, me.pos) - art.yaw), -3 * dt, 3 * dt));
            if (stageTime > 1.5f) once(2, TABLE_1);
            if (stageTime > 7.5f) once(3, TABLE_2);
            if (stageTime > 11) once(4, TABLE_3);
            if (stageTime > 17) once(5, TABLE_4);
            if (stageTime > 21.5f) {
                if (stageTime - dt <= 21.5f) { sound(BELLS, CHURCH, 1); shake = .5f; }
                black = fminf(black + dt * 1.6f, 1);
            }
            if (stageTime > 23) { const float h = me.health; beginCity(ALARM); me.health = h; }
            break;
        }
        case ALARM: {
            if (stageTime > 5) once(6, RUSH);
            if (stageTime > 11) once(7, INCOMING);
            if (int(stageTime / 7) != int((stageTime - dt) / 7)) sound(BELLS, CHURCH, 1);
            art.aim = grounded(target() + Vec{1.5f, 0});
            art.aim.z = LEVEL;
            for (int k = 0; k < 5; ++k) if (living(foe[k])) { foe[k].fight = false; foe[k].rally = false; foe[k].aim = {112.f + k * 15 + (k == 2 ? 3 : 0), 98, LEVEL}; }
            me.health = fmaxf(me.health, 25);
            if (stageTime < 1.5f && !charging) {            // Bürger fliehen die Hauptstraße herauf
                charging = true;
                for (int k = OURS; k < ARTUS; ++k) {
                    Soldier &f = foe[k];
                    f = Soldier{};
                    f.who = ENEMY; f.kind = Soldier::FOLK; f.active = f.ours = true; f.health = 100;
                    f.woman = k & 1;
                    f.look = uint8_t(k);
                    f.phase = random();
                    f.pos = grounded(Vec{146.f + (k % 3) * 1.4f, 172.f + (k - OURS) * 3.2f});
                }
            }
            if (upstairs(me.pos)) enterCity(RAMPART);
            break;
        }
        case RAMPART: {
            if (stageTime > 7) once(8, LADDER_UP);
            if (felled > 5) once(9, HOLD);
            points -= dt;
            for (int k = 0; k < FOES; ++k) if (living(foe[k]) && foe[k].kind != Soldier::FOLK && foe[k].climb <= 0) {
                Soldier &f = foe[k];
                f.fight = true;
                f.aim = f.ours ? Vec{k == ARTUS ? me.pos.x + 2.4f : 112.f + k * 15 + (k == 2 ? 3 : 0), 98.4f, LEVEL} : me.pos;
            }
            if (stageTime > 5 && points <= 0) {
                points = 1.5f;
                int best = -1;                              // eine Leiter in der Nähe des Spielers
                float least = 60;
                for (int k = 0; k < LADDERS; ++k) if (ladder[k] >= 1) {
                    const float d = fabsf(LADDER[k].x - me.pos.x) + random() * 26;
                    if (d < least) { least = d; best = k; }
                }
                if (best >= 0 && them < 5 && felled + them < 17) if (const int k = enemy({LADDER[best].x + random() * .3f, 93.2f}, kindOf()); k >= 0) { foe[k].climb = 1; foe[k].fight = false; }
                if (us < 4) if (const int k = spare(0, 5); k >= 0) enroll(k, landing(k & 1), true, Soldier::SWORD);
            }
            if (random() < dt * .5f) rain({me.pos.x + random() * 50 - 25, 97, LEVEL + 1.7f}, grounded({me.pos.x + random() * 60 - 30, 62.f + random() * 16}), 8, random() < .6f);
            else if (random() < dt * .3f) rain(grounded({me.pos.x + random() * 40 - 20, 58}), grounded({me.pos.x + random() * 40 - 20, 116}) + Vec{0, 0, 5}, 8, true);
            if (random() < dt * 1.2f) { Extra &e = extra[int(random() * EXTRAS) % EXTRAS]; if (e.active && e.fall <= 0) e.fall = .01f; }
            if (felled >= 14) enterCity(BREACH);
            if (!upstairs(me.pos) && me.pos.z < 4) me.health = fmaxf(me.health, 10);
            break;
        }
        case BREACH: {
            if (stageTime > 5 && !gateBroken) {             // Mabon sprengt das Tor
                gateBroken = true;
                gate = 1;
                for (int k = 0; k < 3; ++k) explode({GATE.x - 1.5f + k * 1.5f, GATE.y + 1 - k, 3.f + k}, 3.2f);
                for (int k = 0; k < 10; ++k) smoke({GATE.x + random() * 5 - 2.5f, GATE.y + 2 + random() * 3, 2 + random() * 3}, {random() * 4 - 2, 3 + random() * 5, 2 + random() * 3}, 3, 1.6f, 0xff3a3432);
                shake = 1;
                shed({GATE.x - 3, GATE.y + 3.6f, 2.2f}, 1.4f);
                shed({GATE.x + 3.2f, GATE.y + 5, 2.2f}, 1.2f);
            }
            if (stageTime > 6.5f) once(10, GATE_GONE);
            const bool there = flat(me.pos, MARKET) < 13;
            if (there) once(11, STAND);
            if (gateBroken && stageTime > 9) {
                points -= dt;
                if (points <= 0 && them < (there ? 6 : 4) && felled < 14 + 14) {
                    points = there ? 1.1f : 2.2f;
                    // sie kommen dort heran, wo die Flut gerade steht
                    Vec at{144 + random() * 2 - 1, 104};
                    float least = 1e9f;
                    for (int k = 0; k < 90; ++k) if (const Extra &e = extra[k]; e.active && e.pos.y > 101 && openAt(e.pos)) { const float d = flat(e.pos, me.pos); if (d > 10 && d < least) { least = d; at = e.pos; } }
                    enemy(at, kindOf());
                }
                if (us < 4) if (const int k = spare(0, OURS); k >= 0 && random() < dt * .6f) enroll(k, {150.5f, 176}, true, random() < .3f ? Soldier::PIKE : Soldier::SWORD);
            }
            for (int k = 0; k < FOES; ++k) if (living(foe[k]) && foe[k].kind != Soldier::FOLK && foe[k].climb <= 0) {
                Soldier &f = foe[k];
                f.fight = true;
                f.rally = !f.ours || k == ARTUS;
                f.aim = f.rally ? me.pos + Vec{sinf(f.phase * 9), cosf(f.phase * 7)} * 1.5f : grounded(MARKET + Vec{(k - 3) * 2.3f, -5});
            }
            if (there && stageTime > 14 && int(stageTime / 9) != int((stageTime - dt) / 9)) once(12, BURNS);
            if (felled >= 14 + 13 && there) enterCity(STREET);
            break;
        }
        case STREET: {
            points -= dt;
            if (points <= 0 && them < 5 && felled < 12) {
                points = 1.6f;
                Vec at{145, 140};
                float least = 1e9f;
                for (int k = 0; k < 90; ++k) if (const Extra &e = extra[k]; e.active && e.pos.y > 101 && openAt(e.pos)) { const float d = flat(e.pos, me.pos); if (d > 9 && d < least) { least = d; at = e.pos; } }
                enemy(at, kindOf());
            }
            for (int k = 0; k < FOES; ++k) if (living(foe[k]) && foe[k].kind != Soldier::FOLK) {
                Soldier &f = foe[k];
                f.fight = true;
                f.rally = !f.ours || k == ARTUS;
                f.aim = k == ARTUS ? me.pos + heading(me.yaw + 2.5f) * 2.5f : f.ours ? grounded(KEEP_GATE + Vec{(k - 3) * 1.5f, 6}) : me.pos;
            }
            if (me.pos.y > KEEP_GATE.y + 5) {               // die Flügel fallen zu
                black = 0;
                if (flat(art.pos, me.pos) > 6 || art.pos.y < KEEP_GATE.y + 2) art.pos = grounded({KEEP_GATE.x - 1.5f, KEEP_GATE.y + 3.4f});
                if (squad[WHITLOCK].pos.y < KEEP_GATE.y + 2) squad[WHITLOCK].pos = grounded({KEEP_GATE.x + 1.5f, KEEP_GATE.y + 3});
                enterCity(COURT);
            }
            break;
        }
        case COURT: {
            Soldier &m = foe[HIGH];
            if (stageTime > 6) once(13, MIRROR);
            art.aim = me.pos + heading(me.yaw + 2.2f) * 4;
            for (int k = OURS; k < ARTUS; ++k) if (living(foe[k])) foe[k].aim = me.pos;
            if (m.health < 90) { m.health = 90; enterCity(MERLIN); }
            break;
        }
        case MERLIN: {
            Soldier &m = foe[HIGH], &old = foe[0];
            me.health = fmaxf(me.health, 60);
            art.aim = grounded(RIFT + Vec{-7, -3});
            art.fight = false;
            if (stageTime < 4) shake = fmaxf(shake, .25f);
            if (stageTime > 4 && !old.active) {             // ein weißer Blitz, dann steht er da
                Vec at = mix(me.pos, m.pos, .4f);
                world.push(at, .6f);
                enroll(0, at, true, Soldier::MAGE);
                old.yaw = angle(at, m.pos);
                merlin = 1;
                flare = 1;
                sound(TEARING, at, 1);
                blast[nextBlast++ % BLASTS] = {old.pos + Vec{0, 0, 1.4f}, 0, 2.2f};
                say(STAFF);
            }
            if (stageTime > 9 && m.health > 0) {
                once(14, GONE);
                if (stageTime > 11.5f) {
                    m.health = 0;
                    m.side = 1;
                    explode(m.pos + Vec{0, 0, 1.2f}, 2.4f);
                    sound(SCREAM, m.pos, 1);
                }
            }
            if (stageTime > 13.5f) { freed = true; tearSize = approach(tearSize, 1, dt * .4f); if (stageTime - dt <= 13.5f) sound(TEARING, RIFT, 1); }
            if (stageTime > 15) once(15, AFTER);
            if (stageTime > 21) once(24, WAY);
            if (stageTime > 27) once(25, FAREWELL);
            if (stageTime > 33) once(26, GO);
            if (freed && stageTime > 27) {
                white = clamp(1 - (flat(me.pos, RIFT) - 2) / 7, 0, 1);
                if (flat(me.pos, RIFT) < 2.2f) enterCity(DONE);
            }
            break;
        }
        default: break;
    }
}
