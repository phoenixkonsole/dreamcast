// PC only: draws the lists of sam_render.cpp in software. DC_SHOTS=<folder>
// writes every picture as a PPM file (DC_SHOT_EVERY=<n>: every n-th one).
#ifndef _arch_dreamcast
#include "sam_render.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace {

struct Batch { SamState state; int scissor[4]; std::vector<SamVertex> triangles; };
std::vector<Batch> lists[SAM_LISTS];
std::vector<uint32_t> picture;
std::vector<float> depth;
int frame;

inline int Wrap(int i, int size, bool clamp) {
    if (clamp) return i < 0 ? 0 : i >= size ? size - 1 : i;
    return i & (size - 1);
}

void Texel(const SamTexture &t, const SamState &s, float u, float v, float *out) {
    const uint32_t *data = static_cast<const uint32_t *>(t.data);
    const float x = u * t.w - 0.5f, y = v * t.h - 0.5f;
    const int x0 = static_cast<int>(floorf(x)), y0 = static_cast<int>(floorf(y));
    const float fx = x - x0, fy = y - y0;
    for (int c = 0; c < 4; ++c) out[c] = 0;
    for (int k = 0; k < 4; ++k) {
        const uint32_t p = data[Wrap(y0 + (k >> 1), t.h, s.clampV) * t.w + Wrap(x0 + (k & 1), t.w, s.clampU)];
        const float f = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy);
        for (int c = 0; c < 4; ++c) out[c] += f * (p >> (c * 8) & 0xff) / 255.0f;
    }
}

float Factor(int blend, float other, float alpha) {
    switch (blend) {
    case SAM_ZERO: return 0;
    case SAM_ONE: return 1;
    case SAM_OTHER_COLOR: return other;
    case SAM_INV_OTHER_COLOR: return 1 - other;
    case SAM_SRC_ALPHA: return alpha;
    default: return 1 - alpha;
    }
}

void Triangle(const Batch &batch, const SamVertex *v, bool test) {
    const SamState &s = batch.state;
    const float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[1].y - v[0].y) * (v[2].x - v[0].x);
    if (area == 0 || area != area) return;
    float x0 = v[0].x, x1 = x0, y0 = v[0].y, y1 = y0;
    for (int i = 1; i < 3; ++i) {
        x0 = fminf(x0, v[i].x); x1 = fmaxf(x1, v[i].x);
        y0 = fminf(y0, v[i].y); y1 = fmaxf(y1, v[i].y);
    }
    const int left = static_cast<int>(fmaxf(x0, batch.scissor[0] > 0 ? batch.scissor[0] : 0));
    const int right = static_cast<int>(fminf(x1 + 1, batch.scissor[2] < samWidth ? batch.scissor[2] : samWidth));
    const int top = static_cast<int>(fmaxf(y0, batch.scissor[1] > 0 ? batch.scissor[1] : 0));
    const int bottom = static_cast<int>(fminf(y1 + 1, batch.scissor[3] < samHeight ? batch.scissor[3] : samHeight));
    const SamTexture *t = s.textured ? SamR_GetTexture(s.texture) : NULL;
    if (t && !t->data) t = NULL;
    for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
        const float px = x + 0.5f, py = y + 0.5f;
        const float b1 = ((px - v[0].x) * (v[2].y - v[0].y) - (py - v[0].y) * (v[2].x - v[0].x)) / area;
        const float b2 = ((v[1].x - v[0].x) * (py - v[0].y) - (v[1].y - v[0].y) * (px - v[0].x)) / area;
        const float b0 = 1 - b1 - b2;
        if (b0 < 0 || b1 < 0 || b2 < 0) continue;
        const float z = b0 * v[0].z + b1 * v[1].z + b2 * v[2].z;
        float &d = depth[y * samWidth + x];
        if (test && z < d * 0.99999f) continue;
        const float w0 = b0 * v[0].z / z, w1 = b1 * v[1].z / z, w2 = b2 * v[2].z / z;
        float c[4];
        for (int k = 0; k < 4; ++k) {
            c[k] = (w0 * (v[0].color >> (k * 8) & 0xff) + w1 * (v[1].color >> (k * 8) & 0xff) + w2 * (v[2].color >> (k * 8) & 0xff)) / 255.0f;
        }
        if (t) {
            float texel[4];
            Texel(*t, s, w0 * v[0].u + w1 * v[1].u + w2 * v[2].u, w0 * v[0].v + w1 * v[1].v + w2 * v[2].v, texel);
            for (int k = 0; k < 4; ++k) c[k] *= texel[k];
        }
        if (s.alphaTest && c[3] < 0.5f) continue;
        uint32_t &out = picture[y * samWidth + x];
        uint32_t result = 0xff000000;
        for (int k = 0; k < 3; ++k) {
            const float old = (out >> (k * 8) & 0xff) / 255.0f;
            float value = c[k];
            if (s.blend) value = c[k] * Factor(s.source, old, c[3]) + old * Factor(s.target, c[k], c[3]);
            result |= static_cast<uint32_t>((value < 0 ? 0 : value > 1 ? 1 : value) * 255 + 0.5f) << (k * 8);
        }
        out = result;
        if (s.depthWrite || !s.blend) d = z;
    }
}

}

void SamB_Init() {}
void SamB_BeginFrame() { for (int i = 0; i < SAM_LISTS; ++i) lists[i].clear(); }

void SamB_State(SamList list, const SamState &state, const int scissor[4], bool) {
    lists[list].push_back(Batch());
    lists[list].back().state = state;
    memcpy(lists[list].back().scissor, scissor, 4 * sizeof(int));
}

void SamB_Strip(SamList list, const SamVertex *const *v, int count) {
    std::vector<SamVertex> &out = lists[list].back().triangles;
    for (int i = 0; i + 2 < count; ++i) for (int k = 0; k < 3; ++k) out.push_back(*v[i + k]);
}

void SamB_Strips(SamList list, const SamStrips &s) {
    std::vector<SamVertex> &out = lists[list].back().triangles;
    const int cull = lists[list].back().state.cull;
    for (const uint16_t *k = s.strips; k < s.end; ) {
        const int count = *k++;
        for (int i = 0; i + 2 < count; ++i) {
            SamVertex v[3];
            for (int n = 0; n < 3; ++n) {
                const int c = k[i + n];
                const SamPoint &p = s.screen[s.points[c]];
                memset(&v[n], 0, sizeof(v[n]));
                v[n].x = p.x; v[n].y = p.y; v[n].z = p.z; v[n].outcode = p.outcode;
                if (s.texcoords) { v[n].u = s.texcoords[c * 2]; v[n].v = s.texcoords[c * 2 + 1]; }
                v[n].color = !s.colors ? s.one : SamArgb(s.colors[c]);
            }
            ++samStats.triangles;
            if (v[0].outcode & v[1].outcode & v[2].outcode) continue;
            float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[1].y - v[0].y) * (v[2].x - v[0].x);
            if (i & 1) area = -area;
            if (cull > 0 ? area <= 0 : cull < 0 ? area >= 0 : false) continue;
            ++samStats.drawn;
            for (int n = 0; n < 3; ++n) out.push_back(v[n]);
        }
        k += count;
    }
}

void SamB_EndFrame(uint32_t background) {
    ++frame;
    const char *folder = getenv("DC_SHOTS");
    const int every = getenv("DC_SHOT_EVERY") ? atoi(getenv("DC_SHOT_EVERY")) : 1;
    if (!folder || frame % every) return;
    picture.assign(samWidth * samHeight, background);
    depth.assign(samWidth * samHeight, 0);
    for (int l = 0; l < SAM_LISTS; ++l) for (size_t b = 0; b < lists[l].size(); ++b) {
        const Batch &batch = lists[l][b];
        for (size_t i = 0; i + 2 < batch.triangles.size(); i += 3) Triangle(batch, &batch.triangles[i], true);
    }
    char name[512];
    snprintf(name, sizeof(name), "%s/%05d.ppm", folder, frame);
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", samWidth, samHeight);
    for (size_t i = 0; i < picture.size(); ++i) {
        const uint8_t rgb[3] = { static_cast<uint8_t>(picture[i] >> 16), static_cast<uint8_t>(picture[i] >> 8), static_cast<uint8_t>(picture[i]) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

bool SamB_Upload(SamTexture &t, const uint32_t *abgr, int w, int h, SamFormat) {
    if (!t.data) t.data = malloc(w * h * 4);
    uint32_t *out = static_cast<uint32_t *>(t.data);
    for (int i = 0; i < w * h; ++i) {
        const uint32_t p = abgr[i];
        out[i] = (p & 0xff00ff00) | (p & 0xff) << 16 | (p >> 16 & 0xff);
    }
    t.bytes = w * h * 2;  // what it takes on the console
    return true;
}
// Unpacks the texture as the PowerVR reads it.
bool SamB_UploadPacked(SamTexture &t, const SamPacked *p) {
    uint32_t *out = static_cast<uint32_t *>(malloc(p->w * p->h * 4));
    const uint8_t *data = reinterpret_cast<const uint8_t *>(p + 1);
    const int scale = p->vq ? 2 : 1, w = p->w / scale, h = p->h / scale, small = w < h ? w : h;
    const int smaller = p->mipmaps ? (w * h - 1) / 3 + 1 : 0;   // the levels before the largest
    int bits = 0;
    while ((1 << bits) < small) ++bits;
    for (int y = 0; y < p->h; ++y) for (int x = 0; x < p->w; ++x) {
        const int bx = x / scale, by = y / scale;
        unsigned at = (w > h ? bx >> bits : by >> bits) << (2 * bits);
        for (int b = 0; b < bits; ++b) at |= (by >> b & 1) << (2 * b) | (bx >> b & 1) << (2 * b + 1);
        const uint16_t *texels = reinterpret_cast<const uint16_t *>(data);
        const unsigned v = p->vq ? texels[data[2048 + smaller + at] * 4 + (x & 1) * 2 + (y & 1)] : texels[at];
        unsigned r, g, b, a = 255;
        if (p->format == SAM_RGB565) { r = (v >> 11) * 255 / 31; g = (v >> 5 & 63) * 255 / 63; b = (v & 31) * 255 / 31; }
        else if (p->format == SAM_ARGB1555) { a = v >> 15 ? 255 : 0; r = (v >> 10 & 31) * 255 / 31; g = (v >> 5 & 31) * 255 / 31; b = (v & 31) * 255 / 31; }
        else { a = (v >> 12) * 17; r = (v >> 8 & 15) * 17; g = (v >> 4 & 15) * 17; b = (v & 15) * 17; }
        out[y * p->w + x] = a << 24 | r << 16 | g << 8 | b;
    }
    t.data = out;
    t.bytes = p->bytes;
    return true;
}
void SamB_Free(SamTexture &t) { free(t.data); }
#endif
