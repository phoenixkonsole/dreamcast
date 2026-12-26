// Draws the triangle lists of the Serious Engine: transforms, clips and sorts
// them into the lists of the PowerVR. On the PC a small rasterizer takes the
// same lists, so pictures can be checked without an emulator.
#ifndef SAM_RENDER_H
#define SAM_RENDER_H

#include <stdint.h>

enum SamBlend {
    SAM_ZERO, SAM_ONE, SAM_OTHER_COLOR, SAM_INV_OTHER_COLOR,
    SAM_SRC_ALPHA, SAM_INV_SRC_ALPHA
};
enum SamList { SAM_OPAQUE, SAM_CUTOUT, SAM_BLENDED, SAM_LISTS };
enum SamFormat { SAM_RGB565, SAM_ARGB1555, SAM_ARGB4444 };

struct SamState {
    bool textured, blend, alphaTest, depthTest, depthWrite;
    bool clampU, clampV;
    bool doubled;              // colors count twice
    uint8_t source, target;    // SamBlend
    int cull;                  // 0 none, +1 drops counterclockwise ones, -1 clockwise ones
    unsigned texture;
};

struct SamVertex {             // on the screen; a line of the cache of the console
    uint32_t flags;
    float x, y, z, u, v;       // z: 1/w, larger is nearer
    uint32_t color;            // ARGB
    uint32_t outcode;          // beyond which borders it lies
};

struct SamStats { int triangles, drawn, clipped, batches, textures, textureBytes, failedUploads, dropped, reloaded; };
extern SamStats samStats;

extern int samWidth, samHeight;
extern int samLargestTexture;     // in pixels, larger ones are halved until they fit

void SamR_Init();
void SamR_Projection(const float *m);        // column by column like OpenGL, NULL: identity
void SamR_View(const float *m);
void SamR_TextureMatrix(const float *m);
void SamR_ClipPlane( const float *plane, bool on);  // in view space
void SamR_DepthRange(float nearest, float farthest);
void SamR_Viewport(int x, int y, int w, int h);     // y counts from the bottom
void SamR_Scissor(int x, int y, int w, int h);
void SamR_ClearColor(float r, float g, float b);

// Positions: 3 floats every `stride` bytes. Texture coordinates: 2 or 4 floats.
void SamR_Draw(const SamState &state, const void *positions, int stride, int count,
               const float *texcoords, bool four, const uint32_t *colors, uint32_t color,
               const int *indices, int indexCount);

unsigned SamR_NewTexture();
void SamR_DeleteTexture(unsigned id);
void SamR_Upload(unsigned id, const uint32_t *abgr, int w, int h, SamFormat format);
// A texture as tools/sedc writes it: this header, then the data for the PowerVR.
// Mipmaps start with the smallest one.
struct SamPacked { uint16_t w, h; uint8_t format, vq; uint16_t mipmaps; uint32_t bytes; };
void SamR_UploadPacked(unsigned id, const SamPacked *packed);
bool SamR_Loaded(unsigned id);
void SamR_Reloadable(unsigned id);
bool SamR_MayReload();   // may be thrown out when video memory is full
int SamR_TextureBytes(unsigned id);
SamFormat SamR_TextureFormat(unsigned id);

// back end: pvr_backend.cpp or soft_backend.cpp
struct SamTexture {
    void *data;                // NULL: free or nothing uploaded
    uint16_t w, h, storedW, storedH;
    uint8_t format;
    bool used, mipmaps, vq, reloadable;
    int bytes, lastFrame;
};
SamTexture *SamR_GetTexture(unsigned id);
void SamB_Init();
void SamB_BeginFrame();
void SamB_EndFrame(uint32_t background);
void SamB_State(SamList list, const SamState &state, const int scissor[4]);
void SamB_Strip(SamList list, const SamVertex *const *vertices, int count);
bool SamB_Upload(SamTexture &texture, const uint32_t *abgr, int w, int h, SamFormat format);
bool SamB_UploadPacked(SamTexture &texture, const SamPacked *packed);
void SamB_Free(SamTexture &texture);

#endif
