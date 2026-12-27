// Kapitel 5 zeichnen: Farm, Feld, Hügel und Dorf im Herbstnebel, zwei Heere in
// Linie, Pulverdampf. Gehört zu render.cpp und wird dort eingebunden.

Mesh built[war::KINDS][2];
Air fieldAir(float mist) {              // je dichter der Nebel, desto näher und heller die Ferne
    const float k = clamp(mist, 0, 1), q = k * k;
    return {blend(0xffc6cbc8, 0xffc3c4bd, k), mix(110, 5, sqrtf(k)), mix(265, 74, q), mix(Vec{1.02f, .91f, .74f}, Vec{.90f, .88f, .84f}, k), mix(Vec{.86f, .92f, 1.06f}, Vec{.94f, .96f, 1.0f}, k)};
}

// Fahne am Mast, das Tuch weht im Wind
void drawFlag(Vec at, bool ours, float high, float wide, float time, float light) {
    if (!visible(at + Vec{0, 0, high * .7f}, high * .7f)) return;
    const float far = flat(at, view.o);
    const uint32_t pole = 0xff000000 | uint32_t(clamp(light, 0, 1) * 200) * 0x10101u;
    const Vec s = unit(Vec{view.r.x, view.r.y, 0}) * (.022f + .0006f * far);
    constexpr float U = 770 / 1024.f, V = 775 / 1024.f;
    const Corner p[4] = {{at - s, U, V, pole}, {at + s, U + .02f, V, pole}, {at - s + Vec{0, 0, high}, U, V + .1f, pole}, {at + s + Vec{0, 0, high}, U + .02f, V + .1f, pole}};
    strip(M_THINGS, p, 4);
    const int cols = far < 22 ? 7 : far < 60 ? 4 : 2;
    const Vec wind = unit(Vec{.95f, .31f, 0}), side{-wind.y, wind.x, 0};
    const float tall = wide * .62f, u0 = (ours ? 768 : 896) / 1024.f + .004f, v0 = 640 / 1024.f + .004f, span = 120 / 1024.f;
    Corner c[2][16];
    for (int k = 0; k <= cols; ++k) {
        const float t = float(k) / cols, a = time * 5.5f - t * 6.5f + at.x * .7f, w = .13f * wide * t * sinf(a), sag = tall * .34f * t * t;
        const float shade = clamp(light * (.80f + .22f * cosf(a)), 0, 1);
        const uint32_t col = 0xff000000 | uint32_t(shade * 255) * 0x10101u;
        for (int q = 0; q < 3; ++q) {
            const Vec o = at + wind * (wide * t * .96f) + side * (w + .03f * q * t) + Vec{0, 0, high - .06f - tall * .5f * q - sag};
            const Corner e{o, u0 + span * t, v0 + span * .5f * q, col};
            if (q < 2) c[0][k * 2 + q] = e;
            if (q) c[1][k * 2 + q - 1] = e;
        }
    }
    strip(M_THINGS, c[0], cols * 2 + 2);
    strip(M_THINGS, c[1], cols * 2 + 2);
}

void drawSites(const Game &g) {
    using namespace war;
    loadMatrix(view);
    static constexpr struct { float big, near, reach; } size[war::KINDS] = {
        {9.5f, 34, 190}, {10.5f, 26, 190}, {7.5f, 26, 170}, {11.5f, 34, 190}, {9, 24, 150}, {3.4f, 20, 160}, {1.9f, 13, 80}, {1.5f, 10, 90}, {2.6f, 0, 80}, {2.0f, 17, 130}, {1.3f, 0, 70}, {3, 0, 0}, {3, 0, 0}, {1.2f, 0, 50}, {1.9f, 0, 80}};
    for (const Site &s : SITES) {
        const auto &q = size[s.kind];
        const float d = flat({s.x, s.y}, view.o);
        Vec at{s.x, s.y, world.height(s.x, s.y)};
        if (s.kind == FLAG_US || s.kind == FLAG_UK) { if (d < air.far) drawFlag(at, s.kind == FLAG_US, 6.2f, 2.5f, g.time, lightAt(at)); continue; }
        if (s.kind == BRIDGE_) at.z = (world.land(s.x, s.y - 8.6f) + world.land(s.x, s.y + 8.6f)) * .5f + .12f - DECK;
        if (d > fminf(q.reach, air.far + q.big) || !visible(at + Vec{0, 0, q.big * .5f}, q.big) || hidden(at, q.big * .7f, q.big * 1.2f)) continue;
        float yaw = s.yaw, light = lightAt(at + Vec{0, 0, 1}), bx = 0, by = 0;
        if (s.kind == CANNON && s.x == PIECE.x && g.field >= GUNS) {        // das Geschütz des Spielers, springt beim Schuss zurück
            yaw = g.gunYaw;
            const float back = clamp((g.gunLoad - Game::LOADING + .9f) * 1.1f, 0, 1);
            at = at - Vec{cosf(yaw), sinf(yaw)} * (.75f * back * (2 - back));
        }
        if (s.kind == CHURCH_ && g.ruin > 0) {          // die Kirche fällt in sich zusammen
            const float t = clamp(g.ruin * 1.1f, 0, 1);
            at.z -= 7.2f * t * t;
            bx = .16f * t;
            by = .10f * t;
            light *= 1 - .72f * t;
        }
        const Mesh &fine = built[s.kind][0], &rough = built[s.kind][1];
        place(d < q.near * ease || !rough.parts ? fine : rough, at - Vec{0, 0, .04f}, yaw, 1, uint32_t(256 * clamp(light, 0, 1)), bx, by);
        loadMatrix(view);
    }
    if (g.field == MUSTER && !g.me.musket) {            // eine Muskete liegt quer auf der Kiste
        const Vec at = Vec{CHEST.x, CHEST.y, world.height(CHEST.x, CHEST.y) + .80f}, f = unit(Vec{.8f, .55f, .02f}), l{0, 0, 1};
        piece(P_BESS, at - f * .4f, f, l, cross(f, l), 1);
        billboard(M_GLOW, at, .75f + .1f * sinf(g.time * 4), 0x58ffe8b0);
    }
}

// Wer vom Fußvolk dicht am Spieler steht, bekommt Gesicht, Hände und Muskete
constexpr int STANDINS = 8;
Soldier standin[STANDINS];
int stood;
struct Close { float d; int k; } close5[STANDINS];
bool isClose(int k) { for (int q = 0; q < stood; ++q) if (close5[q].k == k) return true; return false; }

void pickClose(const Game &g, int most) {
    stood = 0;
    if (g.field == war::WAKE) most = most > 5 ? 5 : most;
    for (int k = 0; k < g.EXTRAS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active || e.fall > 0) continue;
        const float d = flat(e.pos, view.o);
        if (d > 13 * ease || !visible(e.pos + Vec{0, 0, 1}, 1.2f)) continue;
        int at = stood < most ? stood++ : most;
        if (at == most && (!most || close5[most - 1].d <= d)) continue;
        if (at == most) --at;
        while (at > 0 && close5[at - 1].d > d) { close5[at] = close5[at - 1]; --at; }
        close5[at] = {d, k};
    }
}

float facing(const Game &g, int k) {
    const war::Company &c = g.company[k / war::MEN];
    return g.field == war::WAKE && k < 3 * war::MEN ? 0 : c.order == war::ROUT ? c.yaw + PI : c.yaw;
}

void drawStandins(const Game &g) {
    for (int q = 0; q < stood; ++q) {
        const int k = close5[q].k;
        const Extra &e = g.extra[k];
        const war::Company &c = g.company[k / war::MEN];
        // Der Platz bleibt demselben Mann, solange er nah ist: daran hängt sein Schatten
        Soldier &m = standin[k % STANDINS];
        m = Soldier{};
        m.who = ENEMY;
        m.kind = Soldier::MUSKET;
        m.active = true;
        m.pos = e.pos;
        m.yaw = facing(g, k);
        m.speed = e.speed;
        m.phase = e.phase;
        m.ours = e.ours;
        if (g.field != war::WAKE) {
            m.fight = c.order == war::READY || c.order == war::ROUT;
            m.ready = c.order == war::PRESENT ? clamp(c.clock * 3, 0, 1) : c.order == war::FIRE ? 1 : 0;
            m.draw = c.order == war::LOAD ? clamp(c.clock / 6, .01f, 1) : 0;
            const float shot = c.clock - e.phase * .5f;
            m.flash = c.order == war::FIRE && shot > 0 && shot < .1f ? .1f : 0;
        }
        drawSoldier(m, g.time, g.heli);
    }
}

// Das Fußvolk als Bilder aus tools/make_crowd.py, dazu Mündungsfeuer und Fahnen
void drawRanks(const Game &g) {
    using namespace war;
    for (const Rider &r : g.rider) if (r.active && flat(r.pos, view.o) < air.far) drawRider(r, g.time);
    loadMatrix(view);
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * 1.35f, up{0, 0, 2.7f};
    for (int k = 0; k < g.EXTRAS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        const float d = flat(e.pos, view.o);
        const bool lying = e.fall > .4f;
        if (d < (lying ? 1.5f : 2.2f) || d > air.far || isClose(k) || !visible(e.pos + Vec{0, 0, 1}, 1.4f)) continue;
        const Company &c = g.company[k / MEN];
        const bool column = g.field == WAKE;
        const float rel = wrap(atan2f(view.o.y - e.pos.y, view.o.x - e.pos.x) - facing(g, k)), a = fabsf(rel), p = e.phase;
        int col, row = (a < 1.08f ? 0 : a < 2.1f ? 1 : 2) + (e.ours ? 0 : 3);
        if (lying) { col = k & 7; row = e.ours ? 6 : 7; }
        else if (!column && c.order == ROUT) col = int(p * 4) & 1 ? 7 : 1;
        else if (e.speed > .1f) col = int(p * 3) % 3;
        else if (column || c.order == STAND) col = 0;
        else if (c.order == PRESENT || c.order == FIRE) col = 4;
        else if (c.order == LOAD) { const float t = c.clock * .55f + p; col = t - floorf(t) < .5f ? 5 : 6; }
        else col = 3;
        float u = col * .125f + .002f, w = u + .121f;
        const float v = row * .125f + .002f;
        if (rel < 0 && !lying) { const float o = u; u = w; w = o; }
        const uint32_t c4 = 0xff000000 | uint32_t(250 * lightAt(e.pos)) * 0x10101u;
        const float dip = e.fall > 0 && !lying ? e.fall * 1.6f : 0;                     // wer getroffen ist, sackt zusammen
        const Vec at = e.pos - Vec{0, 0, .135f}, high = up * (1 - dip);
        const Corner q[4] = {{at - side, u, v + .121f, c4}, {at - side + high, u, v, c4}, {at + side, w, v + .121f, c4}, {at + side + high, w, v, c4}};
        strip(M_CROWD, q, 4);
        if (d < 30 * ease && !lying) {                  // Fleck statt Schatten
            const Vec l = unit(Vec{SUN.x, SUN.y, 0}), o = e.pos - l * .8f + Vec{0, 0, .03f}, n{-l.y, l.x, 0};
            const uint32_t s4 = uint32_t(96 * (1 - .6f * g.mist)) << 24 | 0x101418;
            const Corner s[4] = {{o - l - n * .35f, 0, 0, s4}, {o + l - n * .35f, 1, 0, s4}, {o - l + n * .35f, 0, 1, s4}, {o + l + n * .35f, 1, 1, s4}};
            strip(M_SHADOW, s, 4);
        }
        if (!column && c.order == FIRE && e.post.y < 2 && !lying) {
            const float shot = c.clock - p * .5f;
            if (shot > 0 && shot < .12f) {
                const Vec o = e.pos + Vec{cosf(c.yaw), sinf(c.yaw)} * 1.7f + Vec{0, 0, 1.5f};
                billboard(M_GLOW, o, 1.1f, 0xffffa040);
                billboard(M_GLOW, o, .45f, 0xfffff4d0);
            }
        }
    }
    for (const Company &c : g.company) if (c.order != GONE && c.order != ROUT && g.field != WAKE && c.left > 0) {
        Vec at = c.pos - Vec{cosf(c.yaw), sinf(c.yaw)} * 1.9f + Vec{sinf(c.yaw), -cosf(c.yaw)} * .43f;
        at.z = world.height(at.x, at.y) + .5f;
        const float d = flat(at, view.o);
        if (d < air.far && d > 1.5f) drawFlag(at, c.ours, 3.6f, 1.9f, g.time + at.x, lightAt(at));
    }
    if (g.field == WAKE) for (int k = 0; k < 3; ++k) {  // die Kolonne trägt Fahnen
        const Extra &e = g.extra[k * MEN + 1];
        if (e.active && flat(e.pos, view.o) < air.far) drawFlag(e.pos + Vec{.3f, .2f, .6f}, false, 3.6f, 1.9f, g.time + k, 1);
    }
}

__attribute__((optimize("O2"))) void drawSmoke(const Game &g) {
    // Pulverdampf: große, langsame Wolken, die mit dem Wind über das Feld ziehen
    for (const war::Bank &b : g.bank) if (b.age < b.life) {
        const float t = b.age / b.life, d = length(b.pos - view.o), s = b.size * (.55f + 1.1f * sqrtf(t));
        if (d > air.far || !visible(b.pos + Vec{0, 0, s * .3f}, s * 1.3f)) continue;
        const float a = clamp(t * 9, 0, 1) * (1 - t) * clamp((d - 1.5f) * .22f, 0, 1) * clamp((air.far - d) * .05f, 0, 1);
        const uint32_t c = blend(0xffece8de, air.horizon, clamp(d / air.far, 0, 1) * .7f) & 0xffffff;
        billboard(M_SMOKE, b.pos + Vec{0, 0, s * .32f}, s, uint32_t(a * 205) << 24 | c, b.pos.x + t * .5f);
        if (d < 70) billboard(M_SMOKE, b.pos + view.r * (s * .55f) + Vec{0, 0, s * .2f}, s * .72f, uint32_t(a * 165) << 24 | c, b.pos.y - t * .6f);
    }
    // Bodennebel in Schwaden
    if (g.mist > .35f) for (int k = 0; k < 10; ++k) {
        const float a = k * 2.399f, r = 11 + 4.4f * k;
        auto in = [](float v, float o, float size) { v = (v - o) / size + .5f; return o + (v - floorf(v) - .5f) * size; };
        Vec p{in(cosf(a) * r * 7 + g.time * .5f, view.o.x, 90), in(sinf(a) * r * 7 + g.time * .16f, view.o.y, 90), 0};
        const float d = flat(p, view.o);
        if (d < 7 || dot(p - view.o, view.f) < 2) continue;
        p.z = world.height(p.x, p.y) + 1.1f;
        billboard(M_SMOKE, p, 5.5f, uint32_t(clamp((d - 7) * .12f, 0, 1) * clamp((45 - d) * .1f, 0, 1) * (g.mist - .3f) * 105) << 24 | (air.horizon & 0xffffff), a);
    }
    // Kanonenkugeln
    for (const Stone &s : g.stone) if (s.live) {
        const Vec d = unit(s.vel);
        billboard(M_SHADOW, s.pos, .16f, 0xff181818);
        segment(M_SMOKE, s.pos - d * 5, s.pos, .12f, 0x00c0c0c0, 0x70d0d0cc);
    }
    for (const Spark &s : g.spark) if (s.age < .28f) billboard(M_GLOW, s.pos, .34f * (1 - s.age / .28f) + .06f, uint32_t((1 - s.age / .28f) * 255) << 24 | 0xffe0a0);
    // Fallendes Laub, ein Kasten, der mit der Kamera wandert
    static constexpr uint32_t LEAF[4] = {0xffb8501c, 0xffc88a24, 0xff8c4a20, 0xffd0a838};
    for (int k = 0; k < 46; ++k) {
        const float a = k * 12.9898f, b = k * 78.233f, c = k * 37.719f;
        auto in = [](float v, float o, float size) { v = (v - o) / size + .5f; return o + (v - floorf(v) - .5f) * size; };
        const Vec p{in(a * 3.1f + g.time * (.9f + .2f * (k % 5)) + .5f * sinf(g.time * .9f + a), view.o.x, 20), in(b * 2.7f + g.time * .3f + .4f * sinf(g.time * 1.1f + b), view.o.y, 20), in(c - g.time * (.7f + .1f * (k % 7)), view.o.z + 1.5f, 9)};
        const float d = dot(p - view.o, view.f), spin = g.time * (2 + k % 3) + a;
        if (d < .6f || d > 11) continue;
        const Vec x = view.r * (.045f * cosf(spin)) + view.u * .02f, y = view.u * (.04f * sinf(spin * .7f)) + view.f * .03f;
        const uint32_t col = dim(LEAF[k & 3], 190 + int(60 * sinf(spin)));
        const Corner q[4] = {{p - x, 0, 0, col}, {p + y, 0, 0, col}, {p - y, 0, 0, col}, {p + x, 0, 0, col}};
        strip(M_PLAIN, q, 4);
    }
}

// Muskete in den eigenen Händen. Beim Laden steht sie senkrecht vor dem Spieler,
// die Rechte beißt die Patrone auf und stopft mit dem Ladestock nach.
void drawMusket(const Game &g) {
    const Player &m = g.me;
    if (m.gunner) return;
    auto ease3 = [](float t) { t = clamp(t, 0, 1); return t * t * (3 - 2 * t); };
    const float z = ease3(m.zoom), t = m.reload > 0 ? clamp(1 - m.reload / war::RELOAD_TIME, 0, 1) : 0;
    const float stand = m.reload > 0 ? ease3(t * 7) * (1 - ease3((t - .87f) * 7.5f)) : 0;
    const float push = m.stab > 0 ? m.stab < .3f ? -.12f * ease3(m.stab / .3f) : m.stab < .42f ? mix(-.12f, .42f, (m.stab - .3f) / .12f) : .42f * (1 - ease3((m.stab - .42f) / .58f)) : 0, low = m.stab > 0 ? sinf(m.stab * PI) : 0;
    const float walk = 1 - z * .9f, bx = sinf(m.bob) * .012f * walk, bz = -fabsf(cosf(m.bob)) * .012f * walk;
    View v = view, keep = view;
    v.o = {0, 0, 0}; v.f = {1, 0, 0}; v.r = {0, -1, 0}; v.u = {0, 0, 1};
    v.focal = 430;
    const Vec hold{mix(.41f, .46f, z) - m.kick * .055f + push, mix(-.155f, .003f, z) + bx + m.sway * .02f, mix(-.215f, -.076f, z) + bz - clamp(m.pitch, -1, 1) * .012f - .03f * low};
    const Vec up3{.50f, -.05f, -1.27f}, at = mix(hold, up3 + Vec{0, bx, bz}, stand);
    const Vec ax = unit(mix(Vec{1, mix(.075f, 0, z) + m.sway * .05f, m.kick * .05f + mix(.045f, .004f, z) + .05f * low}, Vec{.02f, .08f, .99f}, stand));
    const Vec top = mix(Vec{-.02f, -.05f * (1 - z), 1}, Vec{.6f, -.75f, 0}, stand), ay = unit(cross(top, ax)), az = cross(ax, ay);
    const float light = clamp(lightAt(m.pos) + (m.flash > 0 ? .3f : 0), 0, 1);
    view = v;
    auto part = [&](Prop p, Vec o, Vec x, Vec y, Vec w) { loadMatrix(view, x, y, w, o); drawMesh(props[p], uint32_t(256 * light)); };
    part(P_BESS, at, ax, ay, az);
    part(P_BESS_L, at, ax, ay, az);
    if (stand < .35f) part(P_BESS_R, at - Vec{0, 0, stand * .5f}, ax, ay, az);
    else {
        const Vec muzzle = at + ax * 1.11f, away{.45f, -.42f, -.62f};
        const float beat = (t - .36f) / .125f;
        const bool ram = t > .33f && t < .87f;
        const float stroke = .5f - .5f * cosf(beat * 2 * PI);
        Vec hand = ram ? muzzle + ax * (.05f + .24f * stroke) : mix(away, Vec{.40f, -.05f, -.10f}, sinf(clamp((t - .10f) / .23f, 0, 1) * PI));     // zum Mund und zurück
        // die Faust schließt sich um den Stock, der Unterarm kommt von rechts hinten ins Bild
        const Vec want{.95f, .20f, .30f}, x = unit(want - ax * (dot(want, ax) * .8f)), n = unit(cross(ax, x));
        part(P_NOCK_R, hand, x, n, cross(x, n));
        if (ram) {
            loadMatrix(view);
            segment(M_PLAIN, muzzle, hand + ax * .09f, .0042f, 0xff8c8a84, 0xffb8b6b0);
        }
    }
    if (m.flash > 0) {
        loadMatrix(view);
        const Vec tip = at + ax * 1.18f, pan = at + ax * .05f + ay * -.03f + az * .05f;
        for (int k = 0; k < 3; ++k) {
            const float q = k == 2 ? .05f : k ? .10f : .26f;
            const uint32_t c = k == 1 ? 0xfffff8d8 : 0xffffa040;
            const Vec o = k == 2 ? pan : tip;
            const Point p[4] = {{project(o + Vec{0, q, -q}), 0, 1, c}, {project(o + Vec{0, q, q}), 0, 0, c}, {project(o + Vec{0, -q, -q}), 1, 1, c}, {project(o + Vec{0, -q, q}), 1, 0, c}};
            emit(M_GLOW, p, 4);
        }
    }
    view = keep;
    loadMatrix(view);
}
