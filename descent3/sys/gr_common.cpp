// Replacement for renderer/HardwareOpenGL.cpp: same interface, but vertices are
// transformed, clipped, lit and fogged here and handed to grb_* as screen fans.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include "3d.h"
#include "HardwareInternal.h"
#include "NewBitmap.h"
#include "application.h"
#include "bitmap.h"
#include "config.h"
#include "gr_port.h"
#include "grdefs.h"
#include "linux/lnxapp.h"
#include "lightmap.h"
#include "log.h"
#include "pserror.h"
#include "renderer.h"

int Bump_map = 0;
int Bumpmap_ready = 0;
float Z_bias = 0.0f;
uint8_t Renderer_close_flag = 0;
extern uint8_t Renderer_initted;
renderer_type Renderer_type = RENDERER_OPENGL;
struct SDL_Window;
SDL_Window *GSDLWindow = nullptr;

extern int gpu_last_frame_polys_drawn, gpu_last_frame_verts_processed, gpu_last_uploaded;
extern float gpu_Alpha_multiplier;
extern rendering_state gpu_state;
extern renderer_preferred_state gpu_preferred_state;

uint8_t gr_Gamma8[256], gr_Gamma5[32], gr_Gamma4[16];

namespace {
constexpr float kNear = 0.1f;

float Mat[4][4];    // row vectors: out = pos * Mat; x,y in pixels*w, z = view depth, w
bool Passthru = true;
float VpX0, VpY0, VpX1, VpY1; // clip rectangle of the 3D view
bool VpWhole = true;
float ModelView[4][4], Projection[4][4];
int VpL, VpT, VpW, VpH;
bool MatDirty = true;

bool ZWrite = true, Overlay = false, FogOn = false, SecondTex = false;
float FogNear = 0, FogFar = 1;
uint32_t FogRGB = 0;
int Bound[2] = {-1, -1};
bool BoundLm[2] = {false, false};
int Polys = 0, Verts = 0;

struct ClipVertex {
  float x, y, w; // x,y in pixels * w
  float u, v, u2, v2;
  float r, g, b, a;
  float fog; // 0 = clear, 1 = fog colour only
};

inline uint32_t ToByte(float f) {
  const int i = (int)(f * 255.0f + 0.5f);
  return (unsigned)i <= 255 ? i : i < 0 ? 0 : 255;
}
inline uint32_t Pack(float r, float g, float b, float a) {
  return (ToByte(a) << 24) | (gr_Gamma8[ToByte(r)] << 16) | (gr_Gamma8[ToByte(g)] << 8) | gr_Gamma8[ToByte(b)];
}

void BuildMatrix() {
  if (!MatDirty)
    return;
  MatDirty = false;
  float full[4][4];
  g3_TransformMult(full, ModelView, Projection);
  // viewport: x' = (x/w + 1) * W/2 + L, y' = (1 - y/w) * H/2 + T
  for (int i = 0; i < 4; i++) {
    Mat[i][3] = full[i][3];
    Mat[i][0] = full[i][0] * (VpW * 0.5f) + full[i][3] * (VpW * 0.5f + VpL);
    Mat[i][1] = -full[i][1] * (VpH * 0.5f) + full[i][3] * (VpH * 0.5f + VpT);
    Mat[i][2] = ModelView[i][2];
  }
}

inline void Lerp(ClipVertex &o, const ClipVertex &a, const ClipVertex &b, float t) {
  const float *pa = &a.x, *pb = &b.x;
  float *po = &o.x;
  for (unsigned i = 0; i < sizeof(ClipVertex) / sizeof(float); i++)
    po[i] = pa[i] + (pb[i] - pa[i]) * t;
}

template <class F> int ClipPlane(const ClipVertex *in, int n, ClipVertex *out, F dist) {
  int m = 0;
  float dp = dist(in[n - 1]);
  for (int i = 0, p = n - 1; i < n; p = i++) {
    float d = dist(in[i]);
    if ((d >= 0) != (dp >= 0))
      Lerp(out[m++], in[p], in[i], dp / (dp - d));
    if (d >= 0)
      out[m++] = in[i];
    dp = d;
  }
  return m;
}

GrBlend BlendFor(int atype) {
  switch (atype) {
  case AT_ALWAYS:
  case AT_TEXTURE:
    return GRB_OPAQUE;
  case AT_LIGHTMAP_BLEND:
    return GRB_MODULATE;
  case AT_SATURATE_TEXTURE:
  case AT_LIGHTMAP_BLEND_SATURATE:
  case AT_SATURATE_VERTEX:
  case AT_SATURATE_CONSTANT_VERTEX:
  case AT_SATURATE_TEXTURE_VERTEX:
    return GRB_ADD;
  default:
    return GRB_ALPHA;
  }
}

GrState BaseState() {
  GrState st;
  st.tex = gpu_state.cur_texture_quality == 0 ? -1 : Bound[0];
  st.lightmap = BoundLm[0];
  st.blend = BlendFor(gpu_state.cur_alpha_type);
  st.cutout = false;
  if (st.blend == GRB_OPAQUE && st.tex >= 0 && !st.lightmap)
    st.cutout = (GameBitmaps[st.tex].flags & BF_TRANSPARENT) != 0;
  st.ztest = gpu_state.cur_zbuffer_state != 0;
  st.zwrite = st.ztest && ZWrite;
  st.wrap = gpu_state.cur_wrap_type;
  st.filter = gpu_state.cur_bilinear_state != 0;
  st.overlay = Overlay;
  return st;
}

void Emit(ClipVertex *cv, int n) {
  GrVertex out[MAX_POINTS_IN_POLY + 8];
  Polys++;
  Verts += n;

  GrState st = BaseState();
  const float zmul = Overlay ? 1.0005f : 1.0f;
  bool fogged = false;
  if (FogOn && !Passthru)
    for (int i = 0; i < n; i++)
      fogged |= cv[i].fog > 0.004f;

  // Additive surfaces fade out towards the fog, everything else gets the fog
  // colour as a pass of its own on top (a lightmap pass must not darken it).
  const bool fadeAdd = fogged && st.blend == GRB_ADD;
  for (int i = 0; i < n; i++) {
    const ClipVertex &c = cv[i];
    const float iw = 1.0f / c.w;
    out[i].x = c.x * iw;
    out[i].y = c.y * iw;
    out[i].z = iw * zmul;
    out[i].u = c.u;
    out[i].v = c.v;
    out[i].argb = Pack(c.r, c.g, c.b, fadeAdd ? c.a * (1 - c.fog) : c.a);
  }
  grb_Fan(st, out, n);

  if (SecondTex) {
    GrState lm = st;
    lm.tex = Bound[1];
    lm.lightmap = true;
    lm.blend = GRB_MODULATE;
    lm.cutout = false;
    lm.zwrite = false;
    lm.wrap = WT_CLAMP;
    lm.filter = true;
    lm.overlay = true;
    lm.same = st.cutout;
    for (int i = 0; i < n; i++) {
      out[i].u = cv[i].u2;
      out[i].v = cv[i].v2;
      out[i].argb = 0xffffffff;
    }
    grb_Fan(lm, out, n);
  }

  if (fogged && !fadeAdd && st.blend != GRB_MODULATE) {
    GrState f = st;
    f.blend = GRB_ALPHA;
    f.zwrite = false;
    f.overlay = true;
    f.same = st.cutout;
    // Holes and soft edges of the surface have to stay clear of fog.
    if (st.blend == GRB_OPAQUE && !st.cutout)
      f.tex = -1;
    else if (st.blend == GRB_ALPHA)
      return; // the surface itself is see-through: fog behind it is enough
    else
      f.tex = -1; // cutouts: depth test keeps the fog off the holes
    f.cutout = false;
    for (int i = 0; i < n; i++)
      out[i].argb = (ToByte(cv[i].fog) << 24) | FogRGB;
    grb_Fan(f, out, n);
  }
}

template <class V> void Render(const V *v, int n) {
  if (n < 3)
    return;
  ClipVertex a[MAX_POINTS_IN_POLY + 8], b[MAX_POINTS_IN_POLY + 8];
  ClipVertex *in = a, *tmp = b;

  if (Passthru) {
    for (int i = 0; i < n; i++) {
      ClipVertex &c = a[i];
      const float iz = std::max(1.0f + v[i].pos.z(), 1e-5f);
      c.w = 1.0f / iz;
      c.x = v[i].pos.x() * c.w;
      c.y = v[i].pos.y() * c.w;
      if constexpr (std::is_same_v<V, PosColorUV2Vertex>) {
        c.u = v[i].uv0.s, c.v = v[i].uv0.t, c.u2 = v[i].uv1.s, c.v2 = v[i].uv1.t;
      } else {
        c.u = v[i].uv.s, c.v = v[i].uv.t, c.u2 = c.v2 = 0;
      }
      c.r = v[i].color.r, c.g = v[i].color.g, c.b = v[i].color.b, c.a = v[i].color.a;
      c.fog = 0;
    }
    Emit(a, n);
    return;
  }

  BuildMatrix();
  const float fogScale = FogFar > FogNear ? 1.0f / (FogFar - FogNear) : 0.0f;
  unsigned andNear = 1, orNear = 0;
  unsigned andOut = 15, orOut = 0;
  for (int i = 0; i < n; i++) {
    ClipVertex &c = a[i];
    const float px = v[i].pos.x(), py = v[i].pos.y(), pz = v[i].pos.z();
    c.x = px * Mat[0][0] + py * Mat[1][0] + pz * Mat[2][0] + Mat[3][0];
    c.y = px * Mat[0][1] + py * Mat[1][1] + pz * Mat[2][1] + Mat[3][1];
    c.w = px * Mat[0][3] + py * Mat[1][3] + pz * Mat[2][3] + Mat[3][3];
    if constexpr (std::is_same_v<V, PosColorUV2Vertex>) {
      c.u = v[i].uv0.s, c.v = v[i].uv0.t, c.u2 = v[i].uv1.s, c.v2 = v[i].uv1.t;
    } else {
      c.u = v[i].uv.s, c.v = v[i].uv.t, c.u2 = c.v2 = 0;
    }
    c.r = v[i].color.r, c.g = v[i].color.g, c.b = v[i].color.b, c.a = v[i].color.a;
    c.fog = 0;
    if (FogOn) {
      const float mx = px * ModelView[0][0] + py * ModelView[1][0] + pz * ModelView[2][0] + ModelView[3][0];
      const float my = px * ModelView[0][1] + py * ModelView[1][1] + pz * ModelView[2][1] + ModelView[3][1];
      const float mz = px * ModelView[0][2] + py * ModelView[1][2] + pz * ModelView[2][2] + ModelView[3][2];
      const float d = sqrtf(mx * mx + my * my + mz * mz);
      c.fog = std::clamp((d - FogNear) * fogScale, 0.0f, 1.0f);
    }
    const unsigned near = c.w < kNear;
    andNear &= near;
    orNear |= near;
    const unsigned out = (c.x < VpX0 * c.w) | (c.x > VpX1 * c.w) << 1 | (c.y < VpY0 * c.w) << 2 | (c.y > VpY1 * c.w) << 3;
    andOut &= out;
    orOut |= out;
  }
  if (andNear || andOut)
    return;
  if (orNear) {
    n = ClipPlane(in, n, tmp, [](const ClipVertex &c) { return c.w - kNear; });
    std::swap(in, tmp);
    if (n < 3)
      return;
    orOut = 15;
  }
  // The full screen is clipped by the hardware; small windows need it here.
  if (!VpWhole && orOut) {
    n = ClipPlane(in, n, tmp, [](const ClipVertex &c) { return c.x - VpX0 * c.w; });
    if (n < 3) return;
    n = ClipPlane(tmp, n, in, [](const ClipVertex &c) { return VpX1 * c.w - c.x; });
    if (n < 3) return;
    n = ClipPlane(in, n, tmp, [](const ClipVertex &c) { return c.y - VpY0 * c.w; });
    if (n < 3) return;
    n = ClipPlane(tmp, n, in, [](const ClipVertex &c) { return VpY1 * c.w - c.y; });
    if (n < 3) return;
  }
  Emit(in, n);
}

void Line(float x0, float y0, float z0, uint32_t c0, float x1, float y1, float z1, uint32_t c1, bool special) {
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 0.01f)
    dx = 1, dy = 0, len = 1, x1 += 1;
  const float nx = -dy / len * 0.5f, ny = dx / len * 0.5f;
  GrVertex v[4] = {{x0 + nx, y0 + ny, z0, 0, 0, c0},
                   {x1 + nx, y1 + ny, z1, 0, 0, c1},
                   {x1 - nx, y1 - ny, z1, 0, 0, c1},
                   {x0 - nx, y0 - ny, z0, 0, 0, c0}};
  GrState st = BaseState();
  st.tex = -1;
  st.cutout = false;
  if (!special)
    st.blend = GRB_OPAQUE;
  grb_Fan(st, v, 4);
}

uint32_t FlatColor(ddgr_color c, uint32_t alpha = 255) {
  return (alpha << 24) | (gr_Gamma8[GR_COLOR_RED(c)] << 16) | (gr_Gamma8[GR_COLOR_GREEN(c)] << 8) |
         gr_Gamma8[GR_COLOR_BLUE(c)];
}
} // namespace

// ---------------------------------------------------------------- set-up

static void MarkAllChanged() {
  for (auto &b : GameBitmaps)
    b.flags |= BF_CHANGED | BF_BRAND_NEW;
  for (auto &l : GameLightmaps)
    l.flags |= LF_CHANGED | LF_BRAND_NEW;
}

static int Setup(oeApplication *app, renderer_preferred_state *pref) {
  static oeApplication *parent = nullptr;
  if (pref)
    gpu_preferred_state = *pref;
  if (app)
    parent = app;
  const int w = gpu_preferred_state.width, h = gpu_preferred_state.height;
  if (!grb_Init(w, h))
    return 0;
  if (parent)
    static_cast<oeLnxApplication *>(parent)->set_sizepos(0, 0, w, h);
  memset(&gpu_state, 0, sizeof(gpu_state));
  gpu_state.screen_width = w;
  gpu_state.screen_height = h;
  gpu_state.cur_color = 0x00FFFFFF;
  gpu_state.cur_bilinear_state = gpu_state.cur_zbuffer_state = gpu_state.cur_texture_quality = -1;
  gpu_state.cur_light_state = LS_GOURAUD;
  gpu_state.cur_color_model = CM_MONO;
  gpu_state.cur_alpha_type = AT_TEXTURE;
  rend_SetAlphaType(AT_ALWAYS);
  rend_SetAlphaValue(255);
  rend_SetFiltering(1);
  rend_SetLighting(LS_NONE);
  gpu_state.cur_texture_type = TT_LINEAR;
  rend_SetTextureType(TT_FLAT);
  rend_SetColorModel(CM_RGB);
  rend_SetZBufferState(1);
  rend_SetGammaValue(gpu_preferred_state.gamma);
  MarkAllChanged();
  g3_ForceTransformRefresh();
  gpu_state.initted = 1;
  return 1;
}

int rend_Init(renderer_type state, oeApplication *app, renderer_preferred_state *pref_state) {
  rend_SetRendererType(state);
  Renderer_initted = 1;
  return Setup(app, pref_state);
}

void rend_Close() {
  if (!Renderer_initted)
    return;
  grb_Close();
  gpu_state.initted = 0;
  Renderer_initted = 0;
}

int rend_ReInit() { return Setup(nullptr, nullptr); }
int rend_InitOpenGLWindow(oeApplication *app, renderer_preferred_state *p) { return Setup(app, p); }
void rend_CloseOpenGLWindow() { rend_Close(); }
bool rend_InitWindowMode() { return true; }
void rend_SetFullScreen(bool) {}
void rend_SetMipState(int8_t) {}
void rend_SetRendererType(renderer_type state) { Renderer_type = state; }

void rend_SetGammaValue(float val) {
  static float current = 0;
  gpu_preferred_state.gamma = val;
  if (val == current)
    return;
  current = val;
  const float g = 1.0f / std::clamp(val, 0.5f, 3.0f);
  for (int i = 0; i < 256; i++) gr_Gamma8[i] = (uint8_t)(powf(i / 255.0f, g) * 255.0f + 0.5f);
  for (int i = 0; i < 32; i++) gr_Gamma5[i] = (uint8_t)(powf(i / 31.0f, g) * 31.0f + 0.5f);
  for (int i = 0; i < 16; i++) gr_Gamma4[i] = (uint8_t)(powf(i / 15.0f, g) * 15.0f + 0.5f);
  if (gpu_state.initted) {
    grb_ForgetTextures();
    MarkAllChanged();
  }
}

void rend_ResetCache() {
  grb_ForgetTextures();
  MarkAllChanged();
}

// ---------------------------------------------------------------- states

void rend_SetFlatColor(ddgr_color color) { gpu_state.cur_color = color; }
void rend_SetFogState(int8_t state) { FogOn = state != 0; }
void rend_SetFogBorders(float nearz, float farz) { FogNear = nearz, FogFar = farz; }
void rend_SetFogColor(ddgr_color color) { FogRGB = FlatColor(color, 0); }
void rend_SetLighting(light_state state) { gpu_state.cur_light_state = state == LS_PHONG ? LS_GOURAUD : state; }
void rend_SetColorModel(color_model state) { gpu_state.cur_color_model = state; }

void rend_SetTextureType(texture_type state) {
  if (state == gpu_state.cur_texture_type)
    return;
  gpu_state.cur_texture_quality = state == TT_FLAT ? 0 : 2;
  gpu_state.cur_texture_type = state;
}

void rend_SetZBufferState(int8_t state) { gpu_state.cur_zbuffer_state = state; }
void rend_SetZBufferWriteMask(int state) { ZWrite = state != 0; }
void rend_SetCoplanarPolygonOffset(float factor) { Overlay = factor != 0.0f; }

void rend_SetAlphaType(int8_t atype) {
  if (atype == gpu_state.cur_alpha_type)
    return;
  if (atype == AT_ALWAYS || atype == AT_TEXTURE)
    rend_SetAlphaValue(255);
  gpu_state.cur_alpha_type = atype;
  gpu_Alpha_multiplier = rend_GetAlphaMultiplier();
}

void gpu_SetMultitextureBlendMode(bool state) { SecondTex = state; }
void gpu_BindTexture(int handle, int map_type, int slot) {
  Bound[slot] = handle;
  BoundLm[slot] = map_type == MAP_TYPE_LIGHTMAP;
}

// ---------------------------------------------------------------- frames

void rend_StartFrame(int x1, int y1, int x2, int y2, int clear_flags) {
  if (clear_flags & RF_CLEAR_ZBUFFER)
    grb_ClearZ();
  gpu_state.clip_x1 = x1;
  gpu_state.clip_y1 = y1;
  gpu_state.clip_x2 = x2;
  gpu_state.clip_y2 = y2;
}
void rend_EndFrame() {}

void rend_Flip() {
  gpu_last_frame_polys_drawn = Polys;
  gpu_last_frame_verts_processed = Verts;
  gpu_last_uploaded = grb_Uploads();
  Polys = Verts = 0;
  grb_Flip();
}

void rend_ClearScreen(ddgr_color color) { grb_ClearColor(FlatColor(color) & 0xffffff); }
void rend_ClearZBuffer() { grb_ClearZ(); }

void rend_FillRect(ddgr_color color, int x1, int y1, int x2, int y2) {
  const float l = x1 + gpu_state.clip_x1, t = y1 + gpu_state.clip_y1, r = x2 + gpu_state.clip_x1,
              b = y2 + gpu_state.clip_y1;
  const uint32_t c = FlatColor(color);
  if (l <= 0 && t <= 0 && r >= gpu_state.screen_width - 1 && b >= gpu_state.screen_height - 1) {
    grb_ClearColor(c & 0xffffff);
    return;
  }
  GrVertex v[4] = {{l, t, 1, 0, 0, c}, {r, t, 1, 0, 0, c}, {r, b, 1, 0, 0, c}, {l, b, 1, 0, 0, c}};
  GrState st{-1, false, GRB_OPAQUE, false, false, false, WT_CLAMP, false, false};
  grb_Fan(st, v, 4);
  grb_ClearZ();
}

void rend_SetPixel(ddgr_color color, int x, int y) {
  const uint32_t c = FlatColor(color);
  const float l = x, t = y;
  GrVertex v[4] = {{l, t, 1, 0, 0, c}, {l + 1, t, 1, 0, 0, c}, {l + 1, t + 1, 1, 0, 0, c}, {l, t + 1, 1, 0, 0, c}};
  GrState st{-1, false, GRB_OPAQUE, false, false, false, WT_CLAMP, false, false};
  grb_Fan(st, v, 4);
}
ddgr_color rend_GetPixel(int, int) { return 0; }

void rend_DrawLine(int x1, int y1, int x2, int y2) {
  const uint32_t c = FlatColor(gpu_state.cur_color);
  const float ox = gpu_state.clip_x1 + 0.5f, oy = gpu_state.clip_y1 + 0.5f;
  Line(x1 + ox, y1 + oy, 1, c, x2 + ox, y2 + oy, 1, c, false);
}

void rend_DrawSpecialLine(g3Point *p0, g3Point *p1) {
  const float ox = gpu_state.clip_x1, oy = gpu_state.clip_y1;
  color_array a = DeterminePointColor(p0, false, false, true), b = DeterminePointColor(p1, false, false, true);
  Line(p0->p3_sx + ox, p0->p3_sy + oy, 1.0f / std::max(p0->p3_z + Z_bias, kNear), Pack(a.r, a.g, a.b, a.a),
       p1->p3_sx + ox, p1->p3_sy + oy, 1.0f / std::max(p1->p3_z + Z_bias, kNear), Pack(b.r, b.g, b.b, b.a), true);
}

void gpu_RenderPolygon(PosColorUVVertex *v, uint32_t nv) {
  SecondTex = false;
  Render(v, nv);
}
void gpu_RenderPolygonUV2(PosColorUV2Vertex *v, uint32_t nv) {
  SecondTex = true;
  Render(v, nv);
  SecondTex = false;
}

void gpu_DrawFlatPolygon3D(g3Point **p, int nv) {
  PosColorUVVertex v[MAX_POINTS_IN_POLY];
  for (int i = 0; i < nv; i++)
    v[i] = {p[i]->p3_vecPreRot, DeterminePointColor(p[i], true, false, true), {}};
  gpu_RenderPolygon(v, nv);
}

// ---------------------------------------------------------------- pictures

std::unique_ptr<NewBitmap> rend_Screenshot() { return nullptr; }

void rend_Screenshot(int bm_handle) {
  grb_ReadScreen(bm_data(bm_handle, 0), bm_w(bm_handle, 0), bm_h(bm_handle, 0));
  GameBitmaps[bm_handle].flags |= BF_CHANGED;
}

void rend_CopyBitmapToFramebuffer(int, int, int) {}
void rend_SetFrameBufferCopyState(bool) {}
void *rend_RetrieveDirectDrawObj(void **front, void **back) {
  *front = *back = nullptr;
  return nullptr;
}

// ---------------------------------------------------------------- transforms

void rend_TransformSetToPassthru() { Passthru = true; }

void rend_TransformSame() { Passthru = false; }
void rend_TransformSetViewport(int lx, int ty, int width, int height) {
  Passthru = false;
  VpL = lx, VpT = ty, VpW = width, VpH = height;
  VpX0 = lx, VpY0 = ty, VpX1 = lx + width, VpY1 = ty + height;
  VpWhole = lx <= 0 && ty <= 0 && lx + width >= gpu_state.screen_width && ty + height >= gpu_state.screen_height;
  MatDirty = true;
}
void rend_TransformSetProjection(float t[4][4]) {
  memcpy(Projection, t, sizeof(Projection));
  MatDirty = true;
}
void rend_TransformSetModelView(float t[4][4]) {
  memcpy(ModelView, t, sizeof(ModelView));
  MatDirty = true;
}
