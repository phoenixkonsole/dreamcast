// The lists of sam_render.cpp on the PowerVR. Opaque triangles go straight to
// the tile accelerator, cutout and blended ones wait in RAM until the opaque
// list is closed. GNU GPL v2.
#ifdef _arch_dreamcast
#include "sam_render.h"
#include "sam_save.h"

#include <kos.h>
#include <dc/pvr.h>
#include <dc/sq.h>
#include <malloc.h>
#include <string.h>

namespace {

const int VERTEX_MEMORY = 768 * 1024, VERTEX_MEMORY_SPLIT = 1152 * 1024;
const size_t SPARE_MEMORY = 1024 * 1024;   // of video memory, for shadows and effects

struct Buffer {               // polygon headers and vertices, 32 bytes each
    pvr_vertex_t *data;
    int count, capacity;
    bool Room(int more) {
        if (count + more <= capacity) return true;
        int larger = capacity ? capacity + capacity / 2 : 2048;
        if (larger < count + more) larger = count + more;
        pvr_vertex_t *d = static_cast<pvr_vertex_t *>(memalign(32, larger * sizeof(pvr_vertex_t)));
        if (!d) return false;
        if (count) memcpy(d, data, count * sizeof(pvr_vertex_t));
        free(data);
        data = d;
        capacity = larger;
        return true;
    }
    pvr_vertex_t *Next() { return Room(1) ? &data[count++] : NULL; }
};
Buffer waiting[SAM_LISTS];    // the opaque one stays empty
bool headerPending[SAM_LISTS];
pvr_poly_hdr_t pending[SAM_LISTS];

// Parts of the screen, for several players: the chip leaves out whole tiles of 32 x 32
// pixels, so views begin and end at these.
struct Tiles {
    uint32_t left, top, right, bottom;
    bool operator==(const Tiles &t) const { return left == t.left && top == t.top && right == t.right && bottom == t.bottom; }
};
const Tiles WHOLE = { 0, 0, 19, 14 };
Tiles wanted[SAM_LISTS], current[SAM_LISTS];   // for the pending header; what the list says at last

const int kosBlend[] = { PVR_BLEND_ZERO, PVR_BLEND_ONE, PVR_BLEND_DESTCOLOR, PVR_BLEND_INVDESTCOLOR,
                         PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA };
const int kosFormat[] = { PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB1555, PVR_TXRFMT_ARGB4444 };
const pvr_list_t kosList[] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY };

// the store queues take 32 bytes at a time
inline void Submit(const void *from) {
    uint32_t *to = static_cast<uint32_t *>(pvr_dr_target());
    const uint32_t *f = static_cast<const uint32_t *>(from);
    to[0] = f[0]; to[1] = f[1]; to[2] = f[2]; to[3] = f[3];
    to[4] = f[4]; to[5] = f[5]; to[6] = f[6]; to[7] = f[7];
    pvr_dr_commit(to);
}

inline void Fill(pvr_vertex_t *out, const SamVertex &v, bool last) {
    out->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    out->x = v.x;
    out->y = v.y;
    out->z = v.z;
    out->u = v.u;
    out->v = v.v;
    out->argb = v.color;
    out->oargb = 0;
}

uint32_t spread[1024];        // twiddled: bits of x and y take turns

inline uint16_t Pack(unsigned r, unsigned g, unsigned b, unsigned a, SamFormat format) {
    switch (format) {
    case SAM_RGB565: return (r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3;
    case SAM_ARGB1555: return (a & 0x80) << 8 | (r & 0xf8) << 7 | (g & 0xf8) << 2 | b >> 3;
    default: return (a & 0xf0) << 8 | (r & 0xf0) << 4 | (g & 0xf0) | b >> 4;
    }
}

uint16_t *work;               // one texture on its way to video memory
int workBytes;

void Level(uint16_t *out, const uint32_t *abgr, int w, int h, SamFormat format, int shrink) {
    // `shrink` halvings, averaged
    const int ow = w >> shrink, oh = h >> shrink, box = 1 << shrink;
    const int small = ow < oh ? ow : oh, mask = small - 1;
    int bits = 0;
    while ((1 << bits) < small) ++bits;
    for (int y = 0; y < oh; ++y) for (int x = 0; x < ow; ++x) {
        unsigned r, g, b, a;
        if (!shrink) {
            const uint32_t p = abgr[y * w + x];
            r = p & 0xff; g = p >> 8 & 0xff; b = p >> 16 & 0xff; a = p >> 24;
        } else {
            r = g = b = a = 0;
            const uint32_t *row = abgr + ((y << shrink) * w) + (x << shrink);
            for (int j = 0; j < box; ++j, row += w) for (int i = 0; i < box; ++i) {
                const uint32_t p = row[i];
                r += p & 0xff; g += p >> 8 & 0xff; b += p >> 16 & 0xff; a += p >> 24;
            }
            r >>= 2 * shrink; g >>= 2 * shrink; b >>= 2 * shrink; a >>= 2 * shrink;
        }
        const unsigned block = (ow > oh ? x >> bits : y >> bits) << (2 * bits);
        out[block + (spread[y & mask] | spread[x & mask] << 1)] = Pack(r, g, b, a, format);
    }
}

}

void SamB_Init() {
    static bool done = false;
    if (done) return;
    done = true;
    pvr_init_params_t params = pvr_default_params;
    params.opb_sizes[PVR_LIST_OP_MOD] = PVR_BINSIZE_0;
    params.opb_sizes[PVR_LIST_TR_MOD] = PVR_BINSIZE_0;
    params.opb_sizes[PVR_LIST_PT_POLY] = PVR_BINSIZE_16;
    params.vertex_buf_size = Sam_KeptPlayers() > 1 ? VERTEX_MEMORY_SPLIT : VERTEX_MEMORY;
    params.autosort_disabled = 1;      // the engine draws blended surfaces in order
    params.opb_overflow_count = 2;
    vid_set_mode(DM_640x480, PM_RGB565);
    pvr_init(&params);
    PVR_SET(PVR_PT_ALPHA_REF, 0x80);
    pvr_set_zclip(1e-9f);              // the sky in mirrors is that far away, see Depths
    // the chip drops back sides and, with them, what is smaller than this: nearly nothing
    const union { float f; uint32_t i; } smallest = { 0.001f };
    PVR_SET(PVR_OBJECT_CLIP, smallest.i);
    for (int i = 0; i < 1024; ++i) for (int b = 0; b < 10; ++b) spread[i] |= (i >> b & 1) << (2 * b);
    printf("[SAM] video memory for textures: %d KB\n", static_cast<int>(pvr_mem_available() / 1024));
}

void SamB_BeginFrame() {
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    for (int i = 0; i < SAM_LISTS; ++i) {
        waiting[i].count = 0;
        current[i] = WHOLE;
    }
}

void SamB_State(SamList list, const SamState &s, const int *scissor, bool culling) {
    const int left = scissor[0] < 0 ? 0 : scissor[0], top = scissor[1] < 0 ? 0 : scissor[1];
    const int right = scissor[2] > 640 ? 640 : scissor[2], bottom = scissor[3] > 480 ? 480 : scissor[3];
    Tiles &t0 = wanted[list];
    if (right > left && bottom > top) {
        t0.left = left >> 5;
        t0.top = top >> 5;
        t0.right = (right - 1) >> 5;
        t0.bottom = (bottom - 1) >> 5;
    } else t0 = WHOLE;
    pvr_poly_cxt_t c;
    const SamTexture *t = s.textured ? SamR_GetTexture(s.texture) : NULL;
    if (t && t->data) {
        pvr_poly_cxt_txr(&c, kosList[list], kosFormat[t->format] | PVR_TXRFMT_TWIDDLED | (t->vq ? PVR_TXRFMT_VQ_ENABLE : 0), t->storedW, t->storedH, t->data, PVR_FILTER_BILINEAR);
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.txr.mipmap = t->mipmaps ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
        c.txr.mipmap_bias = PVR_MIPBIAS_0_75;    // floors seen from the side would get too soft
        c.txr.uv_clamp = s.clampU ? (s.clampV ? PVR_UVCLAMP_UV : PVR_UVCLAMP_U) : (s.clampV ? PVR_UVCLAMP_V : PVR_UVCLAMP_NONE);
        c.txr.alpha = PVR_TXRALPHA_ENABLE;
    } else pvr_poly_cxt_col(&c, kosList[list]);
    // most is done already
    c.gen.culling = !culling || !s.cull ? PVR_CULLING_NONE : s.cull > 0 ? PVR_CULLING_CCW : PVR_CULLING_CW;
    c.gen.alpha = list == SAM_OPAQUE ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
    c.gen.clip_mode = t0 == WHOLE ? PVR_USERCLIP_DISABLE : PVR_USERCLIP_INSIDE;
    c.depth.comparison = PVR_DEPTHCMP_GEQUAL;
    c.depth.write = s.depthWrite || list != SAM_BLENDED ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
    if (list == SAM_BLENDED) {
        c.blend.src = static_cast<decltype(c.blend.src)>(kosBlend[s.source]);
        c.blend.dst = static_cast<decltype(c.blend.dst)>(kosBlend[s.target]);
    }
    pvr_poly_compile(&pending[list], &c);
    headerPending[list] = true;              // batches without a visible triangle cost nothing
}

// The chip keeps the part of the screen until the next one is named.
static void PutTiles(SamList list) {
    const Tiles &t = wanted[list];
    if (t == WHOLE || t == current[list]) return;
    current[list] = t;
    uint32_t line[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, t.left, t.top, t.right, t.bottom };
    if (list == SAM_OPAQUE) Submit(line);
    else if (pvr_vertex_t *to = waiting[list].Next()) memcpy(to, line, 32);
}

void SamB_Strip(SamList list, const SamVertex *const *v, int count) {
    if (headerPending[list]) PutTiles(list);
    if (list == SAM_OPAQUE) {
        if (headerPending[list]) {
            Submit(&pending[list]);
            headerPending[list] = false;
        }
        uint32_t at = pvr_dr_addr;
        for (int i = 0; i < count; ++i) {
            at ^= 32;
            pvr_vertex_t *out = reinterpret_cast<pvr_vertex_t *>(at);
            Fill(out, *v[i], i == count - 1);
            sq_flush(out);
        }
        pvr_dr_addr = at;
        return;
    }
    Buffer &b = waiting[list];
    if (headerPending[list]) {
        pvr_vertex_t *h = b.Next();
        if (!h) return;
        memcpy(h, &pending[list], 32);
        headerPending[list] = false;
    }
    for (int i = 0; i < count; ++i) {
        pvr_vertex_t *out = b.Next();
        if (!out) return;
        Fill(out, *v[i], i == count - 1);
    }
}

namespace {

// Where the vertices go: to the tile accelerator or to the list that waits. The
// address stays in a register, the one of KallistiOS is a variable.
struct Direct {
    uint32_t at;
    Direct() : at(pvr_dr_addr) {}
    ~Direct() { pvr_dr_addr = at; }
    uint32_t *Begin() { return reinterpret_cast<uint32_t *>(at ^= 32); }
    void End() { sq_flush(reinterpret_cast<void *>(at)); }
};
struct Later {
    uint32_t at;
    uint32_t *Begin() { return reinterpret_cast<uint32_t *>(at += 32); }
    void End() {}
};

struct Corners {
    const char *screen;        // SamPoint
    const uint16_t *points;
    const float *uv;
    const uint32_t *colors;
};

template <class Target, bool textured, bool colored>
inline void PutCorner(Target &target, const Corners &c, unsigned i, uint32_t flags, uint32_t one) {
    // copied as integers: these can be reached with an offset, floats cannot
    typedef uint32_t __attribute__((may_alias)) Raw;
    const Raw *p = reinterpret_cast<const Raw *>(c.screen + c.points[i] * sizeof(SamPoint));
    Raw *out = target.Begin();
    const uint32_t x = p[0], y = p[1], z = p[2];
    if (colored) one = SamArgb(c.colors[i]);
    out[0] = flags;
    out[1] = x;
    out[2] = y;
    out[3] = z;
    if (textured) {
        const Raw *t = reinterpret_cast<const Raw *>(c.uv) + i * 2;
        const uint32_t u = t[0], v = t[1];
        out[4] = u;
        out[5] = v;
    } else out[4] = out[5] = 0;
    out[6] = one;
    out[7] = 0;
    target.End();
}

template <class Target, bool textured, bool colored>
__attribute__((noinline)) void PutStrip(Target &to, const Corners &from, const uint16_t *k, int count, uint32_t one) {
    Target target = to;
    const Corners c = from;
    const uint32_t flags = PVR_CMD_VERTEX;
    for (--count; count > 0; --count) PutCorner<Target, textured, colored>(target, c, *k++, flags, one);
    PutCorner<Target, textured, colored>(target, c, *k, PVR_CMD_VERTEX_EOL, one);
    to.at = target.at;
}

// Cuts the back sides off both ends of a strip, returns how many corners are left.
// The chip drops those in between; but all it gets takes room in the vertex memory.
inline int Facing(const SamStrips &s, const uint16_t *&strip, int count) {
    const SamPoint *a = &s.screen[s.points[strip[0]]], *b = &s.screen[s.points[strip[1]]];
    float sign = s.cull > 0 ? 1.0f : -1.0f;
    float ax = a->x, ay = a->y, bx = b->x, by = b->y;
    int first = -1, last = 0;
    for (int i = 0; i < count - 2; ++i) {
        const SamPoint *c = &s.screen[s.points[strip[i + 2]]];
        const float cx = c->x, cy = c->y;
        if (((bx - ax) * (cy - ay) - (by - ay) * (cx - ax)) * sign > 0) {
            if (first < 0) first = i;
            last = i;
        }
        sign = -sign;
        ax = bx, ay = by, bx = cx, by = cy;
    }
    if (first < 0) return 0;
    first &= ~1;               // else the strip would turn the other way
    strip += first;
    return last - first + 3;
}

template <class Target>
void PutStrips(Target &target, const SamStrips &s, const pvr_poly_hdr_t *header) {
    const Corners c = { reinterpret_cast<const char *>(s.screen), s.points, s.texcoords, s.colors };
    void (*const put)(Target &, const Corners &, const uint16_t *, int, uint32_t) =
        s.texcoords ? (s.colors ? PutStrip<Target, true, true> : PutStrip<Target, true, false>)
                    : (s.colors ? PutStrip<Target, false, true> : PutStrip<Target, false, false>);
    int triangles = 0, drawn = 0;
    for (const uint16_t *k = s.strips; k < s.end; ) {
        int count = *k++;
        const uint16_t *strip = k;
        k += count;
        triangles += count - 2;
        if (s.outside) {
            unsigned all = 0xff;
            for (const uint16_t *i = strip; i < k; ++i) all &= s.screen[s.points[*i]].outcode;
            if (all) continue;
        }
        if (s.cull) {
            count = Facing(s, strip, count);
            if (!count) continue;
        }
        drawn += count - 2;
        if (header) {
            uint32_t *to = target.Begin();
            const uint32_t *f = reinterpret_cast<const uint32_t *>(header);
            for (int i = 0; i < 8; ++i) to[i] = f[i];
            target.End();
            header = NULL;
        }
        put(target, c, strip, count, s.one);
    }
    samStats.triangles += triangles;
    samStats.drawn += drawn;
}

}

void SamB_Strips(SamList list, const SamStrips &s) {
    PutTiles(list);
    if (list == SAM_OPAQUE) {
        Direct direct;
        PutStrips(direct, s, &pending[list]);
    } else {
        Buffer &b = waiting[list];
        if (!b.Room(s.end - s.strips + 1)) return;
        Later later = { reinterpret_cast<uint32_t>(b.data + b.count) - 32 };
        PutStrips(later, s, &pending[list]);
        b.count = reinterpret_cast<pvr_vertex_t *>(later.at + 32) - b.data;
    }
    headerPending[list] = false;
}

void SamB_EndFrame(uint32_t background) {
    pvr_set_bg_color((background >> 16 & 0xff) / 255.0f, (background >> 8 & 0xff) / 255.0f, (background & 0xff) / 255.0f);
    pvr_list_finish();
    static const SamList order[] = { SAM_BLENDED, SAM_CUTOUT };
    for (int k = 0; k < 2; ++k) {
        const Buffer &b = waiting[order[k]];
        if (!b.count) continue;
        pvr_list_begin(kosList[order[k]]);
        for (int i = 0; i < b.count; ++i) Submit(&b.data[i]);
        pvr_list_finish();
    }
    pvr_scene_finish();
}

bool SamB_Upload(SamTexture &t, const uint32_t *abgr, int w, int h, SamFormat format) {
    if (w < 8 || h < 8 || w > 1024 || h > 1024) {
        // the smallest texture has 8 x 8 pixels: repeat smaller ones
        static uint32_t larger[8 * 1024];
        const int lw = w < 8 ? 8 : w, lh = h < 8 ? 8 : h;
        if (w < 1 || h < 1 || lw * lh > 8 * 1024) {
            printf("[SAM] no texture of %d x %d\n", w, h);
            return true;  // stays white, throwing others out would not help
        }
        for (int y = 0; y < lh; ++y) for (int x = 0; x < lw; ++x) larger[y * lw + x] = abgr[(y * h / lh) * w + x * w / lw];
        return SamB_Upload(t, larger, lw, lh, format);
    }
    int shrink = 0;
    while ((w >> shrink) * (h >> shrink) > samLargestTexture && (w >> shrink) > 8 && (h >> shrink) > 8) ++shrink;
    const size_t bytes = (w >> shrink) * (h >> shrink) * 2;
    if (!t.data) {
        t.data = pvr_mem_malloc(bytes);
        if (!t.data) return false;
        t.bytes = bytes;
        t.storedW = w >> shrink;
        t.storedH = h >> shrink;
    }
    if (workBytes < static_cast<int>(bytes)) {
        free(work);
        work = static_cast<uint16_t *>(memalign(32, bytes));
        workBytes = work ? bytes : 0;
        if (!work) return false;
    }
    Level(work, abgr, w, h, format, shrink);
    pvr_txr_load(work, static_cast<pvr_ptr_t>(t.data), bytes);
    return true;
}

bool SamB_UploadPacked(SamTexture &t, const SamPacked *p) {
    size_t bytes = p->bytes;
    if (p->mipmaps && p->w > 128 && pvr_mem_available() < SPARE_MEMORY) {
        // little room left: without the largest level, which comes last
        t.w = t.h = t.storedW = t.storedH = p->w / 2;
        bytes = (2048 + (t.w * t.h - 1) / 3 + 1 + 31) & ~31;
    }
    t.data = pvr_mem_malloc(bytes);
    if (!t.data) return false;
    t.bytes = bytes;
    pvr_txr_load(p + 1, static_cast<pvr_ptr_t>(t.data), bytes);
    return true;
}

void SamB_Free(SamTexture &t) { pvr_mem_free(static_cast<pvr_ptr_t>(t.data)); }
#endif
