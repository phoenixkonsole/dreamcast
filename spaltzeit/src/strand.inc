// Kapitel 6 zeichnen: Boote, Strand, Hang und Bunker unter grauem Himmel, die
// Landung als Masse, Einschläge, Gewehre der Zeit. Gehört zu render.cpp und
// wird dort eingebunden.

Mesh beachMesh[shore::KINDS][2], casemate[3], craft[3], bowRamp, plane[2];
constexpr Air MURK{0xff4a3228, .3f, 15, {.80f, .66f, .56f}, {.86f, .72f, .62f}};
constexpr Air OVERCAST{0xffb9c0c2, 46, 262, {.97f, .95f, .90f}, {.93f, .97f, 1.04f}};

Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }

// Flache Form in der Ferne: Schiffe am Horizont und Sperrballone über dem Strand
void drawFleet(float time) {
    if (view.f.y > .55f) return;
    static constexpr struct { float x, y, size; int kind; } ship[] = {{-60, -330, 1.0f, 0}, {90, -395, 1.5f, 1}, {205, -300, .9f, 0}, {300, -420, 1.7f, 1}, {410, -340, 1.1f, 0}, {520, -390, 1.3f, 1}, {620, -350, 1, 0}, {-190, -370, 1.3f, 1}};
    static constexpr float shape[2][9][3] = {      // Rumpf, Aufbauten, Turm, Mast: x0, x1, Höhe
        {{-26, 26, 2.6f}, {-24, 27, 3.4f}, {-9, 7, 6.6f}, {-3, 4, 10}, {-.4f, .4f, 17}, {9, 13, 5.2f}, {-16, -11, 5.2f}, {13, 18, 4.9f}, {-6, -3.4f, 9}},
        {{-40, 40, 3.4f}, {-37, 43, 4.6f}, {-13, 10, 9}, {-2, 6, 16}, {1.4f, 2.4f, 25}, {14, 21, 7.6f}, {-25, -17, 7.6f}, {21, 29, 6.9f}, {-10, -5, 14}}};
    for (int k = 0; k < int(sizeof ship / sizeof *ship); ++k) {
        const auto &s = ship[k];
        const Vec o{s.x, s.y, .35f * sinf(time * .5f + k)};
        if (!visible(o + Vec{0, 0, 8}, 46 * s.size)) continue;
        const uint32_t c = blend(0xff68737a, OVERCAST.horizon, clamp(length(o - view.o) * .00115f, 0, .7f)), d = blend(c, 0xff39434a, .3f);
        for (int q = 0; q < 9; ++q) {
            const float *f = shape[s.kind][q];
            const Vec a = o + Vec{f[0] * s.size, 0, 0}, b = o + Vec{f[1] * s.size, 0, 0}, up{0, 0, f[2] * s.size};
            Point p[4] = {{project(a - Vec{0, 0, 1}), 0, 0, d}, {project(a + up), 0, 0, c}, {project(b - Vec{0, 0, 1}), 0, 0, d}, {project(b + up), 0, 0, c}};
            emit(M_SKY, p, 4);
        }
        // die Schiffsgeschütze feuern reihum
        const float beat = time * .23f + k * .37f, t = (beat - floorf(beat)) / .23f;
        if (s.kind && t < .5f) {
            const Vec at = o + Vec{(int(beat) & 1 ? 26.f : -22.f) * s.size, 3, 7 * s.size};
            billboard(M_GLOW, at, 15 * (1 - t), uint32_t((1 - t * 2) * 255) << 24 | 0xffb060);
        }
        if (s.kind && t < 3) billboard(M_SMOKE, o + Vec{(int(beat) & 1 ? 26.f : -22.f) * s.size, 3, 8 + 2 * t}, 7 + 4 * t, uint32_t((1 - t / 3) * 120) << 24 | 0xd8d4cc, k);
    }
}

void drawBalloons(float time) {
    static constexpr Vec spot[] = {{120, 118, 70}, {196, 96, 84}, {286, 122, 76}, {372, 100, 88}, {60, 80, 82}, {440, 70, 80}, {240, 10, 92}};
    for (const Vec &s : spot) {
        const Vec o = s + Vec{2 * sinf(time * .2f + s.x), 1.4f * sinf(time * .27f + s.y), 0};
        if (!visible(o, 9)) continue;
        const uint32_t hi = 0xffb8bcbc, lo = 0xff6c7276;
        const Vec f{.93f, .36f, .04f}, l{-.36f, .93f, 0}, u{0, 0, 1};
        constexpr int R = 6;
        for (int side = 0; side < 3; ++side) {              // drei Bahnen reichen für den Bauch
            const float a0 = side * 1.05f - 1.57f, a1 = a0 + 1.05f;
            const Vec sw = dot(view.o - o, l) > 0 ? l : l * -1;
            Corner c[2 * R];
            for (int k = 0; k < R; ++k) {
                const float t = k / float(R - 1), r = 2.7f * sqrtf(clamp(4 * t * (1 - t), 0, 1)) * (1.1f - .45f * t) + .05f;
                for (int q = 0; q < 2; ++q) {
                    const float a = q ? a1 : a0;
                    c[k * 2 + q] = {o + f * ((.5f - t) * 12) + (sw * cosf(a) + u * sinf(a)) * r, 0, 0, blend(lo, hi, .5f + .5f * sinf(a))};
                }
            }
            strip(M_PLAIN, c, 2 * R);
        }
        for (const Vec &w : {l, l * -1, u * -1}) tri(M_PLAIN, {o - f * 3.4f + w * 1.2f, 0, 0, lo}, {o - f * 7.4f + w * 3.1f, 0, 0, hi}, {o - f * 6 + w * .3f, 0, 0, lo});
        segment(M_PLAIN, o - u * 2.4f, {s.x + 3, s.y - 6, 0}, .035f, 0xff585c5e, 0xff585c5e);
    }
}

// Ein Boot, gestellt nach Achsen; die Rampe klappt um ihr Scharnier am Bug
void drawCraft(Vec at, Vec f, Vec l, Vec u, float ramp, int level, float light) {
    const uint32_t c = uint32_t(256 * light);
    loadMatrix(view, f, l, u, at);
    drawMesh(craft[level], c);
    if (level < 2) {
        const float a = ramp * 1.9f;                       // zu: steht hoch; offen: liegt schräg im Wasser
        const Vec up = u * cosf(a) + f * sinf(a), out = f * cosf(a) - u * sinf(a);
        loadMatrix(view, out, l, up, at + f * 5.3f + u * .12f);
        drawMesh(bowRamp, c);
    }
    loadMatrix(view);
}

void drawBoats(const Game &g) {
    using namespace shore;
    for (int b = 0; b < BOATS; ++b) {
        const Boat &q = g.boat[b];
        const bool mine = b == 0 && g.beach <= LANDING;
        const float d = flat(q.pos, view.o);
        if (!mine && (d > air.far || q.pos.y < -90 || !visible(q.pos + Vec{0, 0, 1}, 6.4f) || hidden(q.pos, 4, 2.4f))) continue;
        const Vec f{cosf(q.yaw), sinf(q.yaw), 0}, l{-f.y, f.x, 0};
        const int level = q.sink > 0 ? 2 : d < 26 * ease + 6 ? 0 : 1;
        if (mine) drawCraft(g.heli.pos, g.heli.f, g.heli.l, g.heli.u, q.ramp, 0, 1);
        else {
            const float roll = q.state == 1 ? 0 : .035f * sinf(g.time * .8f + b * 1.7f), nose = q.state == 1 ? 0 : .04f * sinf(g.time * 1.2f + b);
            const Vec ff = unit(f + Vec{0, 0, nose + (q.sink > 0 ? .10f : 0)}), ll = unit(l + Vec{0, 0, roll + (q.sink > 0 ? .22f : 0)});
            drawCraft(q.pos, ff, ll, unit(cross(ff, ll)), q.ramp, level, 1);
        }
        if (q.sink <= 0 && q.state != 1 && q.start <= 0) {         // Bugwelle und Kielwasser
            const float way = q.state == 2 ? -1 : 1;
            for (int s = -1; s < 2; s += 2) {
                const Vec a = q.pos + f * (4.6f * way) + l * (s * 1.5f), e = q.pos - f * (11 * way) + l * (s * 4.4f);
                const Corner p[4] = {{{a.x, a.y, .10f}, 0, .35f, 0xc0ffffff}, {{a.x + l.x * s * .9f, a.y + l.y * s * .9f, .08f}, 1, .35f, 0x60ffffff}, {{e.x, e.y, .06f}, 0, .5f, 0x00ffffff}, {{e.x + l.x * s * 3, e.y + l.y * s * 3, .06f}, 1, .5f, 0x00ffffff}};
                strip(M_SMOKE, p, 4);
            }
            if (d < 70) for (int k = 0; k < 4; ++k) {
                float t = g.time * 1.4f + k * .25f + b * .3f;
                t -= floorf(t);
                billboard(M_SMOKE, q.pos + f * (5.3f * way) + l * ((k & 1 ? 1 : -1) * (.9f + 1.4f * t)) + Vec{0, 0, .2f + 1.5f * t * (1 - t) * 2}, .5f + .8f * t, uint32_t((1 - t) * 150) << 24 | 0xf0f4f6, k);
            }
        }
    }
}

// Weißes Band durch das Minenfeld, dazu die Bangalore und was sonst herumliegt
void drawTape(const Game &g) {
    using namespace shore;
    if (g.breach > 0 && g.beach >= GAP && g.beach <= BUNKER) for (int k = 1; k + 2 < PATHS; ++k) {
        const Vec a = PATH[k], b = PATH[k + 1];
        const float l = flat(a, b);
        const int n = int(l / 1.6f) + 1;
        if (!visible(grounded((a + b) * .5f), l * .6f + 1)) continue;
        const Vec s{-(b.y - a.y) / l * .055f, (b.x - a.x) / l * .055f, 0};
        Corner c[18];
        int m = 0;
        for (int q = 0; q <= n && m + 2 <= 18; ++q) {
            Vec p = mix(a, b, q / float(n)) + Vec{.09f * sinf(q * 2.1f + k), .07f * sinf(q * 1.7f), 0};
            p.z = world.land(p.x, p.y) + .06f;
            const uint32_t w = q & 1 ? 0xffe8e6dc : 0xffd0cec4;
            c[m++] = {p - s, 0, 0, w};
            c[m++] = {p + s, 0, 0, w};
        }
        strip(M_PLAIN, c, m);
    }
    auto pipe = [&](Vec a, Vec b) { segment(M_PLAIN, a, b, .042f, 0xff4c5038, 0xff6a6e4c); };
    if (g.beach == WALL && !g.carrying) {
        const Vec o = grounded(TORPEDO) + Vec{0, 0, .12f};
        pipe(o - Vec{.7f, .3f, 0}, o + Vec{.8f, .35f, .03f});
        billboard(M_GLOW, o, .7f + .1f * sinf(g.time * 4), 0x70ffe8a0);
    }
    if (g.beach == BLOW && g.fuse >= 0) {
        const Vec o = grounded(BREACH);
        pipe(o + Vec{0, -2.2f, .45f}, o + Vec{0, 2.4f, .4f});
        billboard(M_GLOW, o + Vec{0, -2.2f, .45f}, .28f + .12f * sinf(g.time * 40), 0xffffc060);
    }
    if (g.beach == GAP && g.me.arm != THOMPSON) {
        const Vec o = grounded(DROP) + Vec{0, 0, .1f}, f = unit(Vec{.7f, .6f, .02f}), l{0, 0, 1};
        piece(P_SWORD, o, f, l, cross(f, l), lightAt(o));
        billboard(M_GLOW, o + Vec{0, 0, .1f}, .7f + .1f * sinf(g.time * 4), 0x60ffe0a0);
    }
    auto satchel = [&](Vec o) {
        for (int k = 0; k < 2; ++k) {
            const Vec r = k ? Vec{0, .2f, 0} : Vec{.26f, 0, 0}, s = k ? Vec{.26f, 0, 0} : Vec{0, .2f, 0};
            for (int e = -1; e < 2; e += 2) {
                const uint32_t c = k ? 0xff5c5a3c : 0xff706c4a;
                const Corner q[4] = {{o + r * e - s, 0, 0, c}, {o + r * e - s + Vec{0, 0, .34f}, 0, 0, c}, {o + r * e + s, 0, 0, c}, {o + r * e + s + Vec{0, 0, .34f}, 0, 0, c}};
                strip(M_PLAIN, q, 4);
            }
        }
        billboard(M_GLOW, o + Vec{0, 0, .4f}, .25f + .1f * sinf(g.time * 40), 0xffffc060);
    };
    if (g.beach == BUNKER && g.fuse >= 0) satchel(grounded(NEST_BACK) + Vec{0, -1.6f, 0});
    if (g.beach == FUSE) satchel(grounded(shore::CHARGE) + Vec{-.7f, -.3f, .1f});
    if (g.beach >= BATTERY && !g.me.gunner && flat(MG, view.o) < 60) {        // das MG auf den Säcken
        const Vec o = grounded(MG) + Vec{0, .42f, .80f}, f{0, 1, .02f}, l{-1, 0, 0};
        piece(P_M60, o, f, l, {0, 0, 1}, lightAt(o));
        if (g.beach == HOLD) billboard(M_GLOW, o, .9f + .1f * sinf(g.time * 4), 0x50ffe0a0);
    }
}

void drawBeach(const Game &g) {
    using namespace shore;
    loadMatrix(view);
    if (!submerged) { drawFleet(g.time); drawBalloons(g.time); }
    drawBoats(g);
    static constexpr struct { float big, near, reach; } size[shore::KINDS] = {
        {1.4f, 17, 150}, {2.6f, 0, 120}, {4.0f, 26, 190}, {1.6f, 11, 90}, {3.2f, 22, 230}, {3.1f, 0, 110}, {5.2f, 30, 262}, {3.2f, 20, 80}, {12, 60, 262}, {1.2f, 9, 60}, {4.6f, 24, 60}, {6.4f, 0, 190}, {1.1f, 0, 60}, {1.5f, 0, 70}, {3.2f, 24, 170}};
    for (const Site &s : SITES) {
        const auto &q = size[s.kind];
        const float d = flat({s.x, s.y}, view.o);
        if (d > fminf(q.reach * (.5f + .5f * ease), air.far + q.big) || (cramped && ((s.kind == shore::WIRE && d > 45) || (s.kind == HEDGEHOG && d > 60) || (s.kind == STEELGATE && d > 38)))) continue;
        if (s.kind == shore::WIRE && g.breach > 0 && fabsf(s.x - BREACH.x) < 3) continue;
        if (s.kind == shore::GUN && g.ruin > .1f) continue;
        Vec at{s.x, s.y, world.land(s.x, s.y)};
        if (!visible(at + Vec{0, 0, q.big * .4f}, q.big) || hidden(at, q.big * .7f, q.big)) continue;
        const uint32_t light = uint32_t(256 * clamp(lightAt(at + Vec{0, 0, 1}), 0, 1));
        const Mesh *m = &beachMesh[s.kind][d < q.near * ease || !beachMesh[s.kind][1].parts ? 0 : 1];
        if (s.kind == CASEMATE) m = &casemate[g.ruin > .1f ? 2 : d < q.near ? 0 : 1];
        if (s.kind == WRECKED) m = &craft[2];
        place(*m, at - Vec{0, 0, .04f}, s.yaw, 1, light);
        loadMatrix(view);
        if (s.kind == TANK && d < 120 && (int(s.x) & 3) != 1) {         // ausgebrannt, qualmt noch
            for (int k = 0; k < 4; ++k) {
                float t = g.time * .16f + k * .25f + s.x * .1f;
                t -= floorf(t);
                billboard(M_SMOKE, at + Vec{2.6f * t, 1.2f * t, 2.3f + 11 * t}, 1.1f + 4.2f * t, uint32_t((1 - t) * clamp(t * 8, 0, 1) * 190) << 24 | 0x24221f, s.x + k);
            }
        }
    }
    drawTape(g);
    // Mündungsfeuer der Nester, zu sehen vom Strand
    for (const Nest &n : g.nest) if (n.alive && n.cool > 0 && g.beach > NONE) {
        const Vec o = n.at + Vec{0, -3.5f, 1.75f};
        const float s = clamp(length(o - view.o) * .011f, .5f, 1.5f);
        billboard(M_GLOW, o, 2.1f * s, 0xffff9c38);
        billboard(M_GLOW, o, .8f * s, 0xfffff4d8);
    }
}

// Wer von der Masse dicht am Spieler steht, bekommt Gesicht, Hände und Gewehr
float heading6(const Extra &e) {
    if (e.mode == 1 || e.mode == 4) if (e.speed > .3f) return atan2f(e.post.y - e.pos.y, e.post.x - e.pos.x);
    return e.ours ? PI / 2 : -PI / 2;
}

void pickNear(const Game &g, int most) {
    stood = 0;
    for (int k = 0; k < shore::GIS + shore::GRENADIERS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active || e.mode == 0) continue;
        const float dx = e.pos.x - view.o.x, dy = e.pos.y - view.o.y, d2 = dx * dx + dy * dy, near = 15 * ease;
        if (d2 > near * near || !visible(e.pos + Vec{0, 0, 1}, 1.2f)) continue;
        const float d = sqrtf(d2) + (e.fall > 1 ? 3 : 0);          // Gefallene stehen hinten an
        int at = stood < most ? stood++ : most;
        if (at == most && (!most || close5[most - 1].d <= d)) continue;
        if (at == most) --at;
        while (at > 0 && close5[at - 1].d > d) { close5[at] = close5[at - 1]; --at; }
        close5[at] = {d, k};
    }
}

void drawNearMen(const Game &g) {
    for (int q = 0; q < stood; ++q) {
        const int k = close5[q].k;
        const Extra &e = g.extra[k];
        Soldier &m = standin[k % STANDINS];
        m = Soldier{};
        m.who = ENEMY;
        m.kind = Soldier::RIFLEMAN;
        m.active = true;
        m.pos = e.pos;
        m.yaw = heading6(e);
        m.speed = e.fall > 0 ? 0 : e.speed;
        m.phase = e.phase;
        m.ours = e.ours;
        m.look = uint8_t(k * 7 % 8);
        m.fall = clamp(e.fall * 2.2f, 0, 1);
        m.side = k & 1 ? 1 : -1;
        m.crouch = e.mode == 2 ? 1 : e.mode == 3 ? .75f : 0;
        m.ready = e.mode == 3 && !e.ours ? 1 : e.mode == 2 ? .5f : 0;
        m.flash = e.mode == 3 && e.sink > 0 ? .05f : 0;
        if (e.fall > 0) m.yaw = k * 1.3f;
        if (e.ours && e.fall > 0 && e.sink > 0) { m.lost = uint8_t(int(e.sink) == 1 ? 1 : int(e.sink) == 2 ? 6 : 3); m.burnt = .4f; }
        drawSoldier(m, g.time, g.heli);
    }
}

// Die Masse als Bilder aus tools/make_crowd.py 6
void drawMasses(const Game &g) {
    loadMatrix(view);
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * 1.2f, up{0, 0, 2.4f};
    for (int k = 0; k < shore::GIS + shore::GRENADIERS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        const float dx = e.pos.x - view.o.x, dy = e.pos.y - view.o.y, d2 = dx * dx + dy * dy;
        const bool lying = e.fall > .4f;
        if (d2 < (lying ? 1.7f : 3.6f) || d2 > air.far * air.far || (d2 < 256 && isClose(k)) || !visible(e.pos + Vec{0, 0, 1}, 1.4f)) continue;
        const float rel = wrap(atan2f(-dy, -dx) - heading6(e)), a = fabsf(rel), d = sqrtf(d2);
        int col, row = (a < 1.08f ? 0 : a < 2.1f ? 1 : 2) + (e.ours ? 0 : 3);
        if (lying) { col = k & 7; row = e.ours ? 6 : 7; }
        else if (e.mode == 2) col = 4;
        else if (e.mode == 3) col = e.ours ? k & 1 ? 4 : 6 : 5;
        else if (e.speed > .3f) col = int(e.phase * 4) & 3;
        else col = 7;
        float u = col * .125f + .002f, w = u + .121f;
        const float v = row * .125f + .002f;
        if (rel < 0 && !lying) { const float o = u; u = w; w = o; }
        const uint32_t c4 = 0xff000000 | uint32_t(246 * lightAt(e.pos)) * 0x10101u;
        const float dip = e.fall > 0 && !lying ? e.fall * 1.6f : 0;
        const Vec at = e.pos - Vec{0, 0, .12f}, high = up * (1 - dip);
        const Corner q[4] = {{at - side, u, v + .121f, c4}, {at - side + high, u, v, c4}, {at + side, w, v + .121f, c4}, {at + side + high, w, v, c4}};
        strip(M_CROWD, q, 4);
        if (d < 26 * ease && !lying && e.pos.z > .1f && e.mode) {
            const Vec l = unit(Vec{SUN.x, SUN.y, 0}), o = e.pos - l * .5f + Vec{0, 0, .04f}, n{-l.y, l.x, 0};
            const uint32_t s4 = 0x60101418;
            const Corner s[4] = {{o - l * .8f - n * .35f, 0, 0, s4}, {o + l * .8f - n * .35f, 1, 0, s4}, {o - l * .8f + n * .35f, 0, 1, s4}, {o + l * .8f + n * .35f, 1, 1, s4}};
            strip(M_SHADOW, s, 4);
        }
        if (e.mode == 3 && !e.ours && e.sink > 0) {
            const Vec o = e.pos + Vec{0, -.9f, 1.4f};
            billboard(M_GLOW, o, .9f, 0xffffa040);
            billboard(M_GLOW, o, .4f, 0xfffff4d0);
        }
    }
}

// Abgerissene Glieder und die Hunde
void drawTorn(const Game &g) {
    for (const shore::Dog &d : g.dog) if (d.active && flat(d.pos, view.o) < 130) drawDog(d, g.time);
    for (const shore::Chunk &q : g.chunk) if (q.age < 60 && flat(q.pos, view.o) < 34 * ease + 4 && visible(q.pos, .6f)) {
        const float c = cosf(q.turn), s = sinf(q.turn), a = q.turn * .37f;
        const Vec x = q.still ? Vec{cosf(a), sinf(a), 0} : Vec{c * cosf(a), c * sinf(a), s}, z = q.still ? Vec{-sinf(a) * .8f, cosf(a) * .8f, .6f} : Vec{-s * cosf(a), -s * sinf(a), c};
        if (q.kind == 2) prop(P_BESS + 2 < P_COUNT ? Prop(P_BESS + 2) : P_BESS, q.pos, x, z, lightAt(q.pos));
        else drawLimb(q.pos, x, z, q.kind, lightAt(q.pos));
    }
    loadMatrix(view);
}

// Lachen im Sand, Schlieren im Wasser, Kugeln in Reihen
void drawGore(const Game &g) {
    auto pool = [&](Vec p, float size, float turn, uint32_t c) {
        const float ground = world.height(p.x, p.y);
        const bool wet = ground < -.02f;
        if (submerged && wet) return;
        const float a = turn, r = wet ? size * 1.5f : size;
        const Vec f{cosf(a) * r, sinf(a) * r, 0}, l{-f.y * .7f, f.x * .7f, 0};
        Corner q[4];
        for (int k = 0; k < 4; ++k) {
            Vec e = p + f * (k & 1 ? 1.f : -1.f) + l * (k & 2 ? 1.f : -1.f);
            e.z = wet ? .07f : world.height(e.x, e.y) + .035f;
            q[k] = {e, float(k & 1), float(k >> 1), c};
        }
        strip(M_SHADOW, q, 4);
    };
    for (int k = 0; k < shore::GIS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active || e.fall < .4f || flat(e.pos, view.o) > 24 * ease || !visible(e.pos, 1.2f)) continue;
        pool(e.pos, fminf(.45f + e.fall * .12f, 1.0f), k * 1.3f, 0xb0500808);
    }
    for (int k = 0; k < Game::FOES; ++k) if (const Soldier &m = g.foe[k]; m.active && m.health <= 0 && m.fall > .5f && !m.ride && !m.lost && flat(m.pos, view.o) < 26) pool(m.pos, fminf(.45f + m.down * .12f, 1.0f), m.yaw, 0xb0500808);
    for (const shore::Spurt &q : g.spurt) if (q.age < .55f) {
        const float d = flat(q.pos, view.o), t = q.age / .55f;
        if (d > 110 || submerged || !visible(q.pos + Vec{0, 0, .6f}, 1)) continue;
        const float rise = sinf(fminf(t * 1.25f, 1) * PI * .62f) * (q.wet ? 1.5f : .95f), w = (.09f + .20f * t) * (1 + d * .012f);
        const uint32_t c = uint32_t((1 - t * t) * 235) << 24 | (q.wet ? 0xf0f4f6 : 0xa08c6c);
        const Vec s = view.r * w;
        const Corner p[4] = {{q.pos - s * 1.4f - Vec{0, 0, .1f}, 0, 1, c}, {q.pos - s + Vec{0, 0, rise}, 0, 0, c}, {q.pos + s * 1.4f - Vec{0, 0, .1f}, 1, 1, c}, {q.pos + s + Vec{0, 0, rise}, 1, 0, c}};
        strip(M_SMOKE, p, 4);
        billboard(M_SMOKE, q.pos + Vec{0, 0, .1f}, .18f + .35f * t, c, t);
    }
    if (submerged) {
        for (const shore::Trail &q : g.trails) if (q.age < 1.5f) {        // weiße Fäden aus Blasen
            const float run = clamp(q.age * 7, 0, 1), fade = clamp(1.5f - q.age, 0, 1);
            const Vec e = mix(q.a, q.b, run);
            const uint32_t c = uint32_t(fade * 210) << 24 | 0xf0ece0;
            segment(M_SMOKE, q.a, e, .035f + .05f * q.age, c & 0xffffff, c);
            segment(M_GLOW, mix(q.a, e, .3f), e, .012f, c & 0xffffff, c);
            for (int k = 0; k < 6; ++k) billboard(M_SMOKE, mix(q.a, e, (k + .5f) / 6) + Vec{.05f * sinf(k * 3.f + q.age * 4), 0, q.age * .22f}, .035f + .03f * (k % 3), c, k);
        }
        for (int k = 0; k < 16; ++k) {                      // Schwebstoffe und Luft
            auto in = [](float v, float o) { v = (v - o) / 5 + .5f; return o + (v - floorf(v) - .5f) * 5; };
            const Vec p{in(k * 1.93f + .1f * sinf(g.time + k), view.o.x), in(k * 3.17f, view.o.y), in(k * 1.31f + g.time * (k & 1 ? .5f : -.08f), view.o.z)};
            if (p.z < -.05f) billboard(M_SMOKE, p, k & 1 ? .035f : .02f, k & 1 ? 0xb0e0dcd0 : 0x90b09080, k);
        }
        // das Licht bricht von oben herein
        for (int k = 0; k < 5; ++k) {
            const float x = view.o.x - 5 + k * 2.6f + .5f * sinf(g.time * .5f + k), y = view.o.y + 4 + (k * 7 % 5);
            const uint32_t c = uint32_t(34 + 20 * sinf(g.time * .9f + k * 2)) << 24 | 0xe8c8a0;
            segment(M_BEAM, {x, y, .1f}, {x + 1.2f, y - .8f, -3.2f}, .5f, c, c & 0xffffff);
        }
    }
}

// Einschläge: eine Säule aus Sand oder Wasser, die hochsteht und zusammenfällt
void drawFountains(const Game &g) {
    for (const shore::Fount &q : g.fount) if (q.age < 3.2f) {
        const float d = length(q.pos - view.o), t = q.age, s = q.size;
        if (d > air.far || !visible(q.pos + Vec{0, 0, s * 2.5f}, s * 3.4f)) continue;
        const uint32_t c = blend(q.wet ? 0xffeef2f4 : 0xff6a5c48, air.horizon, clamp(d / air.far, 0, 1) * .6f) & 0xffffff;
        const int n = d < 60 ? 9 : 5;
        for (int k = 0; k < n; ++k) {
            const float j = k / float(n - 1), rise = (5.2f + 6.5f * j) * sqrtf(s), z = rise * t - 5.2f * t * t, a = k * 2.4f + q.pos.x, out = (.25f + (1 - j) * 1.1f) * t * s;
            if (z < -.6f) continue;
            const float fade = clamp(1.25f - t / 1.9f, 0, 1);
            billboard(M_SMOKE, q.pos + Vec{cosf(a) * out, sinf(a) * out, z + .2f}, s * (.45f + .55f * t + .3f * (1 - j)), uint32_t(fade * 225) << 24 | c, a + t);
        }
        if (!q.wet) for (int k = 0; k < (d < 60 ? 3 : 2); ++k)      // der Staub bleibt länger stehen
            billboard(M_SMOKE, q.pos + Vec{(k - 1) * s * .8f + t * .6f, 0, s * (.5f + .35f * t)}, s * (.8f + .75f * t), uint32_t(clamp(t * 5, 0, 1) * (1 - t / 3.2f) * 120) << 24 | c, k + t * .2f);
        else if (d < 90) billboard(M_SMOKE, q.pos + Vec{0, 0, .15f}, s * (1 + 1.6f * t), uint32_t((1 - t / 3.2f) * 110) << 24 | 0xf4f8fa, t);
    }
    // Rauchschleier über dem Strand, er zieht mit dem Wind nach Osten
    if (g.beach > shore::BOAT) for (int k = 0; k < 9; ++k) {
        auto in = [](float v, float o, float size) { v = (v - o) / size + .5f; return o + (v - floorf(v) - .5f) * size; };
        Vec p{in(k * 47.f + g.time * 1.1f, view.o.x, 190), 128 + (k * 37 % 80) + 4 * sinf(k * 2.f), 0};
        const float d = flat(p, view.o);
        if (d < 14 || dot(p - view.o, view.f) < 3) continue;
        p.z = world.height(p.x, p.y) + 2.4f;
        billboard(M_SMOKE, p, 9, uint32_t(clamp((d - 14) * .06f, 0, 1) * 62) << 24 | 0x8e8c88, k);
    }
}

// Jagdbomber im Tiefflug
void drawPlanes(const Game &g) {
    for (const Jet &j : g.jet) if (j.live) {
        const Vec f = unit(j.vel), l = unit(cross({0, 0, 1}, f)), u = cross(f, l);
        if (!visible(j.pos, 8)) continue;
        loadMatrix(view, f, l, u, j.pos);
        drawMesh(plane[length(j.pos - view.o) < 60 ? 0 : 1], 250);
        loadMatrix(view);
        billboard(M_GLOW, j.pos + f * 5.6f, 1.9f, 0x28e8e8e8);
    }
}

// Garand oder Thompson in den eigenen Händen
void drawArm(const Game &g) {
    const Player &m = g.me;
    if (!m.armed || m.gunner || g.sunk > 0 || m.arm == shore::SENTRY) return;
    const bool garand = m.arm == shore::GARAND, rail = m.arm == shore::RAIL, alien = m.arm == shore::PLASMA || m.arm == shore::PULSE || rail;
    const int slot = alien ? 2 : !garand;
    const float whole = shore::ARMS[m.arm].reload;
    const float z = m.zoom * m.zoom * (3 - 2 * m.zoom), t = m.reload > 0 ? clamp(1 - m.reload / whole, 0, 1) : 0, re = m.reload > 0 ? sinf(clamp(m.reload / whole, 0, 1) * PI) : 0;
    const float bx = sinf(m.bob) * .012f * (1 - z), bz = -fabsf(cosf(m.bob)) * .012f * (1 - z);
    View v = view, keep = view;
    v.o = {0, 0, 0}; v.f = {1, 0, 0}; v.r = {0, -1, 0}; v.u = {0, 0, 1};
    v.focal = 430;
    static constexpr Vec HIP[3] = {{.36f, -.135f, -.165f}, {.45f, -.135f, -.175f}, {.44f, -.15f, -.19f}}, EYE[3] = {{.40f, 0, -.082f}, {.46f, 0, -.098f}, {.48f, 0, -.135f}};
    const Vec eye = m.arm == shore::PULSE ? Vec{.60f, 0, -.158f} : EYE[slot];      // breites Gewehr: weiter weg und tiefer, sonst steht es vor dem Ziel
    const Vec at = mix(HIP[slot], eye, z) + Vec{-m.kick * (garand ? .055f : .028f), bx + m.sway * .02f, bz - re * .15f - clamp(m.pitch, -1, 1) * .012f};
    const float yaw = mix(.05f, 0, z) + m.sway * .05f, pitch = m.kick * (garand ? .05f : .02f) - re * .40f + mix(.03f, 0, z);
    const Vec ax = unit(Vec{1, yaw, pitch}), top = unit(Vec{0, -re * .55f, 1}), ay = unit(cross(top, ax)), az = cross(ax, ay);
    const float light = clamp(lightAt(m.pos) + (m.flash > 0 ? .3f : 0), 0, 1);
    view = v;
    auto part = [&](Prop p, Vec o) { loadMatrix(view, ax, ay, az, o); drawMesh(props[p], uint32_t(256 * light)); };
    part(alien ? P_PLASMA : garand ? P_BESS : P_SWORD, at);
    // Beim Garand drückt die Rechte den Rahmen von oben hinein, bei der Thompson holt die Linke das Magazin
    const float reach = sinf(clamp((t - .12f) / .3f, 0, 1) * PI) + .8f * sinf(clamp((t - .46f) / .34f, 0, 1) * PI);
    if (alien) {                                        // beim Laden streicht die Linke über die Zelle, bis sie wieder summt
        part(P_PLASMA_R, at);
        part(P_PLASMA_L, at + (rail || m.arm == shore::PULSE ? az * -.22f - ax * .08f : az * .13f - ax * .16f) * reach);
    } else if (garand) {
        part(P_BESS_R, at + (az * .12f + ax * .13f - ay * .05f) * reach);
        part(P_BESS_L, at);
    } else {
        part(P_SWORD_R, at);
        part(P_SHIELD_L, at + (az * -.24f - ax * .10f + ay * .06f) * reach);
    }
    if (m.flash > 0) {
        const Vec tip = at + ax * (alien ? .56f : garand ? .82f : .42f) + az * .03f;
        for (int k = 0; k < 2; ++k) {
            const float q = k ? .05f : .13f;
            const uint32_t c = alien ? k ? 0xffe8ffff : 0xff50d8ff : k ? 0xfffff8d8 : 0xffffa040;
            const Point p[4] = {{project(tip + Vec{0, q, -q}), 0, 1, c}, {project(tip + Vec{0, q, q}), 0, 0, c}, {project(tip + Vec{0, -q, -q}), 1, 1, c}, {project(tip + Vec{0, -q, q}), 1, 0, c}};
            emit(M_GLOW, p, 4);
        }
    }
    if (g.carrying && g.beach == shore::WALL) {         // das Rohr der Bangalore unter dem linken Arm
        loadMatrix(view);
        segment(M_PLAIN, {.35f, .30f, -.26f}, {1.9f, .22f, -.16f}, .035f, 0xff4c5038, 0xff6e7250);
    }
    view = keep;
    loadMatrix(view);
}
