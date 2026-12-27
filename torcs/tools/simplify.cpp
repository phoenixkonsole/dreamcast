/* Makes forms with fewer triangles that look the same: for cars (the picture decides, so windows, lamps and wings stay) and for pieces of a
   track (place, picture and light may move only by so much, and the edge of a piece not at all, so that no gap opens).
   simplify < in > out, called by tdata/simple.py. (c) 2026 Pascal Papara, GPL v3.
   Points of the original surface stay with the form all the time; what an edge costs is how far they end up and in which other colour. */
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <queue>
#include <set>
#include <vector>
using namespace std;
struct V3 { double x, y, z; };
static V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static V3 operator*(V3 a, double k) { return { a.x * k, a.y * k, a.z * k }; }
static double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
struct Corner { float p[3], n[3], uv[2], c[3]; };
struct Head { int32_t ntri, goal, side, lock, ntex; float worst, wcol, wuv, step; };  /* side > 0: a picture follows, and its colours count */
static Head h;
static vector<Corner> in;
static vector<int32_t> pic_of;
static vector<uint8_t> pic;
struct Tri { int v[3]; int w[3]; int tex; bool on; vector<int> s; };          /* w: corner of the file that has picture place, normal and light */
struct Sample { V3 p; double a[5]; double area, err; };
static vector<V3> v;
static vector<Tri> t;
static vector<Sample> sm;
static vector<set<int>> of;
static vector<int> ver;
static vector<char> locked;

static void colour(double u, double w, double *o) {
    int x = (int)floor((u - floor(u)) * h.side) % h.side, y = (int)floor((w - floor(w)) * h.side) % h.side;
    for (int k = 0; k < 3; k++) o[k] = pic[(y * h.side + x) * 3 + k] / 255.0;
}
static void look(const Tri &q, double a, double b, double c, double *o) {
    const Corner &A = in[q.w[0]], &B = in[q.w[1]], &C = in[q.w[2]];
    double u = A.uv[0] * a + B.uv[0] * b + C.uv[0] * c, w = A.uv[1] * a + B.uv[1] * b + C.uv[1] * c;
    if (h.side) { colour(u, w, o); o[3] = o[4] = 0; return; }
    for (int k = 0; k < 3; k++) o[k] = A.c[k] * a + B.c[k] * b + C.c[k] * c;
    o[3] = u; o[4] = w;
}
/* the nearest point of a triangle */
static double near_(V3 p, V3 a, V3 b, V3 c, double *w) {
    V3 ab = b - a, ac = c - a, ap = p - a;
    double d1 = dot(ab, ap), d2 = dot(ac, ap);
    auto out = [&](double x, double y, double z) { w[0] = x; w[1] = y; w[2] = z; V3 q = a * x + b * y + c * z - p; return dot(q, q); };
    if (d1 <= 0 && d2 <= 0) return out(1, 0, 0);
    V3 bp = p - b; double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return out(0, 1, 0);
    double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { double k = d1 / (d1 - d3 + 1e-30); return out(1 - k, k, 0); }
    V3 cp = p - c; double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return out(0, 0, 1);
    double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { double k = d2 / (d2 - d6 + 1e-30); return out(1 - k, 0, k); }
    double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { double k = (d4 - d3) / ((d4 - d3) + (d5 - d6) + 1e-30); return out(0, 1 - k, k); }
    double m = 1 / (va + vb + vc + 1e-30);
    return out(1 - (vb + vc) * m, vb * m, vc * m);
}
static double wrong(const Sample &s, const Tri &q, V3 a, V3 b, V3 c, double top) {
    double w[3], d = near_(s.p, a, b, c, w), o[5];
    if (d >= top) return d;
    look(q, w[0], w[1], w[2], o);
    double e = 0, f = 0;
    for (int k = 0; k < 3; k++) e += (o[k] - s.a[k]) * (o[k] - s.a[k]);
    if (!h.side) for (int k = 3; k < 5; k++) f += (o[k] - s.a[k]) * (o[k] - s.a[k]);
    return d + e * h.wcol + f * h.wuv;
}
/* a goes to b. do_: really. Returns the cost, < 0: not possible */
static double collapse(int a, int b, bool do_) {
    if (locked[a]) return -1;
    vector<int> gone, stay;
    for (int i : of[a]) (of[b].count(i) ? gone : stay).push_back(i);
    if (gone.empty() || stay.empty()) return -1;
    vector<pair<pair<int, int>, int>> to;                  /* picture and corner at a -> corner at b */
    auto same = [&](int x, int y) { const Corner &p = in[x], &q = in[y]; return fabs(p.uv[0] - q.uv[0]) + fabs(p.uv[1] - q.uv[1]) < 1e-4 && (h.side || fabs(p.c[0] - q.c[0]) + fabs(p.c[1] - q.c[1]) + fabs(p.c[2] - q.c[2]) < .02); };
    for (int i : gone) { int x = -1, y = -1; for (int k = 0; k < 3; k++) { if (t[i].v[k] == a) x = t[i].w[k]; if (t[i].v[k] == b) y = t[i].w[k]; } to.push_back({ { t[i].tex, x }, y }); }
    vector<Tri> now;
    now.reserve(stay.size());
    for (int i : stay) {
        Tri q; const Tri &o = t[i];
        q.tex = o.tex; q.on = true;
        int k = 0;
        for (int j = 0; j < 3; j++) { q.v[j] = o.v[j]; q.w[j] = o.w[j]; if (o.v[j] == a) k = j; }
        int found = -1;
        for (auto &m : to) if (m.first.first == o.tex && same(m.first.second, o.w[k])) { found = m.second; break; }
        if (found < 0) return -1;
        q.v[k] = b; q.w[k] = found;
        V3 p0 = v[o.v[(k + 1) % 3]], p1 = v[o.v[(k + 2) % 3]], n0 = cross(p0 - v[a], p1 - v[a]), n1 = cross(p0 - v[b], p1 - v[b]);
        double l0 = sqrt(dot(n0, n0)), l1 = sqrt(dot(n1, n1));
        if (l1 < 1e-7 || dot(n0, n1) < (h.side ? .3 : .6) * l0 * l1) return -1;
        now.push_back(q);
    }
    double cost = 0, was = 0;
    vector<vector<pair<int, double>>> hold(now.size());
    auto place = [&](const vector<int> &l) {
        for (int s : l) {
            double best = 1e30; int who = 0;
            for (size_t k = 0; k < now.size(); k++) {
                if (now[k].tex != now[0].tex && !h.side && 0) continue;
                double e = wrong(sm[s], now[k], v[now[k].v[0]], v[now[k].v[1]], v[now[k].v[2]], best);
                if (e < best) { best = e; who = k; }
            }
            if (h.worst > 0 && best > h.worst * h.worst) { cost = -1; return; }
            cost += best * sm[s].area; was += sm[s].err * sm[s].area;
            hold[who].push_back({ s, best });
        }
    };
    for (int i : gone) { place(t[i].s); if (cost < 0) return -1; }
    for (int i : stay) { place(t[i].s); if (cost < 0) return -1; }
    if (do_) {
        for (int i : gone) { t[i].on = false; t[i].s.clear(); for (int k : t[i].v) of[k].erase(i); }
        for (size_t k = 0; k < stay.size(); k++) { Tri &q = t[stay[k]]; q = now[k]; for (auto &m : hold[k]) { q.s.push_back(m.first); sm[m.first].err = m.second; } of[b].insert(stay[k]); }
        of[a].clear();
    }
    V3 d = v[a] - v[b];
    return max(0.0, cost - was) + 1e-9 * dot(d, d);
}
int main() {
    if (fread(&h, sizeof h, 1, stdin) != 1) return 1;
    in.resize(h.ntri * 3); pic_of.resize(h.ntri); pic.resize((size_t)h.side * h.side * 3);
    if (fread(in.data(), sizeof(Corner), in.size(), stdin) != in.size() || fread(pic_of.data(), 4, h.ntri, stdin) != (size_t)h.ntri || fread(pic.data(), 1, pic.size(), stdin) != pic.size()) return 1;
    map<array<int, 3>, int> at;
    for (int i = 0; i < h.ntri; i++) {
        Tri q; q.tex = pic_of[i]; q.on = true;
        for (int k = 0; k < 3; k++) {
            const float *p = in[i * 3 + k].p;
            array<int, 3> key = { (int)lrint(p[0] * 1000), (int)lrint(p[1] * 1000), (int)lrint(p[2] * 1000) };
            auto r = at.insert({ key, (int)v.size() });
            if (r.second) v.push_back({ p[0], p[1], p[2] });
            q.v[k] = r.first->second; q.w[k] = i * 3 + k;
        }
        V3 n = cross(v[q.v[1]] - v[q.v[0]], v[q.v[2]] - v[q.v[0]]);
        if (q.v[0] == q.v[1] || q.v[1] == q.v[2] || q.v[0] == q.v[2] || dot(n, n) < 1e-14) q.on = false;
        t.push_back(q);
    }
    of.resize(v.size()); ver.assign(v.size(), 0); locked.assign(v.size(), 0);
    map<pair<int, int>, int> edges;
    int left = 0;
    for (int i = 0; i < (int)t.size(); i++) if (t[i].on) {
        left++;
        V3 a = v[t[i].v[0]], b = v[t[i].v[1]], c = v[t[i].v[2]], n = cross(b - a, c - a);
        double area = sqrt(dot(n, n)) / 2;
        for (int k = 0; k < 3; k++) { of[t[i].v[k]].insert(i); int x = t[i].v[k], y = t[i].v[(k + 1) % 3]; edges[{ min(x, y), max(x, y) }]++; }
        int m = max(1, min(12, (int)ceil(sqrt(area) / h.step)));         /* points inside, and on the edges and corners */
        double part = area / ((m + 1) * (m + 2) / 2);
        for (int x = 0; x <= m; x++) for (int y = 0; x + y <= m; y++) {
            double p = (double)x / m, q = (double)y / m, r = 1 - p - q;
            Sample s; s.p = a * p + b * q + c * r; s.area = part; s.err = 0;
            /* the colour a little inside of the edge */
            look(t[i], p * .97 + .01, q * .97 + .01, r * .97 + .01, s.a);
            t[i].s.push_back(sm.size()); sm.push_back(s);
        }
    }
    if (h.lock) for (auto &e : edges) if (e.second == 1) locked[e.first.first] = locked[e.first.second] = 1;
    struct Job { double c; int a, b, va, vb; bool operator<(const Job &o) const { return c > o.c; } };
    priority_queue<Job> q;
    auto push = [&](int a, int b) { double c = collapse(a, b, false); if (c >= 0) q.push({ c, a, b, ver[a], ver[b] }); };
    for (auto &e : edges) { push(e.first.first, e.first.second); push(e.first.second, e.first.first); }
    while (left > h.goal && !q.empty()) {
        Job j = q.top(); q.pop();
        if (ver[j.a] != j.va || ver[j.b] != j.vb) continue;
        double c = collapse(j.a, j.b, false);               /* the neighbours may have changed */
        if (c < 0) continue;
        if (c > j.c * 1.05 + 1e-12) { q.push({ c, j.a, j.b, j.va, j.vb }); continue; }
        int before = of[j.a].size() + of[j.b].size();
        collapse(j.a, j.b, true);
        left -= before - (int)of[j.b].size() - 0 - 0 > 0 ? (before - (int)of[j.b].size()) / 2 : 0;
        ver[j.a]++; ver[j.b]++;
        set<int> near;
        for (int i : of[j.b]) for (int k : t[i].v) if (k != j.b) near.insert(k);
        for (int k : near) { push(k, j.b); push(j.b, k); }
        left = left;
    }
    vector<int32_t> o;
    vector<Corner> c;
    for (Tri &x : t) if (x.on) { for (int k = 0; k < 3; k++) { Corner m = in[x.w[k]]; m.p[0] = v[x.v[k]].x; m.p[1] = v[x.v[k]].y; m.p[2] = v[x.v[k]].z; c.push_back(m); } o.push_back(x.tex); }
    int32_t n = o.size();
    double e = 0, ar = 0; for (Sample &s : sm) e += s.err * s.area, ar += s.area;
    float err = sqrt(e / max(ar, 1e-9));
    fwrite(&n, 4, 1, stdout); fwrite(&err, 4, 1, stdout); fwrite(c.data(), sizeof(Corner), c.size(), stdout); fwrite(o.data(), 4, n, stdout);
    return 0;
}
