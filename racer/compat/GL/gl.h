// Racer draws with OpenGL, the console with src/render.c. Its simulation compiles with these empty calls.
#ifndef COMPAT_GL_H
#define COMPAT_GL_H
typedef unsigned int GLenum, GLuint, GLbitfield; typedef int GLint, GLsizei; typedef float GLfloat, GLclampf;
typedef double GLdouble; typedef unsigned char GLubyte, GLboolean; typedef void GLvoid, GLUquadricObj;
enum {
GLU_INSIDE,
GLU_OUTSIDE,
GL_ADD,
GL_ALPHA_TEST,
GL_AMBIENT,
GL_BLEND,
GL_CLAMP,
GL_CULL_FACE,
GL_CURRENT_COLOR,
GL_CURRENT_RASTER_COLOR,
GL_CURRENT_RASTER_DISTANCE,
GL_CURRENT_RASTER_POSITION,
GL_CURRENT_RASTER_POSITION_VALID,
GL_DECAL,
GL_DEPTH_TEST,
GL_DIFFUSE,
GL_DITHER,
GL_DOUBLEBUFFER,
GL_DRAW_BUFFER,
GL_EMISSION,
GL_EXP,
GL_EXP2,
GL_FALSE,
GL_FILL,
GL_FRONT,
GL_FRONT_AND_BACK,
GL_LIGHTING,
GL_LINE,
GL_LINEAR,
GL_LINES,
GL_LINE_STRIP,
GL_MODULATE,
GL_NORMALIZE,
GL_NO_ERROR,
GL_ONE_MINUS_SRC_ALPHA,
GL_PACK_ALIGNMENT,
GL_PACK_ROW_LENGTH,
GL_PACK_SKIP_PIXELS,
GL_PACK_SKIP_ROWS,
GL_POINTS,
GL_POLYGON_OFFSET_FILL,
GL_QUADS,
GL_READ_BUFFER,
GL_REPEAT,
GL_REPLACE,
GL_RGBA_MODE,
GL_SCISSOR_TEST,
GL_SHADE_MODEL,
GL_SHININESS,
GL_SPECULAR,
GL_SRC_ALPHA,
GL_STENCIL_TEST,
GL_TEXTURE_2D,
GL_TRIANGLES,
GL_TRUE,
GL_UNPACK_ALIGNMENT,
GL_UNPACK_ROW_LENGTH,
GL_UNPACK_SKIP_PIXELS,
GL_UNPACK_SKIP_ROWS,
GL_ZOOM_X,
GL_ZOOM_Y,
COMPAT_GL_END };
inline void glBegin(...) {}
inline void glBlendFunc(...) {}
inline void glClear(...) {}
inline void glColor3f(...) {}
inline void glColor4f(...) {}
inline void glCtx(...) {}
inline void glCtxPreview(...) {}
inline void glDepthMask(...) {}
inline void glDisable(...) {}
inline void glDrawPixels(...) {}
inline void glEnable(...) {}
inline void glEnd(...) {}
inline void glGet(...) {}
inline void glGetBooleanv(...) {}
inline int glGetError() { return 0; }
inline void glGetExtensions(...) {}
inline void glGetFloatv(...) {}
inline void glGetIntegerv(...) {}
inline void glIsEnabled(...) {}
inline void glMaterialf(...) {}
inline void glMaterialfv(...) {}
inline void glMultMatrixf(...) {}
inline void glNormal3d(...) {}
inline void glPointSize(...) {}
inline void glPolygonMode(...) {}
inline void glPolygonOffset(...) {}
inline void glPopMatrix(...) {}
inline void glPushMatrix(...) {}
inline void glRotatef(...) {}
inline void glTexCoord2f(...) {}
inline void glTranslated(...) {}
inline void glTranslatef(...) {}
inline void glVertex3d(...) {}
inline void glVertex3f(...) {}
inline void gluCylinder(...) {}
inline void gluDeleteQuadric(...) {}
inline void gluDisk(...) {}
inline void gluErrorString(...) {}
inline GLUquadricObj *gluNewQuadric() { return 0; }
inline void gluQuadricOrientation(...) {}
#endif
