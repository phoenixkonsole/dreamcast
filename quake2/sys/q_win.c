/* The program for PCs (make pc): window, keyboard, mouse, game controllers and sound with SDL 2, the picture is in
 * r_gl.c. Keys are those of today: W A S D and the mouse. GPL-2.0-or-later. */
#undef fopen           /* the real one, see q_port.h */
#include <SDL.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../engine/quake2/client/client.h"
#include "q_local.h"
#include "q_win.h"
#ifdef _WIN32
#include <direct.h>
#define mkdir( name, mode ) _mkdir( name )
#endif

#ifdef KINGPIN
#define TITLE "Kingpin"
#else
#define TITLE "Quake II"
#endif
static SDL_Window *window;
static SDL_AudioDeviceID sound;
static SDL_GameController *controller;

void Win_Folder( void )
{
	char *path = SDL_GetBasePath();
	if ( path && access( "data.q2d", 0 ) )
		chdir( path );
	SDL_free( path );
	mkdir( "saves", 0777 );
#ifdef _WIN32
	freopen( "log.txt", "w", stdout );
#endif
}
void Win_Fatal( const char *text )
{
	SDL_SetRelativeMouseMode( SDL_FALSE );
	SDL_ShowSimpleMessageBox( SDL_MESSAGEBOX_ERROR, TITLE, text, window );
}

/* ---- keys. Those of the console are for the controller, see q_pad.c */
static const struct { int key; const char *does; } keys[] = {
	{ 'w', "+forward" }, { 's', "+back" }, { 'a', "+moveleft" }, { 'd', "+moveright" }, { K_SPACE, "+moveup" }, { 'c', "+movedown" },
	{ K_CTRL, "+movedown" }, { K_SHIFT, "+speed" }, { K_UPARROW, "+forward" }, { K_DOWNARROW, "+back" }, { K_LEFTARROW, "+left" },
	{ K_RIGHTARROW, "+right" }, { K_MOUSE1, "+attack" }, { K_MWHEELUP, "weapprev" }, { K_MWHEELDOWN, "weapnext" }, { 't', "messagemode" },
	{ K_F5, "save save14" }, { K_F9, "load save15" },
#ifdef KINGPIN
	{ 'e', "+use" }, { 'f', "+use" }, { 'r', "kp_reload" }, { 'q', "kp_holster" }, { 'l', "kp_light" }, { 'i', "kp_things" }, { 'y', "kp_yes" }, { 'n', "kp_no" },
	{ 'o', "kp_order" }, { 'g', "kp_attack" }, { K_MOUSE2, "kp_order" },
#else
	{ K_MOUSE2, "+moveup" }, { K_TAB, "inven" }, { K_ENTER, "invuse" }, { 'e', "invuse" }, { '[', "invprev" }, { ']', "invnext" }, { K_F1, "cmd help" },
#endif
};
static void bind_keys( void )
{
	int i;
	for ( i = 0; i < (int)( sizeof( keys ) / sizeof( keys[0] ) ); i++ )
		Key_SetBinding( keys[i].key, (char *)keys[i].does );
}
static int key_of( const SDL_Keysym *k )
{
	int c = k->sym;
	if ( c > 32 && c < 127 )
		return c;
	if ( c >= SDLK_F1 && c <= SDLK_F12 )
		return K_F1 + c - SDLK_F1;
	switch ( c )
	{
	case SDLK_RETURN: return K_ENTER;
	case SDLK_KP_ENTER: return K_KP_ENTER;
	case SDLK_ESCAPE: return K_ESCAPE;
	case SDLK_BACKSPACE: return K_BACKSPACE;
	case SDLK_TAB: return K_TAB;
	case SDLK_SPACE: return K_SPACE;
	case SDLK_UP: return K_UPARROW;
	case SDLK_DOWN: return K_DOWNARROW;
	case SDLK_LEFT: return K_LEFTARROW;
	case SDLK_RIGHT: return K_RIGHTARROW;
	case SDLK_LALT: case SDLK_RALT: return K_ALT;
	case SDLK_LCTRL: case SDLK_RCTRL: return K_CTRL;
	case SDLK_LSHIFT: case SDLK_RSHIFT: return K_SHIFT;
	case SDLK_INSERT: return K_INS;
	case SDLK_DELETE: return K_DEL;
	case SDLK_PAGEDOWN: return K_PGDN;
	case SDLK_PAGEUP: return K_PGUP;
	case SDLK_HOME: return K_HOME;
	case SDLK_END: return K_END;
	case SDLK_PAUSE: return K_PAUSE;
	}
	return k->scancode == SDL_SCANCODE_GRAVE ? '`' : 0;
}
static float curve( int v )
{
	float f = v / 32767.0f, a = f < 0 ? -f : f;
	a = a < .15f ? 0 : ( a - .15f ) / .85f;
	a *= .3f + .7f * a;
	return f < 0 ? -a : a;
}
static int pad( void )
{
	static const struct { int button, pad; } map[] = { { SDL_CONTROLLER_BUTTON_A, PAD_A }, { SDL_CONTROLLER_BUTTON_B, PAD_B },
		{ SDL_CONTROLLER_BUTTON_X, PAD_X }, { SDL_CONTROLLER_BUTTON_Y, PAD_Y }, { SDL_CONTROLLER_BUTTON_START, PAD_START },
		{ SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_DOWN }, { SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_LEFT },
		{ SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_RIGHT }, { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PAD_L }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PAD_R } };
	int i, p = 0, x, y;
	if ( !controller )
	{
		Q_PadStick( 0, 0 );
		return 0;
	}
	for ( i = 0; i < (int)( sizeof( map ) / sizeof( map[0] ) ); i++ )
		if ( SDL_GameControllerGetButton( controller, map[i].button ) )
			p |= map[i].pad;
	/* here is a second stick: the left one walks */
	x = SDL_GameControllerGetAxis( controller, SDL_CONTROLLER_AXIS_LEFTX );
	y = SDL_GameControllerGetAxis( controller, SDL_CONTROLLER_AXIS_LEFTY );
	p |= ( x < -14000 ? PAD_LEFT : x > 14000 ? PAD_RIGHT : 0 ) | ( y < -14000 ? PAD_UP : y > 14000 ? PAD_DOWN : 0 );
	p |= ( SDL_GameControllerGetAxis( controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT ) > 8000 ? PAD_L : 0 )
		| ( SDL_GameControllerGetAxis( controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT ) > 8000 ? PAD_R : 0 );
	Q_PadStick( curve( SDL_GameControllerGetAxis( controller, SDL_CONTROLLER_AXIS_RIGHTX ) ),
				curve( SDL_GameControllerGetAxis( controller, SDL_CONTROLLER_AXIS_RIGHTY ) ) );
	return p;
}
void Win_Input( int ms )
{
	SDL_Event e;
	int k, now = Sys_Milliseconds();
	if ( !window )
		return;
	while ( SDL_PollEvent( &e ) )
	{
		switch ( e.type )
		{
		case SDL_QUIT:
			Cbuf_AddText( "quit\n" );
			break;
		case SDL_KEYDOWN:
		case SDL_KEYUP:
			if ( e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN && ( e.key.keysym.mod & KMOD_ALT ) )
			{
				if ( !e.key.repeat )
					SDL_SetWindowFullscreen( window, SDL_GetWindowFlags( window ) & SDL_WINDOW_FULLSCREEN_DESKTOP ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP );
				break;
			}
			if ( ( k = key_of( &e.key.keysym ) ) && !( e.key.repeat && cls.key_dest == key_game ) )
				Key_Event( k, e.type == SDL_KEYDOWN, now );
			break;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			k = e.button.button == SDL_BUTTON_LEFT ? K_MOUSE1 : e.button.button == SDL_BUTTON_RIGHT ? K_MOUSE2 : e.button.button == SDL_BUTTON_MIDDLE ? K_MOUSE3 : 0;
			if ( k )
				Key_Event( k, e.type == SDL_MOUSEBUTTONDOWN, now );
			break;
		case SDL_MOUSEWHEEL:
			k = e.wheel.y > 0 ? K_MWHEELUP : K_MWHEELDOWN;
			if ( e.wheel.y )
			{
				Key_Event( k, true, now );
				Key_Event( k, false, now );
			}
			break;
		case SDL_MOUSEMOTION:
			if ( SDL_GetRelativeMouseMode() )
				Q_Mouse( e.motion.xrel, e.motion.yrel );
			break;
		case SDL_CONTROLLERDEVICEADDED:
			if ( !controller )
				controller = SDL_GameControllerOpen( e.cdevice.which );
			break;
		case SDL_CONTROLLERDEVICEREMOVED:
			if ( controller && !SDL_GameControllerGetAttached( controller ) )
			{
				SDL_GameControllerClose( controller );
				controller = NULL;
			}
			break;
		case SDL_WINDOWEVENT:
			if ( e.window.event == SDL_WINDOWEVENT_FOCUS_LOST )
				Key_ClearStates();
			break;
		}
	}
	k = cls.key_dest == key_game && cls.state == ca_active && ( SDL_GetWindowFlags( window ) & SDL_WINDOW_INPUT_FOCUS );
	if ( k != SDL_GetRelativeMouseMode() )
		SDL_SetRelativeMouseMode( k );
	Q_Pad( pad(), ms );
}

/* ---- the picture */
void Win_Open( void )
{
	const char *size = getenv( "Q_SIZE" );
	int w = 1280, h = 960;
	SDL_DisplayMode mode;
	if ( window )
		return;
	if ( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER ) )
		Sys_Error( "No window: %s", SDL_GetError() );
	if ( !SDL_GetDesktopDisplayMode( 0, &mode ) && mode.h < 1050 )
	{
		w = 800;
		h = 600;
	}
	if ( size )
		sscanf( size, "%dx%d", &w, &h );
	SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, 24 );
	SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	window = SDL_CreateWindow( TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE );
	if ( !window || !SDL_GL_CreateContext( window ) )
		Sys_Error( "No OpenGL: %s", SDL_GetError() );
	SDL_GL_SetSwapInterval( 1 );
	bind_keys();
}
void Win_Size( int *w, int *h ) { SDL_GL_GetDrawableSize( window, w, h ); }
void Win_Show( void ) { SDL_GL_SwapWindow( window ); }
void *Win_GL( const char *name ) { return SDL_GL_GetProcAddress( name ); }

/* ---- the sound */
static void SDLCALL play( void *none, Uint8 *to, int size ) { Chip_Mix( (short *)to, size / 4 ); }
int Win_Sound( void )
{
	SDL_AudioSpec want;
	if ( sound )
		return 1;
	if ( SDL_InitSubSystem( SDL_INIT_AUDIO ) )
		return 0;
	memset( &want, 0, sizeof( want ) );
	want.freq = 22050;
	want.format = AUDIO_S16SYS;
	want.channels = 2;
	want.samples = 512;
	want.callback = play;
	sound = SDL_OpenAudioDevice( NULL, 0, &want, NULL, 0 );
	if ( sound )
		SDL_PauseAudioDevice( sound, 0 );
	return sound != 0;
}
void Win_Lock( int on )
{
	if ( !sound )
		return;
	if ( on )
		SDL_LockAudioDevice( sound );
	else
		SDL_UnlockAudioDevice( sound );
}
