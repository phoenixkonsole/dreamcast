// Rules after the original (Combat/ of the source that EA published), values from its objects.ddb and armor.ini.
// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_game.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>

Match match;

namespace {
constexpr float kCreditsPerSecond = 2, kHead = 5;
constexpr int kWarheads = 29;
enum { FLESH, KEVLAR, STRUCTURE, MCT };
// The big guns, from the scripts of the original (Toolkit.cpp): who stands at their foot is safe.
constexpr float kFoot[2] = {20, 15}, kFootMissile = 30, kReach[2] = {90, 150}, kCharge = 2, kPause = 2;       // guard tower, obelisk
}

float scale(int armour, int warhead) { return game.armour[armour * kWarheads + warhead]; }

void hurt(Actor &a, float damage, int warhead, int by) {
    if (!a.active || a.dead > 0) return;
    if (damage < 0) {                       // repair gun: health first
        float heal = -damage * scale(FLESH, warhead), most = a.kind().health;
        float part = smaller(heal, most - a.health);
        a.health += part;
        a.armour = smaller(a.kind().armour, a.armour + heal - part);
        return;
    }
    if (by >= 0 && by < match.count && by != int(&a - match.actors) && match.actors[by].team == a.team) return;
    float shield = damage * scale(KEVLAR, warhead);
    a.sinceHurt = 0;
    if (shield <= a.armour) { a.armour -= shield; return; }
    float left = damage * (1 - (shield > 0 ? a.armour / shield : 0));
    a.armour = 0;
    a.health -= left * scale(FLESH, warhead);
    if (by >= 0 && a.enemy < 0) a.enemy = by;
    if (a.health > 0) return;
    a.health = 0;
    a.dead = .001f;
    ++a.deaths;
    a.death = int(random01() * 6);
    event(EV_SOUND, SND_DEATH1 + int(random01() * 3), int(&a - match.actors), a.body.at);
    const char *victim = a.bot ? "bot" : "you";
    if (by >= 0 && by < match.count && by != int(&a - match.actors)) {
        Actor &k = match.actors[by];
        ++k.kills;
        k.score += 100;
        k.credits += 100;
        match.score[k.team] += 100;
        if (!k.bot) say("You killed a %s %s", a.team == GDI ? "GDI" : "Nod", a.kind().name);
        else if (!a.bot) say("A %s %s killed you", k.team == GDI ? "GDI" : "Nod", k.kind().name);
    } else if (by <= -10) {                 // the guard tower or the obelisk: counts for the team
        match.score[1 - a.team] += 100;
        if (!a.bot) say("The %s killed %s", game.buildings[-10 - by].name, victim);
    }
}

namespace {
void lose(int number) {
    BuildingState &b = match.buildings[number];
    const BuildingData &d = game.buildings[number];
    b.alive = false;
    b.health = 0;
    say("%s %s destroyed", d.team == GDI ? "GDI" : "Nod", d.name);
    event(EV_SPEECH, d.lost[match.actors[match.player].team == d.team ? 0 : 1], -1, d.console);
    for (int i = 0; i < 6; ++i) {
        Vec at = {d.low.x + (d.high.x - d.low.x) * random01(), d.low.y + (d.high.y - d.low.y) * random01(), d.low.z + (d.high.z - d.low.z) * random01() * .7f};
        event(EV_BLAST, 12, -1, at);
    }
    bool left[2] = {false, false};
    for (int i = 0; i < kBuildings; ++i) if (match.buildings[i].alive) left[game.buildings[i].team] = true;
    bool power[2] = {match.buildings[2].alive, match.buildings[7].alive};
    if (number == 2 || number == 7) event(EV_SOUND, SND_POWERDOWN, -1, d.console);
    for (int i = 0; i < kBuildings; ++i) match.buildings[i].power = power[game.buildings[i].team];
    if (!left[d.team] && match.winner < 0) { match.winner = 1 - d.team; match.over = .01f; }
}

}

// "near": 0..1 how close the hit is to the master control terminal
void damageBuilding(int number, float damage, int warhead, Vec at, int by) {
    BuildingState &b = match.buildings[number];
    const BuildingData &d = game.buildings[number];
    if (!b.alive) return;
    bool own = by >= 0 && by < match.count && match.actors[by].team == d.team;
    if (own != (damage < 0)) return;        // no harm to the own ones, no help for the others
    Vec away = at - d.console;
    away.z -= .8f;
    float change = damage * scale(length(away) < 1.3f ? MCT : STRUCTURE, warhead);
    float before = b.health;
    b.health = smaller(d.health, b.health - change);
    if (by >= 0 && by < match.count) {
        Actor &a = match.actors[by];
        float worth = fabsf(before - b.health);
        a.score += int(worth);
        match.score[a.team] += worth;
        a.credits += worth * .5f;
    }
    if (change > 0) {
        if (match.time - b.warned > 30) {
            b.warned = match.time;
            event(EV_SPEECH, d.attacked[match.actors[match.player].team == d.team ? 0 : 1], -1, d.console);
            if (match.actors[match.player].team == d.team) say("%s under attack", d.name);
        }
        if (b.health <= 0) lose(number);
    }
}

void blast(const Weapon &w, int number, Vec at, int by, int direct) {
    event(EV_BLAST, number, by, at);
    if (w.blastRadius <= 0) return;
    rideBlast(w, at, by, -1);
    for (int i = 0; i < match.count; ++i) {
        Actor &a = match.actors[i];
        if (!a.active || a.dead > 0 || i == direct || a.ride >= 0) continue;
        Vec middle = a.body.at + Vec{0, 0, .9f};
        float far = length(middle - at);
        if (far > w.blastRadius || worldRay(at, middle, SOLID_SHOT)) continue;
        hurt(a, w.blastDamage * (1 - far / w.blastRadius) * (i == by ? .5f : 1), w.blastWarhead, by);
    }
}

namespace {
// Which soldier is hit first? The body is a line with a radius.
int hitActor(Vec from, Vec to, int except, float &part, bool &head) {
    int best = -1;
    Vec d = to - from;
    float far = dot(d, d);
    if (far < 1e-6f) return -1;
    for (int i = 0; i < match.count; ++i) {
        const Actor &a = match.actors[i];
        if (!a.active || a.dead > 0 || i == except || a.ride >= 0) continue;
        Vec m = a.body.at - from;
        float t = clamp((m.x * d.x + m.y * d.y) / larger(d.x * d.x + d.y * d.y, 1e-6f), 0, 1);
        Vec p = from + d * t;
        float x = p.x - a.body.at.x, y = p.y - a.body.at.y, z = p.z - a.body.at.z, tall = a.crouched ? 1.25f : 1.8f;
        if (x * x + y * y > .32f * .32f || z < 0 || z > tall || t >= part) continue;
        if (z > tall - .28f && x * x + y * y > .17f * .17f) continue;       // beside the head
        part = t;
        best = i;
        head = z > tall - .28f;
    }
    return best;
}

}

Vec spread(Vec d, float angle) {
    Vec side = unit(cross(d, {0, 0, 1})), up = cross(side, d);
    float r = angle * sqrtf(random01()), a = 2 * kPi * random01();
    return unit(d + side * (r * cosf(a)) + up * (r * sinf(a)));
}

Shot *launch(int weapon, int by, Vec from, Vec direction) {
    const Weapon &w = game.weapons[weapon];
    for (Shot &s : match.shots) {
        if (s.used) continue;
        s = {weapon, by, from, direction * w.speed, w.fuse > 0 ? w.fuse : w.range / w.speed, true, false, 0, {0, 0, 0}, -1};
        return &s;
    }
    return nullptr;
}

void ray(int weapon, int by, Vec from, Vec direction, int ignore) {
    const Weapon &w = game.weapons[weapon];
    Hit hit;
    Vec to = from + direction * w.range;
    float part = worldRay(from, to, SOLID_SHOT, &hit, ignore) ? hit.part : 1.f;
    bool head = false, solid = part < 1;
    int who = hitActor(from, to, by, part, head), ride = rideHit(from, to, by >= 0 ? match.actors[by].ride : -1, part);
    Vec at = from + (to - from) * part;
    if (weapon == OBELISK) event(EV_LASER, weapon, by, from, at);
    else event(EV_SHOT, weapon, by, from, at);
    if (ride >= 0) {
        rideHurt(ride, w.damage, w.warhead, by);
        event(EV_IMPACT, weapon, by, at, unit(from - to));
    } else if (who >= 0) {
        bool friendly = by >= 0 && match.actors[by].team == match.actors[who].team;
        if (friendly != (w.damage < 0)) return;
        hurt(match.actors[who], w.damage * (head && w.damage > 0 ? kHead : 1), w.warhead, by);
        event(EV_HIT, weapon, by, at);
    } else if (solid) {
        if (hit.owner) damageBuilding(hit.owner - 1, w.damage, w.warhead, at, by);
        event(EV_IMPACT, weapon, by, at, hit.normal);
    }
    if (weapon == OBELISK) blast(w, weapon, at, by, who);
}

namespace {
void fire(Actor &a, int me) {
    const int number = a.weapons[a.hand];
    const Weapon &w = a.weapon();
    a.ready = 1 / w.rate;
    if (w.clip > 0) --a.clip[a.hand];
    a.sinceFire = 0;
    Vec from = a.eye(), direction = ahead(a.yaw, a.pitch);
    if (number == TIMED_C4) {
        a.ready = 1.2f;
        a.stock[a.hand] = 0;
        launch(number, me, from, direction);
        event(EV_SOUND, SND_PLANT, me, from);
        return;
    }
    if (w.fireSound >= 0 && (!burns(number) || a.clip[a.hand] % 3 == 0)) event(EV_SOUND, w.fireSound, me, from);
    int count = w.count > 1 ? int(w.count) : 1;
    bool slow = w.speed < 120 && !burns(number);
    if (number == FLAMES) event(EV_FLAME, number, me, from, direction);
    for (int i = 0; i < count; ++i) {
        Vec d = w.spread > 0 ? spread(direction, w.spread) : direction;
        if (slow) launch(number, me, from + d * .3f, d);
        else ray(number, me, from, d, 0);
    }
}

void equip(Actor &a) {
    const Soldier &s = game.soldiers[a.soldier];
    a.weapons[0] = s.weapon; a.weapons[1] = PISTOL; a.weapons[2] = TIMED_C4;
    a.hand = 0;
    for (int i = 0; i < 3; ++i) {
        const Weapon &w = game.weapons[a.weapons[i]];
        a.clip[i] = w.clip;
        a.stock[i] = i == 2 ? 0 : w.most;
    }
    a.health = s.health; a.armour = s.armour;
    a.reloading = 0; a.entering = .4f; a.ready = 0; a.sinceFire = 9;
}

void start(Actor &a) {
    const Soldier &s = game.soldiers[a.wanted];
    // without the barracks only the simple soldiers remain
    if (s.price && (a.credits < s.price || !match.buildings[a.team == GDI ? 1 : 6].alive)) a.wanted = a.team == GDI ? 0 : 7;
    a.credits -= game.soldiers[a.wanted].price;
    a.soldier = a.wanted;
    if (a.kind().price) a.wanted = a.team == GDI ? 0 : 7;       // paid for once
    const Start *best = nullptr;
    float most = -1;
    for (const Start &p : game.starts) {
        if (p.team != a.team) continue;
        float least = 40;
        for (int i = 0; i < match.count; ++i) {
            const Actor &o = match.actors[i];
            if (o.active && o.dead <= 0 && &o != &a) least = smaller(least, length(o.body.at - p.at));
        }
        float value = smaller(least, 6) + random01() * 5;
        for (int i = 0; i < kBuildings; ++i)
            if (game.buildings[i].team == a.team && !match.buildings[i].alive && length(game.buildings[i].console - p.at) < 20) value -= 4;
        if (value > most) { most = value; best = &p; }
    }
    a.body = {best->at + Vec{0, 0, .1f}, {0, 0, 0}, false, 1.8f};
    a.yaw = best->yaw; a.pitch = 0;
    a.dead = 0; a.active = true; a.crouched = false; a.ride = a.prey = -1; a.guest = false;
    a.enemy = -1; a.goal = -1; a.stuck = 0; a.plan = 0; a.sinceHurt = 9; a.think = 0; a.planTime = 0;
    equip(a);
    if (!a.bot) event(EV_SOUND, SND_SPAWN, -1, a.body.at);
}

void control(Actor &a, const Input &in, float dt) {
    int me = int(&a - match.actors);
    a.yaw = turned(in.yaw);
    a.pitch = clamp(in.pitch, -1.45f, 1.45f);
    a.crouched = in.crouch;
    a.body.height = a.crouched ? 1.25f : 1.8f;
    float f = clamp(in.forward, -1, 1), s = clamp(in.side, -1, 1), l = sqrtf(f * f + s * s);
    if (l > 1) { f /= l; s /= l; }
    float speed = a.kind().speed * (a.crouched ? .45f : 1);
    float c = cosf(a.yaw), n = sinf(a.yaw);
    Vec go = {(c * f + n * s) * speed, (n * f - c * s) * speed, 0};
    float hold = a.body.ground ? clamp(dt * 12, 0, 1) : clamp(dt * 1.2f, 0, 1);
    a.body.speed.x += (go.x - a.body.speed.x) * hold;
    a.body.speed.y += (go.y - a.body.speed.y) * hold;
    if (in.jump && a.body.ground && !a.crouched) { a.body.speed.z = 5.5f; a.body.ground = false; a.body.at.z += .02f; }
    bool ground = a.body.ground;
    float falling = a.body.speed.z;
    worldMove(a.body, dt);
    ridePush(a);
    if (!ground && a.body.ground && falling < -11) hurt(a, (-falling - 11) * 12, 22, me);
    if (a.body.ground) {
        float before = a.walked;
        a.walked += flat(a.body.speed) * dt;
        if (int(before / 2.1f) != int(a.walked / 2.1f) && !a.crouched) event(EV_SOUND, SND_STEP1 + int(random01() * 3), me, a.body.at);
    }
    const Weapon &w = a.weapon();
    a.sinceFire += dt; a.sinceHurt += dt;
    if (a.ready > 0) a.ready -= dt;
    if (a.entering > 0) a.entering -= dt;
    if (a.reloading > 0) {
        a.reloading -= dt;
        if (a.reloading <= 0) {
            int &stock = a.stock[a.hand], wanted = w.clip - a.clip[a.hand];
            if (stock >= 0 && stock < wanted) wanted = stock;
            a.clip[a.hand] += wanted;
            if (stock >= 0) stock -= wanted;
        }
    } else {
        bool empty = w.clip > 0 && a.clip[a.hand] <= 0, more = a.stock[a.hand] != 0;
        if ((in.reload && w.clip > 0 && a.clip[a.hand] < w.clip && more) || (empty && more && a.ready <= 0)) {
            a.reloading = w.reload;
            if (w.reloadSound >= 0) event(EV_SOUND, w.reloadSound, me, a.eye());
        } else if (in.next || (empty && !more && a.ready <= 0)) {
            do a.hand = (a.hand + 1) % 3; while (game.weapons[a.weapons[a.hand]].clip > 0 && !a.clip[a.hand] && !a.stock[a.hand]);
            a.entering = .4f;
            a.ready = 0;
        } else if (in.fire && a.ready <= 0 && a.entering <= 0 && (w.clip <= 0 || a.clip[a.hand] > 0)) fire(a, me);
    }
    // ammunition, repair and health at an own terminal
    int ride = in.use ? rideNear(a) : -1;
    if (ride >= 0) return rideEnter(a, ride);
    if (in.use && gameAtHome(a) && match.time - a.repaired > 5) {
        a.repaired = match.time;
        int hand = a.hand;
        equip(a);
        a.hand = hand;
        if (!a.bot) say("Refilled");
        event(EV_SOUND, SND_AMMO, me, a.eye());
    }
}

void fly(float dt) {
    for (Shot &s : match.shots) {
        if (!s.used) continue;
        const Weapon &w = game.weapons[s.weapon];
        s.left -= dt;
        bool mine = s.weapon == TIMED_C4;
        if (mine && s.stuck) {
            if (int(s.left) != int(s.left + dt)) event(EV_SOUND, SND_BEEP, -1, s.at);
            if (s.left <= 0) {
                if (s.on) damageBuilding(s.on - 1, w.blastDamage, w.blastWarhead, s.at, s.owner);
                blast(w, s.weapon, s.at, s.owner, -1);
                s.used = false;
            }
            continue;
        }
        if (mine) s.speed.z -= 9.8f * dt;
        else s.speed.z -= w.gravity * 9.8f * dt * .5f;
        if (s.aim.z != 0 && w.homing > 0) {                 // a rocket that follows
            if (s.prey >= 0) { const Ride &r = match.rides[s.prey]; if (r.used) s.aim = r.middle(); else s.prey = -1; }
            Vec now = unit(s.speed), wanted = unit(s.aim - s.at), side = wanted - now * dot(now, wanted);
            float off = length(side);
            if (length(s.aim - s.at) < 2 || dot(now, wanted) < 0) s.aim.z = 0;
            else if (off > .001f) s.speed = unit(now + side * (smaller(tanf(w.homing * dt * 1.6f), off) / off)) * w.speed;
        }
        Vec to = s.at + s.speed * dt;
        Hit hit;
        float part = worldRay(s.at, to, SOLID_SHOT, &hit, s.owner <= -10 ? -s.owner - 9 : 0) ? hit.part : 1.f;
        bool solid = part < 1, head = false;
        int who = mine ? -1 : hitActor(s.at, to, s.owner, part, head);
        if (who >= 0 && s.owner >= 0 && match.actors[who].team == match.actors[s.owner].team) who = -1;
        int ride = mine ? -1 : rideHit(s.at, to, s.owner >= 0 ? match.actors[s.owner].ride : -1, part);
        if (ride >= 0) who = -1;
        if (who >= 0 || solid || ride >= 0) {
            Vec at = s.at + (to - s.at) * larger(0, part - .02f) + (who < 0 && ride < 0 ? hit.normal * .05f : Vec{0, 0, 0});
            if (mine) {
                s.at = at;
                s.stuck = true;
                s.on = hit.owner;
                s.speed = hit.normal;
                continue;
            }
            if (ride >= 0) rideHurt(ride, w.damage, w.warhead, s.owner);
            else if (who >= 0) { hurt(match.actors[who], w.damage, w.warhead, s.owner); event(EV_HIT, s.weapon, s.owner, at); }
            else if (hit.owner) {
                damageBuilding(hit.owner - 1, w.damage, w.warhead, at, s.owner);
                damageBuilding(hit.owner - 1, w.blastDamage, w.blastWarhead, at, s.owner);
            }
            blast(w, s.weapon, at, s.owner, -1);
            s.used = false;
            continue;
        }
        s.at = to;
        if (s.left <= 0) { if (mine) s.used = false; else { blast(w, s.weapon, s.at, s.owner, -1); s.used = false; } }
    }
}

// Advanced guard tower and obelisk: only with a power plant.
void defend(int number, float dt) {
    BuildingState &b = match.buildings[number];
    const int me = -10 - number, team = game.buildings[number].team;
    if (!b.alive || !b.power) { b.charge = 0; return; }
    const int kind = number != 0;
    b.ready -= dt;
    if (b.target >= 0) {
        const Actor &t = match.actors[b.target];
        if (!t.active || t.dead > 0 || flat(t.body.at - b.muzzle) < kFoot[kind] || worldRay(b.muzzle, aimAt(t), SOLID_SHOT, nullptr, number + 1)) b.target = -1;
    }
    if (b.target < 0) {
        b.charge = 0;
        if (b.ready > 0) return;
        b.ready = .3f;
        float least = kReach[kind];
        for (int i = 0; i < match.count; ++i) {
            const Actor &a = match.actors[i];
            if (!a.active || a.dead > 0 || a.team == team || (a.ride >= 0 && rideHidden(match.rides[a.ride], match.actors[i ^ 1]))) continue;
            float far = length(a.body.at - b.muzzle);
            if (flat(a.body.at - b.muzzle) < kFoot[kind]) continue;
            if (far < least && !worldRay(b.muzzle, aimAt(a), SOLID_SHOT, nullptr, number + 1)) { least = far; b.target = i; }
        }
        if (b.target < 0) return;
        b.shots = 0;
        b.ready = number == 0 ? .6f : 0;
        if (number != 0) event(EV_SOUND, SND_CHARGE, -1, b.muzzle);
    }
    const Actor &t = match.actors[b.target];
    Vec to = aimAt(t);
    if (number != 0) {                      // the obelisk loads for a moment, then burns
        b.charge += dt;
        if (b.charge < kCharge) return;
        b.charge = 0;
        b.ready = 0;
        event(EV_SOUND, game.weapons[OBELISK].fireSound, -1, b.muzzle);
        ray(OBELISK, me, b.muzzle, unit(to - b.muzzle), number + 1);
        b.target = -1;
        b.ready = kPause;
        return;
    }
    if (b.ready > 0) return;
    const Weapon &w = game.weapons[AGT_GUN];
    Vec d = unit(to + t.body.speed * (length(to - b.muzzle) / 400) - b.muzzle);
    event(EV_SOUND, w.fireSound, -1, b.muzzle);
    ray(AGT_GUN, me, b.muzzle, spread(d, w.spread * 2), number + 1);
    // It has four of these guns; in a small match all of them hit, in a large one the teams are busy elsewhere.
    ++b.shots;
    b.ready = (b.shots % 8 ? 1 : 2) / (w.rate * clamp(24.f / match.count, 1, 4));
    if (b.shots % 16 == 1 && flat(t.body.at - b.muzzle) > kFootMissile) {
        if (Shot *s = launch(AGT_MISSILE, me, b.muzzle, d)) { s->aim = to; s->prey = t.ride; }
        event(EV_SOUND, game.weapons[AGT_MISSILE].fireSound, -1, b.muzzle);
    }
}
}

namespace { uint32_t seed = 12345; }
void randomStart(unsigned from) { seed = from; }
float random01() {
    seed = seed * 1664525 + 1013904223;
    return (seed >> 8 & 0xffff) / 65536.f;
}

void event(int kind, int number, int who, Vec from, Vec to) {
    if (match.eventCount < kEvents) match.events[match.eventCount++] = {kind, number, who, from, to};
}

void say(const char *format, ...) {
    char *to = match.text[match.texts++ & 7];
    va_list list;
    va_start(list, format);
    vsnprintf(to, sizeof(match.text[0]), format, list);
    va_end(list);
}

bool gameHome(Vec at, int team) {
    for (const BuildingData &d : game.buildings) if (d.team == team && flat(d.console - at) < 45) return true;
    return false;
}

bool gameAtHome(const Actor &a) {
    for (int i = 0; i < kBuildings; ++i) {
        const BuildingData &d = game.buildings[i];
        if (d.team != a.team || !match.buildings[i].alive) continue;
        Vec p = a.body.at;
        if (p.x > d.low.x && p.x < d.high.x && p.y > d.low.y && p.y < d.high.y && length(p - d.console) < 18) return true;
    }
    return false;
}

bool gameBuy(Actor &a, int soldier) {
    const Soldier &s = game.soldiers[soldier];
    if (s.team != a.team || (s.price && !match.buildings[a.team == GDI ? 1 : 6].alive)) return false;
    a.wanted = soldier;
    if (a.dead > 0 || !a.active || !gameAtHome(a)) return true;
    if (a.credits < s.price) return false;
    a.credits -= s.price;
    a.soldier = soldier;
    if (s.price) a.wanted = a.team == GDI ? 0 : 7;
    equip(a);
    return true;
}

Vec aimAt(const Actor &a) { return a.ride >= 0 ? match.rides[a.ride].middle() : a.body.at + Vec{0, 0, a.crouched ? .8f : 1.2f}; }

bool sees(const Actor &a, const Actor &b) {
    if (b.ride >= 0 && rideHidden(match.rides[b.ride], a)) return false;
    return !worldRay(a.eye(), aimAt(b), SOLID_SHOT);
}

Actor *gameAim(const Actor &a, float far, int &building, int &ride) {
    Vec from = a.eye(), to = from + ahead(a.yaw, a.pitch) * far;
    Hit hit;
    float part = worldRay(from, to, SOLID_SHOT, &hit) ? hit.part : 1.f;
    building = part < 1 ? hit.owner - 1 : -1;
    bool head;
    int who = hitActor(from, to, int(&a - match.actors), part, head);
    ride = rideHit(from, to, a.ride, part);
    if (ride >= 0) {
        building = -1;
        if (match.rides[ride].driver >= 0) return &match.actors[match.rides[ride].driver];
        return nullptr;
    }
    if (who < 0) return nullptr;
    building = -1;
    return &match.actors[who];
}

void gameStart(int team, int perTeam, int skill, float minutes) {
    memset(static_cast<void *>(&match), 0, sizeof(match));
    match.count = perTeam * 2;
    match.skill = skill;
    match.limit = minutes * 60;
    match.winner = -1;
    match.first = random01() < .5f ? GDI : NOD;
    for (int i = 0; i < kBuildings; ++i) {
        const BuildingData &d = game.buildings[i];
        // the weapons sit at the top, in the middle; those of the guard tower under its roof
        match.buildings[i] = {d.health, true, true, -99, 0, 0, -1, 0, {(d.low.x + d.high.x) / 2, (d.low.y + d.high.y) / 2, d.high.z - (i == 0 ? 6 : 1.5f)}};
    }
    for (int i = 0; i < match.count; ++i) {
        Actor &a = match.actors[i];
        a.team = i % 2 ? 1 - team : team;
        a.bot = i > 0;
        a.wanted = (a.team == GDI ? 0 : 7) + (a.bot ? i / 2 % 4 : 0);
        start(a);
    }
    rideStart();
}

void gameTick(const Input &input, float dt) {
    if (match.winner >= 0) { match.over += dt; return; }
    match.time += dt;
    for (int team = 0; team < 2; ++team) {
        if (!match.buildings[team == GDI ? 3 : 8].alive) continue;
        for (int i = 0; i < match.count; ++i) {
            Actor &a = match.actors[i];
            if (a.team == team) a.credits += kCreditsPerSecond * dt;
        }
    }
    for (int i = 0; i < match.count; ++i) {
        Actor &a = match.actors[i];
        if (a.dead > 0) {
            a.dead += dt;
            a.body.speed.x = a.body.speed.y = 0;
            if (!a.body.ground) worldMove(a.body, dt);
            if (a.dead > kBack) start(a);
            continue;
        }
        Input in = input;
        if (a.bot) { in = {0, 0, a.yaw, a.pitch, false, false, false, false, false, false}; if (a.ride >= 0) rideThink(a, in, dt); else botThink(a, in, dt); }
        if (a.ride >= 0) rideControl(a, in, dt); else control(a, in, dt);
    }
    rideTick(dt);
    fly(dt);
    defend(0, dt);
    defend(5, dt);
    if (match.time > match.limit) {
        match.winner = match.score[GDI] >= match.score[NOD] ? GDI : NOD;
        match.over = .01f;
    }
}
