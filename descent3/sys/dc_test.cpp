// Automatic runs for scripts/test-descent3.sh: a file test.txt on the disc,
// which only test discs have, plays the controller and the keyboard.
//   args <word> ...       command line of the game, first line
//   game                  wait until a level is running
//   <seconds> <command>   after so many seconds more:
//     key <name|hex> <0|1>    tap <name|hex>    mouse <dx> <dy>    btn <n> <0|1>
//     joy <x> <y> <left> <right> <buttons hex> <pov hex>
//     type <letters>          one after the other, for cheats
//     warp <n>                into room n, or -1: outside, in front of a building
//     tour <seconds>          every room for so long
//     win                     the level is done
//     shot <name>             asks the test script for a picture
//     profile                 start to count where the time goes, print it at the end
//     bitmaps                 list what the pictures take
//     frame                   list what the next picture is made of
//     input                   list what keyboard, mouse and pad send from now on
//     sound <file> <0|1>      nothing but this effect, looped or not
//     music <file>            nothing but this music
//     quit
#include <malloc.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <kos.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <SDL3/SDL.h>

#include "bitmap.h"
#include "game.h"
#include "descent.h"
#include "gamesequence.h"
#include "joystick.h"
#include "object.h"
#include "player.h"
#include "port.h"
#include "room.h"
#include "d3music.h"
#include "hlsoundlib.h"
#include "snd_hw.h"
#include "ssl_lib.h"
#include "streamaudio.h"
#include "terrain.h"

extern void input_Push(const SDL_Event &e);

extern "C" char etext;

int test_ListFrame;
bool test_Input;
void test_ShowEvent(const SDL_Event &e) {
  if (e.type == SDL_EVENT_MOUSE_MOTION)
    printf("[IN] mouse %d %d\n", (int)e.motion.xrel, (int)e.motion.yrel);
  else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
    printf("[IN] button %d %d\n", e.button.button, e.button.down);
  else
    printf("[IN] key %x %d\n", (unsigned)e.key.key, e.key.down);
}

namespace {
char *Text, *Line;
int64_t Due;
bool WaitGame, JoyOn;
PortJoy Joy;
struct { uint32_t key; int64_t at; } Held;

int Tour = -1;
float TourTime;
int64_t TourNext;

bool Warp(int n) {
  object *o = &Objects[Players[Player_num].objnum];
  vector pos;
  matrix orient = o->orient;
  if (n >= 0) {
    if (n > Highest_room_index || !Rooms[n].used || Rooms[n].flags & RF_EXTERNAL)
      return false;
    ComputeRoomCenter(&pos, &Rooms[n]);
  } else {
    int r = 0;
    while (r <= Highest_room_index && !(Rooms[r].used && Rooms[r].flags & RF_EXTERNAL))
      r++;
    if (r > Highest_room_index)
      return false;
    ComputeRoomCenter(&pos, &Rooms[r]);
    const vector mid = pos;
    pos.x() += 250;
    pos.z() += 250;
    pos.y() = GetTerrainGroundPoint(&pos) + 90;
    vector dir = mid - pos;
    vm_VectorToMatrix(&orient, &dir, nullptr, nullptr);
    n = GetTerrainRoomFromPos(&pos);
  }
  ObjSetPos(o, &pos, n, &orient, true);
  o->mtype.phys_info.velocity = vector{};
  printf("[TEST] room %d at %d %d %d\n", n, (int)pos.x(), (int)pos.y(), (int)pos.z());
  return true;
}

// A thread that wakes up all the time and looks where the game is.
constexpr int kSamples = 4096, kDepth = 6;
kthread_t *Watched;
uint32_t (*Samples)[kDepth];
int NumSamples;
volatile bool Watching;

void *Watch(void *) {
  while (Watching && NumSamples < kSamples) {
    thd_sleep(5);
    uint32_t *s = Samples[NumSamples];
    s[0] = Watched->context.pc;
    s[1] = Watched->context.pr;
    // what looks like return addresses on the stack
    const uint32_t *stack = (const uint32_t *)Watched->context.r[15];
    int n = 2;
    for (int i = 0; i < 200 && n < kDepth; i++)
      if (stack[i] >= 0x8c010000 && stack[i] < (uint32_t)&etext && !(stack[i] & 1))
        s[n++] = stack[i];
    NumSamples++;
  }
  return nullptr;
}
void PrintProfile() {
  for (int i = 0; i < NumSamples; i++)
    printf("[PC] %x %x %x %x %x %x\n", Samples[i][0], Samples[i][1], Samples[i][2], Samples[i][3], Samples[i][4],
           Samples[i][5]);
}

uint32_t KeyCode(const char *s) {
  static const struct { const char *n; uint32_t k; } names[] = {
      {"enter", SDLK_RETURN}, {"esc", SDLK_ESCAPE}, {"space", SDLK_SPACE}, {"tab", SDLK_TAB},   {"up", SDLK_UP},
      {"down", SDLK_DOWN},    {"left", SDLK_LEFT},  {"right", SDLK_RIGHT}, {"f1", SDLK_F1},     {"ctrl", SDLK_LCTRL},
      {"shift", SDLK_LSHIFT}};
  for (auto &e : names)
    if (!strcmp(s, e.n))
      return e.k;
  return s[1] ? strtoul(s, nullptr, 16) : (uint8_t)s[0];
}
void Key(uint32_t k, bool down) {
  SDL_Event e{};
  e.key = {down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP, k, 0, down, false};
  input_Push(e);
}

cont_state_t Pad;
int PadY;
bool PadOn;
int64_t PadUp;

void Do(const char *c) {
  char a[40] = "";
  int x = 0, y = 0;
  SDL_Event e{};
  if (sscanf(c, "key %39s %d", a, &x) == 2) {
    Key(KeyCode(a), x);
  } else if (sscanf(c, "tap %39s", a) == 1) {
    Key(KeyCode(a), true);
    Held = {KeyCode(a), port_TimeUS() + 100000};
  } else if (sscanf(c, "mouse %d %d", &x, &y) == 2) {
    e.motion = {SDL_EVENT_MOUSE_MOTION, (float)x, (float)y};
    input_Push(e);
  } else if (sscanf(c, "btn %d %d", &x, &y) == 2) {
    e.button = {y ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP, (uint8_t)x, y != 0};
    input_Push(e);
  } else if (sscanf(c, "joy %d %d %d %d %x %x", &Joy.x, &Joy.y, &Joy.left, &Joy.right, &Joy.buttons, &Joy.pov) == 6) {
    JoyOn = Joy.present = true;
  } else if (sscanf(c, "pad %x %d %d", &x, &y, &PadY) >= 1) { // the controller itself: CONT_ bits (0 releases), stick
    Pad = cont_state_t{}; // e.g. "pad 4" is A, 2 B, 8 Start, 10 up, 20 down, 40 left, 80 right, 200 Y, 400 X
    Pad.buttons = x, Pad.joyx = y, Pad.joyy = PadY;
    PadOn = true, PadUp = 0;
  } else if (!strncmp(c, "ports", 5)) { // which controller is read
    maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    printf("[PAD] port %d buttons %x\n", d ? d->port : -1, (unsigned)(d ? ((cont_state_t *)maple_dev_status(d))->buttons : 0));
  } else if (sscanf(c, "press %x", &x) == 1) {
    Pad = cont_state_t{};
    Pad.buttons = x;
    PadOn = true, PadUp = port_TimeUS() + 150000;
  } else if (sscanf(c, "type %39s", a) == 1) {
    for (const char *k = a; *k; k++)
      Key(*k, true), Key(*k, false);
  } else if (sscanf(c, "warp %d", &x) == 1) {
    Warp(x);
  } else if (sscanf(c, "meet %d", &x) == 1) { // in a network game: put player x in front of me
    object *o = &Objects[Players[Player_num].objnum], *it = &Objects[Players[x].objnum];
    vector pos = it->pos - o->orient.fvec * 25.0f;
    ObjSetPos(o, &pos, it->roomnum, nullptr, true);
    o->mtype.phys_info.velocity = vector{};
  } else if (sscanf(c, "tour %f", &TourTime) == 1) {
    Tour = 0;
  } else if (sscanf(c, "shot %39s", a) == 1) {
    printf("[SHOT] %s\n", a);
  } else if (!strncmp(c, "profile", 7)) {
    Watched = thd_get_current();
    Samples = (uint32_t(*)[kDepth])calloc(kSamples, sizeof(*Samples));
    Watching = true;
    if (kthread_t *t = Samples ? thd_create(true, Watch, nullptr) : nullptr)
      thd_set_prio(t, 1);
  } else if (sscanf(c, "heap %39s", a) == 1) {
    printf("[HEAP] %s: %u KB\n", a, (unsigned)mallinfo().uordblks >> 10);
  } else if (!strncmp(c, "input", 5)) {
    test_Input = true;
  } else if (sscanf(c, "sound %39s %d", a, &x) == 2) {
    D3MusicStop();
    Sound_system.StopAllSounds();
    shw_Stop(31);
    for (int i = 0; i < MAX_SOUND_FILES; i++)
      if (SoundFiles[i].used && !stricmp(SoundFiles[i].name, a))
        printf("[SOUND] %s %d\n", a, shw_Play(31, i, x, 0, 0, .5f, .5f));
  } else if (sscanf(c, "music %39s", a) == 1) {
    static AudioStream *stream;
    D3MusicStop();
    Sound_system.StopAllSounds();
    shw_Stop(31);
    delete stream;
    stream = new AudioStream;
    printf("[MUSIC] %s %d\n", a, stream->Open(a) && stream->Play());
  } else if (!strncmp(c, "win", 3)) {
    SetGameState(GAMESTATE_LVLEND);
  } else if (!strncmp(c, "frame", 5)) {
    test_ListFrame = 2;
  } else if (!strncmp(c, "bitmaps", 7)) {
    for (int i = 0; i < MAX_BITMAPS; i++)
      if (const bms_bitmap &b = GameBitmaps[i]; b.used)
        printf("[BM] %d %dx%d %s%s%s %s\n", i, b.width, b.height, b.data16 ? ((uint32_t)b.data16 >> 24 == 0xa4 ? "video" : "main") : "-",
               b.pack ? " pack" : "", b.flags & BF_MIPMAPPED ? " mip" : "", b.name);
  } else if (!strncmp(c, "quit", 4)) {
    Watching = false;
    PrintProfile();
    printf("[QUIT]\n");
    Line = nullptr;
  }
}
} // namespace

// The arguments for the game; argv has room for `max`.
int test_Start(char **argv, int max) {
  int n = 0;
  FILE *f = fopen("/cd/test.txt", "rb");
  if (!f)
    return 0;
  Text = (char *)calloc(1, 4096);
  fread(Text, 1, 4095, f);
  fclose(f);
  Line = Text;
  if (!strncmp(Line, "args", 4)) {
    char *end = strchr(Line, '\n');
    *end = 0;
    for (char *w = strtok(Line, " "); w && n < max; w = strtok(nullptr, " "))
      argv[n++] = w;
    Line = end + 1;
  }
  return n;
}

void test_Frame() {
  if (test_ListFrame)
    test_ListFrame--;
  if (!Line)
    return;
  const int64_t now = port_TimeUS();
  if (Held.key && now > Held.at)
    Key(Held.key, false), Held.key = 0;
  if (Tour >= 0 && now > TourNext) {
    TourNext = now + int64_t(TourTime * 1000000);
    while (Tour <= Highest_room_index && !Warp(Tour))
      Tour++;
    if (++Tour > Highest_room_index) {
      Tour = -1;
      printf("[TEST] end of the tour\n");
    }
  }
  if (!Due)
    Due = now;
  while (Line && *Line) {
    char *end = strchr(Line, '\n');
    if (!end)
      break;
    *end = 0;
    if (!strcmp(Line, "game")) {
      if (GetFunctionMode() != GAME_MODE || GetScreenMode() != SM_GAME) {
        *end = '\n';
        return;
      }
      printf("[TEST] level is running after %d s\n", (int)(now / 1000000));
      Due = now;
    } else {
      char *c = nullptr;
      const int64_t at = Due + (int64_t)(strtof(Line, &c) * 1000000);
      if (at > now) {
        *end = '\n';
        return;
      }
      Due = at;
      while (*c == ' ')
        c++;
      Do(c);
      if (!Line)
        return;
    }
    Line = end + 1;
  }
}

const cont_state_t *test_Pad() {
  if (PadUp && port_TimeUS() > PadUp)
    Pad = cont_state_t{}, PadUp = 0;
  return PadOn ? &Pad : nullptr;
}

bool test_ReadJoy(PortJoy *j) {
  if (JoyOn)
    *j = Joy;
  return JoyOn;
}
