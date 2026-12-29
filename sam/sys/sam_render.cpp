#include "sam_render.h"
#ifdef __DREAMCAST__
#include <dc/matrix.h>
#endif

#include <malloc.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

int samWidth = 640, samHeight = 480;
SamStats samStats;
int samLargestTexture = 128 * 128;

namespace {

struct Clip { float x, y, distance, w; };   // on the screen but not divided by w yet; to the clip plane

float projection[16], view[16], textureMatrix[16];
float combined[16];
alignas(32) float onto[4][4]; // to a Clip
bool combinedValid, ontoValid, textureIdentity = true, perspective;
float clipPlane[4];           // in the space of the viewer
bool clipPlaneOn;
// The chip has one depth buffer for the whole picture and cannot clear it for what
// a mirror shows. That lies behind everything else instead: the world hides it
// except where the mirror is, there the world has nothing but its surface.
// Divided by the distances there are: weapon 0.3 to 1.2, sky 5 to 50, world 0.1 to 12000.
// Flycast leaves opaque things out that have a corner beyond 1e6.
struct Depths { float weapon, world, sky, background, overlay; };
const Depths PLAIN_VIEW = { 25600, 256, 1e-2f, 1e-6f, 1e7f }, IN_MIRROR = { 0.02f, 0.01f, 2e-7f, 2e-9f, 0.045f },
             WITH_MIRROR = { 2e5f, 1e4f, 3, 0.058f, 1e7f };
Depths depths = PLAIN_VIEW;
float rangeNear = 0, rangeFar = 1, depthScale = 256, mirrorOverlay;
float middle[2], half[2];     // of the viewport
int scissor[4];
uint32_t background;
bool frameOpen;
int frameNumber = 10;
float overlay;                // depth for what is drawn without a depth test
bool window;                  // see SamR_Window

const int MAX_TEXTURES = 2048;
SamTexture textures[MAX_TEXTURES];
int firstFree = 1;

// scratch space for the vertices of one call, grows to the largest one
SamVertex *screen;
uint16_t *seen;               // the call that needed a vertex last
uint16_t call;
int capacity;

SamPoint *points;             // of the model SamR_Project was called for last
int pointCapacity;
bool pointsOutside;

// Nothing in a mirror is so near that this could be seen; its depth would be too large.
const float NEAR_VIEW = 0.01f, NEAR_MIRROR = 0.25f;
float nearW = NEAR_VIEW;

void Identity(float *m) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1;
}

void Multiply(float *out, const float *a, const float *b) {
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            out[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
}

void Reserve(int count) {
    if (count <= capacity) return;
    capacity = (count + 255) & ~255;
    free(screen);
    delete[] seen;
    screen = static_cast<SamVertex *>(memalign(32, capacity * sizeof(*screen)));
    seen = new uint16_t[capacity];
    memset(seen, 0, capacity * sizeof(*seen));
    call = 0;
}

inline float Inverse(float w) {   // of a positive number
#ifdef __DREAMCAST__
    w *= w;
    __asm__("fsrra %0" : "+f"(w));
    return w;
#else
    return 1.0f / w;
#endif
}

inline void ToScreen(SamVertex &v, const Clip &c, float scale, float flatDepth) {
    const float inverse = Inverse(c.w);
    v.x = c.x * inverse;
    v.y = c.y * inverse;
    v.z = inverse * scale + flatDepth;
}

inline uint32_t Mix(uint32_t a, uint32_t b, float t) {
    const int f = static_cast<int>(t * 256);
    const uint32_t rb = ((a & 0xff00ff) * (256 - f) + (b & 0xff00ff) * f) >> 8 & 0xff00ff;
    const uint32_t ag = ((a >> 8 & 0xff00ff) * (256 - f) + (b >> 8 & 0xff00ff) * f) & 0xff00ff00;
    return rb | ag;
}

struct Corner { Clip c; SamVertex v; };

void Between(Corner &out, const Corner &a, const Corner &b, float t) {
    out.c.x = a.c.x + (b.c.x - a.c.x) * t;
    out.c.y = a.c.y + (b.c.y - a.c.y) * t;
    out.c.distance = a.c.distance + (b.c.distance - a.c.distance) * t;
    out.c.w = a.c.w + (b.c.w - a.c.w) * t;
    out.v.u = a.v.u + (b.v.u - a.v.u) * t;
    out.v.v = a.v.v + (b.v.v - a.v.v) * t;
    out.v.color = Mix(a.v.color, b.v.color, t);
}

inline float Side(const Corner &c, int plane) { return plane == 0 ? c.c.w - nearW : c.c.distance; }

int ClipAgainst(const Corner *in, int count, Corner *out, int plane) {
    int n = 0;
    for (int i = 0; i < count; ++i) {
        const Corner &a = in[i], &b = in[(i + 1) % count];
        const float da = Side(a, plane), db = Side(b, plane);
        if (da >= 0) out[n++] = a;
        if ((da >= 0) != (db >= 0)) Between(out[n++], a, b, da / (da - db));
    }
    return n;
}

inline Clip Onto(const float *q) {
    const float *m = onto[0];
    Clip c;
    c.x = m[0] * q[0] + m[4] * q[1] + m[8] * q[2] + m[12];
    c.y = m[1] * q[0] + m[5] * q[1] + m[9] * q[2] + m[13];
    c.distance = m[2] * q[0] + m[6] * q[1] + m[10] * q[2] + m[14];
    c.w = m[3] * q[0] + m[7] * q[1] + m[11] * q[2] + m[15];
    return c;
}

struct Job {
    const uint8_t *positions;
    int stride;
    const float *texcoords;
    const uint32_t *colors;
    float scale, flatDepth, left, right, top, bottom, nearest;
    uint32_t one;             // the color, if all have the same
};

inline uint32_t Argb(uint32_t abgr) { return SamArgb(abgr); }
inline uint32_t Twice(uint32_t c) { return SamTwice(c); }

enum { PLAIN, PAIRS, FOUR, MATRIX };  // texture coordinates

template <int coordinates, bool colored, bool doubled, bool plane>
inline unsigned Vertex(const Job &j, int i) {
    const float *q = reinterpret_cast<const float *>(j.positions + i * j.stride);
#ifdef __DREAMCAST__
    __asm__("pref @%0" : : "r"(reinterpret_cast<const char *>(q) + 64));
    register float x __asm__("fr0") = q[0];
    register float y __asm__("fr1") = q[1];
    register float z __asm__("fr2") = q[2];
    register float w __asm__("fr3") = 1;
    __asm__("ftrv xmtrx,fv0" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
    const float cx = x, cy = y, cd = z, cw = w;
#else
    const Clip at = Onto(q);
    const float cx = at.x, cy = at.y, cd = at.distance, cw = at.w;
#endif
    unsigned code = 0;
    if (cx < j.left * cw) code |= 1;
    if (cx > j.right * cw) code |= 2;
    if (cy < j.top * cw) code |= 4;
    if (cy > j.bottom * cw) code |= 8;
    if (plane && cd < 0) code |= 32;
    SamVertex &v = screen[i];
#ifdef __DREAMCAST__
    // all of the line gets written, so there is no need to read it
    __asm__("movca.l %1,@%0" : : "r"(&v), "z"(0) : "memory");
#endif
    if (cw < j.nearest) code |= 16;
    else {
        const float inverse = Inverse(cw);
        v.x = cx * inverse;
        v.y = cy * inverse;
        v.z = inverse * j.scale + j.flatDepth;
    }
    v.outcode = code;
    v.color = !colored ? j.one : doubled ? Twice(Argb(j.colors[i])) : Argb(j.colors[i]);
    if (coordinates == PAIRS) {
        v.u = j.texcoords[i * 2];
        v.v = j.texcoords[i * 2 + 1];
    } else if (coordinates == PLAIN) v.u = v.v = 0;
    else {
        float s, t;
        if (coordinates == FOUR) {
            // projected onto the surface: divided per vertex, exact would be per pixel
            const float *tc = j.texcoords + i * 4;
            const float inverse = 1.0f / tc[3];
            s = tc[0] * inverse;
            t = tc[1] * inverse;
        } else {
            s = j.texcoords[i * 2];
            t = j.texcoords[i * 2 + 1];
        }
        if (!textureIdentity) {
            const float s0 = s;
            s = textureMatrix[0] * s0 + textureMatrix[4] * t + textureMatrix[12];
            t = textureMatrix[1] * s0 + textureMatrix[5] * t + textureMatrix[13];
        }
        v.u = s;
        v.v = t;
    }
    return code;
}

// Returns what all outcodes have in common. Models need nearly all of their corners,
// the calls for the world only some of those of the whole scene.
template <int coordinates, bool colored, bool doubled, bool plane>
unsigned Vertices(const Job &j, int count, const int *indices, int indexCount) {
    unsigned all = 0xff;
    if (count <= indexCount) {
        for (int i = 0; i < count; ++i) all &= Vertex<coordinates, colored, doubled, plane>(j, i);
        return all;
    }
    if (!++call) {
        memset(seen, 0, capacity * sizeof(*seen));
        call = 1;
    }
    const uint16_t now = call;
    for (const int *k = indices, *end = indices + indexCount; k < end; ++k) {
        const int i = *k;
        if (seen[i] == now) continue;
        seen[i] = now;
        all &= Vertex<coordinates, colored, doubled, plane>(j, i);
    }
    return all;
}

typedef unsigned (*VerticesFunction)(const Job &, int, const int *, int);
#define SAM_COLORS(c, p) { Vertices<c, false, false, p>, Vertices<c, true, false, p>, Vertices<c, true, true, p> }
#define SAM_PLANE(p) { SAM_COLORS(PLAIN, p), SAM_COLORS(PAIRS, p), SAM_COLORS(FOUR, p), SAM_COLORS(MATRIX, p) }
const VerticesFunction verticesFunctions[2][4][3] = { SAM_PLANE(false), SAM_PLANE(true) };

inline bool Culled(const SamVertex &a, const SamVertex &b, const SamVertex &c, int cull) {
    if (!cull) return false;
    // y points down on the screen, so a counterclockwise triangle has a negative area
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    return cull > 0 ? area <= 0 : area >= 0;
}

// ---- What a mirror shows takes the place of the world behind it. The chip cannot
// leave that away by itself, so it is cut out of the triangles here. All borders of
// the region behind a surface are linear in the coordinates of a Clip.

enum { MAX_HOLES = 12, MAX_EDGES = 12, MAX_CORNERS = 24 };
struct Hole {
    Clip corner[MAX_EDGES];
    int corners;
    float edge[MAX_EDGES][3];          // positive inside
    float depth[3];            // 1/w on the surface
    float left, right, top, bottom;
};
Hole holes[MAX_HOLES];
int holeCount;
bool maskDrawn;

struct Piece {
    SamList list;
    int cull;
    float scale, flatDepth;
    bool world;                // else the sky, which is behind all
};

// how far behind the surface (> 0), a little is left for the surface itself
inline float Behind(const Hole &h, const Clip &c) { return h.depth[0] * c.x + h.depth[1] * c.y + h.depth[2] * c.w - 1.002f; }
inline float Inside(const float *e, const Clip &c) { return e[0] * c.x + e[1] * c.y + e[2] * c.w; }

inline bool MayBeBehind(const Piece &p, const SamVertex &a, const SamVertex &b, const SamVertex &c) {
    for (int i = 0; i < holeCount; ++i) {
        const Hole &h = holes[i];
        if (a.x <= h.left && b.x <= h.left && c.x <= h.left) continue;
        if (a.x >= h.right && b.x >= h.right && c.x >= h.right) continue;
        if (a.y <= h.top && b.y <= h.top && c.y <= h.top) continue;
        if (a.y >= h.bottom && b.y >= h.bottom && c.y >= h.bottom) continue;
        if (!p.world) return true;
        const float *d = h.depth, s = p.scale;
        if ((d[0] * a.x + d[1] * a.y + d[2]) * s > a.z || (d[0] * b.x + d[1] * b.y + d[2]) * s > b.z || (d[0] * c.x + d[1] * c.y + d[2]) * s > c.z) return true;
    }
    return false;
}

void Split(const Corner *in, const float *side, int n, Corner *plus, int &pluses, Corner *minus, int &minuses);

void PutPiece(const Piece &p, const Corner *in, int n) {
    // Only now, as far points of what is cut close to the eye are not exact.
    Corner clipped[2][MAX_CORNERS];
    n = ClipAgainst(in, n, clipped[0], 0);
    in = clipped[0];
    if (clipPlaneOn) {
        n = ClipAgainst(in, n, clipped[1], 1);
        in = clipped[1];
    }
    Corner kept[2][MAX_CORNERS];
    if (window) {
        Corner beyond[MAX_CORNERS];
        for (int border = 0; border < 4 && n; ++border) {
            const int axis = border & 1;
            const float sign = border & 2 ? -1 : 1, at = middle[axis] - half[axis] * sign;
            float side[MAX_CORNERS];
            for (int i = 0; i < n; ++i) side[i] = ((axis ? in[i].c.y : in[i].c.x) - at * in[i].c.w) * sign;
            int others;
            Corner *to = kept[border & 1];
            Split(in, side, n, to, n, beyond, others);
            in = to;
        }
    }
    if (n < 3) return;
    SamVertex out[MAX_CORNERS];
    for (int k = 0; k < n; ++k) {
        out[k] = in[k].v;
        ToScreen(out[k], in[k].c, p.scale, p.flatDepth);
    }
    if (p.cull) {
        // the first corners of what was cut may lie on one line
        float area = 0;
        for (int k = 2; k < n; ++k) area += (out[k - 1].x - out[0].x) * (out[k].y - out[0].y) - (out[k - 1].y - out[0].y) * (out[k].x - out[0].x);
        if (p.cull > 0 ? area <= 0 : area >= 0) return;
    }
    // a convex polygon as a strip: 0 1 n-1 2 n-2 ...
    const SamVertex *zigzag[MAX_CORNERS];
    int low = 1, high = n - 1, k = 0;
    zigzag[k++] = &out[0];
    while (low <= high) {
        zigzag[k++] = &out[low++];
        if (low <= high) zigzag[k++] = &out[high--];
    }
    SamB_Strip(p.list, zigzag, n);
    samStats.drawn += n - 2;
}

// Both sides of a border, given how far each corner is from it.
void Split(const Corner *in, const float *side, int n, Corner *plus, int &pluses, Corner *minus, int &minuses) {
    pluses = minuses = 0;
    for (int i = 0; i < n; ++i) {
        const int next = i + 1 < n ? i + 1 : 0;
        if (side[i] >= 0) plus[pluses++] = in[i]; else minus[minuses++] = in[i];
        if ((side[i] >= 0) != (side[next] >= 0)) {
            // from the same end for both triangles at an edge, else there would be gaps
            const bool turn = side[i] < 0;
            const Corner &a = in[turn ? next : i], &b = in[turn ? i : next];
            const float da = side[turn ? next : i], db = side[turn ? i : next];
            Corner middle;
            Between(middle, a, b, da / (da - db));
            plus[pluses++] = middle;
            minus[minuses++] = middle;
        }
    }
}

bool Touches(const Piece &p, const Corner *in, int n, const Hole &h) {
    for (int e = 0; e < h.corners; ++e) {
        bool inside = false;
        for (int i = 0; i < n; ++i) inside |= Inside(h.edge[e], in[i].c) > 0;
        if (!inside) return false;
    }
    if (!p.world) return true;
    for (int i = 0; i < n; ++i) if (Behind(h, in[i].c) > 0) return true;
    return false;
}

// Draws the polygon without what is behind the holes from number `first` on.
void Cut(const Piece &p, const Corner *in, int n, int first) {
    if (n < 3) return;
    while (first < holeCount && !Touches(p, in, n, holes[first])) ++first;
    if (first >= holeCount || n + holes[first].corners + 2 > MAX_CORNERS) {
        PutPiece(p, in, n);
        return;
    }
    const Hole &h = holes[first];
    float side[MAX_CORNERS];
    Corner rest[2][MAX_CORNERS], outside[MAX_CORNERS];
    int now = 0, outsides;
    for (int e = 0; e <= h.corners; ++e) {
        if (e == h.corners && !p.world) return;
        for (int i = 0; i < n; ++i) side[i] = e < h.corners ? Inside(h.edge[e], in[i].c) : Behind(h, in[i].c);
        int insides;
        Split(in, side, n, rest[now], insides, outside, outsides);
        Cut(p, outside, outsides, first + 1);
        if (insides < 3) return;
        in = rest[now];
        n = insides;
        now ^= 1;
    }
}

// The first thing of the view itself: black between it and all that the mirrors show,
// but for the holes. What sticks out of a mirror ends there.
void DrawMask() {
    maskDrawn = true;
    SamState state = SamState();
    state.depthTest = state.depthWrite = true;
    SamB_State(SAM_OPAQUE, state, scissor);
    Corner c[4];
    for (int i = 0; i < 4; ++i) {
        memset(&c[i], 0, sizeof(c[i]));
        c[i].c.x = middle[0] + (i == 1 || i == 2 ? half[0] : -half[0]);
        c[i].c.y = middle[1] + (i >= 2 ? half[1] : -half[1]);
        c[i].c.w = 1;
        c[i].v.color = 0xff000000;
    }
    const Piece piece = { SAM_OPAQUE, 0, 0, 0.055f, false };
    Cut(piece, c, 4, 0);
}

float Area(const Clip &a, const Clip &b, const Clip &c) {
    const float ax = a.x / a.w, ay = a.y / a.w;
    return (b.x / b.w - ax) * (c.y / c.w - ay) - (b.y / b.w - ay) * (c.x / c.w - ax);
}

void Measure(Hole &h) {
    float x[MAX_EDGES], y[MAX_EDGES];
    h.left = h.top = 1e9f;
    h.right = h.bottom = -1e9f;
    for (int i = 0; i < h.corners; ++i) {
        x[i] = h.corner[i].x / h.corner[i].w;
        y[i] = h.corner[i].y / h.corner[i].w;
        if (x[i] < h.left) h.left = x[i];
        if (x[i] > h.right) h.right = x[i];
        if (y[i] < h.top) h.top = y[i];
        if (y[i] > h.bottom) h.bottom = y[i];
    }
    const float turn = Area(h.corner[0], h.corner[1], h.corner[2]) > 0 ? 1.0f : -1.0f;
    for (int i = 0; i < h.corners; ++i) {
        const int next = (i + 1) % h.corners;
        const float dx = (x[next] - x[i]) * turn, dy = (y[next] - y[i]) * turn;
        h.edge[i][0] = -dy;
        h.edge[i][1] = dx;
        h.edge[i][2] = dy * x[i] - dx * y[i];
    }
}

void OpenFrame() {
    if (frameOpen) return;
    SamB_BeginFrame();
    frameOpen = true;
    if (memcmp(&depths, &PLAIN_VIEW, sizeof(depths))) {
        depths = PLAIN_VIEW;
        SamR_DepthRange(rangeNear, rangeFar);
    }
    overlay = depths.overlay;
    mirrorOverlay = IN_MIRROR.overlay;
    holeCount = 0;
    maskDrawn = false;
    memset(&samStats, 0, offsetof(SamStats, textures));
}

void PrepareOnto() {
    if (ontoValid) return;
    if (!combinedValid) Multiply(combined, projection, view);
    combinedValid = ontoValid = true;
    for (int c = 0; c < 4; ++c) {
        const float *m = combined + c * 4;
        onto[c][0] = m[0] * half[0] + m[3] * middle[0];
        onto[c][1] = m[3] * middle[1] - m[1] * half[1];
        onto[c][2] = clipPlaneOn ? clipPlane[0] * view[c * 4] + clipPlane[1] * view[c * 4 + 1] + clipPlane[2] * view[c * 4 + 2] : 0;
        onto[c][3] = m[3];
    }
    if (clipPlaneOn) onto[3][2] += clipPlane[3];
}

}

void SamR_Init() {
    Identity(projection);
    Identity(view);
    Identity(textureMatrix);
    SamB_Init();
}

void SamR_Projection(const float *m) {
    if (m) memcpy(projection, m, sizeof(projection)); else Identity(projection);
    perspective = projection[15] == 0;
    combinedValid = ontoValid = false;
}

void SamR_View(const float *m) {
    if (m) memcpy(view, m, sizeof(view)); else Identity(view);
    combinedValid = ontoValid = false;
}

void SamR_TextureMatrix(const float *m) {
    textureIdentity = !m;
    if (m) memcpy(textureMatrix, m, sizeof(textureMatrix));
}

// OpenGL takes the view matrix at the time of the call; the engine always sets
// the plane in the space of the viewer.
void SamR_ClipPlane( const float *plane, bool on) {
    if (plane) for (int i = 0; i < 4; ++i) clipPlane[i] = static_cast<float>(plane[i]);
    clipPlaneOn = on;
    ontoValid = false;
}

// The engine separates sky, world and weapon by ranges of the depth buffer.
// Factors do the same here and keep the perspective of the textures right.
void SamR_DepthRange(float nearest, float farthest) {
    rangeNear = nearest;
    rangeFar = farthest;
    depthScale = farthest < 0.5f ? depths.weapon : nearest > 0.5f ? depths.sky : depths.world;
}

namespace {

struct Flat { Clip c[MAX_EDGES]; float x[MAX_EDGES], y[MAX_EDGES]; int n; float depth[3], area; };

void Place(Flat &f) {
    f.area = 0;
    for (int k = 0; k < f.n; ++k) {
        f.x[k] = f.c[k].x / f.c[k].w;
        f.y[k] = f.c[k].y / f.c[k].w;
    }
    for (int k = 0; k < f.n; ++k) {
        const int next = k + 1 < f.n ? k + 1 : 0;
        f.area += (f.x[k] * f.y[next] - f.x[next] * f.y[k]) * 0.5f;
    }
    f.area = fabsf(f.area);
}

// Two pieces of a surface become one, if together they still have no dent. Mirrors on
// the floor are made of many triangles, with corners of one at the edges of others.
bool Join(Flat &a, const Flat &b) {
    for (int k = 0; k < b.n; ++k)
        if (fabsf(a.depth[0] * b.c[k].x + a.depth[1] * b.c[k].y + a.depth[2] * b.c[k].w - 1) > 0.002f) return false;
    const int n = a.n + b.n;
    float x[2 * MAX_EDGES], y[2 * MAX_EDGES];
    for (int k = 0; k < n; ++k) {
        x[k] = k < a.n ? a.x[k] : b.x[k - a.n];
        y[k] = k < a.n ? a.y[k] : b.y[k - a.n];
    }
    // around both, always to the outermost point
    int at = 0;
    for (int k = 1; k < n; ++k) if (x[k] < x[at] || (x[k] == x[at] && y[k] < y[at])) at = k;
    const int start = at;
    Flat whole;
    whole.n = 0;
    do {
        if (whole.n == MAX_EDGES) return false;
        whole.c[whole.n++] = at < a.n ? a.c[at] : b.c[at - a.n];
        int next = -1;
        float nx = 0, ny = 0;
        for (int k = 0; k < n; ++k) {
            const float dx = x[k] - x[at], dy = y[k] - y[at], length = dx * dx + dy * dy;
            if (length < 0.01f) continue;
            const float turn = nx * dy - ny * dx, tolerance = 0.05f * sqrtf(nx * nx + ny * ny);
            if (next >= 0 && turn >= -tolerance && (turn > tolerance || length <= nx * nx + ny * ny)) continue;
            next = k;
            nx = dx;
            ny = dy;
        }
        if (next < 0) return false;
        at = next;
    } while (fabsf(x[at] - x[start]) + fabsf(y[at] - y[start]) > 0.2f);
    if (whole.n < 3) return false;
    Place(whole);
    if (whole.area > (a.area + b.area) * 1.001f + 2) return false;
    if (b.area > a.area) memcpy(a.depth, b.depth, sizeof(a.depth));    // the larger one says best where the plane is
    memcpy(whole.depth, a.depth, sizeof(a.depth));
    a = whole;
    return true;
}

}

void SamR_Hole(const void *positions, int stride, const int *indices, int indexCount) {
    if (!perspective || !frameOpen) return;
    PrepareOnto();
    enum { MAX_FLATS = 48 };
    static Flat flats[MAX_FLATS];
    int count = 0;
    for (int i = 0; i + 2 < indexCount && count < MAX_FLATS; i += 3) {
        Corner in[3], out[8];
        for (int k = 0; k < 3; ++k) in[k].c = Onto(reinterpret_cast<const float *>(static_cast<const uint8_t *>(positions) + indices[i + k] * stride));
        Flat &f = flats[count];
        f.n = ClipAgainst(in, 3, out, 0);
        if (f.n < 3) continue;
        for (int k = 0; k < f.n; ++k) f.c[k] = out[k].c;
        Place(f);
        const float area = Area(f.c[0], f.c[1], f.c[2]);
        if (fabsf(area) < 0.5f) continue;
        // the depth of the surface from three of its points
        const float az = 1 / f.c[0].w;
        const float bx = f.x[1] - f.x[0], by = f.y[1] - f.y[0], bz = 1 / f.c[1].w - az;
        const float cx = f.x[2] - f.x[0], cy = f.y[2] - f.y[0], cz = 1 / f.c[2].w - az;
        f.depth[0] = (bz * cy - cz * by) / area;
        f.depth[1] = (bx * cz - cx * bz) / area;
        f.depth[2] = az - f.depth[0] * f.x[0] - f.depth[1] * f.y[0];
        ++count;
    }
    for (int i = 0; i < count; ++i)
        for (int k = 0; k < count; ++k) {
            if (k == i || !Join(flats[i], flats[k])) continue;
            flats[k] = flats[--count];
            if (i == count) i = k;
            k = -1;            // the larger one may fit to others now
        }
    for (int i = 0; i < count && holeCount < MAX_HOLES; ++i) {
        const Flat &f = flats[i];
        Hole &h = holes[holeCount++];
        h.corners = f.n;
        for (int k = 0; k < f.n; ++k) h.corner[k] = f.c[k];
        memcpy(h.depth, f.depth, sizeof(h.depth));
        Measure(h);
    }
}

void SamR_Mirror(bool inside) {
    OpenFrame();
    if (!inside) mirrorOverlay = overlay;     // the next mirror goes on from there
    depths = inside ? IN_MIRROR : WITH_MIRROR;
    nearW = inside ? NEAR_MIRROR : NEAR_VIEW;
    overlay = inside ? mirrorOverlay : depths.overlay;
    SamR_DepthRange(rangeNear, rangeFar);
}

void SamR_NextView(void) {
    if (!frameOpen) return;
    depths = PLAIN_VIEW;
    nearW = NEAR_VIEW;
    mirrorOverlay = IN_MIRROR.overlay;
    holeCount = 0;
    maskDrawn = false;
    SamR_DepthRange(rangeNear, rangeFar);
}

void SamR_Window(bool on) { window = on; }

void SamR_Viewport(int x, int y, int w, int h) {
    half[0] = w * 0.5f;
    half[1] = h * 0.5f;
    middle[0] = x + half[0];
    middle[1] = samHeight - y - half[1];
    ontoValid = false;
}

void SamR_Scissor(int x, int y, int w, int h) {
    scissor[0] = x;
    scissor[1] = samHeight - y - h;
    scissor[2] = x + w;
    scissor[3] = scissor[1] + h;
}

void SamR_ClearColor(float r, float g, float b) {
    background = 0xff000000 | static_cast<int>(r * 255) << 16 | static_cast<int>(g * 255) << 8 | static_cast<int>(b * 255);
}

// The list of what is solid comes first, a surface over it would hide it.
static SamState InWindow(SamState s) {
    if (s.blend) return s;
    s.source = s.alphaTest ? SAM_SRC_ALPHA : SAM_ONE;
    s.target = s.alphaTest ? SAM_INV_SRC_ALPHA : SAM_ZERO;
    s.blend = true;
    s.alphaTest = false;
    return s;
}

void SamR_Draw(const SamState &given, const void *positions, int stride, int count,
               const float *texcoords, bool four, const uint32_t *colors, uint32_t color,
               const int *indices, int indexCount) {
    if (count <= 0 || indexCount < 3) return;
    const SamState state = window ? InWindow(given) : given;
    OpenFrame();
    PrepareOnto();
    Reserve(count);
    const bool flat = !state.depthTest || !perspective;
    if (holeCount && !maskDrawn && depths.overlay == WITH_MIRROR.overlay) DrawMask();
    if (flat) overlay *= 1.00001f;
    Job job;
    job.positions = static_cast<const uint8_t *>(positions);
    job.stride = stride;
    job.texcoords = texcoords;
    job.colors = colors;
    job.one = state.doubled ? Twice(Argb(color)) : Argb(color);
    // flat but tested: the background behind everything that is there already
    job.scale = flat ? 0 : depthScale;
    job.nearest = nearW;
    job.flatDepth = !flat ? 0 : state.depthTest ? depths.background : overlay;
    job.left = middle[0] - half[0];
    job.right = middle[0] + half[0];
    job.top = middle[1] - half[1];
    job.bottom = middle[1] + half[1];
#ifdef __DREAMCAST__
    mat_load(&onto);
#endif
    const int coordinates = !texcoords ? PLAIN : four ? FOUR : textureIdentity ? PAIRS : MATRIX;
    const unsigned all = verticesFunctions[clipPlaneOn][coordinates][!colors ? 0 : state.doubled ? 2 : 1](job, count, indices, indexCount);
    samStats.triangles += indexCount / 3;
    if (all) return;
    if (state.textured && state.texture < static_cast<unsigned>(MAX_TEXTURES)) textures[state.texture].lastFrame = frameNumber;

    const SamList list = state.blend ? SAM_BLENDED : state.alphaTest ? SAM_CUTOUT : SAM_OPAQUE;
    SamB_State(list, state, scissor);
    ++samStats.batches;

    const SamVertex *strip[64];
    const bool holed = holeCount && depths.overlay == WITH_MIRROR.overlay && (!flat || state.depthTest) && depthScale != depths.weapon;
    const Piece piece = { list, state.cull, job.scale, job.flatDepth, !flat && depthScale == depths.world };
    int length = 0;
    int last[2] = { -1, -1 };   // the edge the next triangle may continue
    bool odd = false;
    for (int i = 0; i + 2 < indexCount; i += 3) {
        const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
        const unsigned ca = screen[a].outcode, cb = screen[b].outcode, cc = screen[c].outcode;
        if (ca & cb & cc) continue;
        if (((ca | cb | cc) & (window ? 63 : 16 | 32)) || (holed && MayBeBehind(piece, screen[a], screen[b], screen[c]))) {
            Corner corners[3];
            // the same corner first in all layers of a surface, for the same rounding
            const float xa = screen[a].x, xb = screen[b].x, xc = screen[c].x;
            const int turn = !holed || (xa <= xb && xa <= xc) ? 0 : xb <= xc ? 1 : 2;
            const int around[5] = { a, b, c, a, b }, *index = around + turn;
            for (int k = 0; k < 3; ++k) {
                corners[k].c = Onto(reinterpret_cast<const float *>(job.positions + index[k] * stride));
                corners[k].v = screen[index[k]];
            }
            ++samStats.clipped;
            if (holed) Cut(piece, corners, 3, 0); else PutPiece(piece, corners, 3);
            continue;
        }
        if (Culled(screen[a], screen[b], screen[c], state.cull)) continue;
        ++samStats.drawn;
        if (length && length < 64) {
            // does this triangle have the open edge, in the direction of a strip?
            const int from = odd ? last[0] : last[1], to = odd ? last[1] : last[0];
            int next = -1;
            if (a == from && b == to) next = c;
            else if (b == from && c == to) next = a;
            else if (c == from && a == to) next = b;
            if (next >= 0) {
                strip[length++] = &screen[next];
                last[0] = last[1];
                last[1] = next;
                odd = !odd;
                continue;
            }
        }
        if (length) SamB_Strip(list, strip, length);
        // Start so that the next triangle can continue the strip, if one of the edges fits.
        int first = a, second = b, third = c;
        if (i + 5 < indexCount) {
            const int *n = indices + i + 3;
            for (int turn = 0; turn < 3; ++turn) {
                bool fits = false;
                for (int k = 0; k < 3; ++k) fits = fits || (n[k] == third && n[(k + 1) % 3] == second);
                if (fits) break;
                const int t = first;
                first = second;
                second = third;
                third = t;
            }
        }
        strip[0] = &screen[first];
        strip[1] = &screen[second];
        strip[2] = &screen[third];
        length = 3;
        last[0] = second;
        last[1] = third;
        odd = false;
    }
    if (length) SamB_Strip(list, strip, length);
}

SamProjected SamR_Project(const float *positions, int count) {
    if (!perspective || window) return SAM_CLIP;
    OpenFrame();
    PrepareOnto();
    if (count > pointCapacity) {
        pointCapacity = (count + 127) & ~127;
        free(points);
        points = static_cast<SamPoint *>(memalign(32, pointCapacity * sizeof(*points)));
    }
#ifdef __DREAMCAST__
    mat_load(&onto);
#endif
    const float left = middle[0] - half[0], right = middle[0] + half[0], top = middle[1] - half[1], bottom = middle[1] + half[1];
    const float scale = depthScale, nearest = nearW;
    const bool plane = clipPlaneOn;
    unsigned all = 0xff, some = 0;
    SamPoint *p = points;
    for (int i = count; i > 0; --i, positions += 3, ++p) {
#ifdef __DREAMCAST__
        register float x __asm__("fr0") = positions[0];
        register float y __asm__("fr1") = positions[1];
        register float z __asm__("fr2") = positions[2];
        register float w __asm__("fr3") = 1;
        __asm__("ftrv xmtrx,fv0" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
        const float cx = x, cy = y, cd = z, cw = w;
#else
        const Clip at = Onto(positions);
        const float cx = at.x, cy = at.y, cd = at.distance, cw = at.w;
#endif
        unsigned code = 0;
        if (cx < left * cw) code |= 1;
        if (cx > right * cw) code |= 2;
        if (cy < top * cw) code |= 4;
        if (cy > bottom * cw) code |= 8;
        if (plane && cd < 0) code |= 32;
        if (cw < nearest) code |= 16;
        else {
            const float inverse = Inverse(cw);
            p->x = cx * inverse;
            p->y = cy * inverse;
            p->z = inverse * scale;
        }
        p->outcode = code;
        all &= code;
        some |= code;
    }
    pointsOutside = some != 0;
    if (holeCount && !all && depths.overlay == WITH_MIRROR.overlay && depthScale != depths.weapon) return SAM_CLIP;
    return all ? SAM_HIDDEN : some & (16 | 32) ? SAM_CLIP : SAM_PROJECTED;
}

void SamR_DrawStrips(const SamState &state, const float *texcoords, const uint32_t *colors, uint32_t color,
                     const uint16_t *map, const uint16_t *strips, int length) {
    if (state.textured && state.texture < static_cast<unsigned>(MAX_TEXTURES)) textures[state.texture].lastFrame = frameNumber;
    const SamList list = state.blend ? SAM_BLENDED : state.alphaTest ? SAM_CUTOUT : SAM_OPAQUE;
    SamB_State(list, state, scissor, true);
    ++samStats.batches;
    SamStrips s;
    s.screen = points;
    s.points = map;
    s.strips = strips;
    s.end = strips + length;
    s.texcoords = state.textured ? texcoords : NULL;
    s.colors = colors;
    s.one = state.doubled ? Twice(Argb(color)) : Argb(color);
    s.cull = state.cull;
    s.outside = pointsOutside;
    SamB_Strips(list, s);
}

void Sam_SwapBuffers(void) {
    if (!frameOpen) SamB_BeginFrame();
    SamB_EndFrame(background);
    frameOpen = false;
    ++frameNumber;
}

// ---------------------------------------------------------------- textures

unsigned SamR_NewTexture() {
    for (int i = firstFree; i < MAX_TEXTURES; ++i) {
        if (textures[i].used) continue;
        memset(&textures[i], 0, sizeof(textures[i]));
        textures[i].used = true;
        firstFree = i + 1;
        return i;
    }
    ++samStats.failedUploads;
    return 0;
}

SamTexture *SamR_GetTexture(unsigned id) {
    return id && id < static_cast<unsigned>(MAX_TEXTURES) && textures[id].used ? &textures[id] : NULL;
}

static void FreeData(SamTexture &t) {
    if (!t.data) return;
    SamB_Free(t);
    t.data = NULL;
    samStats.textureBytes -= t.bytes;
    --samStats.textures;
    t.bytes = 0;
}

void SamR_DeleteTexture(unsigned id) {
    SamTexture *t = SamR_GetTexture(id);
    if (!t) return;
    FreeData(*t);
    t->used = false;
    if (static_cast<int>(id) < firstFree) firstFree = id;
}

// Drops the texture that was not drawn for the longest time. The PowerVR may
// still draw the last picture, so its textures stay.
// Video memory is full with what these pictures need: loading more from the disc
// would only go round in circles.
static unsigned failedFrame;
bool SamR_MayReload() { return samStats.failedUploads == 0 || frameNumber - failedFrame > 50; }

static bool MakeRoom() {
    int oldest = 0;
    for (int i = 1; i < MAX_TEXTURES; ++i) {
        const SamTexture &t = textures[i];
        if (t.used && t.data && t.reloadable && t.lastFrame < frameNumber - 1 && (!oldest || t.lastFrame < textures[oldest].lastFrame)) oldest = i;
    }
    if (!oldest) return false;
    FreeData(textures[oldest]);
    ++samStats.dropped;
    return true;
}

void SamR_UploadPacked(unsigned id, const SamPacked *p) {
    SamTexture *t = SamR_GetTexture(id);
    if (!t) return;
    FreeData(*t);
    t->w = t->storedW = p->w;
    t->h = t->storedH = p->h;
    t->format = p->format;
    t->vq = p->vq != 0;
    t->mipmaps = p->mipmaps != 0;
    while (!SamB_UploadPacked(*t, p)) if (!MakeRoom()) {
        ++samStats.failedUploads;
        failedFrame = frameNumber;
        return;
    }
    t->lastFrame = frameNumber;
    ++samStats.textures;
    samStats.textureBytes += t->bytes;
}

bool SamR_Loaded(unsigned id) {
    const SamTexture *t = SamR_GetTexture(id);
    return t && t->data;
}

void SamR_Reloadable(unsigned id) {
    SamTexture *t = SamR_GetTexture(id);
    if (t) t->reloadable = true;
}

void SamR_Upload(unsigned id, const uint32_t *abgr, int w, int h, SamFormat format) {
    SamTexture *t = SamR_GetTexture(id);
    if (!t) return;
    if (t->data && (t->w != w || t->h != h || t->format != format || t->mipmaps)) FreeData(*t);
    const bool fresh = !t->data;
    t->vq = false;
    while (!SamB_Upload(*t, abgr, w, h, format)) if (!MakeRoom()) {
        ++samStats.failedUploads;
        failedFrame = frameNumber;
        return;
    }
    t->w = w;
    t->h = h;
    t->format = format;
    t->mipmaps = false;      // only those of tools/sedc have them
    if (fresh) {
        ++samStats.textures;
        samStats.textureBytes += t->bytes;
    }
}

int SamR_TextureBytes(unsigned id) {
    const SamTexture *t = SamR_GetTexture(id);
    return t ? t->bytes : 0;
}

SamFormat SamR_TextureFormat(unsigned id) {
    const SamTexture *t = SamR_GetTexture(id);
    return t ? static_cast<SamFormat>(t->format) : SAM_RGB565;
}
