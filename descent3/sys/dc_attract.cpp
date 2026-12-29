#include <cstdio>
#include <cstdlib>

#include <malloc.h>

#include "AIMain.h"
#include "BOA.h"
#include "args.h"
#include "attract.h"
#include "controls.h"
#include "descent.h"
#include "findintersection.h"
#include "game.h"
#include "gamecinematics.h"
#include "hud.h"
#include "object.h"
#include "player.h"
#include "port.h"
#include "room.h"
#include "terrain.h"

bool attract_On;

namespace {
constexpr int kOutside = -1;
// Rooms of the demo's level with enemies and something to look at.
constexpr int Scenes[] = {kOutside, 44, 80, 60, 85, 14, 49};
constexpr int kShown = 5;                        // scenes in one go
constexpr int64_t kIdle = 45000000, kScene = 12000000; // microseconds
constexpr float kSight = 230;

int64_t LastTouch, LastAsked, SceneEnd, FoeSince, StuckAt, LastMissile, LastTurn;
bool Leave;
int Next, Left, Foe;
vector StuckAtPos, LastView;

float Clamp(float v) { return v < -1 ? -1 : v > 1 ? 1 : v; }

bool Clear(object *o, vector *to, float rad) {
  fvi_query q{};
  fvi_info h;
  q.p0 = &o->pos, q.p1 = to, q.startroom = o->roomnum, q.rad = rad, q.thisobjnum = OBJNUM(o);
  return fvi_FindIntersection(&q, &h) == HIT_NONE;
}

bool Enemy(object *o, object *e) {
  return e->type == OBJ_ROBOT && e->ai_info && e->render_type == RT_POLYOBJ && !(e->flags & (OF_DYING | OF_DEAD)) &&
         !OBJECT_OUTSIDE(e) == !OBJECT_OUTSIDE(o) && AIObjEnemy(o, e);
}

// Upright into the room, the nearest enemy ahead.
bool Put(object *o, int room) {
  vector pos;
  if (room == kOutside) {
    int r = 0;
    while (r <= Highest_room_index && !(Rooms[r].used && Rooms[r].flags & RF_EXTERNAL))
      r++;
    if (r > Highest_room_index)
      return false;
    ComputeRoomCenter(&pos, &Rooms[r]);
    pos.x() += 250, pos.z() += 250;
    pos.y() = GetTerrainGroundPoint(&pos) + 90;
    room = GetTerrainRoomFromPos(&pos);
  } else if (room > Highest_room_index || !Rooms[room].used || Rooms[room].flags & RF_EXTERNAL) {
    return false;
  } else {
    pos = Rooms[room].path_pnt;
  }
  ObjSetPos(o, &pos, room, nullptr, true);
  float best = 1e9f;
  vector f = o->orient.fvec;
  for (int i = 0; i <= Highest_object_index; i++)
    if (object *e = &Objects[i]; Enemy(o, e))
      if (const float d = vm_VectorDistance(&pos, &e->pos) + (e->roomnum == room ? 0 : 200); d > 20 && d < best)
        best = d, f = e->pos - pos;
  vector up{};
  up.y() = 1;
  matrix m;
  vm_NormalizeVector(&f);
  vm_CrossProduct(&m.rvec, &up, &f);
  if (vm_NormalizeVector(&m.rvec) > .05f) {
    m.fvec = f;
    vm_CrossProduct(&m.uvec, &m.fvec, &m.rvec);
    ObjSetPos(o, &pos, room, &m, true);
  }
  o->mtype.phys_info.velocity = o->mtype.phys_info.rotvel = vector{};
  Foe = -1;
  LastTurn = 0;
  StuckAt = port_TimeUS();
  return true;
}

} // namespace

bool attract_Touched() {
  LastTouch = port_TimeUS();
  if (attract_On)
    Leave = true;
  return attract_On;
}

bool attract_Idle() {
  static const int arg = FindArg("-attract"); // seconds, for tests
  static const int64_t wait = arg ? atoi(GameArgs[arg + 1]) * 1000000LL : kIdle;
  const int64_t now = port_TimeUS();
  if (now - LastAsked > 1000000) // the menu is new, or was covered by another one
    LastTouch = now;
  LastAsked = now;
  return now - LastTouch > wait;
}

void attract_Start() {
  attract_On = true;
  Leave = false;
  Left = kShown;
  SceneEnd = 0;
  printf("[D3] demonstration, heap %d KB used\n", mallinfo().uordblks / 1024);
}

bool attract_Over() {
  // much later than planned: the ship was lost after all
  return attract_On && (Leave || (SceneEnd && port_TimeUS() > SceneEnd + 4000000));
}

void attract_End() {
  attract_On = false;
  LastTouch = port_TimeUS();
}

void attract_Fly(object *o, game_controls *c) {
  if (!attract_On)
    return;
  const int64_t now = port_TimeUS();
  *c = game_controls{};
  if (Leave || o->type != OBJ_PLAYER || Cinematic_inuse)
    return;
  if (now > SceneEnd) {
    if (!SceneEnd)
      AddPersistentHUDMessage(GR_RGB(255, 170, 60), HUD_MSG_PERSISTENT_CENTER, 60, HUD_MSG_PERSISTENT_INFINITE, 0, -1,
                              "DEMO - PRESS START");
    constexpr int n = sizeof(Scenes) / sizeof(*Scenes);
    bool put = false;
    for (int i = 0; i < n && Left > 0 && !put; i++)
      put = Put(o, Scenes[Next++ % n]);
    if (!put) {
      Leave = true;
      return;
    }
    Left--;
    SceneEnd = now + kScene;
  }
  // nobody wants to see it lose
  player *p = &Players[Player_num];
  if (o->shields < 45)
    o->shields = 90;
  if (p->energy < 30)
    p->energy = 100;
  if (uint16_t &missiles = p->weapon_ammo[p->weapon[PW_SECONDARY].index]; missiles < 2)
    missiles = 4;

  int foe = -1, near = -1;
  float best = kSight, nearest = 1e9f;
  for (int i = 0; i <= Highest_object_index; i++) {
    object *e = &Objects[i];
    if (!Enemy(o, e))
      continue;
    const float d = vm_VectorDistance(&o->pos, &e->pos);
    if (d < nearest)
      nearest = d, near = i;
    if (d < kSight + 30 && i == Foe && Clear(o, &e->pos, 0))
      best = 0, foe = i; // stays with the one it has
    else if (d < best && Clear(o, &e->pos, 0))
      best = d, foe = i;
  }
  if (foe != Foe)
    Foe = foe, FoeSince = now;
  if (foe >= 0 && now - FoeSince > kScene)
    foe = -1; // does not go down: on with the flight

  vector to = o->pos + o->orient.fvec * 50.0f;
  bool door = false;
  if (foe >= 0) {
    best = vm_VectorDistance(&o->pos, &Objects[foe].pos);
    to = Objects[foe].pos + Objects[foe].mtype.phys_info.velocity * (best / 450);
  } else if (near >= 0 && OBJECT_OUTSIDE(o)) {
    to = Objects[near].pos;
    to.y() += nearest > 300 ? 40 : 0;
  } else if (near >= 0) {
    const int r = o->roomnum, n = BOA_GetNextRoom(r, Objects[near].roomnum);
    if (n >= 0 && n <= Highest_room_index)
      for (int i = 0; i < Rooms[r].num_portals; i++)
        if (Rooms[r].portals[i].croom == n) {
          to = Rooms[r].portals[i].path_pnt;
          door = (Rooms[n].flags | Rooms[r].flags) & RF_DOOR;
          vector in = Rooms[n].path_pnt;
          if (vm_VectorDistance(&o->pos, &to) < 25 || Clear(o, &in, 4))
            to = in;
          break;
        }
  }
  vector d = to - o->pos;
  const float dist = vm_NormalizeVector(&d);
  const float right = vm_Dot3Product(d, o->orient.rvec), up = vm_Dot3Product(d, o->orient.uvec),
              ahead = vm_Dot3Product(d, o->orient.fvec);
  float yaw = ahead < 0 ? (right < 0 ? -1 : 1) : right * 5, pitch = ahead < 0 ? up : up * 5;
  if (const float t = (now - LastTurn) / 1e6f; t > 0 && t < .2f) { // less, the faster it turns already
    const vector turn = o->orient.fvec - LastView;
    yaw -= vm_Dot3Product(turn, o->orient.rvec) / t * .55f;
    pitch -= vm_Dot3Product(turn, o->orient.uvec) / t * .55f;
  }
  LastView = o->orient.fvec, LastTurn = now;
  c->heading_thrust = Clamp(yaw);
  c->pitch_thrust = -Clamp(pitch);

  bool fire = false;
  if (foe >= 0) {
    fire = ahead > .96f;
    if (ahead > .985f && best > 45 && now - LastMissile > 2500000) {
      c->fire_secondary_down_count = 1;
      c->fire_secondary_down_state = true;
      LastMissile = now;
    }
    c->forward_thrust = best > 100 && ahead > .8f ? .8f : best < 55 ? -.8f : 0;
    if (now / 600000 % 5 == 0)
      c->sideways_thrust = now / 3000000 & 1 ? -1 : 1;
  } else {
    c->forward_thrust = ahead > .9f ? (dist > 60 ? 1 : .75f) : ahead > .6f ? .3f : 0;
    fire = door && ahead > .97f && dist < 80; // opens it
  }
  if (fire) {
    c->fire_primary_down_state = true;
    c->fire_primary_down_count = 1;
    c->fire_primary_down_time = Frametime;
  }
  if (vm_VectorDistance(&o->pos, &StuckAtPos) > 12)
    StuckAtPos = o->pos, StuckAt = now;
  if (foe < 0 && now - StuckAt > 2500000) { // out of the corner
    c->forward_thrust = -1;
    (now / 700000 & 1 ? c->vertical_thrust : c->sideways_thrust) = 1;
    if (now - StuckAt > 3500000)
      StuckAt = now;
  }
}
