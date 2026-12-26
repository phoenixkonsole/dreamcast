/* The part of OpenGL that Cro-Mag Rally uses, drawn by sys/gl.c. MIT licence. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef unsigned int GLenum, GLbitfield, GLuint;
typedef int GLint, GLsizei;
typedef unsigned char GLboolean, GLubyte;
typedef float GLfloat, GLclampf;
typedef double GLdouble;
typedef void GLvoid;
enum {
    GL_FALSE = 0, GL_TRUE = 1, GL_NO_ERROR = 0,
    GL_LINES = 1, GL_LINE_LOOP, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN, GL_QUADS, GL_QUAD_STRIP,
    GL_ZERO = 0, GL_ONE = 1, GL_SRC_COLOR = 0x300, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
    GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
    GL_NEVER = 0x200, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS,
    GL_FRONT = 0x404, GL_BACK = 0x405, GL_FRONT_AND_BACK = 0x408, GL_CW = 0x900, GL_CCW = 0x901,
    GL_CURRENT_COLOR = 0xB00, GL_CULL_FACE = 0xB44, GL_LIGHTING = 0xB50, GL_LIGHT_MODEL_AMBIENT = 0xB53, GL_COLOR_MATERIAL = 0xB57,
    GL_FOG = 0xB60, GL_FOG_DENSITY = 0xB62, GL_FOG_START, GL_FOG_END, GL_FOG_MODE, GL_FOG_COLOR,
    GL_DEPTH_TEST = 0xB71, GL_DEPTH_WRITEMASK = 0xB72, GL_NORMALIZE = 0xBA1, GL_ALPHA_TEST = 0xBC0,
    GL_BLEND_DST = 0xBE0, GL_BLEND_SRC = 0xBE1, GL_BLEND = 0xBE2,
    GL_FOG_HINT = 0xC54, GL_UNPACK_ALIGNMENT = 0xCF5, GL_MAX_TEXTURE_SIZE = 0xD33, GL_TEXTURE_2D = 0xDE1,
    GL_FASTEST = 0x1101, GL_NICEST = 0x1102,
    GL_AMBIENT = 0x1200, GL_DIFFUSE, GL_SPECULAR, GL_POSITION,
    GL_UNSIGNED_BYTE = 0x1401, GL_UNSIGNED_SHORT = 0x1403, GL_UNSIGNED_INT = 0x1405, GL_FLOAT = 0x1406,
    GL_AMBIENT_AND_DIFFUSE = 0x1602, GL_MODELVIEW = 0x1700, GL_PROJECTION = 0x1701,
    GL_RGB = 0x1907, GL_RGBA = 0x1908, GL_POINT = 0x1B00, GL_LINE, GL_FILL,
    GL_VENDOR = 0x1F00, GL_RENDERER, GL_VERSION, GL_EXTENSIONS,
    GL_NEAREST = 0x2600, GL_LINEAR = 0x2601, GL_TEXTURE_MAG_FILTER = 0x2800, GL_TEXTURE_MIN_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T,
    GL_CLAMP = 0x2900, GL_REPEAT = 0x2901, GL_LIGHT0 = 0x4000, GL_DEPTH_BUFFER_BIT = 0x100, GL_COLOR_BUFFER_BIT = 0x4000,
    GL_RESCALE_NORMAL = 0x803A, GL_RGB5_A1 = 0x8057, GL_VERTEX_ARRAY = 0x8074, GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_INDEX_ARRAY, GL_TEXTURE_COORD_ARRAY,
    GL_BGR = 0x80E0, GL_BGRA = 0x80E1, GL_CLAMP_TO_EDGE = 0x812F, GL_UNSIGNED_SHORT_1_5_5_5_REV = 0x8366,
    GL_CLIP_VOLUME_CLIPPING_HINT_EXT = 0x80F0
};
void glEnable(GLenum), glDisable(GLenum), glClear(GLbitfield), glClearColor(float, float, float, float), glViewport(int, int, int, int);
void glMatrixMode(GLenum), glLoadIdentity(void), glLoadMatrixf(const float *), glMultMatrixf(const float *), glPushMatrix(void), glPopMatrix(void);
void glOrtho(double, double, double, double, double, double), glTranslatef(float, float, float), glScalef(float, float, float), glRotatef(float, float, float, float);
void glColor3f(float, float, float), glColor4f(float, float, float, float), glColor4fv(const float *);
void glBegin(GLenum), glEnd(void), glVertex3f(float, float, float), glVertex2f(float, float), glTexCoord2f(float, float);
void glBlendFunc(GLenum, GLenum), glAlphaFunc(GLenum, float), glDepthMask(GLboolean);
void glLightfv(GLenum, GLenum, const float *), glLightModelfv(GLenum, const float *);
void glEnableClientState(GLenum), glDisableClientState(GLenum);
void glVertexPointer(int, GLenum, int, const void *), glNormalPointer(GLenum, int, const void *), glTexCoordPointer(int, GLenum, int, const void *), glColorPointer(int, GLenum, int, const void *);
void glDrawElements(GLenum, int, GLenum, const void *);
void glGenTextures(int, GLuint *), glDeleteTextures(int, const GLuint *), glBindTexture(GLenum, GLuint), glTexParameteri(GLenum, GLenum, int);
void glGetFloatv(GLenum, float *), glGetIntegerv(GLenum, int *), glGetBooleanv(GLenum, GLboolean *);
GLboolean glIsEnabled(GLenum);
const GLubyte *glGetString(GLenum);
/* without effect here */
#define glGetError() 0
#define glHint(a, b) ((void)0)
#define glPolygonMode(a, b) ((void)0)
#define glPixelStorei(a, b) ((void)0)
#define glCullFace(a) ((void)0)
#define glFrontFace(a) ((void)0)
#define glColorMaterial(a, b) ((void)0)
#define glMaterialfv(a, b, c) ((void)0)
#define glColorMask(a, b, c, d) ((void)0)
#define glFogi(a, b) ((void)0)
#define glFogf(a, b) ((void)0)
#define glFogfv(a, b) ((void)(b))

/* not OpenGL: textures as the converter writes them, and the ground */
typedef struct { char magic[4]; uint16_t w, h, tw, th; uint32_t fmt, size; uint8_t alpha, scaled, pad[10]; } DC_Texture;   /* 32 bytes, the data follows */
bool DC_IsTexture(const void *);
void DC_TexImage(const DC_Texture *);                   /* into the texture that is bound */
int DC_BoxCodes(const float *view, const float *base, const float *box, int *some);
float DC_AllowedError(float reach);
float DC_FrameSeconds(void);
void DC_GroundFrom(float x, float z, bool small);
float DC_ViewScale(void);
void DC_DrawBand(const float *pos, const float *rgba, int n);
typedef struct DC_Dot { float x, y, z, size, s, c; uint32_t color, unused; } DC_Dot;     /* s, c: of its turn, times size */
void DC_DrawParticles(const DC_Dot *dots, int n, const float *uv, float size, float yon);
static inline void DC_SinCos(float angle, float size, float *s, float *c) {
    register float a __asm__("fr4") = 0, b __asm__("fr5") = 1;
    if (angle != 0) { int k = angle * 10430.37835f; __asm__("lds %2,fpul\n fsca fpul,dr4" : "=f"(a), "=f"(b) : "r"(k) : "fpul"); }
    *s = a * size; *c = b * size;
}
void DC_SaveState(int place);
void DC_RestoreState(int place);
void DC_DrawSuperTile(int row, int col, GLuint texture);
#ifdef __cplusplus
}
#endif
