// Kapitel 7: der Himmel über dem letzten Tag, das Mutterschiff von außen und
// innen, und der Einschlag. Gehört zu render.cpp.

Mesh mother[3], gear[last::KINDS][2], chamber[last::ROOM_COUNT], heart, hoop, bird[3][2];

float heat;                             // 0 ruhiger Morgen, 1 kurz vor dem Einschlag
bool vista;                             // auf der Brücke: vorn ist durch das Fenster die Welt zu sehen
int shot;                               // 0 Blick des Spielers, sonst eine der Kameras draußen

// Wie im Kino: Zwischen den Blicken durch das Fenster zeigen feste Kameras das Ganze
int shotAt(float t) {
    using namespace last;
    if (t > STRIKE - 4.6f && t < STRIKE + .3f) return 1;           // aus der Herde heraus
    if (t > QUAKE + .4f && t < QUAKE + 4.8f) return 2;             // im Wald, die Bodenwelle kommt
    if (t > WALL_AT + .6f && t < WALL_AT + 5.2f) return 3;         // Schiff und Druckwelle
    if (t > CLIMB + 6.5f && t < CLIMB + 11.5f) return 4;           // Steigflug aus dem Feuer
    if (t > ORBIT - .5f && t < ORBIT + 5.5f) return 5;             // der brennende Planet
    if (t > JUMP + 2.2f) return 6;                                 // in den Spalt
    return 0;
}
constexpr float SWALLOWED = last::WALL_AT + 5.9f, ABOVE = last::CLIMB + 7.5f;        // die Wolke erreicht das Schiff, es bricht oben heraus
bool overLand() { return strikeTime < 0 ? !within || vista : strikeTime < SWALLOWED; }        // Karte und Pflanzen zeichnen?
bool inSpace() { return strikeTime > last::ORBIT - .5f; }

float heatOf(const Game &g) { return clamp((last::starAt(g.time, g.fate, g.stageTime) - .12f) * (1 / .88f), 0, 1); }

const Air OUTSIDE7{}, INSIDE7{};        // nur als Merkmal für setScene
Air doomAir() {
    if (within && strikeTime < 0 && !vista) return {0xff120e18, 34, 130, {.86f, .84f, 1.02f}, {.66f, .70f, .92f}};
    const Vec key = within ? Vec{1.04f, .82f, .74f} : mix(Vec{1.08f, .88f, .64f}, Vec{1.18f, .64f, .34f}, heat), sky = within ? Vec{.70f, .64f, .82f} : mix(Vec{.94f, .88f, .92f}, Vec{.84f, .56f, .56f}, heat);
    const float t = strikeTime;
    if (t < 0 && !vista) return {blend(0xffdcbf94, 0xffc4683a, heat), mix(24, 16, heat), mix(FAR, 165, heat), key, sky};
    using namespace last;
    if (t < STRIKE) return {blend(0xffc4683a, 0xffd07a40, clamp(t / STRIKE, 0, 1)), 60, 430, key, sky};
    if (t < SWALLOWED) return {blend(0xfff0a860, 0xff8a4426, (t - STRIKE) / 12), 60, 430, key, sky};
    if (t < ABOVE) return {blend(0xff6a3a26, 0xff2c1a18, (t - SWALLOWED) / (ABOVE - SWALLOWED)), 20, 170, key, sky};
    return {0xff140c10, 200, 900, {.96f, .80f, .84f}, {.60f, .62f, .92f}};
}
// Stufen, damit der Nebel nicht in jedem Bild neu geladen wird
int hourOf() { return vista * 8192 + within * 4096 + (strikeTime < 0 ? int(heat * 40) : 100 + int(strikeTime * 5)); }

// ---------------------------------------------------------------- Kamera

last::Flight flight;                    // Lage des Schiffs in diesem Bild
struct Axes { Vec r, f, u; } hull7;
__attribute__((noinline)) Axes axesOf(const last::Flight &q) {
    const float cy = cosf(q.yaw), sy = sinf(q.yaw), cp = cosf(q.pitch), sp = sinf(q.pitch), c = cosf(q.roll), s = sinf(q.roll);
    const Vec f{cy * cp, sy * cp, sp}, r{sy, -cy, 0}, u = cross(r, f);
    return {r * c - u * s, f, u * c + r * s};
}

// Von drinnen nach draußen: dieselbe Haltung des Kopfes, aber am Bug des Schiffs
void lookOutside() {
    const Vec p = view.o - last::WINDOW - Vec{0, 0, 2};
    auto turn = [&](Vec v) { return hull7.r * v.x + hull7.f * v.y + hull7.u * v.z; };
    view.o = flight.pos + turn(p);
    view.f = turn(view.f); view.r = turn(view.r); view.u = turn(view.u);
    camera = view.o;
}

void aimAt(Vec from, Vec to, float roll = 0) {
    view.o = from;
    view.f = unit(to - from);
    view.r = unit(cross(view.f, {0, 0, 1}));
    view.u = cross(view.r, view.f);
    if (roll != 0) { const float c = cosf(roll), s = sinf(roll); const Vec r = view.r * c + view.u * s; view.u = view.u * c - view.r * s; view.r = r; }
}

constexpr Vec SPACE{0, 0, 4000};        // dort oben steht nichts im Weg
void lookShot() {
    using namespace last;
    const float t = strikeTime;
    auto floorAt = [](float x, float y) { return fmaxf(world.height(x, y), 0); };
    if (shot == 1) {
        const float q = t - STRIKE + 4.6f;
        aimAt({214 + q * .5f, 118 + q * .3f, floorAt(214, 118) + 1.7f}, {222 + q * .4f, 200, floorAt(214, 118) + 16 - q * 1.2f});
    } else if (shot == 2) {
        const float q = t - QUAKE - .4f, y = 104 - q * 3;
        aimAt({226, y, floorAt(226, 104) + 9 + heave(y) * .9f}, {222, 190, floorAt(226, 104) + 6 + heave(y) * .8f}, .10f * sinf(q * 2) * clamp(q - 2.4f, 0, 1));
    } else if (shot == 3) {
        const float q = t - WALL_AT - .6f;
        aimAt({22 - q * 3, -118 + q * 7, 66 + q * 2}, {226, 150, 66 + q * 5});
    } else if (shot == 4) {
        const float q = t - CLIMB - 6.5f;
        aimAt(flight.pos + Vec{-168 + q * 8, -120 + q * 26, -30 - q * 7}, flight.pos + Vec{10, 20, 4 + q * 3}, -.06f);
    } else if (shot == 5) {
        const float q = t - ORBIT + .5f;
        aimAt(SPACE + Vec{-150 - q * 5, -230 + q * 4, 52 + q * 6}, SPACE + Vec{60, 260, -70}, .10f);
    } else if (shot == 6) {
        const float q = t - JUMP - 2.2f;
        aimAt(SPACE + Vec{-60 + q * 6, -250, 46}, SPACE + Vec{0, 160, 0}, -.05f * q);
    }
    camera = view.o;
}

// ---------------------------------------------------------------- Himmel

// Bogen am Himmel zwischen zwei Richtungen
void skyStreak(Vec a, Vec b, float w, uint32_t head, uint32_t tail_) {
    const Vec o = view.o + a * 560, e = view.o + b * 560, n = unit(cross(o - e, view.f)) * w;
    const Point p[4] = {{project(e - n), 0, .5f, tail_}, {project(e + n), 1, .5f, tail_}, {project(o - n), 0, .5f, head}, {project(o + n), 1, .5f, head}};
    emit(M_BEAM, p, 4);
}
ALONE Vec dirOf(float a, float e) { return {cosf(a) * cosf(e), sinf(a) * cosf(e), sinf(e)}; }

void starfield(float time, float strength) {
    for (int k = 0; k < 110; ++k) {
        const float a = k * 2.399963f, z = -.9f + 1.86f * float(k * 37 % 110) / 110, r = sqrtf(1 - z * z);
        const Vec d{cosf(a) * r, sinf(a) * r, z};
        if (dot(d, view.f) < .5f || (!inSpace() && z < .12f)) continue;
        const float far = inSpace() ? 10 : 1;           // hinter dem Planeten
        sprite(M_GLOW, d, 590 * far, (2.2f + (k % 7 == 0) * 2.2f) * far, uint32_t((130 + 80 * sinf(time * 1.7f + k)) * strength) << 24 | (k % 5 ? 0xd8e4ff : 0xffe4c0));
    }
}

// Der Stern, der keiner ist: Kopf, Hof und ein Schweif, der von der Bahn wegzeigt
ALONE void drawStar(float az, float el, float size, float time) {
    const Vec d = dirOf(az, el), back = dirOf(az - .30f - .25f * size, el + .34f + .30f * size);
    const float throb = 1 + .04f * sinf(time * 9) + .03f * sinf(time * 23);
    sprite(M_GLOW, d, 588, (90 + 330 * size) * throb, 0x70ff9050);
    for (int k = 7; k > 0; --k) {
        const float q = k / 7.f;
        sprite(M_GLOW, unit(mix(d, back, q)), 588, (16 + 60 * size) * (1 - q * .55f) * throb, uint32_t(150 * (1 - q) + 14) << 24 | (k < 3 ? 0xffd890 : 0xff8848));
    }
    skyStreak(d, back, 7 + 30 * size, 0xb0ffc080, 0x00ff6030);
    sprite(M_GLOW, d, 586, (34 + 120 * size) * throb, 0xe0ffd8a0);
    sprite(M_GLOW, d, 585, 13 + 62 * size, 0xffffffff);
    sprite(M_GLOW, d, 584, 9 + 40 * size, 0xffffffff);
}

// Was nach dem Einschlag über dem Horizont steht: Feuerball, Pilz, Auswurf, Ring in den Wolken
ALONE void drawFireball(float age, float time) {
    constexpr float AZ = 1.52f;
    const float open = 1 - expf(-age * .55f), fade = clamp(1.15f - age * .03f, .4f, 1);
    sprite(M_GLOW, dirOf(AZ, .03f), 588, 210 + 430 * open, uint32_t(200 * fade) << 24 | 0xff7830);
    sprite(M_GLOW, dirOf(AZ, .02f), 587, 120 + 260 * open, uint32_t(230 * fade) << 24 | 0xff8c48);
    // Säule und Hut aus Rauch, von unten beleuchtet
    for (int k = 0; k < 13; ++k) {
        const float q = k / 12.f, h = q * (.10f + .055f * fminf(age, 13)), wide = (q > .7f ? 1.5f : .75f - .3f * q) * (30 + 9 * fminf(age, 14)), side = (k % 3 - 1) * wide * (q > .7f ? .0021f : .0009f);
        sprite(M_SMOKE, dirOf(AZ + side, h), 584 - k, wide, uint32_t(235 * clamp(age * 1.4f - q, 0, 1)) << 24 | (blend(0xffffa050, 0xff4a2420, clamp(q * 1.2f + age * .02f, 0, 1)) & 0xffffff));
    }
    sprite(M_GLOW, dirOf(AZ, .0f), 583, 90 + 110 * open, uint32_t(255 * clamp(1.3f - age * .05f, .3f, 1)) << 24 | 0xffcc98);
    // der Ring, der den Himmel aufwischt
    if (age < 12) {
        const float r = .10f + .125f * age, w = .02f + .008f * age;
        const uint32_t c = uint32_t(120 * clamp(1 - age / 12, 0, 1)) << 24 | 0xffe8d0;
        Point p[18];
        for (int half = 0; half < 2; ++half) {
            for (int k = 0; k <= 8; ++k) for (int e = 0; e < 2; ++e) {
                const float a = PI * (k + half * 8) / 16, rr = r + (e ? w : -w);
                p[k * 2 + e] = {project(view.o + dirOf(AZ + cosf(a) * rr, sinf(a) * rr * .8f) * 580), float(e), .5f, c};
            }
            emit(M_BEAM, p, 18);
        }
    }
    // glühender Auswurf auf hohen Bahnen, erst wenige, dann der ganze Himmel
    for (int k = 0; k < 34; ++k) {
        const float late = k < 16 ? .15f * k : 3 + .55f * (k - 16), life = 5.5f + (k * 7 % 5);
        float q = age - late;
        if (q < 0) continue;
        q = fmodf(q, life + 2);
        if (q > life) continue;
        const float spread = ((k * 11 % 34) / 33.f - .5f) * 2, up = .20f + .05f * (k * 5 % 7), g = up * 1.75f / life;
        auto at = [&](float s) { return dirOf(AZ + spread * (.08f + .20f * s), .02f + up * s - g * s * s * .5f); };
        skyStreak(at(q), at(fmaxf(q - .55f - .1f * (k % 4), 0)), 2.2f + k % 3, uint32_t(230 * clamp((life - q) * 1.5f, 0, 1)) << 24 | 0xffd8a0, 0x00ff5020);
        sprite(M_GLOW, at(q), 580, 5 + k % 4 * 2, 0xd0ffc890);
    }
    (void)time;
}

// Wolkendecke aus Staub von oben, in den Rissen glüht es
ALONE void drawAshes(float top, float time) {
    static constexpr float ring[] = {0, 70, 150, 260, 400, 590};
    constexpr int SEG = 20;
    auto shade = [&](float x, float y) {
        const float n = sinf(x * .021f + time * .11f) * sinf(y * .017f - time * .07f) + .6f * sinf(x * .047f + y * .031f) + .4f * sinf(y * .071f - x * .053f + time * .2f);
        return blend(0xff2a1a1a, n > .75f ? 0xffffa050 : 0xffa04420, clamp(n * .8f + .1f, 0, 1));
    };
    for (int r = 0; r < 5; ++r) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int k = 0; k <= SEG / 2; ++k) for (int e = 0; e < 2; ++e) {
            const float a = 2 * PI * (k + half * SEG / 2) / SEG, d = ring[r + e], x = view.o.x + cosf(a) * d, y = view.o.y + sinf(a) * d;
            p[k * 2 + e] = {project({x, y, top + 6 * sinf(x * .03f + time * .3f)}), 0, 0, blend(shade(x, y), 0xff3a1c18, d / 640)};
        }
        emit(M_SKY, p, SEG + 2);
    }
    for (int k = 0; k < 18; ++k) {                      // Fetzen, die herausquellen
        const float a = k * 2.4f, d = 50 + (k * 53 % 18) * 24, x = view.o.x + cosf(a) * d, y = view.o.y + sinf(a) * d;
        if (!visible({x, y, top}, 60)) continue;
        billboard(M_SMOKE, {x, y, top + 8}, 34 + k % 5 * 9, 0xc0000000 | (k & 1 ? 0x3a2422 : 0x7a3c24), a + time * .03f);
    }
}

// Der Planet als Netz um den Einschlagspunkt: Feuerring und Wellen sind darum einfach Reihen
ALONE void drawGlobe(Vec center, float R, float t) {
    using namespace last;
    const Vec pole = unit(Vec{-.12f, -.62f, .62f}), e1 = unit(cross(pole, {.3f, .2f, 1})), e2 = cross(pole, e1), sun = unit(Vec{-.75f, -.35f, .35f});
    constexpr int ROWS = 26, COLS_ = 30;
    static float land[ROWS + 1][COLS_ + 1];
    static bool known;
    auto angleOf = [](int r) { const float q = float(r) / ROWS; return q * (.9f + 1.0f * q); };
    if (!known) {
        known = true;
        for (int r = 0; r <= ROWS; ++r) for (int k = 0; k <= COLS_; ++k) {
            const float th = angleOf(r), a = 2 * PI * k / COLS_;
            const Vec v{sinf(th) * cosf(a), sinf(th) * sinf(a), cosf(th)};
            land[r][k] = sinf(v.x * 5 + 1) * sinf(v.y * 6 + 2) + .6f * sinf(v.z * 9 + v.x * 7) + .45f * sinf(v.y * 15 - v.x * 12) * sinf(v.z * 13);
        }
    }
    sprite(M_GLOW, unit(center - view.o), length(center - view.o), R * 1.36f, 0x80ff9060);
    sprite(M_GLOW, unit(center - view.o), length(center - view.o), R * 1.20f, 0x9070a8e0);
    const float front = .34f + .052f * (t - ORBIT);
    static Point row[2][COLS_ + 1];
    static Vec at[2][COLS_ + 1];
    for (int r = 0; r <= ROWS; ++r) {
        const float th = angleOf(r), s = sinf(th), c = cosf(th);
        for (int k = 0; k <= COLS_; ++k) {
            const float a = 2 * PI * k / COLS_, n = land[r][k];
            const Vec v = pole * c + e1 * (s * cosf(a)) + e2 * (s * sinf(a));
            const float day = clamp(dot(v, sun) * 1.3f + .22f, .05f, 1), edge = th - front - .035f * n;
            uint32_t col = n > .25f ? blend(0xff6a7446, 0xff8a7a50, clamp(n - .4f, 0, 1)) : blend(0xff1c4468, 0xff30688a, clamp(n + .8f, 0, 1));
            const float cloud = clamp(sinf(a * 5 + th * 9) * sinf(th * 13 - a * 2) * 1.4f - .3f, 0, .8f);
            col = blend(0xff000000, blend(col, 0xffe8ecf0, cloud), day);
            if (edge < .02f) {                          // verbrannt: Glut und Ruß, in der Mitte weiß
                const float core = expf(-th * th * 26), vein = clamp(.45f + .5f * sinf(a * 7 + th * 22 + n * 2) * sinf(th * 31 - a * 3 + t * .3f), 0, 1);
                col = blend(blend(0xff2c100c, 0xffe85818, vein * (.55f + .45f * core)), 0xfffff0c0, core);
            }
            const float ring = expf(-edge * edge * 700);
            col = blend(col, 0xffffe0a0, ring * .95f);
            at[r & 1][k] = v;
            row[r & 1][k] = {project(center + v * R), 0, 0, col};
        }
        if (!r) continue;
        for (int k = 0; k < COLS_; k += 8) {
            Point p[18];
            int n = 0, back = 0;
            for (int q = k; q <= k + 8 && q <= COLS_; ++q) for (int e = 0; e < 2; ++e) {
                const int from = (r - 1 + e) & 1;
                back += dot(center + at[from][q] * R - view.o, at[from][q]) > 0;
                p[n++] = row[from][q];
            }
            if (back < n) emit(M_SKY, p, n);
        }
    }
    for (int k = 0; k < 40; ++k) {                      // der Auswurf kommt überall wieder herunter
        const float a = k * 2.399963f, life = fmodf(t * .4f + k * .377f, 1), th = front + .05f + .75f * float(k * 17 % 40) / 40;
        const Vec v = pole * cosf(th) + e1 * (sinf(th) * cosf(a)) + e2 * (sinf(th) * sinf(a)), p = center + v * (R * 1.012f);
        if (dot(p - view.o, v) > 0) continue;
        billboard(M_GLOW, p, 3 + 4 * sinf(life * PI), uint32_t(220 * sinf(life * PI)) << 24 | 0xffb070);
    }
}

void drawDoomSky(const Game &g) {
    using namespace last;
    loadMatrix(view);
    const float t = strikeTime, time = g.time;
    if (inSpace()) {
        starfield(time, 1);
        const Vec ship = shot ? SPACE : view.o;
        // unter dem Bug kippt der Planet weg, wenn das Schiff sich zum Spalt dreht
        const float turn = smooth(ORBIT + 5.5f, JUMP, t);
        const Vec globe = shot == 6 ? SPACE + Vec{-420, 120, -900} : shot ? SPACE + Vec{120, 640, -560} : ship + Vec{140 - 300 * turn, 900 - 260 * turn, -560 - 330 * turn};
        drawGlobe(globe, shot == 6 ? 620 : shot ? 470 : 640, t);
        return;
    }
    const uint32_t HORIZON = air.horizon;
    if (t > SWALLOWED && t < ABOVE) {                   // mitten in der Wolke: nur Wirbel und Funken
        for (int b = 0; b < 3; ++b) for (int half = 0; half < 2; ++half) {
            static constexpr float el[] = {-1.5f, -.3f, .35f, 1.5f};
            Point p[14];
            for (int k = 0; k <= 6; ++k) for (int q = 0; q < 2; ++q) {
                const float a = 2 * PI * (k + half * 6) / 12, e = el[b + 1 - q], n = .5f + .5f * sinf(a * 3 + time * 2.1f + e * 4);
                p[k * 2 + q] = {project(view.o + dirOf(a, e) * 3000), 0, 0, blend(HORIZON, b == 0 ? 0xffb0501c : 0xff4a2618, n * .8f)};
            }
            emit(M_SKY, p, 14);
        }
        for (int k = 0; k < 26; ++k) {
            const float q = fmodf(k * .391f + time * (.75f + .05f * (k % 5)), 1), side = ((k * 7 % 26) / 25.f - .5f) * 110, up = ((k * 11 % 26) / 25.f - .5f) * 70;
            const Vec p = view.o + hull7.f * (190 * (1 - q) + 14) + hull7.r * side + hull7.u * up;
            billboard(M_SMOKE, p, 20 + 14 * q, uint32_t(190 * sinf(q * PI)) << 24 | (k % 3 ? 0x5a3222 : 0xb0602c), k * 2 + time);
            if (k & 1) segment(M_GLOW, p + Vec{4, 0, 6}, p + Vec{4, 0, 6} + hull7.f * 16, .5f, 0xffffc070, 0x00ff6020);
        }
        return;
    }
    const float after = t > STRIKE ? t - STRIKE : 0, dark = t > ABOVE ? 1 : clamp(after * .06f, 0, 1);
    const uint32_t low = blend(blend(0xffdcb884, 0xffd0602c, heat), 0xff7a3018, dark), mid = blend(blend(0xffb4b8a8, 0xff8a4030, heat), 0xff301418, dark), high = blend(blend(0xff7498ac, 0xff45242e, heat), 0xff0a060c, dark);
    struct { float el; uint32_t c; } band[] = {{-1.2f, blend(HORIZON, 0xff4a2c1a, .75f)}, {-.30f, blend(HORIZON, 0xff4a2c1a, t >= 0 || vista ? .6f : 0)}, {-.01f, HORIZON}, {.03f, HORIZON}, {.17f, low}, {.50f, mid}, {1.55f, high}};
    constexpr int SEG = 16;
    const float blaze = t < STRIKE ? .45f + .3f * heat : clamp(1.1f - after * .02f, .5f, 1);
    for (int b = t >= 0 || vista ? 0 : 1; b < 6; ++b) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int k = 0; k <= SEG / 2; ++k) for (int q = 0; q < 2; ++q) {
            const float a = 2 * PI * (k + half * SEG / 2) / SEG, e = band[b + 1 - q].el;
            const Vec dir = dirOf(a, e);
            const float glow = clamp(dot(dir, dirOf(1.55f, .15f)), 0, 1);
            p[k * 2 + q] = {project(view.o + dir * 3000), 0, 0, blend(band[b + 1 - q].c, after > 0 ? 0xffffa050 : 0xffffe0a8, glow * glow * glow * blaze * (e < 0 ? .4f : 1))};
        }
        emit(M_SKY, p, SEG + 2);
    }
    if (t > ABOVE) {
        starfield(time, clamp((t - ABOVE) * .15f, 0, .8f));
        drawAshes(fminf(150, view.o.z - 40), time);
        sprite(M_GLOW, dirOf(1.55f, -.02f), 588, 420, 0xa0ff6a28);
        for (int k = 0; k < 22; ++k) {                  // der Auswurf fliegt höher als wir
            const float q = fmodf(time * .16f + k * .413f, 1), a = .4f + (k * 13 % 22) * .11f;
            skyStreak(dirOf(a + q * .25f, .05f + 1.0f * q - .55f * q * q), dirOf(a + q * .25f - .02f, .0f + 1.0f * (q - .05f) - .55f * q * q), 2.5f + k % 3, uint32_t(200 * sinf(q * PI)) << 24 | 0xffd090, 0x00ff5020);
        }
        return;
    }
    // Ferne Berge, zwei Reihen, davor Dunst
    for (int layer = 0; layer < 2; ++layer) {
        const uint32_t c = blend(blend(layer ? 0xff9a8c78 : 0xffb8a890, layer ? 0xff5a2c22 : 0xff8a4a30, heat), 0xff24100e, dark * .8f);
        Point p[26];
        for (int part = 0; part < 6; ++part) {
            for (int k = 0; k <= 12; ++k) {
                const int i = part * 12 + k;
                const float a = i * (2 * PI / 72), dist = layer ? 490 : 545, h = (layer ? .035f : .065f) + .05f * fabsf(sinf(a * 3 + layer)) + .03f * fabsf(sinf(a * 7 + 1)) + .012f * sinf(a * 23);
                const Vec d{cosf(a), sinf(a), 0};
                p[k * 2] = {project(view.o + (d + Vec{0, 0, h}) * dist), 0, 0, c};
                p[k * 2 + 1] = {project(view.o + (d + Vec{0, 0, -.06f - view.o.z * .0015f}) * dist), 0, 0, HORIZON};
            }
            emit(M_SKY, p, 26);
        }
    }
    for (int k = 0; k < 9; ++k) {                       // Schleierwolken, vom Stern angeleuchtet
        const float a = k * .73f + time * .002f, e = .22f + .10f * (k * 5 % 4);
        const Vec d = dirOf(a, e);
        if (dot(d, view.f) < .25f) continue;
        const float lit = clamp(dot(d, dirOf(1.55f, .4f)), 0, 1);
        const Vec o = view.o + d * 566, r = Vec{-sinf(a), cosf(a), 0} * (120 + k * 31 % 80), u{0, 0, 13.f + k * 5 % 11};
        const uint32_t c = 0x58000000 | (blend(blend(0xffc8b8a8, 0xff703028, heat), 0xffffc080, lit * .8f) & 0xffffff);
        const Point p[4] = {{project(o - r - u), 0, 1, c}, {project(o - r + u), 0, 0, c}, {project(o + r - u), 1, 1, c}, {project(o + r + u), 1, 0, c}};
        emit(M_SMOKE, p, 4);
    }
    if (t < 0) {
        sprite(M_GLOW, unit(Vec{SUN.x, SUN.y, .55f}), 590, 150, 0x60fff0c8);
        sprite(M_GLOW, unit(Vec{SUN.x, SUN.y, .55f}), 590, 40, 0xe0fffbe8);
        drawStar(1.50f, .50f - .12f * heat, .05f + .60f * heat * heat, time);
    } else if (t < STRIKE) {
        const float q = t / STRIKE;
        drawStar(1.62f - .10f * q, .40f - .43f * q * q * q, .65f + .5f * q, time);
    } else drawFireball(after, time);
}

// Die Druckwelle: eine Wand aus Staub und Feuer quer über die Karte
ALONE void drawWall(const Game &g) {
    const float t = strikeTime, wy = last::wallAt(t);
    if (t < last::WALL_AT - 2.5f || t > SWALLOWED) return;
    loadMatrix(view);
    constexpr int N = 24;
    const float mid = 228, step = 46;
    static constexpr float level[] = {-.06f, .10f, .34f, .66f, 1};
    auto front = [&](float x) { const float d = (x - mid) * .0021f; return wy + 95 * d * d + 7 * sinf(x * .05f + t * 1.3f); };
    auto tall = [&](float x) { return 118 + 24 * sinf(x * .023f + 1) + 9 * sinf(x * .041f + t * .9f); };
    for (int b = 0; b < 4; ++b) for (int part = 0; part < 3; ++part) {
        Point p[18];
        for (int k = 0; k <= 8; ++k) for (int e = 0; e < 2; ++e) {
            const float x = mid + (part * 8 + k - N / 2) * step, h = level[b + e], n = .5f + .5f * sinf(x * .07f + h * 9 - t * 3) * sinf(x * .031f - h * 5 + t * 1.1f);
            const uint32_t c = b + e == 0 ? 0xffffa858 : blend(blend(0xffd8702c, 0xff6a3422, h * 1.5f), 0xff2e1814, clamp(h * 1.1f - .3f + .5f * n * h, 0, 1));
            const Vec v{x, front(x) + h * h * -26 + h * 40 * n, tall(x) * h};
            p[k * 2 + e] = {project(v), 0, 0, blend(c, 0xffc87840, clamp(length(v - view.o) * .0016f - .35f, 0, .5f))};
        }
        emit(M_SKY, p, 18);
    }
    for (int k = 0; k < 40; ++k) {                      // davor rollt und quillt es
        const float x = mid + ((k * 17 % 40) / 39.f - .5f) * 620, h = (k % 4) / 3.f, roll = t * (1.3f + .1f * (k % 5));
        const Vec v{x, front(x) - 10 - 24 * h * h + 5 * sinf(roll + k), 9 + tall(x) * h * .9f};
        if (!visible(v, 50)) continue;
        billboard(M_SMOKE, v, 30 + 9 * (k % 3) + 10 * h, 0xe0000000 | (h < .2f ? 0xf09048 : h < .5f ? 0x9a5030 : h < .8f ? 0x5a3024 : 0x3a2220), k + roll * .4f);
    }
    for (int k = 0; k < 22; ++k) {                      // die Krone wallt über
        const float x = mid + (k - 10.5f) * 40, roll = t * .9f + k * 2.3f;
        const Vec v{x, front(x) - 30 + 6 * sinf(roll), tall(x) * .97f + 5 * sinf(roll * 1.3f)};
        if (visible(v, 60)) billboard(M_SMOKE, v, 44 + 8 * (k % 3), 0xf0000000 | (k & 1 ? 0x46281e : 0x37201c), k + roll * .3f);
    }
    for (int k = 0; k < 14; ++k) {                      // am Fuß brennt es
        const float x = mid + (k - 6.5f) * 44;
        const Vec v{x, front(x) - 6, 8};
        if (visible(v, 40)) billboard(M_GLOW, v, 44 + 8 * sinf(t * 11 + k), 0x90ff8030);
    }
    (void)g;
}

// ---------------------------------------------------------------- Schiff, Käfige, Fähren

ALONE void drawMother(Vec at, const Axes &a, float time, float burn) {
    const float d = length(at - view.o);
    if (!visible(at, 105)) return;
    loadMatrix(view, a.f, a.r * -1, a.u, at);
    drawMesh(mother[d < 260 ? 0 : 1], 256);
    loadMatrix(view);
    for (int k = 0; k < 5; ++k) {                       // Triebwerke an den Hörnern der Sichel
        const float q = k - 2.f;
        const Vec p = at - a.f * (62 - q * q * 9) + a.r * (q * 23) - a.u * 1;
        const float s = (7 + 9 * burn) * (1 + .08f * sinf(time * 17 + k * 2));
        billboard(M_GLOW, p, s * 1.6f, 0xa060ffd0);
        billboard(M_GLOW, p, s * .6f, 0xffe8fff8);
        if (burn > .2f) segment(M_BEAM, p, p - a.f * (40 * burn), s * .8f, 0xc070ffd8, 0x0040c0a0);
    }
}

ALONE void drawBeam(const Game &g) {
    using namespace last;
    const float strong = g.fate == RUN || g.fate == LIFT ? 1 : .35f, z = world.height(BEAM.x, BEAM.y), top = SHIP.z - 6, t = g.time;
    const Vec foot{BEAM.x, BEAM.y, z}, side = unit(Vec{view.r.x, view.r.y, 0});
    if (!visible(foot + Vec{0, 0, 40}, 45)) return;
    for (int k = 0; k < 3; ++k) {
        const float w = (k == 0 ? 5.6f : k == 1 ? 3.6f : 1.6f) * (1 + .04f * sinf(t * 6 + k * 2));
        const uint32_t c = uint32_t((k == 0 ? 70 : k == 1 ? 90 : 110) * strong) << 24 | (k == 2 ? 0xe0fff4 : 0x58e8c0);
        const Point p[4] = {{project(foot - side * w), 0, .5f, c}, {project(foot - side * (w * .7f) + Vec{0, 0, top - z}), 0, .5f, c}, {project(foot + side * w), 1, .5f, c}, {project(foot + side * (w * .7f) + Vec{0, 0, top - z}), 1, .5f, c}};
        emit(M_BEAM, p, 4);
    }
    for (int k = 0; k < 6; ++k) {                       // Ringe wandern hinauf
        const float q = fmodf(t * .28f + k / 6.f, 1), h = q * q * (top - z), r = 5.4f - 1.4f * q;
        const uint32_t c = uint32_t(190 * strong * sinf(q * PI)) << 24 | 0x90ffe0;
        Point p[18];
        for (int i = 0; i <= 8; ++i) for (int e = 0; e < 2; ++e) p[i * 2 + e] = {project(foot + Vec{cosf(i * PI / 4) * (r + e * .5f), sinf(i * PI / 4) * (r + e * .5f), h + e * .5f}), float(e), .5f, c};
        emit(M_BEAM, p, 18);
    }
    billboard(M_GLOW, foot + Vec{0, 0, .6f}, 8, uint32_t(120 * strong) << 24 | 0x70ffd8);
    billboard(M_GLOW, {BEAM.x, BEAM.y, top}, 15, uint32_t(200 * strong) << 24 | 0x90ffe0);
}

ALONE void bars(const last::Site &s, float z, float a, float b, float h, float time) {
    const float c = cosf(s.yaw), n = sinf(s.yaw);
    auto at = [&](float x, float y, float up) { return Vec{s.x + x * c - y * n, s.y + x * n + y * c, z + up}; };
    const uint32_t col = 0x9050ffc8;
    const int many = a > 2 ? 7 : 4;
    const float w = a > 2 ? .10f : .05f;
    for (int side = 0; side < 4; ++side) for (int k = 0; k < many; ++k) {
        const float q = (k + .5f) / many * 2 - 1, x = side & 1 ? q * a : (side ? -a : a), y = side & 1 ? (side == 1 ? b : -b) : q * b;
        const uint32_t e = uint32_t(120 + 60 * sinf(time * 9 + k * 1.9f + side)) << 24 | (col & 0xffffff);
        segment(M_BEAM, at(x, y, .1f), at(x * .8f, y * .8f, h), w, e, e);
    }
}

ALONE void drawGear(const Game &g, const last::Site *list, int n, float z0, bool indoors) {
    using namespace last;
    for (int k = 0; k < n; ++k) {
        const Site &s = list[k];
        const float d = flat({s.x, s.y}, view.o), far = s.kind == SHUTTLE ? air.far : s.kind == BIGCAGE ? 150 : indoors ? 40 : 85;
        if (d > far) continue;
        float z = indoors ? z0 : world.land(s.x, s.y), turn = s.yaw;
        const float r = s.kind == SHUTTLE ? 11 : s.kind == BIGCAGE ? 6.5f : 2.2f;
        if (!visible({s.x, s.y, z + r * .5f}, r) || (!indoors && hidden({s.x, s.y, z}, r * .7f, r))) continue;
        const float light = indoors ? 1 : lightAt({s.x, s.y, z});
        if (s.kind == SHUTTLE) {
            const float a = s.yaw, c = cosf(a) * .088f, i = sinf(a) * .088f;
            const Vec at{s.x, s.y, z + 2.4f + .15f * sinf(g.time * 1.3f + k)};
            loadMatrix(view, {c, i, 0}, {-i, c, 0}, {0, 0, .11f}, at);
            drawMesh(mother[d < 45 ? 1 : 2], uint32_t(256 * light));
            loadMatrix(view);
            for (int q = -1; q < 2; ++q) billboard(M_GLOW, at + Vec{-sinf(a) * q * 3.4f - cosf(a) * 1.5f, cosf(a) * q * 3.4f - sinf(a) * 1.5f, -1.3f}, 2.2f + .2f * sinf(g.time * 13 + q), 0x9060ffd0);
            continue;
        }
        place(gear[s.kind][d > (s.kind == POD ? 9 * ease : 26)], {s.x, s.y, z}, turn, 1, uint32_t(256 * light));
        loadMatrix(view);
        if (s.kind == CAGE) bars(s, z, 1.4f, 1.4f, 2.5f, g.time);
        if (s.kind == BIGCAGE && !indoors && g.fate < LOOSE) bars(s, z, 4.2f, 3.2f, 5.3f, g.time);
        if (s.kind == LAMP) { billboard(M_GLOW, {s.x - .05f, s.y, z + 3.4f}, 1.7f + .1f * sinf(g.time * 3 + k), 0x9050ffc0); billboard(M_GLOW, {s.x - .05f, s.y, z + 3.4f}, .5f, 0xe0d8fff0); }
        if (s.kind == POD && d < 22) billboard(M_GLOW, {s.x, s.y, z + .95f}, 1.0f + .22f * sinf(g.time * 2.2f + k * 1.7f), 0x58ff8090);
        if (s.kind == DESK) billboard(M_GLOW, {s.x, s.y, z + 1.0f}, 1.1f, 0x4050e0ff);
    }
}

ALONE void drawBirds(const Game &g) {                         // alles, was Flügel hat, flieht nach Süden
    const int n = g.fate >= last::HERDS ? 9 : 5;
    for (int k = 0; k < n; ++k) {
        const float speed = 11 + k % 3 * 1.5f, q = fmodf(g.time * speed + k * 71 + 120, 640), x = g.me.pos.x + ((k * 5 % 9) - 4) * 17.f + 12 * sinf(g.time * .2f + k), y = g.me.pos.y + 330 - q;
        const Vec at{x, y, 34.f + k * 7 % 23 + 3 * sinf(g.time * .5f + k)};
        const float d = length(at - view.o);
        if (d > air.far || !visible(at, 4)) continue;
        const int far = d > 45;
        const Vec level = dirOf(-PI / 2 + .18f * sinf(g.time * .2f + k + PI / 2), 0);
        const float c = level.x, s = level.y, flap = .52f * sinf(g.time * (3.6f + k % 3 * .4f) + k * 2) * clamp(sinf(g.time * .4f + k) + .75f, .15f, 1) + .12f;
        const Vec f{c, s, 0}, l{-s, c, 0}, u{0, 0, 1};
        loadMatrix(view, f, l, u, at);
        drawMesh(bird[0][far], 230);
        for (int e = 0; e < 2; ++e) {
            const Vec bent = dirOf(e ? -flap : flap, 0);
            const float cw = bent.x, sw = bent.y, hinge = e ? -.41f : .41f;
            const Vec y1 = l * cw + u * sw, z1 = u * cw - l * sw;
            loadMatrix(view, f, y1, z1, at + l * hinge - y1 * hinge);
            drawMesh(bird[1 + e][far], 230);
        }
    }
    loadMatrix(view);
}

// Geschosse, Brocken vom Himmel, der Schild des Kapitäns
ALONE void drawPlasma(const Game &g) {
    for (const last::Bolt &b : g.bolts) if (b.live) {
        const Vec d = unit(b.vel);
        const uint32_t c = b.ours ? 0x60e0ff : b.heavy ? 0xe060ff : 0x60ff98;
        const float s = b.heavy ? 1.35f : 1;
        segment(M_GLOW, b.pos, b.pos - d * (1.5f * s), .20f * s, 0xe0000000 | c, c);
        billboard(M_GLOW, b.pos, .62f * s, 0xc0000000 | c);
        billboard(M_GLOW, b.pos, .22f * s, 0xffffffff);
    }
    for (const last::Rock &r : g.rocks) if (r.live) {
        const Vec d = unit(r.vel);
        segment(M_GLOW, r.pos, r.pos - d * (34 * r.size), 1.7f * r.size, 0xffffb060, 0x00ff4010);
        for (int k = 1; k < 6; ++k) billboard(M_SMOKE, r.pos - d * (k * 6.5f * r.size), (1.2f + k * .6f) * r.size, uint32_t(120 - k * 18) << 24 | 0x5a4038, k + r.age * 3);
        billboard(M_GLOW, r.pos, 4.2f * r.size, 0xffff9040);
        billboard(M_GLOW, r.pos, 1.7f * r.size, 0xffffffff);
    }
    const last::Imp &c = g.imp[last::CHIEF];
    if (g.fate == last::BRIDGE && c.active && c.health > 0 && g.shield > .02f) {
        const Vec m = c.pos + Vec{0, 0, 1.45f};
        for (int r = 0; r < 4; ++r) {                   // Kugel aus Bändern, je weiter am Rand, desto heller
            Point p[18];
            for (int half = 0; half < 2; ++half) {
                for (int k = 0; k <= 8; ++k) for (int e = 0; e < 2; ++e) {
                    const float a = PI * (k + half * 8) / 8, h = -PI / 2 + PI * (r + e) / 4;
                    p[k * 2 + e] = {project(m + dirOf(a, h) * 1.75f), .5f, .3f + .2f * e, uint32_t((38 + 26 * sinf(g.time * 8 + r * 2 + a * 3)) * g.shield) << 24 | 0x70a8ff};
                }
                emit(M_BEAM, p, 18);
            }
        }
        billboard(M_GLOW, m, 2.6f, uint32_t(110 * g.shield) << 24 | 0x6090ff);
    }
}

// Was in Kapitel 7 draußen steht
void drawLastDay(const Game &g) {
    using namespace last;
    if (vista && strikeTime < 0) return;
    if (strikeTime < 0) {
        const Axes a = axesOf({SHIP, SHIP_YAW, .015f * sinf(g.time * .4f), .02f * sinf(g.time * .3f)});
        const float gone = g.fate == RUN && g.doom < 5 ? (5 - g.doom) * (5 - g.doom) * 3 : 0;
        if (flat(SHIP, view.o) < air.far + 130) drawMother(SHIP + Vec{0, 0, gone + sinf(g.time * .5f)}, a, g.time, g.fate >= RUN ? .5f : .1f);
        drawGear(g, SITES, SITE_COUNT, 0, false);
        loadMatrix(view);
        if (flat(BEAM, view.o) < air.far) drawBeam(g);
        drawBirds(g);
        if (g.fate == WEAPON) {                         // die Waffe, die er nehmen soll
            const float z = world.height(ARMS_AT.x, ARMS_AT.y) + .75f + .05f * sinf(g.time * 2), a7 = g.time * .8f;
            prop(P_PLASMA, {ARMS_AT.x, ARMS_AT.y, z}, {cosf(a7), sinf(a7), 0}, {0, 0, 1}, 1);
            billboard(M_GLOW, {ARMS_AT.x, ARMS_AT.y, z}, .8f + .1f * sinf(g.time * 4), 0x7050ffc8);
        }
        if (g.fate == LANDING_FIELD) {                  // der Riegel am großen Käfig
            const float z = world.height(LEVER.x, LEVER.y);
            segment(M_PLAIN, {LEVER.x, LEVER.y, z}, {LEVER.x, LEVER.y, z + 1.2f}, .07f, 0xff382c44, 0xff6a5480);
            billboard(M_GLOW, {LEVER.x, LEVER.y, z + 1.3f}, .7f + .15f * sinf(g.time * 5), 0xc0ffa040);
        }
        return;
    }
    if (shot >= 5) drawMother(SPACE + Vec{0, shot == 6 ? (strikeTime - JUMP - 2.2f) * 46 : 0.f, 0}, axesOf({SPACE, PI / 2, shot == 5 ? .05f : 0, .08f * sinf(strikeTime)}), g.time, 1);
    else if (shot) drawMother(flight.pos, hull7, g.time, strikeTime > CLIMB ? 1 : .3f);
    if (shot == 1) {                                    // die Herde hat aufgehört zu fliehen und schaut nach oben
        static Dino herd[4];
        static constexpr struct { Species s; float x, y, yaw, scale; } POSE[4] = {{LONGNECK, 229, 141, 1.75f, 1.0f}, {LONGNECK, 200, 160, 1.4f, 1.1f}, {TRIKE, 219.5f, 128, 1.8f, 1.0f}, {TRIKE, 211, 137, 1.3f, .8f}};
        for (int k = 0; k < 4; ++k) {
            Dino &d = herd[k];
            d.species = POSE[k].s; d.active = true; d.scale = POSE[k].scale; d.yaw = POSE[k].yaw; d.health = 100;
            d.pos = {POSE[k].x, POSE[k].y, world.height(POSE[k].x, POSE[k].y)};
            drawDino(d, g.time);
        }
        loadMatrix(view);
    }
    drawWall(g);
    if (g.tearSize > 0 && inSpace()) {
        const Vec at = shot == 6 ? SPACE + Vec{0, 210, 0} : view.o + hull7.f * 230 + hull7.u * 8;
        drawTear(g, shot == 6 ? 5.5f : 2.6f, &at);
    }
}

// Das kleine Volk in Massen, als Bilder aus tools/make_crowd.py 7. Reine Kulisse: Der Weg
// jedes Einzelnen folgt aus seiner Nummer und der Zeit. Erst laden sie auf dem Landeplatz
// ihre Schiffe, dann rennt alles zum Strahl. Nahe Figuren stellt die Spiellogik.
void drawSwarm(const Game &g) {
    using namespace last;
    if (g.aboard || g.fate < LANDING_FIELD || g.fate > LIFT) return;
    loadMatrix(view);
    const bool flee = g.fate >= RUN;
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * .95f, up{0, 0, 1.9f};
    for (int k = 0; k < 160; ++k) {
        const float a = k * 2.399963f, far = k * 37 % 160 / 160.f, pace = 3.6f + k % 5 * .35f;
        Vec from, to;
        float t;
        if (flee) {                                     // von überall her zum Strahl
            from = BEAM + Vec{cosf(a), sinf(a), 0} * (75 + 70 * far);
            if (k % 3) from = mix(FIELD, BEAM, far * .5f) + Vec{cosf(a), sinf(a), 0} * (8 + 24 * far);      // die meisten vom Landeplatz
            to = BEAM + Vec{cosf(a), sinf(a), 0} * 3;
            t = fmodf(g.time * pace / length(to - from) + far * 7, 1);
        } else {                                        // zwischen Käfigen, Kisten und Fähren hin und her
            from = FIELD + Vec{cosf(a), sinf(a), 0} * (24 + 26 * far);
            to = k % 4 ? from + Vec{sinf(a * 3), cosf(a * 3), 0} * 16.f : mix(FIELD, BEAM, .5f) + Vec{cosf(a), sinf(a), 0} * 30.f;
            const float w = fmodf(g.time * pace * .5f / length(to - from) + far * 9, 2);
            t = w < 1 ? w : 2 - w;
            if (w >= 1) { const Vec o = from; from = to; to = o; t = 1 - t; }
        }
        const Vec dir = unit(to - from), cross_{-dir.y, dir.x, 0};
        Vec at = mix(from, to, t) + cross_ * (2.2f * sinf(t * 19 + k));
        const float dx = at.x - view.o.x, dy = at.y - view.o.y, d2 = dx * dx + dy * dy;
        if (d2 < 15 * 15 || d2 > air.far * air.far) continue;
        at.z = world.height(at.x, at.y);
        if (at.z < .05f || !visible(at + Vec{0, 0, .8f}, 1.2f)) continue;
        const bool stands = !flee && k % 3 == 0 && sinf(g.time * .37f + k) > .1f, down = flee && k % 17 == 5;
        const float rel = wrap(atan2f(-dy, -dx) - atan2f(dir.y, dir.x)), b = fabsf(rel);
        int col = stands ? k & 1 ? 4 : 7 : int((g.time * pace * .62f + far * 5) * 4) & 3, row = (b < 1.08f ? 0 : b < 2.1f ? 1 : 2) + (flee ? 0 : 3);
        if (down) { col = k & 7; row = 6; at = mix(from, to, .3f + .5f * far); at.z = world.height(at.x, at.y); }
        float u = col * .125f + .002f, w = u + .121f;
        const float v = row * .125f + .002f;
        if (rel < 0) { const float o = u; u = w; w = o; }
        const uint32_t c = 0xff000000 | uint32_t(246 * lightAt(at)) * 0x10101u;
        at.z -= .09f;
        const Corner q[4] = {{at - side, u, v + .121f, c}, {at - side + up, u, v, c}, {at + side, w, v + .121f, c}, {at + side + up, w, v, c}};
        strip(M_CROWD, q, 4);
    }
}

// ---------------------------------------------------------------- An Bord

void drawAboard(const Game &g) {
    using namespace last;
    loadMatrix(view);
    int here = 0;
    for (int k = 0; k < ROOM_COUNT; ++k) if (view.o.y >= ROOMS[k].y0 && view.o.y <= ROOMS[k].y1) here = k;
    for (int k = here > 2 ? here - 2 : 0; k <= here + 2 && k < ROOM_COUNT; ++k) {
        const Room &r = ROOMS[k];
        const Vec c{(r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2, DECK + r.h / 2};
        if (k != here && !visible(c, fmaxf(r.x1 - r.x0, r.y1 - r.y0) * .7f)) continue;
        loadMatrix(view, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, DECK});
        drawMesh(chamber[k], g.white > 0 && strikeTime > STRIKE && strikeTime < STRIKE + 3 ? 256 : 240);
    }
    drawGear(g, ABOARD, ABOARD_COUNT, DECK, true);
    if (fabsf(view.o.y - REACTOR.y) < 45) {
        const float beat = .5f + .5f * powf(.5f + .5f * sinf(g.time * 3.1f), 3);
        loadMatrix(view, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, REACTOR);
        drawMesh(heart, uint32_t(200 + 56 * beat));
        for (int k = 0; k < 3; ++k) {
            const float a = g.time * (k & 1 ? -.9f : .7f) + k * 2, tip = .35f * sinf(g.time * .8f + k * 2.1f);
            const Vec x{cosf(a), sinf(a), 0}, y{-sinf(a) * cosf(tip), cosf(a) * cosf(tip), sinf(tip)};
            loadMatrix(view, x, y, cross(x, y), REACTOR + Vec{0, 0, 4.2f + k * 1.5f});
            drawMesh(hoop, 256);
        }
        loadMatrix(view);
        billboard(M_GLOW, REACTOR + Vec{0, 0, 5.8f}, 5.5f + 1.5f * beat, uint32_t(90 + 70 * beat) << 24 | 0x50ffc0);
        billboard(M_GLOW, REACTOR + Vec{0, 0, 5.8f}, 2.6f + .5f * beat, 0xa0e0fff4);
        for (int k = 0; k < 5; ++k) {                   // Entladungen zwischen den Kelchen
            const float a = k * 1.26f + floorf(g.time * 9 + k) * 2.1f;
            if (sinf(a * 7) < .1f) continue;
            const Vec p = REACTOR + Vec{cosf(a) * 1.5f, sinf(a) * 1.5f, 3.2f}, q = REACTOR + Vec{cosf(a + .6f) * 1.4f, sinf(a + .6f) * 1.4f, 5.8f}, r = REACTOR + Vec{cosf(a + .2f) * 1.5f, sinf(a + .2f) * 1.5f, 8.4f};
            segment(M_BEAM, p, q, .12f, 0xffc0fff0, 0xffc0fff0);
            segment(M_BEAM, q, r, .12f, 0xffc0fff0, 0xffc0fff0);
        }
    }
    loadMatrix(view);
    for (int k = g.gates; k < 3; ++k) {                 // geschlossene Sperren: summende Vorhänge
        const float y = ROOMS[k * 2].y1 + .5f, x0 = ROOMS[k * 2 + 1].x0, x1 = ROOMS[k * 2 + 1].x1;
        if (fabsf(y - view.o.y) > 48) continue;
        for (int layer = 0; layer < 2; ++layer) {
            Point p[18];
            for (int i = 0; i <= 8; ++i) for (int e = 0; e < 2; ++e) {
                const float x = mix(x0, x1, i / 8.f);
                p[i * 2 + e] = {project({x, y + .06f * sinf(x * 5 + g.time * 6), DECK + e * 3.6f}), .5f, .5f, uint32_t(90 + 55 * sinf(x * 2.3f + e * 2 - g.time * (layer ? 7 : 4.3f))) << 24 | (layer ? 0xffb050 : 0xff6030)};
            }
            emit(M_BEAM, p, 18);
        }
        for (int i = 0; i < 5; ++i) {
            const float z = DECK + fmodf(g.time * .7f + i * .72f, 3.6f);
            segment(M_BEAM, {x0, y, z}, {x1, y, z}, .07f, 0xc0ffe0a0, 0xc0ffe0a0);
        }
    }
}

// Kopfzeile, Balken und Countdown
void drawBarsAndClock(const Game &g) {
    using namespace last;
    char line[24];
    if (g.fate == RUN) {
        const float left = fmaxf(g.doom, 0);
        snprintf(line, sizeof line, "%d:%02d", int(left) / 60, int(left) % 60);
        const uint32_t c = left < 20 && fmodf(left, 1) > .5f ? 0xffff5030 : 0xffffb070;
        text(320, 112, line, c, 1.35f, true);
    }
    const Imp &c = g.imp[CHIEF];
    if (g.fate == BRIDGE && c.active && c.awake && c.health > 0) {
        text(320, 408, "Kapitän", 0xffe0c8f0, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp(c.health / 700, 0, 1), 6, 101, g.shield > .3f ? 0xff6090f0 : 0xffb048c0);
    }
}
