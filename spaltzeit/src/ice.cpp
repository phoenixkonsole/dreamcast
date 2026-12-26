// Ablauf von Kapitel 3: Landung zwischen den Heeren, Nahkampf, brechendes Eis,
// Zweikampf mit König Morcant, Weg nach Camelot.
#include "game.h"

using namespace ice;

namespace ice {
static float jitter(int a, int b) { const float v = sinf(a * 12.99f + b * 78.23f) * 43758.55f; return v - floorf(v) - .5f; }

Vec corner(int i, int j) {              // der Rand liegt gerade am festen Eis
    const bool x = i > 0 && i < ACROSS, y = j > 0 && j < DOWN;
    return {THIN_X + (i + (x ? jitter(i, j) * .7f : 0)) * SLAB_X, THIN_Y + (j + (y ? jitter(j + 31, i) * .7f : 0)) * SLAB_Y};
}

int slabAt(Vec p) {
    const float u = (p.x - THIN_X) / SLAB_X, v = (p.y - THIN_Y) / SLAB_Y;
    if (u < 0 || v < 0 || u >= ACROSS || v >= DOWN) return -1;
    const int ci = int(u), cj = int(v);
    static constexpr int8_t near[9][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    for (const auto &n : near) {
        const int i = ci + n[0], j = cj + n[1];
        if (i < 0 || j < 0 || i >= ACROSS || j >= DOWN) continue;
        const Vec q[4] = {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)};
        bool in = true;
        for (int k = 0; k < 4 && in; ++k) {
            const Vec a = q[k], b = q[(k + 1) & 3];
            in = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= -1e-3f;
        }
        if (in) return j * ACROSS + i;
    }
    return cj * ACROSS + ci;            // genau auf einer Kante
}
}  // namespace ice

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
constexpr int OURS = 7, NEEDED = 22;            // Plätze 0..6 für Artus' Leute; so viele Gegner bis zum Rückzug

void Game::flash(Vec at) { spark[nextSpark++ % SPARKS] = {at, 0}; }

void Game::enroll(int slot, Vec at, bool ours, Soldier::Kind kind) {
    Soldier &f = foe[slot];
    f = Soldier{};
    f.who = ENEMY;
    f.kind = kind;
    f.active = f.fight = true;
    f.ours = ours;
    f.health = kind == Soldier::KING ? ours ? 900 : 420 : ours ? 95 : 64;
    f.pos = f.aim = grounded(at);
    f.yaw = ours ? PI / 2 : -PI / 2;
    f.phase = random();
    f.cool = .5f + random();
    f.side = random() < .5f ? -1 : 1;
    f.look = act == WAR ? ours && kind == Soldier::MUSKET && slot % 3 : uint8_t(random() * 4);       // zwei von drei Verteidigern sind Bauern
}

void Game::beginIce(Stage s) {
    travel(ICE);
    stage = night::OVER;
    vale = valley::NONE;
    chapter = 3;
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
    town = city::NONE;
    field = war::NONE;
    for (Spark &q : spark) q = Spark{};
    heli = Heli{};
    fires = nextBlast = nextTracer = nextShaft = crumbs = felled = parried = 0;
    shake = flare = heat = white = tearSize = shield = cracks = points = 0;
    charging = false;
    black = 1;
    if (s == LANDING) saidLines = 0;
    for (const Site &q : SITES) if (q.kind == CAMPFIRE) ignite({q.x, q.y}, .8f);
    // Je Scholle der Zeitpunkt, zu dem sie bricht: von der Mitte nach außen
    for (int k = 0; k < SLABS; ++k) {
        const Vec a = corner(k % ACROSS, k / ACROSS), b = corner(k % ACROSS + 1, k / ACROSS + 1);
        crackAt[k] = .25f + flat((a + b) * .5f, {240, 248}) / 17 + random() * .5f;
    }
    if (s > BREAKING) cracks = 60;
    world.lid = {cracks, crackAt};

    me = Player{};
    me.blade = s > CHOOSE;
    const Vec at = s <= CHOOSE ? START : s == MELEE ? Vec{238, 289} : s == RETREAT ? Vec{240, 290} : s == DUEL ? Vec{240, 199} : ice::TRAIL[0] - Vec{0, 6};
    me.pos = grounded(at);
    me.yaw = s == DUEL || s <= MELEE ? PI / 2 : -PI / 2;
    Soldier &w = squad[WHITLOCK];
    w.active = true;
    w.kind = Soldier::AXE;
    w.ours = true;
    w.pos = grounded(at + Vec{1.6f, s <= CHOOSE ? 2.6f : -1.2f});
    w.yaw = s <= CHOOSE ? -1.9f : me.yaw;

    // Fußvolk: Paare, die einander gegenüberstehen, im Ring um die Mitte
    if (s <= BREAKING) for (int k = 0; k < EXTRAS; ++k) {
        const int pair = k / 2;
        const float a = pair * 2.39996f, r = 7 + 47 * sqrtf((pair + .5f) / (EXTRAS / 2));
        Extra &e = extra[k];
        e.active = true;
        e.ours = k & 1;
        e.post = Vec{240 + cosf(a) * r * 1.3f + (k & 1 ? .2f : -.2f), 294 + sinf(a) * r * .80f + (k & 1 ? -.75f : .75f)};
        if (e.post.y < 268) e.post.y += 10;
        e.phase = random();
        e.pos = s == LANDING ? Vec{e.post.x + (random() - .5f) * 6, e.ours ? 254 - random() * 26 : 334 + random() * 30} : e.post;
        e.pos = grounded(e.pos);
    }
    if (s >= MELEE && s <= RETREAT) {
        for (int k = 0; k < 5; ++k) enroll(k, Vec{231.f + k * 4.5f, 285 + (k & 1) * 2.f}, true, k == 3 ? Soldier::PIKE : Soldier::SWORD);
        if (s == MELEE) for (int k = 0; k < 4; ++k) enroll(OURS + k, Vec{231.f + k * 6, 303 + (k & 1) * 2.f}, false, k == 1 ? Soldier::PIKE : k == 2 ? Soldier::AXE : Soldier::SWORD);
    }
    if (s >= DUEL) for (int k = 0; k < 4; ++k) {        // sie halten die Lücke am Ufer
        enroll(k, Vec{226.f + k * 9, 213}, true, k == 2 ? Soldier::PIKE : Soldier::SWORD);
        foe[k].fight = false;
    }
    enroll(ARTUS, s <= CHOOSE ? Vec{229, 262} : s == DUEL ? Vec{246, 196} : at + Vec{-2.4f, 1}, true, Soldier::KING);
    enterIce(s);
}

void Game::enterIce(Stage s) {
    lake = s;
    stageTime = goalTime = 0;
    switch (s) {
        case LANDING:
            sound(HORN, {240, 340}, 1);
            for (int k = 0; k < 2; ++k) enroll(OURS + k, Vec{246.f + k * 5, 326 + k * 4.f}, false, k ? Soldier::AXE : Soldier::SWORD);
            break;
        case CHOOSE: say(ASK); break;
        case MELEE:
            me.blade = true;
            sound(CHEER, SHORE, 1);
            sound(HORN, SHORE, .9f);
            break;
        case RETREAT: {
            say(ice::RIDERS);
            sound(HORN, {240, 350}, 1);
            sound(GALLOP, {240, 350}, 1);
            for (int k = 0; k < RIDERS; ++k) {
                Rider &r = rider[k];
                r = Rider{};
                r.active = true;
                r.king = k == 3;
                r.pos = grounded({219.f + k * 6 + (k & 1), 349.f + (k % 3) * 5 - (r.king ? 7 : 0)});
                r.yaw = -PI / 2;
                r.phase = random();
                r.side = random() < .5f ? -1 : 1;
            }
            me.health = fmaxf(me.health, 80);
            break;
        }
        case BREAKING:
            say(CRACKS);
            cracks = .01f;
            sound(CRACK, {240, 246}, 1);
            shake = 1;
            break;
        case DUEL: {
            enroll(KING, {240, 210.5f}, false, Soldier::KING);
            foe[KING].wet = 1;
            foe[KING].cool = 2.6f;
            foe[ARTUS].fight = false;
            foe[ARTUS].crouch = 1;
            phase = 0;
            me.health = fmaxf(me.health, 100);
            say(TAUNT);
            sound(SHOUT, foe[KING].pos, 1);
            break;
        }
        case ROAD:
            say(WON);
            foe[ARTUS].crouch = 0;
            for (Soldier &f : foe) if (living(f) && !f.ours) f.health = 0;
            for (Extra &e : extra) e.active = false;
            me.health = fmaxf(me.health, 90);
            break;
        case DONE: screen = OUTRO; screenTime = 0; card = 0; break;
        default: break;
    }
}

// ------------------------------------------------------------------ Kämpfer

bool Game::foeAt(int8_t mark, Vec &at) const {
    if (mark == PLAYER) { at = me.pos; return me.health > 0; }
    if (mark == MATE) { at = squad[WHITLOCK].pos; return squad[WHITLOCK].down <= 0; }
    if (mark < 0 || mark >= FOES || !living(foe[mark])) return false;
    at = foe[mark].pos;
    return true;
}

// Wen greift er an? Nahe Gegner zuerst; auf den Spieler gehen höchstens drei zugleich.
int Game::choose(const Soldier &f, int self) const {
    if (self == KING) return PLAYER;
    int best = -1, busy = 0;
    float least = lake == RETREAT || lake == BREAKING ? 5 : 26;
    for (int k = 0; k < FOES; ++k) busy += k != self && living(foe[k]) && foe[k].mark == PLAYER;
    auto consider = [&](int k, Vec at, float bonus) {
        if (act == CITY && !sight(f.pos, at)) return;           // nicht durch Häuser und Mauern
        const float d = flat(at, f.pos) - bonus;
        if (d < least) { least = d; best = k; }
    };
    for (int k = 0; k < FOES; ++k) if (k != self && living(foe[k]) && foe[k].fight && foe[k].climb <= 0 && foe[k].ours != f.ours) {
        int crowd = 0;                                      // nicht alle auf denselben
        for (int q = 0; q < FOES; ++q) crowd += q != self && living(foe[q]) && foe[q].mark == k;
        consider(k, foe[k].pos, k == KING ? -9 : -4.f * crowd);
    }
    if (!f.ours) {
        if (busy < (lake == LANDING || lake == CHOOSE ? 1 : 3)) consider(PLAYER, me.pos, me.blade ? 5 : 0);
        if (me.blade && squad[WHITLOCK].down <= 0) consider(MATE, squad[WHITLOCK].pos, 0);
    }
    return best;
}

void Game::march(Soldier &f, Vec to, float speed, float dt) {
    const float gap = flat(to, f.pos);
    f.speed = approach(f.speed, gap < .4f ? 0 : speed, dt * 10);
    if (f.speed < .05f) return;
    const float a = angle(f.pos, to);
    Vec next = f.pos + heading(a) * fminf(f.speed * dt, gap);
    world.push(next, .4f);
    if (world.height(next.x, next.y) > -.5f && world.passable(f.pos, next)) { f.pos.x = next.x; f.pos.y = next.y; }
    f.phase += f.speed * dt / mix(1.4f, 2.5f, clamp((f.speed - 1.8f) / 3, 0, 1));
    f.phase -= floorf(f.phase);
}

void Game::wounded(Soldier &f, float damage, bool heavy, Vec from, bool mine) {
    const Vec at = f.pos + Vec{0, 0, 1.25f};
    const bool facing = fabsf(wrap(angle(f.pos, from) - f.yaw)) < 1.2f, lord = f.kind == Soldier::KING;
    if (f.guard > .5f && facing && f.stun <= 0 && !heavy) {
        flash(mix(at, from + Vec{0, 0, 1.3f}, .3f));
        sound(random() < .5f ? CLASH : BLOCK, at, .8f);
        return;
    }
    if (lord && f.stun <= 0) damage *= f.ours ? .1f : heavy ? .35f : .2f;      // Platten: erst eine Blöße öffnet ihn
    f.health -= damage;
    f.warn = 1;                                             // zuckt zusammen
    if (heavy && !lord) f.stun = fmaxf(f.stun, .9f);
    if (lord && f.stun <= 0) { flash(at); sound(CLASH, at, .8f); }
    else {
        sound(CUT, at, .9f);
        smoke(mix(at, from + Vec{0, 0, 1.2f}, .25f), {0, 0, -.6f}, .35f, .22f, 0xff7a1410);
    }
    if (f.ours && lord) f.health = fmaxf(f.health, 300);
    if (f.health > 0) return;
    f.health = 0;
    f.side = cosf(angle(f.pos, from) - f.yaw) > 0 ? 1 : -1;
    f.draw = f.swing = f.guard = 0;
    sound(random() < .5f ? AGONY2 : HURT, at, .8f);
    if (!f.ours) { ++felled; if (mine) ++kills; }
}

// Der Hieb kommt an
void Game::strike(Soldier &f, int self) {
    Vec at;
    if (!foeAt(f.mark, at)) return;
    const bool lord = f.kind == Soldier::KING;
    const float reach = f.kind == Soldier::PIKE ? 2.9f : lord ? 2.6f : 2.2f;
    if (flat(at, f.pos) > reach || fabsf(at.z - f.pos.z) > 1.7f || fabsf(wrap(angle(f.pos, at) - f.yaw)) > .8f) { sound(WHOOSH, f.pos, .3f); return; }
    if (f.mark == PLAYER) {
        const Vec clash = mix(eye(), f.pos + Vec{0, 0, 1.4f}, .45f);
        const bool facing = fabsf(wrap(angle(me.pos, f.pos) - me.yaw)) < 1.15f;
        const bool crush = lord && f.cut == 2;              // der Hieb von oben geht durch den Schild
        if (me.guard > .55f && facing) {
            flash(clash);
            shake = fmaxf(shake, .35f);
            me.kick = 1;
            if (me.guarded < .32f) {                        // im letzten Moment gehoben
                ++parried;
                f.stun = lord ? 2.4f : 1.7f;
                f.swing = f.draw = 0;
                me.stamina = fminf(me.stamina + 20, 100);
                sound(CLASH, clash, 1);
                return;
            }
            me.stamina -= crush ? 60 : lord ? 26 : 15;
            sound(BLOCK, clash, 1);
            if (crush) hurt(14);
            if (me.stamina <= 0) { me.stamina = 0; me.stagger = 1; me.guard = 0; }
            return;
        }
        hurt(crush ? 28 : lord ? 17 : f.kind == Soldier::PIKE ? 13 : 11);
        sound(CUT, me.pos, .8f, false);
        shake = fmaxf(shake, .5f);
        return;
    }
    if (f.mark == MATE) {
        Soldier &w = squad[WHITLOCK];
        if (random() < .5f) { flash(mix(w.pos, f.pos, .5f) + Vec{0, 0, 1.4f}); sound(CLASH, w.pos, .6f); return; }
        w.health -= 10;
        w.warn = 1;
        if (w.health <= 0) { w.down = 7; w.draw = w.swing = 0; }
        return;
    }
    Soldier &q = foe[f.mark];
    if (random() < .45f && q.stun <= 0 && self != ARTUS) { flash(mix(q.pos, f.pos, .5f) + Vec{0, 0, 1.4f}); sound(random() < .5f ? CLASH : BLOCK, q.pos, .6f); q.guard = 1; return; }
    wounded(q, self == ARTUS ? 80 : f.ours ? 24 : 15, self == ARTUS, f.pos, false);
}

void Game::fighter(Soldier &f, int self, float dt) {
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    const bool lord = f.kind == Soldier::KING, pike = f.kind == Soldier::PIKE;
    f.cool -= dt;
    f.warn = fmaxf(f.warn - dt * 3, 0);
    const float before = f.swing;
    f.swing = fmaxf(f.swing - dt * (lord ? 1.9f : 2.3f), 0);
    if (before > .62f && f.swing <= .62f) strike(f, self);
    if (f.stun > 0) {
        f.stun -= dt;
        f.speed = approach(f.speed, 0, dt * 14);
        f.draw = f.swing = 0;
        f.guard = approach(f.guard, 0, dt * 8);
        return;
    }
    f.rethink -= dt;
    Vec at;
    if (f.rethink <= 0 || !foeAt(f.mark, at)) { f.mark = f.fight ? int8_t(choose(f, self)) : int8_t(-1); f.rethink = 1 + random(); }
    if (!foeAt(f.mark, at)) {
        f.guard = approach(f.guard, 0, dt * 3);
        f.draw = approach(f.draw, 0, dt * 3);
        f.ready = approach(f.ready, f.fight ? .7f : .25f, dt * 2);
        const float gap = flat(f.aim, f.pos);
        march(f, act == CITY ? steer(f.pos, f.aim, f.rally) : f.aim, gap > 6 ? lake == RETREAT || lake == BREAKING ? 7.f : 5.2f : 2.4f, dt);
        if (f.speed > .3f) face(act == CITY ? angle(f.pos, steer(f.pos, f.aim, f.rally)) : angle(f.pos, f.aim), 6);
        return;
    }
    f.ready = approach(f.ready, 1, dt * 4);
    const float dist = flat(at, f.pos), want = pike ? 2.3f : lord ? 1.9f : 1.6f;
    face(angle(f.pos, at), f.swing > 0 ? 1.5f : f.draw > .6f ? 2.5f : 6);
    if (dist > want + .35f && f.swing <= 0) {
        const bool rush = dist > 7;
        march(f, at, rush ? lord ? 4.6f : 5.3f : lord ? 2.7f : 3.1f, dt);
        if (dist > want + 1.5f) f.draw = approach(f.draw, 0, dt * 3);
        f.guard = approach(f.guard, rush || pike ? 0 : .8f, dt * 4);
        if (dist > want + .9f) return;
    } else {                                                // umkreisen, Abstand halten
        const Vec d = heading(f.yaw), side{-d.y, d.x};
        const float back = dist < want - .5f ? -1.f : 0.f;
        march(f, f.pos + d * (back * 2) + side * (f.side * 1.6f), f.swing > 0 || f.draw > 0 ? .3f : .8f, dt);
    }
    if (f.swing > 0) return;
    if (f.cool <= 0) {                                      // ausholen
        if (f.draw <= 0) f.cut = lord ? uint8_t(random() * 3) % 3 : uint8_t(random() * 2.4f);
        f.guard = approach(f.guard, 0, dt * 7);
        f.draw += dt * (lord ? f.cut == 2 ? 1.05f : 1.7f : 1.75f);
        if (f.draw >= 1) {
            f.draw = 0;
            f.swing = 1;
            sound(WHOOSH, f.pos, .35f);
            // Morcant schlägt in Wut zweimal nach
            const bool chain = lord && !f.ours && f.health < 230 && random() < .45f;
            f.cool = chain ? .1f : (lord ? .9f : 1.1f) + random() * (lord ? .9f : 1.4f);
        }
        return;
    }
    const bool shielded = !pike && sinf(time * 1.7f + f.phase * 3 + self) > (lord ? .2f : -.25f);
    f.guard = approach(f.guard, shielded ? 1 : 0, dt * 5);
    if (random() < dt * .3f) f.side = -f.side;
}

void Game::fighters(float dt) {
    Soldier &w = squad[WHITLOCK];
    for (int k = 0; k < FOES; ++k) {
        Soldier &f = foe[k];
        if (!f.active) continue;
        if (f.health <= 0) {
            if (f.fall <= 0) f.fall = .01f;
            f.fall = fminf(f.fall + dt * 2.2f, 1);
            f.down += dt;
            f.speed = 0;
            if (f.down > 40 || (f.down > 9 && flat(f.pos, me.pos) > 26)) f.active = false;
        } else if (f.kind == Soldier::MUSKET || f.kind == Soldier::OFFICER) musketeer(f, k, dt);
        else if (f.kind == Soldier::FOLK && act == WAR) {       // Ada: geht an ihren Platz und schaut dem Spieler zu
            march(f, f.aim, 3.4f, dt);
            const float to = f.speed > .3f ? angle(f.pos, f.aim) : angle(f.pos, me.pos);
            f.yaw = wrap(f.yaw + clamp(wrap(to - f.yaw), -4 * dt, 4 * dt));
        } else if (f.kind == Soldier::FOLK) folk(f, k, dt);
        else if (f.kind == Soldier::MAGE) mage(f, dt);
        else if (f.climb <= 0) fighter(f, k, dt);
        if (f.climb > 0) continue;
        f.wet = fmaxf(f.wet - dt * .25f, 0);
        if (broken(f.pos)) f.wet = 1;
        f.pos.z = mix(f.pos.z, world.height(f.pos.x, f.pos.y), clamp(dt * 14, 0, 1));
        if (f.health <= 0) continue;
        // niemand steht im anderen
        auto part = [&](Vec q, float room) {
            const float d = flat(f.pos, q);
            if (d >= room || d < 1e-3f) return;
            Vec next = f.pos + (f.pos - q) * ((room - d) / d * .5f);
            next.z = f.pos.z;
            world.push(next, .3f);
            if (world.height(next.x, next.y) > -.5f) { f.pos.x = next.x; f.pos.y = next.y; }
        };
        for (int q = 0; q < FOES; ++q) if (q != k && living(foe[q])) part(foe[q].pos, .95f);
        part(me.pos, 1.15f);
        part(w.pos, .9f);
    }
    w.warn = fmaxf(w.warn - dt * 3, 0);
}

// ------------------------------------------------------------------ Spieler

void Game::melee(const Input &in, float dt) {
    me.stagger = fmaxf(me.stagger - dt, 0);
    const bool tired = me.stamina < 12;
    // Schild: `guarded` misst, wie lange er schon oben ist
    const bool up = in.aim && me.swing <= 0 && me.stagger <= 0;
    me.guarded = up ? me.guarded + dt : 0;
    me.guard = approach(me.guard, up ? 1 : 0, dt * 9);
    if (me.swing <= 0 && !up) me.stamina = fminf(me.stamina + 26 * dt, 100);
    else if (up) me.stamina = fminf(me.stamina + 6 * dt, 100);

    if (me.swing > 0) {
        const float was = me.swing, hit = me.cut == 3 ? .30f : me.cut == 2 ? .42f : .36f;
        me.swing += dt / (me.cut == 3 ? .42f : me.cut == 2 ? .62f : tired ? .60f : .44f);
        if (was < hit && me.swing >= hit) {
            const bool heavy = me.cut == 2, bash = me.cut == 3;
            const float reach = bash ? 2.0f : heavy ? 2.6f : 2.45f, wide = bash ? .7f : heavy ? .55f : .95f;
            int left = heavy || bash ? 1 : 2;
            while (left-- > 0) {                            // der Nächste zuerst
                int best = -1;
                float least = reach;
                for (int k = 0; k < FOES; ++k) {
                    const Soldier &f = foe[k];
                    if (!living(f) || f.ours || f.struck || f.climb > 0 || fabsf(f.pos.z - me.pos.z) > 1.7f) continue;
                    const float d = flat(f.pos, me.pos);
                    if (d < least && fabsf(wrap(angle(me.pos, f.pos) - me.yaw)) < wide) { least = d; best = k; }
                }
                if (best < 0) break;
                Soldier &f = foe[best];
                f.struck = true;
                shake = fmaxf(shake, heavy ? .4f : .22f);
                if (bash) {
                    const bool lord = f.kind == Soldier::KING;
                    f.stun = fmaxf(f.stun, lord ? .5f : 1.3f);
                    f.draw = f.swing = 0;
                    const Vec back = heading(me.yaw) * (lord ? .4f : 1.1f);
                    Vec next = f.pos + back;
                    world.push(next, .4f);
                    if (world.height(next.x, next.y) > -.5f) { f.pos.x = next.x; f.pos.y = next.y; }
                    f.health = fmaxf(f.health - 6, 1);
                    sound(BLOCK, f.pos, 1);
                    flash(mix(eye(), f.pos + Vec{0, 0, 1.3f}, .6f));
                } else wounded(f, heavy ? 74 : 36, heavy, me.pos, true);
            }
            for (Soldier &f : foe) f.struck = false;
        }
        if (me.swing >= 1) me.swing = 0;
        me.held = in.fire;
        return;
    }
    if (me.stagger > 0 || up) { me.load = 0; me.held = in.fire; return; }
    if (in.reload && me.stamina >= 15) { me.cut = 3; me.swing = .01f; me.stamina -= 15; sound(WHOOSH, me.pos, .5f, false); return; }
    // Drücken holt aus, Loslassen schlägt zu; lang gehalten wird es ein Hieb von oben
    if (in.fire) { me.load = me.held || me.load > 0 ? fminf(me.load + dt, .8f) : .001f; me.held = true; return; }
    if (me.load > 0) {
        const bool heavy = me.load > .42f && me.stamina >= 24;
        me.cut = heavy ? 2 : me.cut == 0 ? 1 : 0;
        me.swing = .01f;
        me.stamina = fmaxf(me.stamina - (heavy ? 26 : 9), 0);
        sound(WHOOSH, me.pos, heavy ? .8f : .55f, false);
    }
    me.load = 0;
    me.held = false;
}

// ------------------------------------------------------------------ Reiter und Fußvolk

void Game::ride(float dt) {
    for (int k = 0; k < RIDERS; ++k) {
        Rider &r = rider[k];
        if (!r.active) continue;
        if (r.sink > 0) {                                   // eingebrochen
            r.sink += dt * .24f;
            r.speed = approach(r.speed, 0, dt * 16);
            r.pos = r.pos + heading(r.yaw) * (r.speed * dt);
            r.pos.z = -clamp(r.sink, 0, 1) * 2.6f;
            if (random() < dt * 4 && r.sink < .9f) smoke({r.pos.x + random() - .5f, r.pos.y + random() - .5f, .1f}, {0, 0, 1.6f}, .6f, .5f, 0xffd8e8f0);
            if (r.sink > 1.2f) r.active = false;
            continue;
        }
        r.speed = approach(r.speed, 9.4f, dt * 5);
        // auf den Spieler zu, aber mit weitem Bogen
        const float want = angle(r.pos, {mix(me.pos.x, r.pos.x, .7f), me.pos.y > r.pos.y - 2 ? r.pos.y - 20 : me.pos.y});
        r.yaw = wrap(r.yaw + clamp(wrap(want - r.yaw), -.8f * dt, .8f * dt));
        r.pos = r.pos + heading(r.yaw) * (r.speed * dt);
        const float was = r.phase;
        r.phase += r.speed * dt / 4.3f;
        r.phase -= floorf(r.phase);
        if (r.phase < was && k % 3 == 0) sound(GALLOP, r.pos, .8f);
        r.pos.z = world.height(r.pos.x, r.pos.y);
        if (random() < dt * 5) smoke(r.pos + Vec{0, 0, .2f}, {0, 0, .8f}, .7f, .6f, 0xffe8eef4);
        if (!r.hit && flat(r.pos, me.pos) < 1.7f) { r.hit = true; hurt(46); shake = 1; sound(BLOCK, me.pos, 1, false); }
        for (Soldier &f : foe) if (living(f) && f.ours && f.kind != Soldier::KING && flat(f.pos, r.pos) < 1.3f) { f.health = 0; f.side = -1; sound(AGONY2, f.pos, .7f); }
        const bool gone = broken(r.pos);
        if (gone || (lake == BREAKING && stageTime > 1.6f && r.pos.y < 262 && slabAt(r.pos) >= 0)) {
            if (!gone) crackAt[slabAt(r.pos)] = 0;
            r.sink = .01f;
            sound(SPLASH, r.pos, 1);
            sound(NEIGH, r.pos, k & 1 ? 1 : .7f);
            for (int q = 0; q < 6; ++q) smoke({r.pos.x + random() * 2 - 1, r.pos.y + random() * 2 - 1, .2f}, {random() - .5f, random() - .5f, 3 + random() * 2}, .9f, .7f, 0xffe0f0f8);
        } else if (r.pos.y < 232 && lake != BREAKING) r.speed = 0;
    }
}

// Ein Pfeilhagel über das Feld
void Game::rain(Vec from, Vec to, float wide, bool burning) {
    hail[nextHail++ % HAILS] = {from, to, 0, flat(from, to) / 34 + .6f, wide, burning};
    sound(WHOOSH, mix(from, to, .5f), .7f);
}

void Game::crowd(float dt) {
    const bool clash = lake == CHOOSE || lake == MELEE || (lake == LANDING && stageTime > 7);
    for (int k = 0; k < EXTRAS; ++k) {
        Extra &e = extra[k];
        if (!e.active) continue;
        if (e.sink > 0) { e.sink += dt * .5f; e.pos.z = -e.sink * 2; if (e.sink > 1) e.active = false; continue; }
        if (e.fall > 0) {                                   // liegt eine Weile, dann rückt von hinten einer nach
            e.fall += dt;
            if (broken(e.pos)) { e.sink = .01f; continue; }
            if (e.fall > 26 && clash && flat(e.pos, me.pos) > 14) {
                e.fall = 0;
                e.pos = grounded({e.post.x + random() * 8 - 4, e.ours ? 246 - random() * 6 : 342 + random() * 8});
            }
            continue;
        }
        Vec to = e.post;
        float speed = 5.2f;
        if (lake == RETREAT || lake == BREAKING) {          // die einen fliehen ans Ufer, die anderen setzen nach
            to = e.ours ? Vec{e.post.x < 240 ? 204 - k * .1f : 276 + k * .1f, 214.f + k % 7 * 2} : Vec{e.post.x, lake == BREAKING ? 274.f + k % 9 * 3 : 252.f + k % 5 * 2};
            speed = e.ours ? 6.3f : 4.6f;
        } else if (lake == LANDING && stageTime < 2.5f) speed = 0;
        // um den Spieler bleibt ein Kreis frei, dort fechten die richtigen Kämpfer
        const float close = flat(to, me.pos), room = 7.5f + k % 4;
        if (close < room) to = me.pos + (to - me.pos) * (room / fmaxf(close, .1f));
        const float gap = flat(e.pos, to);
        e.speed = approach(e.speed, gap > .5f ? speed : 0, dt * 8);
        if (e.speed > .1f && gap > .3f) {
            const Vec next = e.pos + (to - e.pos) * (fminf(e.speed * dt, gap) / gap);
            e.pos.x = next.x; e.pos.y = next.y;
            e.phase += e.speed * dt / 2.4f;
        } else {
            e.phase += dt * (.55f + .1f * (k % 5));         // im Gefecht: der Schlagtakt
            if (clash && random() < dt * .011f) {
                e.fall = .01f;
                if (flat(e.pos, me.pos) < 30) sound(random() < .5f ? AGONY2 : HURT, e.pos, .5f);
            }
        }
        e.phase -= floorf(e.phase);
        e.pos.z = world.height(e.pos.x, e.pos.y);
        if (broken(e.pos)) { e.sink = .01f; if (k % 4 == 0) sound(SPLASH, e.pos, .5f); }
    }
    for (Hail &h : hail) h.age += dt;
    if (lake < RETREAT && stageTime > 3 && random() < dt * .22f) {      // beide Heere schießen über die Köpfe
        const bool south = random() < .5f;
        const float x = clamp(me.pos.x + random() * 60 - 30, 190, 290);
        rain(grounded({x, south ? 238.f : 352.f}), grounded({x + random() * 20 - 10, south ? 322.f : 266.f}), 9, false);
    }
}

// Whitlock kämpft mit, sonst läuft er hinterher
void Game::comrade(const Input &in, bool brave, bool scared, float dt) {
    Soldier &w = squad[WHITLOCK];
    if (w.down > 0) {
        w.crouch = approach(w.crouch, 1, dt * 5);
        w.speed = w.draw = 0;
        if ((w.down -= dt) <= 0) w.health = 60;
    } else {
        w.crouch = approach(w.crouch, scared ? .8f : 0, dt * 2);
        const float gap = flat(w.pos, me.pos);
        Vec at;
        const bool fight = brave && gap < 14;
        w.fight = fight;
        if (!fight) w.mark = -1;
        else if (w.rethink <= 0 || !foeAt(w.mark, at)) { w.mark = int8_t(choose(w, -2)); w.rethink = 1; }
        if (fight && foeAt(w.mark, at) && flat(at, w.pos) < 13) { fighter(w, -2, dt); w.pos.z = world.height(w.pos.x, w.pos.y); }
        else {
            w.ready = approach(w.ready, me.blade ? .5f : 0, dt * 2);
            w.draw = w.swing = w.guard = 0;
            w.rethink -= dt;
            follow(w, in, gap > (w.speed > .1f ? 3 : 5) ? gap > 9 ? 6.9f : gap > 5 ? 5 : 2.6f : 0, gap, false, dt);
        }
    }
}

int Game::spare(int from, int to) const {
    for (int k = from; k < to; ++k) if (!foe[k].active) return k;
    int best = -1;
    float old = 5;
    for (int k = from; k < to; ++k) if (foe[k].health <= 0 && foe[k].down > old) { old = foe[k].down; best = k; }
    return best;
}

// ------------------------------------------------------------------ Ablauf

void Game::stepIce(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    if (cracks > 0) cracks += dt;
    world.lid = {cracks, crackAt};
    movePlayer(in, dt);
    if (me.blade) melee(in, dt);
    if (broken(me.pos)) { me.health -= 55 * dt; me.hurt = 1; }      // eiskaltes Wasser
    fighters(dt);
    ride(dt);
    crowd(dt);
    for (Spark &q : spark) q.age += dt;
    // Schlachtlärm aus der Ferne
    if (lake <= RETREAT && stageTime > (lake == LANDING ? 6 : 0) && random() < dt * 3.2f) {
        const float a = random() * 6.28f;
        sound(random() < .75f ? CLASH : random() < .5f ? SHOUT : CHEER, me.pos + heading(a) * (28 + random() * 14), .55f);
    }
    trail();

    Soldier &art = foe[ARTUS], &king = foe[KING];
    comrade(in, me.blade && lake != RETREAT && lake != BREAKING && lake != DUEL, lake == LANDING && stageTime < 4, dt);

    const Vec front = me.pos + heading(me.yaw) * 2;
    switch (lake) {
        case LANDING:
            if (stageTime > 1.5f) once(0, WHERE);
            if (stageTime > 6.2f) once(1, EMPTY);
            if (stageTime > 4 && int(stageTime * .5f) != int((stageTime - dt) * .5f)) sound(SHOUT, {240, 320}, .8f);
            if (stageTime > 11) once(2, ice::CHARGE);
            for (int k = OURS; k < OURS + 2; ++k) if (stageTime > 4.5f && living(foe[k])) foe[k].aim = grounded(me.pos + Vec{k == OURS ? 1.f : -2.f, 1.6f});
            art.aim = stageTime > 5 ? grounded(me.pos + Vec{-2.6f, -1.6f}) : art.pos;
            // wer unbewaffnet dasteht, wird höchstens getroffen, nicht getötet
            me.health = fmaxf(me.health, 35);
            if (stageTime > 15 && !living(foe[OURS]) && !living(foe[OURS + 1])) enterIce(CHOOSE);
            else if (stageTime > 24) { foe[OURS].health = foe[OURS + 1].health = 0; }
            break;
        case CHOOSE: {
            me.health = fmaxf(me.health, 50);
            art.aim = grounded(SWORD + Vec{-1.5f, 1.2f});
            if (flat(art.pos, art.aim) < 1.5f) art.yaw = wrap(art.yaw + clamp(wrap(angle(art.pos, me.pos) - art.yaw), -4 * dt, 4 * dt));
            Soldier &herald = foe[OURS + 2];
            if (!herald.active && stageTime > 3.5f) { enroll(OURS + 2, OFFER + Vec{4, 16}, false, Soldier::PIKE); herald.fight = false; herald.aim = grounded(OFFER); }
            if (stageTime > 6.5f) once(3, HERALD);
            if (stageTime > 12.5f) once(4, DECIDE);
            if (herald.active && flat(me.pos, OFFER) < 4.5f) once(5, REFUSE);
            if (flat(me.pos, SWORD) < 1.7f && stageTime > 3) {
                sound(CLASH, me.pos, .8f, false);
                herald.fight = true;
                herald.aim = herald.pos;
                enterIce(MELEE);
                say(SWORN);
            }
            break;
        }
        case MELEE: {
            if (stageTime > 7) once(6, AXE);
            if (felled > 9) once(7, GOOD);
            int us = 0, them = 0;
            for (int k = 0; k < ARTUS; ++k) if (living(foe[k])) ++(foe[k].ours ? us : them);
            points -= dt;
            if (points <= 0) {
                points = .9f;
                const float off = (random() - .5f) * 30;
                if (them < (felled > 6 ? 6 : 5) && felled + them < NEEDED + 1) {
                    const int k = spare(OURS, ARTUS);
                    if (k >= 0) enroll(k, {clamp(me.pos.x + off, 205, 275), fminf(me.pos.y + 19, 345)}, false, random() < .2f ? Soldier::PIKE : random() < .4f ? Soldier::AXE : Soldier::SWORD);
                } else if (us < 5) {
                    const int k = spare(0, OURS);
                    if (k >= 0) enroll(k, {clamp(me.pos.x + off, 205, 275), fmaxf(me.pos.y - 19, 268)}, true, random() < .25f ? Soldier::PIKE : Soldier::SWORD);
                }
            }
            for (Soldier &f : foe) if (living(f)) f.aim = grounded(f.kind == Soldier::KING ? me.pos - heading(me.yaw) * 2.5f + Vec{1.6f, 0} : front + Vec{sinf(f.phase * 9) * 5, f.ours ? -3.f : 4.f});
            if (felled >= NEEDED) enterIce(RETREAT);
            break;
        }
        case RETREAT:
            if (stageTime > 4) once(8, RUN);
            for (int k = 0; k < FOES; ++k) if (living(foe[k])) {        // alle ans Ufer
                Soldier &f = foe[k];
                f.mark = -1;
                f.fight = !f.ours && f.fight;
                f.aim = f.ours ? grounded({k == ARTUS ? 244.f : 222.f + k * 6, k == ARTUS ? 208.f : 212.f}) : f.pos;
            }
            if (me.pos.y < 222 || (me.pos.y < 236 && rider[3].pos.y < 252)) enterIce(BREAKING);
            break;
        case BREAKING: {
            for (int k = 0; k < SLABS; ++k) if (cracks > crackAt[k] && cracks - dt <= crackAt[k]) {
                const Vec c = (corner(k % ACROSS, k / ACROSS) + corner(k % ACROSS + 1, k / ACROSS + 1)) * .5f;
                if (k % 3 == 0) sound(CRACK, c, .9f);
                for (int q = 0; q < 2; ++q) smoke({c.x + random() * 4 - 2, c.y + random() * 4 - 2, .1f}, {0, 0, 1.6f + random()}, .9f, .9f, 0xffe4f0f6);
            }
            // vor dem Ufer bricht es zuletzt: der Spieler kommt noch hinüber
            if (slabAt(me.pos) >= 0 && stageTime < 2.5f) crackAt[slabAt(me.pos)] = fmaxf(crackAt[slabAt(me.pos)], cracks + .8f);
            for (int k = 0; k < FOES; ++k) if (living(foe[k])) { foe[k].mark = -1; if (slabAt(foe[k].pos) >= 0 && broken(foe[k].pos)) { if (k == ARTUS) foe[k].pos = grounded({244, 214}); else foe[k].health = 0; } }
            if (stageTime > 6.2f) once(9, CLIMBS);
            if (stageTime > 9.5f) enterIce(DUEL);
            break;
        }
        case DUEL: {
            if (stageTime > 6) once(10, HINT);
            for (Soldier &f : foe) if (living(f) && f.ours && f.kind != Soldier::KING) f.aim = f.pos;
            if (king.health < 210 && phase == 0 && king.health > 0) {
                phase = 1;
                say(RAGE);
                sound(SHOUT, king.pos, 1);
                for (int k = 0; k < 2; ++k) if (const int q = spare(OURS, ARTUS); q >= 0) enroll(q, {k ? 257.f : 223.f, 206}, false, k ? Soldier::AXE : Soldier::SWORD);
            }
            if (king.health <= 0 && king.fall >= 1) enterIce(ROAD);
            break;
        }
        case ROAD: {
            // Artus geht voraus und wartet, wenn der Spieler zurückbleibt
            if (stageTime > 8) once(11, WALK);
            int near = 0;
            for (int k = 0; k < TRAILS; ++k) if (flat(ice::TRAIL[k], me.pos) < flat(ice::TRAIL[near], me.pos)) near = k;
            const int next = near + 1 < TRAILS ? near + 1 : TRAILS - 1;
            const float gap = flat(art.pos, me.pos), ahead = flat(ice::TRAIL[TRAILS - 1], me.pos) - flat(ice::TRAIL[TRAILS - 1], art.pos);
            const Vec d = unit(ice::TRAIL[next] - ice::TRAIL[near] + Vec{1e-3f, 0});
            Vec goal = near + 1 < TRAILS ? ice::TRAIL[next] : LOOKOUT + Vec{2.2f, -1.5f};
            // liegt der Punkt schon hinter ihm, nimmt er den übernächsten
            if (flat(art.pos, goal) < 2 && next + 1 < TRAILS) goal = ice::TRAIL[next + 1];
            art.fight = true;
            if (art.mark < 0) art.aim = stageTime < 3 || (gap > 9 && ahead > 0) ? art.pos : grounded(goal + Vec{-d.y, d.x} * 1.2f);
            for (Soldier &f : foe) if (living(f) && f.ours && f.kind != Soldier::KING) f.aim = f.pos;
            if (me.pos.y < 158 && !charging) {              // Versprengte aus Morcants Heer
                charging = true;
                sound(SHOUT, {204, 134}, 1);
                static constexpr Vec at[] = {{197, 131}, {201, 124}, {192, 128}};
                for (int k = 0; k < 3; ++k) enroll(OURS + k, at[k], false, k == 1 ? Soldier::PIKE : k ? Soldier::AXE : Soldier::SWORD);
            }
            if (flat(me.pos, LOOKOUT) < 12) {
                once(12, HOME);
                points += dt;
                if (points > 6.5f) once(13, LIGHT);
                if (points > 13) black = fminf(black + dt * 1.6f, 1);
                if (points > 14.5f) enterIce(DONE);
            } else points = 0;
            break;
        }
        default: break;
    }
}
