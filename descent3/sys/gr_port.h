// Seam between the engine's renderer interface (gr_common.cpp) and the two
// rasterisers: dc_pvr.cpp (PowerVR2) and host_raster.cpp (tests on a PC).
#pragma once
#include <cstdint>

struct GrVertex {
  float x, y, z; // screen position, z = 1/w (bigger is nearer)
  float u, v;
  uint32_t argb;
};

enum GrBlend : uint8_t { GRB_OPAQUE, GRB_ALPHA, GRB_ADD, GRB_MODULATE };

struct GrState {
  int tex;        // bitmap or lightmap handle, -1 for none
  bool lightmap;  // tex names a lightmap
  GrBlend blend;
  bool cutout;    // texels with alpha 0 are holes (only with GRB_OPAQUE)
  bool ztest, zwrite;
  uint8_t wrap;   // wrap_type
  bool filter;
  bool overlay;   // coplanar with something drawn before (decals, 2nd pass)
  bool same = false; // 2nd pass over a cutout: only where its depth is
};

int grb_Init(int w, int h);
void grb_Close();
void grb_Fan(const GrState &st, const GrVertex *v, int n);
void grb_ClearColor(uint32_t rgb);
void grb_ClearZ();
void grb_Flip();
// Last complete picture as 1555, for pause screens and screenshots.
void grb_ReadScreen(uint16_t *dest, int w, int h);
void grb_ForgetTextures();
void grb_FreeTexture(int handle, bool lightmap);
int grb_Uploads();
void grb_Preload(int handle); // a texture of d3.pak that will be needed
// Video memory for a lightmap or bitmap that the engine may read and write 16 bits at a
// time, or null if it has to be in main memory.
uint16_t *grb_TextureMemory(int w, int h);
bool grb_FreeTextureMemory(uint16_t *p);

// Gamma is baked into texels and vertex colours: the PVR has no ramp.
extern uint8_t gr_Gamma8[256];
extern uint8_t gr_Gamma5[32], gr_Gamma4[16];
