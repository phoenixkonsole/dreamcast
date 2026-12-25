/* 3D for programs: a subset of OpenGL 1.1 on the PowerVR2.
 *
 *   QWin *w = qwin_open(-1, -1, 320, 240, "Cube", 0);
 *   qglOpen(w, 320, 240);
 *   for (;;) { glClear(...); ... glEnd(); qglSwap(); }
 *
 * The scene is rendered to a texture that the desktop shows in the window's client area, so 3D
 * windows move, shrink into previews and overlap like any other. */
#ifndef QRX_QGL_H
#define QRX_QGL_H
#include "qrx/qrx.h"
#ifdef __cplusplus
extern "C" {
#endif
int  qglOpen(QWin *w, int width, int height);   /* 0: no memory for the picture */
void qglSwap(void);                             /* shows the scene, waits while the last one is still queued */
void qglClose(void);

/* for the kernel */
int  qgl_pending(void);
int  qgl_render(void);
void qgl_window_gone(QWin *w);
void qgl_proc_gone(struct QProc *p);

typedef unsigned int GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef unsigned char GLubyte, GLboolean;
typedef unsigned short GLushort;
typedef float GLfloat, GLclampf;
typedef double GLdouble;
typedef void GLvoid;
#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NO_ERROR 0
#define GL_INVALID_ENUM 0x0500
#define GL_INVALID_VALUE 0x0501
#define GL_OUT_OF_MEMORY 0x0505
enum { GL_POINTS, GL_LINES, GL_LINE_LOOP, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN, GL_QUADS, GL_QUAD_STRIP, GL_POLYGON };
#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_FRONT_AND_BACK 0x0408
#define GL_CW 0x0900
#define GL_CCW 0x0901
#define GL_CULL_FACE 0x0B44
#define GL_LIGHTING 0x0B50
#define GL_COLOR_MATERIAL 0x0B57
#define GL_DEPTH_TEST 0x0B71
#define GL_NORMALIZE 0x0BA1
#define GL_BLEND 0x0BE2
#define GL_TEXTURE_2D 0x0DE1
#define GL_LIGHT0 0x4000
#define GL_LIGHT1 0x4001
#define GL_AMBIENT 0x1200
#define GL_DIFFUSE 0x1201
#define GL_SPECULAR 0x1202
#define GL_POSITION 0x1203
#define GL_AMBIENT_AND_DIFFUSE 0x1602
#define GL_LIGHT_MODEL_AMBIENT 0x0B53
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_SHORT_5_6_5 0x8363   /* with GL_RGB: textures without a conversion */
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_MODELVIEW 0x1700
#define GL_PROJECTION 0x1701
#define GL_TEXTURE 0x1702
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_LUMINANCE 0x1909
#define GL_FLAT 0x1D00
#define GL_SMOOTH 0x1D01
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_CLAMP 0x2900
#define GL_REPEAT 0x2901
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_VERTEX_ARRAY 0x8074
#define GL_NORMAL_ARRAY 0x8075
#define GL_COLOR_ARRAY 0x8076
#define GL_TEXTURE_COORD_ARRAY 0x8078
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
void glBegin(GLenum mode);
void glEnd(void);
void glVertex2f(GLfloat x, GLfloat y);
void glVertex3f(GLfloat x, GLfloat y, GLfloat z);
void glVertex3fv(const GLfloat *v);
void glNormal3f(GLfloat x, GLfloat y, GLfloat z);
void glTexCoord2f(GLfloat s, GLfloat t);
void glNormal3fv(const GLfloat *v);
void glColor3fv(const GLfloat *v);
void glColor3f(GLfloat r, GLfloat g, GLfloat b);
void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void glColor3ub(GLubyte r, GLubyte g, GLubyte b);
void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a);
void glClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a);
void glClear(GLbitfield mask);
void glEnable(GLenum cap);
void glDisable(GLenum cap);
void glBlendFunc(GLenum s, GLenum d);
void glDepthFunc(GLenum f);
void glDepthMask(GLboolean on);
void glCullFace(GLenum f);
void glFrontFace(GLenum f);
void glShadeModel(GLenum m);
void glMatrixMode(GLenum m);
void glLoadIdentity(void);
void glLoadMatrixf(const GLfloat *m);
void glMultMatrixf(const GLfloat *m);
void glPushMatrix(void);
void glPopMatrix(void);
void glTranslatef(GLfloat x, GLfloat y, GLfloat z);
void glRotatef(GLfloat a, GLfloat x, GLfloat y, GLfloat z);
void glScalef(GLfloat x, GLfloat y, GLfloat z);
void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f);
void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f);
void gluPerspective(GLdouble fovy, GLdouble aspect, GLdouble n, GLdouble f);
void gluLookAt(GLdouble ex, GLdouble ey, GLdouble ez, GLdouble cx, GLdouble cy, GLdouble cz, GLdouble ux, GLdouble uy, GLdouble uz);
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
void glLightfv(GLenum light, GLenum pname, const GLfloat *v);
void glLightModelfv(GLenum pname, const GLfloat *v);
void glMaterialfv(GLenum face, GLenum pname, const GLfloat *v);
void glColorMaterial(GLenum face, GLenum mode);
void glGenTextures(GLsizei n, GLuint *t);
void glDeleteTextures(GLsizei n, const GLuint *t);
void glBindTexture(GLenum target, GLuint t);
/* 8 to 1024, powers of two; GL_RGB, GL_RGBA and GL_LUMINANCE bytes; level 0 is used */
void glTexImage2D(GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const GLvoid *pix);
void glTexParameteri(GLenum target, GLenum pname, GLint v);
void glTexEnvi(GLenum target, GLenum pname, GLint v);
void glHint(GLenum target, GLenum mode);
void glEnableClientState(GLenum a);
void glDisableClientState(GLenum a);
void glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p);
void glNormalPointer(GLenum type, GLsizei stride, const GLvoid *p);
void glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p);
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p);
void glDrawArrays(GLenum mode, GLint first, GLsizei n);
void glDrawElements(GLenum mode, GLsizei n, GLenum type, const GLvoid *idx);
void glFlush(void);
void glFinish(void);
GLenum glGetError(void);
const GLubyte *glGetString(GLenum name);
#ifdef __cplusplus
}
#endif
#endif
