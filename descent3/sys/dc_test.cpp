// Automatic runs for scripts/test-descent3.sh: a file test.txt on the disc,
// which only test discs have, plays the controller and the keyboard.
//   args <word> ...       command line of the game, first line
//   game                  wait until a level is running
//   <seconds> <command>   after so many seconds more:
//     key <name|hex> <0|1>    tap <name|hex>    mouse <dx> <dy>    btn <n> <0|1>
//     joy <x> <y> <left> <right> <buttons hex> <pov hex>
//     shot <name>             asks the test script for a picture
//     profile                 start to count where the time goes, print it at the end
//     bitmaps                 list what the pictures take
//     quit
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <kos.h>
#include <SDL3/SDL.h>

#include "bitmap.h"
#include "game.h"
#include "descent.h"
#include "joystick.h"
#include "port.h"

extern void input_Push(const SDL_Event &e);

namespace {
char *Text, *Line;
int64_t Due;
bool WaitGame, JoyOn;
PortJoy Joy;
struct { uint32_t key; int64_t at; } Held;

// A thread that wakes up all the time and looks where the game is.
constexpr int kSamples = 8192;
kthread_t *Watched;
uint32_t (*Samples)[2];
int NumSamples;
void *Watch(void *) {
  while (NumSamples < kSamples) {
    thd_sleep(5);
    Samples[NumSamples][0] = Watched->context.pc;
    Samples[NumSamples][1] = Watched->context.pr;
    NumSamples++;
  }
  return nullptr;
}
void PrintProfile() {
  for (int i = 0; i < NumSamples; i++)
    printf("[PC] %lx %lx\n", (unsigned long)Samples[i][0], (unsigned long)Samples[i][1]);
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
  } else if (sscanf(c, "shot %39s", a) == 1) {
    printf("[SHOT] %s\n", a);
  } else if (!strncmp(c, "profile", 7)) {
    Watched = thd_get_current();
    Samples = (uint32_t(*)[2])malloc(kSamples * 8);
    if (kthread_t *t = Samples ? thd_create(true, Watch, nullptr) : nullptr)
      thd_set_prio(t, 1);
  } else if (!strncmp(c, "bitmaps", 7)) {
    for (int i = 0; i < MAX_BITMAPS; i++)
      if (const bms_bitmap &b = GameBitmaps[i]; b.used)
        printf("[BM] %d %dx%d %s%s%s %s\n", i, b.width, b.height, b.data16 ? ((uint32_t)b.data16 >> 24 == 0xa4 ? "video" : "main") : "-",
               b.pack ? " pack" : "", b.flags & BF_MIPMAPPED ? " mip" : "", b.name);
  } else if (!strncmp(c, "quit", 4)) {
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
  if (!Line)
    return;
  const int64_t now = port_TimeUS();
  if (Held.key && now > Held.at)
    Key(Held.key, false), Held.key = 0;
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

bool test_ReadJoy(PortJoy *j) {
  if (JoyOn)
    *j = Joy;
  return JoyOn;
}
