// Host build: virtual clock and input from a script, so that runs repeat
// exactly. D3_SCRIPT names a file with lines "<frame> <command> ...":
//   key <name|hex> <0|1>   tap <name|hex>   mouse <dx> <dy>   btn <n> <0|1>
//   joy <x> <y> <left> <right> <buttons hex> <pov hex>
//   shot <file.ppm>   quit
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#include <SDL3/SDL.h>

#include "joystick.h"
#include "port.h"

void host_SavePicture(const char *name);

static int64_t Now;
static PortJoy Joy;
static std::deque<SDL_Event> Events;
struct Cmd { int frame; std::string text; };
static std::vector<Cmd> Cmds;
static size_t NextCmd;

const char *port_SaveError() { return ""; }
const char *port_GameDir() { const char *d = getenv("D3_DATA"); return d ? d : "/tmp"; }
int64_t port_TimeUS() { return Now += 20; }
void port_SleepMS(int ms) { Now += ms * 1000; }
void port_ReadJoy(PortJoy *j) { *j = Joy; }

static std::string StartDir;
void port_Init() {
  StartDir = std::filesystem::current_path().string() + "/";
  std::filesystem::create_directories(PORT_WRITE_DIR);
  Joy.pov = JOYPOV_CENTER;
  if (const char *f = getenv("D3_SCRIPT")) {
    std::ifstream in(f);
    std::string line;
    while (std::getline(in, line)) {
      int frame, n = 0;
      if (sscanf(line.c_str(), "%d %n", &frame, &n) == 1 && n)
        Cmds.push_back({frame, line.substr(n)});
    }
  }
}
void port_Exit() {
  fflush(nullptr);
  _exit(0);
}

static uint32_t KeyCode(const std::string &s) {
  static const struct { const char *n; uint32_t k; } names[] = {
      {"enter", SDLK_RETURN}, {"esc", SDLK_ESCAPE}, {"space", SDLK_SPACE}, {"tab", SDLK_TAB}, {"up", SDLK_UP},
      {"down", SDLK_DOWN},    {"left", SDLK_LEFT},  {"right", SDLK_RIGHT}, {"f1", SDLK_F1},   {"ctrl", SDLK_LCTRL},
      {"shift", SDLK_LSHIFT}};
  for (auto &e : names)
    if (s == e.n) return e.k;
  if (s.size() == 1) return (uint8_t)s[0];
  return strtoul(s.c_str(), nullptr, 16);
}

static void Key(uint32_t k, bool down) {
  SDL_Event e{};
  e.key = {down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP, k, 0, down, false};
  Events.push_back(e);
}

bool SDL_PollEvent(SDL_Event *e) {
  if (Events.empty()) return false;
  *e = Events.front();
  Events.pop_front();
  return true;
}

// The rasteriser is slow; only frames that end up in a picture are drawn.
bool host_FrameWanted(int frame) {
  static const bool all = getenv("D3_DRAWALL") != nullptr;
  if (all) return true;
  for (size_t i = NextCmd; i < Cmds.size() && Cmds[i].frame <= frame; i++)
    if (Cmds[i].text.compare(0, 4, "shot") == 0) return true;
  return false;
}

void host_FrameDone(int frame) {
  Now += 33333;
  static std::vector<std::pair<int, uint32_t>> release;
  for (auto &r : release)
    if (r.first == frame) Key(r.second, false);
  while (NextCmd < Cmds.size() && Cmds[NextCmd].frame <= frame) {
    std::istringstream in(Cmds[NextCmd++].text);
    std::string c, a;
    in >> c;
    if (c == "key") {
      int d;
      in >> a >> d;
      Key(KeyCode(a), d);
    } else if (c == "tap") {
      in >> a;
      Key(KeyCode(a), true);
      release.push_back({frame + 3, KeyCode(a)});
    } else if (c == "mouse") {
      SDL_Event e{};
      e.motion.type = SDL_EVENT_MOUSE_MOTION;
      in >> e.motion.xrel >> e.motion.yrel;
      Events.push_back(e);
    } else if (c == "btn") {
      int n, d;
      in >> n >> d;
      SDL_Event e{};
      e.button = {d ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP, (uint8_t)n, d != 0};
      Events.push_back(e);
    } else if (c == "joy") {
      Joy.present = true;
      in >> Joy.x >> Joy.y >> Joy.left >> Joy.right >> std::hex >> Joy.buttons >> Joy.pov;
    } else if (c == "shot") {
      in >> a;
      host_SavePicture((StartDir + a).c_str());
      fprintf(stderr, "frame %d: %s\n", frame, a.c_str());
    } else if (c == "quit") {
      port_Exit();
    }
  }
}

int port_FreeMemory() { return 64 << 20; }
