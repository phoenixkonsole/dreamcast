// Dreamcast port: start and end of the graphics. Takes the place of
// Gfx_OpenGL.cpp, Gfx_OpenGL_Textures.cpp and SDL/SDLOpenGL.cpp.
// GNU GPL v2, see COPYING.txt.
#include "Engine/StdH.h"

#include <Engine/Graphics/GfxLibrary.h>
#include <Engine/Base/Translation.h>
#include <Engine/Base/Console.h>
#include <Engine/Graphics/OpenGL.h>
#include <Engine/Graphics/ViewPort.h>
#include <Engine/Graphics/Texture.h>
#include <Engine/Templates/DynamicContainer.cpp>
#include <Engine/Templates/Stock_CTextureData.h>
#include <Engine/Base/ListIterator.inl>

#include "../../../../sam/sys/sam_render.h"

extern ULONG _fog_ulTexture;
extern ULONG _haze_ulTexture;
extern ULONG _ulPatternTexture;

BOOL _TBCapability = FALSE;
BOOL glbUsingVARs = FALSE;

#define DLLFUNCTION(dll, output, name, inputs, params, required) \
  output (__stdcall *p##name) inputs = NULL;
#include "gl_functions.h"
#undef DLLFUNCTION
void (__stdcall *pglLockArraysEXT)(GLint first, GLsizei count) = NULL;
void (__stdcall *pglUnlockArraysEXT)(void) = NULL;
void (__stdcall *pglActiveTextureARB)(GLenum texunit) = NULL;
void (__stdcall *pglClientActiveTextureARB)(GLenum texunit) = NULL;
void (__stdcall *pglPNTrianglesiATI)( GLenum pname, GLint param) = NULL;
void (__stdcall *pglPNTrianglesfATI)( GLenum pname, GLfloat param) = NULL;

// The caller removes the arguments, so one empty function serves for all of them.
static ULONG __cdecl pgl_nothing(void) { return 0; }

static void __stdcall pvr_Viewport( GLint x, GLint y, GLsizei w, GLsizei h) { SamR_Viewport( x, y, w, h); }
static void __stdcall pvr_Scissor(  GLint x, GLint y, GLsizei w, GLsizei h) { SamR_Scissor( x, y, w, h); }
static void __stdcall pvr_ClearColor( GLclampf r, GLclampf g, GLclampf b, GLclampf a) { SamR_ClearColor( r, g, b); }

BOOL CGfxLibrary::InitDriver_OGL( BOOL b3Dfx)
{
  ASSERT( gl_hiDriver==NONE);
  #define DLLFUNCTION(dll, output, name, inputs, params, required) p##name = (output (__stdcall*) inputs)&pgl_nothing;
  #include "gl_functions.h"
  #undef DLLFUNCTION
  extern void PVR_SetImmediateFunctions(void);
  extern void PVR_SetBindFunction(void);
  PVR_SetImmediateFunctions();
  PVR_SetBindFunction();
  pglViewport   = &pvr_Viewport;
  pglScissor    = &pvr_Scissor;
  pglClearColor = &pvr_ClearColor;
  return TRUE;
}

void CGfxLibrary::PlatformEndDriver_OGL(void) {}
BOOL CGfxLibrary::CreateContext_OGL( HDC hdc) { gl_iCurrentDepth = 32; return TRUE; }
BOOL CGfxLibrary::SetupPixelFormat_OGL( HDC hdc, BOOL bReport) { return TRUE; }
void CGfxLibrary::AddExtension_OGL( ULONG ulFlag, const char *strName) { gl_ulFlags |= ulFlag; }
void CGfxLibrary::TestExtension_OGL( ULONG ulFlag, const char *strName) {}

void CGfxLibrary::InitContext_OGL(void)
{
  extern BOOL GFX_abTexture[GFX_MAXTEXUNITS];
  extern INDEX GFX_iTexModulation[GFX_MAXTEXUNITS];
  extern BOOL GFX_bDithering, GFX_bBlending, GFX_bDepthTest, GFX_bAlphaTest, GFX_bClipPlane;
  extern BOOL GFX_bFrontFace, GFX_bDepthWrite, GFX_bViewMatrix, GFX_bTruform, GFX_bClipping, GFX_bColorArray;
  extern INDEX GFX_iActiveTexUnit, GFX_ctVertices;
  extern GfxFace GFX_eCullFace;
  extern GfxComp GFX_eDepthFunc;
  extern GfxBlend GFX_eBlendSrc, GFX_eBlendDst;
  extern FLOAT GFX_fLastL, GFX_fLastR, GFX_fLastT, GFX_fLastB, GFX_fLastN, GFX_fLastF;
  for( INDEX iUnit=0; iUnit<GFX_MAXTEXUNITS; iUnit++) {
    GFX_abTexture[iUnit] = FALSE;
    GFX_iTexModulation[iUnit] = 1;
    _tpGlobal[iUnit].Clear();
  }
  GFX_abTexture[0] = TRUE;
  GFX_iActiveTexUnit = 0;
  GFX_ctVertices = 0;
  GFX_fLastL = GFX_fLastR = GFX_fLastT = GFX_fLastB = GFX_fLastN = GFX_fLastF = 0;
  GFX_bBlending = GFX_bDepthTest = GFX_bAlphaTest = GFX_bClipPlane = GFX_bDepthWrite = FALSE;
  GFX_bTruform = GFX_bColorArray = FALSE;
  GFX_bDithering = GFX_bFrontFace = GFX_bViewMatrix = GFX_bClipping = TRUE;
  GFX_eCullFace = GFX_NONE;
  GFX_eDepthFunc = GFX_LESS_EQUAL;
  GFX_eBlendSrc = GFX_eBlendDst = GFX_ONE;

  SamR_Init();
  gfxDepthRange( 0.0f, 1.0f);

  CDisplayAdapter &da = gl_gaAPI[GAT_OGL].ga_adaAdapter[gl_iCurrentAdapter];
  da.da_strVendor   = "NEC";
  da.da_strRenderer = "PowerVR2";
  da.da_strVersion  = "1";
  go_strExtensions = go_strSupportedExtensions = go_strWinExtensions = "";
  gl_ctMaxStreams = 1;
  gl_ctTextureUnits = gl_ctRealTextureUnits = 1;
  gl_ulFlags &= ~(GLF_TEXTURECOMPRESSION|GLF_32BITTEXTURES);
  gl_pixMaxTextureDimension = 1024;
  gl_fMaxTextureLODBias = 0.0f;
  gl_iMaxTextureAnisotropy = 1;
  gl_iTessellationLevel = gl_iMaxTessellationLevel = 0;
  gl_dwVertexShader = NONE;

  extern PIX _fog_pixSizeH, _fog_pixSizeL, _haze_pixSize;
  extern CTexParams _tpPattern;
  extern ULONG _ulLastUploadedPattern;
  gfxGenerateTexture( _fog_ulTexture);
  gfxGenerateTexture( _haze_ulTexture);
  gfxGenerateTexture( _ulPatternTexture);
  _fog_pixSizeH = _fog_pixSizeL = _haze_pixSize = 0;
  _ulLastUploadedPattern = 0;
  _tpPattern.Clear();

  extern INDEX gap_iTextureFiltering, gap_iTextureAnisotropy;
  extern FLOAT gap_fTextureLODBias;
  gfxSetTextureFiltering( gap_iTextureFiltering, gap_iTextureAnisotropy);
  gfxSetTextureBiasing( gap_fTextureLODBias);

  extern BOOL _bNeedPretouch;
  _bNeedPretouch = FALSE;
  gl_bAllowProbing = FALSE;
  extern void UpdateGfxSysCVars(void);
  UpdateGfxSysCVars();
  extern void ReloadTextures(void);
  ReloadTextures();
}

BOOL CGfxLibrary::SetCurrentViewport_OGL( CViewPort *pvp)
{
  if( gl_ulFlags & GLF_INITONNEXTWINDOW) {
    gl_ulFlags &= ~GLF_INITONNEXTWINDOW;
    if( !CreateContext_OGL(NULL)) return FALSE;
    gl_pvpActive = pvp;
    InitContext_OGL();
    gl_ulFlags |= GLF_HASACCELERATION;
  }
  pvp->vp_ctDisplayChanges = gl_ctDriverChanges;
  gl_pvpActive = pvp;
  return TRUE;
}

void CGfxLibrary::EndDriver_OGL(void)
{
  if( _pTextureStock!=NULL) {
    {FOREACHINDYNAMICCONTAINER( _pTextureStock->st_ctObjects, CTextureData, ittd) {
      ittd->td_tpLocal.Clear();
      ittd->Unbind();
    }}
  }
  gfxDeleteTexture( _fog_ulTexture);
  gfxDeleteTexture( _haze_ulTexture);
  gfxDeleteTexture( _ulPatternTexture);
  _ptdFlat->td_tpLocal.Clear();
  _ptdFlat->Unbind();
}

extern void SetTBufferEffect( BOOL bEnable) {}
