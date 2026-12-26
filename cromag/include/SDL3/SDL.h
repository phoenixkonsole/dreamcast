/* The part of SDL 3 that Cro-Mag Rally uses, done by sys/sdl.c. MIT licence. */
#pragma once
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SDL_snprintf snprintf
#define SDL_vsnprintf vsnprintf
#define SDL_sscanf sscanf
#define SDL_memset memset
#define SDL_memcpy memcpy
#define SDL_memmove memmove
#define SDL_memcmp memcmp
#define SDL_strlen strlen
#define SDL_strnlen strnlen
#define SDL_strchr strchr
#define SDL_strncmp strncmp
#define SDL_atof(s) strtof(s, NULL)
#define SDL_abs abs
#define SDL_sqrtf sqrtf
#define SDL_atan2f atan2f
#define SDL_min(a, b) ((a) < (b) ? (a) : (b))
#define SDL_max(a, b) ((a) > (b) ? (a) : (b))
#define SDL_malloc malloc
#define SDL_calloc calloc
#define SDL_realloc realloc
#define SDL_free free
#define SDL_Log(...) (printf("CM " __VA_ARGS__), printf("\n"))
#define SDL_LogError(c, ...) SDL_Log(__VA_ARGS__)
#define SDL_ShowSimpleMessageBox(f, t, m, w) dc_message(m)
void dc_message(const char *);

typedef struct SDL_Window SDL_Window; typedef void *SDL_GLContext; typedef struct SDL_Cursor SDL_Cursor; typedef struct SDL_Gamepad SDL_Gamepad;
typedef uint32_t SDL_DisplayID, SDL_JoystickID; typedef int64_t SDL_Time; typedef int SDL_Scancode; typedef struct { int x, y, w, h; } SDL_Rect;
typedef struct { int year, month, day, hour, minute, second, nanosecond, day_of_week, utc_offset; } SDL_DateTime;
typedef struct { const char *language, *country; } SDL_Locale;
#include "SDL_scancode.h"
#include "SDL_gamepad.h"
enum { SDL_EVENT_QUIT = 1, SDL_EVENT_WINDOW_CLOSE_REQUESTED, SDL_EVENT_WINDOW_RESIZED, SDL_EVENT_TEXT_INPUT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_WHEEL,
       SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMOVED, SDL_EVENT_GAMEPAD_REMAPPED, SDL_EVENT_KEY_DOWN, SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP };
typedef struct { int type; struct { SDL_JoystickID which; } gdevice; struct { const char *text; } text; struct { int x, y; } wheel; } SDL_Event;
#define SDL_PumpEvents() ((void)0)
bool SDL_PollEvent(SDL_Event *);
const bool *SDL_GetKeyboardState(int *);
enum { SDL_BUTTON_LEFT = 1, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT, SDL_BUTTON_X1, SDL_BUTTON_X2 };
#define SDL_BUTTON_MASK(x) (1u << ((x) - 1))
static inline uint32_t SDL_GetMouseState(float *x, float *y) { if (x) *x = -1; if (y) *y = -1; return 0; }
#define SDL_GetScancodeName(s) "?"
#define SDL_GetScancodeFromKey(k, m) SDL_SCANCODE_COUNT
#define SDLK_Q 'q'
#define SDL_SYSTEM_CURSOR_DEFAULT 0
#define SDL_SYSTEM_CURSOR_POINTER 1
#define SDL_CreateSystemCursor(c) ((SDL_Cursor *)NULL)
#define SDL_DestroyCursor(c) ((void)(c))
#define SDL_GetCursor() ((SDL_Cursor *)NULL)
#define SDL_SetCursor(c) ((void)(c))
#define SDL_HideCursor() ((void)0)
#define SDL_ShowCursor() ((void)0)

#define SDL_GetDisplayUsableBounds(d, r) ((void)0)
#define SDL_GetDisplayForWindow(w) 1
#define SDL_SetWindowFullscreen(w, f) ((void)0)
#define SDL_SetWindowPosition(w, x, y) ((void)0)
#define SDL_SetWindowSize(a, w, h) ((void)0)
#define SDL_SyncWindow(w) ((void)0)
#define SDL_WINDOWPOS_CENTERED_DISPLAY(d) 0
static inline SDL_DisplayID *SDL_GetDisplays(int *n) { *n = 1; return NULL; }

#define SDL_GetError() "no error"
#define SDL_GL_CreateContext(w) ((SDL_GLContext)1)
#define SDL_GL_DestroyContext(c) ((void)0)
#define SDL_GL_MakeCurrent(w, c) true
#define SDL_GL_SetSwapInterval(i) ((void)0)
void SDL_GL_SwapWindow(SDL_Window *);
static inline void SDL_GetWindowSizeInPixels(SDL_Window *win, int *w, int *h) { (void)win; *w = 640; *h = 480; }
#define SDL_GetRevision() ""
#define SDL_GetCurrentVideoDriver() "PowerVR 2"
SDL_Locale **SDL_GetPreferredLocales(int *);
bool SDL_GetCurrentTime(SDL_Time *); bool SDL_TimeToDateTime(SDL_Time, SDL_DateTime *, bool);
