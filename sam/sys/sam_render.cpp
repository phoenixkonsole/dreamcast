#include "sam_render.h"
#ifdef __DREAMCAST__
#include <dc/matrix.h>
#endif

#include <math.h>
#include <stddef.h>
#include <string.h>

int samWidth = 640, samHeight = 480;
SamStats samStats;
int samLargestTexture = 128 * 128;

namespace {

struct Clip { float x, y, z, w; };

float projection[16], view[16], textureMatrix[16];
alignas(32) float combined[4][4];
bool combinedValid, textureIdentity = true, perspective;
float clipPlane[4];           // in clip space of the eye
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
Clip *clip;
float *distance;              // to the clip plane
uint8_t *outcode;
uint16_t *seen;               // the call that needed a vertex last
uint16_t call;
int capacity;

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
    delete[] screen;
    delete[] clip;
    delete[] distance;
    delete[] outcode;
    delete[] seen;
    screen = new SamVertex[capacity];
    clip = new Clip[capacity];
    distance = new float[capacity];
    outcode = new uint8_t[capacity];
    seen = new uint16_t[capacity];
    memset(seen, 0, capacity * sizeof(*seen));
    call = 0;
}

inline void ToScreen(SamVertex &v, const Clip &c, bool flat, float flatDepth) {
    const float inverse = 1.0f / c.w;
    v.x = middle[0] + c.x * inverse * half[0];
    v.y = middle[1] - c.y * inverse * half[1];
    v.z = flat ? flatDepth : inverse * depthScale;
}

inline uint32_t Mix(uint32_t a, uint32_t b, float t) {
    const int f = static_cast<int>(t * 256);
    const uint32_t rb = ((a & 0xff00ff) * (256 - f) + (b & 0xff00ff) * f) >> 8 & 0xff00ff;
    const uint32_t ag = ((a >> 8 & 0xff00ff) * (256 - f) + (b >> 8 & 0xff00ff) * f) & 0xff00ff00;
    return rb | ag;
}

struct Corner { Clip c; float distance; SamVertex v; };

void Between(Corner &out, const Corner &a, const Corner &b, float t) {
    out.c.x = a.c.x + (b.c.x - a.c.x) * t;
    out.c.y = a.c.y + (b.c.y - a.c.y) * t;
    out.c.z = a.c.z + (b.c.z - a.c.z) * t;
    out.c.w = a.c.w + (b.c.w - a.c.w) * t;
    out.distance = a.distance + (b.distance - a.distance) * t;
    out.v.u = a.v.u + (b.v.u - a.v.u) * t;
    out.v.v = a.v.v + (b.v.v - a.v.v) * t;
    out.v.color = Mix(a.v.color, b.v.color, t);
}

inline float Side(const Corner &c, int plane) { return plane == 0 ? c.c.w - NEAR_W : c.distance; }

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

inline bool Culled(const SamVertex &a, const SamVertex &b, const SamVertex &c, int cull) {
    if (!cull) return false;
    // y points down on the screen, so a counterclockwise triangle has a negative area
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    return cull > 0 ? area <= 0 : area >= 0;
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
    combinedValid = false;
}

void SamR_View(const float *m) {
    if (m) memcpy(view, m, sizeof(view)); else Identity(view);
    combinedValid = false;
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
    if (!frameOpen) {
        SamB_BeginFrame();
        frameOpen = true;
        overlay = 1e7f;
        memset(&samStats, 0, offsetof(SamStats, textures));
    }
    if (!combinedValid) {
        Multiply(combined[0], projection, view);
        combinedValid = true;
    }
    Reserve(count);
    const bool flat = !state.depthTest || !perspective;
    if (flat) overlay *= 1.00001f;
    // flat but tested: the background behind everything that is there already
    const float flatDepth = state.depthTest ? 1e-6f : overlay;

    // The engine gives the corners of the whole scene with each call, only some are needed.
    if (!++call) {
        memset(seen, 0, capacity * sizeof(*seen));
        call = 1;
    }
#ifdef __DREAMCAST__
    mat_load(&combined);
#else
    const float *m = combined[0];
#endif
    uint8_t all = 0xff;
    for (int k = 0; k < indexCount; ++k) {
        const int i = indices[k];
        if (seen[i] == call) continue;
        seen[i] = call;
        const float *q = reinterpret_cast<const float *>(static_cast<const uint8_t *>(positions) + i * stride);
        Clip &c = clip[i];
#ifdef __DREAMCAST__
        float x = q[0], y = q[1], z = q[2], w = 1;
        mat_trans_nodiv(x, y, z, w);
        c.x = x;
        c.y = y;
        c.z = z;
        c.w = w;
#else
        c.x = m[0] * q[0] + m[4] * q[1] + m[8] * q[2] + m[12];
        c.y = m[1] * q[0] + m[5] * q[1] + m[9] * q[2] + m[13];
        c.z = m[2] * q[0] + m[6] * q[1] + m[10] * q[2] + m[14];
        c.w = m[3] * q[0] + m[7] * q[1] + m[11] * q[2] + m[15];
#endif
        uint8_t code = 0;
        if (c.x < -c.w) code |= 1;
        if (c.x > c.w) code |= 2;
        if (c.y < -c.w) code |= 4;
        if (c.y > c.w) code |= 8;
        if (c.w < NEAR_W) code |= 16;
        if (clipPlaneOn) {
            distance[i] = clipPlane[0] * (view[0] * q[0] + view[4] * q[1] + view[8] * q[2] + view[12])
                        + clipPlane[1] * (view[1] * q[0] + view[5] * q[1] + view[9] * q[2] + view[13])
                        + clipPlane[2] * (view[2] * q[0] + view[6] * q[1] + view[10] * q[2] + view[14]) + clipPlane[3];
            if (distance[i] < 0) code |= 32;
        } else distance[i] = 0;
        outcode[i] = code;
        all &= code;
        SamVertex &v = screen[i];
        if (!(code & 16)) ToScreen(v, c, flat, flatDepth);
        uint32_t abgr = colors ? colors[i] : color;
        uint32_t r = abgr & 0xff, g = abgr >> 8 & 0xff, b = abgr >> 16 & 0xff;
        if (state.doubled) {
            r = r > 127 ? 255 : r * 2;
            g = g > 127 ? 255 : g * 2;
            b = b > 127 ? 255 : b * 2;
        }
        v.color = (abgr & 0xff000000) | r << 16 | g << 8 | b;
        if (texcoords) {
            float s, t;
            if (four) {
                // projected onto the surface: divided per vertex, exact would be per pixel
                const float *tc = texcoords + i * 4;
                s = tc[0] / tc[3];
                t = tc[1] / tc[3];
            } else {
                s = texcoords[i * 2];
                t = texcoords[i * 2 + 1];
            }
            if (!textureIdentity) {
                const float s0 = s;
                s = textureMatrix[0] * s0 + textureMatrix[4] * t + textureMatrix[12];
                t = textureMatrix[1] * s0 + textureMatrix[5] * t + textureMatrix[13];
            }
            v.u = s;
            v.v = t;
        } else v.u = v.v = 0;
    }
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
        const uint8_t ca = outcode[a], cb = outcode[b], cc = outcode[c];
        if (ca & cb & cc) continue;
        if ((ca | cb | cc) & (16 | 32)) {
            Corner corners[2][8];
            const int index[3] = { a, b, c };
            for (int k = 0; k < 3; ++k) {
                corners[0][k].c = clip[index[k]];
                corners[0][k].distance = distance[index[k]];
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
                ToScreen(out[k], result[k].c, flat, flatDepth);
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
    t->mipmaps = false;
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

void SamR_Upload(unsigned id, const uint32_t *abgr, int w, int h, SamFormat format, bool mipmaps) {
    SamTexture *t = SamR_GetTexture(id);
    if (!t) return;
    if (t->data && (t->w != w || t->h != h || t->format != format || t->mipmaps != mipmaps)) FreeData(*t);
    const bool fresh = !t->data;
    t->vq = false;
    while (!SamB_Upload(*t, abgr, w, h, format, mipmaps)) if (!MakeRoom()) {
        ++samStats.failedUploads;
        failedFrame = frameNumber;
        return;
    }
    t->w = w;
    t->h = h;
    t->format = format;
    t->mipmaps = mipmaps;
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
