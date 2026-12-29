// Controller for the engine: it appears as joystick 1. Takes the place of
// SDLInput.cpp. GNU GPL v2.
#include "Engine/StdH.h"
#include <Engine/Base/Input.h>
#include <Engine/Base/KeyNames.h>
#include <Engine/Base/Console.h>
#include <Engine/Base/Timer.h>
#include <Engine/Math/Functions.h>
#include "sam_input.h"

// A script in SAM_PAD, "from-to:buttons[,x,y];..." with times in frames,
// for example SAM_PAD="60-62:16;100-200:1024,0,-1". The only pad on the PC.
// SAM_PAD2 to SAM_PAD4 are those of the other players.
extern unsigned long samFrame;

SamControls samControls = { { 'S','A','M','C' }, { { 0,5,0,0 }, { 0,5,0,0 }, { 0,5,0,0 }, { 0,5,0,0 } } };

// The game always has the stick to look and A, B, X, Y to walk: make it so.
static void Arrange( SamPad &pad, INDEX iJoy, FLOAT fPassed)
{
  const SamControls::Pad &c = samControls.pad[iJoy];
  if( c.buttonsLook) {
    const float fLimit = 0.35f;
    const float x = pad.x, y = pad.y;
    pad.x = float((pad.buttons&SAM_B)!=0) - float((pad.buttons&SAM_X)!=0);
    pad.y = float((pad.buttons&SAM_A)!=0) - float((pad.buttons&SAM_Y)!=0);
    // slow at first, to aim
    static FLOAT afHeld[4];
    FLOAT &fHeld = afHeld[iJoy];
    fHeld = pad.x!=0 || pad.y!=0 ? Min( fHeld+fPassed*2.0f, 1.0f) : 0.0f;
    pad.x *= 0.35f+0.55f*fHeld;
    pad.y *= 0.35f+0.55f*fHeld;
    pad.buttons &= ~(SAM_A|SAM_B|SAM_X|SAM_Y);
    if( x>+fLimit) pad.buttons |= SAM_B;
    if( x<-fLimit) pad.buttons |= SAM_X;
    if( y>+fLimit) pad.buttons |= SAM_A;
    if( y<-fLimit) pad.buttons |= SAM_Y;
  }
  if( c.swapTriggers) {
    const unsigned ul = pad.buttons;
    pad.buttons &= ~(SAM_L|SAM_R);
    if( ul&SAM_L) pad.buttons |= SAM_R;
    if( ul&SAM_R) pad.buttons |= SAM_L;
    Swap( pad.l, pad.r);
  }
}

static void Script( SamPad &pad, const char *str)
{
  while( str && *str) {
    unsigned from, to, buttons;  float x = 0, y = 0;
    if( sscanf( str, "%u-%u:%u,%f,%f", &from, &to, &buttons, &x, &y)>=3 && samFrame>=from && samFrame<=to) {
      pad.buttons |= buttons;  pad.x += x;  pad.y += y;
    }
    str = strchr( str, ';');
    if( str) str++;
  }
  if( pad.buttons&SAM_L) pad.l = 1;
  if( pad.buttons&SAM_R) pad.r = 1;
}

static const char *Scripted( int iPad)
{
  static const char *const astr[] = { getenv("SAM_PAD"), getenv("SAM_PAD2"), getenv("SAM_PAD3"), getenv("SAM_PAD4") };
  return astr[iPad];
}

#ifdef _arch_dreamcast
#include <dc/maple.h>
#include <dc/maple/controller.h>

static float Dead( int i)
{
  const int iDead = 14;
  if( i>iDead)  return i>=127  ? 1.0f  : (i-iDead)/float(127-iDead);
  if( i<-iDead) return i<=-127 ? -1.0f : (i+iDead)/float(127-iDead);
  return 0;
}

int Sam_PadCount(void)
{
  if( Scripted(0)) return 4;
  int ct = 0;
  while( ct<4 && maple_enum_type( ct, MAPLE_FUNC_CONTROLLER)!=NULL) ct++;
  return ct;
}

bool Sam_ReadPad( SamPad &pad, int iPad)
{
  memset( &pad, 0, sizeof(pad));
  if( Scripted(0)) { Script( pad, Scripted(iPad));  return true; }
  maple_device_t *dev = maple_enum_type( iPad, MAPLE_FUNC_CONTROLLER);
  cont_state_t *st = dev ? (cont_state_t*)maple_dev_status(dev) : NULL;
  if( st==NULL) return false;
  static const struct { unsigned dc, sam; } map[] = {
    { CONT_A, SAM_A }, { CONT_B, SAM_B }, { CONT_X, SAM_X }, { CONT_Y, SAM_Y }, { CONT_START, SAM_START },
    { CONT_DPAD_UP, SAM_UP }, { CONT_DPAD_DOWN, SAM_DOWN }, { CONT_DPAD_LEFT, SAM_LEFT }, { CONT_DPAD_RIGHT, SAM_RIGHT } };
  for( unsigned i=0; i<sizeof(map)/sizeof(map[0]); i++) if( st->buttons & map[i].dc) pad.buttons |= map[i].sam;
  pad.x = Dead(st->joyx);  pad.y = Dead(st->joyy);
  pad.l = st->ltrig/255.0f;  pad.r = st->rtrig/255.0f;
  if( pad.l>0.33f) pad.buttons |= SAM_L;
  if( pad.r>0.33f) pad.buttons |= SAM_R;
  return true;
}

#else

int Sam_PadCount(void) { return 4; }

bool Sam_ReadPad( SamPad &pad, int iPad)
{
  memset( &pad, 0, sizeof(pad));
  Script( pad, Scripted(iPad));
  return true;
}
#endif


// ---------------------------------------------------------------------- CInput

BOOL CInput::PlatformInit(void) { return TRUE; }
CInput::~CInput() {}

BOOL CInput::PlatformSetKeyNames(void)
{
  // names matter in the control settings only
  static const struct { INDEX iKey; const char *str; } keys[] = {
    { KID_NONE, "None" }, { KID_MOUSE1, "Mouse Button 1" }, { KID_MOUSE2, "Mouse Button 2" },
    { KID_ENTER, "Enter" }, { KID_ESCAPE, "Escape" }, { KID_SPACE, "Space" } };
  for( INDEX i=0; i<ARRAYCOUNT(keys); i++) {
    inp_strButtonNames[keys[i].iKey] = inp_strButtonNamesTra[keys[i].iKey] = keys[i].str;
  }
  return TRUE;
}

LONG CInput::PlatformGetJoystickCount(void) { return 4; }

BOOL CInput::CheckJoystick( INDEX iJoy)
{
  for( INDEX iAxis=0; iAxis<MAX_AXES_PER_JOYSTICK; iAxis++) {
    ControlAxisInfo &cai = inp_caiAllAxisInfo[FIRST_JOYAXIS+iJoy*MAX_AXES_PER_JOYSTICK+iAxis];
    cai.cai_slMin = -32768;  cai.cai_slMax = 32767;
    cai.cai_bExisting = iAxis<4;       // stick, triggers
  }
  inp_abJoystickHasPOV[iJoy] = TRUE;
  return TRUE;
}

void CInput::EnableInput( HWND hwnd)       { inp_bInputEnabled = TRUE;  inp_bPollJoysticks = TRUE; }
void CInput::DisableInput(void)            { inp_bInputEnabled = FALSE; }
void CInput::ClearRelativeMouseMotion(void) {}

void CInput::GetInput( BOOL bPreScan)
{
  if( !inp_bInputEnabled) return;
  if( !bPreScan) memset( inp_ubButtonsBuffer, 0, sizeof(inp_ubButtonsBuffer));
  for( INDEX i=0; i<FIRST_JOYAXIS; i++) inp_caiAllAxisInfo[i].cai_fReading = 0;
  inp_bLastPrescan = bPreScan;
  for( INDEX iJoy=0; iJoy<4; iJoy++) ScanJoystick( iJoy, bPreScan);
}

BOOL CInput::ScanJoystick( INDEX iJoy, BOOL bPreScan)
{
  SamPad pad;
  ControlAxisInfo *acai = &inp_caiAllAxisInfo[FIRST_JOYAXIS+iJoy*MAX_AXES_PER_JOYSTICK];
  if( !Sam_ReadPad( pad, iJoy)) {
    for( INDEX i=0; i<4; i++) acai[i].cai_fReading = 0;
    return FALSE;
  }
  // This runs for each picture and for each tick, all of them add up: so many
  // degrees since the last time. Slow near the middle, to aim.
  static CTimerValue atvLast[4] = { (__int64)0, (__int64)0, (__int64)0, (__int64)0 };
  CTimerValue &tvLast = atvLast[iJoy];
  const CTimerValue tvNow = _pTimer->GetHighPrecisionTimer();
  FLOAT fPassed = (tvNow-tvLast).GetSeconds();
  if( fPassed>0.1f) fPassed = 0.1f;
  tvLast = tvNow;
  Arrange( pad, iJoy, fPassed);
  const FLOAT fSpeed = samControls.pad[iJoy].speed*0.2f;
  acai[0].cai_fReading = pad.x*(0.35f+0.65f*pad.x*pad.x)*220*fPassed*fSpeed;
  acai[1].cai_fReading = pad.y*(0.35f+0.65f*pad.y*pad.y)*110*fPassed*fSpeed*(samControls.pad[iJoy].invert ? 1 : -1);
  acai[2].cai_fReading = pad.l;
  acai[3].cai_fReading = pad.r;
  if( bPreScan) return TRUE;
  // buttons 0..4: A, B, X, Y, Start;  5, 6: triggers;  32..35: d-pad (N, E, S, W)
  static const struct { INDEX iButton; unsigned ulMask; } map[] = {
    { 0, SAM_A }, { 1, SAM_B }, { 2, SAM_X }, { 3, SAM_Y }, { 4, SAM_START }, { 5, SAM_L }, { 6, SAM_R },
    { 32, SAM_UP }, { 33, SAM_RIGHT }, { 34, SAM_DOWN }, { 35, SAM_LEFT } };
  for( INDEX i=0; i<ARRAYCOUNT(map); i++) {
    if( pad.buttons & map[i].ulMask) inp_ubButtonsBuffer[FIRST_JOYBUTTON+iJoy*MAX_BUTTONS_PER_JOYSTICK+map[i].iButton] = 0xFF;
  }
  return TRUE;
}
