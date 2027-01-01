/* The little of SDL the engine of Aliens versus Predator still names. Nothing here is from SDL. */
#ifndef AVP_NO_SDL_H
#define AVP_NO_SDL_H
#include <stdint.h>
#include <stdbool.h>
typedef struct SDL_Surface { int w, h, pitch; void *pixels; } SDL_Surface;
typedef struct SDL_Window SDL_Window;
typedef struct { const char *text; } SDL_TextInputEvent;
typedef union SDL_Event { unsigned type; SDL_TextInputEvent text; } SDL_Event;
#define SDL_EVENT_TEXT_INPUT 0x303
#define SDL_MUSTLOCK( s ) 0
#define SDL_LockSurface( s ) 0
#define SDL_UnlockSurface( s ) ( (void)0 )
#define SDL_StartTextInput( w ) ( (void)0 )
#define SDL_StopTextInput( w ) ( (void)0 )
#define SDL_GetClipboardText() ( (char *)0 )
#define SDL_free( p ) ( (void)( p ) )
#endif
