/* OpenGL types and constants from the header of the Doom 3 port, and what only
 * this renderer needs. The functions are in sys/rt_gl.c. */
#include "../../dc/include/SDL_opengl.h"
#ifndef RT_SDL_OPENGL_H
#define RT_SDL_OPENGL_H
#define GL_CLAMP 0x2900
#define GL_NOTEQUAL 0x0205
#define GL_DONT_CARE 0x1100
#define GL_EXP 0x0800
#define GL_FOG 0x0B60
#define GL_FOG_DENSITY 0x0B62
#define GL_FOG_START 0x0B63
#define GL_FOG_END 0x0B64
#define GL_FOG_MODE 0x0B65
#define GL_FOG_COLOR 0x0B66
#define GL_FOG_HINT 0x0C54
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_CLIP_PLANE0 0x3000
#define GL_BACK_LEFT 0x0402
#define GL_BACK_RIGHT 0x0403
#define GL_EYE_PLANE 0x2502
#define GL_NUM_EXTENSIONS 0x821D
#define GL_SRGB_EXT 0x8C40
#define GL_SRGB8_EXT 0x8C41
#define GL_SRGB_ALPHA_EXT 0x8C42
#define GL_SRGB8_ALPHA8_EXT 0x8C43
#define GL_SLUMINANCE_ALPHA_EXT 0x8C44
#define GL_SLUMINANCE8_ALPHA8_EXT 0x8C45
#define GL_SLUMINANCE_EXT 0x8C46
#define GL_SLUMINANCE8_EXT 0x8C47
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT 0x8C4D
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT 0x8C4F
#define GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT 0x8C72
#endif
