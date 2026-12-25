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
// On the Dreamcast both are files on the disc (dc_overlay.cpp): 320 KB that
// only a network game has to give.
#ifdef __DREAMCAST__
void (**overlay_Load(const char *name, int functions))();
void overlay_Free(void (**fn)());
#define NAME(m, f) #f,
static const struct { const char *name, *file, *fn[5]; } Overlays[] = {
    {"anarchy", "anarchy.ovl", {FUNCS_anarchy(NAME, anarchy)}},
    {"direct tcp~ip", "lan.ovl", {FUNCS_lanclient(NAME, lanclient)}}};
#else
FUNCS_anarchy(DECL, anarchy)
FUNCS_lanclient(DECL, lanclient)
#endif

struct Export { const char *name; void (*fn)(); };
struct Builtin { const char *name; Export exports[9]; void (**overlay)(); };
#define ENTRY(m, f) {#f, m##_##f},
#define MODULE(m) {#m, {FUNCS(ENTRY, m)}},
static const Builtin Builtins[] = {
    SCRIPTS(MODULE)
#ifndef __DREAMCAST__
    {"anarchy", {FUNCS_anarchy(ENTRY, anarchy)}},
    {"direct tcp~ip", {FUNCS_lanclient(ENTRY, lanclient)}},
#endif
};

std::filesystem::path mod_GetRealModuleName(const std::filesystem::path &name) { return name; }

static std::string ModuleName(const std::filesystem::path &file) {
  std::string n = file.stem().string();
  std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return std::tolower(c); });
  return n;
}

static const Builtin *Find(const std::filesystem::path &file) {
  const std::string n = ModuleName(file);
  for (const Builtin &b : Builtins)
    if (n == b.name)
      return &b;
  return nullptr;
}

bool mod_IsBuiltin(const std::filesystem::path &name) { return Find(name) != nullptr; }

bool mod_LoadModule(module_t *handle, const std::filesystem::path &name, int) {
  handle->handle = const_cast<Builtin *>(Find(name));
#ifdef __DREAMCAST__
  for (const auto &o : Overlays)
    if (ModuleName(name) == o.name) {
      int n = 0;
      while (n < 5 && o.fn[n])
        n++;
      Builtin *b = new Builtin{o.name, {}};
      if (void (**fn)() = overlay_Load(o.file, n)) {
        for (int i = 0; i < n; i++)
          b->exports[i] = {o.fn[i], fn[i]};
        b->overlay = fn;
        handle->handle = b;
      } else
        delete b;
    }
#endif
  if (!handle->handle)
    LOG_WARNING << "no built-in script module " << name;
  return handle->handle != nullptr;
}

bool mod_FreeModule(module_t *handle) {
  if (!handle || !handle->handle)
    return false;
#ifdef __DREAMCAST__
  if (Builtin *b = static_cast<Builtin *>(handle->handle); b->overlay) {
    overlay_Free(b->overlay);
    delete b;
  }
#endif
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
