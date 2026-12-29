// Threads run to their end at once: only looking up host names uses them.
#pragma once
struct SDL_Thread;
typedef int (*SDL_ThreadFunction)(void *);
static inline SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *, void *data) {
  fn(data);
  return nullptr;
}
static inline void SDL_WaitThread(SDL_Thread *, int *) {}
