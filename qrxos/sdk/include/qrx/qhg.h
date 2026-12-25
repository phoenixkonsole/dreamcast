/* QRX OS One for Dreamcast: triangles for the PowerVR2, the ground Direct3D, OpenGL and Glide of the
 * Windows programs stand on. The interface is that of QRX OS One's host GPU (qrx_hostgpu.h); what is
 * drawn belongs to the calling program and appears in its largest window. */
#ifndef QRX_HOSTGPU_H
#define QRX_HOSTGPU_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { float x, y, z, w, u, v, r, g, b, a; } QRXHGVertex;     /* clip space, z from 0 to w */
enum { HG_BLEND_ZERO, HG_BLEND_ONE, HG_BLEND_SRC_COLOR, HG_BLEND_INV_SRC_COLOR, HG_BLEND_SRC_ALPHA,
       HG_BLEND_INV_SRC_ALPHA, HG_BLEND_DST_ALPHA, HG_BLEND_INV_DST_ALPHA, HG_BLEND_DST_COLOR, HG_BLEND_INV_DST_COLOR };
enum { HG_CMP_NEVER, HG_CMP_LESS, HG_CMP_EQUAL, HG_CMP_LEQUAL, HG_CMP_GREATER, HG_CMP_NOTEQUAL, HG_CMP_GEQUAL, HG_CMP_ALWAYS };
enum { HG_CULL_NONE, HG_CULL_FRONT, HG_CULL_BACK };
enum { HG_ENV_MODULATE, HG_ENV_REPLACE, HG_ENV_DECAL };
enum { HG_TRIANGLES, HG_STRIP, HG_FAN, HG_QUADS };
typedef struct {
    bool blend; uint8_t src, dst;
    bool depth_test, depth_write; uint8_t depth_func;
    uint8_t cull; bool front_ccw;
    bool alpha_test; uint8_t alpha_func; float alpha_ref;
    uint32_t texture;                   /* 0: untextured */
    uint8_t env;
    bool color_write;
    int vx, vy, vw, vh;                 /* viewport in target pixels, y from the top; w = 0: whole */
    bool fog; float fog_rgb[3]; float fog_start, fog_end;
    bool depth_flip;                    /* glDepthRange(1, 0): larger depths are nearer */
} QRXHGState;
void qrx_hg_state_default(QRXHGState *s);
bool qrx_hg_open(unsigned width, unsigned height);
/* The Dreamcast has no gamma table behind the picture: colours and textures are brightened on their way in.
   1: as they are. For the textures and vertices from now on. */
void qrx_hg_gamma(float g);
void qrx_hg_clear(bool color, bool depth, float r, float g, float b, float a, float z);
void qrx_hg_clear_rect(bool color, bool depth, float r, float g, float b, float a, float z, int x, int y, int w, int h);
void qrx_hg_triangles(const QRXHGState *s, const QRXHGVertex *v, unsigned count);
void qrx_hg_draw(const QRXHGState *s, const QRXHGVertex *v, unsigned count, int kind);
/* RGBA8 tightly packed. Replaces the whole texture; id 0 makes a new one. */
uint32_t qrx_hg_texture(uint32_t id, unsigned w, unsigned h, const void *rgba, bool linear, bool wrap_s, bool wrap_t);
/* The same with 16-bit pixels, alpha 0: RGB565, 1: ARGB1555, 4: ARGB4444; or 8-bit ones through a table of
 * 256 such pixels. pitch in bytes. */
uint32_t qrx_hg_texture16(uint32_t id, unsigned w, unsigned h, const void *px, int pitch, int alpha, const uint16_t *pal, bool linear, bool wrap_s, bool wrap_t);
void qrx_hg_texture_sub(uint32_t id, unsigned x, unsigned y, unsigned w, unsigned h, const void *rgba);
/* 16-bit or, with pal, 8-bit pixels of the texture's own format */
void qrx_hg_texture_sub16(uint32_t id, unsigned x, unsigned y, unsigned w, unsigned h, const void *px, int pitch, const uint16_t *pal);
void qrx_hg_texture_sampler(uint32_t id, bool linear, bool wrap_s, bool wrap_t);
void qrx_hg_texture_free(uint32_t id);
void qrx_hg_present(void);
uint64_t qrx_hg_frames(void);
uint64_t qrx_hg_pixels(void);
bool qrx_hg_active(void);
void qrx_hg_release(void);
bool qrx_hg_read_frame(void *rgba, unsigned *w, unsigned *h);
bool qrx_hg_read_target(void *rgba, unsigned *w, unsigned *h);
/* the last whole picture as RGB565 rows into rows of pitch bytes (scaled to w x h); 0 when there is none */
int qrx_hg_read565(uint16_t *to, int pitch, int w, int h);
#ifdef __cplusplus
}
#endif
#endif
