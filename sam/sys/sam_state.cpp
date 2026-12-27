// The state of a level for the memory card. The engine writes 3 MB; a card has 100 KB.
// But a level is the same after every start: some ticks after it, each entity gets a
// sum, and what is saved are the entities that have another one later, packed as .xz.
// To load, the level starts, and at the same tick these entities are read. GNU GPL v2.
#include <Entities/StdH/StdH.h>
#include <Entities/Player.h>
#include <Entities/PlayerWeapons.h>
#include <Engine/Network/Network.h>
#include <Engine/Network/SessionState.h>
#include <Engine/Network/Server.h>
#include <Engine/Light/LightSource.h>
#include <Engine/Models/ModelObject.h>
#include <Engine/Templates/DynamicContainer.cpp>
#include <stdlib.h>
#include <string.h>
#include "sam_save.h"
#include "sam_xz.h"

enum { STATE_VERSION = 1, BASE_TICK = 6 };

static ULONG *_pulSums;            // of the entities with these numbers
static UWORD *_puwIDs;
static INDEX _ctBase;
static ULONG _ulBase;              // of all of them
static INDEX _ctTicks = -1;        // since the beginning, -1: not in a level
static bool _bLoad;                // go on where the game was saved

class CStateStream : public CTStream {
public:
  XzWriter *pxw;  XzReader *pxr;  ULONG ulSum;  SLONG slPos;
  CStateStream(void) : pxw(NULL), pxr(NULL), ulSum(2166136261u), slPos(0) {}
  BOOL IsReadable(void)  { return pxr!=NULL; }
  BOOL IsWriteable(void) { return pxr==NULL; }
  BOOL IsSeekable(void)  { return FALSE; }
  void Read_t( void *pv, SLONG slSize) {
    if( !pxr->Read( pv, slSize)) throw (char*)"the saved game is damaged";
    slPos += slSize;
  }
  void Write_t( const void *pv, SLONG slSize) {
    slPos += slSize;
    if( pxw!=NULL) { pxw->Write( pv, slSize); return; }
    const UBYTE *pub = (const UBYTE*)pv;
    ULONG ul = ulSum;
    for( ; slSize>=4; slSize-=4, pub+=4) { ULONG u;  memcpy( &u, pub, 4);  ul = (ul^u)*16777619u;  ul ^= ul>>15; }
    for( ; slSize>0; slSize--) ul = (ul^*pub++)*16777619u;
    ulSum = ul;
  }
  void Seek_t( SLONG slOffset, enum SeekDir sd) {
    if( pxr==NULL || sd!=SD_CUR || slOffset>0 || !pxr->Back(-slOffset)) throw (char*)"seek in a saved game";
    slPos += slOffset;
  }
  void SetPos_t( SLONG)          { throw (char*)"seek in a saved game"; }
  SLONG GetPos_t(void)           { return slPos; }
  SLONG GetStreamSize(void)      { return 0; }
  ULONG GetStreamCRC32_t(void)   { return 0; }
  BOOL AtEOF(void)               { return FALSE; }
};

static void WriteEntity( CStateStream &strm, CEntity &en)
{
  strm<<en.en_plPlacement;
  en.Write_t( &strm);
}

static ULONG Sum( CStateStream &strm, CEntity &en)
{
  strm.ulSum = 2166136261u;
  WriteEntity( strm, en);
  return strm.ulSum;
}

static CPlayer *Player(void)
{
  CPlayer *pen = (CPlayer*)CEntity::GetPlayerEntity(0);
  return pen!=NULL && pen->m_penWeapons!=NULL && pen->m_penAnimator!=NULL ? pen : NULL;
}

// The things of the player are always saved: they depend on how the level began.
static bool OfPlayer( CEntity *pen)
{
  CPlayer *penPlayer = Player();
  return penPlayer!=NULL && (pen==penPlayer || pen==(CEntity*)penPlayer->m_penWeapons || pen==(CEntity*)penPlayer->m_penAnimator);
}

static INDEX BaseIndex( ULONG ulID)
{
  INDEX i0 = 0, i1 = _ctBase;      // the numbers go up
  while( i0<i1) { const INDEX i = (i0+i1)/2;  if( _puwIDs[i]<ulID) i0 = i+1; else i1 = i; }
  return i0<_ctBase && _puwIDs[i0]==ulID ? i0 : -1;
}

static void ForgetBase(void)
{
  free( _pulSums);  free( _puwIDs);
  _pulSums = NULL;  _puwIDs = NULL;  _ctBase = 0;
}

static void MakeBase(void)
{
  CWorld &wo = _pNetwork->ga_World;
  ForgetBase();
  const INDEX ct = wo.wo_cenAllEntities.Count();
  _pulSums = (ULONG*)malloc( ct*sizeof(ULONG));
  _puwIDs  = (UWORD*)malloc( ct*sizeof(UWORD));
  if( _pulSums==NULL || _puwIDs==NULL) { ForgetBase(); return; }
  const CTimerValue tv = _pTimer->GetHighPrecisionTimer();
  CStateStream strm;
  _ulBase = ct;
  ULONG ulLast = 0;
  wo.LockAll();
  for( INDEX i=0; i<ct; i++) {
    CEntity &en = *wo.wo_cenAllEntities.Pointer(i);
    if( en.en_ulID>0xFFFF || (i>0 && en.en_ulID<=ulLast)) {
      // read in another order: sorted by hand
      INDEX j = i;
      while( j>0 && _puwIDs[j-1]>en.en_ulID) { _puwIDs[j] = _puwIDs[j-1];  _pulSums[j] = _pulSums[j-1];  j--; }
      _puwIDs[j] = en.en_ulID;  _pulSums[j] = Sum( strm, en);
    } else {
      _puwIDs[i] = en.en_ulID;  _pulSums[i] = Sum( strm, en);
      ulLast = en.en_ulID;
    }
  }
  _ctBase = ct;
  wo.UnlockAll();
  for( INDEX i=0; i<ct; i++) _ulBase = (_ulBase^_pulSums[i])*16777619u;
  printf( "[SAM] base: %d entities, sum %08x, %d KB in %d ms\n", ct, _ulBase, strm.slPos/1024,
          INDEX((_pTimer->GetHighPrecisionTimer()-tv).GetSeconds()*1000));
}

// ---------------------------------------------------------------------- saving

static INDEX IDOf( CEntity *pen) { return pen==NULL ? -1 : INDEX(pen->en_ulID); }

// Returns the size, 0 if there is no room for it.
INDEX Sam_SaveState( XzWork *pwork, UBYTE *pub, INDEX slRoom)
{
  if( _ctTicks<BASE_TICK || _pulSums==NULL || Player()==NULL) return 0;
  const CTimerValue tv = _pTimer->GetHighPrecisionTimer();
  CSetFPUPrecision FPUPrecision(FPT_24BIT);
  CWorld &wo = _pNetwork->ga_World;
  CSessionState &ses = _pNetwork->ga_sesSessionState;
  wo.UnmarkForPrediction();
  wo.DeletePredictors();
  wo.LockAll();
  const INDEX ct = wo.wo_cenAllEntities.Count();
  UBYTE *pubSeen = (UBYTE*)calloc( _ctBase+ct, 1), *pubChanged = pubSeen+_ctBase;
  if( pubSeen==NULL) { wo.UnlockAll(); return 0; }
  INDEX ctChanged = 0, ctNew = 0, ctGone = 0;
  {CStateStream strm;
  for( INDEX i=0; i<ct; i++) {
    CEntity &en = *wo.wo_cenAllEntities.Pointer(i);
    const INDEX iBase = BaseIndex(en.en_ulID);
    if( iBase<0) { pubChanged[i] = 2;  ctNew++; }
    else {
      pubSeen[iBase] = 1;
      if( OfPlayer(&en) || Sum( strm, en)!=_pulSums[iBase]) { pubChanged[i] = 1;  ctChanged++; }
    }
  }}
  for( INDEX i=0; i<_ctBase; i++) if( !pubSeen[i]) ctGone++;

  XzWriter xw;
  xw.Begin( pwork, pub, slRoom);
  CStateStream strm;
  strm.pxw = &xw;
  strm<<INDEX(STATE_VERSION)<<_ctBase<<_ulBase;
  strm<<ses.ses_tmLastProcessedTick<<ses.ses_ulRandomSeed<<ses.ses_fRealTimeFactor;
  strm<<wo.wo_ulNextEntityID<<IDOf( wo.GetBackgroundViewer());
  strm<<ctNew;
  for( INDEX i=0; i<ct; i++) if( pubChanged[i]==2) {
    CEntity &en = *wo.wo_cenAllEntities.Pointer(i);
    strm<<en.en_ulID<<CTString(en.en_pecClass->GetName())<<en.en_plPlacement;
  }
  strm<<ctNew+ctChanged;
  for( INDEX i=0; i<ct; i++) if( pubChanged[i]) {
    CEntity &en = *wo.wo_cenAllEntities.Pointer(i);
    strm<<en.en_ulID<<CTString(en.en_pecClass->ec_pdecDLLClass->dec_strName);
    WriteEntity( strm, en);
  }
  strm<<ctGone;
  for( INDEX i=0; i<_ctBase; i++) if( !pubSeen[i]) strm<<ULONG(_puwIDs[i]);
  strm<<wo.wo_lhTimers.Count();
  {FOREACHINLIST( CRationalEntity, en_lnInTimers, wo.wo_lhTimers, iten) strm<<iten->en_ulID; }
  strm<<wo.wo_lhMovers.Count();
  {FOREACHINLIST( CMovableEntity, en_lnInMovers, wo.wo_lhMovers, iten) strm<<iten->en_ulID; }
  strm.WriteID_t("SEND");
  wo.UnlockAll();
  free( pubSeen);
  const INDEX slSize = xw.Finish();
  printf( "[SAM] state at %.2f: %d changed, %d new, %d gone, %d KB, packed %d bytes, %d ms\n", ses.ses_tmLastProcessedTick,
          ctChanged, ctNew, ctGone, strm.slPos/1024, slSize, INDEX((_pTimer->GetHighPrecisionTimer()-tv).GetSeconds()*1000));
  return slSize;
}

// --------------------------------------------------------------------- loading

// The entity as it was made, to be read once more
static void Empty( CEntity &en)
{
  if( en.IsPredictable()) en.SetPredictable(FALSE);
  en.DiscardCollisionInfo();
  switch( en.en_RenderType) {
  case CEntity::RT_MODEL: case CEntity::RT_EDITORMODEL:
    en.FreeModelObject();
    break;
  default: break;
  }
  if( en.en_penParent!=NULL) {
    en.en_penParent = NULL;
    en.en_lnInParent.Remove();
  }
}

// the arrays of the engine clear what is in them, not to be done to these
template<class T> struct Ptr { T *p;  void Clear(void) { p = NULL; } };

static CEntity *Entity( CWorld &wo, ULONG ulID)
{
  CEntity *pen = wo.EntityFromID(ulID);
  if( pen==NULL) throw (char*)"the saved game is for another version of the level";
  return pen;
}

static void LoadState_t( XzReader &xr)
{
  CWorld &wo = _pNetwork->ga_World;
  CSessionState &ses = _pNetwork->ga_sesSessionState;
  extern BOOL _bReadEntitiesByID;
  CSetFPUPrecision FPUPrecision(FPT_24BIT);
  CStateStream strm;
  strm.pxr = &xr;
  INDEX iVersion, ctBase, idViewer;  ULONG ulBase, ulNextID;
  strm>>iVersion>>ctBase>>ulBase;
  if( iVersion!=STATE_VERSION || ctBase!=_ctBase) throw (char*)"the saved game is for another version of the level";
  if( ulBase!=_ulBase) printf( "[SAM] the level did not begin as before: %08x, %08x\n", ulBase, _ulBase);
  TIME tmTick;  ULONG ulSeed;  FLOAT fFactor;
  strm>>tmTick>>ulSeed>>fFactor;
  strm>>ulNextID>>idViewer;

  wo.UnmarkForPrediction();
  wo.DeletePredictors();
  _bReadEntitiesByID = TRUE;
  INDEX ctNew;
  strm>>ctNew;
  for( INDEX i=0; i<ctNew; i++) {
    ULONG ulID;  CTString strClass;  CPlacement3D pl;
    strm>>ulID>>strClass>>pl;
    CEntity *pen = wo.CreateEntity_t( pl, CTFileName(strClass));
    pen->en_ulID = ulID;
  }
  // models, sounds and textures of all of them are known: nothing is in a hurry here
  INDEX ct;
  strm>>ct;
  CDynamicStackArray<Ptr<CEntity> > apen;
  CDynamicStackArray<INDEX> abWasDeleted;
  const FLOAT tmNow = _pTimer->CurrentTick();
  _pTimer->SetCurrentTick( tmTick);           // times are read as they were
  wo.LockAll();
  for( INDEX i=0; i<ct; i++) {
    ULONG ulID;  CTString strClass;  CPlacement3D pl;
    strm>>ulID>>strClass;
    CEntity *pen = Entity( wo, ulID);
    if( strClass!=pen->en_pecClass->ec_pdecDLLClass->dec_strName) throw (char*)"the saved game is for another version of the level";
    apen.Push().p = pen;
    abWasDeleted.Push() = (pen->en_ulFlags&ENF_DELETED)!=0;
    // out of the lists that reading puts it into
    {FORDELETELIST( CRationalEntity, en_lnInTimers, wo.wo_lhTimers, iten) if( &*iten==pen) iten->en_lnInTimers.Remove(); }
    {FORDELETELIST( CMovableEntity, en_lnInMovers, wo.wo_lhMovers, iten) if( &*iten==pen) iten->en_lnInMovers.Remove(); }
    Empty( *pen);
    // the layers of a light: what is not in the file stays its own
    CDynamicStackArray<Ptr<CBrushShadowLayer> > apbsl;
    CLightSource *pls = pen->GetLightSource();
    strm>>pl;
    pen->en_plPlacement = pl;
    if( pls!=NULL) {
      FORDELETELIST( CBrushShadowLayer, bsl_lnInLightSource, pls->ls_lhLayers, itbsl) {
        apbsl.Push().p = &*itbsl;
        itbsl->bsl_lnInLightSource.Remove();
      }
    }
    pen->Read_t( &strm);
    for( INDEX iLayer=0; iLayer<apbsl.Count(); iLayer++) {
      if( !apbsl[iLayer].p->bsl_lnInLightSource.IsLinked()) pls->ls_lhLayers.AddTail( apbsl[iLayer].p->bsl_lnInLightSource);
    }
  }
  wo.UnlockAll();
  // where they are
  wo.wo_baBrushes.RemoveDummyLayers();
  for( INDEX i=0; i<apen.Count(); i++) {
    CEntity &en = *apen[i].p;
    if( en.en_ulFlags&ENF_DELETED) continue;
    if( en.en_RenderType==CEntity::RT_BRUSH || en.en_RenderType==CEntity::RT_FIELDBRUSH) {
      const CPlacement3D pl = en.en_plPlacement;
      const FLOATmatrix3D m = en.en_mRotation;
      en.FindCollisionInfo();
      en.UpdateSpatialRange();
      en.SetPlacement_internal( pl, m, FALSE);
    } else {
      en.FindCollisionInfo();
      en.UpdateSpatialRange();
      en.FindSectorsAroundEntity();
    }
  }
  // who is no more
  for( INDEX i=0; i<apen.Count(); i++) {
    CEntity *pen = apen[i].p;
    if( !(pen->en_ulFlags&ENF_DELETED) || abWasDeleted[i]) continue;
    pen->en_ulFlags &= ~ENF_DELETED;
    pen->Destroy();
  }
  INDEX ctGone;
  strm>>ctGone;
  for( INDEX i=0; i<ctGone; i++) {
    ULONG ulID;
    strm>>ulID;
    CEntity *pen = wo.EntityFromID(ulID);      // may have gone with others
    if( pen!=NULL) pen->Destroy();
  }
  // whose turn it is
  strm>>ct;
  {CListHead lh;
  for( INDEX i=0; i<ct; i++) {
    ULONG ulID;  strm>>ulID;
    CRationalEntity *pen = (CRationalEntity*)Entity( wo, ulID);
    if( pen->en_lnInTimers.IsLinked()) { pen->en_lnInTimers.Remove();  lh.AddTail( pen->en_lnInTimers); }
  }
  {FORDELETELIST( CRationalEntity, en_lnInTimers, wo.wo_lhTimers, iten) iten->en_lnInTimers.Remove(); }
  wo.wo_lhTimers.MoveList( lh);}
  strm>>ct;
  {CListHead lh;
  for( INDEX i=0; i<ct; i++) {
    ULONG ulID;  strm>>ulID;
    CMovableEntity *pen = (CMovableEntity*)Entity( wo, ulID);
    if( pen->en_lnInMovers.IsLinked()) pen->en_lnInMovers.Remove();
    lh.AddTail( pen->en_lnInMovers);
  }
  {FORDELETELIST( CMovableEntity, en_lnInMovers, wo.wo_lhMovers, iten) iten->en_lnInMovers.Remove(); }
  wo.wo_lhMovers.MoveList( lh);}
  strm.ExpectID_t("SEND");

  wo.wo_ulNextEntityID = ulNextID;
  CEntity *penViewer = idViewer==-1 ? NULL : Entity( wo, idViewer);
  if( penViewer!=wo.GetBackgroundViewer()) wo.SetBackgroundViewer( penViewer);
  ses.ses_ulRandomSeed = ulSeed;
  ses.ses_fRealTimeFactor = fFactor;
  ses.ses_tmLastProcessedTick = ses.ses_tmPredictionHeadTick = tmTick;
  ses.ses_tmLastSyncCheck = tmTick;
  _pNetwork->ga_srvServer.srv_tmLastProcessedTick = tmTick;
  printf( "[SAM] state: %d entities read, %d of them new, %d gone; time %.2f instead of %.2f\n", apen.Count(), ctNew, ctGone, tmTick, tmNow);
}

// A level begins, or goes on where the game was saved.
void Sam_BeginState( bool bLoad)
{
  ForgetBase();
  _bLoad = bLoad;
  _ctTicks = 0;
}

void Sam_NoState(void) { ForgetBase();  _ctTicks = -1; }
bool Sam_StateBegins(void) { return _ctTicks>=0 && _ctTicks<BASE_TICK; }

// after each tick of the game
void Sam_AfterTick(void)
{
  if( _ctTicks<0 || _ctTicks>=BASE_TICK || CEntity::GetPlayerEntity(0)==NULL) return;
  if( ++_ctTicks<BASE_TICK) return;
  MakeBase();
  if( !_bLoad) return;
  _bLoad = false;
  INDEX slState = 0;
  UBYTE *pubState = Sam_ReadState( slState);
  XzReader xr;
  // is it whole? there is no way back later
  const bool bGood = pubState!=NULL && _pulSums!=NULL && xr.Begin( pubState, slState) && xr.Whole() && xr.Begin( pubState, slState);
  const char *strError = bGood ? NULL : "The saved game cannot be read";
  if( bGood) {
    const CTimerValue tv = _pTimer->GetHighPrecisionTimer();
    try { LoadState_t( xr); } catch( char *str) { strError = str; }
    if( strError==NULL) {
      Sam_StateLoaded();
      extern class CPlayer *cmp_ppenPlayer;
      cmp_ppenPlayer = NULL;       // NETRICSA opens only where the level begins
      printf( "[SAM] state: %d ms\n", INDEX((_pTimer->GetHighPrecisionTimer()-tv).GetSeconds()*1000));
    }
  }
  if( strError!=NULL) {
    printf( "[SAM] state: %s\n", strError);
    CPrintF( "%s\n", strError);
    if( bGood) samStateFailed = true;     // half of it is there: the main loop begins the level anew
  }
  free( pubState);
}
