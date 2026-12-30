#ifdef _arch_dreamcast
#include <kos.h>   // before the engine, both have a LIST_HEAD
#undef LIST_HEAD
KOS_INIT_FLAGS(INIT_DEFAULT);
#endif
// Start, title menu, pause menu and main loop. Takes the place of the
// SeriousSam folder of the engine (window, mouse menu). GNU GPL v2.
#include <Engine/Engine.h>
#include <Engine/Base/KeyNames.h>
#include <GameMP/Game.h>
#include "SDL.h"
#include <malloc.h>
#include "sam_input.h"
#include "sam_render.h"
#include "sam_save.h"


CGame *_pGame = NULL;
HWND _hwndMain = NULL;
unsigned long samFrame = 0;
bool samRestart = false;  // the player died and wants to go on
int samShadowSize = 32;  // side of the largest shadow map, larger ones lose their finest level
int samTrace = 0;      // SAM_TRACE: 1 tells which files are read

// settings of SDLInput.cpp that the engine declares as variables
INDEX inp_iMButton4Dn, inp_iMButton4Up, inp_iMButton5Dn, inp_iMButton5Up;
INDEX inp_bMsgDebugger = FALSE, inp_bForceJoystickPolling = TRUE, inp_bAutoDisableJoysticks = FALSE;

extern "C" CGame *GAME_Create(void);

extern void FreeUnusedStock(void);  // Network.cpp

static CViewPort *_pvp = NULL;
static CDrawPort *_pdp = NULL;

// memory in use, to find out what takes it
// what the brushes of the level consist of
static void BrushSizes(void) {
    int sectors = 0, polygons = 0, vertices = 0, planes = 0, edges = 0, elements = 0, polyEdges = 0, corners = 0, bsp = 0, textures = 0, lit = 0, layers = 0, moving = 0;
    FOREACHINDYNAMICARRAY(_pNetwork->ga_World.wo_baBrushes.ba_abrBrushes, CBrush3D, br) {
        FOREACHINLIST(CBrushMip, bm_lnInBrush, br->br_lhBrushMips, mip) {
            FOREACHINDYNAMICARRAY(mip->bm_abscSectors, CBrushSector, sec) {
                ++sectors;
                vertices += sec->bsc_abvxVertices.Count(), planes += sec->bsc_abplPlanes.Count(), edges += sec->bsc_abedEdges.Count();
                polygons += sec->bsc_abpoPolygons.Count();
                bsp += sec->bsc_bspBSPTree.bt_abnNodes.Count();
                if (br->br_penEntity && br->br_penEntity->en_RenderType == CEntity::RT_BRUSH && !(br->br_penEntity->en_ulFlags & ENF_ZONING)) moving += sec->bsc_abpoPolygons.Count();
                FOREACHINSTATICARRAY(sec->bsc_abpoPolygons, CBrushPolygon, po) {
                    elements += po->bpo_aiTriangleElements.Count(), polyEdges += po->bpo_abpePolygonEdges.Count(), corners += po->bpo_apbvxTriangleVertices.Count();
                    for (int i = 0; i < 3; ++i) textures += po->bpo_abptTextures[i].bpt_toTexture.GetData() != NULL;
                    lit += !po->bpo_smShadowMap.bsm_lhLayers.IsEmpty();
                    layers += po->bpo_smShadowMap.bsm_lhLayers.Count();
                }
            }
        }
    }
    printf("[SAM] %d sectors, %d polygons (%d on moving brushes), %d vertices, %d planes, %d edges, %d polygon edges, %d corners, %d triangle indices, %d BSP nodes, %d textures, %d with layers, %d layers\n",
           sectors, polygons, moving, vertices, planes, edges, polyEdges, corners, elements, bsp, textures, lit, layers);
}

extern unsigned samDiscReads, samDiscBytes;

#ifdef _arch_dreamcast
void Sam_Profile(void);
#endif

static void Memory( const char *strWhere)
{
  const struct mallinfo mi = mallinfo();
#ifdef _arch_dreamcast
  const int ms = (int)timer_ms_gettime64();
#else
  const int ms = 0;
#endif
  printf( "[SAM] memory %-12s %d KB, %d KB free in pieces, %d ms, %u KB in %u reads\n", strWhere,
          int((mi.uordblks+mi.hblkhd)/1024), int(mi.fordblks/1024),
          ms, samDiscBytes/1024, samDiscReads);
}

#ifdef _arch_dreamcast
unsigned long long Sam_Microseconds(void) { return timer_us_gettime64(); }
#endif

// ------------------------------------------------------------------- controls

#define JOY(i) (FIRST_JOYBUTTON+(i))

static void SetupControls( CControls &ctrl, INDEX iJoy)
{
  static const struct { INDEX iKey; const char *strName; const char *strVariable; } actions[] = {
    { JOY(3), "Move Forward",    "ctl_bMoveForward" },
    { JOY(0), "Move Backward",   "ctl_bMoveBackward" },
    { JOY(2), "Strafe Left",     "ctl_bMoveLeft" },
    { JOY(1), "Strafe Right",    "ctl_bMoveRight" },
    { JOY(5), "Up/Jump",         "ctl_bMoveUp" },
    { JOY(6), "Fire",            "ctl_bFire" },
    { JOY(32), "Use/Computer",   "ctl_bUseOrComputer" },
    { JOY(34), "Down/Duck",      "ctl_bMoveDown" },
    { JOY(35), "Previous Weapon", "ctl_bWeaponPrev" },
    { JOY(33), "Next Weapon",    "ctl_bWeaponNext" },
  };
  ctrl.DeleteAllButtonActions();
  for( INDEX i=0; i<ARRAYCOUNT(actions); i++) {
    CButtonAction &ba = ctrl.AddButtonAction();
    ba.ba_strName = actions[i].strName;
    ba.ba_iFirstKey = actions[i].iKey+iJoy*MAX_BUTTONS_PER_JOYSTICK;
    ba.ba_iSecondKey = KID_NONE;
    ba.ba_strCommandLineWhenPressed .PrintF( "%s = 1;", actions[i].strVariable);
    ba.ba_strCommandLineWhenReleased.PrintF( "%s = 0;", actions[i].strVariable);
  }
  ctrl.SwitchAxesToDefaults();
  CAxisAction *aaa = ctrl.ctrl_aaAxisActions;
  for( INDEX iAxis=0; iAxis<2; iAxis++) {
    CAxisAction &aa = aaa[iAxis==0 ? AXIS_TURN_LR : AXIS_TURN_UD];
    aa.aa_iAxisAction = FIRST_JOYAXIS+iJoy*MAX_AXES_PER_JOYSTICK+iAxis;
    aa.aa_bInvert = FALSE;
    aa.aa_bRelativeControler = TRUE;
  }
  ctrl.ctrl_bSmoothAxes = FALSE;
  ctrl.CalculateInfluencesForAllAxis();
  // the axes come in degrees, see sam_input.cpp
  aaa[AXIS_TURN_LR].aa_fAxisInfluence = aaa[AXIS_TURN_UD].aa_fAxisInfluence = 1;
}

// ------------------------------------------------------------------- pictures

static CTextureObject _toLogoA, _toLogoB, _toBackdrop, _toLevel;
static CTString _strLoading;

static void SetPicture( CTextureObject &to, const CTFileName &fnm)
{
  try { to.SetData_t(fnm); } catch( char *) { to.SetData(NULL); }
}

static void LoadPictures(void)
{
  SetPicture( _toBackdrop, CTString("Textures\\General\\Background6.tex"));
  SetPicture( _toLogoA, CTString("Textures\\Logo\\sam_menulogo256a.tex"));
  SetPicture( _toLogoB, CTString("Textures\\Logo\\sam_menulogo256b.tex"));
}

static PIXaabbox2D Box( CDrawPort *pdp, FLOAT fX, FLOAT fY, FLOAT fW, FLOAT fH)
{
  const FLOAT f = pdp->GetHeight()/480.0f;
  return PIXaabbox2D( PIX2D( fX*f, fY*f), PIX2D( (fX+fW)*f, (fY+fH)*f));
}

// slowly moving clouds in the green of the game, the logo above them
static void DrawBackdrop( CDrawPort *pdp)
{
  pdp->Fill( C_BLACK|CT_OPAQUE);
  if( _toBackdrop.GetData()!=NULL) {
    const FLOAT tm = _pTimer->GetHighPrecisionTimer().GetSeconds();
    for( INDEX i=0; i<2; i++) {
      const FLOAT fSize = i ? 1.3f : 0.8f;
      const MEX2D v( MEX(sin(tm*(i ? 0.20f : 0.13f))*150), MEX(sin(tm*(i ? 0.11f : 0.17f))*120));
      const MEXaabbox2D box( v, v+MEX2D( MEX(640/fSize), MEX(480/fSize)));
      pdp->PutTexture( &_toBackdrop, PIXaabbox2D( PIX2D(0,0), PIX2D( pdp->GetWidth(), pdp->GetHeight())), box, C_dGREEN|0x70);
    }
  }
  if( _toLogoA.GetData()!=NULL && _toLogoB.GetData()!=NULL) {
    pdp->PutTexture( &_toLogoA, Box( pdp, 128, 16, 192, 192));
    pdp->PutTexture( &_toLogoB, Box( pdp, 320, 16, 192, 192));
  }
}

// one centered line; fSize 1: letters of the display font
static void PutLine( CDrawPort *pdp, const char *str, FLOAT fY, COLOR col, FLOAT fSize=1.0f)
{
  pdp->SetFont( _pfdDisplayFont);
  pdp->SetTextScaling( fSize*pdp->GetHeight()/480.0f);
  pdp->SetTextAspect( 1.0f);
  pdp->PutTextC( str, pdp->GetWidth()/2, PIX(pdp->GetHeight()*fY), col|CT_OPAQUE);
}

// while a level is read, called by the engine (GameMP/LoadingHook.cpp)
void Sam_DrawLoading( CDrawPort *pdp, FLOAT fCompleted)
{
  DrawBackdrop(pdp);
  if( _toLevel.GetData()!=NULL) {
    pdp->Fill( PIX(pdp->GetWidth()*0.5f-82*pdp->GetHeight()/480.0f), PIX(pdp->GetHeight()*(218/480.0f)),
               PIX(164*pdp->GetHeight()/480.0f), PIX(164*pdp->GetHeight()/480.0f), C_dGREEN|CT_OPAQUE);
    pdp->PutTexture( &_toLevel, Box( pdp, 240, 220, 160, 160));
  }
  PutLine( pdp, _strLoading, 0.82f, C_WHITE, 1.3f);
  const PIXaabbox2D box = Box( pdp, 170, 430, 300, 12);
  const PIX pixW = box.Size()(1);
  pdp->Fill( box.Min()(1), box.Min()(2), pixW, box.Size()(2), C_vdGREEN|CT_OPAQUE);
  pdp->Fill( box.Min()(1), box.Min()(2), PIX(pixW*Clamp( fCompleted, 0.0f, 1.0f)), box.Size()(2), C_GREEN|CT_OPAQUE);
}

static CTString LevelName( const char *strLevel);

// ----------------------------------------------------------------------- game

// Several players share the screen. What was chosen last stays in the menu.
static struct SamGame {
  INDEX ctPlayers;               // of the game that begins or runs
  INDEX ctChosen, iMode, iLimit, ctMinutes;     // iMode: CSessionProperties::GameMode
} _game = { 1, 2, CSessionProperties::GM_COOPERATIVE, 10, 0 };

// the console: once there was a level, the next one gets a new start of the program
#ifdef _arch_dreamcast
static bool Sam_StartedSplit(void)
{
  static const bool bSplit = Sam_KeptPlayers()>1;    // the first call has to come before Sam_Restarted
  return bSplit;
}
#endif

static void NewStart( const char *strLevel, int iKind)
{
#ifdef _arch_dreamcast
  static bool bFirst = true;
  static const bool bSplit = Sam_StartedSplit();     // that needs more video memory for the triangles
  if( !bFirst || bSplit!=(_game.ctPlayers>1)) {
    samNext.kind = iKind;
    samNext.difficulty = _pShell->GetINDEX("gam_iStartDifficulty");
    samNext.players = _game.ctPlayers;
    samNext.mode    = _game.iMode;
    samNext.limit   = _game.iLimit;
    samNext.minutes = _game.ctMinutes;
    if( iKind!=SamNext::CHANGE) snprintf( samNext.level, sizeof(samNext.level), "%s", strLevel);
    if( _pGame->gm_bGameOn) _pGame->StopGame();
    FreeUnusedStock();
    Sam_Restart();
  }
  bFirst = false;
#endif
}

// bSaved: with the things of the saved game
static CTimerValue _tvStarted((__int64)0);     // when the level was there

static BOOL StartLevel( const CTFileName &fnm, int iKind)
{
  NewStart( fnm, iKind);
#ifdef _arch_dreamcast
  if( getenv("SAM_PROFILE_LOADING")) Sam_Profile();
#endif
  samSaveApply = iKind==SamNext::SAVED || iKind==SamNext::STATE;
  if( _pGame->gm_bGameOn) {
    _pGame->StopGame();
    // the console has no room for things that the next level may not need
    FreeUnusedStock();
    Memory("cleared");
  }
  samNext.kind = iKind==SamNext::CHANGE ? iKind : SamNext::NO_NEXT;    // after the end of the old level
  const BOOL bAlone = _game.ctPlayers<=1;
  if( bAlone) Sam_BeginState( iKind==SamNext::STATE); else Sam_NoState();
  for( INDEX i=0; i<4; i++) _pGame->gm_aiStartLocalPlayers[i] = i<_game.ctPlayers ? i : -1;
  _pGame->gm_strNetworkProvider = "Local";
  _pGame->gm_StartSplitScreenCfg = (enum CGame::SplitScreenCfg)(CGame::SSC_PLAY1+_game.ctPlayers-1);
  _pShell->SetINDEX( "gam_iStartMode", bAlone ? CSessionProperties::GM_COOPERATIVE : _game.iMode);
  // One press, as the game says when a message comes. Not with others: it takes the whole screen.
  _pShell->SetFLOAT( "ctl_tmComputerDoubleClick", bAlone ? 0.0f : -1.0f);
  // Three or four pictures take their time. What is left out here can hardly be seen at their size.
  const BOOL bSmall = _game.ctPlayers>2;
  _pShell->SetFLOAT( "mdl_fLODAdd", bSmall ? 1.0f : 0.0f);
  _pShell->SetINDEX( "mdl_bRenderSpecular",   !bSmall);
  _pShell->SetINDEX( "mdl_bRenderReflection", !bSmall);
  _pShell->SetINDEX( "wld_bTextureLayers", bSmall ? 110 : 111);
  CUniversalSessionProperties sp;
  if( bAlone) _pGame->SetSinglePlayerSession(sp);
  else {
    _pShell->SetINDEX( "gam_ctMaxPlayers", _game.ctPlayers);
    _pShell->SetINDEX( "gam_iFragLimit",  _game.iLimit);
    _pShell->SetINDEX( "gam_iScoreLimit", _game.iLimit*10000);
    _pShell->SetINDEX( "gam_iTimeLimit",  _game.ctMinutes);
    _pGame->SetMultiPlayerSession(sp);
  }
  extern void Sam_NewGame(void);
  Sam_NewGame();
  CPrintF( "level: %s\n", (const char*)fnm);
  _strLoading = LevelName(fnm);
  SetPicture( _toLevel, fnm.NoExt()+"Tbn.tex");
  const BOOL bOk = _pGame->NewGame( fnm.FileName(), fnm, sp);
  Memory("level");
  _tvStarted = _pTimer->GetHighPrecisionTimer();
    if (samTrace) BrushSizes();
  return bOk;
}

// Recorded games that the title shows when nobody does anything.
static CDynamicStackArray<CTFileName> _afnmDemos;
static INDEX _iDemo = 0;           // the next one, -1: they do not work

static BOOL StartDemo( const CTFileName &fnm)
{
  _game.ctPlayers = 1;
  samNext.link = _iDemo;
  NewStart( fnm, SamNext::DEMO);
  if( _pGame->gm_bGameOn) _pGame->StopGame();
  samSaveApply = false;
  samNext.kind = SamNext::NO_NEXT;
  _pGame->gm_strNetworkProvider = "Local";
  // the game counts a little differently than on the PC where they are from: what missed Sam
  // there can hit him here
  _pShell->SetINDEX( "cht_bEnable", 1);
  _pShell->SetINDEX( "cht_bGod", 1);
  _strLoading = "Demo";
  SetPicture( _toLevel, fnm.NoExt()+"Tbn.tex");
  const BOOL bOk = _pGame->StartDemoPlay(fnm);
  Memory("demo");
  if( !bOk) printf( "[SAM] cannot play %s\n", (const char*)fnm);
  return bOk;
}

// back to the title
static void EndDemo( BOOL bWorked)
{
  _iDemo = bWorked ? (_iDemo+1)%Max( _afnmDemos.Count(), INDEX(1)) : -1;
  samNext.link = _iDemo;
  NewStart( "", SamNext::NO_NEXT);
  _pGame->StopGame();
  _pShell->SetINDEX( "cht_bEnable", 0);
  _pShell->SetINDEX( "cht_bGod", 0);
}

struct Menu {
  const char *strTitle;
  CTString *astrItems;
  INDEX ctItems;
  INDEX iItem;
};

// a: newly pressed buttons. Returns the chosen item, -1 none, -2 back.
static INDEX MenuKeys( Menu &m, unsigned a)
{
  if( m.ctItems==0) return -1;
  if( a&SAM_UP)   m.iItem = (m.iItem+m.ctItems-1)%m.ctItems;
  if( a&SAM_DOWN) m.iItem = (m.iItem+1)%m.ctItems;
  if( a&(SAM_A|SAM_START)) return m.iItem;
  if( a&SAM_B) return -2;
  return -1;
}

static void DrawMenu( CDrawPort *pdp, const Menu &m, BOOL bLogo)
{
  // under the logo or on the picture of the game
  const FLOAT fTop = !bLogo ? 0.32f : m.strTitle!=NULL ? 0.48f : 0.45f;
  if( bLogo) DrawBackdrop(pdp); else pdp->Fill( C_BLACK|0x80);
  if( m.strTitle!=NULL) PutLine( pdp, m.strTitle, bLogo ? 0.415f : 0.2f, C_ORANGE, 1.3f);
  const INDEX ctVisible = 7;
  INDEX iFirst = Clamp( m.iItem-ctVisible/2, 0, Max( m.ctItems-ctVisible, 0));
  for( INDEX i=iFirst; i<m.ctItems && i<iFirst+ctVisible; i++) {
    PutLine( pdp, m.astrItems[i], fTop+(i-iFirst)*0.07f, i==m.iItem ? C_WHITE : C_GREEN, i==m.iItem ? 1.45f : 1.3f);
  }
}

// ------------------------------------------------------------------ the page "Controls"

static INDEX _iControlsPad = 0;            // whose
static CTString _astrControls[5];
static Menu _mControls = { "CONTROLS", _astrControls, 5, 1 };

// false: back
static bool ControlsPage( unsigned ulNew)
{
  _iControlsPad = Min( _iControlsPad, INDEX(Max( Sam_PadCount(), 1)-1));
  SamControls::Pad &c = samControls.pad[_iControlsPad];
  const bool bBack = (ulNew&(SAM_B|SAM_START))!=0;
  const INDEX i = MenuKeys( _mControls, ulNew&~(SAM_B|SAM_START));
  const INDEX iStep = ulNew&SAM_LEFT ? -1 : (ulNew&SAM_RIGHT) || i>=0 ? 1 : 0;
  if( iStep!=0) switch( _mControls.iItem) {
  case 0: { const INDEX ct = Max( Sam_PadCount(), 1);  _iControlsPad = (_iControlsPad+iStep+ct)%ct; }  break;
  case 1: c.buttonsLook = !c.buttonsLook;  break;
  case 2: c.speed = (c.speed-1+iStep+10)%10+1;  break;
  case 3: c.invert = !c.invert;  break;
  case 4: c.swapTriggers = !c.swapTriggers;  break;
  }
  const SamControls::Pad &now = samControls.pad[_iControlsPad];
  _astrControls[0].PrintF( "Controller: %d", _iControlsPad+1);
  _astrControls[1] = now.buttonsLook ? "Look with: A B X Y" : "Look with: stick";
  _astrControls[2].PrintF( "Look speed: %d", now.speed);
  _astrControls[3] = now.invert ? "Look up/down: inverted" : "Look up/down: normal";
  _astrControls[4] = now.swapTriggers ? "Fire with: L" : "Fire with: R";
  return !bBack;
}

static void DrawControls( CDrawPort *pdp, BOOL bTitle)
{
  if( bTitle) DrawBackdrop(pdp);
  pdp->Fill( C_BLACK|(bTitle ? 0xC0 : 0x90));
  PutLine( pdp, _mControls.strTitle, 0.07f, C_ORANGE, 1.3f);
  for( INDEX i=0; i<_mControls.ctItems; i++) {
    const BOOL bOn = i==_mControls.iItem;
    PutLine( pdp, _astrControls[i], 0.17f+i*0.07f, bOn ? C_WHITE : C_GREEN, bOn ? 1.45f : 1.3f);
  }
  const SamControls::Pad &c = samControls.pad[_iControlsPad];
  const char *const astr[] = {
    c.buttonsLook ? "Stick: walk" : "Stick: look",
    c.buttonsLook ? "Y, A, X, B: look up, down, left, right" : "Y, A, X, B: forward, back, left, right",
    c.swapTriggers ? "L: fire      R: jump, swim up" : "R: fire      L: jump, swim up",
    "D-pad left, right: weapon      down: duck",
    "D-pad up: use, NETRICSA      Start: pause" };
  for( INDEX i=0; i<ARRAYCOUNT(astr); i++) PutLine( pdp, astr[i], 0.58f+i*0.055f, C_lGRAY, 1.0f);
  PutLine( pdp, "B: back", 0.89f, C_ORANGE, 1.0f);
}

static CDynamicStackArray<CTFileName> _afnmLevels;
static CStaticStackArray<CTString> _astrLevels;

static void ListLevels(void)
{
  CDynamicStackArray<CTFileName> afnm;
  MakeDirList( afnm, CTString("Levels\\"), CTString("*.wld"), DLI_RECURSIVE);
  // those of the story first, then the ones in folders of their own
  for( INDEX iTwice=0; iTwice<afnm.Count()*2; iTwice++) {
    const INDEX i = iTwice%afnm.Count();
    if( (strpbrk( (const char*)afnm[i]+strlen("Levels/"), "/\\")!=NULL) != (iTwice>=afnm.Count())) continue;
    _afnmLevels.Push() = afnm[i];
    CTString strName = afnm[i].FileName();
    // the name stands in the first line of the text next to the level
    try {
      CTFileStream strm;
      strm.Open_t( afnm[i].NoExt()+".des");
      strm.GetLine_t(strName);
    } catch( char *) {}
    _astrLevels.Push() = strName;
  }
  MakeDirList( _afnmDemos, CTString("Demos\\"), CTString("*.dem"), 0);
}

static CTString LevelName( const char *strLevel)
{
  for( INDEX i=0; i<_afnmLevels.Count(); i++) if( _afnmLevels[i]==strLevel) return _astrLevels[i];
  return CTFileName(CTString(strLevel)).FileName();
}

// Deathmatch has levels of its own, in a folder of that name.
static bool ForDeathmatch( INDEX iLevel)
{
  return strstr( _afnmLevels[iLevel], "Deathmatch")!=NULL;
}

static INDEX NextLevel( INDEX iLevel, INDEX iStep)
{
  const INDEX ct = _afnmLevels.Count();
  const bool bDeathmatch = _game.iMode!=CSessionProperties::GM_COOPERATIVE;
  for( INDEX i=0; i<ct; i++) {
    if( iStep!=0 || ForDeathmatch(iLevel)!=bDeathmatch) iLevel = (iLevel+ct+(iStep<0 ? -1 : 1))%ct;
    if( ForDeathmatch(iLevel)==bDeathmatch) break;
  }
  return iLevel;
}

// of the full game or of the demo, else any
static CTFileName FirstLevel(void)
{
  static const char *const astr[] = { "01_Hatshepsut", "KarnakDemo" };
  for( INDEX i=0; i<ARRAYCOUNT(astr); i++) {
    for( INDEX iLevel=0; iLevel<_afnmLevels.Count(); iLevel++) {
      if( stricmp( _afnmLevels[iLevel].FileName(), astr[i])==0) return _afnmLevels[iLevel];
    }
  }
  return _afnmLevels[0];
}

#ifndef _arch_dreamcast
extern int MakeWorld(void);
#endif

#ifdef _arch_dreamcast
extern "C" void Sam_UnwindInit(void);
#endif

extern BOOL (*samMakeRoom)(void);
extern BOOL SamFreeShadows( SLONG slBytes);
static unsigned _ctRoom = 0;
#ifdef _arch_dreamcast
static kthread_t *_pthGame;
#endif

static BOOL MakeRoom(void)
{
#ifdef _arch_dreamcast
  if( thd_get_current()!=_pthGame) return FALSE;
#endif
  if( !SamFreeShadows( 32*1024)) return FALSE;
  _ctRoom++;
  return TRUE;
}

// ------------------------------------------------------------------- NETRICSA

extern void ComputerTurnTo( INDEX iStep);

static void ComputerKey( UINT uiMessage, INDEX iKey)
{
  MSG msg;
  memset( &msg, 0, sizeof(msg));
  msg.message = uiMessage;
  msg.wParam = iKey;
  _pGame->ComputerKeyDown(msg);
}

static void ComputerKeys( const SamPad &pad, unsigned ulNew)
{
  if( ulNew&(SAM_B|SAM_START)) { ComputerKey( WM_KEYDOWN, VK_ESCAPE);  return; }
  if( ulNew&SAM_A) {              // the next unread one, or out
    ComputerKey( WM_RBUTTONDOWN, 0);
    ComputerKey( WM_RBUTTONUP, 0);
    return;
  }
  if( ulNew&SAM_LEFT)  ComputerTurnTo(-1);
  if( ulNew&SAM_RIGHT) ComputerTurnTo(+1);
  if( ulNew&SAM_UP)    ComputerKey( WM_KEYDOWN, 219);
  if( ulNew&SAM_DOWN)  ComputerKey( WM_KEYDOWN, 221);
  if( ulNew&SAM_L)     ComputerKey( WM_KEYDOWN, VK_PRIOR);
  if( ulNew&SAM_R)     ComputerKey( WM_KEYDOWN, VK_NEXT);
  // the stick moves the text, up to 20 lines in a second
  static FLOAT fLines = 0;
  static CTimerValue tvLast( (__int64)0);
  const CTimerValue tvNow = _pTimer->GetHighPrecisionTimer();
  fLines += pad.y*20*Min( FLOAT((tvNow-tvLast).GetSeconds()), 0.1f);
  tvLast = tvNow;
  if( pad.y==0) fLines = 0;
  for( ; fLines>=+1; fLines--) ComputerKey( WM_KEYDOWN, VK_DOWN);
  for( ; fLines<=-1; fLines++) ComputerKey( WM_KEYDOWN, VK_UP);
}

static int Run( int argc, char **argv)
{
#ifdef _arch_dreamcast
  Sam_UnwindInit();
#endif
  CTStream::EnableStreamHandling();
  if( getenv("SAM_TRACE")) samTrace = atoi( getenv("SAM_TRACE"));
  Memory("start");
  SE_InitEngine( argc>0 ? argv[0] : "sam", CTString("SeriousSam"));
  Memory("engine");
#ifdef _arch_dreamcast
  _pthGame = thd_get_current();
#endif
  samMakeRoom = MakeRoom;
  SE_LoadDefaultFonts();
  _pShell->Execute( CTString("con_bNoWarnings=1; fil_bPreferZips=1; tex_iEffectFiltering=0; tex_iEffectSize=6;"));

  _pGame = GAME_Create();
  _pGame->Initialize( CTString("Data\\SeriousSam.gms"));
  _pNetwork->md_strGameID = "SeriousSam";
  _pGame->LCDInit();
  for( INDEX i=0; i<4; i++) {
    SetupControls( _pGame->gm_actrlControls[i], i);
    CPlayerCharacter &pc = _pGame->gm_apcPlayers[i];
    if( i>0) {
      pc.pc_strName.PrintF( "Player %d", i+1);
      memcpy( pc.pc_aubGUID, _pGame->gm_apcPlayers[0].pc_aubGUID, PLAYERGUIDSIZE);
      pc.pc_aubGUID[0] += i;               // the engine tells them apart by this
      memcpy( pc.pc_aubAppearance, _pGame->gm_apcPlayers[0].pc_aubAppearance, sizeof(pc.pc_aubAppearance));
    }
  }
  _pSound->SetFormat( CSoundLibrary::SF_22050_16);

  if( !_pGfx->SetDisplayMode( GAT_OGL, 0, samWidth, samHeight, DD_16BIT)) FatalError( "no picture");
  _hwndMain = (HWND)&_hwndMain;    // the engine only checks that there is one
  _pGfx->CreateWindowCanvas( _hwndMain, &_pvp, &_pdp);
  _pGame->EnableLoadingHook(_pdp);
  _pGame->gm_csConsoleState = _pGame->gm_csComputerState = CS_OFF;

#ifndef _arch_dreamcast
  if( getenv("SAM_MKWORLD")) return MakeWorld();
#endif

  Memory("game");
  ListLevels();
  LoadPictures();
  Sam_LoadCard();
  static const char *const astrDifficulty[] = { "Tourist", "Easy", "Normal", "Hard", "Serious" };
  CTString astrTitle[6];
  Menu mTitle  = { NULL, astrTitle, 6, samSave.magic[0] ? 0 : 1 };
  Menu mLevels = { "LEVELS", _astrLevels.Count() ? &_astrLevels[0] : NULL, _astrLevels.Count(), 0 };
  CTString astrPause[5];
  astrPause[0] = "Continue";  astrPause[2] = "Restart level";  astrPause[3] = "Controls";  astrPause[4] = "Main menu";
  Menu mPause = { "PAUSE", astrPause, 5, 0 };
  CTString astrPauseSplit[4];
  astrPauseSplit[0] = "Continue";  astrPauseSplit[1] = "Restart level";  astrPauseSplit[2] = "Controls";  astrPauseSplit[3] = "Main menu";
  Menu mPauseSplit = { "PAUSE", astrPauseSplit, 4, 0 };
  CTString astrSplit[6];
  Menu mSplit = { "SPLIT SCREEN", astrSplit, 6, 0 };
  INDEX iSplitLevel = 0;
  bool bFromStart = false;           // not from where it was saved

  enum { TITLE, LEVELS, SPLIT, GAME, PAUSE, DEMO, CONTROLS } eState = TITLE, eBack = TITLE;
  SamControls controlsBefore = samControls;
  const char *strNote = NULL;        // under the menu, until the next button
  CTFileName fnmLevel;
  const char *strStart = getenv("SAM_LEVEL");
  const char *strFrames = getenv("SAM_FRAMES");
  const unsigned long ctFrames = strFrames ? strtoul( strFrames, NULL, 10) : 0;
#ifdef _arch_dreamcast
  Sam_StartedSplit();
  if( Sam_Restarted()) {
    strStart = NULL;
    _pShell->SetINDEX( "gam_iStartDifficulty", samNext.difficulty);
    if( samNext.players>0) {
      _game.ctPlayers = samNext.players;
      if( samNext.players>1) _game.ctChosen = samNext.players;
      _game.iMode     = samNext.mode;
      _game.iLimit    = samNext.limit;
      _game.ctMinutes = samNext.minutes;
    }
    fnmLevel = CTString(samNext.level);
    if( samNext.kind==SamNext::NO_NEXT || samNext.kind==SamNext::DEMO) _iDemo = samNext.link;
    if( samNext.kind==SamNext::DEMO) {
      if( StartDemo( fnmLevel)) eState = DEMO; else EndDemo(FALSE);
    } else if( samNext.kind!=SamNext::NO_NEXT && StartLevel( fnmLevel, samNext.kind)) eState = GAME;
  }
#endif
  if( strStart) {
    fnmLevel = CTString(strStart);
    if( getenv("SAM_PLAYERS")) _game.ctPlayers = Clamp( atoi(getenv("SAM_PLAYERS")), 1, 4);
    if( getenv("SAM_MODE"))    _game.iMode = Clamp( atoi(getenv("SAM_MODE")), 0, 2);
    if( getenv("SAM_LIMIT"))   _game.iLimit = atoi(getenv("SAM_LIMIT"));
    if( getenv("SAM_MINUTES")) _game.ctMinutes = atoi(getenv("SAM_MINUTES"));
    if( StartLevel( fnmLevel, SamNext::LEVEL)) eState = GAME;
  }

  // seconds without a button until a demo begins
  const FLOAT fDemoWait = getenv("SAM_DEMO_WAIT") ? atof(getenv("SAM_DEMO_WAIT")) : 30.0f;
  if( _iDemo==0 && getenv("SAM_DEMO_FIRST")) _iDemo = Max( atoi(getenv("SAM_DEMO_FIRST"))-1, 0);
  CTimerValue tvButton = _pTimer->GetHighPrecisionTimer();
  CTimerValue tvStatus = _pTimer->GetHighPrecisionTimer();
  unsigned ulLast = ~0u, ulStickLast = 0;
  CTimerValue tvRepeat = tvButton;
  FOREVER {
    _pTimer->HandleTimerHandlers();
    Sam_PollAudio();
    SamPad pad;
    Sam_ReadPad(pad);
    for( int iPad=1; iPad<4; iPad++) {      // the menus listen to all
      SamPad other;
      if( !Sam_ReadPad( other, iPad)) continue;
      pad.buttons |= other.buttons;
      pad.x = Clamp( pad.x+other.x, -1.0f, 1.0f);
      pad.y = Clamp( pad.y+other.y, -1.0f, 1.0f);
    }
    const unsigned ulNew = pad.buttons & ~ulLast;
    ulLast = pad.buttons;
    // in the menus the stick does the same as the d-pad, and what is held goes on
    const float fStick = ulStickLast!=0 ? 0.35f : 0.6f;
    unsigned ulStick = 0;
    if( Abs(pad.y)>=Abs(pad.x)) ulStick = pad.y<-fStick ? SAM_UP   : pad.y>fStick ? SAM_DOWN  : 0;
    else                        ulStick = pad.x<-fStick ? SAM_LEFT : pad.x>fStick ? SAM_RIGHT : 0;
    unsigned ulMenu = ulNew | (ulStick & ~ulStickLast);
    ulStickLast = ulStick;
    const unsigned ulHeld = (pad.buttons|ulStick) & (SAM_UP|SAM_DOWN|SAM_LEFT|SAM_RIGHT);
    const CTimerValue tvNow = _pTimer->GetHighPrecisionTimer();
    if( ulHeld==0 || (ulMenu&ulHeld)!=0) tvRepeat = tvNow+CTimerValue(0.45);
    else if( (tvNow-tvRepeat).GetSeconds()>0) { ulMenu |= ulHeld;  tvRepeat = tvNow+CTimerValue(0.13); }
    if( ulMenu!=0) strNote = NULL;
    if( pad.buttons || ulStick || (eState!=TITLE && eState!=LEVELS && eState!=SPLIT)) tvButton = _pTimer->GetHighPrecisionTimer();
    if( _iDemo>=0 && _iDemo<_afnmDemos.Count() && (_pTimer->GetHighPrecisionTimer()-tvButton).GetSeconds()>fDemoWait) {
      if( StartDemo( _afnmDemos[_iDemo])) eState = DEMO; else EndDemo(FALSE);
      ulLast = ~0u;
    }
    const BOOL bComputer = _pGame->gm_csComputerState!=CS_OFF && _pGame->gm_csComputerState!=CS_ONINBACKGROUND;

    if( eState==TITLE) {
      INDEX iDifficulty = Clamp( _pShell->GetINDEX("gam_iStartDifficulty"), -1, 3);
      const BOOL bSaved = samSave.magic[0]!=0;
      astrTitle[0] = bSaved ? CTString("Continue: ")+LevelName(samSave.level) : CTString("Continue (no saved game)");
      astrTitle[1] = "New game";
      astrTitle[2] = "Levels";
      astrTitle[4] = "Split screen";
      astrTitle[5] = "Controls";
      astrTitle[3] = CTString("Difficulty: ")+astrDifficulty[iDifficulty+1];
      INDEX i = MenuKeys( mTitle, ulMenu);
      if( mTitle.iItem==3 && (ulMenu&(SAM_LEFT|SAM_RIGHT)) || i==3) {
        iDifficulty = (iDifficulty+1+((ulMenu&SAM_LEFT) ? 4 : 1))%5-1;
        _pShell->SetINDEX( "gam_iStartDifficulty", iDifficulty);
      }
      if( i==0 && bSaved) {
        _pShell->SetINDEX( "gam_iStartDifficulty", samSave.difficulty);
        _game.ctPlayers = 1;
        fnmLevel = CTString(samSave.level);
        if( StartLevel( fnmLevel, samSave.state>0 ? SamNext::STATE : SamNext::SAVED)) eState = GAME;
        ulLast = ~0u;
      } else if( i==1 && _afnmLevels.Count()>0) {
        _game.ctPlayers = 1;
        fnmLevel = FirstLevel();
        if( StartLevel( fnmLevel, SamNext::LEVEL)) eState = GAME;
        ulLast = ~0u;
      } else if( i==2) {
        eState = LEVELS;
      } else if( i==5) {
        eState = CONTROLS;  eBack = TITLE;
        controlsBefore = samControls;
        ControlsPage(0);
      } else if( i==4 && _afnmLevels.Count()>0) {
        eState = SPLIT;
        for( INDEX iLevel=0; iLevel<_afnmLevels.Count(); iLevel++) {
          if( _afnmLevels[iLevel]==(fnmLevel!="" ? fnmLevel : FirstLevel())) iSplitLevel = iLevel;
        }
      }
    } else if( eState==SPLIT) {
      const int ctPads = Sam_PadCount();
      _game.ctChosen = Clamp( _game.ctChosen, INDEX(2), INDEX(Max( ctPads, 2)));
      iSplitLevel = NextLevel( iSplitLevel, 0);
      const BOOL bCoop = _game.iMode==CSessionProperties::GM_COOPERATIVE;
      // lines: players, mode, level, start; for the others also the limits
      enum { PLAYERS, MODE, LEVEL, LIMIT, MINUTES, START };
      static const int aiCoop[] = { PLAYERS, MODE, LEVEL, START }, aiFight[] = { PLAYERS, MODE, LEVEL, LIMIT, MINUTES, START };
      const int *piLines = bCoop ? aiCoop : aiFight;
      mSplit.ctItems = bCoop ? ARRAYCOUNT(aiCoop) : ARRAYCOUNT(aiFight);
      static const char *const astrMode[] = { "Cooperative", "Scorematch", "Fragmatch" };
      for( INDEX iLine=0; iLine<mSplit.ctItems; iLine++) {
        CTString &str = astrSplit[iLine];
        switch( piLines[iLine]) {
        case PLAYERS: str.PrintF( "Players: %d", _game.ctChosen);  break;
        case MODE:    str = CTString("Mode: ")+astrMode[_game.iMode];  break;
        case LEVEL:   str = CTString("Level: ")+_astrLevels[iSplitLevel];  break;
        case LIMIT:
          if( _game.iLimit==0) str = "No limit";
          else str.PrintF( _game.iMode==CSessionProperties::GM_FRAGMATCH ? "Frags: %d" : "Score: %d0000", _game.iLimit);
          break;
        case MINUTES: if( _game.ctMinutes==0) str = "No time limit"; else str.PrintF( "Minutes: %d", _game.ctMinutes);  break;
        default:      str = ctPads>=2 ? "Start" : "Connect a second controller";
        }
      }
      const INDEX i = MenuKeys( mSplit, ulMenu);
      const int iLine = piLines[Min( mSplit.iItem, mSplit.ctItems-1)];
      const INDEX iStep = ulMenu&SAM_LEFT ? -1 : (ulMenu&SAM_RIGHT) || (i>=0 && iLine!=START) ? 1 : 0;
      if( iStep!=0) switch( iLine) {
      case PLAYERS: { const INDEX ct = Max( ctPads, 2)-1;  _game.ctChosen = 2+(_game.ctChosen-2+iStep+ct)%ct; }  break;
      case MODE:    _game.iMode = (_game.iMode+iStep+3)%3;  break;
      case LEVEL:   iSplitLevel = NextLevel( iSplitLevel, iStep);  break;
      case LIMIT:   _game.iLimit = (_game.iLimit+iStep*5+55)%55;  break;
      case MINUTES: _game.ctMinutes = (_game.ctMinutes+iStep*5+65)%65;  break;
      }
      if( i==-2) eState = TITLE;
      if( i>=0 && iLine==START && ctPads>=2) {
        _game.ctPlayers = _game.ctChosen;
        fnmLevel = _afnmLevels[iSplitLevel];
        eState = StartLevel( fnmLevel, SamNext::LEVEL) ? GAME : TITLE;
        ulLast = ~0u;
      }
    } else if( eState==LEVELS) {
      const INDEX i = MenuKeys( mLevels, ulMenu);
      if( i==-2) eState = TITLE;
      if( i>=0) {
        _game.ctPlayers = 1;
        fnmLevel = _afnmLevels[i];
        if( StartLevel( fnmLevel, SamNext::LEVEL)) eState = GAME;
        ulLast = ~0u;
      }
    } else if( eState==CONTROLS) {
      if( !ControlsPage( ulMenu)) {
        eState = eBack;
        if( memcmp( &samControls, &controlsBefore, sizeof(samControls))!=0) strNote = Sam_StoreControls();
      }
    } else if( eState==PAUSE) {
      INDEX i = MenuKeys( _game.ctPlayers>1 ? mPauseSplit : mPause, ulMenu);
      if( ulMenu&SAM_START) i = 0;             // the button that stopped the game lets it go on
      if( _game.ctPlayers>1 && i>=1) i++;      // without saving
      if( i==0 || i==-2) eState = GAME;
      if( i==1) {
        const char *str = Sam_SaveGame();
        astrPause[1] = str==NULL ? "Game saved" : str;
        ulLast = ~0u;
      }
      if( i==2) samRestart = bFromStart = true;
      if( i==3) {
        eState = CONTROLS;  eBack = PAUSE;
        controlsBefore = samControls;
        ControlsPage(0);
      }
      if( i==4) { _pGame->StopGame(); eState = TITLE; }
    } else if( eState==DEMO) {
      if( ulNew || samRestart || samLeave || !_pGame->gm_bGameOn || _pNetwork->IsDemoPlayFinished()) {
        samRestart = samLeave = false;
        EndDemo(TRUE);
        eState = TITLE;
        ulLast = ~0u;
      }
    } else {
      if( !_pGame->gm_bGameOn) eState = TITLE;
      else if( bComputer) ComputerKeys( pad, ulNew);
      else if( ulNew&SAM_START) { eState = PAUSE; mPause.iItem = mPauseSplit.iItem = 0; astrPause[1] = "Save game"; }
    }

    if( samStateFailed) {
      samStateFailed = false;
      samRestart = bFromStart = true;
    }

    if( samRestart) {
      samRestart = false;
      const BOOL bSaved = samSave.magic[0]!=0 && _game.ctPlayers<=1;
      if( bSaved) fnmLevel = CTString(samSave.level);
      const int iKind = !bSaved ? SamNext::LEVEL : samSave.state>0 && !bFromStart ? SamNext::STATE : SamNext::SAVED;
      bFromStart = false;
      eState = StartLevel( fnmLevel, iKind) ? GAME : TITLE;
      ulLast = ~0u;
    }

    if( samLeave) {
      samLeave = false;
      fnmLevel = CTString(samNext.level);
      eState = StartLevel( fnmLevel, SamNext::CHANGE) ? GAME : TITLE;
      ulLast = ~0u;
    }

    const BOOL bPause = eState==PAUSE || (eState==CONTROLS && eBack==PAUSE);
    const BOOL bInput = eState==GAME && !bComputer;
    if( bInput && !_pInput->IsInputEnabled()) _pInput->EnableInput(_hwndMain);
    if( !bInput) _pInput->DisableInput();
    _pNetwork->SetLocalPause( bPause || bComputer);

    const BOOL bGame = eState==GAME || bPause || eState==DEMO;
    if( bGame) _pGame->GameMainLoop(); else _pNetwork->GameInactive();

    // The saved game and what later ones are compared with take a second each.
    // That still belongs to loading, whose picture stays until then.
    if( eState==GAME && Sam_StateBegins() && (_pTimer->GetHighPrecisionTimer()-_tvStarted).GetSeconds()<5.0f) {
      _pTimer->Sleep(5);
      continue;
    }

    if( bGame) {
      _pGame->GameRedrawView( _pdp, bPause ? 0 : GRV_SHOWEXTRAS);
      if( !bPause && _pdp->Lock()) { _pGame->ComputerRender(_pdp); _pdp->Unlock(); }
    }
    if( eState==DEMO && (INDEX(_pTimer->GetLerpedCurrentTick()*1.2f)&1) && _pdp->Lock()) {
      PutLine( _pdp, "PRESS START", 0.2f, C_WHITE);
      _pdp->Unlock();
    }
    if( eState!=GAME && eState!=DEMO && _pdp->Lock()) {
      if( eState==CONTROLS) DrawControls( _pdp, !bGame);
      else DrawMenu( _pdp, eState==TITLE ? mTitle : eState==LEVELS ? mLevels : eState==SPLIT ? mSplit : _game.ctPlayers>1 ? mPauseSplit : mPause, !bGame);
      if( eState==LEVELS && mLevels.ctItems==0) PutLine( _pdp, "No levels found", 0.5f, C_WHITE);
      if( strNote!=NULL) PutLine( _pdp, strNote, 0.9f, C_ORANGE);
      else if( eState==TITLE) {
        PutLine( _pdp, "Dreamcast Port by Pascal Papara", 0.885f, C_ORANGE);
        PutLine( _pdp, "Tested by Pavel Popov", 0.925f, C_lGRAY);
      }
      _pdp->Unlock();
    }
    _pvp->SwapBuffers();
    samFrame++;
#ifdef _arch_dreamcast
    static const unsigned long ulProfile = getenv("SAM_PROFILE_AT") ? atoi(getenv("SAM_PROFILE_AT")) : 30;
    if( samFrame==ulProfile && !getenv("SAM_PROFILE_LOADING")) Sam_Profile();
#endif
    if( ctFrames && samFrame>=ctFrames) break;
    if( samFrame%100==0) {
      Memory("playing");
      if( _ctRoom>0) printf( "[SAM] made room %u times\n", _ctRoom);
      printf( "[SAM] picture %lu: %d ms, %d triangles, %d drawn, %d batches, textures %d (%d KB), %d dropped, %d reloaded, %d failed\n",
              samFrame, INDEX((_pTimer->GetHighPrecisionTimer()-tvStatus).GetSeconds()*10), samStats.triangles, samStats.drawn,
              samStats.batches, samStats.textures, samStats.textureBytes/1024, samStats.dropped, samStats.reloaded, samStats.failedUploads);
      tvStatus = _pTimer->GetHighPrecisionTimer();
    }
#ifndef _arch_dreamcast
    static CTimerValue tvLast(-1.0f);     // about as many pictures as on the Dreamcast
    const FLOAT fPassed = (_pTimer->GetHighPrecisionTimer()-tvLast).GetSeconds();
    if( fPassed<0.033f) _pTimer->Sleep( DWORD((0.033f-Max(fPassed,0.0f))*1000));
    tvLast = _pTimer->GetHighPrecisionTimer();
#endif
  }
  _pGame->StopGame();
#ifdef _arch_dreamcast
  return 0;   // the console goes off, nothing to tidy up
#endif
  _pGame->End();
  SE_EndEngine();
  return 0;
}

static void Stopped( const char *strError)
{
  printf( "[SAM] stopped: %s\n", strError);
#ifdef _arch_dreamcast
  extern void Sam_Stopped( const char *strMessage);
  Sam_Stopped(strError);
#endif
}

static int Guarded( int argc, char **argv)
{
  try {
    return Run( argc, argv);
  } catch( char *strError) {
    Stopped(strError);
  } catch( const char *strError) {
    Stopped(strError);
  }
  return 1;
}

#ifdef _arch_dreamcast
// Lines NAME=VALUE in SAM.INI on the disc take the place of the environment.
static void ReadSettings(void)
{
  FILE *f = fopen( "/cd/SAM.INI", "r");
  if( f==NULL) return;
  char str[400];
  while( fgets( str, sizeof(str), f)) {
    str[strcspn( str, "\r\n")] = 0;
    char *strValue = strchr( str, '=');
    if( strValue==NULL) continue;
    *strValue++ = 0;
    setenv( str, strValue, 1);
  }
  fclose(f);
}

static void *Thread( void *)
{
  static char *astr[] = { (char*)"sam", NULL };
  Guarded( 1, astr);
  return NULL;
}

int main( int argc, char **argv)
{
  extern void Sam_CatchCrashes(void);
  extern void Sam_FirstPicture(void);
  Sam_CatchCrashes();
  Sam_FirstPicture();
  extern void Sam_WaitForDisc(void);
  Sam_WaitForDisc();
  ReadSettings();
  if( getenv("SAM_CRASH")) __asm__ __volatile__(".word 0xfffd");  // to look at the screen of sam_crash.cpp
  kthread_attr_t attr = { 0 };
  attr.stack_size = 192*1024;    // the engine keeps large arrays on the stack
  attr.prio = PRIO_DEFAULT;
  attr.label = "game";
  kthread_t *pth = thd_create_ex( &attr, Thread, NULL);
  if( pth!=NULL) thd_join( pth, NULL);
  printf( "[SAM] end\n");
  thd_sleep(1000);
  return 0;
}
#else
int main( int argc, char **argv) { return Guarded( argc, argv); }
#endif
