// Dreamcast port: the drawing functions of the engine on top of
// sam/sys/sam_render.cpp. Included by Gfx_wrapper.cpp in place of
// Gfx_wrapper_OpenGL.cpp and with the same names. GNU GPL v2, see COPYING.txt.

#include "../../../../sam/sys/sam_render.h"

static ULONG _ulBoundTexture = 0;
static const GFXVertex4 *_pvtxArray = NULL;
static const FLOAT *_pfTexCoords = NULL;
static BOOL _bTexCoords4 = FALSE;
static const ULONG *_pulColors = NULL;
static ULONG _ulConstantColor = 0xFFFFFFFF;  // in memory order R,G,B,A

static void ogl_EnableTexture(void)     { GFX_abTexture[GFX_iActiveTexUnit] = TRUE; }
static void ogl_DisableTexture(void)    { GFX_abTexture[GFX_iActiveTexUnit] = FALSE; }
static void ogl_EnableDepthTest(void)   { GFX_bDepthTest = TRUE; }
static void ogl_DisableDepthTest(void)  { GFX_bDepthTest = FALSE; }
static void ogl_EnableDepthBias(void)   {}
static void ogl_DisableDepthBias(void)  {}
static void ogl_EnableDepthWrite(void)  { GFX_bDepthWrite = TRUE; }
static void ogl_DisableDepthWrite(void) { GFX_bDepthWrite = FALSE; }
static void ogl_EnableDither(void)      { GFX_bDithering = TRUE; }
static void ogl_DisableDither(void)     { GFX_bDithering = FALSE; }
static void ogl_EnableAlphaTest(void)   { GFX_bAlphaTest = TRUE; }
static void ogl_DisableAlphaTest(void)  { GFX_bAlphaTest = FALSE; }
static void ogl_EnableBlend(void)       { GFX_bBlending = TRUE; }
static void ogl_DisableBlend(void)      { GFX_bBlending = FALSE; }
static void ogl_EnableClipping(void)    { GFX_bClipping = TRUE; }
static void ogl_DisableClipping(void)   { GFX_bClipping = FALSE; }
static void ogl_EnableClipPlane(void)   { GFX_bClipPlane = TRUE;  SamR_ClipPlane( NULL, true); }
static void ogl_DisableClipPlane(void)  { GFX_bClipPlane = FALSE; SamR_ClipPlane( NULL, false); }
static void ogl_EnableColorArray(void)  { GFX_bColorArray = TRUE; }
static void ogl_DisableColorArray(void) { GFX_bColorArray = FALSE; }
static void ogl_EnableTruform(void)     {}
static void ogl_DisableTruform(void)    {}

static void ogl_BlendFunc( GfxBlend eSrc, GfxBlend eDst) { GFX_eBlendSrc = eSrc;  GFX_eBlendDst = eDst; }
static void ogl_SetColorMask( ULONG ulColorMask) { _ulCurrentColorMask = ulColorMask; }
static void ogl_DepthFunc( GfxComp eFunc) { GFX_eDepthFunc = eFunc; }

static void ogl_DepthRange( FLOAT fMin, FLOAT fMax)
{
  GFX_fMinDepthRange = fMin;
  GFX_fMaxDepthRange = fMax;
  SamR_DepthRange( fMin, fMax);
}

static void ogl_CullFace( GfxFace eFace)  { GFX_eCullFace = eFace; }
static void ogl_FrontFace( GfxFace eFace) { GFX_bFrontFace = (eFace==GFX_CCW); }
static void ogl_ClipPlane( const DOUBLE *pdViewPlane) { SamR_ClipPlane( pdViewPlane, GFX_bClipPlane!=0); }
static void ogl_SetTextureMatrix( const FLOAT *pfMatrix) { SamR_TextureMatrix(pfMatrix); }

static void ogl_SetViewMatrix( const FLOAT *pfMatrix)
{
  if( pfMatrix==NULL && !GFX_bViewMatrix) return;
  GFX_bViewMatrix = (pfMatrix!=NULL);
  SamR_View(pfMatrix);
}

static void ogl_SetOrtho( const FLOAT fLeft,   const FLOAT fRight, const FLOAT fTop,
                          const FLOAT fBottom, const FLOAT fNear,  const FLOAT fFar,
                          const BOOL bSubPixelAdjust)
{
  if( GFX_fLastL==fLeft  && GFX_fLastT==fTop    && GFX_fLastN==fNear
   && GFX_fLastR==fRight && GFX_fLastB==fBottom && GFX_fLastF==fFar) return;
  GFX_fLastL = fLeft;   GFX_fLastT = fTop;     GFX_fLastN = fNear;
  GFX_fLastR = fRight;  GFX_fLastB = fBottom;  GFX_fLastF = fFar;
  FLOAT m[16] = { 0 };
  m[0]  =  2/(fRight-fLeft);
  m[5]  =  2/(fTop-fBottom);
  m[10] = -2/(fFar-fNear);
  m[12] = -(fRight+fLeft)/(fRight-fLeft);
  m[13] = -(fTop+fBottom)/(fTop-fBottom);
  m[14] = -(fFar+fNear)/(fFar-fNear);
  m[15] = 1;
  SamR_Projection(m);
}

static void ogl_SetFrustum( const FLOAT fLeft, const FLOAT fRight,
                            const FLOAT fTop,  const FLOAT fBottom,
                            const FLOAT fNear, const FLOAT fFar)
{
  // the signs keep it apart from the orthographic projection
  if( GFX_fLastL==-fLeft  && GFX_fLastT==-fTop    && GFX_fLastN==-fNear
   && GFX_fLastR==-fRight && GFX_fLastB==-fBottom && GFX_fLastF==-fFar) return;
  GFX_fLastL = -fLeft;   GFX_fLastT = -fTop;     GFX_fLastN = -fNear;
  GFX_fLastR = -fRight;  GFX_fLastB = -fBottom;  GFX_fLastF = -fFar;
  FLOAT m[16] = { 0 };
  m[0]  = 2*fNear/(fRight-fLeft);
  m[5]  = 2*fNear/(fTop-fBottom);
  m[8]  = (fRight+fLeft)/(fRight-fLeft);
  m[9]  = (fTop+fBottom)/(fTop-fBottom);
  m[10] = -(fFar+fNear)/(fFar-fNear);
  m[11] = -1;
  m[14] = -2*fFar*fNear/(fFar-fNear);
  SamR_Projection(m);
}

static void ogl_PolygonMode( GfxPolyMode ePolyMode) {}

static void ogl_SetTextureWrapping( enum GfxWrap eWrapU, enum GfxWrap eWrapV)
{
  _tpGlobal[GFX_iActiveTexUnit].tp_eWrapU = eWrapU;
  _tpGlobal[GFX_iActiveTexUnit].tp_eWrapV = eWrapV;
}

static void ogl_SetTextureModulation( INDEX iScale) { GFX_iTexModulation[GFX_iActiveTexUnit] = iScale; }
static void ogl_GenerateTexture( ULONG &ulTexObject) { ulTexObject = SamR_NewTexture(); }

static void ogl_DeleteTexture( ULONG &ulTexObject)
{
  if( ulTexObject==NONE) return;
  SamR_DeleteTexture(ulTexObject);
  if( _ulBoundTexture==ulTexObject) _ulBoundTexture = 0;
  ulTexObject = NONE;
}

static void ogl_SetVertexArray( GFXVertex4 *pvtx, INDEX ctVtx)
{
  GFX_ctVertices = ctVtx;
  _pvtxArray   = pvtx;
  _pfTexCoords = NULL;
  _pulColors   = NULL;
  GFX_bColorArray = FALSE;
}

static void ogl_SetNormalArray( GFXNormal *pnor) {}
static void ogl_SetTexCoordArray( GFXTexCoord *ptex, BOOL b4) { _pfTexCoords = (const FLOAT*)ptex;  _bTexCoords4 = b4; }
static void ogl_SetColorArray( GFXColor *pcol) { _pulColors = (const ULONG*)pcol;  GFX_bColorArray = TRUE; }

static void ogl_SetConstantColor( COLOR col)
{
  GFX_bColorArray  = FALSE;
  _ulConstantColor = ByteSwap(col);
}

static UBYTE BlendForPVR( GfxBlend eBlend)
{
  switch( eBlend) {
  case GFX_ZERO:          return SAM_ZERO;
  case GFX_SRC_COLOR:
  case GFX_DST_COLOR:     return SAM_OTHER_COLOR;
  case GFX_INV_SRC_COLOR:
  case GFX_INV_DST_COLOR: return SAM_INV_OTHER_COLOR;
  case GFX_SRC_ALPHA:     return SAM_SRC_ALPHA;
  case GFX_INV_SRC_ALPHA: return SAM_INV_SRC_ALPHA;
  default:                return SAM_ONE;
  }
}

static BOOL StateForPVR( SamState &st)
{
  // drawing to the depth buffer alone is of no use here, see SamR_Hole
  if( (_ulCurrentColorMask&(CT_RMASK|CT_GMASK|CT_BMASK))==0) return FALSE;
  st.textured   = GFX_abTexture[0] && _ulBoundTexture!=0 && _pfTexCoords!=NULL;
  st.blend      = GFX_bBlending && !(GFX_eBlendSrc==GFX_ONE && GFX_eBlendDst==GFX_ZERO);
  st.alphaTest  = GFX_bAlphaTest!=0;
  st.depthTest  = GFX_bDepthTest!=0;
  st.depthWrite = GFX_bDepthWrite!=0;
  st.clampU     = _tpGlobal[0].tp_eWrapU==GFX_CLAMP;
  st.clampV     = _tpGlobal[0].tp_eWrapV==GFX_CLAMP;
  st.doubled    = GFX_iTexModulation[0]==2;
  st.source     = BlendForPVR(GFX_eBlendSrc);
  st.target     = BlendForPVR(GFX_eBlendDst);
  st.texture    = _ulBoundTexture;
  st.cull = 0;
  if( GFX_eCullFace!=GFX_NONE) st.cull = ((GFX_eCullFace==GFX_FRONT)==(GFX_bFrontFace!=0)) ? +1 : -1;
  return TRUE;
}

static void DrawWithState( const void *pvPositions, INDEX iStride, INDEX ctVertices, INDEX ctElem, const INDEX *pidx)
{
  SamState st;
  if( !StateForPVR(st)) {
    SamR_Hole( pvPositions, iStride, (const int*)pidx, ctElem);
    return;
  }
  SamR_Draw( st, pvPositions, iStride, ctVertices, _pfTexCoords, _bTexCoords4!=0,
             (const uint32_t*)(GFX_bColorArray ? _pulColors : NULL), _ulConstantColor, (const int*)pidx, ctElem);
}

static void ogl_DrawElements( INDEX ctElem, INDEX *pidx)
{
  if( pidx==NULL) {
    // quads one after the other
    const INDEX ctQuads = ctElem/4;
    if( _aiCommonQuads.Count()<ctQuads*6) AddQuadElements( ctQuads);
    pidx   = &_aiCommonQuads[0];
    ctElem = ctQuads*6;
  }
  _pGfx->gl_ctTotalTriangles += ctElem/3;
  DrawWithState( _pvtxArray, sizeof(GFXVertex4), GFX_ctVertices, ctElem, pidx);
}

// strips of the points that went to SamR_Project, see there
extern void PVR_DrawStrips( const UWORD *puwPoints, const UWORD *puwStrips, INDEX ctStrips)
{
  SamState st;
  if( !StateForPVR(st)) return;
  SamR_DrawStrips( st, _pfTexCoords, (const uint32_t*)(GFX_bColorArray ? _pulColors : NULL), _ulConstantColor, puwPoints, puwStrips, ctStrips);
}

static void ogl_Finish(void) {}
static void ogl_LockArrays(void) {}


// TEXTURES

void MimicTexParams_OGL( CTexParams &tpLocal)
{
  tpLocal.tp_iFilter = _tpGlobal[0].tp_iFilter;
}

void UploadTexture_OGL( ULONG *pulTexture, PIX pixSizeU, PIX pixSizeV, GLenum eInternalFormat, BOOL bUseSubImage)
{
  SamFormat eFormat = SAM_RGB565;
  if( eInternalFormat==GL_RGB5_A1) eFormat = SAM_ARGB1555;
  else if( eInternalFormat==GL_RGBA4 || eInternalFormat==GL_RGBA8 || eInternalFormat==GL_LUMINANCE8_ALPHA8) eFormat = SAM_ARGB4444;
  extern BOOL _bUploadSingleMipmap;
  SamR_Upload( _ulBoundTexture, (const uint32_t*)pulTexture, pixSizeU, pixSizeV, eFormat);
}

INDEX GetFormatPixRatio_OGL( GLenum eFormat) { return 2; }
INDEX GetTexturePixRatio_OGL( GLuint uiBindNo) { return 2; }
extern INDEX AdjustDitheringType_OGL( GLenum eFormat, INDEX iDitheringType) { return iDitheringType; }


// The few places that talk to OpenGL directly (points and lines of DrawPort.cpp)
// get these functions through the pgl pointers, see Gfx_PVR.cpp.

static GLenum _eImmediate;
static CStaticStackArray<GFXVertex> _avtxImmediate;
static CStaticStackArray<GFXTexCoord> _atexImmediate;
static GFXTexCoord _texImmediate;
static FLOAT _fPointSize = 1;

static void __stdcall imm_PointSize( GLfloat fSize) { _fPointSize = fSize; }
static void __stdcall imm_Begin( GLenum eMode) { _eImmediate = eMode; _avtxImmediate.PopAll(); _atexImmediate.PopAll(); _texImmediate.st.s = _texImmediate.st.t = 0; }
static void __stdcall imm_TexCoord2f( GLfloat s, GLfloat t) { _texImmediate.st.s = s;  _texImmediate.st.t = t; }

static void __stdcall imm_Vertex3f( GLfloat x, GLfloat y, GLfloat z)
{
  // a point becomes a square, a line a thin rectangle
  GFXVertex &vtx = _avtxImmediate.Push();
  vtx.x = x;  vtx.y = y;  vtx.z = z;
  _atexImmediate.Push() = _texImmediate;
}

static void __stdcall imm_Vertex2f( GLfloat x, GLfloat y) { imm_Vertex3f( x, y, 0); }

static void __stdcall imm_End(void)
{
  const INDEX ct = _avtxImmediate.Count();
  FLOAT *const pfTexOld = (FLOAT*)_pfTexCoords;
  const INDEX aiQuad[6] = { 0,1,2, 2,1,3 };
  const GfxFace eCullOld = GFX_eCullFace;
  const BOOL bColorOld = GFX_bColorArray;
  GFX_eCullFace = GFX_NONE;
  GFX_bColorArray = FALSE;
  for( INDEX i=0; i<ct; ) {
    GFXVertex3 av[4];
    GFXTexCoord at[4];
    if( _eImmediate==GL_LINES) {
      if( i+1>=ct) break;
      const GFXVertex &v0 = _avtxImmediate[i], &v1 = _avtxImmediate[i+1];
      const BOOL bSteep = Abs(v1.y-v0.y) > Abs(v1.x-v0.x);
      const FLOAT fX = bSteep ? 1.0f : 0.0f, fY = 1.0f-fX;
      for( INDEX k=0; k<4; k++) {
        const GFXVertex &v = (k&2) ? v1 : v0;
        av[k].x = v.x + ((k&1) ? fX : 0);
        av[k].y = v.y + ((k&1) ? fY : 0);
        av[k].z = v.z;
        at[k] = _atexImmediate[i+(k>>1)];
      }
      i += 2;
    } else {
      const GFXVertex &v = _avtxImmediate[i];
      for( INDEX k=0; k<4; k++) {
        av[k].x = v.x + ((k&1) ? _fPointSize : -_fPointSize)*0.5f;
        av[k].y = v.y + ((k&2) ? _fPointSize : -_fPointSize)*0.5f;
        av[k].z = v.z;
        at[k] = _atexImmediate[i];
      }
      i++;
    }
    _pfTexCoords = (const FLOAT*)at;
    _bTexCoords4 = FALSE;
    DrawWithState( av, sizeof(av[0]), 4, 6, aiQuad);
  }
  _pfTexCoords = pfTexOld;
  GFX_eCullFace = eCullOld;
  GFX_bColorArray = bColorOld;
}

void PVR_SetImmediateFunctions(void)
{
  pglPointSize  = &imm_PointSize;
  pglBegin      = &imm_Begin;
  pglEnd        = &imm_End;
  pglVertex2f   = &imm_Vertex2f;
  pglVertex3f   = &imm_Vertex3f;
  pglTexCoord2f = &imm_TexCoord2f;
}

BOOL _bUploadSingleMipmap = FALSE;
static void __stdcall pvr_BindTexture( GLenum eTarget, GLuint uiTexture) { _ulBoundTexture = uiTexture; }
void PVR_SetBindFunction(void) { pglBindTexture = &pvr_BindTexture; }
