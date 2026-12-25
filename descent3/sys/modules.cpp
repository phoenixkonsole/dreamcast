// module/module.cpp for scripts that are linked into the program.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

#include "log.h"
#include "module.h"
#include "pstypes.h"

#define SCRIPTS(X) X(aigame) X(aigame2) X(aigame3) X(aigame4) X(clutter) X(generic) X(level1)
#define FUNCS(X, m)                                                                                                    \
  X(m, InitializeDLL) X(m, ShutdownDLL) X(m, GetGOScriptID) X(m, GetTriggerScriptID) X(m, GetCOScriptList)             \
  X(m, CreateInstance) X(m, DestroyInstance) X(m, CallInstanceEvent) X(m, SaveRestoreState)

#define DECL(m, f) extern "C" void m##_##f() __attribute__((weak));
#define DECLM(m) FUNCS(DECL, m)
SCRIPTS(DECLM)

// What a network game needs: the rules and the connection screen.
#define FUNCS_anarchy(X, m) X(m, DLLGetGameInfo) X(m, DLLGameInit) X(m, DLLGameCall) X(m, DLLGameClose)
#define FUNCS_lanclient(X, m) X(m, DLLMultiInit) X(m, DLLMultiCall) X(m, DLLMultiClose)
FUNCS_anarchy(DECL, anarchy)
FUNCS_lanclient(DECL, lanclient)

struct Export { const char *name; void (*fn)(); };
struct Builtin { const char *name; Export exports[9]; };
#define ENTRY(m, f) {#f, m##_##f},
#define MODULE(m) {#m, {FUNCS(ENTRY, m)}},
static const Builtin Builtins[] = {SCRIPTS(MODULE){"anarchy", {FUNCS_anarchy(ENTRY, anarchy)}},
                                   {"direct tcp~ip", {FUNCS_lanclient(ENTRY, lanclient)}}};

std::filesystem::path mod_GetRealModuleName(const std::filesystem::path &name) { return name; }

static const Builtin *Find(const std::filesystem::path &file) {
  std::string n = file.stem().string();
  std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return std::tolower(c); });
  for (const Builtin &b : Builtins)
    if (n == b.name)
      return &b;
  return nullptr;
}

bool mod_IsBuiltin(const std::filesystem::path &name) { return Find(name) != nullptr; }

bool mod_LoadModule(module_t *handle, const std::filesystem::path &name, int) {
  handle->handle = const_cast<Builtin *>(Find(name));
  if (!handle->handle)
    LOG_WARNING << "no built-in script module " << name;
  return handle->handle != nullptr;
}

bool mod_FreeModule(module_t *handle) {
  if (!handle || !handle->handle)
    return false;
  handle->handle = nullptr;
  return true;
}

MODPROCADDRESS mod_GetSymbol(module_t *handle, const char *sym, uint8_t) {
  if (!handle || !handle->handle)
    return nullptr;
  for (const Export &e : static_cast<const Builtin *>(handle->handle)->exports)
    if (e.name && !strcmp(e.name, sym))
      return (void *)e.fn;
  return nullptr;
}

int mod_GetLastError() { return MODERR_NOERROR; }
