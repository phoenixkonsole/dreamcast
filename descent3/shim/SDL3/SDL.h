// Minimal stand-in for SDL3: only what the input code of the engine asks for.
// Events come from the Maple bus (descent3/sys/dc_input.cpp) or, in the host
// build, from a script (descent3/sys/host_input.cpp).
#pragma once
#include <cstdint>
#include <cstdlib>
#include "SDL_assert.h"

typedef uint32_t SDL_Keycode;
struct SDL_Window;
typedef uint32_t SDL_JoystickID;

enum : uint32_t {
  SDL_EVENT_QUIT = 0x100,
  SDL_EVENT_KEY_DOWN = 0x300,
  SDL_EVENT_KEY_UP,
  SDL_EVENT_MOUSE_MOTION = 0x400,
  SDL_EVENT_MOUSE_BUTTON_DOWN,
  SDL_EVENT_MOUSE_BUTTON_UP,
  SDL_EVENT_MOUSE_WHEEL,
  SDL_EVENT_JOYSTICK_BALL_MOTION = 0x601,
};

struct SDL_KeyboardEvent { uint32_t type; SDL_Keycode key; uint16_t mod; bool down; bool repeat; };
struct SDL_MouseMotionEvent { uint32_t type; float xrel, yrel; };
struct SDL_MouseButtonEvent { uint32_t type; uint8_t button; bool down; };
struct SDL_MouseWheelEvent { uint32_t type; float x, y; };
struct SDL_JoyBallEvent { uint32_t type; int16_t xrel, yrel; };
union SDL_Event {
  uint32_t type;
  SDL_KeyboardEvent key;
  SDL_MouseMotionEvent motion;
  SDL_MouseButtonEvent button;
  SDL_MouseWheelEvent wheel;
  SDL_JoyBallEvent jball;
};

bool SDL_PollEvent(SDL_Event *event);
static inline void SDL_Quit() {}
static inline bool SDL_SetWindowRelativeMouseMode(SDL_Window *, bool) { return true; }

#define SDL_KMOD_CTRL 0x00c0
#define SDL_KMOD_SHIFT 0x0003
#define SDL_KMOD_ALT 0x0300

// Key codes: letters and punctuation are ASCII, the rest is the USB HID usage
// (which is also what a Dreamcast keyboard reports) with bit 30 set.
#define SDLK_HID(x) (0x40000000u | (x))
#define SDLK_RETURN 0x0du
#define SDLK_ESCAPE 0x1bu
#define SDLK_BACKSPACE 0x08u
#define SDLK_TAB 0x09u
#define SDLK_SPACE 0x20u
#define SDLK_APOSTROPHE 0x27u
#define SDLK_COMMA 0x2cu
#define SDLK_MINUS 0x2du
#define SDLK_PERIOD 0x2eu
#define SDLK_SLASH 0x2fu
#define SDLK_0 0x30u
#define SDLK_1 0x31u
#define SDLK_2 0x32u
#define SDLK_3 0x33u
#define SDLK_4 0x34u
#define SDLK_5 0x35u
#define SDLK_6 0x36u
#define SDLK_7 0x37u
#define SDLK_8 0x38u
#define SDLK_9 0x39u
#define SDLK_SEMICOLON 0x3bu
#define SDLK_EQUALS 0x3du
#define SDLK_LEFTBRACKET 0x5bu
#define SDLK_BACKSLASH 0x5cu
#define SDLK_RIGHTBRACKET 0x5du
#define SDLK_GRAVE 0x60u
#define SDLK_A 0x61u
#define SDLK_Z 0x7au
#define SDLK_DELETE 0x7fu
#define SDLK_CAPSLOCK SDLK_HID(0x39)
#define SDLK_F1 SDLK_HID(0x3a)
#define SDLK_F2 SDLK_HID(0x3b)
#define SDLK_F3 SDLK_HID(0x3c)
#define SDLK_F4 SDLK_HID(0x3d)
#define SDLK_F5 SDLK_HID(0x3e)
#define SDLK_F6 SDLK_HID(0x3f)
#define SDLK_F7 SDLK_HID(0x40)
#define SDLK_F8 SDLK_HID(0x41)
#define SDLK_F9 SDLK_HID(0x42)
#define SDLK_F10 SDLK_HID(0x43)
#define SDLK_F11 SDLK_HID(0x44)
#define SDLK_F12 SDLK_HID(0x45)
#define SDLK_PRINTSCREEN SDLK_HID(0x46)
#define SDLK_SCROLLLOCK SDLK_HID(0x47)
#define SDLK_PAUSE SDLK_HID(0x48)
#define SDLK_INSERT SDLK_HID(0x49)
#define SDLK_HOME SDLK_HID(0x4a)
#define SDLK_PAGEUP SDLK_HID(0x4b)
#define SDLK_END SDLK_HID(0x4d)
#define SDLK_PAGEDOWN SDLK_HID(0x4e)
#define SDLK_RIGHT SDLK_HID(0x4f)
#define SDLK_LEFT SDLK_HID(0x50)
#define SDLK_DOWN SDLK_HID(0x51)
#define SDLK_UP SDLK_HID(0x52)
#define SDLK_NUMLOCKCLEAR SDLK_HID(0x53)
#define SDLK_KP_DIVIDE SDLK_HID(0x54)
#define SDLK_KP_MULTIPLY SDLK_HID(0x55)
#define SDLK_KP_MINUS SDLK_HID(0x56)
#define SDLK_KP_PLUS SDLK_HID(0x57)
#define SDLK_KP_ENTER SDLK_HID(0x58)
#define SDLK_KP_1 SDLK_HID(0x59)
#define SDLK_KP_2 SDLK_HID(0x5a)
#define SDLK_KP_3 SDLK_HID(0x5b)
#define SDLK_KP_4 SDLK_HID(0x5c)
#define SDLK_KP_5 SDLK_HID(0x5d)
#define SDLK_KP_6 SDLK_HID(0x5e)
#define SDLK_KP_7 SDLK_HID(0x5f)
#define SDLK_KP_8 SDLK_HID(0x60)
#define SDLK_KP_9 SDLK_HID(0x61)
#define SDLK_KP_0 SDLK_HID(0x62)
#define SDLK_KP_PERIOD SDLK_HID(0x63)
#define SDLK_LCTRL SDLK_HID(0xe0)
#define SDLK_LSHIFT SDLK_HID(0xe1)
#define SDLK_LALT SDLK_HID(0xe2)
#define SDLK_LGUI SDLK_HID(0xe3)
#define SDLK_RCTRL SDLK_HID(0xe4)
#define SDLK_RSHIFT SDLK_HID(0xe5)
#define SDLK_RALT SDLK_HID(0xe6)
#define SDLK_RGUI SDLK_HID(0xe7)
