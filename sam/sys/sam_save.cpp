// A saved game of the engine holds the whole level, 3 MB. A memory card has 100 KB,
// so what stays is the level and the player's things at its beginning; that is also
// where the game goes on after death. GNU GPL v2.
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
#include "sam_save.h"

SamSave samSave;
bool samSaveApply = false;
static CTString _strLast;        // the level of the last call

void Sam_NewGame(void) { _strLast = ""; }

// GameMainLoop calls this in place of the quick save. The player does so at the
// beginning of a level, when it has its weapons, and some markers inside do.
void Sam_QuickSave(void)
{
  CPlayer *pen = (CPlayer*)CEntity::GetPlayerEntity(0);
  if( pen==NULL || pen->m_penWeapons==NULL) return;
  const CTString strLevel = _pNetwork->ga_World.wo_fnmFileName;
  const BOOL bNew = samSaveApply || strLevel!=_strLast;
  _strLast = strLevel;
  if( !bNew || strLevel.Length()>=(INDEX)sizeof(samSave.level)) return;

  CPlayerWeapons &w = (CPlayerWeapons&)*pen->m_penWeapons;
  INDEX *const api[6] = { &w.m_iBullets, &w.m_iShells, &w.m_iRockets, &w.m_iGrenades, &w.m_iElectricity, &w.m_iIronBalls };
  PlayerStats &ps = pen->m_psGameStats;
  INDEX *const aps[4] = { &ps.ps_iScore, &ps.ps_iKills, &ps.ps_iDeaths, &ps.ps_iSecrets };

  if( samSaveApply) {
    samSaveApply = false;
    pen->SetHealth( samSave.health);
    pen->m_fArmor = samSave.armor;
    pen->m_ulKeys = samSave.keys;
    pen->m_iMana  = samSave.mana;
    w.m_iAvailableWeapons = samSave.weapons;
    for( INDEX i=0; i<6; i++) *api[i] = samSave.ammo[i];
    for( INDEX i=0; i<4; i++) *aps[i] = samSave.stats[i];
    ps.ps_tmTime = samSave.seconds;
    w.Precache();
    if( w.m_iCurrentWeapon!=samSave.weapon) {
      w.m_iWantedWeapon = (WeaponType)samSave.weapon;
      w.m_bChangeWeapon = TRUE;
    }
    return;
  }

  memset( &samSave, 0, sizeof(samSave));
  memcpy( samSave.magic, "SAM1", 4);
  samSave.difficulty = _pShell->GetINDEX("gam_iStartDifficulty");
  strcpy( samSave.level, strLevel);
  samSave.health  = pen->GetHealth();
  samSave.armor   = pen->m_fArmor;
  samSave.keys    = pen->m_ulKeys;
  samSave.mana    = pen->m_iMana;
  samSave.weapons = w.m_iAvailableWeapons;
  samSave.weapon  = w.m_iWantedWeapon;
  for( INDEX i=0; i<6; i++) samSave.ammo[i] = *api[i];
  for( INDEX i=0; i<4; i++) samSave.stats[i] = *aps[i];
  samSave.seconds = ps.ps_tmTime;
  const char *str = Sam_StoreCard();
  CPrintF( "%s\n", str==NULL ? "Game saved" : str);
}

#ifdef _arch_dreamcast

static const char *SAVE_NAME = "SERIOUSSAM_1", *APP_NAME = "SERIOUSSAMDC";

static maple_device_t *Card( int i) { return maple_enum_type( i, MAPLE_FUNC_MEMCARD); }

void Sam_LoadCard(void)
{
  maple_device_t *dev;
  for( int i=0; (dev=Card(i))!=NULL; i++) {
    void *pv = NULL;  int size = 0;
    if( vmufs_read( dev, SAVE_NAME, &pv, &size)<0 || pv==NULL) continue;
    vmu_pkg_t pkg;
    const bool ok = vmu_pkg_parse( (uint8_t*)pv, size, &pkg)==0 && pkg.data_len>=(int)sizeof(samSave) && memcmp( pkg.data, "SAM1", 4)==0;
    if( ok) memcpy( &samSave, pkg.data, sizeof(samSave));
    free( pv);
    if( ok) return;
  }
}

const char *Sam_StoreCard(void)
{
  if( Card(0)==NULL) return "No memory card: the game is not saved";
  // an S in the colours of the game
  static const char *const apstr[7] = { " ### ", "#   #", "#    ", " ### ", "    #", "#   #", " ### " };
  static uint8_t icon[512];
  memset( icon, 0, sizeof(icon));
  for( int y=0; y<28; y++) for( int x=0; x<20; x++) {
    if( apstr[y/4][x/4]=='#') icon[(y+2)*16+(x+6)/2] |= (x&1) ? 1 : 16;
  }
  vmu_pkg_t pkg;
  memset( &pkg, 0, sizeof(pkg));
  strcpy( pkg.desc_short, "Serious Sam");
  strncpy( pkg.desc_long, CTFileName(CTString(samSave.level)).FileName(), sizeof(pkg.desc_long)-1);
  strcpy( pkg.app_id, APP_NAME);
  pkg.icon_cnt = 1;
  pkg.icon_data = icon;
  pkg.icon_pal[0] = 0xF420;
  pkg.icon_pal[1] = 0xFFA0;
  pkg.data = (const uint8_t*)&samSave;
  pkg.data_len = sizeof(samSave);
  uint8_t *pub = NULL;  int size = 0;
  if( vmu_pkg_build( &pkg, &pub, &size)<0) return "The game is not saved: no memory";
  // the card that has one, else the first with room
  int status = -7;
  maple_device_t *dev, *devTo = NULL;
  for( int i=0; (dev=Card(i))!=NULL && devTo==NULL; i++) {
    void *pv = NULL;  int n = 0;
    if( vmufs_read( dev, SAVE_NAME, &pv, &n)>=0 && pv!=NULL) { free( pv);  devTo = dev; }
  }
  for( int i=0; (dev=Card(i))!=NULL && devTo==NULL; i++) if( vmufs_free_blocks(dev)*512>=size) devTo = dev;
  if( devTo!=NULL) status = vmufs_write( devTo, SAVE_NAME, pub, size, VMUFS_OVERWRITE);
  free( pub);
  printf( "[SAM] saved %s: %d\n", samSave.level, status);
  return status==0 ? NULL : devTo==NULL ? "Memory card full: 3 blocks needed" : "Memory card error: the game is not saved";
}

#else

static FILE *Open( const char *strMode)
{
  return fopen( CTString( getenv("SAM_DATA") ? getenv("SAM_DATA") : ".")+"/sam.sav", strMode);
}

void Sam_LoadCard(void)
{
  FILE *f = Open("rb");
  if( f==NULL) return;
  if( fread( &samSave, sizeof(samSave), 1, f)!=1 || memcmp( samSave.magic, "SAM1", 4)!=0) memset( &samSave, 0, sizeof(samSave));
  fclose(f);
}

const char *Sam_StoreCard(void)
{
  FILE *f = Open("wb");
  if( f==NULL) return "The game is not saved";
  fwrite( &samSave, sizeof(samSave), 1, f);
  fclose(f);
  return NULL;
}

#endif
