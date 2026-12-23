/*
 * Doom 3 Dreamcast port - OpenGL type shim.
 *
 * The Dreamcast has no OpenGL driver; rendering goes through the PowerVR2
 * backend in dc/. The engine's renderer *front end* (portals, entities,
 * lights, images, materials) still declares OpenGL types and enum values in
 * its headers, so this header provides exactly those, and nothing callable.
 * qgl function pointers stay NULL; the GL backend files are not compiled.
 *
 * Values are the standard OpenGL enum values (public API constants).
 */
#ifndef DC_SDL_OPENGL_SHIM_H
#define DC_SDL_OPENGL_SHIM_H

#include <stddef.h>
#include <stdint.h>

#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif
#ifndef GLAPI
#define GLAPI extern
#endif

typedef unsigned int	GLenum;
typedef unsigned char	GLboolean;
typedef unsigned int	GLbitfield;
typedef void			GLvoid;
typedef signed char		GLbyte;
typedef short			GLshort;
typedef int				GLint;
typedef unsigned char	GLubyte;
typedef unsigned short	GLushort;
typedef unsigned int	GLuint;
typedef int				GLsizei;
typedef float			GLfloat;
typedef float			GLclampf;
typedef double			GLdouble;
typedef double			GLclampd;
typedef char			GLchar;
typedef char			GLcharARB;
typedef ptrdiff_t		GLintptr;
typedef ptrdiff_t		GLsizeiptr;
typedef ptrdiff_t		GLintptrARB;
typedef ptrdiff_t		GLsizeiptrARB;
typedef unsigned int	GLhandleARB;

#define GL_FALSE						0
#define GL_TRUE							1
#define GL_NONE							0

/* primitive and buffer enums the front end stores in its structures */
#define GL_FRONT						0x0404
#define GL_BACK							0x0405
#define GL_FRONT_AND_BACK				0x0408
#define GL_INCR							0x1E02
#define GL_DECR							0x1E03
#define GL_INCR_WRAP_EXT				0x8507
#define GL_DECR_WRAP_EXT				0x8508
#define GL_DECR_EXT						GL_DECR_WRAP_EXT
#define GL_INCR_EXT						GL_INCR_WRAP_EXT
#define GL_ARRAY_BUFFER_ARB				0x8892
#define GL_ELEMENT_ARRAY_BUFFER_ARB		0x8893
#define GL_STREAM_DRAW_ARB				0x88E0
#define GL_STATIC_DRAW_ARB				0x88E4
#define GL_DYNAMIC_DRAW_ARB				0x88E8

/* texture enums */
#define GL_TEXTURE_2D					0x0DE1
#define GL_TEXTURE_3D					0x806F
#define GL_TEXTURE_CUBE_MAP_EXT			0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X_EXT	0x8515
#define GL_TEXTURE0_ARB					0x84C0
#define GL_RGB							0x1907
#define GL_RGBA							0x1908
#define GL_RGB8							0x8051
#define GL_RGBA8						0x8058
#define GL_ALPHA						0x1906
#define GL_ALPHA8						0x803C
#define GL_LUMINANCE					0x1909
#define GL_LUMINANCE8					0x8040
#define GL_LUMINANCE8_ALPHA8			0x8045
#define GL_INTENSITY8					0x804B
#define GL_RGB5							0x8050
#define GL_RGBA4						0x8056
#define GL_RGB5_A1						0x8057
#define GL_COLOR_INDEX8_EXT				0x80E5
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT		0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT	0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT	0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT	0x83F3
#define GL_COMPRESSED_RGBA_BPTC_UNORM_ARB	0x8E8C
#define GL_UNSIGNED_BYTE				0x1401
#define GL_FLOAT						0x1406

/* remaining standard enum values used by the renderer front end and the
 * (not compiled) GL backend; numeric values from the OpenGL specification */
#ifndef GL_ADD
#define GL_ADD	0x0104
#endif
#ifndef GL_ALL_ATTRIB_BITS
#define GL_ALL_ATTRIB_BITS	0x000FFFFF
#endif
#ifndef GL_ALPHA_SCALE
#define GL_ALPHA_SCALE	0x0D1C
#endif
#ifndef GL_ALPHA_TEST
#define GL_ALPHA_TEST	0x0BC0
#endif
#ifndef GL_ALWAYS
#define GL_ALWAYS	0x0207
#endif
#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT	0x80E1
#endif
#ifndef GL_BGR_EXT
#define GL_BGR_EXT	0x80E0
#endif
#ifndef GL_BLEND
#define GL_BLEND	0x0BE2
#endif
#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER	0x812D
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE	0x812F
#endif
#ifndef GL_COLOR_ARRAY
#define GL_COLOR_ARRAY	0x8076
#endif
#ifndef GL_COLOR_BUFFER_BIT
#define GL_COLOR_BUFFER_BIT	0x4000
#endif
#ifndef GL_COLOR_INDEX
#define GL_COLOR_INDEX	0x1900
#endif
#ifndef GL_COMBINE_ALPHA_ARB
#define GL_COMBINE_ALPHA_ARB	0x8572
#endif
#ifndef GL_COMBINE_ARB
#define GL_COMBINE_ARB	0x8570
#endif
#ifndef GL_COMBINE_EXT
#define GL_COMBINE_EXT	0x8570
#endif
#ifndef GL_COMBINE_RGB_ARB
#define GL_COMBINE_RGB_ARB	0x8571
#endif
#ifndef GL_COMPRESSED_RGBA_ARB
#define GL_COMPRESSED_RGBA_ARB	0x84EE
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM	0x8E8C
#endif
#ifndef GL_COMPRESSED_RGB_ARB
#define GL_COMPRESSED_RGB_ARB	0x84ED
#endif
#ifndef GL_CONSTANT_ARB
#define GL_CONSTANT_ARB	0x8576
#endif
#ifndef GL_CULL_FACE
#define GL_CULL_FACE	0x0B44
#endif
#ifndef GL_DEBUG_OUTPUT_SYNCHRONOUS_ARB
#define GL_DEBUG_OUTPUT_SYNCHRONOUS_ARB	0x8242
#endif
#ifndef GL_DEBUG_SEVERITY_HIGH_ARB
#define GL_DEBUG_SEVERITY_HIGH_ARB	0x9146
#endif
#ifndef GL_DEBUG_SEVERITY_MEDIUM_ARB
#define GL_DEBUG_SEVERITY_MEDIUM_ARB	0x9147
#endif
#ifndef GL_DEBUG_SEVERITY_LOW_ARB
#define GL_DEBUG_SEVERITY_LOW_ARB	0x9148
#endif
#ifndef GL_DEBUG_SOURCE_API_ARB
#define GL_DEBUG_SOURCE_API_ARB	0x8246
#endif
#ifndef GL_DEBUG_SOURCE_WINDOW_SYSTEM_ARB
#define GL_DEBUG_SOURCE_WINDOW_SYSTEM_ARB	0x8247
#endif
#ifndef GL_DEBUG_SOURCE_SHADER_COMPILER_ARB
#define GL_DEBUG_SOURCE_SHADER_COMPILER_ARB	0x8248
#endif
#ifndef GL_DEBUG_SOURCE_THIRD_PARTY_ARB
#define GL_DEBUG_SOURCE_THIRD_PARTY_ARB	0x8249
#endif
#ifndef GL_DEBUG_SOURCE_APPLICATION_ARB
#define GL_DEBUG_SOURCE_APPLICATION_ARB	0x824A
#endif
#ifndef GL_DEBUG_SOURCE_OTHER_ARB
#define GL_DEBUG_SOURCE_OTHER_ARB	0x824B
#endif
#ifndef GL_DEBUG_TYPE_ERROR_ARB
#define GL_DEBUG_TYPE_ERROR_ARB	0x824C
#endif
#ifndef GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR_ARB
#define GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR_ARB	0x824D
#endif
#ifndef GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR_ARB
#define GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR_ARB	0x824E
#endif
#ifndef GL_DEBUG_TYPE_PORTABILITY_ARB
#define GL_DEBUG_TYPE_PORTABILITY_ARB	0x824F
#endif
#ifndef GL_DEBUG_TYPE_PERFORMANCE_ARB
#define GL_DEBUG_TYPE_PERFORMANCE_ARB	0x8250
#endif
#ifndef GL_DEBUG_TYPE_OTHER_ARB
#define GL_DEBUG_TYPE_OTHER_ARB	0x8251
#endif
#ifndef GL_DECAL
#define GL_DECAL	0x2101
#endif
#ifndef GL_DEPTH_BOUNDS_TEST_EXT
#define GL_DEPTH_BOUNDS_TEST_EXT	0x8890
#endif
#ifndef GL_DEPTH_BUFFER_BIT
#define GL_DEPTH_BUFFER_BIT	0x0100
#endif
#ifndef GL_DEPTH_COMPONENT
#define GL_DEPTH_COMPONENT	0x1902
#endif
#ifndef GL_DEPTH_COMPONENT24_ARB
#define GL_DEPTH_COMPONENT24_ARB	0x81A6
#endif
#ifndef GL_DEPTH_TEST
#define GL_DEPTH_TEST	0x0B71
#endif
#ifndef GL_DST_ALPHA
#define GL_DST_ALPHA	0x0304
#endif
#ifndef GL_DST_COLOR
#define GL_DST_COLOR	0x0306
#endif
#ifndef GL_EQUAL
#define GL_EQUAL	0x0202
#endif
#ifndef GL_EXTENSIONS
#define GL_EXTENSIONS	0x1F03
#endif
#ifndef GL_FILL
#define GL_FILL	0x1B02
#endif
#ifndef GL_FRAGMENT_PROGRAM_ARB
#define GL_FRAGMENT_PROGRAM_ARB	0x8804
#endif
#ifndef GL_FUNC_ADD
#define GL_FUNC_ADD	0x8006
#endif
#ifndef GL_GEQUAL
#define GL_GEQUAL	0x0206
#endif
#ifndef GL_GREATER
#define GL_GREATER	0x0204
#endif
#ifndef GL_INVALID_ENUM
#define GL_INVALID_ENUM	0x0500
#endif
#ifndef GL_INVALID_VALUE
#define GL_INVALID_VALUE	0x0501
#endif
#ifndef GL_INVALID_OPERATION
#define GL_INVALID_OPERATION	0x0502
#endif
#ifndef GL_STACK_OVERFLOW
#define GL_STACK_OVERFLOW	0x0503
#endif
#ifndef GL_STACK_UNDERFLOW
#define GL_STACK_UNDERFLOW	0x0504
#endif
#ifndef GL_OUT_OF_MEMORY
#define GL_OUT_OF_MEMORY	0x0505
#endif
#ifndef GL_KEEP
#define GL_KEEP	0x1E00
#endif
#ifndef GL_REPLACE
#define GL_REPLACE	0x1E01
#endif
#ifndef GL_LEQUAL
#define GL_LEQUAL	0x0203
#endif
#ifndef GL_LESS
#define GL_LESS	0x0201
#endif
#ifndef GL_LIGHTING
#define GL_LIGHTING	0x0B50
#endif
#ifndef GL_LINE
#define GL_LINE	0x1B01
#endif
#ifndef GL_LINEAR
#define GL_LINEAR	0x2601
#endif
#ifndef GL_LINEAR_MIPMAP_LINEAR
#define GL_LINEAR_MIPMAP_LINEAR	0x2703
#endif
#ifndef GL_LINEAR_MIPMAP_NEAREST
#define GL_LINEAR_MIPMAP_NEAREST	0x2701
#endif
#ifndef GL_POINTS
#define GL_POINTS	0x0000
#endif
#ifndef GL_LINES
#define GL_LINES	0x0001
#endif
#ifndef GL_LINE_LOOP
#define GL_LINE_LOOP	0x0002
#endif
#ifndef GL_LINE_STRIP
#define GL_LINE_STRIP	0x0003
#endif
#ifndef GL_TRIANGLES
#define GL_TRIANGLES	0x0004
#endif
#ifndef GL_TRIANGLE_STRIP
#define GL_TRIANGLE_STRIP	0x0005
#endif
#ifndef GL_TRIANGLE_FAN
#define GL_TRIANGLE_FAN	0x0006
#endif
#ifndef GL_QUADS
#define GL_QUADS	0x0007
#endif
#ifndef GL_POLYGON
#define GL_POLYGON	0x0009
#endif
#ifndef GL_LINE_STIPPLE
#define GL_LINE_STIPPLE	0x0B24
#endif
#ifndef GL_LUMINANCE_ALPHA
#define GL_LUMINANCE_ALPHA	0x190A
#endif
#ifndef GL_MAX_TEXTURE_COORDS_ARB
#define GL_MAX_TEXTURE_COORDS_ARB	0x8871
#endif
#ifndef GL_MAX_TEXTURE_IMAGE_UNITS_ARB
#define GL_MAX_TEXTURE_IMAGE_UNITS_ARB	0x8872
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT	0x84FF
#endif
#ifndef GL_MAX_TEXTURE_SIZE
#define GL_MAX_TEXTURE_SIZE	0x0D33
#endif
#ifndef GL_MAX_TEXTURE_UNITS_ARB
#define GL_MAX_TEXTURE_UNITS_ARB	0x84E2
#endif
#ifndef GL_MODELVIEW
#define GL_MODELVIEW	0x1700
#endif
#ifndef GL_PROJECTION
#define GL_PROJECTION	0x1701
#endif
#ifndef GL_TEXTURE
#define GL_TEXTURE	0x1702
#endif
#ifndef GL_MODULATE
#define GL_MODULATE	0x2100
#endif
#ifndef GL_NEAREST
#define GL_NEAREST	0x2600
#endif
#ifndef GL_NEAREST_MIPMAP_NEAREST
#define GL_NEAREST_MIPMAP_NEAREST	0x2700
#endif
#ifndef GL_NEAREST_MIPMAP_LINEAR
#define GL_NEAREST_MIPMAP_LINEAR	0x2702
#endif
#ifndef GL_NORMAL_ARRAY
#define GL_NORMAL_ARRAY	0x8075
#endif
#ifndef GL_VERTEX_ARRAY
#define GL_VERTEX_ARRAY	0x8074
#endif
#ifndef GL_TEXTURE_COORD_ARRAY
#define GL_TEXTURE_COORD_ARRAY	0x8078
#endif
#ifndef GL_NO_ERROR
#define GL_NO_ERROR	0
#endif
#ifndef GL_ZERO
#define GL_ZERO	0
#endif
#ifndef GL_ONE
#define GL_ONE	1
#endif
#ifndef GL_SRC_COLOR
#define GL_SRC_COLOR	0x0300
#endif
#ifndef GL_ONE_MINUS_SRC_COLOR
#define GL_ONE_MINUS_SRC_COLOR	0x0301
#endif
#ifndef GL_SRC_ALPHA
#define GL_SRC_ALPHA	0x0302
#endif
#ifndef GL_ONE_MINUS_SRC_ALPHA
#define GL_ONE_MINUS_SRC_ALPHA	0x0303
#endif
#ifndef GL_ONE_MINUS_DST_ALPHA
#define GL_ONE_MINUS_DST_ALPHA	0x0305
#endif
#ifndef GL_ONE_MINUS_DST_COLOR
#define GL_ONE_MINUS_DST_COLOR	0x0307
#endif
#ifndef GL_SRC_ALPHA_SATURATE
#define GL_SRC_ALPHA_SATURATE	0x0308
#endif
#ifndef GL_OBJECT_LINEAR
#define GL_OBJECT_LINEAR	0x2401
#endif
#ifndef GL_OBJECT_PLANE
#define GL_OBJECT_PLANE	0x2501
#endif
#ifndef GL_TEXTURE_GEN_MODE
#define GL_TEXTURE_GEN_MODE	0x2500
#endif
#ifndef GL_OPERAND0_RGB_ARB
#define GL_OPERAND0_RGB_ARB	0x8590
#endif
#ifndef GL_OPERAND1_RGB_ARB
#define GL_OPERAND1_RGB_ARB	0x8591
#endif
#ifndef GL_OPERAND0_ALPHA_ARB
#define GL_OPERAND0_ALPHA_ARB	0x8598
#endif
#ifndef GL_OPERAND1_ALPHA_ARB
#define GL_OPERAND1_ALPHA_ARB	0x8599
#endif
#ifndef GL_SOURCE0_RGB_ARB
#define GL_SOURCE0_RGB_ARB	0x8580
#endif
#ifndef GL_SOURCE1_RGB_ARB
#define GL_SOURCE1_RGB_ARB	0x8581
#endif
#ifndef GL_SOURCE0_ALPHA_ARB
#define GL_SOURCE0_ALPHA_ARB	0x8588
#endif
#ifndef GL_SOURCE1_ALPHA_ARB
#define GL_SOURCE1_ALPHA_ARB	0x8589
#endif
#ifndef GL_PRIMARY_COLOR_ARB
#define GL_PRIMARY_COLOR_ARB	0x8577
#endif
#ifndef GL_PREVIOUS_ARB
#define GL_PREVIOUS_ARB	0x8578
#endif
#ifndef GL_RGB_SCALE_ARB
#define GL_RGB_SCALE_ARB	0x8573
#endif
#ifndef GL_PACK_ALIGNMENT
#define GL_PACK_ALIGNMENT	0x0D05
#endif
#ifndef GL_UNPACK_ALIGNMENT
#define GL_UNPACK_ALIGNMENT	0x0CF5
#endif
#ifndef GL_POLYGON_OFFSET_FILL
#define GL_POLYGON_OFFSET_FILL	0x8037
#endif
#ifndef GL_POLYGON_OFFSET_LINE
#define GL_POLYGON_OFFSET_LINE	0x2A02
#endif
#ifndef GL_PROGRAM_ERROR_POSITION_ARB
#define GL_PROGRAM_ERROR_POSITION_ARB	0x864B
#endif
#ifndef GL_PROGRAM_ERROR_STRING_ARB
#define GL_PROGRAM_ERROR_STRING_ARB	0x8874
#endif
#ifndef GL_PROGRAM_FORMAT_ASCII_ARB
#define GL_PROGRAM_FORMAT_ASCII_ARB	0x8875
#endif
#ifndef GL_S
#define GL_S	0x2000
#endif
#ifndef GL_T
#define GL_T	0x2001
#endif
#ifndef GL_R
#define GL_R	0x2002
#endif
#ifndef GL_Q
#define GL_Q	0x2003
#endif
#ifndef GL_READ_BUFFER
#define GL_READ_BUFFER	0x0C02
#endif
#ifndef GL_REFLECTION_MAP_EXT
#define GL_REFLECTION_MAP_EXT	0x8512
#endif
#ifndef GL_VENDOR
#define GL_VENDOR	0x1F00
#endif
#ifndef GL_RENDERER
#define GL_RENDERER	0x1F01
#endif
#ifndef GL_VERSION
#define GL_VERSION	0x1F02
#endif
#ifndef GL_REPEAT
#define GL_REPEAT	0x2901
#endif
#ifndef GL_SCISSOR_TEST
#define GL_SCISSOR_TEST	0x0C11
#endif
#ifndef GL_SHARED_TEXTURE_PALETTE_EXT
#define GL_SHARED_TEXTURE_PALETTE_EXT	0x81FB
#endif
#ifndef GL_SMOOTH
#define GL_SMOOTH	0x1D01
#endif
#ifndef GL_FLAT
#define GL_FLAT	0x1D00
#endif
#ifndef GL_STENCIL_BUFFER_BIT
#define GL_STENCIL_BUFFER_BIT	0x0400
#endif
#ifndef GL_STENCIL_INDEX
#define GL_STENCIL_INDEX	0x1901
#endif
#ifndef GL_STENCIL_TEST
#define GL_STENCIL_TEST	0x0B90
#endif
#ifndef GL_TEXTURE_BORDER_COLOR
#define GL_TEXTURE_BORDER_COLOR	0x1004
#endif
#ifndef GL_TEXTURE_ENV
#define GL_TEXTURE_ENV	0x2300
#endif
#ifndef GL_TEXTURE_ENV_MODE
#define GL_TEXTURE_ENV_MODE	0x2200
#endif
#ifndef GL_TEXTURE_ENV_COLOR
#define GL_TEXTURE_ENV_COLOR	0x2201
#endif
#ifndef GL_TEXTURE_GEN_S
#define GL_TEXTURE_GEN_S	0x0C60
#endif
#ifndef GL_TEXTURE_GEN_T
#define GL_TEXTURE_GEN_T	0x0C61
#endif
#ifndef GL_TEXTURE_GEN_R
#define GL_TEXTURE_GEN_R	0x0C62
#endif
#ifndef GL_TEXTURE_GEN_Q
#define GL_TEXTURE_GEN_Q	0x0C63
#endif
#ifndef GL_TEXTURE_LOD_BIAS_EXT
#define GL_TEXTURE_LOD_BIAS_EXT	0x8501
#endif
#ifndef GL_TEXTURE_MAG_FILTER
#define GL_TEXTURE_MAG_FILTER	0x2800
#endif
#ifndef GL_TEXTURE_MIN_FILTER
#define GL_TEXTURE_MIN_FILTER	0x2801
#endif
#ifndef GL_TEXTURE_WRAP_S
#define GL_TEXTURE_WRAP_S	0x2802
#endif
#ifndef GL_TEXTURE_WRAP_T
#define GL_TEXTURE_WRAP_T	0x2803
#endif
#ifndef GL_TEXTURE_WRAP_R
#define GL_TEXTURE_WRAP_R	0x8072
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT	0x84FE
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL	0x813D
#endif
#ifndef GL_TEXTURE_RECTANGLE_NV
#define GL_TEXTURE_RECTANGLE_NV	0x84F5
#endif
#ifndef GL_UNSIGNED_INT
#define GL_UNSIGNED_INT	0x1405
#endif
#ifndef GL_UNSIGNED_SHORT
#define GL_UNSIGNED_SHORT	0x1403
#endif
#ifndef GL_VERTEX_PROGRAM_ARB
#define GL_VERTEX_PROGRAM_ARB	0x8620
#endif

/* function pointer types the front-end headers declare (qgl.h); on the
 * Dreamcast they are never loaded and stay NULL */
typedef void (APIENTRY *GLDEBUGPROCARB)(GLenum source, GLenum type, GLuint id, GLenum severity,
                                        GLsizei length, const GLchar *message, const void *userParam);
typedef void (APIENTRYP PFNGLACTIVESTENCILFACEEXTPROC)(GLenum face);
typedef void (APIENTRYP PFNGLBINDBUFFERARBPROC)(GLenum target, GLuint buffer);
typedef void (APIENTRYP PFNGLBINDPROGRAMARBPROC)(GLenum target, GLuint program);
typedef void (APIENTRYP PFNGLBUFFERDATAARBPROC)(GLenum target, GLsizeiptrARB size, const void *data, GLenum usage);
typedef void (APIENTRYP PFNGLBUFFERSUBDATAARBPROC)(GLenum target, GLintptrARB offset, GLsizeiptrARB size, const void *data);
typedef void (APIENTRYP PFNGLCOMPRESSEDTEXIMAGE2DARBPROC)(GLenum target, GLint level, GLenum internalformat,
                                                          GLsizei width, GLsizei height, GLint border,
                                                          GLsizei imageSize, const void *data);
typedef void (APIENTRYP PFNGLDEBUGMESSAGECALLBACKARBPROC)(GLDEBUGPROCARB callback, const void *userParam);
typedef void (APIENTRYP PFNGLDELETEBUFFERSARBPROC)(GLsizei n, const GLuint *buffers);
typedef void (APIENTRYP PFNGLDEPTHBOUNDSEXTPROC)(GLclampd zmin, GLclampd zmax);
typedef void (APIENTRYP PFNGLDISABLEVERTEXATTRIBARRAYARBPROC)(GLuint index);
typedef void (APIENTRYP PFNGLENABLEVERTEXATTRIBARRAYARBPROC)(GLuint index);
typedef void (APIENTRYP PFNGLGENBUFFERSARBPROC)(GLsizei n, GLuint *buffers);
typedef void (APIENTRYP PFNGLGENPROGRAMSARBPROC)(GLsizei n, GLuint *programs);
typedef void (APIENTRYP PFNGLGETBUFFERPARAMETERIVARBPROC)(GLenum target, GLenum pname, GLint *params);
typedef void (APIENTRYP PFNGLGETBUFFERPOINTERVARBPROC)(GLenum target, GLenum pname, void **params);
typedef void (APIENTRYP PFNGLGETBUFFERSUBDATAARBPROC)(GLenum target, GLintptrARB offset, GLsizeiptrARB size, void *data);
typedef void (APIENTRYP PFNGLGETCOMPRESSEDTEXIMAGEARBPROC)(GLenum target, GLint level, void *img);
typedef GLboolean (APIENTRYP PFNGLISBUFFERARBPROC)(GLuint buffer);
typedef void *(APIENTRYP PFNGLMAPBUFFERARBPROC)(GLenum target, GLenum access);
typedef void (APIENTRYP PFNGLPROGRAMENVPARAMETER4FVARBPROC)(GLenum target, GLuint index, const GLfloat *params);
typedef void (APIENTRYP PFNGLPROGRAMLOCALPARAMETER4FVARBPROC)(GLenum target, GLuint index, const GLfloat *params);
typedef void (APIENTRYP PFNGLPROGRAMSTRINGARBPROC)(GLenum target, GLenum format, GLsizei len, const void *string);
typedef void (APIENTRYP PFNGLSTENCILOPSEPARATEPROC)(GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass);
typedef GLboolean (APIENTRYP PFNGLUNMAPBUFFERARBPROC)(GLenum target);
typedef void (APIENTRYP PFNGLVERTEXATTRIBPOINTERARBPROC)(GLuint index, GLint size, GLenum type, GLboolean normalized,
                                                         GLsizei stride, const void *pointer);

#endif /* DC_SDL_OPENGL_SHIM_H */
