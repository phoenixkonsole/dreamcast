// PC only: builds a small level of its own with the tools the world editor of
// the engine uses, so the port can be tested without the data of the game:
//   SAM_MKWORLD=1 build/sam/host/sam      writes Levels/Test.wld and its textures
// GNU GPL v2.
#ifndef _arch_dreamcast
#include <Engine/Engine.h>
#include <Engine/Math/Object3D.h>
#include <Engine/Graphics/ImageInfo.h>
#include <Engine/Templates/StaticArray.cpp>
#include <Engine/Templates/DynamicArray.cpp>
#include <Engine/World/WorldEditingProfile.h>
#include <Engine/Classes/BaseEvents.h>
#define DECL_DLL
#include "Entities/WorldBase.h"

enum { T_FLOOR, T_WALL, T_CEILING, T_CRATE, T_COUNT };
static const char *const astrTextures[T_COUNT] = {
  "Textures\\Test\\Floor.tex", "Textures\\Test\\Wall.tex", "Textures\\Test\\Ceiling.tex", "Textures\\Test\\Crate.tex" };

static UBYTE Noise( INDEX x, INDEX y, INDEX n)
{
  ULONG u = x*374761393u + y*668265263u + n*2147483647u;
  u = (u^(u>>13))*1274126177u;
  return UBYTE((u^(u>>16))&0xFF);
}

static void MakeTextures(void)
{
  const PIX N = 128;
  static UBYTE aub[N*N*3];
  for( INDEX i=0; i<T_COUNT; i++) {
    for( INDEX y=0; y<N; y++) for( INDEX x=0; x<N; x++) {
      FLOAT f = 0.75f + Noise( x, y, i)/255.0f*0.15f + Noise( x/8, y/8, i)/255.0f*0.1f;
      FLOAT3D v;
      if( i==T_FLOOR) {                       // slabs
        if( x%64<2 || y%64<2) f *= 0.6f;
        v = FLOAT3D( 205, 180, 130);
      } else if( i==T_WALL) {                 // sandstone blocks
        const INDEX iRow = y/32;
        if( y%32<2 || (x+(iRow&1)*32)%64<2) f *= 0.55f;
        f *= 0.9f+0.1f*Noise( (x+(iRow&1)*32)/64, iRow, 7)/255.0f;
        v = FLOAT3D( 220, 170, 105);
      } else if( i==T_CEILING) {
        if( x%32<3) f *= 0.6f;
        v = FLOAT3D( 120, 85, 55);
      } else {                                // crate
        const BOOL bFrame = x<12 || y<12 || x>=N-12 || y>=N-12 || Abs(x-y)<7;
        if( !bFrame && x%20<2) f *= 0.5f;
        v = bFrame ? FLOAT3D( 170, 115, 60) : FLOAT3D( 130, 85, 45);
      }
      for( INDEX c=0; c<3; c++) aub[(y*N+x)*3+c] = UBYTE(Clamp( v(c+1)*f, 0.0f, 255.0f));
    }
    CImageInfo ii;
    ii.Attach( aub, N, N, 24);
    CTextureData td;
    td.Create_t( &ii, 4096, 15, FALSE);       // 4 meters
    ii.Detach();
    CTFileStream strm;
    strm.Create_t( CTString(astrTextures[i]));
    td.Write_t( &strm);
    strm.Close();
  }
}

// A box: a room (seen from the inside) or a block.
static CEntity *MakeBox( CWorld &wo, FLOAT3D v0, FLOAT3D v1, BOOL bRoom, INDEX iFloor, INDEX iWall, INDEX iCeiling, COLOR colAmbient)
{
  CPlacement3D plZero( FLOAT3D(0,0,0), ANGLE3D(0,0,0));
  CEntity *pen = wo.CreateEntity_t( plZero, CTFILENAME("Classes\\WorldBase.ecl"));
  pen->Initialize();
  CObject3D ob;
  CObjectSector *posc = ob.ob_aoscSectors.New();
  posc->osc_colColor = C_WHITE|CT_OPAQUE;
  posc->osc_colAmbient = colAmbient;
  posc->osc_ulFlags[0] = posc->osc_ulFlags[1] = posc->osc_ulFlags[2] = 0;
  CObjectMaterial *pomt = posc->osc_aomtMaterials.New();
  pomt->omt_Name = astrTextures[iWall];     // the default texture
  pomt->omt_Color = C_WHITE|CT_OPAQUE;
  for( INDEX iAxis=1; iAxis<=3; iAxis++) for( INDEX iSide=0; iSide<2; iSide++) {
    const INDEX a = iAxis%3+1, b = a%3+1;
    DOUBLE3D av[4];
    for( INDEX i=0; i<4; i++) {
      av[i](iAxis) = iSide ? v1(iAxis) : v0(iAxis);
      av[i](a) = (i==1 || i==2) ? v1(a) : v0(a);
      av[i](b) = i>=2 ? v1(b) : v0(b);
    }
    // counterclockwise seen from +axis; must face out for blocks, in for rooms
    if( (iSide==1)==(bRoom!=FALSE)) { Swap( av[1], av[3]); }
    posc->CreatePolygon( 4, av, *pomt, 0, FALSE);
  }
  ob.Optimize();
  CBrush3D *pbr = pen->GetBrush();
  pbr->Clear();
  pbr->AddMipBrushFromObject3D_t( ob, 1E6f);
  FOREACHINLIST( CBrushMip, bm_lnInBrush, pbr->br_lhBrushMips, itbm) {
    FOREACHINDYNAMICARRAY( itbm->bm_abscSectors, CBrushSector, itbsc) {
      FOREACHINSTATICARRAY( itbsc->bsc_abpoPolygons, CBrushPolygon, itbpo) {
        const FLOAT fY = itbpo->bpo_pbplPlane->bpl_plAbsolute(2);
        const INDEX iTex = fY>0.5f ? iFloor : fY<-0.5f ? iCeiling : iWall;
        itbpo->bpo_abptTextures[0].bpt_toTexture.SetData_t( CTString(astrTextures[iTex]));
        itbpo->bpo_abptTextures[0].s.bpt_colColor = C_WHITE|CT_OPAQUE;
        itbpo->bpo_ulFlags |= BPOF_HASDIRECTIONALLIGHT;
        itbpo->bpo_colShadow = C_WHITE|CT_OPAQUE;
        itbpo->bpo_colColor = C_WHITE|CT_OPAQUE;
        itbpo->bpo_bppProperties.bpp_ubShadowBlend = BPT_BLEND_SHADE;
        itbpo->bpo_bppProperties.bpp_sbShadowClusterSize = 0;
      }
    }
  }
  pbr->CalculateBoundingBoxes();
  return pen;
}

static CWorld *_pwo;
static CEntity *_penBase;

static void Add( FLOAT3D v0, FLOAT3D v1, BOOL bRoom, INDEX iFloor, INDEX iWall, INDEX iCeiling)
{
  CWorld wo;
  CEntity *pen = MakeBox( wo, v0, v1, bRoom, iFloor, iWall, iCeiling, RGBToColor( 50, 48, 56)|CT_OPAQUE);
  _pwo->CSGAdd( *_penBase, wo, *pen, CPlacement3D( FLOAT3D(0,0,0), ANGLE3D(0,0,0)));
}

template<class T> static void Set( CEntity *pen, const char *strName, const T &value)
{
  CEntityProperty *pep = pen->PropertyForName( CTString(strName));
  if( pep==NULL) ThrowF_t( "no property '%s'", strName);
  ENTITYPROPERTY( pen, pep->ep_slOffset, T) = value;
}

static CEntity *Put( const char *strClass, FLOAT3D v, FLOAT fHeading=0)
{
  CTFileName fnm = CTString("Classes\\")+strClass+".ecl";
  return _pwo->CreateEntity_t( CPlacement3D( v, ANGLE3D( AngleDeg(fHeading),0,0)), fnm);
}

static void PutLight( FLOAT3D v, INDEX iType, COLOR col, FLOAT fRange, ANGLE3D a=ANGLE3D(0,0,0))
{
  CEntity *pen = _pwo->CreateEntity_t( CPlacement3D( v, a), CTFILENAME("Classes\\Light.ecl"));
  Set( pen, "Type", iType);
  Set( pen, "Color", col);
  Set( pen, "Fall-off", fRange);
  Set( pen, "Hot-spot", fRange*0.2f);
  pen->Initialize();
}

int MakeWorld(void)
{
  MakeTextures();
  _pwo = new CWorld;
  _penBase = _pwo->CreateEntity_t( CPlacement3D( FLOAT3D(0,0,0), ANGLE3D(0,0,0)), CTFILENAME("Classes\\WorldBase.ecl"));
  _penBase->Initialize();
  EFirstWorldBase eFirst;
  _penBase->SendEvent(eFirst);
  CEntity::HandleSentEvents();

  // a big hall, a corridor and a second room; the walls between them are
  // opened where they touch
  Add( FLOAT3D(-20,0,-24), FLOAT3D( 20,10, 16), TRUE, T_FLOOR, T_WALL, T_CEILING);
  Add( FLOAT3D( -3,0,-40), FLOAT3D(  3, 4,-24), TRUE, T_FLOOR, T_WALL, T_CEILING);
  Add( FLOAT3D(-14,0,-68), FLOAT3D( 14, 8,-40), TRUE, T_FLOOR, T_WALL, T_CEILING);
  static const FLOAT af[][6] = {              // center, width, height, depth
    { -8,0,-6, 2,2,2 }, { -8,2,-6, 1.5f,1.5f,1.5f }, { -5,0,-7, 2,2,2 }, { 9,0,-10, 3,3,3 }, { 12,0,2, 2,2,2 },
    { -14,0,-18, 2,10,2 }, { 14,0,-18, 2,10,2 }, { -14,0,8, 2,10,2 }, { 14,0,8, 2,10,2 },
    { -6,0,-54, 2,8,2 }, { 6,0,-54, 2,8,2 }, { 0,0,-62, 4,1,3 } };
  for( INDEX i=0; i<ARRAYCOUNT(af); i++) {
    const FLOAT *f = af[i];
    const BOOL bPillar = f[4]>=8;
    const INDEX iTex = bPillar ? T_WALL : T_CRATE;
    Add( FLOAT3D( f[0]-f[3]/2, f[1], f[2]-f[5]/2), FLOAT3D( f[0]+f[3]/2, f[1]+f[4], f[2]+f[5]/2), FALSE, iTex, iTex, iTex);
  }

  PutLight( FLOAT3D( 0, 8,  -4), 0, RGBToColor( 255, 230, 180)|CT_OPAQUE, 30);
  PutLight( FLOAT3D( 0, 3, -32), 0, RGBToColor( 120, 160, 255)|CT_OPAQUE, 12);
  PutLight( FLOAT3D( 0, 6, -50), 0, RGBToColor( 255, 150,  90)|CT_OPAQUE, 25);

  CEntity *pen = Put( "PlayerMarker", FLOAT3D( 0, 0.5f, 12), 0);
  Set( pen, "Give Weapons", INDEX(0x3F));
  Set( pen, "Max ammo ratio", FLOAT(0.5f));
  pen->Initialize();
  static const struct { const char *strClass; FLOAT x, z; INDEX iType; } aEnemies[] = {
    { "Headman", -4, -14, 0 }, { "Headman", 4, -16, 1 }, { "Boneman", 0, -48, -1 }, { "Werebull", 0, -58, -1 }, { "Headman", 6, -20, 2 } };
  for( INDEX i=0; i<ARRAYCOUNT(aEnemies); i++) {
    pen = Put( aEnemies[i].strClass, FLOAT3D( aEnemies[i].x, 0.5f, aEnemies[i].z), 180);
    if( aEnemies[i].iType>=0) Set( pen, "Type", aEnemies[i].iType);
    pen->Initialize();
  }
  for( INDEX i=0; i<4; i++) {
    pen = Put( "HealthItem", FLOAT3D( -6+i*4.0f, 0.5f, 4));
    Set( pen, "Type", INDEX(i));
    pen->Initialize();
  }
  pen = Put( "WeaponItem", FLOAT3D( 5, 0.5f, 8));
  Set( pen, "Type", INDEX(4));
  pen->Initialize();
  CEntity::HandleSentEvents();

  _pwo->SetName( CTString("Test level"));
  _pwo->SetBackgroundColor( C_BLACK|CT_OPAQUE);
  _pwo->SetSpawnFlags( 0xFFFFFFFF);
  _pwo->CalculateDirectionalShadows();
  _pwo->CalculateNonDirectionalShadows();
  INDEX ctPolygons = 0;
  FOREACHINLIST( CBrushMip, bm_lnInBrush, _penBase->GetBrush()->br_lhBrushMips, itbm) {
    FOREACHINDYNAMICARRAY( itbm->bm_abscSectors, CBrushSector, itbsc) ctPolygons += itbsc->bsc_abpoPolygons.Count();
  }
  _pwo->Save_t( CTString("Levels\\Test.wld"));
  CTFileStream strm;
  strm.Create_t( CTString("Levels\\Test.des"));
  strm.PutLine_t( "Test level");
  strm.Close();

  // the same with a way out: after some seconds to its own second room, again and again
  pen = Put( "PlayerMarker", FLOAT3D( 3, 0.5f, -44), 90);
  Set( pen, "Group", CTString("B"));
  Set( pen, "Give Weapons", INDEX(1));
  pen->Initialize();
  CEntity *penLink = Put( "WorldLink", FLOAT3D( 0, 0, 14));
  Set( penLink, "Group", CTString("B"));
  Set( penLink, "World", CTFileNameNoDep("Levels\\Loop.wld"));
  Set( penLink, "Type", INDEX(getenv("SAM_LINK") ? atoi( getenv("SAM_LINK")) : 0));
  penLink->Initialize();
  pen = Put( "Trigger", FLOAT3D( 2, 0, 14));
  Set( pen, "Target 01", CEntityPointer(penLink));
  Set( pen, "Wait", 3.0f);
  Set( pen, "Auto start", BOOL(TRUE));
  pen->Initialize();
  CEntity::HandleSentEvents();
  _pwo->Save_t( CTString("Levels\\Loop.wld"));
  printf( "[SAM] test level: %d polygons, %d entities\n", ctPolygons, _pwo->wo_cenEntities.Count());
  delete _pwo;
  return 0;
}
#endif
