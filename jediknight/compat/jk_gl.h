/* OpenGL types, constants and the functions that sys/jk_gl.cpp has. GPL-2.0-or-later. */
#ifndef JK_GL_H
#define JK_GL_H
#include "../../rtcw/compat/SDL_opengl.h"
#define GL_COMPILE 0x1300
#define GL_DEPTH_CLEAR_VALUE 0x0B73
#define GL_EXP2 0x0801
#define GL_MAX_ACTIVE_TEXTURES_ARB 0x84E2
#define GL_RGBA16 0x805B
#ifdef __cplusplus
extern "C" {
#endif
void glMatrixMode( GLenum m );
void glLoadMatrixf( const GLfloat *m );
void glLoadIdentity( void );
void glPushMatrix( void );
void glPopMatrix( void );
void glTranslatef( GLfloat x, GLfloat y, GLfloat z );
void glOrtho( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f );
void glEnable( GLenum c );
void glDisable( GLenum c );
GLboolean glIsEnabled( GLenum c );
void glBlendFunc( GLenum s, GLenum d );
void glDepthFunc( GLenum f );
void glDepthMask( GLboolean f );
void glDepthRange( GLclampd n, GLclampd f );
void glCullFace( GLenum m );
void glAlphaFunc( GLenum f, GLclampf r );
void glViewport( GLint x, GLint y, GLsizei w, GLsizei h );
void glScissor( GLint x, GLint y, GLsizei w, GLsizei h );
void glTexEnvf( GLenum t, GLenum p, GLfloat v );
void glColor4f( GLfloat r, GLfloat g, GLfloat b, GLfloat a );
void glColor3f( GLfloat r, GLfloat g, GLfloat b );
void glColor3fv( const GLfloat *v );
void glColor4ubv( const GLubyte *v );
void glClearColor( GLclampf r, GLclampf g, GLclampf b, GLclampf a );
void glClear( GLbitfield m );
void glClearDepth( GLclampd d );
void glClearStencil( GLint s );
void glColorMask( GLboolean r, GLboolean g, GLboolean b, GLboolean a );
void glStencilFunc( GLenum f, GLint r, GLuint m );
void glStencilMask( GLuint m );
void glStencilOp( GLenum a, GLenum b, GLenum c );
void glLineWidth( GLfloat w );
void glPolygonOffset( GLfloat f, GLfloat u );
void glPolygonMode( GLenum f, GLenum m );
void glShadeModel( GLenum m );
void glHint( GLenum t, GLenum m );
void glFogf( GLenum p, GLfloat v );
void glFogi( GLenum p, GLint v );
void glFogfv( GLenum p, const GLfloat *v );
void glClipPlane( GLenum p, const GLdouble *e );
void glPixelStorei( GLenum p, GLint v );
void glDrawBuffer( GLenum m );
void glFinish( void );
void glFlush( void );
GLenum glGetError( void );
const GLubyte *glGetString( GLenum n );
void glGetBooleanv( GLenum p, GLboolean *v );
void glGetFloatv( GLenum p, GLfloat *v );
void glGetIntegerv( GLenum p, GLint *v );
void glReadPixels( GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, GLvoid *p );
void glCopyTexSubImage2D( GLenum t, GLint l, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h );
void glGenTextures( GLsizei n, GLuint *t );
void glDeleteTextures( GLsizei n, const GLuint *t );
void glBindTexture( GLenum t, GLuint n );
void glTexParameterf( GLenum t, GLenum p, GLfloat v );
void glTexParameteri( GLenum t, GLenum p, GLint v );
void glTexImage2D( GLenum t, GLint level, GLint inf, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const GLvoid *p );
void glTexSubImage2D( GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const GLvoid *p );
void glEnableClientState( GLenum a );
void glDisableClientState( GLenum a );
void glDrawElements( GLenum mode, GLsizei count, GLenum type, const GLvoid *indices );
void glDrawArrays( GLenum mode, GLint first, GLsizei count );
void glArrayElement( GLint i );
void glBegin( GLenum p );
void glVertex3f( GLfloat x, GLfloat y, GLfloat z );
void glVertex2f( GLfloat x, GLfloat y );
void glVertex3fv( const GLfloat *v );
void glTexCoord2f( GLfloat s, GLfloat t );
void glTexCoord2fv( const GLfloat *v );
void glEnd( void );
void glVertexPointer( GLint n, GLenum t, GLsizei s, const GLvoid *p );
void glTexCoordPointer( GLint n, GLenum t, GLsizei s, const GLvoid *p );
void glColorPointer( GLint n, GLenum t, GLsizei s, const GLvoid *p );
void glNormalPointer( GLenum t, GLsizei s, const GLvoid *p );
void glColor4ub( GLubyte r, GLubyte g, GLubyte b, GLubyte a );
void glCallList( GLuint l );
GLuint glGenLists( GLsizei n );
void glDeleteLists( GLuint l, GLsizei n );
void glNewList( GLuint l, GLenum m );
void glEndList( void );
void glCopyTexImage2D( GLenum t, GLint l, GLenum f, GLint x, GLint y, GLsizei w, GLsizei h, GLint b );
void glGetDoublev( GLenum p, GLdouble *v );
void glTexParameterfv( GLenum t, GLenum p, const GLfloat *v );
/* a texture of tools/convert.py for the one that is bound */
void JK_UploadPacked( const void *data, int size );
#ifdef __cplusplus
}
#endif
#endif
