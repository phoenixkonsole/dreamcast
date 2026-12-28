// Zeichnet Figuren auf dem PC mit demselben Code wie das Spiel (creature.cpp).
// Zum Ansehen von Haltungen und für die Bilder des fernen Fußvolks, siehe
// tools/make_crowd.py. Aufruf: figures ROMDISK TEXTUREN AUSGABE BREITE HOEHE METER_JE_BILD szene...
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "../src/render.h"

using namespace gfx;
static std::string RD, TX;
static int W, H;
static float wide;
static std::vector<float> depth;
static std::vector<float> image;        // RGBA je Bildpunkt
static Vec eye, vf, vr, vu, middle;
static std::vector<uint8_t> read(const std::string &p) {
    std::vector<uint8_t> d;
    if (FILE *f = fopen(p.c_str(), "rb")) { fseek(f, 0, SEEK_END); d.resize(ftell(f)); rewind(f); if (!fread(d.data(), 1, d.size(), f)) d.clear(); fclose(f); }
    return d;
}
struct Picture { int n = 0; std::vector<uint8_t> d; };
static Picture &picture(const std::string &name) {
    static std::map<std::string, Picture> all;
    auto it = all.find(name);
    if (it == all.end()) {
        Picture p;
        p.d = read(TX + "/" + name + ".rgb");
        while (size_t(p.n) * p.n * 3 < p.d.size()) p.n += 32;
        it = all.emplace(name, p).first;
    }
    return it->second;
}
struct Dot { Vec p; float u, v, l; };
static const Vec SUN{-.5494f, -.3496f, .7592f};
static void face(const Dot &a, const Dot &b, const Dot &c, const Picture *t, uint32_t flat) {
    const Dot *q[3] = {&a, &b, &c};
    float x[3], y[3], z[3];
    for (int k = 0; k < 3; ++k) {
        const Vec d = q[k]->p - middle;
        x[k] = W / 2.f + dot(d, vr) / wide * W;
        y[k] = H / 2.f - dot(d, vu) / wide * W;
        z[k] = dot(d, vf);
    }
    const float s = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabsf(s) < 1e-6f) return;
    const int x0 = fmaxf(0, fminf(fminf(x[0], x[1]), x[2])), x1 = fminf(W - 1, fmaxf(fmaxf(x[0], x[1]), x[2]) + 1), y0 = fmaxf(0, fminf(fminf(y[0], y[1]), y[2])), y1 = fminf(H - 1, fmaxf(fmaxf(y[0], y[1]), y[2]) + 1);
    for (int j = y0; j <= y1; ++j) for (int i = x0; i <= x1; ++i) {
        const float px = i + .5f, py = j + .5f, B = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / s, C = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / s, A = 1 - B - C;
        if (A < 0 || B < 0 || C < 0) continue;
        const float d = A * z[0] + B * z[1] + C * z[2];
        if (d >= depth[j * W + i]) continue;
        depth[j * W + i] = d;
        const float l = A * a.l + B * b.l + C * c.l;
        float *o = &image[(j * W + i) * 4];
        for (int k = 0; k < 3; ++k) o[k] = float(flat >> (16 - k * 8) & 255) * l;
        if (t && t->n) {
            const int n = t->n, tx = int(floorf((A * a.u + B * b.u + C * c.u) * n)) & (n - 1), ty = int(floorf((A * a.v + B * b.v + C * c.v) * n)) & (n - 1);
            for (int k = 0; k < 3; ++k) o[k] = t->d[(ty * n + tx) * 3 + k] * l;
        }
        o[3] = 255;
    }
}
static void strips(const std::vector<Dot> &v, const uint16_t *w, const Picture *t) {
    for (int n; (n = *w++); w += n) for (int k = 0; k + 2 < n; ++k) face(v[w[k]], v[w[k + 1]], v[w[k + 2]], t, 0xffffff);
}

namespace gfx {
Vec camera;
const Soldier *closest;
bool pale, sabres, modern, cramped, future;
bool ringed;
float colossal = 0;
float shadowReach = 40;
float fine = 1e9f;
float ease = 1;
bool visible(Vec, float) { return true; }
bool hidden(Vec, float, float) { return false; }
bool inFront(Vec, float) { return true; }
float lightAt(Vec) { return 1; }
int castBegin(const void *, Vec, bool) { return 2; }
void cast(Vec, float, Vec, float) {}
void castEnd() {}
void glow(Vec, float, uint32_t) {}
void muzzle(Vec, float) {}
void strip(Mat, const Corner *, int) {}
void line(Vec a, Vec b, float w, uint32_t c) {
    const Vec s = unit(cross(b - a, vf)) * w;
    face({a - s, 0, 0, 1}, {a + s, 0, 0, 1}, {b - s, 0, 0, 1}, nullptr, c);
    face({b - s, 0, 0, 1}, {a + s, 0, 0, 1}, {b + s, 0, 0, 1}, nullptr, c);
}
static const char *const RIGS[G_COUNT] = {"raptor", "tyrant", "longneck", "soldier", "enemy", "warrior", "priest", "knight", "norman", "artus", "morcant", "horse", "man", "woman", "mabon", "merlin",
    "head_whitlock", "head_ruiz", "head_kowalski", "head_dale", "head_miller", "head_enemy_a", "head_enemy_b", "head_warrior_a", "head_warrior_b", "head_priest"};
static const bool landing = getenv("LANDUNG"), doomed = getenv("ENDZEIT"), ring_ = getenv("RING"), future_ = getenv("NEON") || ring_;      // Kapitel 6 bis 9
static const char *citizens(int m) { if (ring_) return m == G_KNIGHT ? "yapper" : m == G_NORMAN ? "warden" : m == G_ARTUS ? "ward" : m == G_MORCANT ? "ranger" : m == G_MABON ? "shepherd" : m == G_HORSE ? "stalker" : m == G_MERLIN ? "merlin" : m == G_MAN ? "clerk" : "woman"; return m == G_KNIGHT ? "servant" : m == G_NORMAN ? "guard" : m == G_ARTUS ? "drifter" : m == G_MAN ? "clerk" : m == G_WOMAN ? "mira" : "strider"; }
static bool coated;                     // Kapitel 5: das Netz des Ritters ist dort der Rotrock
static std::vector<uint8_t> &rigData(Model m) { static std::vector<uint8_t> d[G_COUNT]; if (d[m].empty()) d[m] = read(RD + "/" + (future_ ? citizens(m) : doomed && m == G_KNIGHT ? "yapper" : doomed && m == G_NORMAN ? "warden" : doomed && m == G_HORSE ? "trike" : landing && m == G_KNIGHT ? "landser" : landing && m == G_ARTUS ? "gi" : landing && m == G_HORSE ? "hund" : landing && m == G_NORMAN ? "leutnant" : coated && m == G_KNIGHT ? "redcoat" : RIGS[m]) + ".skn"); return d[m]; }
const Bind *skeleton(Model m, int &bones) { auto &d = rigData(m); memcpy(&bones, &d[4], 4); return reinterpret_cast<const Bind *>(&d[12]); }
void skin(Mat mat, Model m, int level, const Pose *pose, float light, bool) {
    auto &d = rigData(m);
    int bones, levels;
    memcpy(&bones, &d[4], 4); memcpy(&levels, &d[8], 4);
    if (level >= levels) level = levels - 1;
    struct Influence { int16_t x, y, z, w; int8_t nx, ny, nz, pad; uint16_t point, pad2; };
    const uint32_t *w = reinterpret_cast<const uint32_t *>(&d[12 + bones * sizeof(Bind)]);
    for (int k = 0;; ++k) {
        const uint32_t points = w[0], pulls = w[1], words = w[2], *count = w + 3;
        const Influence *in = reinterpret_cast<const Influence *>(count + bones);
        const float *uv = reinterpret_cast<const float *>(in + pulls);
        const uint16_t *s = reinterpret_cast<const uint16_t *>(uv + points * 2);
        if (k == level) {
            std::vector<Dot> v(points);
            std::vector<float> n(points);
            for (int b = 0; b < bones; ++b) for (uint32_t i = 0; i < count[b]; ++i, ++in) {
                const Pose &p = pose[b];
                constexpr float q = 1 / 8192.f;
                Dot &o = v[in->point];
                o.p = o.p + p.x * (in->x * q) + p.y * (in->y * q) + p.z * (in->z * q) + p.o * (in->w * q);
                n[in->point] += dot(unit(p.x) * float(in->nx) + unit(p.y) * float(in->ny) + unit(p.z) * float(in->nz), SUN) / 127;
            }
            for (uint32_t i = 0; i < points; ++i) { v[i].u = uv[i * 2]; v[i].v = uv[i * 2 + 1]; v[i].l = fminf((fmaxf(n[i] * .8f + .12f, 0) + .5f + .1f * n[i]) * light, 1.3f); }
            strips(v, s, &picture(future_ ? citizens(m) : doomed && mat == M_KNIGHT ? "yapper" : doomed && mat == M_NORMAN ? "warden" : doomed && mat == M_HORSE ? "trike" : landing && mat == M_KNIGHT ? "landser" : landing && mat == M_ARTUS ? "gi" : landing && mat == M_HORSE ? "hund" : coated && m == G_KNIGHT ? mat == M_KNIGHT ? "redcoat" : mat == M_ARTUS ? "militia" : "continental" : RIGS[m]));
            return;
        }
        w = reinterpret_cast<const uint32_t *>(s + words);
    }
}
static const char *mesh(Prop p) {
    if (ring_) return p == P_AK ? "pulse1" : p == P_AK_FAR ? "pulse2" : p == P_SWORD ? "spitter0" : p == P_SWORD + 1 ? "spitter1" : p == P_PLASMA ? "plasma0" : p == P_PLASMA_FAR ? "plasma1" : p == P_PLASMA_L ? "pulse_l" : "pulse_r";
    if (future_) return p == P_AK ? "rail1" : p == P_AK_FAR ? "rail2" : p == P_PLASMA ? "rail0" : p == P_PLASMA_FAR ? "rail1" : p == P_PLASMA_L ? "rail_l" : "rail_r";
    if (doomed) return p == P_AK ? "spitter0" : p == P_AK_FAR ? "spitter1" : p == P_PLASMA ? "plasma0" : p == P_PLASMA_FAR ? "plasma1" : p == P_PLASMA_L ? "plasma_l" : "plasma_r";
    if (landing) {
        if (p == P_AK || p == P_AK_FAR) return p == P_AK ? "kar980" : "kar981";
        if (p == P_SWORD || p == P_SWORD + 1) return p == P_SWORD ? "thompson0" : "thompson1";
        if (p >= P_BESS && p < P_BESS_L) return p == P_BESS ? "garand0" : p == P_BESS + 1 ? "garand1" : "garand2";
    }
    static const char *const names[] = {"sword0", "sword1", "sword2", "axe0", "axe1", "axe2", "kite_r0", "kite_r1", "kite_r2", "kite_b0", "kite_b1", "kite_b2", "heater0", "heater1", "lance0", "lance1", "helm0", "helm2", "crown0", "crown20", "crown21", "sword_r", "heater_l", "shield", "brownbess0", "brownbess1", "brownbess2", "brownbess3", "brownbess_l", "brownbess_r"};
    return p >= P_SWORD ? names[p - P_SWORD] : "sword2";
}
void piece(Prop p, Vec at, Vec x, Vec y, Vec z, float light) {
    static std::map<int, std::vector<uint8_t>> all;
    static const bool small = getenv("KRIEG") && *getenv("KRIEG") == '2';      // für das kleine Bild kräftiger
    static const bool tiny = landing && *getenv("LANDUNG") == '2';
    if (tiny) { y = y * 1.9f; z = z * 1.7f; }
    if (small && p >= P_BESS && p < P_BESS_L) { y = y * 2.6f; z = z * 1.7f; }
    auto &d = all[p];
    if (d.empty()) d = read(RD + "/" + mesh(p) + ".msh");
    if (d.empty()) { printf("fehlt: %s\n", mesh(p)); return; }
    uint32_t head[4];
    memcpy(head, &d[8], 16);
    std::vector<Dot> v(head[2]);
    const float *q = reinterpret_cast<const float *>(&d[24]);
    for (uint32_t i = 0; i < head[2]; ++i, q += 6) { uint32_t c; memcpy(&c, q + 5, 4); v[i] = {at + x * q[0] + y * q[1] + z * q[2], q[3], q[4], (c & 255) / 255.f * light}; }
    const uint16_t *t = reinterpret_cast<const uint16_t *>(q);
    std::vector<uint16_t> loose;                    // einfache Netze stehen als einzelne Dreiecke da
    if (!(head[3] >> 31)) { for (uint32_t i = 0; i < head[3]; ++i) loose.insert(loose.end(), {3, t[i * 3], t[i * 3 + 1], t[i * 3 + 2]}); loose.push_back(0); t = loose.data(); }
    strips(v, t, &picture(future_ ? p > P_PLASMA_FAR ? "hands" : ring_ ? "things9" : "things8" : doomed ? p > P_PLASMA_FAR ? "hands" : "things7" : landing ? "things6" : p >= P_BESS && p < P_BESS_L ? "things5" : p >= P_SWORD_R ? "hands" : "things3"));
}
void prop(Prop p, Vec at, Vec f, Vec u, float light) { const Vec l = unit(cross(u, f)); piece(p, at, f, l, cross(f, l), light); }
}  // namespace gfx

// Szene: art,ansicht,ready,draw,swing,cut,guard,stun,speed,phase,fall,entfernung
int main(int argc, char **argv) {
    if (argc < 8) return 1;
    RD = argv[1]; TX = argv[2];
    W = atoi(argv[4]); H = atoi(argv[5]); wide = atof(argv[6]);
    static std::vector<uint8_t> map = read(RD + "/ice.bin");
    maps[Game::ICE].load(map.data(), map.size());
    world = maps[Game::ICE];
    FILE *out = fopen(argv[3], "wb");
    gfx::modern = landing;
    gfx::future = future_;
    gfx::ringed = ring_;
    gfx::sabres = gfx::coated = getenv("KRIEG");
    for (int k = 7; k < argc; ++k) {
        char kind[16];
        float v[11] = {};
        sscanf(argv[k], "%15[^,],%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f", kind, v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7, v + 8, v + 9, v + 10);
        depth.assign(W * H, 1e9f);
        image.assign(W * H * 4, 0);
        const Vec at{240, 290, 0};
        const float a = v[0] * PI / 180, e = -.10f;
        vf = {-cosf(a) * cosf(e), -sinf(a) * cosf(e), sinf(e)};
        vr = {-sinf(a), cosf(a), 0};
        vu = cross(vr, vf);
        middle = at + Vec{0, 0, wide * H / W * .5f - .12f};
        camera = at - vf * v[10] + Vec{0, 0, 1};
        Soldier m;
        m.active = true; m.who = ENEMY; m.pos = at;
        m.ready = v[1]; m.draw = v[2]; m.swing = v[3]; m.cut = uint8_t(v[4]); m.guard = v[5]; m.stun = v[6]; m.speed = v[7]; m.phase = v[8]; m.fall = v[9];
        closest = v[10] < 4 ? &m : nullptr;
        ease = v[10] < 7 && ringed ? 3 : 1;                    // Vorlage für die Bilder ist die feine Stufe
        const std::string n = kind;
        if (n == "bein" || n == "arm") drawLimb(at + Vec{0, 0, .6f}, {0, 1, 0}, {0, 0, 1}, n == "arm", 1);
        else if (n == "hund") {
            shore::Dog d;
            d.active = true; d.pos = at; d.health = v[9] > 0 ? 0 : 60; d.fall = v[9]; d.speed = v[7]; d.phase = v[8]; d.leap = v[5];
            drawDog(d, 3);
        } else if (n == "horn" || n == "langhals") {
            Dino d;
            d.active = true; d.pos = at; d.species = n == "horn" ? TRIKE : LONGNECK; d.speed = v[7]; d.phase = v[8];
            drawDino(d, 3);
        } else if (n == "laeufer") {
            neon::Strider w;
            w.active = true; w.pos = at; w.health = 1; w.fall = v[9]; w.burst = v[2];
            for (int q = 0; q < 4; ++q) w.foot[q] = at + Vec{q & 2 ? -2.3f : 2.3f, q & 1 ? -2.3f : 2.3f, 0};
            drawStrider(w, 3);
        } else if (ring_ && (n[0] == 'k' || n[0] == 'g' || n[0] == 'h')) {     // klein, gross, Hirte
            last::Imp q;
            q.active = q.awake = true; q.pos = at; q.big = n[0] != 'k'; q.herd = n[0] == 'h'; q.health = v[9] > 0 ? 0 : 40; q.fall = v[9]; q.armed = !q.herd;
            q.ready = v[1]; q.flash = v[2]; q.speed = v[7]; q.phase = v[8]; q.mode = last::Imp::SHOOT;
            drawImp(q, 3 + v[4]);
        } else if (future_) {                              // c Leute mit hängenden Armen, s unter Waffen; dahinter neon::Walker::look
            const int look = n[1] - '0';
            m.look = uint8_t(look);
            m.fight = n[0] == 's';
            m.kind = !m.fight ? Soldier::FOLK : look == 3 ? Soldier::OFFICER : Soldier::RIFLEMAN;
            m.ours = ring_ ? look != 3 : look != neon::SERVANT; m.woman = look == 2 && !ring_; m.crouch = v[2]; m.draw = 0;
            drawSoldier(m, 3, Heli{});
        } else if (doomed) {                            // klein, gross; dahinter a Angst, w Arbeit, d dient
            last::Imp q;
            q.active = q.awake = true; q.pos = at; q.big = n[0] == 'g'; q.health = v[9] > 0 ? 0 : 40; q.fall = v[9];
            q.ready = v[1]; q.flash = v[2]; q.trip = v[3]; q.speed = v[7]; q.phase = v[8]; q.side = v[6] ? v[6] : 1; q.lift = v[5];
            q.mode = n.back() == 'a' ? last::Imp::PANIC : n.back() == 'w' ? last::Imp::WORK : n.back() == 'd' ? last::Imp::SERVE : last::Imp::SHOOT;
            q.awake = n.back() != 'w'; q.armed = n.back() != 'd';
            drawImp(q, 3 + v[4]);
        } else if (n == "reiter" || n == "koenig") {
            Rider r;
            r.active = true; r.pos = at; r.speed = v[7]; r.phase = v[8]; r.sink = v[6]; r.king = n == "koenig";
            if (r.sink > 0) r.pos.z = -r.sink * 2.6f;
            drawRider(r, 3);
        } else {
            m.kind = strstr(kind, "axt") ? Soldier::AXE : strstr(kind, "speer") ? Soldier::PIKE : strstr(kind, "artus") || strstr(kind, "morcant") ? Soldier::KING : Soldier::SWORD;
            m.ours = n[0] == 'b' || n == "artus" || n == "waxt";
            if (n == "waxt") m.who = WHITLOCK;
            if (n == "mann" || n == "frau") { m.kind = Soldier::FOLK; m.woman = n == "frau"; }
            if (n == "mabon" || n == "merlin") { m.kind = Soldier::MAGE; m.ours = n == "merlin"; }
            if (coated) { m.kind = strstr(kind, "off") ? Soldier::OFFICER : Soldier::MUSKET; m.ours = n[0] == 'b'; m.fight = strstr(kind, "k"); if (strstr(kind, "sturm")) m.group = 2; if (n[1] == 'w') m.who = WHITLOCK; }
            if (landing) { m.kind = strstr(kind, "off") ? Soldier::OFFICER : Soldier::RIFLEMAN; m.ours = n[0] == 'b'; m.crouch = v[2]; if (n[1] == 'w') m.who = WHITLOCK; }
            m.look = n.back() == '1' ? 1 : n.back() == '2' ? 2 : 0;
            drawSoldier(m, 3, Heli{});
        }
        for (float &f : image) f = fminf(f, 255);
        std::vector<uint8_t> bytes(image.begin(), image.end());
        fwrite(bytes.data(), 1, bytes.size(), out);
    }
    fclose(out);
}
