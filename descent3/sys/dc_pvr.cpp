// The PowerVR2 behind gr_port.h.
//
// Opaque polygons go to the tile accelerator at once. Cutouts and everything
// see-through wait in main memory until the opaque list is closed; the
// see-through ones are drawn in the order they came, as on the PC.
//
// The PVR has one depth buffer and cannot clear it in the middle of a picture.
// So every "clear" starts a new epoch: from then on 1/w is multiplied by
// kEpoch once more, which puts everything in front of what was drawn before.
// Flat pictures get the nearest depth of the epoch.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include <kos.h>
#include <dc/pvr.h>
#include <dc/sq.h>

#include "bitmap.h"
#include "gr_port.h"
#include "lightmap.h"
#include "log.h"
#include "mem.h"
#include "pack.h"
#include "port.h"
#include "renderer.h"

int gr_Waiting, gr_Lost; // bytes for what waits for its list; polygons without room

namespace {
constexpr float kEpoch = 1024.0f, kTop = 12.0f;
constexpr uint32_t kNoState = 0xffffffff;

struct Slot {
  pvr_ptr_t mem;    // from pvr_mem_malloc
  uint32_t tcw;     // texture control word
  uint32_t bytes;
  int frame;        // last use
  int16_t pack;     // the entry of d3.pak it was made from
  float us, vs;     // part of the texture that is the picture
  uint8_t size;     // the size bits of the TSP word
  bool opaque4444;
};
Slot *Bm, *Lm;
int Frame, Uploads;
bool Up, InScene, Overlaid, Tested;
float Mul = 1.0f;
bool ClearDue = false;
uint32_t Background;
uint32_t OpState[3];
float FogDummy;

struct Header { uint32_t isp, tsp, tcw; };
bool operator==(const Header &a, const Header &b) { return a.isp == b.isp && a.tsp == b.tsp && a.tcw == b.tcw; }

// What waits for its list: words "kNoState, isp, tsp, tcw" and strips "n, n * 6 words".
// In small pieces, which also fit between other things when memory is short.
// What a big fight needed is given back when it is over.
class Waiting {
  static constexpr uint32_t kWords = 1020; // 4 KB with the head and that of malloc
  static constexpr int kPatience = 60;     // pictures
  struct Chunk { Chunk *next; uint32_t used, w[kWords]; };
  Chunk *m_first = nullptr, *m_now = nullptr;
  int m_idle = 0;
  Header m_state{};
  bool m_any = false;

public:
  uint32_t *strip(const Header &h, int n) {
    const uint32_t need = 1 + n * 6 + 4;
    if (need > kWords)
      return nullptr;
    if (!m_now || m_now->used + need > kWords) {
      Chunk *c = m_now ? m_now->next : m_first;
      if (!c) {
        c = (Chunk *)malloc(sizeof(Chunk));
        if (!c) {
          gr_Lost++;
          return nullptr;
        }
        gr_Waiting += sizeof(Chunk);
        c->next = nullptr;
        (m_now ? m_now->next : m_first) = c;
      }
      c->used = 0;
      m_now = c;
    }
    uint32_t *p = m_now->w + m_now->used;
    if (!m_any || !(m_state == h)) {
      *p++ = kNoState, *p++ = h.isp, *p++ = h.tsp, *p++ = h.tcw;
      m_state = h;
      m_any = true;
    }
    *p++ = n;
    m_now->used = p + n * 6 - m_now->w;
    return p;
  }
  void send(uint32_t cmd);
  void clear() {
    Chunk *&rest = m_now ? m_now->next : m_first;
    if (!rest) {
      m_idle = 0;
    } else if (++m_idle > kPatience) {
      m_idle = 0;
      Chunk *c = rest;
      rest = nullptr;
      while (c) {
        Chunk *next = c->next;
        free(c);
        gr_Waiting -= sizeof(Chunk);
        c = next;
      }
    }
    m_now = nullptr;
    m_any = false;
  }
  bool empty() const { return !m_any; }
};
Waiting Cutouts, Clear;

inline uint32_t *Sq(unsigned n) { return (uint32_t *)(0xe0000000 | ((PVR_TA_INPUT & 0x03ffffff) + (n & 1) * 32)); }
unsigned SqN;

inline void SendHeader(uint32_t cmd, uint32_t isp, uint32_t tsp, uint32_t tcw) {
  uint32_t *d = Sq(SqN++);
  d[0] = cmd, d[1] = isp, d[2] = tsp, d[3] = tcw;
  d[4] = d[5] = d[6] = d[7] = 0;
  __asm__ __volatile__("pref @%0" : : "r"(d) : "memory");
}

inline void SendVertex(bool last, const uint32_t *v) {
  uint32_t *d = Sq(SqN++);
  d[0] = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
  d[1] = v[0], d[2] = v[1], d[3] = v[2], d[4] = v[3], d[5] = v[4], d[6] = v[5], d[7] = 0;
  __asm__ __volatile__("pref @%0" : : "r"(d) : "memory");
}

void Waiting::send(uint32_t cmd) {
  if (m_any)
    for (Chunk *c = m_first;; c = c->next) {
      const uint32_t *p = c->w, *end = c->w + c->used;
      while (p < end) {
        if (*p == kNoState) {
          SendHeader(p[1] >> 25 & 1 ? cmd : cmd & ~8u, p[1], p[2], p[3]);
          p += 4;
        }
        for (int n = *p++; n > 0; n--, p += 6)
          SendVertex(n == 1, p);
      }
      if (c == m_now)
        break;
    }
  clear();
}

constexpr uint32_t Command(int list) { return 0x80840000u | list << 24 | 8 | 2; } // textured, gouraud, packed colours

void Begin() {
  if (InScene)
    return;
  pvr_wait_ready();
  const uint32_t c = Background;
  pvr_set_bg_color((c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f);
  pvr_scene_begin();
  pvr_list_begin(PVR_LIST_OP_POLY);
  OpState[0] = OpState[1] = OpState[2] = kNoState;
  InScene = true;
}

// ------------------------------------------------------------ textures

int Log2(int n) {
  int b = 3;
  while ((8 << (b - 3)) < n)
    b++;
  return b;
}

// The slot whose picture was not on the screen for the longest time.
bool Evict() {
  Slot *worst = nullptr;
  for (int k = 0; k < 2; k++)
    for (int i = 0, n = k ? MAX_LIGHTMAPS : MAX_BITMAPS; i < n; i++) {
      Slot &s = (k ? Lm : Bm)[i];
      if (s.mem && s.frame < Frame - 2 && (!worst || s.frame < worst->frame))
        worst = &s;
    }
  if (!worst)
    return false;
  pvr_mem_free(worst->mem);
  worst->mem = nullptr;
  return true;
}

bool Room(Slot &s, uint32_t bytes, bool evict) {
  bytes = (bytes + 31) & ~31;
  if (s.mem && s.bytes == bytes)
    return true;
  if (s.mem)
    pvr_mem_free(s.mem);
  while (!(s.mem = pvr_mem_malloc(bytes)))
    if (!evict || !Evict())
      return false;
  s.bytes = bytes;
  return true;
}

bool Plain() { return gr_Gamma5[8] == 8 && gr_Gamma5[20] == 20; }

void Gamma(uint16_t *p, int n, int format) {
  if (Plain())
    return;
  for (; n > 0; n--, p++) {
    const uint32_t v = *p;
    if (format == PACK_565)
      *p = gr_Gamma5[v >> 11] << 11 | gr_Gamma8[(v >> 5 & 63) << 2] >> 2 << 5 | gr_Gamma5[v & 31];
    else if (format == PACK_1555)
      *p = (v & 0x8000) | gr_Gamma5[v >> 10 & 31] << 10 | gr_Gamma5[v >> 5 & 31] << 5 | gr_Gamma5[v & 31];
    else
      *p = (v & 0xf000) | gr_Gamma4[v >> 8 & 15] << 8 | gr_Gamma4[v >> 4 & 15] << 4 | gr_Gamma4[v & 15];
  }
}

const uint32_t kFormat[3] = {PVR_TXRFMT_ARGB1555, PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444};

inline uint32_t Address(pvr_ptr_t p) { return ((uint32_t)p & 0x7fffff) >> 3; }

alignas(32) uint8_t Buffer[32 * 1024];

bool UploadPack(Slot &s, const PackEntry *e, bool evict) {
  const int back = e->missingCodes() * 8; // the PVR looks for the code book from here on
  if (e->size > sizeof(Buffer) || !Room(s, e->size, evict))
    return false;
  if (!pack_Read(e->offset, Buffer, e->size))
    return false;
  Gamma((uint16_t *)Buffer, e->b & PACK_VQ ? (2048 - back) / 2 : e->size / 2, e->format());
  pvr_txr_load(Buffer, s.mem, (e->size + 31) & ~31);
  const int b = Log2(e->width()) - 3;
  s.size = b << 3 | b;
  s.us = s.vs = 1;
  s.opaque4444 = false;
  s.tcw = (e->b & PACK_MIPMAPS ? 1u << 31 : 0) | (e->b & PACK_VQ ? 1u << 30 : 0) | kFormat[e->format()] |
          Address((uint8_t *)s.mem - back);
  return true;
}

// Pixels of any size, line by line; the texture around them is a power of two.
bool UploadPixels(Slot &s, const uint16_t *p, int w, int h, int format, bool gamma) {
  const int bw = Log2(w), bh = Log2(h), tw = 1 << bw, th = 1 << bh;
  if (tw > 1024 || th > 1024 || !Room(s, tw * th * 2, true))
    return false;
  uint16_t *line = (uint16_t *)Buffer;
  uint8_t *to = (uint8_t *)s.mem;
  for (int y = 0; y < std::min(h + 1, th); y++) {
    memcpy(line, p + std::min(y, h - 1) * w, w * 2);
    if (gamma)
      Gamma(line, w, format);
    if (w < tw) { // the filter looks one pixel further
      line[w] = line[w - 1];
      memset(line + w + 1, 0, (tw - w - 1) * 2);
    }
    pvr_txr_load(line, to + y * tw * 2, tw * 2);
  }
  s.size = (bw - 3) << 3 | (bh - 3);
  s.us = (float)w / tw;
  s.vs = (float)h / th;
  s.tcw = kFormat[format] | 1u << 26 | Address(s.mem);
  return true;
}

bool InVideo(const void *p) { return ((uint32_t)p & 0xff000000) == 0xa4000000; }

Slot *BitmapSlot(int handle) {
  Slot &s = Bm[handle];
  bms_bitmap &b = GameBitmaps[handle];
  if (InVideo(b.data16)) { // it lives there, see grb_TextureMemory
    s.size = (Log2(b.width) - 3) << 3 | (Log2(b.height) - 3);
    s.us = s.vs = 1;
    s.opaque4444 = false;
    s.tcw = kFormat[b.format == BITMAP_FORMAT_4444 ? PACK_4444 : PACK_1555] | 1u << 26 | Address(b.data16);
    return &s;
  }
  if (!s.mem || (b.flags & (BF_CHANGED | BF_BRAND_NEW | BF_NOT_RESIDENT))) {
    bm_w(handle, 0); // pages it in
    b.flags &= ~(BF_CHANGED | BF_BRAND_NEW);
    Uploads++;
    const PackEntry *e = bm_PackEntry(handle);
    if (e && !b.data16) {
      if (!(s.mem && s.pack == b.pack) && !UploadPack(s, e, true))
        return nullptr;
      s.pack = b.pack;
    } else {
      const uint16_t *p = bm_data(handle, 0);
      const bool is4444 = b.format == BITMAP_FORMAT_4444;
      if (!p || !UploadPixels(s, p, b.width, b.height, is4444 ? PACK_4444 : PACK_1555, true))
        return nullptr;
      s.opaque4444 = is4444 && (b.flags & BF_MIPMAPPED);
      s.pack = 0;
      // A picture from a file can be read again: the texture is enough.
      // bm_data does that.
      if (b.name[0] && !e) {
        mem_free(b.data16);
        b.data16 = nullptr;
        b.flags &= ~(BF_CHANGED | BF_BRAND_NEW);
      }
    }
  }
  s.frame = Frame;
  return &s;
}

Slot *LightmapSlot(int handle) {
  Slot &s = Lm[handle];
  bms_lightmap &l = GameLightmaps[handle];
  if (InVideo(l.data)) { // it lives there, see grb_TextureMemory
    const int bw = Log2(l.width) - 3, bh = Log2(l.height) - 3;
    s.size = bw << 3 | bh;
    s.tcw = PVR_TXRFMT_ARGB1555 | 1u << 26 | Address(l.data);
    s.us = (float)l.square_res / l.width;
    s.vs = (float)l.square_res / l.height;
    l.flags &= ~(LF_CHANGED | LF_BRAND_NEW);
    return &s;
  }
  if (!s.mem || (l.flags & (LF_CHANGED | LF_BRAND_NEW))) {
    l.flags &= ~(LF_CHANGED | LF_BRAND_NEW);
    Uploads++;
    if (!UploadPixels(s, l.data, l.width, l.height, PACK_1555, false))
      return nullptr;
    s.us *= (float)l.square_res / l.width;
    s.vs *= (float)l.square_res / l.height;
  }
  s.frame = Frame;
  return &s;
}
} // namespace

// Lightmaps are changed by moving lights all the time. Their only copy is a
// texture in video memory, which the engine reads and writes 16 bits at a time.
uint16_t *grb_TextureMemory(int w, int h) {
  if (!Up || w < 8 || h < 8 || (w & (w - 1)) || (h & (h - 1)))
    return nullptr;
  void *p;
  while (!(p = pvr_mem_malloc(w * h * 2)))
    if (!Evict())
      return nullptr;
  return (uint16_t *)(((uint32_t)p & 0x7fffff) | 0xa4000000);
}
bool grb_FreeTextureMemory(uint16_t *p) {
  if (!InVideo(p))
    return false;
  pvr_wait_ready();
  pvr_mem_free((pvr_ptr_t)p);
  return true;
}

void grb_Preload(int handle) {
  const PackEntry *e = bm_PackEntry(handle);
  if (!Up || !e || GameBitmaps[handle].data16)
    return;
  Slot &s = Bm[handle];
  if (s.mem && s.pack == GameBitmaps[handle].pack)
    return;
  s.pack = 0;
  if (UploadPack(s, e, false)) {
    s.pack = GameBitmaps[handle].pack;
    GameBitmaps[handle].flags &= ~(BF_CHANGED | BF_BRAND_NEW);
    s.frame = Frame;
  }
}

int grb_Init(int, int) {
  if (Up)
    return 1;
  Bm = (Slot *)calloc(MAX_BITMAPS, sizeof(Slot));
  Lm = (Slot *)calloc(MAX_LIGHTMAPS, sizeof(Slot));
  pvr_init_params_t params = {};
  params.opb_sizes[PVR_LIST_OP_POLY] = PVR_BINSIZE_32;
  params.opb_sizes[PVR_LIST_TR_POLY] = PVR_BINSIZE_32;
  params.opb_sizes[PVR_LIST_PT_POLY] = PVR_BINSIZE_16;
  params.vertex_buf_size = 640 * 1024;
  params.autosort_disabled = 1;
  params.opb_overflow_count = 2;
  if (pvr_init(&params) < 0)
    return 0;
  pvr_set_zclip(0.000001f);
  PVR_SET(PVR_PT_ALPHA_REF, 0x60); // KOS leaves it at 255, which thins out filtered cutouts
  Up = true;
  LOG_INFO.printf("Video memory for textures: %d KB", (int)(pvr_mem_available() / 1024));
  return 1;
}
void grb_Close() {}
int grb_Uploads() {
  const int n = Uploads;
  Uploads = 0;
  return n;
}
void grb_ForgetTextures() {
  if (!Up)
    return;
  if (InScene)
    grb_Flip();
  pvr_wait_ready();
  for (int k = 0; k < 2; k++)
    for (int i = 0, n = k ? MAX_LIGHTMAPS : MAX_BITMAPS; i < n; i++) {
      Slot &s = (k ? Lm : Bm)[i];
      if (s.mem)
        pvr_mem_free(s.mem);
      s.mem = nullptr;
    }
}
void grb_FreeTexture(int handle, bool lightmap) {
  if (Up)
    (lightmap ? Lm : Bm)[handle].frame = -1000; // goes first when room is needed
}

// ------------------------------------------------------------- drawing

void grb_ClearZ() {
  // Only noted: the menus clear for every line of text, and a dozen epochs is all a float has
  ClearDue = Tested || Overlaid;
}

void grb_ClearColor(uint32_t rgb) {
  if (!InScene) {
    Background = rgb;
    return;
  }
  const uint32_t c = 0xff000000 | rgb;
  const GrVertex v[4] = {{0, 0, 1, 0, 0, c}, {640, 0, 1, 0, 0, c}, {640, 480, 1, 0, 0, c}, {0, 480, 1, 0, 0, c}};
  const GrState st{-1, false, GRB_OPAQUE, false, false, false, WT_CLAMP, false, false};
  Tested = true;
  grb_Fan(st, v, 4);
  grb_ClearZ();
}

extern int test_ListFrame;
static void ListFan(const GrState &st, const GrVertex *v, int n) {
  const char *name = st.tex < 0 ? "-" : st.lightmap ? "lightmap" : GameBitmaps[st.tex].name;
  uint32_t texel = 0;
  if (st.tex >= 0 && st.lightmap && GameLightmaps[st.tex].data)
    texel = GameLightmaps[st.tex].data[GameLightmaps[st.tex].width * 2 + 2];
  printf("[FAN] %d %s tex %d %04x blend %d cut %d z %d%d ov %d same %d argb %08x (%d %d) z %.6f uv %.3f %.3f n %d\n", InScene,
         name, st.tex, (unsigned)texel, st.blend, st.cutout, st.ztest, st.zwrite, st.overlay, st.same, (unsigned)v->argb,
         (int)v->x, (int)v->y, v->z, v->u, v->v, n);
}

void grb_Fan(const GrState &st, const GrVertex *v, int n) {
  if (n < 3 || !Up)
    return;
  if (st.blend == GRB_ALPHA || st.blend == GRB_ADD) {
    uint32_t alpha = 0; // the effects of the menus send thousands that nobody sees
    for (int i = 0; i < n; i++)
      alpha |= v[i].argb;
    if (!(alpha >> 24))
      return;
  }
  if (test_ListFrame == 1)
    ListFan(st, v, n);
  Header h;
  float us = 1, vs = 1;
  h.isp = 1u << 23;
  h.tsp = 2u << 22 | 3u << 6; // no fog, texture times colour with both alphas
  h.tcw = 0;
  const bool see = st.blend != GRB_OPAQUE;
  bool ignoreAlpha = false;
  if (st.tex >= 0) {
    const Slot *s = st.lightmap ? LightmapSlot(st.tex) : BitmapSlot(st.tex);
    if (!s)
      return;
    h.isp |= 1u << 25;
    h.tcw = s->tcw;
    h.tsp |= s->size | (st.filter ? 2u << 12 : 0);
    us = s->us, vs = s->vs;
    if (st.wrap != WT_WRAP)
      h.tsp |= 1u << 16;
    if (st.wrap == WT_CLAMP)
      h.tsp |= 1u << 15;
    ignoreAlpha = s->opaque4444;
  }
  Begin();
  if (see || st.cutout)
    h.tsp |= 1u << 20;
  if (ignoreAlpha)
    h.tsp |= 1u << 19;
  switch (st.blend) {
  case GRB_OPAQUE: h.tsp |= (st.cutout ? 4u << 29 | 5u << 26 : 1u << 29); break;
  case GRB_ALPHA: h.tsp |= 4u << 29 | 5u << 26; break;
  case GRB_ADD: h.tsp |= 4u << 29 | 1u << 26; break;
  case GRB_MODULATE: h.tsp |= 2u << 29; break;
  }
  if (ClearDue && (st.ztest || !see)) { // flat translucent ones lie in the order they come anyway
    ClearDue = false;
    if (Mul < 1e30f)
      Mul *= kEpoch;
    Tested = Overlaid = false;
  }
  uint32_t depth = PVR_DEPTHCMP_GEQUAL;
  bool write = st.zwrite;
  float flat = 0;
  if (!st.ztest) {
    if (!see && !st.cutout && !Tested && !Overlaid) {
      // a backdrop: what comes later covers it. Opaque pixels always leave their depth.
      depth = PVR_DEPTHCMP_ALWAYS;
      flat = 2e-6f;
    } else {
      flat = kTop * Mul;
      write = !see;
      Overlaid = true;
    }
  } else {
    Tested = true;
    if (st.same)
      depth = PVR_DEPTHCMP_EQUAL;
  }
  h.isp |= depth << 29 | (write ? 0 : 1u << 26);

  uint32_t buffer[6];
  uint32_t *to = nullptr;
  const uint32_t cmd = Command(PVR_LIST_OP_POLY) & (st.tex >= 0 ? ~0u : ~8u);
  if (see || st.cutout) {
    to = (see ? Clear : Cutouts).strip(h, n);
    if (!to)
      return;
  } else if (OpState[0] != h.isp || OpState[1] != h.tsp || OpState[2] != h.tcw) {
    OpState[0] = h.isp, OpState[1] = h.tsp, OpState[2] = h.tcw;
    SendHeader(cmd, h.isp, h.tsp, h.tcw);
  }
  // a fan as a strip: 0, 1, n-1, 2, n-2 ...
  for (int i = 0, lo = 1, hi = n - 1; i < n; i++) {
    const GrVertex &p = v[i == 0 ? 0 : i & 1 ? lo++ : hi--];
    float *f = (float *)(to ? to : buffer);
    f[0] = p.x, f[1] = p.y, f[2] = flat != 0 ? flat : p.z * Mul, f[3] = p.u * us, f[4] = p.v * vs;
    ((uint32_t *)f)[5] = p.argb;
    if (to)
      to += 6;
    else
      SendVertex(i == n - 1, buffer);
  }
}

void grb_Flip() {
  Begin();
  pvr_list_finish();
  if (Cutouts.empty()) {
    Cutouts.clear();
  } else {
    pvr_list_begin(PVR_LIST_PT_POLY);
    Cutouts.send(Command(PVR_LIST_PT_POLY));
    pvr_list_finish();
  }
  if (Clear.empty()) {
    Clear.clear();
  } else {
    pvr_list_begin(PVR_LIST_TR_POLY);
    Clear.send(Command(PVR_LIST_TR_POLY));
    pvr_list_finish();
  }
  pvr_scene_finish();
  InScene = Overlaid = Tested = ClearDue = false;
  Mul = 1;
  Background = 0;
  Frame++;
  extern void dc_Frame();
  dc_Frame();
}

void grb_ReadScreen(uint16_t *d, int w, int h) {
  pvr_wait_ready();
  const uint16_t *s = (const uint16_t *)(0xa5000000 | (*(volatile uint32_t *)0xa05f8050 & 0x7fffff));
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const uint32_t c = x < 640 && y < 480 ? s[y * 640 + x] : 0;
      d[y * w + x] = 0x8000 | (c >> 1 & 0x7fe0) | (c & 31);
    }
}
