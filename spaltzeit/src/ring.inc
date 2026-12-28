// Zeichnen der Ringstadt, Kapitel 9. Gehört in den namenlosen Raum von render.cpp
// und baut auf neon.inc auf: Häuser, Boden und Figuren tragen ihr fertiges Licht aus
// tools/make_ring.py. Hier kommen der Himmel mit dem Ring, die rote Sonne, das Schiff,
// die Massen und der Brand dazu.

constexpr Air RING_AIR{0xffd8a48c, 62, 232, {1.02f, .98f, .92f}, {.94f, .96f, 1.04f}};
constexpr Vec RED_SUN{-.6014f, .4725f, .6443f};         // wie SUN in tools/make_ring.py
Mesh statue9[3], sentry9[3], tower9[2];
inline float steps9(float v, int n) { return int(clamp(v, 0, 1) * n + .5f) / float(n); }
int ringHour(const Game &g) { return 4096 + int(clamp(g.gloom, 0, 1) * 16 + .5f) + 32 * int(clamp(g.blaze, 0, 1) * 16 + .5f) + 1024 * (g.arc == ring::ARENA); }

Air ringAir(const Game &g) {
    Air a = RING_AIR;
    const float d = steps9(g.gloom, 16), b = steps9(g.blaze, 16);
    a.horizon = blend(blend(RING_AIR.horizon, 0xff34303c, d), 0xff5c2c1c, b * .85f);
    a.fog = mix(mix(62, 40, d), 26, b);
    a.far = mix(mix(232, 205, d), 146, b);
    if (g.arc == ring::ARENA) { a.horizon = 0xff141018; a.fog = 20; a.far = 70; }
    return a;
}

void setMood9(const Game &g) {
    const float d = steps9(g.gloom, 16), b = steps9(g.blaze, 16), pit = g.arc == ring::ARENA ? .95f : 1;
    warm8 = 0;
    moody = d > 0 || b > 0;
    moodAll = uint32_t(256 * mix(mix(1, .68f, d), .66f, b) * pit);
    moodS = uint32_t(256 * mix(1, .62f, d));
    moodR = uint32_t(256 * .26f * b);
    moodG = uint32_t(256 * mix(mix(1, .74f, d), .60f, b));
    moodB = uint32_t(256 * mix(1, .60f, b));
}
void mooded9() {                                        // mooded() nimmt G und B ohne die Gesamthelligkeit
    moodG = moodG * moodAll >> 8;
    moodB = moodB * moodAll >> 8;
}

// Das Schiff kommt aus dem Riss im Süden und bleibt vor der Sonne stehen
Vec shipAt(const Game &g) {
    const float k = g.arc == ring::TORN ? smooth(clamp((g.stageTime - 4) / 16, 0, 1)) : 1;
    return mix(g.tear + Vec{0, -40, 30}, view.o + RED_SUN * 420 + Vec{30, -20, 0}, k);
}

ALONE void drawRingSky(const Game &g) {
    loadMatrix(view);
    const float d = clamp(g.gloom, 0, 1), b = clamp(g.blaze, 0, 1), t = g.time, noon = 1 - .86f * d;
    const uint32_t low = air.horizon;
    const struct { float el; uint32_t c; } band[] = {{-.6f, low}, {.02f, low}, {.20f, blend(blend(0xffb87c74, 0xff262434, d), 0xff48241c, b)}, {.60f, blend(blend(0xff564660, 0xff14141f, d), 0xff241418, b)}, {1.55f, blend(blend(0xff28243c, 0xff08080f, d), 0xff0c080c, b)}};
    constexpr int SEG = 20;
    for (int q = 0; q < 4; ++q) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int k = 0; k <= SEG / 2; ++k) for (int e = 0; e < 2; ++e) {
            const float a = 2 * PI * (k + half * SEG / 2) / SEG, el = band[q + 1 - e].el;
            const float near = fmaxf(dot(dirOf(a, el), RED_SUN), 0), lit = near * near * near * .55f * noon;
            uint32_t c = blend(band[q + 1 - e].c, 0xffff9858, lit);
            c = warmed(c, clamp(b * clamp(1 - fabsf(el) * 1.7f, 0, 1) * (.16f + .10f * sinf(a * 5 + t * .4f)) + flash * .3f, 0, 1));
            p[k * 2 + e] = {project(view.o + dirOf(a, el) * 640), 0, 0, c};
        }
        emit(M_SKY, p, SEG + 2);
    }
    // Sterne, sobald die Sonne weg ist
    if (d > .3f) for (int k = 0; k < 70; ++k) {
        const Vec s = dirOf(k * 2.39996f, .16f + 1.3f * (k * 37 % 70) / 70.f);
        if (dot(s, view.f) > .5f) sprite(M_GLOW, s, 500, 2 + (k % 3), uint32_t((d - .3f) * (1 - .6f * b) * (150 + 60 * sinf(t * 2 + k))) << 24 | 0xd0d8ff);
    }
    // Der Ring selbst: ein Band, das vor uns aufsteigt, über den Zenit geht und hinter uns herabkommt
    constexpr int ARC = 16;
    for (int part = 0; part < 4; ++part) for (int night = 0; night < 2; ++night) {
        Point p[2 * ARC / 2 + 2];
        int n = 0;
        float most = -1;
        for (int k = 0; k <= ARC / 2; ++k) {
            const int q = part * ARC / 2 + k, from = q <= ARC ? q : 2 * ARC - q;
            const float rise0 = .02f + (PI / 2 - .02f) * powf(from / float(ARC), 1.5f), e = q <= ARC ? rise0 : PI - rise0, up = sinf(e);
            const Vec c{0, cosf(e), up};
            most = fmaxf(most, dot(c, view.f));
            const float w = .062f / (up + .13f), rise = clamp((up - .02f) * 5, 0, 1), shade = clamp(.5f + 1.4f * sinf(e * 1.7f - .5f), .12f, 1);     // je näher, desto breiter
            const float glow = night ? (.35f + .65f * d) * (1.15f - shade * noon) : shade * noon * .85f;
            const uint32_t a = uint32_t(clamp(glow * rise * (1 - .4f * b), 0, 1) * 255) << 24 | (night ? 0xffe8c0 : 0xffd0b8);
            const float u = e * 1.8f, v0 = night ? .254f : .004f;
            p[n++] = {project(view.o + (c - Vec{w, 0, 0}) * 490), u, v0, a};
            p[n++] = {project(view.o + (c + Vec{w, 0, 0}) * 490), u, v0 + .242f, a};
        }
        if (most > .2f) emit(M_NEON, p, n);
    }
    // Rote Sonne: feste Scheibe mit dunklerem Rand, davor der Glast
    if (dot(RED_SUN, view.f) > .1f && g.arc != ring::ARENA) {
        const Vec r = unit(cross(RED_SUN, {0, 0, 1})), u = cross(r, RED_SUN);
        constexpr float WIDE[] = {0, .085f, .125f, .145f};
        const uint32_t tone[] = {0xffffe2a8, 0xffffc070, 0xfff88838, 0xffd85028};
        for (int q = 0; q < 3; ++q) {
            Point p[34];
            for (int k = 0; k <= 16; ++k) for (int e = 0; e < 2; ++e) {
                const float a = k * (2 * PI / 16);
                p[k * 2 + e] = {project(view.o + (RED_SUN + (r * cosf(a) + u * sinf(a)) * WIDE[q + 1 - e]) * 480), 0, 0, tone[q + 1 - e]};
            }
            emit(M_SKY, p, 34);
        }
        sprite(M_GLOW, RED_SUN, 400, 204, uint32_t(110 * noon) << 24 | 0xff7038);
        sprite(M_GLOW, RED_SUN, 400, 96, uint32_t(120 * noon + 60) << 24 | 0xffa060);
    }
    // Ferne Türme auf dem Ring; vorgezogen, damit der Dunst sie nicht ganz schluckt
    if (g.arc != ring::ARENA) for (int q = 0; q < 30; ++q) {
        const float r1 = fabsf(sinf(q * 12.9898f)) * 43.7585f, r2 = fabsf(sinf(q * 78.233f)) * 24.634f, r3 = fabsf(sinf(q * 39.425f)) * 13.758f;
        const float a = q * (2 * PI / 30) + (r1 - floorf(r1)) * .14f, far = 250 + 230 * (r2 - floorf(r2)), deep = air.fog + (air.far - air.fog) * (.60f + .16f * (r2 - floorf(r2)));
        const Vec o{144 + cosf(a) * far, 140 + sinf(a) * far, 0};
        const float s = 1 + 1.1f * (r3 - floorf(r3)), k = deep / fmaxf(flat(o, view.o), 1);
        if (!visible(o + Vec{0, 0, 32 * s}, 40 * s) || !tower9[1].parts) continue;
        const Vec rel = o - view.o;
        const uint32_t c = moody ? mooded(0xffd0c4bc) : 0xffe8d8cc;
        loadMatrix(view, {k * s, 0, 0}, {0, k * s, 0}, {0, 0, k * s * 1.2f}, view.o + rel * k);
        drawMesh(tower9[1], (c >> 8 & 255) + 1, 9, .35f * b);
        loadMatrix(view);
        if (d > .3f && q % 2) billboard(M_GLOW, view.o + (rel + Vec{0, 0, 74 * s}) * k, 1.4f, uint32_t(200 * d) << 24 | (q % 3 ? 0xffb060 : 0xff5030));
    }
    // Mutterschiff
    if (g.arc >= ring::TORN && g.stageTime > (g.arc == ring::TORN ? 4 : 0) && g.arc != ring::ARENA && mother[0].parts) {
        const Vec rel = shipAt(g) - view.o;
        const float far = length(rel), deep = air.fog + (air.far - air.fog) * .30f, k = deep / far, turn = -1.2f + .02f * t;
        if (visible(view.o + rel, 190)) {
            const float c = cosf(turn), s = sinf(turn), z = 1.7f * k;
            const Vec at = view.o + rel * k, f{c * z, s * z, .10f * z}, l{-s * z, c * z, 0};
            loadMatrix(view, f, l, unit(cross(f, l)) * z, at);
            drawMesh(mother[1], 150, 9, .25f * b);
            loadMatrix(view);
            for (int q = 0; q < 5; ++q) { const float w = q - 2.f; const Vec p = at - f * (62 - w * w * 9) + l * (w * 23); billboard(M_GLOW, p, 15 * z, 0xc050ffc8); billboard(M_GLOW, p, 5 * z, 0xffe8fff8); }
            for (int q = 0; q < 3; ++q) {                // Strahlen tasten die Stadt ab
                const float a = t * .23f + q * 2.1f;
                segment(M_BEAM, at - Vec{0, 0, 3 * z}, at + Vec{cosf(a) * 60, sinf(a) * 60, -deep * .9f}, 5, uint32_t(90 + 30 * sinf(t * 2 + q)) << 24 | 0x60ffc0, 0x0040c090);
            }
        }
    }
}

// Wasser im Brunnen: Bögen aus fallenden Fäden
void fountain9(const ring::Site &s, const Game &g) {
    const Vec o{s.x, s.y, ring::SOIL + 2.05f};
    const uint32_t c = (moody ? mooded(0xffd8e8f0) : 0xffe8f0f0) & 0xffffff;
    for (int k = 0; k < 9; ++k) {
        const float a = k * (2 * PI / 9), w = .85f + .1f * sinf(g.time * 3 + k * 2);
        const Vec d{cosf(a), sinf(a), 0};
        Vec last_ = o + d * .9f;
        for (int q = 1; q < 4; ++q) {
            const float t = q / 3.f;
            const Vec p = o + d * (.9f + .9f * t * w) + Vec{0, 0, .25f * t - 1.9f * t * t};
            segment(M_BEAM, last_, p, .05f + .05f * t, 0x80000000 | c, uint32_t(120 - 25 * q) << 24 | c);
            last_ = p;
        }
    }
    for (int k = 0; k < 3; ++k) { float t = g.time * .9f + k / 3.f; t -= floorf(t); billboard(M_SMOKE, o + Vec{0, 0, .2f + .8f * t - 1.1f * t * t}, .25f + .3f * t, uint32_t((1 - t) * 120) << 24 | c, k + t); }
}

void shuttle9(Vec at, float yaw, float time) {
    const float d = length(at - view.o), c = cosf(yaw) * .088f, i = sinf(yaw) * .088f;
    if (d > air.far || !visible(at, 11)) return;
    hueAt(at);
    loadMatrix(view, {c, i, 0}, {-i, c, 0}, {0, 0, .11f}, at);
    drawMesh(mother[d < 45 ? 1 : 2], 256, 9, glowAt(at.x, at.y));
    loadMatrix(view);
    for (int q = -1; q < 2; ++q) billboard(M_GLOW, at + Vec{-sinf(yaw) * q * 3.4f - cosf(yaw) * 1.5f, cosf(yaw) * q * 3.4f - sinf(yaw) * 1.5f, -1.f}, 2.6f + .3f * sinf(time * 13 + q), 0xb060ffd0);
    billboard(M_GLOW, at, 6, 0x4060ffc0);
}

ALONE void drawRing(const Game &g) {
    using namespace ring;
    loadMatrix(view);
    if (g.arc == ARENA) {                               // Scheinwerfer über der Grube
        for (int k = 0; k < 4; ++k) {
            const float a = k * 1.5708f + .4f;
            const Vec o = PIT + Vec{cosf(a) * 20, sinf(a) * 20, 14}, to = PIT + Vec{2 * sinf(g.time * .7f + k), 2 * cosf(g.time * .6f + k), SOIL};
            segment(M_BEAM, o, to, 2.6f, 0xb070ffc0, 0x0070ffc0);
            billboard(M_GLOW, o, 3, 0xffb0ffe0);
        }
        return;
    }
    const Vec s{STATUE.x, STATUE.y, SOIL + 1.6f};
    if (const float d = flat(s, view.o); d < air.far && visible(s + Vec{0, 0, 4.5f}, 5.5f) && !hidden(s, 1.6f, 9)) vehicle(statue9[d < 18 * ease ? 0 : d < 45 * fmaxf(ease, .5f) ? 1 : 2], s, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}, 1);
    for (int k = 0; k < SENTRIES; ++k) {
        if (g.arc < REVOLT || (g.arc > LINE1 && k < 2)) continue;
        const Vec o{SENTRY[k].x, SENTRY[k].y, world.height(SENTRY[k].x, SENTRY[k].y)};
        const float d = flat(o, view.o);
        if (d > 80 || !visible(o + Vec{0, 0, .8f}, 1.8f)) continue;
        const bool mine = g.gunpost == k;
        const float yaw = mine ? g.me.yaw : -PI / 2 + .4f * sinf(g.time * .5f + k), c = cosf(yaw), n = sinf(yaw);
        const Vec f{c, n, 0}, l{-n, c, 0};
        vehicle(sentry9[d < 6 * ease ? 0 : d < 20 ? 1 : 2], o - f * (mine && g.me.kick > 0 ? .05f * g.me.kick : 0), f, l, {0, 0, 1}, .78f);
        if (mine && g.me.flash > 0) { const Vec tip = o + f * 1.36f + Vec{0, 0, 1.08f}; billboard(M_GLOW, tip, .55f, 0xffffb050); billboard(M_GLOW, tip, .22f, 0xffffffff); }
    }
    for (int k = 0; k < SITE_COUNT; ++k) {
        const ring::Site &q = SITES[k];
        const float d = flat({q.x, q.y}, view.o);
        if (q.kind == FOUNTAIN && d < 60 && g.blaze < .6f && visible({q.x, q.y, SOIL + 1.5f}, 3)) fountain9(q, g);
        if (q.kind == SHIELD && g.arc >= REVOLT && d < 90) {      // Schutzfeld über den Barrikaden
            const bool on = g.arc == LINE1 ? q.y > 110 && q.y < 125 : g.arc == LINE2 ? q.y > 150 && q.y < 156 : g.arc == STEPS ? q.y > 205 : g.arc < LINE1;
            if (!on) continue;
            const float z = world.height(q.x, q.y), c = cosf(q.yaw), n = sinf(q.yaw), a = .55f + .25f * sinf(g.time * 5 + k) + .2f * sinf(g.time * 31 + k * 3);
            const Vec o{q.x, q.y, z + .95f}, h = Vec{c, n, 0} * 1.5f, up{0, 0, .55f};
            const uint32_t t = uint32_t(clamp(a, 0, 1) * 130) << 24 | 0x60b8ff;
            const Point p[4] = {{project(o - h), .505f, .745f, t}, {project(o - h + up), .505f, .66f, t}, {project(o + h), .745f, .745f, t}, {project(o + h + up), .745f, .66f, t}};
            emit(M_NEON, p, 4);
        }
    }
    for (const Glider &q : g.glider) if (q.active) {
        shuttle9(q.pos, q.yaw, g.time);
        if (q.wait > 0) segment(M_BEAM, q.pos, {q.pos.x, q.pos.y, SOIL}, 2.4f, 0xb070ffc8, 0x5070ffc8);
    }
    if (g.arc >= LINE1) for (int k = 0; k < 5; ++k) {     // über der Stadt kreisen weitere
        const float a = g.time * (.10f + .02f * k) + k * 1.4f, r = 60 + 14 * k;
        shuttle9({144 + cosf(a) * r, 150 + sinf(a) * r, 34 + 5.f * k}, a + PI / 2, g.time + k);
    }
    // die Kette der Gefangenen
    if (g.arc == CHAINS) {
        const Vec from = view.o + Vec{0, -.35f, -.55f};
        auto chain = [&](Vec a, Vec b) {
            Vec was = a;
            for (int k = 1; k < 9; ++k) { const float t = k / 8.f; const Vec p = mix(a, b, t) - Vec{0, 0, .35f * sinf(t * PI)}; segment(M_PLAIN, was, p, k & 1 ? .011f : .006f, 0xff48464c, 0xff6a6870); was = p; }
        };
        const Extra *ahead = nullptr;
        for (int k = 0; k < 52; ++k) { const Extra &e = g.extra[k]; if (!e.active) continue; const float d = view.o.y - e.pos.y; if (d > .8f && d < 4 && fabsf(e.pos.x - view.o.x) < 1.4f && (!ahead || e.pos.y > ahead->pos.y)) ahead = &e; }
        chain(from, ahead ? ahead->pos + Vec{0, .2f, 1.0f} : from + Vec{0, -2.5f, -.2f});
        for (int k = 2; k < 52; ++k) { const Extra &e = g.extra[k], &q = g.extra[k - 2]; if (e.active && q.active && flat(e.pos, view.o) < 14 && flat(e.pos, q.pos) < 2.6f) chain(e.pos + Vec{0, -.15f, .95f}, q.pos + Vec{0, .15f, 1.f}); }
    }
}

// ------------------------------------------------------------ Bürger, Heere, Fremde

last::Imp impOf[STANDINS];
shore::Dog dogOf[STANDINS];

void pick9(const Game &g, int most) {
    stood = 0;
    const bool battle = g.arc >= ring::LINE1 && g.arc <= ring::STEPS;      // jeder Ausgeformte kostet gut 1 ms
    if (battle) most = ease > .6f ? 4 : ease > .48f ? 3 : 2;
    for (int k = 0; k < ring::UNITS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        const auto kind = g.soul[k].kind;
        const bool huge = kind == ring::Unit::SHEPHERD;
        const float dx = e.pos.x - view.o.x, dy = e.pos.y - view.o.y, d2 = dx * dx + dy * dy, near = huge ? 70 : fmaxf((kind == ring::Unit::BEAST ? 16 : kind == ring::Unit::WARDEN ? 15 : 11) * ease, battle ? 4 : 5);
        if (d2 > near * near || !visible(e.pos + Vec{0, 0, 1}, huge ? 2.2f : 1.3f)) continue;
        const float d = (sqrtf(d2) + (e.fall > 1 ? 5 : 0)) * (huge ? .2f : kind == ring::Unit::BEAST ? .7f : 1);
        int at = stood < most ? stood++ : most;
        if (at == most && (!most || close5[most - 1].d <= d)) continue;
        if (at == most) --at;
        while (at > 0 && close5[at - 1].d > d) { close5[at] = close5[at - 1]; --at; }
        close5[at] = {d, k};
    }
}

ALONE void draw9(const Game &g) {
    using ring::Unit;
    for (int q = 0; q < stood; ++q) {
        const int k = close5[q].k;
        const Extra &e = g.extra[k];
        const Unit &u = g.soul[k];
        if (u.kind == Unit::BEAST) {
            shore::Dog &d = dogOf[k % STANDINS];
            d = shore::Dog{};
            d.active = true; d.pos = e.pos; d.yaw = u.yaw; d.speed = e.fall > 0 ? 0 : e.speed; d.phase = e.phase; d.fall = e.fall; d.health = e.fall > 0 ? 0 : 1; d.leap = u.leap; d.side = k & 1 ? 1 : -1;
            drawDog(d, g.time);
            continue;
        }
        if (u.alien()) {
            last::Imp &m = impOf[k % STANDINS];
            m = last::Imp{};
            m.active = m.awake = true;
            m.big = u.kind != Unit::IMP; m.herd = u.kind == Unit::SHEPHERD; m.armed = !m.herd && g.arc != ring::ARENA;
            m.pos = e.pos; m.yaw = u.yaw; m.speed = e.fall > 0 ? 0 : e.speed; m.phase = e.phase; m.health = e.fall > 0 ? 0 : 40; m.fall = e.fall;
            m.ready = g.arc < ring::CHAINS && (e.mode == 3 || e.sink > 0) ? 1 : 0; m.flash = e.sink; m.look = uint8_t(k % 7); m.side = u.back ? -1 : 1; m.mode = last::Imp::SHOOT;
            drawImp(m, g.time + k, 1);
            continue;
        }
        const bool armed = u.armed() && g.arc < ring::CHAINS;
        Soldier &m = standin[k % STANDINS];
        m = Soldier{};
        m.who = ENEMY;
        m.active = true;
        m.kind = armed ? Soldier::RIFLEMAN : Soldier::FOLK;
        m.fight = armed;
        m.look = u.kind;
        m.ours = u.kind != Unit::RIM;
        m.pos = e.pos; m.yaw = u.yaw; m.speed = e.fall > 0 ? 0 : e.speed; m.phase = e.phase;
        m.fall = clamp(e.fall * 2.2f, 0, 1);
        m.side = u.back ? -1 : 1;
        m.crouch = e.mode == 2 ? 1 : 0;
        m.ready = armed && g.arc >= ring::REVOLT && g.arc != ring::TORN && (e.mode == 3 || e.sink > 0) ? 1 : 0;
        m.flash = e.sink > 0 ? .05f : 0;
        dye = u.armed() ? 0xffffffff : DYES[k * 5 % 7];
        drawSoldier(m, g.time, g.heli);
        dye = 0xffffffff;
    }
}

// Felder aus tools/make_crowd.py 9: fünf Gestalten zu je zehn, dann Aufseher und Raubtier zu je sieben
int cell9(ring::Unit::Kind kind, float rel, float phase, bool walks, bool lying) {
    const float a = fabsf(rel);
    const int face = a < 1.08f ? 0 : a < 2.1f ? 1 : 2, step = int(phase * 2) & 1;
    if (kind <= ring::Unit::IMP) return kind * 10 + (lying ? 9 : face * 3 + (walks ? step : 2));
    const int base = kind == ring::Unit::BEAST ? 57 : 50;
    return base + (lying ? 6 : face * 2 + (kind == ring::Unit::BEAST ? step : walks ? 0 : 1));
}

void image9(Vec at, int cell, bool flip, uint32_t c, const Vec &side) {
    float u = (cell & 7) * .125f + .002f, w = u + .121f;
    const float v = (cell >> 3) * .125f + .002f, s = cell < 50 ? 1 : 1.25f;
    if (flip) { const float o = u; u = w; w = o; }
    const Vec o = at - Vec{0, 0, .12f}, up{0, 0, 2.4f * s}, h = side * s;
    const Corner q[4] = {{o - h, u, v + .121f, c}, {o - h + up, u, v, c}, {o + h, w, v + .121f, c}, {o + h + up, w, v, c}};
    strip(M_CROWD, q, 4);
}

// Dasselbe doppelt so scharf aus art/crowd9n.png, solange es für die Haltung ein Feld gibt
bool sharp9(Vec at, ring::Unit::Kind kind, float rel, bool walks, uint32_t c, const Vec &side) {
    if (kind > ring::Unit::RIM) return false;
    const float a = fabsf(rel);
    const int face = a < 1.08f ? 0 : a < 2.1f ? 1 : 2;
    int cell;
    if (kind >= ring::Unit::WARD) cell = (kind == ring::Unit::RIM) * 6 + face * 2 + walks;
    else if (walks && face != 1) cell = 12 + kind * 2 + (face == 2);
    else return false;
    float u = (cell & 3) * .25f + .002f, w = u + .246f;
    const float v = (cell >> 2) * .25f + .002f;
    if (rel < 0) { const float o = u; u = w; w = o; }
    const Vec o = at - Vec{0, 0, .12f}, up{0, 0, 2.4f};
    const Corner q[4] = {{o - side, u, v + .246f, c}, {o - side + up, u, v, c}, {o + side, w, v + .246f, c}, {o + side + up, w, v, c}};
    strip(M_FIR, q, 4);
    return true;
}

ALONE void drawCrowd9(const Game &g) {
    using ring::Unit;
    loadMatrix(view);
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * 1.2f;
    const bool deep = g.arc >= ring::LINE1 && g.arc <= ring::STEPS;
    for (int k = 0; k < ring::UNITS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        const Unit &u = g.soul[k];
        const float dx = e.pos.x - view.o.x, dy = e.pos.y - view.o.y, d2 = dx * dx + dy * dy;
        if (d2 < 2.6f || d2 > air.far * air.far || (d2 < 4900 && isClose(k)) || !visible(e.pos + Vec{0, 0, 1}, 1.5f)) continue;
        const float d = sqrtf(d2);
        if (d > 9 && hidden(e.pos, .5f, 2)) continue;
        const bool lying = e.fall > .4f, alien = u.alien();
        const float rel = wrap(atan2f(-dy, -dx) - u.yaw);
        uint32_t s = lightColor(e.pos);
        if (!alien && !u.armed()) s = dyed(s, DYES[k * 5 % 7]);
        const uint32_t c = 0xff000000 | warmed(s, glowAt(e.pos.x, e.pos.y) * .6f);
        const float hop = e.mode == 5 && g.arc == ring::ARENA ? .16f * fmaxf(sinf(g.time * 5 + k * 1.7f), 0) : 0;      // die Ränge toben
        if (d > 12 || lying || !sharp9(e.pos, u.kind, rel, e.speed > .3f, c, side)) image9(e.pos + Vec{0, 0, hop}, cell9(u.kind, rel, e.phase, e.speed > .3f, lying), rel < 0 && !lying, c, side);
        if (deep && alien && u.kind != Unit::SHEPHERD && !lying && d > 14 && e.speed > .3f && k * 37 % 100 < ease * 110) for (int n = 1; n < 4; ++n) {      // dahinter kommen noch mehr
            const Vec o{e.pos.x + 1.3f * sinf(k * 1.7f + n), e.pos.y - 15.f * n + 1.6f * sinf(k * 2.3f), e.pos.z};
            if (o.y < 66 || !g.walkable(o) || !visible(o + Vec{0, 0, 1}, 1.4f)) continue;
            image9({o.x, o.y, world.land(o.x, o.y)}, cell9(u.kind, rel, e.phase + k * .1f, true, false), rel < 0, 0xff000000 | lightColor(o), side);
        }
        if (alien && !lying && gloomy(g) && d < 80) billboard(M_GLOW, e.pos + Vec{0, 0, u.kind == Unit::IMP ? .98f : u.kind == Unit::BEAST ? .8f : 2.02f}, .10f + d * .003f, u.kind == Unit::WARDEN ? 0xc0e070ff : 0xb070ffb0);
        if (e.sink > 0) {
            const float high = u.kind == Unit::IMP ? .86f : alien ? 1.6f : 1.42f;
            const Vec o = e.pos + Vec{cosf(u.yaw) * .8f, sinf(u.yaw) * .8f, high};
            billboard(M_GLOW, o, .9f, u.kind == Unit::IMP ? 0xff70ffa0 : alien ? 0xffe060ff : u.kind == Unit::RIM ? 0xffff9040 : 0xff60c8ff);
            billboard(M_GLOW, o, .35f, 0xffffffff);
        }
        if (d < 26 * ease && !lying) {
            const Vec o{e.pos.x, e.pos.y, e.pos.z + .04f};
            const Corner q[4] = {{o + Vec{-.5f, -.5f, 0}, 0, 0, 0x90000008}, {o + Vec{.5f, -.5f, 0}, 1, 0, 0x90000008}, {o + Vec{-.5f, .5f, 0}, 0, 1, 0x90000008}, {o + Vec{.5f, .5f, 0}, 1, 1, 0x90000008}};
            strip(M_SHADOW, q, 4);
        }
    }
}

// Blütenstaub im Frieden, Glut und Rauchsäulen im Krieg
ALONE void drawRingAir(const Game &g) {
    loadMatrix(view);
    const float t = g.time, b = clamp(g.blaze, 0, 1);
    auto part = [](float v) { return v - floorf(v); };
    if (g.arc >= ring::REVOLT && g.arc != ring::ARENA) {
        static constexpr Vec FAR_FIRE[] = {{96, 150}, {190, 156}, {110, 118}, {178, 122}, {84, 200}, {204, 204}, {100, 70}, {188, 66}, {60, 130}, {228, 130}, {144, 262}};
        const int count = g.arc < ring::TORN ? 3 : g.arc < ring::LINE2 ? 6 : 11;
        for (int q = 0; q < count; ++q) {
            const Vec o = FAR_FIRE[q] + Vec{0, 0, 14};
            const float d = flat(o, view.o);
            if (d > air.far || !visible(o + Vec{6, 0, 18}, 26)) continue;
            for (int k = 0; k < 6; ++k) {
                const float w = part(t * .035f + k / 6.f + q * .13f);
                billboard(M_SMOKE, o + Vec{18 * w * w + 2 * sinf(k * 3.f + q), 7 * w * w, 40 * w}, 3 + 9 * w, uint32_t((1 - w) * clamp(w * 9, 0, 1) * 175) << 24 | (w < .22f ? 0x7a4028 : gloomy(g) ? 0x26222a : 0x504a4c), k * 2.f + w + q);
            }
            billboard(M_GLOW, o, 11 + sinf(t * 7 + q), uint32_t((60 + 70 * b) * flicker) << 24 | 0xff7020);
        }
    }
    const int count = int((b > 0 ? 40 + 60 * b : 34) * clamp(ease * 1.2f, .5f, 1));
    constexpr float W = 18, H = 8;
    const Vec wind = b > 0 ? Vec{1.1f, .5f, .9f} : Vec{.35f, .2f, -.12f};
    if (g.arc != ring::ARENA) for (int k = 0; k < count; ++k) {
        const float r1 = part(sinf(k * 12.9898f) * 43.7f), r2 = part(sinf(k * 78.233f) * 57.1f), r3 = part(sinf(k * 39.425f) * 31.3f);
        const Vec o{view.o.x + (part(r1 + (wind.x * t - view.o.x) / W) - .5f) * W, view.o.y + (part(r2 + (wind.y * t - view.o.y) / W) - .5f) * W, view.o.z + (part(r3 + (wind.z * t - view.o.z) / H) - .5f) * H};
        if (dot(o - view.o, view.f) < 1 || o.z < world.land(o.x, o.y)) continue;
        const float w = .6f + .4f * sinf(t * 5 + k * 3);
        billboard(M_GLOW, o + Vec{.2f * sinf(t + k), 0, 0}, b > 0 ? .035f + .02f * r1 : .03f, uint32_t(w * (b > 0 ? 255 : 120)) << 24 | (b > 0 ? 0xff8030 : 0xfff0c8));
    }
}

void ringBars(const Game &g) {
    if (g.arc != ring::STEPS || g.stageTime < 9) return;
    char line[64];
    snprintf(line, sizeof line, text::tr("Gehalten: %d:%02d"), int(g.held) / 60, int(g.held) % 60);
    text(36, 34, line, 0xe0f0d8b0, .8f);
}
