// Plain software rasteriser for the host build. Immediate, slow and simple: it
// exists to look at pictures and to find crashes without a Dreamcast.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "bitmap.h"
#include "gr_port.h"
#include "lightmap.h"
#include "renderer.h"

static int W, H, Frame;
static std::vector<uint32_t> Fb, Shown;
static std::vector<float> Zb;
extern void host_FrameDone(int frame);
extern bool host_FrameWanted(int frame);

int grb_Init(int w, int h) {
  W = w, H = h;
  Fb.assign(w * h, 0);
  Shown = Fb;
  Zb.assign(w * h, 0);
  return 1;
}
void grb_Close() {}
void grb_ClearColor(uint32_t rgb) {
  std::fill(Fb.begin(), Fb.end(), rgb);
  grb_ClearZ();
}
void grb_ClearZ() { std::fill(Zb.begin(), Zb.end(), 0.0f); }
void grb_ForgetTextures() {}
void grb_FreeTexture(int, bool) {}
void grb_Preload(int) {}
uint16_t *grb_LightmapMemory(int, int) { return nullptr; }
bool grb_FreeLightmapMemory(uint16_t *) { return false; }
int grb_Uploads() { return 0; }

void host_SavePicture(const char *name) {
  FILE *f = fopen(name, "wb");
  if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (uint32_t c : Shown) {
    fputc(c >> 16, f), fputc(c >> 8, f), fputc(c, f);
  }
  fclose(f);
}

void grb_Flip() {
  Shown = Fb;
  // the console does not keep the old picture either
  std::fill(Fb.begin(), Fb.end(), 0);
  host_FrameDone(++Frame);
}

void grb_ReadScreen(uint16_t *d, int w, int h) {
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint32_t c = (x < W && y < H) ? Shown[y * W + x] : 0;
      d[y * w + x] = 0x8000 | ((c >> 9) & 0x7c00) | ((c >> 6) & 0x3e0) | ((c >> 3) & 0x1f);
    }
}

namespace {
struct Tex {
  const uint16_t *data;
  int w, h, pitchW; // w,h of the used part; pitchW,pitchW of the square texture
  bool is4444, opaque4444, lm;
};
struct Col { float r, g, b, a; };

Col Texel(const Tex &t, int x, int y) {
  if (x >= t.w || y >= t.h) return {0, 0, 0, 0};
  uint16_t p = t.data[y * t.w + x];
  if (t.is4444)
    return {gr_Gamma4[(p >> 8) & 15] / 15.f, gr_Gamma4[(p >> 4) & 15] / 15.f, gr_Gamma4[p & 15] / 15.f,
            t.opaque4444 ? 1.f : (p >> 12) / 15.f};
  return {gr_Gamma5[(p >> 10) & 31] / 31.f, gr_Gamma5[(p >> 5) & 31] / 31.f, gr_Gamma5[p & 31] / 31.f,
          (p & 0x8000) ? 1.f : 0.f};
}

int WrapC(int i, int n, bool clamp) {
  if (clamp) return std::clamp(i, 0, n - 1);
  return ((i % n) + n) % n;
}

Col Sample(const Tex &t, float u, float v, const GrState &st) {
  const bool cu = st.wrap != WT_WRAP, cv = st.wrap == WT_CLAMP;
  const int tw = t.lm ? t.pitchW : t.w, th = t.lm ? t.pitchW : t.h;
  float fu = u * tw, fv = v * th;
  if (!st.filter) return Texel(t, WrapC((int)floorf(fu), tw, cu), WrapC((int)floorf(fv), th, cv));
  fu -= .5f, fv -= .5f;
  int x = (int)floorf(fu), y = (int)floorf(fv);
  float ax = fu - x, ay = fv - y;
  int x1 = WrapC(x + 1, tw, cu), y1 = WrapC(y + 1, th, cv);
  x = WrapC(x, tw, cu), y = WrapC(y, th, cv);
  Col a = Texel(t, x, y), b = Texel(t, x1, y), c = Texel(t, x, y1), d = Texel(t, x1, y1);
  auto mix = [&](float p, float q, float r, float s) {
    return (p * (1 - ax) + q * ax) * (1 - ay) + (r * (1 - ax) + s * ax) * ay;
  };
  return {mix(a.r, b.r, c.r, d.r), mix(a.g, b.g, c.g, d.g), mix(a.b, b.b, c.b, d.b), mix(a.a, b.a, c.a, d.a)};
}

void Tri(const GrState &st, const Tex *tex, const GrVertex &a, const GrVertex &b, const GrVertex &c) {
  float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
  if (fabsf(area) < 1e-6f) return;
  int x0 = std::max(0, (int)floorf(std::min({a.x, b.x, c.x}))), x1 = std::min(W - 1, (int)ceilf(std::max({a.x, b.x, c.x})));
  int y0 = std::max(0, (int)floorf(std::min({a.y, b.y, c.y}))), y1 = std::min(H - 1, (int)ceilf(std::max({a.y, b.y, c.y})));
  const float inv = 1 / area;
  auto ch = [](const GrVertex &v, int s) { return ((v.argb >> s) & 255) / 255.f; };
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) {
      float px = x + .5f, py = y + .5f;
      float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * inv;
      float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * inv;
      float w2 = 1 - w0 - w1;
      if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
      float z = w0 * a.z + w1 * b.z + w2 * c.z;
      int i = y * W + x;
      if (st.ztest && z < Zb[i] * (st.overlay ? 0.99995f : 1.f)) continue;
      if (st.same && z > Zb[i] * 1.001f) continue;
      float k = 1 / z;
      auto per = [&](float p, float q, float r) { return (w0 * p * a.z + w1 * q * b.z + w2 * r * c.z) * k; };
      Col s{per(ch(a, 16), ch(b, 16), ch(c, 16)), per(ch(a, 8), ch(b, 8), ch(c, 8)), per(ch(a, 0), ch(b, 0), ch(c, 0)),
            per(ch(a, 24), ch(b, 24), ch(c, 24))};
      if (tex) {
        Col t = Sample(*tex, per(a.u, b.u, c.u), per(a.v, b.v, c.v), st);
        if (st.cutout && t.a < .5f) continue;
        s.r *= t.r, s.g *= t.g, s.b *= t.b, s.a *= t.a;
      }
      uint32_t d = Fb[i];
      float dr = ((d >> 16) & 255) / 255.f, dg = ((d >> 8) & 255) / 255.f, db = (d & 255) / 255.f;
      switch (st.blend) {
      case GRB_OPAQUE: break;
      case GRB_ALPHA:
        s.r = s.r * s.a + dr * (1 - s.a), s.g = s.g * s.a + dg * (1 - s.a), s.b = s.b * s.a + db * (1 - s.a);
        break;
      case GRB_ADD: s.r = s.r * s.a + dr, s.g = s.g * s.a + dg, s.b = s.b * s.a + db; break;
      case GRB_MODULATE: s.r *= dr, s.g *= dg, s.b *= db; break;
      }
      auto q = [](float f) { return (uint32_t)(std::clamp(f, 0.f, 1.f) * 255 + .5f); };
      Fb[i] = q(s.r) << 16 | q(s.g) << 8 | q(s.b);
      if (st.zwrite) Zb[i] = z;
    }
}
} // namespace

void grb_Fan(const GrState &st, const GrVertex *v, int n) {
  static int last = -1;
  static bool wanted;
  if (last != Frame) last = Frame, wanted = host_FrameWanted(Frame + 1);
  if (!wanted) return;
  Tex t;
  if (st.tex >= 0) {
    if (st.lightmap) {
      auto &l = GameLightmaps[st.tex];
      l.flags &= ~(LF_CHANGED | LF_BRAND_NEW);
      t = {lm_data(st.tex), l.width, l.height, l.square_res, false, false, true};
    } else {
      t.data = bm_data(st.tex, 0);
      auto &b = GameBitmaps[st.tex];
      b.flags &= ~(BF_CHANGED | BF_BRAND_NEW);
      t.w = b.width, t.h = b.height, t.pitchW = b.width;
      t.is4444 = b.format == BITMAP_FORMAT_4444;
      t.opaque4444 = t.is4444 && (b.flags & BF_MIPMAPPED);
      t.lm = false;
    }
    if (!t.data) return;
  }
  for (int i = 2; i < n; i++)
    Tri(st, st.tex >= 0 ? &t : nullptr, v[0], v[i - 1], v[i]);
}
