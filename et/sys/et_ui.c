/*
 * The menu outside of a level and the one player 1 gets from "Quit" in it: level, number of players,
 * settings. Takes the place of the ui module of the game, whose server list, profiles and films nobody
 * can use here and whose pictures alone fill the memory of the console. GPL-3.0-or-later.
 */
#include "../../engine/et/ui/ui_local.h"

enum { PAGE_NONE, PAGE_MAIN, PAGE_GAME, PAGE_CONTROLS };
enum { M_MAP, M_PLAYERS, M_TIME, M_FIRE, M_TURN, M_INVERT, M_VOLUME, M_CONTROLS, M_START, M_ROWS };
enum { G_BACK, G_TURN, G_INVERT, G_VOLUME, G_CONTROLS, G_RESTART, G_LEAVE, G_ROWS };
#define MAPS 24

static struct {
	int page, from, row, width, height, count, map;
	char maps[MAPS][32], name[MAPS][48];
	int minutes[MAPS];
	qhandle_t font, white, shot;
	char shotOf[32];
	sfxHandle_t move, choose;
} ui;

static float value( const char *name ) { return trap_Cvar_VariableValue( name ); }
static void put( const char *name, float v ) { trap_Cvar_Set( name, va( "%g", v ) ); }

static void rect( float x, float y, float w, float h, float r, float g, float b, float a ) {
	vec4_t c;
	Vector4Set( c, r, g, b, a );
	trap_R_SetColor( c );
	trap_R_DrawStretchPic( x * ui.width / 640, y * ui.height / 480, w * ui.width / 640, h * ui.height / 480, 0, 0, 1, 1, ui.white );
	trap_R_SetColor( NULL );
}
/* y is the top; the text ends before right */
static void text( float x, float y, float size, float right, const vec4_t color, const char *s ) {
	float w = size * 0.75f;
	int pass;
	for ( pass = 0; pass < 2; pass++ ) {
		static const vec4_t shadow = { 0, 0, 0, 0.8f };
		const char *p = s;
		float at = x + 1 - pass;
		trap_R_SetColor( pass ? color : shadow );
		for ( ; *p && at + w <= right; p++ ) {
			int c = *p & 255;
			if ( Q_IsColorString( p ) ) {
				p++;
				continue;
			}
			if ( c > ' ' ) {
				trap_R_DrawStretchPic( at * ui.width / 640, ( y + 1 - pass ) * ui.height / 480, w * ui.width / 640, size * ui.height / 480,
									   ( c & 15 ) / 16.0f, ( c >> 4 ) / 16.0f, ( ( c & 15 ) + 1 ) / 16.0f, ( ( c >> 4 ) + 1 ) / 16.0f, ui.font );
			}
			at += w;
		}
	}
	trap_R_SetColor( NULL );
}
static const vec4_t white = { 1, 1, 1, 1 }, grey = { 0.75f, 0.75f, 0.75f, 1 }, orange = { 1, 0.7f, 0.25f, 1 };

/* what the .arena file says about a level, or its file name */
static void aboutMap( int n ) {
	char buf[4096], *p = buf, *t;
	fileHandle_t f;
	int len = trap_FS_FOpenFile( va( "scripts/%s.arena", ui.maps[n] ), &f, FS_READ );
	Q_strncpyz( ui.name[n], ui.maps[n], sizeof( ui.name[n] ) );
	ui.minutes[n] = 20;
	if ( !f ) {
		return;
	}
	len = len < (int)sizeof( buf ) - 1 ? len : (int)sizeof( buf ) - 1;
	trap_FS_Read( buf, len, f );
	buf[len] = 0;
	trap_FS_FCloseFile( f );
	while ( *( t = COM_ParseExt( &p, qtrue ) ) ) {
		if ( !Q_stricmp( t, "longname" ) ) {
			Q_strncpyz( ui.name[n], COM_ParseExt( &p, qfalse ), sizeof( ui.name[n] ) );
			Q_CleanStr( ui.name[n] );
		} else if ( !Q_stricmp( t, "timelimit" ) ) {
			ui.minutes[n] = atoi( COM_ParseExt( &p, qfalse ) );
		}
	}
}
static void init( void ) {
	glconfig_t gl;
	char list[1024], *p = list, last[MAX_QPATH];
	int i, n;
	memset( &ui, 0, sizeof( ui ) );
	trap_GetGlconfig( &gl );
	ui.width = gl.vidWidth;
	ui.height = gl.vidHeight;
	ui.font = trap_R_RegisterShaderNoMip( "gfx/2d/hudchars" );
	ui.white = trap_R_RegisterShaderNoMip( "white" );
	ui.move = trap_S_RegisterSound( "sound/menu/filter.wav", qfalse );
	ui.choose = trap_S_RegisterSound( "sound/menu/select.wav", qfalse );
	n = trap_FS_GetFileList( "maps", ".bsp", list, sizeof( list ) );
	trap_Cvar_VariableStringBuffer( "et_map", last, sizeof( last ) );
	for ( i = 0; i < n && ui.count < MAPS; i++, p += strlen( p ) + 1 ) {
		COM_StripExtension( p, ui.maps[ui.count] );
		if ( !Q_stricmp( last, ui.maps[ui.count] ) ) {
			ui.map = ui.count;
		}
		aboutMap( ui.count++ );
	}
}
static void show( int page ) {
	ui.page = page;
	ui.row = page == PAGE_MAIN ? M_START : 0;
	trap_Key_ClearStates();
	trap_Key_SetCatcher( page ? trap_Key_GetCatcher() | KEYCATCH_UI : trap_Key_GetCatcher() & ~KEYCATCH_UI );
	if ( page == PAGE_MAIN ) {
		trap_Cvar_Set( "sv_killserver", "1" );
	}
}
static void controls( qboolean open ) {         /* and back to where it was */
	if ( open ) {
		ui.from = ui.page;
	}
	ui.page = open ? PAGE_CONTROLS : ui.from;
}
static void picture( const char *map ) {
	if ( Q_stricmp( ui.shotOf, map ) ) {
		Q_strncpyz( ui.shotOf, map, sizeof( ui.shotOf ) );
		ui.shot = trap_R_RegisterShaderNoMip( va( "levelshots/%s", map ) );
	}
	rect( 0, 0, 640, 480, 0.07f, 0.08f, 0.07f, 1 );
	if ( ui.shot ) {
		static const vec4_t dim = { 0.55f, 0.55f, 0.55f, 1 };
		trap_R_SetColor( dim );
		trap_R_DrawStretchPic( 0, 0, ui.width, ui.height, 0, 0, 1, 1, ui.shot );
		trap_R_SetColor( NULL );
	}
}

static const char *line( int row, const char **right ) {
	*right = "";
	if ( ui.page == PAGE_MAIN ) {
		int v;
		switch ( row ) {
		case M_MAP: *right = ui.count ? ui.name[ui.map] : "none found"; return "Level";
		case M_PLAYERS: *right = va( "%i", (int)value( "et_players" ) ); return "Players";
		case M_TIME: v = value( "et_minutes" ); *right = v ? va( "%i minutes", v ) : "as the level says"; return "Time";
		case M_FIRE: *right = value( "g_friendlyFire" ) ? "on" : "off"; return "Friendly fire";
		case M_CONTROLS: return "Controls ...";
		case M_START: return "Start";
		}
		row = row == M_TURN ? G_TURN : row == M_INVERT ? G_INVERT : G_VOLUME;
	}
	switch ( row ) {
	case G_BACK: return "Back to the game";
	case G_TURN: *right = va( "%i", (int)( value( "cl_padYaw" ) / 20 + 0.5f ) ); return "Speed of turning";
	case G_INVERT: *right = value( "cl_padInvert" ) ? "stick up looks down" : "stick up looks up"; return "Look";
	case G_VOLUME: *right = va( "%i", (int)( value( "s_volume" ) * 10 + 0.5f ) ); return "Volume";
	case G_CONTROLS: return "Controls ...";
	case G_RESTART: return "Restart the level";
	case G_LEAVE: return "Leave the level";
	}
	return "";
}
static float clamp( float v, float low, float high ) { return v < low ? low : v > high ? high : v; }

static void change( int step, qboolean ok ) {
	int row = ui.row;
	if ( ui.page == PAGE_MAIN ) {
		switch ( row ) {
		case M_MAP:
			ui.map = ui.count ? ( ui.map + step + ui.count ) % ui.count : 0;
			return;
		case M_PLAYERS: put( "et_players", clamp( value( "et_players" ) + step, 1, 4 ) ); return;
		case M_TIME: put( "et_minutes", clamp( value( "et_minutes" ) + step * 5, 0, 60 ) ); return;
		case M_FIRE: put( "g_friendlyFire", !value( "g_friendlyFire" ) ); return;
		case M_CONTROLS:
			if ( ok ) {
				controls( qtrue );
			}
			return;
		case M_START:
			if ( ok && ui.count ) {
				int n = value( "et_minutes" );
				trap_Cvar_Set( "et_map", ui.maps[ui.map] );
				put( "timelimit", n ? n : ui.minutes[ui.map] );
				put( "g_gametype", 2 );             /* objectives, one level */
				put( "g_doWarmup", 0 );
				put( "g_warmup", 10 );
				trap_Cvar_Set( "nextmap", "map_restart 0" );
				trap_Cmd_ExecuteText( EXEC_APPEND, va( "map %s\n", ui.maps[ui.map] ) );
				ui.page = PAGE_NONE;
			}
			return;
		}
		row = row == M_TURN ? G_TURN : row == M_INVERT ? G_INVERT : G_VOLUME;
	}
	switch ( row ) {
	case G_TURN: {
		float v = clamp( value( "cl_padYaw" ) + step * 20, 60, 400 );
		put( "cl_padYaw", v );
		put( "cl_padPitch", v * 0.6f );
		return;
	}
	case G_INVERT: put( "cl_padInvert", !value( "cl_padInvert" ) ); return;
	case G_VOLUME: put( "s_volume", clamp( value( "s_volume" ) + step * 0.1f, 0, 1 ) ); return;
	}
	if ( ok && row == G_CONTROLS ) {
		controls( qtrue );
	} else if ( ok ) {
		show( PAGE_NONE );
		if ( row == G_RESTART ) {
			trap_Cmd_ExecuteText( EXEC_APPEND, "map_restart 0\n" );
		} else if ( row == G_LEAVE ) {
			trap_Cmd_ExecuteText( EXEC_APPEND, "disconnect\n" );
		}
	}
}
static void key( int k ) {
	int rows = ui.page == PAGE_MAIN ? M_ROWS : G_ROWS;
	char error[8];
	if ( !ui.page ) {
		return;
	}
	trap_S_StartLocalSound( k == K_ENTER || k == K_JOY1 ? ui.choose : ui.move, CHAN_LOCAL_SOUND );
	trap_Cvar_VariableStringBuffer( "com_errorMessage", error, sizeof( error ) );
	if ( error[0] ) {
		trap_Cvar_Set( "com_errorMessage", "" );
		return;
	}
	if ( ui.page == PAGE_CONTROLS ) {
		if ( k == K_ENTER || k == K_ESCAPE || k == K_JOY1 ) {
			controls( qfalse );
		}
		return;
	}
	switch ( k ) {
	case K_JOY1:                                /* START */
		if ( ui.page == PAGE_MAIN ) {
			ui.row = M_START;
			change( 1, qtrue );
		} else {
			show( PAGE_NONE );
		}
		break;
	case K_UPARROW: ui.row = ( ui.row + rows - 1 ) % rows; break;
	case K_DOWNARROW: ui.row = ( ui.row + 1 ) % rows; break;
	case K_LEFTARROW: change( -1, qfalse ); break;
	case K_RIGHTARROW: change( 1, qfalse ); break;
	case K_ENTER: change( 1, qtrue ); break;
	case K_ESCAPE:
		if ( ui.page == PAGE_GAME ) {
			show( PAGE_NONE );
		}
		break;
	}
}

static void lines( float left, float top, float width, const char *s ) {
	int most = width / 9;
	while ( *s && top < 440 ) {
		char part[96];
		int n, last = 0;
		for ( n = 0; s[n] && s[n] != '\n' && n < most && n < 95; n++ ) {
			if ( s[n] == ' ' ) {
				last = n;
			}
		}
		if ( s[n] && s[n] != '\n' && last ) {
			n = last;
		}
		Q_strncpyz( part, s, n + 1 );
		text( left, top, 12, left + width, white, part );
		top += 16;
		s += n + ( s[n] == ' ' || s[n] == '\n' );
	}
}
/* the same as in client/cl_split.c */
static void help( void ) {
	static const char *const rows[][3] = {
		{ "", "in the game", "with L held" },
		{ "Stick", "look around", "" },
		{ "Cross up", "forward", "sprint" },
		{ "Cross down", "backward", "scores" },
		{ "Cross left/right", "sideways", "lean" },
		{ "R", "fire", "second use of it" },
		{ "L (short)", "next weapon", "" },
		{ "A", "use", "kit of the class" },
		{ "B", "reload", "weapon before" },
		{ "X", "jump", "binoculars, scope" },
		{ "Y", "crouch", "lie down" },
		{ "START", "menu; or join the game", "" },
	};
	int i, y = 96;
	rect( 30, 40, 580, 376, 0, 0, 0, 0.75f );
	text( 44, 54, 20, 600, white, "CONTROLS" );
	for ( i = 0; i < (int)( sizeof( rows ) / sizeof( rows[0] ) ); i++, y += 26 ) {
		text( 44, y, 12, 200, orange, rows[i][0] );
		text( 200, y, 12, 402, i ? white : grey, rows[i][1] );
		text( 402, y, 12, 610, i ? white : grey, rows[i][2] );
	}
	text( 450, 58, 12, 610, grey, "A or B: back" );
}
static void refresh( void ) {
	int i, rows = ui.page == PAGE_MAIN ? M_ROWS : G_ROWS;
	float top = 150;
	char error[512];

	if ( !ui.page ) {
		return;
	}
	if ( ui.page == PAGE_CONTROLS ) {
		if ( ui.from == PAGE_MAIN ) {
			picture( ui.count ? ui.maps[ui.map] : "" );
		}
		help();
		return;
	}
	if ( ui.page == PAGE_MAIN ) {
		picture( ui.count ? ui.maps[ui.map] : "" );
		text( 60, 60, 34, 640, white, "ENEMY TERRITORY" );
		text( 62, 100, 13, 640, grey, "up to four players on one screen" );
	}
	trap_Cvar_VariableStringBuffer( "com_errorMessage", error, sizeof( error ) );
	if ( error[0] ) {
		rect( 60, 150, 520, 220, 0, 0, 0, 0.7f );
		lines( 76, 166, 490, error );
		text( 76, 344, 12, 600, orange, "A: go on" );
		return;
	}
	rect( 60, top - 10, 520, rows * 28 + 14, 0, 0, 0, 0.6f );
	for ( i = 0; i < rows; i++, top += 28 ) {
		const char *right, *left = line( i, &right );
		if ( i == ui.row ) {
			rect( 64, top - 5, 512, 26, 0.9f, 0.5f, 0.1f, 0.45f );
		}
		text( 76, top, 15, 300, i == ui.row ? white : grey, left );
		text( 310, top, 15, 572, i == ui.row ? white : grey, right );
	}
	text( 60, ui.page == PAGE_MAIN ? 410 : 366, 12, 640, grey, ui.page == PAGE_MAIN ? "Cross: choose and change   A: ok   START: start the level" : "Cross: choose and change   A: ok   B or START: back" );
	if ( ui.page == PAGE_MAIN ) {
		text( 60, 426, 12, 640, grey, "In the game START on another controller joins" );
		text( 60, 445, 12, 640, orange, "Dreamcast Port by Pascal Papara" );
	}
}
static void connect( qboolean overlay ) {
	char info[MAX_INFO_STRING], *map;
	uiClientState_t state;
	info[0] = 0;
	trap_GetConfigString( CS_SERVERINFO, info, sizeof( info ) );
	map = Info_ValueForKey( info, "mapname" );
	if ( !*map ) {
		trap_Cvar_VariableStringBuffer( "mapname", info, sizeof( info ) );
		map = info;
	}
	picture( map );
	trap_GetClientState( &state );
	text( 60, 400, 20, 640, white, "Loading ..." );
	if ( state.connState < CA_CONNECTED && state.messageString[0] ) {
		lines( 60, 200, 520, state.messageString );
	}
}

int vmMain( int command, int arg0, int arg1 ) {
	switch ( command ) {
	case UI_GETAPIVERSION: return UI_API_VERSION;
	case UI_INIT: init(); return 0;
	case UI_KEY_EVENT:
		if ( arg1 ) {
			key( arg0 );
		}
		return 0;
	case UI_REFRESH: refresh(); return 0;
	case UI_IS_FULLSCREEN: return ui.page == PAGE_MAIN || ( ui.page == PAGE_CONTROLS && ui.from == PAGE_MAIN );
	case UI_SET_ACTIVE_MENU:
		show( arg0 == UIMENU_MAIN || arg0 == UIMENU_NEED_CD ? PAGE_MAIN : arg0 == UIMENU_INGAME ? PAGE_GAME : PAGE_NONE );
		return 0;
	case UI_GET_ACTIVE_MENU: return ui.page == PAGE_MAIN || ( ui.page == PAGE_CONTROLS && ui.from == PAGE_MAIN ) ? UIMENU_MAIN : ui.page ? UIMENU_INGAME : UIMENU_NONE;
	case UI_DRAW_CONNECT_SCREEN: connect( arg0 ); return 0;
	}
	return 0;
}
void QDECL Com_Error( int level, const char *error, ... ) {
	va_list ap;
	char buf[1024];
	va_start( ap, error );
	Q_vsnprintf( buf, sizeof( buf ), error, ap );
	va_end( ap );
	trap_Error( buf );
}
void QDECL Com_Printf( const char *msg, ... ) {
	va_list ap;
	char buf[1024];
	va_start( ap, msg );
	Q_vsnprintf( buf, sizeof( buf ), msg, ap );
	va_end( ap );
	trap_Print( buf );
}
