// lib/joystick.h on top of port_ReadJoy(): one stick, two analogue triggers
// (Z and R axis), a hat and ten buttons.
#include <cstring>
#include <initializer_list>

#include "joystick.h"
#include "port.h"

static PortJoy Joy;

bool joy_Init() {
  port_ReadJoy(&Joy);
  return true;
}
void joy_Close() {}
void ddio_InternalJoyFrame() { port_ReadJoy(&Joy); }
bool joy_IsValid(tJoystick joy) { return joy == 0; } // may be plugged in later

void joy_GetJoyInfo(tJoystick, tJoyInfo *info) {
  memset(info, 0, sizeof(*info));
  strcpy(info->name, "Dreamcast Controller");
  info->axes_mask = JOYFLAG_XVALID | JOYFLAG_YVALID | JOYFLAG_ZVALID | JOYFLAG_RVALID | JOYFLAG_POVVALID;
  info->num_btns = 10;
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
