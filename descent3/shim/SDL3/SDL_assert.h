#pragma once
#include <cstdlib>
#define SDL_assert(x) do { if (!(x)) abort(); } while (0)
#define SDL_TriggerBreakpoint() abort()
