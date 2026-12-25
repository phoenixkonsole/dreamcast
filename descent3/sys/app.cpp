// The application object, main() and small system services of the port.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>

#include "appdatabase.h"
#include "application.h"
#include "args.h"
#include "chrono_timer.h"
#include "d3_version.h"
#include "ddio.h"
#include "dedicated_server.h"
#include "descent.h"
#include "init.h"
#include "linux/lnxapp.h"
#include "linux/lnxdatabase.h"
#include "log.h"
#include "pack.h"
#include "port.h"

std::filesystem::path orig_pwd;

bool oeLnxApplication::os_initialized = false;
bool oeLnxApplication::first_time = true;

oeLnxApplication::oeLnxApplication(unsigned flags) {
  m_Flags = flags;
  m_AppActive = true;
}
oeLnxApplication::oeLnxApplication(tLnxAppInfo *info) {
  m_Flags = info->flags;
  m_X = info->wnd_x, m_Y = info->wnd_y, m_W = info->wnd_w, m_H = info->wnd_h;
  m_AppActive = true;
}
oeLnxApplication::~oeLnxApplication() {}
void oeLnxApplication::init() {}
void oeLnxApplication::get_info(void *p) {
  auto *info = static_cast<tLnxAppInfo *>(p);
  info->flags = m_Flags;
  info->wnd_x = m_X, info->wnd_y = m_Y, info->wnd_w = m_W, info->wnd_h = m_H;
}
unsigned oeLnxApplication::defer() {
  D3::ChronoTimer::Pump();
  if (m_DeferFunc)
    m_DeferFunc(true);
  return m_DeferFunc != nullptr;
}
void oeLnxApplication::set_defer_handler(void (*func)(bool)) { m_DeferFunc = func; }
void oeLnxApplication::delay(float secs) { D3::ChronoTimer::SleepMS((int)(secs * 1000.0f)); }
int oeLnxApplication::flags() const { return m_Flags; }
void oeLnxApplication::set_sizepos(int x, int y, int w, int h) { m_X = x, m_Y = y, m_W = w, m_H = h; }
const char *oeLnxApplication::get_window_name() { return "Descent 3"; }
void oeLnxApplication::clear_window() {}
void oeLnxApplication::os_init() { os_initialized = true; }

class D3App final : public oeLnxApplication {
public:
  explicit D3App(unsigned flags) : oeLnxApplication(flags) { Descent = this; }
  void run() { Descent3(); }
};

class D3Database final : public oeLnxAppDatabase {
public:
  D3Database() {
    create_record("Descent3");
    write("local directory", "", 1);
    write("net directory", "", 1);
    Database = this;
  }
};

#ifdef __DREAMCAST__
#define main d3_main // on a thread with a stack that is big enough, see dc_main.cpp
#endif
int main(int argc, char *argv[]) {
  static char arg0[] = "descent3";
  static char *none[] = {arg0, nullptr};
  port_Init();
  GatherArgs(argc > 0 ? argv : none);
  orig_pwd = PORT_WRITE_DIR;
  InitLog(getenv("D3_DEBUG") ? plog::debug : plog::info, false, false);
  LOG_INFO.printf("Descent 3 v%d.%d.%d %s", D3_MAJORVER, D3_MINORVER, D3_BUILD, D3_GIT_HASH);
  pack_Open((std::string(port_GameDir()) + "/d3.pak").c_str());
  {
    D3App app(0);
    D3Database db;
    StartDedicatedServer();
    PreInitD3Systems();
    app.init();
    app.run();
  }
  port_Exit();
  return 0;
}

// ---------------------------------------------------------------- files

bool ddio_CreateLockFile(const std::filesystem::path &) { return true; }
bool ddio_DeleteLockFile(const std::filesystem::path &) { return true; }

static bool Match(const char *p, const char *s) {
  if (!*p)
    return !*s;
  // one atom: "\.", "[...]", "." or a plain character
  const char *next = p + 1;
  bool hit = false;
  if (*p == '\\') {
    hit = *s == p[1];
    next = p + 2;
  } else if (*p == '[') {
    for (next = p + 1; *next && *next != ']'; next++)
      hit |= *s == *next;
    next++;
  } else {
    hit = *s && (*p == '.' || *p == *s);
  }
  hit = hit && *s;
  if (*next == '*' || *next == '+') {
    if (*next == '*' && Match(next + 1, s))
      return true;
    if (!hit)
      return false;
    return Match(next + 1, s + 1) || Match(p, s + 1);
  }
  return hit && Match(next, s + 1);
}
bool d3_regex::matches(const char *s) const { return Match(expr, s); }

void ddio_DoForeachFile(const std::filesystem::path &dir, const d3_regex &regex,
                        const std::function<void(std::filesystem::path)> &func) {
  std::error_code ec;
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (regex.matches(name.c_str()))
      func(it->path());
  }
}

std::filesystem::path ddio_GetTmpFileName(const std::filesystem::path &dir, const char *prefix) {
  static unsigned n = 0;
  char name[40];
  snprintf(name, sizeof(name), "%s%05u.tmp", prefix, n++);
  return dir / name;
}
std::filesystem::path ddio_GetPrefPath(const char *, const char *) { return PORT_WRITE_DIR; }
std::filesystem::path ddio_GetBasePath() { return port_GameDir(); }
