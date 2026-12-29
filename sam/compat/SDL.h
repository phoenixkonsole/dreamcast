// The few names of SDL 2 that the portable Serious Engine uses, so that it
// builds without SDL. Events and input come from sam/sys.
#ifndef SAM_COMPAT_SDL_H
#define SAM_COMPAT_SDL_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint16_t Uint16;
typedef int32_t Sint32;
typedef uint32_t Uint32;

typedef enum {
    SDL_FIRSTEVENT = 0,
    SDL_QUIT = 0x100,
    SDL_KEYDOWN = 0x300,
    SDL_KEYUP,
    SDL_TEXTINPUT = 0x303,
    SDL_MOUSEMOTION = 0x400,
    SDL_MOUSEBUTTONDOWN,
    SDL_MOUSEBUTTONUP,
    SDL_MOUSEWHEEL,
    SDL_USEREVENT = 0x8000,
    SDL_LASTEVENT = 0xffff
} SDL_EventType;

// only the identity of a key matters to the engine
enum {
    SDLK_BACKSPACE = 8, SDLK_TAB = 9, SDLK_RETURN = 13, SDLK_ESCAPE = 27, SDLK_SPACE = 32,
    SDLK_DELETE = 127,
    SDLK_CAPSLOCK = 0x139, SDLK_F1, SDLK_F2, SDLK_F3, SDLK_F4, SDLK_F5, SDLK_F6, SDLK_F7,
    SDLK_F8, SDLK_F9, SDLK_F10, SDLK_F11, SDLK_F12, SDLK_PRINTSCREEN, SDLK_SCROLLLOCK,
    SDLK_PAUSE, SDLK_INSERT, SDLK_HOME, SDLK_PAGEUP, SDLK_END, SDLK_PAGEDOWN, SDLK_RIGHT,
    SDLK_LEFT, SDLK_DOWN, SDLK_UP, SDLK_NUMLOCKCLEAR, SDLK_KP_DIVIDE, SDLK_KP_MULTIPLY,
    SDLK_KP_MINUS, SDLK_KP_PLUS, SDLK_KP_ENTER, SDLK_KP_1, SDLK_KP_2, SDLK_KP_3, SDLK_KP_4,
    SDLK_KP_5, SDLK_KP_6, SDLK_KP_7, SDLK_KP_8, SDLK_KP_9, SDLK_KP_0, SDLK_KP_PERIOD,
    SDLK_LCTRL, SDLK_LSHIFT, SDLK_LALT, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RALT
};

typedef struct SDL_Window SDL_Window;

#define SDL_arraysize(a) (sizeof(a) / sizeof((a)[0]))
#define SDL_snprintf snprintf
#define SDL_assert(x) ((void)0)
#define SDL_TriggerBreakpoint() abort()

// message boxes: the text also goes to the console of the engine
#define SDL_MESSAGEBOX_ERROR 0
#define SDL_MESSAGEBOX_WARNING 1
#define SDL_MESSAGEBOX_INFORMATION 2
#define SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT 1
#define SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT 2
typedef struct { Uint32 flags; int buttonid; const char *text; } SDL_MessageBoxButtonData;
typedef struct {
    Uint32 flags; SDL_Window *window; const char *title, *message;
    int numbuttons; const SDL_MessageBoxButtonData *buttons; const void *colorScheme;
} SDL_MessageBoxData;
void Sam_Message(int kind, const char *text);
static inline int SDL_ShowSimpleMessageBox(Uint32 kind, const char *, const char *text, SDL_Window *) {
    Sam_Message(kind, text);
    return 0;
}
static inline int SDL_ShowMessageBox(const SDL_MessageBoxData *box, int *button) {
    Sam_Message(box->flags, box->message);
    *button = 0;
    return 0;
}
static inline void SDL_DestroyWindow(SDL_Window *) {}
static inline void SDL_Quit() {}
static inline Uint32 SDL_RegisterEvents(int n) {
    static Uint32 next = SDL_USEREVENT;
    const Uint32 first = next;
    next += n;
    return first;
}

// picture: sam/sys/sam_render.cpp
void Sam_SwapBuffers(void);
extern int samWidth, samHeight;
typedef struct { Uint32 format; int w, h, refresh_rate; void *driverdata; } SDL_DisplayMode;
#define SDL_BITSPERPIXEL(format) 16
static inline int SDL_GetNumDisplayModes(int) { return 1; }
static inline int SDL_GetDisplayMode(int, int, SDL_DisplayMode *mode) {
    mode->w = samWidth;
    mode->h = samHeight;
    mode->format = 0;
    return 0;
}
static inline void SDL_GL_GetDrawableSize(SDL_Window *, int *w, int *h) { *w = samWidth; *h = samHeight; }
static inline int SDL_GL_GetSwapInterval() { return 1; }
static inline int SDL_GL_SetSwapInterval(int) { return 0; }
static inline void SDL_GL_SwapWindow(SDL_Window *) { Sam_SwapBuffers(); }

// sound, see sys/sam_audio.cpp
typedef unsigned SDL_AudioDeviceID;
enum { AUDIO_U8 = 0x0008, AUDIO_S16LSB = 0x8010, AUDIO_S32LSB = 0x8020 };
struct SDL_AudioSpec {
  int freq;
  unsigned short format;
  unsigned char channels, silence;
  unsigned short samples;
  unsigned size;
  void (*callback)( void *userdata, Uint8 *stream, int len);
  void *userdata;
};
SDL_AudioDeviceID SDL_OpenAudioDevice( const char *name, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have, int changes);
void SDL_PauseAudioDevice( SDL_AudioDeviceID id, int pause);
void SDL_CloseAudioDevice( SDL_AudioDeviceID id);
void SDL_LockAudioDevice( SDL_AudioDeviceID id);
void SDL_UnlockAudioDevice( SDL_AudioDeviceID id);
void Sam_PollAudio(void);
#define SDL_zero(x) memset( &(x), 0, sizeof(x))
inline int SDL_GetNumAudioDevices( int) { return 1; }
inline const char *SDL_GetAudioDeviceName( int, int) { return "default"; }
inline const char *SDL_GetCurrentAudioDriver(void) { return "AICA"; }
inline const char *SDL_GetError(void) { return "sound"; }

#endif
