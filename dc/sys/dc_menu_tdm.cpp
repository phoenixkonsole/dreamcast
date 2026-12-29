// Title menu of The Dark Mod with the pictures and the font of its own menu.
#ifdef DC_TDM
#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "framework/DeclEntityDef.h"
#include "idlib/LangDict.h"
#include "renderer/Material.h"
#include "renderer/RenderSystem.h"
#include <dc/pvr.h>
#include <dc/maple/controller.h>
#include <cstdio>
#include <initializer_list>
#include "dc_gui.h"
#include "dc_input.h"
#include "dc_crash.h"
#include "dc_world.h"
#include "dc_vmu.h"

namespace {
enum { HOME, START, LOAD, CONTROLS, OPTIONS, CREDITS, LOADING } page;
int item, skill = 1;
const char *saved;			// on the memory card
bool load;
unsigned previous = ~0u;
fontInfoEx_t *font;
idStr mission, title, description, authors;
idStr skills[3];

const unsigned INK = 0xff20140a, FADED = 0xff6e5030, RED = 0xff7c1408, PALE = 0xffcbb089;

// value of "Name:" up to the next line that starts with a name
idStr Field( const idStr &text, const char *name ) {
	int start = text.Find( name, false );
	if ( start < 0 ) {
		return "";
	}
	start = text.Find( ':', start ) + 1;
	if ( start <= 0 ) {
		return "";
	}
	int end = text.Length();
	for ( const char *next : { "\nTitle:", "\nDescription:", "\nAuthor", "\nVersion:", "\nRequired TDM" } ) {
		const int n = text.Find( next, false, start );
		if ( n >= 0 && n < end ) {
			end = n;
		}
	}
	idStr s = text.Mid( start, end - start );
	s.Replace( "\r", " " );
	s.Replace( "\n", " " );
	s.StripWhitespace();
	return s;
}

void Start( void ) {
	font = (fontInfoEx_t *)Mem_ClearedAlloc( sizeof( *font ) );
	renderSystem->RegisterFont( "fonts/english/stone", *font );
	char *buffer;
	mission = cvarSystem->GetCVarString( "fs_currentfm" );
	title = mission;
	if ( fileSystem->ReadFile( va( "fms/%s/darkmod.txt", mission.c_str() ), (void **)&buffer ) > 0 ||
			fileSystem->ReadFile( "darkmod.txt", (void **)&buffer ) > 0 ) {
		const idStr text = buffer;
		fileSystem->FreeFile( buffer );
		title = Field( text, "Title:" );
		description = Field( text, "Description:" );
		authors = Field( text, "Author" );
	}
	const idDecl *decl = declManager->FindType( DECL_ENTITYDEF, "difficultyMenu", false );
	static const char *const names[3] = { "Easy", "Hard", "Expert" };
	for ( int i = 0; i < 3; i++ ) {
		const char *s = decl ? static_cast<const idDeclEntityDef *>( decl )->dict.GetString( va( "diff%ddefault", i ) ) : "";
		s = idStr::Icmpn( s, "#str_", 5 ) ? s : common->GetLanguageDict()->GetString( s );
		skills[i] = *s && *s != '#' ? s : names[i];
	}
	DC_MenuSound( "tdm_mainmenu_background_music", 2 );
}

// size: 1 is the height of the 48 point letters
float Width( const char *s, float size ) {
	float w = 0;
	for ( ; *s; s++ ) {
		w += font->fontInfoMedium.glyphs[(byte)*s].xSkip;
	}
	return w * size * font->fontInfoMedium.glyphScale;
}

// y is the base line
float Text( float x, float y, float size, const char *s, unsigned color ) {
	const float scale = size * font->fontInfoMedium.glyphScale;
	for ( ; *s; s++ ) {
		const glyphInfo_t &g = font->fontInfoMedium.glyphs[(byte)*s];
		if ( g.glyph && g.imageWidth > 0 && *s != ' ' ) {
			DC_Picture( g.glyph->GetName(), x, y - g.top * scale, g.imageWidth * scale, g.imageHeight * scale, g.s, g.t, g.s2, g.t2, color );
		}
		x += g.xSkip * scale;
	}
	return x;
}

void Centered( float y, float size, const char *s, unsigned color ) {
	Text( 320 - Width( s, size ) * 0.5f, y, size, s, color );
}

// at most lines lines of the given width
float Paragraph( float x, float y, float width, float size, float line, int lines, const char *s, unsigned color ) {
	while ( *s && lines-- > 0 ) {
		idStr row;
		const char *end = s, *p = s;
		while ( *p ) {
			while ( *p && *p != ' ' ) {
				p++;
			}
			idStr next( s, 0, p - s );
			if ( Width( next, size ) > width && row.Length() ) {
				break;
			}
			row = next;
			end = p;
			while ( *p == ' ' ) {
				p++;
			}
		}
		Text( x, y, size, row, color );
		y += line;
		for ( s = end; *s == ' '; s++ ) {
		}
	}
	return y;
}

const char *const homeItems[] = { "Start Mission", "Load Game", "Controls", "Options", "Credits" };

void Input( unsigned hit ) {
	const int count[] = { 5, 3, 1, 1, 5, 1, 1 };
	if ( hit ) {
		DC_MenuSound( "guisounds_menuclickup", 1 );
	}
	if ( page == LOADING ) {
		return;
	}
	int &row = page == START ? skill : item;
	if ( hit & CONT_DPAD_UP ) {
		row = ( row + count[page] - 1 ) % count[page];
	}
	if ( hit & CONT_DPAD_DOWN ) {
		row = ( row + 1 ) % count[page];
	}
	const int step = hit & CONT_DPAD_LEFT ? -1 : 1;
	if ( page == OPTIONS && !( hit & CONT_B ) && ( hit & ( CONT_A | CONT_START | CONT_DPAD_LEFT | CONT_DPAD_RIGHT ) ) ) {
		if ( item == 0 ) {
			DC_ToggleInvertLook( true );
		} else if ( item == 1 ) {
			DC_StickSpeed( step );
		} else if ( item == 2 ) {
			DC_ToggleKeyboardMouse( true );
		} else if ( item == 3 ) {
			DC_MouseSpeed( step );
		} else {
			DC_ToggleRumble( true );
		}
	} else if ( page != HOME && ( hit & CONT_B ) ) {
		DC_StoreSettings();
		item = 0;
		page = HOME;
	} else if ( hit & ( CONT_A | CONT_START ) ) {
		switch ( page ) {
			case HOME:
				page = item == 0 ? START : item == 1 ? LOAD : item == 2 ? CONTROLS : item == 3 ? OPTIONS : CREDITS;
				if ( page == LOAD ) {
					saved = DC_SavedGame();
				}
				item = 0;
				break;
			case START:
				cvarSystem->SetCVarInteger( "tdm_difficulty", skill );
				page = LOADING;
				load = false;
				break;
			case LOAD:
				page = saved ? LOADING : HOME;
				load = true;
				break;
			default:
				page = HOME;
				break;
		}
	}
}

void Row( int n, int active, float y, const char *s ) {
	Centered( y, n == active ? 0.42f : 0.36f, s, n == active ? RED : INK );
}
}

extern const char *const dc_tdmControls[13][2] = {
	{ "Stick", "Look" }, { "Y A X B", "Move, Y twice: run" }, { "R", "Attack, throw" },
	{ "L", "Tap: jump, climb   Hold: creep" }, { "Up", "Use, take, open" }, { "Down", "Crouch" },
	{ "Left, Right", "Lean" }, { "L + Left, Right", "Choose item" }, { "L + Up", "Use item" },
	{ "L + Down", "Next weapon" }, { "Start", "Menu, objectives" }, { NULL, NULL }, { NULL, NULL }
};

void DC_TdmMenu( unsigned buttons ) {
	static int frames;
	if ( !font ) {
		Start();
		page = HOME;
		previous = ~0u;
	}
	Input( buttons & ~previous );
	previous = buttons;
	DC_WaitGraphics();
	pvr_scene_begin();
	pvr_list_begin( PVR_LIST_TR_POLY );
	DC_PicturesBegin();
	DC_Picture( "guis/assets/mainmenu/background_empty", 0, 0, 640, 480, 0, 0, 1, 1, 0xffffffff );
	DC_Picture( "guis/assets/mainmenu/parchment_mainmenu", 30, 30, 580, 560, 0, 0, 1, 1, 0xffffffff );
	if ( page == LOADING ) {
		Centered( 250, 0.5f, title, INK );
		Centered( 300, 0.4f, "Loading", RED );
	} else if ( page == HOME ) {
		Centered( 208, 0.34f, title, FADED );
		for ( int i = 0; i < 5; i++ ) {
			Row( i, item, 248 + i * 34, homeItems[i] );
		}
	} else if ( page == START ) {
		const float y = Paragraph( 80, 212, 480, 0.26f, 20, 5, description, INK );
		for ( int i = 0; i < 3; i++ ) {
			Row( i, skill, Max( y + 24, 262.0f ) + i * 34, skills[i] );
		}
	} else if ( page == LOAD ) {
		Centered( 250, 0.36f, saved ? "Load this game?" : "No saved game on a memory card", INK );
		Centered( 300, 0.36f, saved ? saved : "", RED );
	} else if ( page == CONTROLS ) {
		for ( int i = 0; i < 13 && dc_tdmControls[i][0]; i++ ) {
			Text( 90, 196 + i * 18, 0.24f, dc_tdmControls[i][0], RED );
			Text( 260, 196 + i * 18, 0.24f, dc_tdmControls[i][1], INK );
		}
	} else if ( page == OPTIONS ) {
		Row( 0, item, 226, DC_ToggleInvertLook( false ) ? "Invert look: on" : "Invert look: off" );
		Row( 1, item, 260, va( "Stick speed: %d", DC_StickSpeed( 0 ) ) );
		Row( 2, item, 294, DC_ToggleKeyboardMouse( false ) ? "Keyboard and mouse: on" : "Keyboard and mouse: off" );
		Row( 3, item, 328, va( "Mouse speed: %d", DC_MouseSpeed( 0 ) ) );
		Row( 4, item, 362, DC_ToggleRumble( false ) ? "Jump pack: on" : "Jump pack: off" );
	} else {
		const float y = Paragraph( 80, 206, 480, 0.26f, 20, 4, va( "%s: %s", title.c_str(), authors.c_str() ), INK );
		Paragraph( 80, y + 8, 480, 0.26f, 20, 3, "The Dark Mod 2.0 by Broken Glass Studios, www.thedarkmod.com. Game engine by id Software and dhewm3.", INK );
		Centered( y + 90, 0.32f, "Dreamcast Port by Pascal Papara", RED );
	}
	Centered( 455, 0.24f, page == HOME ? "Dreamcast Port by Pascal Papara" : page == LOADING ? "" : "A  Select     B  Back", PALE );
	pvr_list_finish();
	pvr_scene_finish();
	// the picture with "Loading" has to be on the screen first, with its textures
	frames = page == LOADING ? frames + 1 : 0;
	if ( frames == 4 ) {
		pvr_wait_render_done();
		Mem_Free( font );
		font = NULL;
		if ( load ) {
			DC_LoadGame();
			return;
		}
		idStr map = mission;
		char *buffer;
		if ( fileSystem->ReadFile( "startingmap.txt", (void **)&buffer ) > 0 ) {
			map = buffer;
			map.StripWhitespace();
			fileSystem->FreeFile( buffer );
		}
		DC_Command( va( "map %s\n", map.c_str() ) );
	}
}
#endif
