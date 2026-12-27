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
// The surface of a mirror: nothing that lies behind it is drawn any more.
void SamR_Hole(const void *positions, int stride, const int *indices, int indexCount);
void SamR_Mirror(bool inside); // what follows is seen in a mirror; the view itself comes last
// Solid things in a part of the screen, over what was drawn there without depth: a
// model in NETRICSA. They are cut at the borders of the viewport.
void SamR_Window(bool on);
// Another picture on a part of the screen begins, with its own mirrors.
void SamR_NextView(void);
void SamR_Viewport(int x, int y, int w, int h);     // y counts from the bottom
void SamR_Scissor(int x, int y, int w, int h);
void SamR_ClearColor(float r, float g, float b);

// Positions: 3 floats every `stride` bytes. Texture coordinates: 2 or 4 floats.
void SamR_Draw(const SamState &state, const void *positions, int stride, int count,
               const float *texcoords, bool four, const uint32_t *colors, uint32_t color,
               const int *indices, int indexCount);

// A model has several layers and its corners several texture coordinates: SamR_Project
// projects its points once (3 floats each), SamR_DrawStrips draws strips of them. A strip
// is the number of its corners, then these; `points` tells the point of a corner. The
// first triangle turns like those of SamR_Draw.
// SAM_CLIP: some point is too near, draw it with SamR_Draw.
enum SamProjected { SAM_HIDDEN, SAM_CLIP, SAM_PROJECTED };
SamProjected SamR_Project(const float *positions, int count);
void SamR_DrawStrips(const SamState &state, const float *texcoords, const uint32_t *colors, uint32_t color,
                     const uint16_t *points, const uint16_t *strips, int length);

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
struct SamPoint { float x, y, z; uint32_t outcode; };
struct SamStrips {
    const SamPoint *screen;
    const uint16_t *points, *strips, *end;
    const float *texcoords;    // may be NULL
    const uint32_t *colors;    // may be NULL: one
    uint32_t one;
    int cull;                  // see SamState
    bool outside;              // some of the points are not on the screen
};
void SamB_State(SamList list, const SamState &state, const int scissor[4], bool culling = false);  // true: the back end drops back sides
void SamB_Strips(SamList list, const SamStrips &strips);
inline uint32_t SamArgb(uint32_t abgr) { return (abgr & 0xff00ff00) | (abgr & 0xff) << 16 | (abgr >> 16 & 0xff); }
inline uint32_t SamTwice(uint32_t c) {   // but alpha, up to 255
    const uint32_t full = c & 0x808080;
    return (c & 0xff000000) | (c & 0x7f7f7f) << 1 | full | (full - (full >> 7));
}
void SamB_Strip(SamList list, const SamVertex *const *vertices, int count);
bool SamB_Upload(SamTexture &texture, const uint32_t *abgr, int w, int h, SamFormat format);
bool SamB_UploadPacked(SamTexture &texture, const SamPacked *packed);
void SamB_Free(SamTexture &texture);

#endif
