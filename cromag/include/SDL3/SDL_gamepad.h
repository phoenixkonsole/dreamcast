/* Dreamcast controllers as gamepads. MIT licence. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { SDL_GAMEPAD_AXIS_INVALID = -1, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY,
       SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_GAMEPAD_AXIS_COUNT };
enum { SDL_GAMEPAD_BUTTON_INVALID = -1, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
       SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
       SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_COUNT };
SDL_JoystickID *SDL_GetJoysticks(int *); SDL_Gamepad *SDL_OpenGamepad(SDL_JoystickID); SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad *);
int16_t SDL_GetGamepadAxis(SDL_Gamepad *, int); bool SDL_GetGamepadButton(SDL_Gamepad *, int);
#define SDL_IsGamepad(i) true
#define SDL_CloseGamepad(g) ((void)(g))
#define SDL_SetGamepadPlayerIndex(g, i) ((void)0)
#define SDL_GetGamepadName(g) "Dreamcast"
#define SDL_GetJoystickNameForID(i) "Dreamcast"
#define SDL_GetGamepadStringForButton(b) "?"
#define SDL_GetGamepadStringForAxis(a) "?"
