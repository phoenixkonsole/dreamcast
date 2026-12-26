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
float depthScale = 256;
float middle[2], half[2];     // of the viewport
int scissor[4];
uint32_t background;
bool frameOpen;
int frameNumber = 10;
float overlay;                // depth for what is drawn without a depth test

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

const float NEAR_W = 0.01f;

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

inline float Side(const Corner &c, int plane) { return plane == 0 ? c.c.w - NEAR_W : c.c.distance; }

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
    float scale, flatDepth, left, right, top, bottom;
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
    if (cw < NEAR_W) code |= 16;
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

void OpenFrame() {
    if (frameOpen) return;
    SamB_BeginFrame();
    frameOpen = true;
    overlay = 1e7f;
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
    if (farthest < 0.5f) depthScale = 25600;
    else if (nearest > 0.5f) depthScale = 1e-2f;
    else depthScale = 256;
}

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

void SamR_Draw(const SamState &state, const void *positions, int stride, int count,
               const float *texcoords, bool four, const uint32_t *colors, uint32_t color,
               const int *indices, int indexCount) {
    if (count <= 0 || indexCount < 3) return;
    OpenFrame();
    PrepareOnto();
    Reserve(count);
    const bool flat = !state.depthTest || !perspective;
    if (flat) overlay *= 1.00001f;
    Job job;
    job.positions = static_cast<const uint8_t *>(positions);
    job.stride = stride;
    job.texcoords = texcoords;
    job.colors = colors;
    job.one = state.doubled ? Twice(Argb(color)) : Argb(color);
    // flat but tested: the background behind everything that is there already
    job.scale = flat ? 0 : depthScale;
    job.flatDepth = !flat ? 0 : state.depthTest ? 1e-6f : overlay;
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
    int length = 0;
    int last[2] = { -1, -1 };   // the edge the next triangle may continue
    bool odd = false;
    for (int i = 0; i + 2 < indexCount; i += 3) {
        const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
        const unsigned ca = screen[a].outcode, cb = screen[b].outcode, cc = screen[c].outcode;
        if (ca & cb & cc) continue;
        if ((ca | cb | cc) & (16 | 32)) {
            Corner corners[2][8];
            const int index[3] = { a, b, c };
            for (int k = 0; k < 3; ++k) {
                corners[0][k].c = Onto(reinterpret_cast<const float *>(job.positions + index[k] * stride));
                corners[0][k].v = screen[index[k]];
            }
            int n = ClipAgainst(corners[0], 3, corners[1], 0);
            const Corner *result = corners[1];
            if (clipPlaneOn) {
                n = ClipAgainst(corners[1], n, corners[0], 1);
                result = corners[0];
            }
            if (n < 3) continue;
            SamVertex out[8];
            for (int k = 0; k < n; ++k) {
                out[k] = result[k].v;
                ToScreen(out[k], result[k].c, job.scale, job.flatDepth);
            }
            ++samStats.clipped;
            if (Culled(out[0], out[1], out[2], state.cull)) continue;
            // a convex polygon as a strip: 0 1 n-1 2 n-2 ...
            const SamVertex *zigzag[8];
            int low = 1, high = n - 1, k = 0;
            zigzag[k++] = &out[0];
            while (low <= high) {
                zigzag[k++] = &out[low++];
                if (low <= high) zigzag[k++] = &out[high--];
            }
            SamB_Strip(list, zigzag, n);
            samStats.drawn += n - 2;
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
    if (!perspective) return SAM_CLIP;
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
    const float scale = depthScale;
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
        if (cw < NEAR_W) code |= 16;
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
