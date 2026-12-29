// Saved games. At the beginning of a level it is the level and the player's things, by
// itself; from the menu also the state of the level (sam_state.cpp). After death the
// game goes on from the last one. GNU GPL v2.
#ifdef _arch_dreamcast
#include <kos.h>
#include <dc/maple/vmu.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#undef LIST_HEAD
#endif
#include <Entities/StdH/StdH.h>
#include <Entities/Player.h>
#include <Entities/PlayerWeapons.h>
#include <stddef.h>
#include "sam_save.h"
#include "sam_input.h"
#include "sam_xz.h"

SamSave samSave;
bool samSaveApply = false;
SamNext samNext;
bool samLeave = false, samStateFailed = false;
static CTString _strLast;        // the level of the last call

static void TakeControls( const void *pv)
{
  SamControls c;
  memcpy( &c, pv, sizeof(c));
  if( memcmp( c.magic, samControls.magic, sizeof(c.magic))!=0) return;
  for( INDEX i=0; i<4; i++) c.pad[i].speed = Clamp( INDEX(c.pad[i].speed), INDEX(1), INDEX(10));
  samControls = c;
}

void Sam_NewGame(void) { _strLast = ""; }

static CPlayer *Player( INDEX i=0)
{
  CPlayer *pen = (CPlayer*)CEntity::GetPlayerEntity(i);
  return pen!=NULL && pen->m_penWeapons!=NULL ? pen : NULL;
}

// between a player and samSave or what is kept for the next level
static void Exchange( CPlayer *pen, bool bTake, SamSave &samSave=::samSave)
{
  CPlayerWeapons &w = (CPlayerWeapons&)*pen->m_penWeapons;
  PlayerStats &ps = pen->m_psGameStats;
  INDEX *const api[] = { &w.m_iBullets, &w.m_iShells, &w.m_iRockets, &w.m_iGrenades, &w.m_iElectricity, &w.m_iIronBalls,
                         &ps.ps_iScore, &ps.ps_iKills, &ps.ps_iDeaths, &ps.ps_iSecrets,
                         &pen->m_iMana, &w.m_iAvailableWeapons, (INDEX*)&pen->m_ulKeys };
  int *const apiSave[] = { &samSave.ammo[0], &samSave.ammo[1], &samSave.ammo[2], &samSave.ammo[3], &samSave.ammo[4], &samSave.ammo[5],
                           &samSave.stats[0], &samSave.stats[1], &samSave.stats[2], &samSave.stats[3],
                           &samSave.mana, &samSave.weapons, &samSave.keys };
  for( INDEX i=0; i<ARRAYCOUNT(api); i++) if( bTake) *apiSave[i] = *api[i]; else *api[i] = *apiSave[i];
  if( bTake) {
    memcpy( samSave.magic, "SAM2", 4);
    samSave.difficulty = _pShell->GetINDEX("gam_iStartDifficulty");
    samSave.health  = pen->GetHealth();
    samSave.armor   = pen->m_fArmor;
    samSave.weapon  = w.m_iWantedWeapon;
    samSave.seconds = ps.ps_tmTime;
    snprintf( samSave.group, sizeof(samSave.group), "%s", (const char*)pen->m_strGroup);
    return;
  }
  pen->SetHealth( samSave.health);
  pen->m_fArmor = samSave.armor;
  ps.ps_tmTime = samSave.seconds;
  w.Precache();
  if( w.m_iCurrentWeapon!=samSave.weapon) {
    w.m_iWantedWeapon = (WeaponType)samSave.weapon;
    w.m_bChangeWeapon = TRUE;
  }
}

static void Arrive( CPlayer *pen, INDEX i, const SamSave &things)
{
  const float *pf = samNext.place[i];
  pen->Teleport( CPlacement3D( FLOAT3D( pf[0], pf[1], pf[2]), ANGLE3D( pf[3], pf[4], pf[5])), FALSE);
  _SwcWorldChange.strGroup = things.group;
  _SwcWorldChange.iType = samNext.link;
  _SwcWorldChange.plLink = CPlacement3D( FLOAT3D(0,0,0), ANGLE3D(0,0,0));
}

// The player looks for its place in a level. Returns the kind of the link.
INDEX Sam_Arrive( CEntity *penPlayer, INDEX iType)
{
  CPlayer *pen = (CPlayer*)penPlayer;
  if( !GetSP()->sp_bSinglePlayer) {
    const INDEX i = pen->GetMyPlayerIndex();
    if( samNext.kind!=SamNext::CHANGE || i<0 || i>=4) return iType;
    SamSave &things = samNext.things[i];
    if( things.group[0]!=0) pen->m_strGroup = things.group;
    if( things.state!=0) {
      things.state = 0;
      PlayerStats &ps = pen->m_psGameStats;
      ps.ps_iScore = things.stats[0];  ps.ps_iKills = things.stats[1];
      ps.ps_iDeaths = things.stats[2];  ps.ps_iSecrets = things.stats[3];
      ps.ps_tmTime = things.seconds;
    }
    if( things.magic[0]==0 || pen->m_penWeapons==NULL) return iType;
    things.magic[0] = 0;             // only once, not after dying
    Exchange( pen, false, things);
    Arrive( pen, i, things);
    return samNext.link;
  }
  if( samNext.kind==SamNext::CHANGE && pen->m_penWeapons!=NULL) {
    // before the marker gives and takes
    samNext.kind = SamNext::NO_NEXT;
    Exchange( pen, false);
    pen->m_strGroup = samSave.group;
    Arrive( pen, 0, samSave);
    return samNext.link;
  }
  if( samSaveApply) pen->m_strGroup = samSave.group;
  return iType;
}

// The engine wants to go to another level: the main loop does that with a new start.
BOOL Sam_ChangeLevel( const CTFileName &fnm)
{
  CPlayer *pen = Player();
  if( pen==NULL || fnm.Length()>=(INDEX)sizeof(samNext.level)) return FALSE;
  const BOOL bAlone = GetSP()->sp_bSinglePlayer;
  if( bAlone && pen->GetHealth()<=0) return TRUE;    // the dead begin their level again
  samLeave = true;
  memset( samNext.things, 0, sizeof(samNext.things));
  samNext.link = _SwcWorldChange.iType;
  strcpy( samNext.level, fnm);
  for( INDEX iPlayer=0; iPlayer<(bAlone ? 1 : 4); iPlayer++) {
    SamSave &things = bAlone ? samSave : samNext.things[iPlayer];
    pen = Player(iPlayer);
    if( pen!=NULL) {
      Exchange( pen, true, things);
      if( !bAlone) things.state = 1;                     // for the score
      if( pen->GetHealth()<=0) things.magic[0] = 0;      // the dead begin the next level with nothing else
    }
    strcpy( things.level, fnm);
    snprintf( things.group, sizeof(things.group), "%s", (const char*)_SwcWorldChange.strGroup);
    if( pen==NULL) continue;
    CPlacement3D pl = pen->GetPlacement();
    pl.AbsoluteToRelative( _SwcWorldChange.plLink);
    for( INDEX i=0; i<3; i++) {
      samNext.place[iPlayer][i]   = pl.pl_PositionVector(i+1);
      samNext.place[iPlayer][i+3] = pl.pl_OrientationAngle(i+1);
    }
  }
  return TRUE;
}

// GameMainLoop calls this in place of the quick save. The player does so at the
// beginning of a level, when it has its weapons, and some markers inside do.
void Sam_QuickSave(void)
{
  CPlayer *pen = Player();
  if( pen==NULL || !GetSP()->sp_bSinglePlayer) return;
  const CTString strLevel = _pNetwork->ga_World.wo_fnmFileName;
  const BOOL bNew = samSaveApply || strLevel!=_strLast;
  _strLast = strLevel;
  if( !bNew || strLevel.Length()>=(INDEX)sizeof(samSave.level)) return;
  if( samSaveApply) {
    samSaveApply = false;
    Exchange( pen, false);
    return;
  }
  memset( &samSave, 0, sizeof(samSave));
  strcpy( samSave.level, strLevel);
  Exchange( pen, true);
  const char *str = Sam_StoreCard();
  CPrintF( "%s\n", str==NULL ? "Game saved" : str);
}

void Sam_StateLoaded(void)
{
  samSaveApply = false;            // the player has everything already
  _strLast = _pNetwork->ga_World.wo_fnmFileName;
}

// ------------------------------------------------------------------- the card

#ifdef _arch_dreamcast

static const char *SAVE_NAME = "SERIOUSSAM_1", *CONTROLS_NAME = "SERIOUSSAM_C", *APP_NAME = "SERIOUSSAMDC";
enum { HEADER = 128+512 };         // with one icon

static maple_device_t *Card( int i) { return maple_enum_type( i, MAPLE_FUNC_MEMCARD); }

// the file on a card, for free(); the saved game in it stands after the header
static uint8_t *ReadCard( maple_device_t *dev, SamSave &save)
{
  void *pv = NULL;  int size = 0;
  if( vmufs_read( dev, SAVE_NAME, &pv, &size)<0 || pv==NULL) return NULL;
  vmu_pkg_t pkg;
  if( vmu_pkg_parse( (uint8_t*)pv, size, &pkg)==0 && pkg.data_len>=(int)sizeof(save) && pkg.data==(uint8_t*)pv+HEADER) {
    memcpy( &save, pkg.data, sizeof(save));
    if( memcmp( save.magic, "SAM2", 4)==0 && save.state>=0 && save.state<=pkg.data_len-(int)sizeof(save)) return (uint8_t*)pv;
  }
  free( pv);
  return NULL;
}

void Sam_LoadCard(void)
{
  maple_device_t *dev;
  for( int i=0; (dev=Card(i))!=NULL; i++) {
    SamSave save;
    uint8_t *pub = ReadCard( dev, save);
    if( pub==NULL) continue;
    free( pub);
    if( samSave.magic[0]==0 || save.count>samSave.count) samSave = save;
  }
  for( int i=0; (dev=Card(i))!=NULL; i++) {
    void *pv = NULL;  int size = 0;
    if( vmufs_read( dev, CONTROLS_NAME, &pv, &size)<0 || pv==NULL) continue;
    vmu_pkg_t pkg;
    const bool bOk = vmu_pkg_parse( (uint8_t*)pv, size, &pkg)==0 && pkg.data_len>=(int)sizeof(SamControls);
    if( bOk) TakeControls( pkg.data);
    free( pv);
    if( bOk) break;
  }
}

unsigned char *Sam_ReadState( int &size)
{
  maple_device_t *dev;
  for( int i=0; (dev=Card(i))!=NULL; i++) {
    SamSave save;
    uint8_t *pub = ReadCard( dev, save);
    if( pub==NULL) continue;
    // another card since then?
    if( save.state>0 && save.count==samSave.count && strcmp( save.level, samSave.level)==0) {
      memmove( pub, pub+HEADER+sizeof(save), save.state);
      size = save.state;
      return pub;
    }
    free( pub);
  }
  return NULL;
}

static uint16_t Crc( const uint8_t *pub, int size)
{
  int n = 0;
  for( int i=0; i<size; i++) {
    n ^= pub[i]<<8;
    for( int c=0; c<8; c++) n = (n&0x8000) ? (n<<1)^4129 : n<<1;
  }
  return n;
}

// pub: room for the header, the data and zeros up to a whole block
static void Header( uint8_t *pub, int slData, int size, const char *strLong)
{
  // an S in the colours of the game
  static const char *const apstr[7] = { " ### ", "#   #", "#    ", " ### ", "    #", "#   #", " ### " };
  memset( pub, 0, HEADER);
  vmu_hdr_t &hdr = *(vmu_hdr_t*)pub;
  uint8_t *const icon = pub+128;
  for( int y=0; y<28; y++) for( int x=0; x<20; x++) {
    if( apstr[y/4][x/4]=='#') icon[(y+2)*16+(x+6)/2] |= (x&1) ? 1 : 16;
  }
  memset( hdr.desc_short, ' ', sizeof(hdr.desc_short));
  memcpy( hdr.desc_short, "Serious Sam", 11);
  memset( hdr.desc_long, ' ', sizeof(hdr.desc_long));
  memcpy( hdr.desc_long, strLong, Min( strlen(strLong), sizeof(hdr.desc_long)));
  strcpy( hdr.app_id, APP_NAME);
  hdr.icon_cnt = 1;
  hdr.data_len = slData;
  hdr.icon_pal[0] = 0xF420;
  hdr.icon_pal[1] = 0xFFA0;
  memset( pub+HEADER+slData, 0, size-HEADER-slData);
  hdr.crc = Crc( pub, HEADER+slData);
}

const char *Sam_StoreControls(void)
{
  maple_device_t *dev, *devTo = NULL;
  if( Card(0)==NULL) return "No memory card: kept until you switch off";
  static uint8_t aub[1024] __attribute__((aligned(32)));
  memcpy( aub+HEADER, &samControls, sizeof(samControls));
  Header( aub, sizeof(samControls), sizeof(aub), "Controls");
  for( int i=0; (dev=Card(i))!=NULL && devTo==NULL; i++) {
    void *pv = NULL;  int size = 0;
    if( vmufs_read( dev, CONTROLS_NAME, &pv, &size)>=0 && pv!=NULL) devTo = dev;
    free( pv);
  }
  for( int i=0; (dev=Card(i))!=NULL && devTo==NULL; i++) if( vmufs_free_blocks(dev)>=2) devTo = dev;
  if( devTo==NULL) return "Memory card full: kept until you switch off";
  const int status = vmufs_write( devTo, CONTROLS_NAME, aub, sizeof(aub), VMUFS_OVERWRITE);
  printf( "[SAM] saved controls: %d\n", status);
  return status==0 ? NULL : "Memory card error: kept until you switch off";
}

// pub: a header, samSave and what follows it; room up to a whole block
static const char *Store( uint8_t *pub, int slData)
{
  // which cards have one, and how new?
  maple_device_t *dev, *devTo = NULL;
  const int size = (HEADER+slData+511)&~511;
  int count = 0;
  for( int i=0; (dev=Card(i))!=NULL; i++) {
    SamSave save;
    uint8_t *pubOld = ReadCard( dev, save);
    if( pubOld==NULL) continue;
    free( pubOld);
    count = Max( count, save.count);
    const int blocks = (HEADER+(int)sizeof(save)+save.state+511)/512;
    if( devTo==NULL && vmufs_free_blocks(dev)+blocks>=size/512) devTo = dev;
  }
  count++;
  memcpy( pub+HEADER+offsetof(SamSave,count), &count, sizeof(count));
  const CTString strLevel = CTFileName(CTString(samSave.level)).FileName();
  Header( pub, slData, size, strLevel);
  // the card that has one, else the first with room
  int status = -7;
  for( int i=0; (dev=Card(i))!=NULL && devTo==NULL; i++) if( vmufs_free_blocks(dev)*512>=size) devTo = dev;
  if( devTo!=NULL) status = vmufs_write( devTo, SAVE_NAME, pub, size, VMUFS_OVERWRITE);
  if( status==0) samSave.count = count;
  printf( "[SAM] saved %s: %d, %d blocks\n", samSave.level, status, size/512);
  static char strNoRoom[64];
  snprintf( strNoRoom, sizeof(strNoRoom), "Memory card full: %d blocks needed", size/512);
  return status==0 ? NULL : devTo==NULL ? strNoRoom : "Memory card error: the game is not saved";
}

static bool HaveCard(void) { return Card(0)!=NULL; }
unsigned char *Sam_DiscMemory(void);
enum { MAXSTATE = 64*1024 };

#else

enum { HEADER = 0, MAXSTATE = 64*1024 };

static CTString Name(void) { return CTString( getenv("SAM_DATA") ? getenv("SAM_DATA") : ".")+"/sam.sav"; }
static bool HaveCard(void) { return true; }
static CTString ControlsName(void) { return CTString( getenv("SAM_DATA") ? getenv("SAM_DATA") : ".")+"/controls.sav"; }

const char *Sam_StoreControls(void)
{
  FILE *f = fopen( ControlsName(), "wb");
  if( f==NULL) return "The controls are not saved";
  fwrite( &samControls, sizeof(samControls), 1, f);
  fclose(f);
  return NULL;
}

void Sam_LoadCard(void)
{
  if( FILE *f = fopen( ControlsName(), "rb")) {
    SamControls c;
    if( fread( &c, sizeof(c), 1, f)==1) TakeControls( &c);
    fclose(f);
  }
  FILE *f = fopen( Name(), "rb");
  if( f==NULL) return;
  if( fread( &samSave, sizeof(samSave), 1, f)!=1 || memcmp( samSave.magic, "SAM2", 4)!=0) memset( &samSave, 0, sizeof(samSave));
  fclose(f);
}

unsigned char *Sam_ReadState( int &size)
{
  FILE *f = fopen( Name(), "rb");
  if( f==NULL) return NULL;
  SamSave save;
  UBYTE *pub = NULL;
  if( fread( &save, sizeof(save), 1, f)==1 && save.state>0) {
    pub = (UBYTE*)malloc( save.state);
    size = fread( pub, 1, save.state, f);
  }
  fclose(f);
  return pub;
}

static const char *Store( UBYTE *pub, int slData)
{
  FILE *f = fopen( Name(), "wb");
  if( f==NULL) return "The game is not saved";
  fwrite( pub, slData, 1, f);
  fclose(f);
  return NULL;
}

static XzWork _xzWork;
static UBYTE *Sam_DiscMemory(void) { return (UBYTE*)&_xzWork; }

#endif

const char *Sam_StoreCard(void)
{
  if( !HaveCard()) return "No memory card: the game is not saved";
  static UBYTE aub[(HEADER+sizeof(samSave)+1023)&~511] __attribute__((aligned(32)));
  samSave.state = 0;
  memcpy( aub+HEADER, &samSave, sizeof(samSave));
  return Store( aub, sizeof(samSave));
}

const char *Sam_SaveGame(void)
{
  CPlayer *pen = Player();
  if( pen==NULL || samSave.magic[0]==0 || pen->GetHealth()<=0) return "The game cannot be saved now";
  if( !HaveCard()) return "No memory card: the game is not saved";
  // the largest piece of memory there is
  int slRoom = MAXSTATE;
  UBYTE *pub = NULL;
  for( ; slRoom>=12*1024 && (pub = (UBYTE*)malloc( HEADER+sizeof(samSave)+slRoom+512))==NULL; slRoom -= 4096);
  if( pub==NULL) return "The game is not saved: no memory";
  const int slOld = samSave.state;
  const int slState = Sam_SaveState( (XzWork*)Sam_DiscMemory(), pub+HEADER+sizeof(samSave), slRoom);
  const char *str = "The game is not saved: too much has happened";
  if( slState>0) {
    samSave.state = slState;
    memcpy( pub+HEADER, &samSave, sizeof(samSave));
    str = Store( pub, sizeof(samSave)+slState);
  }
  if( str!=NULL) samSave.state = slOld;
  free( pub);
  return str;
}
