// lib/joystick.h on top of port_ReadJoy(): a stick, the triggers as one axis
// (Z) and a hat. A Dreamcast pad has too few buttons, so X held down gives the
// others a second meaning:
//   1 A   2 B   3 X alone   4 Y
//   8 X+A or C   9 X+B or Z   10 X+Y or D   11 X+up   12 X+down   13 X+left   14 X+right
#include <cstring>
#include <initializer_list>

#include "joystick.h"
#include "port.h"

static PortJoy Joy;

static void Read() {
  enum { A = 1, B = 2, X = 4, Y = 8, C = 16, Z = 32, D = 64, OTHER = 128 };
  static bool shift, used;
  static int tap;
  port_ReadJoy(&Joy);
  const unsigned b = Joy.buttons, x = b & X;
  auto out = [](int n) { return 1u << (n - 1); };
  unsigned r = 0;
  if (x && !shift)
    used = false;
  used |= (b & OTHER) != 0;
  if (x) {
    r |= (b & A ? out(8) : 0) | (b & B ? out(9) : 0) | (b & Y ? out(10) : 0);
    if (Joy.pov == JOYPOV_UP) r |= out(11);
    if (Joy.pov == JOYPOV_DOWN) r |= out(12);
    if (Joy.pov == JOYPOV_LEFT) r |= out(13);
    if (Joy.pov == JOYPOV_RIGHT) r |= out(14);
    Joy.pov = JOYPOV_CENTER;
    used |= r != 0;
  } else {
    r |= b & (A | B | Y);
    if (shift && !used)
      tap = 2; // reads for which the button counts as pressed
  }
  shift = x;
  if (tap > 0)
    r |= out(3), tap--;
  r |= (b & C ? out(8) : 0) | (b & Z ? out(9) : 0) | (b & D ? out(10) : 0);
  Joy.buttons = r;
}

bool joy_Init() {
  Read();
  return true;
}
void joy_Close() {}
void ddio_InternalJoyFrame() { Read(); }
bool joy_IsValid(tJoystick joy) { return joy == 0; } // may be plugged in later

void joy_GetJoyInfo(tJoystick, tJoyInfo *info) {
  memset(info, 0, sizeof(*info));
  strcpy(info->name, "Dreamcast Controller");
  info->axes_mask = JOYFLAG_XVALID | JOYFLAG_YVALID | JOYFLAG_ZVALID | JOYFLAG_RVALID | JOYFLAG_POVVALID;
  info->num_btns = 14;
  info->minx = info->miny = info->minz = info->minr = -32767;
  info->maxx = info->maxy = info->maxz = info->maxr = 32768;
}

void joy_GetPos(tJoystick joy, tJoyPos *pos) {
  memset(pos, 0, sizeof(*pos));
  for (auto &p : pos->pov)
    p = JOYPOV_CENTER;
  if (joy != 0 || !Joy.present)
    return;
  pos->x = Joy.x;
  pos->y = Joy.y;
  pos->z = Joy.right - Joy.left; // throttle: right trigger forward, left back
  pos->r = 0;
  pos->buttons = Joy.buttons;
  pos->pov[0] = Joy.pov;
}

void joy_GetRawPos(tJoystick joy, tJoyPos *pos) {
  joy_GetPos(joy, pos);
  for (int *a : {&pos->x, &pos->y, &pos->z, &pos->r, &pos->u, &pos->v})
    *a += 32767;
}
