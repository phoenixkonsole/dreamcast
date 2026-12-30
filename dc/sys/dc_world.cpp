/*
===============================================================================

	Draws the running map with the PowerVR.

	The converter (tools/d3dc world.py, "convert.py render") splits areas,
	brush models and animated models into chunks and bakes the static light
	of the map into the vertices. Geometry and textures are kept in video
	memory only, the CPU reads the vertices from there through its cache;
	what was not used longest is dropped when space is needed.

===============================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "framework/DeclSkin.h"
#include "framework/DeclParticle.h"
#include "framework/Session.h"
#include "framework/Game.h"
#include "ui/UserInterface.h"
bool DC_PreloadGuisNow( void );				// ui/UserInterface.cpp
bool DC_PreloadGui( idUserInterface *gui );
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Model_local.h"
#include "cm/CollisionModel.h"

#include <kos/dbglog.h>
#include <dc/pvr.h>
#include <dc/matrix.h>
#include <arch/cache.h>
#include <arch/timer.h>

#include "dc_area.h"
#include "dc_world.h"
#include "dc_crash.h"
#ifdef DC_FRAMESTATS
#include "dc_discio.h"
#endif

extern const renderView_t *DC_PlayerView( void );	// game/Player.cpp
extern bool DC_TwoPlayers( void );		// the screen is split
extern int DC_PdaPlayer( void );			// has the screen alone
extern bool DC_CoopGame( void );		// also during cutscenes
#ifdef DC_TDM		// a thief works alone
bool DC_TwoPlayers( void ) { return false; }
bool DC_CoopGame( void ) { return false; }
int DC_PdaPlayer( void ) { return -1; }
void DC_JoinPartner( int ) { }
void DC_PlayerStatus( int, int status[4] ) { memset( status, 0, 4 * sizeof( int ) ); }
#endif
extern idRenderWorld *gameRenderWorld;

static idCVar r_dcWorldLight( "r_dcWorldLight", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "the flashlight and muzzle flashes light the map" );
static idCVar r_dcGuiRecords( "r_dcGuiRecords", "1", CVAR_RENDERER | CVAR_BOOL, "evaluate the GUIs of the world only a few times a second" );
static idCVar r_dcSmall( "r_dcSmall", "10", CVAR_RENDERER | CVAR_FLOAT, "two players: things with a smaller radius in pixels are left out, 0 = none" );
idCVar r_dcCoarse( "r_dcCoarse", "1.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "characters are drawn with fewer triangles when that is off by at most so many pixels" );
static idCVar r_dcBump( "r_dcBump", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "that light shows the relief of the surfaces" );

static void MakeDecals( idRenderWorldLocal *world );

namespace {

void DrawArea( idRenderWorldLocal *world, int n );

struct WoundPart;
void DrawWound( const byte *blob, const WoundPart &part, const idRenderEntityLocal *e );
void MakeWounds( const idRenderEntityLocal *e );
void NoteWounds( const idRenderEntityLocal *e, unsigned model, const byte *blob, int first, int num );
extern int numHits;

const int	MAX_CHUNK_VERTS = 120;
const float	NEAR_Z = 2.0f;
const int	LOAD_PER_FRAME = 256 * 1024;	// after the first frame of a map
const int	MAX_BLOBS = 160;
const int	MAX_TEXTURES = 320;
const int	MAX_LIGHTS = 4;

enum { OPAQUE_MODE, PUNCH, BLEND, ADD, FILTER, DARKEN, GLASS, SKY };
// BLACK: only the alpha of the texture counts, MOVING: see Animate
enum { FULLBRIGHT = 1, TWOSIDED = 2, BLACK = 4, MOVING = 8 };

// ----------------------------------------------------------- file formats

struct Entry { unsigned hash, offset, size; };

struct Material {
	unsigned	hash, texture, glow;
	byte		mode : 4, glowMode : 4, flags : 4, glowFlags : 4;
	unsigned short bump;		// index in bumps + 1, 0: none. SKY: of the first of six sides, 0: the sky of the map
};

struct Chunk {
	float			origin[3];
	short			extent[3];
	unsigned short	material;
	byte			numVerts, numCoarse;		// see CoarseChunk
	unsigned short	stripBytes;
	unsigned		data;
	unsigned		numTris : 11, more : 1, lamp0 : 10, lamp1 : 10;	// lamp: number + 1
};

// a light of the map that flickers or is switched
struct Lamp {
	unsigned		hash;			// name of the entity
	float			tint[3];
	float			color[3];		// now, or when it was last here
	short			def;			// index in idRenderWorldLocal::lightDefs
	unsigned short	frame;			// of color
};

struct Vertex { short xyz[3]; byte layer[2]; short st[2]; unsigned color; };

struct SkinChunk {
	unsigned short	material, numVerts, stripBytes, numTris;
	unsigned		verts, weights, strips, name;
	float			scale;
	unsigned		pad;
};

struct SkinVertex { short st[2]; signed char normal[3]; byte numWeights; unsigned short joint, along; };	// along: where s grows
struct SkinWeight { short xyz[3]; unsigned short bias, joint, pad; };

static_assert( sizeof( Chunk ) == 32 && sizeof( Vertex ) == 16 && sizeof( SkinChunk ) == 32 &&
	sizeof( SkinVertex ) == 12 && sizeof( SkinWeight ) == 12 && sizeof( Material ) == 16 && sizeof( Lamp ) == 32, "layout of world.py" );

// --------------------------------------------------------------- resources

struct Container {
	idFile *	file;
	Entry *		entries;
	int			num;
};

struct Resource {
	unsigned	key;		// 0: free
	pvr_ptr_t	mem;		// NULL: could not be read, not tried again
	int			size;
	int			lastUsed;
	pvr_ptr_t	base;		// textures: start of the code book
	int			format;
	short		side;
	byte		grid;		// grid x grid pictures of a strip, 0: a plain one
	mutable bool sharp;		// in a GUI: stays as it is
};

Container	mapFile, modelFile;
idFile *	textureFile;
Material *	materials;
int			numMaterials;
unsigned *	bumps;				// normal maps in textures.dcp
int			numBumps;
struct ImageEntry { unsigned hash, offset; };
ImageEntry *	images;			// textures by image name, for GUIs
int			numImages;
Resource	blobs[MAX_BLOBS], textures[MAX_TEXTURES];
idList<short> materialOfDecl;	// index of the decl to index in materials, -2: not looked up
idList<short> declOfMaterial;	// the other way, empty: not looked up
short *		brokenMaterial;		// what a material becomes with parm7, -1: nothing else
int			skySeen;			// material of the sky in view, -1: none
idStr		mapName;
Lamp *		lamps;
int			numLamps, lampTime;
idStr		lampsOf;			// the map of lamps, without the segment
int			frame, firstFrame;
int			loadBudget;
bool		missing;			// something did not get loaded in this frame
int			videoWanted;		// bytes that found no place in the video memory

unsigned HashName( const char *s ) {
	unsigned h = 0x811C9DC5u;
	for ( ; *s; s++ ) {
		h = ( h ^ (byte)idStr::ToLower( *s ) ) * 0x01000193u;
	}
	return h;
}

void CloseContainer( Container &c ) {
	if ( c.file ) {
		fileSystem->CloseFile( c.file );
	}
	Mem_Free( c.entries );
	c.file = NULL;
	c.entries = NULL;
	c.num = 0;
}

bool OpenContainer( Container &c, const char *name ) {
	char magic[4];
	CloseContainer( c );
	c.file = fileSystem->OpenFileRead( name );
	if ( !c.file ) {
		return false;
	}
	if ( c.file->Read( magic, 4 ) != 4 || memcmp( magic, "DCW1", 4 ) || c.file->Read( &c.num, 4 ) != 4 || c.num < 0 || c.num > 8192 ) {
		common->Warning( "%s is damaged", name );
		c.num = 0;
		CloseContainer( c );
		return false;
	}
	c.entries = (Entry *)Mem_Alloc( c.num * sizeof( Entry ) + 4 );
	if ( c.file->Read( c.entries, c.num * sizeof( Entry ) ) != c.num * (int)sizeof( Entry ) ) {
		CloseContainer( c );
		return false;
	}
	return true;
}

template<class T>
const T *Find( const T *list, int num, unsigned hash ) {
	int lo = 0, hi = num;
	while ( lo < hi ) {
		int mid = ( lo + hi ) >> 1;
		if ( list[mid].hash < hash ) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo < num && list[lo].hash == hash ? &list[lo] : NULL;
}

// Double vision and the smear of the berserk mode, as on the PC: the view goes
// into a texture, that one onto the screen. The game asks for it while it draws,
// so the first frame of an effect is still without. Two textures, because
// berserk mixes the frame before into the new one.
struct {
	pvr_ptr_t	mem[2];
	int			width, height;	// 640 x 480, 512 x 480 or 512 x 256
	int			turn;			// the one for this frame
	bool		wanted;			// by the last frame
	bool		both;			// berserk too
	bool		before;			// the other one has the last frame
	bool		game;			// for the game, not only for the haze
	int			lastUsed;
} screen;

void FreeScreen() {
	for ( pvr_ptr_t &m : screen.mem ) {
		if ( m ) {
			pvr_mem_free( m );
			m = NULL;
		}
	}
	screen.before = false;
}

// The PVR may still draw the previous frame, so its resources stay.
bool DropOldest( void ) {
	if ( screen.mem[0] && screen.lastUsed < frame - 2 ) {
		FreeScreen();
		return true;
	}
	Resource *oldest = NULL;
	for ( int pass = 0; pass < 2; pass++ ) {
		Resource *list = pass ? textures : blobs;
		int num = pass ? MAX_TEXTURES : MAX_BLOBS;
		for ( int i = 0; i < num; i++ ) {
			if ( list[i].mem && list[i].lastUsed < frame - 2 && ( !oldest || list[i].lastUsed < oldest->lastUsed ) ) {
				oldest = &list[i];
			}
		}
	}
	if ( !oldest ) {
		return false;
	}
	pvr_mem_free( oldest->mem );
	memset( oldest, 0, sizeof( *oldest ) );
	return true;
}

#ifdef DC_FRAMESTATS
int			statNoVideo, statNoVideoSize;

// what of the video memory the last two frames needed
void ReportVideo() {
	int bytes[2][2] = { }, num[2][2] = { };
	for ( int pass = 0; pass < 2; pass++ ) {
		const Resource *list = pass ? textures : blobs;
		for ( int i = 0; i < ( pass ? MAX_TEXTURES : MAX_BLOBS ); i++ ) {
			if ( list[i].mem ) {
				const int old = list[i].lastUsed < frame - 2;
				bytes[pass][old] += list[i].size;
				num[pass][old]++;
			}
		}
	}
	common->Printf( "[STATS] video: geometry %d KB (%d) and %d KB (%d) unused, textures %d KB (%d) and %d KB (%d) unused, %d KB free, %d times none for the last %d bytes\n",
		bytes[0][0] >> 10, num[0][0], bytes[0][1] >> 10, num[0][1], bytes[1][0] >> 10, num[1][0], bytes[1][1] >> 10, num[1][1],
		(int)( pvr_mem_available() >> 10 ), statNoVideo, statNoVideoSize );
	statNoVideo = 0;
}
#endif

pvr_ptr_t AllocVideo( int size ) {
	pvr_ptr_t mem;
	// Full is nothing special here. KOS writes a line for it each time, 6 ms
	// where the serial port is on.
	dbglog_set_level( DBG_CRITICAL );
	while ( !( mem = pvr_mem_malloc( size ) ) && DropOldest() ) {
	}
	dbglog_set_level( DBG_INFO );
#ifdef DC_FRAMESTATS
	if ( !mem ) {
		statNoVideo++;
		statNoVideoSize = size;
	}
#endif
	return mem;
}

// Reads size bytes at the position of the file. size is a multiple of 32.
bool ReadToVideo( idFile *f, pvr_ptr_t dst, int size ) {
	static byte buffer[4096] __attribute__( ( aligned( 32 ) ) );
	for ( int pos = 0; pos < size; ) {
		int n = Min( size - pos, (int)sizeof( buffer ) );
		if ( f->Read( buffer, n ) != n ) {
			return false;
		}
		pvr_txr_load( buffer, (byte *)dst + pos, n );
		pos += n;
	}
	return true;
}

Resource *Slot( Resource *list, int num, unsigned key, bool &found ) {
	Resource *slot = NULL;
	int start = ( key * 2654435761u ) >> 16;
	found = false;
	// no early end at a free slot: dropping leaves holes
	for ( int i = 0; i < num; i++ ) {
		Resource &r = list[( start + i ) % num];
		if ( r.key == key ) {
			found = true;
			return &r;
		}
		if ( !slot && !r.key ) {
			slot = &r;
		}
	}
	if ( slot ) {
		return slot;
	}
	for ( int i = 0; i < num; i++ ) {
		if ( list[i].lastUsed < frame - 2 && ( !slot || list[i].lastUsed < slot->lastUsed ) ) {
			slot = &list[i];
		}
	}
	if ( slot ) {
		if ( slot->mem ) {
			pvr_mem_free( slot->mem );
		}
		memset( slot, 0, sizeof( *slot ) );
	}
	return slot;
}

// The CPU reads video memory through its cache: whole lines at once
// instead of single words.
const byte *Cached( pvr_ptr_t p ) {
	return (const byte *)( (uintptr_t)p & ~0x20000000u );
}

const byte *Blob( Container &c, unsigned hash ) {
	const Entry *e = Find( c.entries, c.num, hash );
	bool found;
	if ( !e ) {
		return NULL;
	}
	Resource *r = Slot( blobs, MAX_BLOBS, hash, found );
	if ( !r ) {
		missing = true;
		return NULL;
	}
	if ( !found ) {
		if ( loadBudget <= 0 ) {
			missing = true;
			return NULL;
		}
		loadBudget -= e->size;
		pvr_ptr_t mem = AllocVideo( e->size );
		if ( !mem ) {
			videoWanted += e->size;
			missing = true;
			return NULL;
		}
		if ( c.file->Seek( e->offset, FS_SEEK_SET ) != 0 || !ReadToVideo( c.file, mem, e->size ) ) {
			common->Warning( "world geometry: read error" );
			pvr_mem_free( mem );
			mem = NULL;
		} else {
			dcache_inval_range( (uintptr_t)Cached( mem ), e->size );
		}
		r->key = hash;
		r->mem = mem;
		r->size = e->size;
	}
	r->lastUsed = frame;
	return r->mem ? Cached( r->mem ) : NULL;
}

// DcTx files with VQ and mipmaps, see dc_vq.h
Resource *Texture( unsigned offset ) {
	struct { char magic[4]; unsigned size; byte version, extra, lastEntry, palette; unsigned short w, h; unsigned type, pad[3]; } head;
	bool found;
	if ( !offset || !textureFile ) {
		return NULL;
	}
	Resource *r = Slot( textures, MAX_TEXTURES, offset, found );
	if ( !r ) {
		missing = true;
		return NULL;
	}
	if ( !found ) {
		if ( loadBudget <= 0 ) {
			missing = true;
			return NULL;
		}
		if ( textureFile->Seek( offset, FS_SEEK_SET ) != 0 || textureFile->Read( &head, sizeof( head ) ) != sizeof( head ) ||
				memcmp( head.magic, "DcTx", 4 ) || head.size <= 32 || head.size > 0x100000 || head.type == 0 || ( head.size & 31 ) ||
				head.w != head.h || head.w < 8 || head.w > 1024 || !( head.type & 0x68000000u ) ) {
			common->Warning( "texture at %u is damaged", offset );
			r->key = offset;
			r->mem = NULL;
			r->lastUsed = frame;
			return NULL;
		}
		int size = head.size - 32;
		loadBudget -= size;
		pvr_ptr_t mem = AllocVideo( size );
		if ( !mem ) {
			videoWanted += size;
			missing = true;
			return NULL;
		}
		bool ok = ReadToVideo( textureFile, mem, size );
		r->key = offset;
		r->size = size;
		r->side = head.w;
		r->format = head.type & ( ( 7u << 27 ) | ( 1u << 31 ) | ( 1u << 30 ) );
		// a small code book is stored without its unused first entries
		r->base = (byte *)mem - ( 255 - head.lastEntry ) * 8;
		r->mem = mem;
		r->grid = head.pad[0] & 15;
		if ( !ok ) {
			pvr_mem_free( mem );
			r->mem = NULL;
		}
	}
	r->lastUsed = frame;
	return r->mem ? r : NULL;
}

// All that is in the video memory is in view and something still found no
// place, as in the hangar with two players: the largest textures lose their
// finest level. It is the last one in memory, nothing comes from the disc.
bool ShrinkTextures( int wanted ) {
	bool any = false;
	pvr_wait_render_done();
	for ( int turns = 0; wanted > 0 && turns < 16; turns++ ) {
		Resource *r = NULL;
		for ( Resource &t : textures ) {
			if ( t.mem && !t.sharp && !t.grid && t.side >= 128 && ( t.format & ( 3u << 30 ) ) == ( 3u << 30 ) && ( !r || t.size > r->size ) ) {
				r = &t;
			}
		}
		if ( !r ) {
			break;
		}
		const int side = r->side / 2, unused = (byte *)r->mem - (byte *)r->base;
		const int size = ( 2048 - unused + side * side / 3 + 1 + 31 ) & ~31;
		byte *copy = size < r->size ? (byte *)Mem_Alloc16( size ) : NULL;
		if ( !copy ) {
			break;
		}
		dcache_inval_range( (uintptr_t)Cached( r->mem ), size );
		memcpy( copy, Cached( r->mem ), size );
		pvr_mem_free( r->mem );
		r->mem = pvr_mem_malloc( size );
		if ( r->mem ) {
			pvr_txr_load( copy, r->mem, size );
			wanted -= r->size - size;
			r->base = (byte *)r->mem - unused;
			r->side = side;
			r->size = size;
		} else {
			memset( r, 0, sizeof( *r ) );
		}
		Mem_Free16( copy );
		any = true;
	}
	return any;
}

// stands in for a texture that is still on the disc
pvr_ptr_t DarkTexture( void ) {
	static pvr_ptr_t mem;
	if ( !mem && ( mem = AllocVideo( 8 * 8 * 2 ) ) != NULL ) {
		static unsigned short texels[64] __attribute__( ( aligned( 32 ) ) );
		for ( int i = 0; i < 64; i++ ) {
			texels[i] = 0x18e3;		// an eighth of white
		}
		pvr_txr_load( texels, mem, sizeof( texels ) );
	}
	return mem;
}

int MaterialIndex( const idMaterial *m ) {
	int i = m->Index();
	while ( materialOfDecl.Num() <= i ) {
		materialOfDecl.Append( -2 );
	}
	if ( materialOfDecl[i] == -2 ) {
		const Material *found = Find( materials, numMaterials, HashName( m->GetName() ) );
		materialOfDecl[i] = found ? found - materials : -1;
	}
	return materialOfDecl[i];
}

// -------------------------------------------------------------------- lists

// Opaque surfaces go to the PVR while the scene is walked. The other two
// lists are drawn afterwards from these notes.
struct Deferred {
	const byte *		blob;		// Chunk or SkinChunk, NULL: surface
	const void *		item;
	const idRenderEntityLocal *entity;
	short				material;
	byte				kind;		// 0 chunk, 1 skin, 2 surface, 3 GUI (blob: idUserInterface), 4 particles, 5 decal, 6 beam or sprite, 7 wound, 8 GUI on a weapon
	byte				glow : 1, fog : 7;	// index in fogs + 1
};

const int MAX_DEFERRED = 768;
Deferred deferred[2][MAX_DEFERRED];		// punch-through, translucent
int		numDeferred[2];

// ------------------------------------------------------------------- output

struct View {
	idVec3	origin;
	idMat3	axis;
	float	sx, sy;			// focal lengths in pixels
	idPlane	planes[4];
} view;

struct Rect { float x0, y0, x1, y1; };
const Rect	fullScreen = { 0.0f, 0.0f, 640.0f, 480.0f };
#ifdef DC_FRAMESTATS
idCVar r_dcCull( "r_dcCull", "1", CVAR_RENDERER | CVAR_BOOL, "leave out what doors hide and what is turned away" );
#endif
Rect		clipRect = fullScreen;		// triangles outside of it are not sent
idPlane		clipPlanes[4];				// what can be seen of the area drawn now

// A corner as the TA takes it, apart from this: x and y are not divided by w
// until Project, which puts the depth into w and notes in the last word, which
// the TA ignores, beyond which edges of the screen it is.
struct Out { unsigned flags; float x, y, w, u, v; unsigned color; int out; };
static_assert( sizeof( Out ) == sizeof( pvr_vertex_t ), "sent as it is" );

Out		work[MAX_CHUNK_VERTS + 8] __attribute__( ( aligned( 32 ) ) );
unsigned	brightColor;		// of surfaces without lighting

// Materials that change with the time or the entity, set by Animate for what is
// drawn next.
struct Animation {
	bool		matrix;
	byte		quads;			// 0, DFRM_SPRITE, DFRM_TUBE or DFRM_FLARE
	bool		colored;
	bool		vertexColor;	// of beams and sprites
	float		spread;			// of DFRM_FLARE
	unsigned	color;
	float		m[2][3];		// of the texture coordinates
} anim;
int		highlight;			// 0..256, what the player of The Dark Mod aims at
bool	twoSided;			// of the material: nothing is turned away
float	leastTurn;			// twice the pixels a triangle must have, see BalanceMemory

// What the frame takes of the vertex buffer. If it runs full the rest of the
// picture is missing on a Dreamcast, so what matters less stops earlier.
const int	FOR_WORLD = DC_VERTEX_MEMORY - 112 * 1024, FOR_ENTITIES = DC_VERTEX_MEMORY - 72 * 1024, FOR_EFFECTS = DC_VERTEX_MEMORY - 40 * 1024;
int		kept, keepAtMost;

// 60 bytes per piece of up to 6 triangles, 24 per triangle
ID_INLINE void Keep( int triangles ) {
	kept += triangles * 24 + 60;
	while ( triangles > 6 ) {
		kept += 60;
		triangles -= 6;
	}
}
float	depthScale;			// the weapon is drawn before the world
float	sceneDepth = 1.0f;	// and the room with the sky far behind it
int		statTris, statGuis;
#ifdef DC_FRAMESTATS		// where the time goes: the parts must not nest
enum { PART_MAP, PART_SKIN, PART_MODEL, PART_GUI, PART_PARTICLES, NUM_PARTS };
int			statPart[NUM_PARTS], statPartNum[NUM_PARTS];
struct PartTimer {
	const int		part;
	const uint64_t	begin;
	PartTimer( int p ) : part( p ), begin( timer_us_gettime64() ) { statPartNum[p]++; }
	~PartTimer() { statPart[part] += (int)( timer_us_gettime64() - begin ); }
};
#define TIME_PART( p ) PartTimer partTimer( p )
#else
#define TIME_PART( p )
#endif
int		statShadowTris, statLitTris, statLitFull, statLitMost;
bool	shadowsOn;			// in this frame
bool	receivesShadow;		// what is drawn now
bool	throwsShadow;		// the entity drawn now, see AddThing

#ifdef DC_FRAMESTATS
int			statSmall;
int		statBytes, statShadowUs, statLitUs, statLampUs, statLampVerts;
#endif

#ifdef DC_FRAMESTATS
// What the tile accelerator keeps of a frame: 24 bytes per corner and 12 per
// piece of up to 6 triangles, and in every tile a piece touches (here: its
// box) a word in a list. A list has blocks of 16 words, the last is a link.
unsigned short	statTiles[3][20 * 15];		// opaque, translucent, punch-through
int				statList;
bool			counting;		// takes a while: not in every frame

void CountCorner( float x, float y, bool last ) {
	static float px[2], py[2], x0, y0, x1, y1;
	static int corners, seen;
	if ( !corners ) {
		x0 = y0 = 1e9f;
		x1 = y1 = -1e9f;
	}
	if ( corners >= 2 ) {
		const float ax = Min3( px[0], px[1], x ), bx = Max3( px[0], px[1], x ), ay = Min3( py[0], py[1], y ), by = Max3( py[0], py[1], y );
		if ( ax < 640.0f && bx > 0.0f && ay < 480.0f && by > 0.0f ) {
			seen++;
			x0 = Min( x0, ax );
			x1 = Max( x1, bx );
			y0 = Min( y0, ay );
			y1 = Max( y1, by );
		}
	}
	px[corners & 1] = x;
	py[corners & 1] = y;
	corners++;
	if ( last || seen == 6 ) {
		if ( seen ) {
			statBytes += 60 + seen * 24;
			const int tx1 = Min( (int)x1 >> 5, 19 ), ty1 = Min( (int)y1 >> 5, 14 );
			for ( int ty = Max( (int)y0 >> 5, 0 ); ty <= ty1; ty++ ) {
				for ( int tx = Max( (int)x0 >> 5, 0 ); tx <= tx1; tx++ ) {
					statTiles[statList][ty * 20 + tx]++;
				}
			}
		}
		x0 = y0 = 1e9f;
		x1 = y1 = -1e9f;
		seen = 0;
		if ( last ) {
			corners = 0;
		}
	}
}

int CountBlocks() {
	int blocks = 0;
	for ( int l = 0; l < 3; l++ ) {
		for ( int i = 0; i < 300; i++ ) {
			blocks += Max( 0, ( statTiles[l][i] + 1 - 16 + 14 ) / 15 );
		}
	}
	memset( statTiles, 0, sizeof( statTiles ) );
	return blocks;
}
#endif

// The TA keeps every triangle that touches the picture, also what is turned
// away: only the renderer drops that. The vertex buffer has no room for it, so
// it does not go there.
ID_INLINE void Project( Out &o, float depth, const Rect &clip ) {
	float inv = o.w;
	__asm__( "fsrra %0" : "+f" ( inv ) );		// w is never negative here, and fdiv takes 12 cycles
	inv *= inv;
	const float x = o.x * inv, y = o.y * inv;
	int out;
	__asm__( "mov #0,%0\n"
			 "fcmp/gt %1,%3\n rotcl %0\n"
			 "fcmp/gt %2,%4\n rotcl %0\n"
			 "fcmp/gt %5,%1\n rotcl %0\n"
			 "fcmp/gt %6,%2\n rotcl %0" : "=&r" ( out ) : "f" ( x ), "f" ( y ), "f" ( clip.x0 ), "f" ( clip.y0 ), "f" ( clip.x1 ), "f" ( clip.y1 ) : "t" );
	o.x = x;
	o.y = y;
	o.w = inv * depth;
	o.out = out;
}

ID_INLINE float Turn( const Out &a, const Out &b, const Out &c ) {
	return ( b.x - a.x ) * ( c.y - a.y ) - ( b.y - a.y ) * ( c.x - a.x );
}

// While the view is drawn into a texture: from the 640 x 480 of the screen to
// its size, see ShowView
bool	scaled;
float	scaleX = 1.0f, scaleY = 1.0f, moveY;

// Two players, see DC_WorldFrame: which half of the screen is drawn. Either one
// is worked on as if it had the 640 x 480 for itself.
int		half = -1;

// BUMP: black, the colour of the corner is for the relief, see BumpColors
template<bool BUMP = false>
ID_INLINE void Emit( const Out &o, bool last ) {
#ifdef DC_FRAMESTATS
	if ( counting ) {
		CountCorner( o.x, o.y, last );
	}
#endif
	unsigned *to = (unsigned *)pvr_dr_target();
	const unsigned *from = (const unsigned *)&o;
	const unsigned f0 = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, f1 = from[1], f2 = from[2], f3 = from[3];
	to[0] = f0;
	to[1] = f1;
	to[2] = f2;
	to[3] = f3;
	if ( __builtin_expect( scaled, 0 ) ) {
		( (float *)to )[1] = o.x * scaleX;
		( (float *)to )[2] = o.y * scaleY + moveY;
	}
	const unsigned f4 = from[4], f5 = from[5], f6 = from[6];
	to[4] = f4;
	to[5] = f5;
	to[6] = BUMP ? 0 : f6;
	to[7] = BUMP ? f6 : from[0];		// only used if the header says so
	pvr_dr_commit( to );
}

unsigned LerpColor( unsigned a, unsigned b, float t ) {
	unsigned r = 0;
	for ( int s = 0; s < 32; s += 8 ) {
		int x = ( a >> s ) & 255, y = ( b >> s ) & 255;
		r |= (unsigned)( x + (int)( ( y - x ) * t ) ) << s;
	}
	return r;
}

Out Cut( const Out &a, const Out &b ) {
	const float t = ( NEAR_Z - a.w ) / ( b.w - a.w );
	Out o;
	o.x = a.x + ( b.x - a.x ) * t;
	o.y = a.y + ( b.y - a.y ) * t;
	o.w = NEAR_Z;
	o.u = a.u + ( b.u - a.u ) * t;
	o.v = a.v + ( b.v - a.v ) * t;
	o.color = LerpColor( a.color, b.color, t );
	o.flags = LerpColor( a.flags, b.flags, t );
	return o;
}

extern viewDef_t picView;

// --------------------------------------------------------------------- fog

// Fog lights as on the PC (RB_FogPass), but per corner: how far away it is and
// how deep below the upper side of the light. The colour of the corner gets
// weaker and the PVR adds the fog as the offset colour, so nothing is drawn
// twice. The offset colour waits in Out::flags.
struct Fog {
	const idRenderLightLocal *light;
	unsigned	color;
	float		perUnit;			// 255 at its distance
	float		height[4];			// from Out::x, y and w before the division, in texels of _fogEnter
	byte		enter[65];
};
const int	MAX_FOGS = 8;
Fog			fogs[MAX_FOGS * 2];		// of the map, then of the room with the sky
int			firstFog, numFogs;		// those that count now: from .. to
const Fog *	fog;					// of what is drawn now
enum { FOG_OVER, FOG_WEAKER, FOG_WHITE, FOG_BLENDED } fogMode;	// BLENDED: by the PVR
// The PVR blends the fog over a surface itself, from the alpha of the second
// colour, in one colour for the whole picture. Others are mixed by the CPU.
unsigned	blendedFog = ~0u;
int			blendedSeen;			// frame
idCVar r_dcFog( "r_dcFog", "1", CVAR_RENDERER | CVAR_BOOL, "draw fog lights" );

// FogFraction() of Image_init.cpp: the part of the way that is in the fog
float FogEnter( float viewHeight, float targetHeight ) {
	const float RAMP = 8.0f, DEEP = -30.0f;
	if ( targetHeight > 0.0f && viewHeight > 0.0f ) {
		return 0.0f;
	}
	if ( targetHeight < -RAMP && viewHeight < -RAMP ) {
		return 1.0f;
	}
	const float total = idMath::Fabs( targetHeight - viewHeight );
	if ( total == 0.0f ) {
		return -viewHeight / RAMP;
	}
	const float above = Max( Max( targetHeight, viewHeight ), 0.0f ), deepest = Min( viewHeight, targetHeight );
	const float top = Min( Max( viewHeight, targetHeight ), 0.0f ), bottom = Max( deepest, -RAMP );
	const float ramp = ( 1.0f + ( top + bottom ) * 0.5f / RAMP ) * ( top - bottom );
	const float deep = deepest / DEEP;
	if ( deep >= 1.0f ) {
		return 1.0f;
	}
	return ( total - above - ramp ) / total * ( 1.0f - deep ) + deep;
}

byte	fogTable[256];		// _fog: how dense it is over the distance

bool CulledBox( const idVec3 &center, const idVec3 &extents, const idPlane *planes = clipPlanes );

// those in view, from firstFog on
void FindFogs( const idRenderWorldLocal *world ) {
	numFogs = firstFog;
	fog = NULL;
	if ( !r_dcFog.GetBool() ) {
		return;
	}
	for ( int i = 0; i < world->lightDefs.Num() && numFogs < firstFog + MAX_FOGS; i++ ) {
		const idRenderLightLocal *l = world->lightDefs[i];
		if ( !l || !l->lightShader || !l->lightShader->IsFogLight() || l->lightShader->GetNumStages() < 1 || l->lightShader->GetNumRegisters() > 256 ) {
			continue;
		}
		const renderLight_t &p = l->parms;
		const float radius = p.lightRadius.Length();
		if ( p.pointLight && CulledBox( p.origin, idVec3( radius, radius, radius ), view.planes ) ) {
			continue;
		}
		static float evaluated[256];
		const float *regs = l->lightShader->ConstantRegisters();
		if ( !regs ) {
			l->lightShader->EvaluateRegisters( evaluated, p.shaderParms, &picView, p.referenceSound );
			regs = evaluated;
		}
		const int *color = l->lightShader->GetStage( 0 )->color.registers;
		Fog &f = fogs[numFogs];
		f.light = l;
		f.color = 0;
		for ( int k = 0; k < 3; k++ ) {
			f.color = f.color << 8 | idMath::ClampInt( 0, 255, (int)( regs[color[k]] * 255.0f ) );
		}
		f.perUnit = 255.0f / ( regs[color[3]] <= 1.0f ? DEFAULT_FOG_DISTANCE : regs[color[3]] );
		// the side its axis points to, "top" on lights that are not turned
		idPlane top = l->frustum[5];
		if ( p.pointLight ) {
			top.SetNormal( p.axis[2] );
			top.FitThroughPoint( p.origin + p.axis[2] * p.lightRadius.z );
		}
		const idVec3 normal = top.Normal() * ( 0.001f * FOG_ENTER_SIZE );
		const float viewer = top.Distance( view.origin ) * ( 0.001f * FOG_ENTER_SIZE );
		const float right = normal * view.axis[1] / view.sx, down = normal * view.axis[2] / view.sy;
		f.height[0] = -right;
		f.height[1] = -down;
		f.height[2] = normal * view.axis[0] + 320.0f * right + 240.0f * down;
		f.height[3] = viewer + 32.5f;
		for ( int k = 0; k <= 64; k++ ) {
			f.enter[k] = (byte)idMath::ClampInt( 0, 255, (int)( FogEnter( idMath::ClampFloat( -32.0f, 31.0f, viewer ), k - 32.0f ) * 255.0f ) );
		}
		if ( f.color == blendedFog ) {
			blendedSeen = frame;
		}
		numFogs++;
	}
	// not at once: the PVR may still draw the other half or the last picture
	if ( numFogs > firstFog && ( blendedFog == ~0u || blendedSeen < frame - 4 ) ) {
		blendedFog = fogs[firstFog].color;
		blendedSeen = frame;
		pvr_fog_vertex_color( ( blendedFog >> 16 ) * ( 1.0f / 255.0f ), ( blendedFog >> 8 & 255 ) * ( 1.0f / 255.0f ), ( blendedFog & 255 ) * ( 1.0f / 255.0f ) );
	}
	if ( numFogs > firstFog && !fogTable[255] ) {
		float left = 1.0f;
		for ( int i = 0; i < 256; i++, left *= 0.982f ) {
			fogTable[i] = (byte)( 255.0f * ( 1.0f - left ) );
		}
		fogTable[255] = 255;		// the edge of _fog is solid
	}
}

// The fog that reaches the box, the densest one of several. Index + 1, 0: none.
int FogAt( const idVec3 &center, const idVec3 &ext ) {
	int best = 0;
	float most = -1.0f;
	for ( int i = firstFog; i < numFogs; i++ ) {
		const renderLight_t &p = fogs[i].light->parms;
		if ( p.pointLight ) {
			const idVec3 d = center - p.origin;
			bool outside = false;
			for ( int k = 0; k < 3 && !outside; k++ ) {
				const idVec3 &a = p.axis[k];
				outside = idMath::Fabs( d * a ) > p.lightRadius[k] + idMath::Fabs( a.x ) * ext.x + idMath::Fabs( a.y ) * ext.y + idMath::Fabs( a.z ) * ext.z;
			}
			if ( outside ) {
				continue;
			}
		} else {
			bool outside = false;
			for ( int k = 0; k < 6 && !outside; k++ ) {
				const idPlane &a = fogs[i].light->frustum[k];
				outside = a.Distance( center ) > idMath::Fabs( a[0] ) * ext.x + idMath::Fabs( a[1] ) * ext.y + idMath::Fabs( a[2] ) * ext.z;
			}
			if ( outside ) {
				continue;
			}
		}
		if ( fogs[i].perUnit > most ) {
			most = fogs[i].perUnit;
			best = i + 1;
		}
	}
	return best;
}

// before their places on the screen are divided
__attribute__( ( optimize( "O2" ) ) ) void FogCorners( Out *o, int n ) {
	const Fog &f = *fog;
	const float a = f.height[0], b = f.height[1], c = f.height[2], d = f.height[3], perUnit = f.perUnit;
	const unsigned redBlue = fogMode == FOG_WHITE ? 0xff00ffu : f.color & 0xff00ffu, green = fogMode == FOG_WHITE ? 0xff00u : f.color & 0xff00u;
	const byte *enter = f.enter;
	if ( fogMode == FOG_BLENDED ) {
		for ( ; n > 0; n--, o++ ) {
			const float w = o->w;
			int far = (int)( w * perUnit ), high = (int)( o->x * a + o->y * b + w * c + d );
			far = far < 0 ? 0 : far > 255 ? 255 : far;
			high = high < 0 ? 0 : high > 64 ? 64 : high;
			o->flags = (unsigned)( fogTable[far] * enter[high] ) >> 8 << 24;
		}
		return;
	}
	for ( ; n > 0; n--, o++ ) {
		const float w = o->w;
		int far = (int)( w * perUnit ), high = (int)( o->x * a + o->y * b + w * c + d );
		far = far < 0 ? 0 : far > 255 ? 255 : far;
		high = high < 0 ? 0 : high > 64 ? 64 : high;
		unsigned amount = fogTable[far] * enter[high] >> 8;
		amount += amount >> 7;
		if ( !amount ) {
			o->flags = 0;
			continue;
		}
		const unsigned rest = 256 - amount, color = o->color;
		o->color = ( color & 0xff000000u ) | ( ( ( color & 0xff00ffu ) * rest >> 8 ) & 0xff00ffu ) | ( ( ( color & 0xff00u ) * rest >> 8 ) & 0xff00u );
		o->flags = fogMode == FOG_WEAKER ? 0 : ( ( redBlue * amount >> 8 ) & 0xff00ffu ) | ( ( green * amount >> 8 ) & 0xff00u );
	}
}

// one triangle that may cross the near plane, keeps the winding
template<bool BUMP = false>
__attribute__( ( optimize( "O2" ) ) ) void EmitClipped( const Out &a, const Out &b, const Out &c ) {
	// half of them end here, before anything is divided or copied
	if ( !twoSided && a.x * ( b.y * c.w - c.y * b.w ) + a.y * ( c.x * b.w - b.x * c.w ) + a.w * ( b.x * c.y - c.x * b.y ) <= 0.0f ) {
		return;
	}
	if ( a.w >= NEAR_Z && b.w >= NEAR_Z && c.w >= NEAR_Z ) {
		Out p[3] = { a, b, c };
		const float depth = depthScale * DC_WORLD_DEPTH;
		Project( p[0], depth, clipRect );
		Project( p[1], depth, clipRect );
		Project( p[2], depth, clipRect );
		if ( ( p[0].out & p[1].out & p[2].out ) || ( !twoSided && Turn( p[0], p[1], p[2] ) <= leastTurn ) ) {
			return;
		}
		Keep( 1 );
		Emit<BUMP>( p[0], false );
		Emit<BUMP>( p[1], false );
		Emit<BUMP>( p[2], true );
		return;
	}
	const Out *in[3] = { &a, &b, &c };
	Out poly[4];
	int n = 0;
	for ( int i = 0; i < 3; i++ ) {
		const Out &p = *in[i], &q = *in[( i + 1 ) % 3];
		if ( p.w >= NEAR_Z ) {
			poly[n++] = p;
		}
		if ( ( p.w >= NEAR_Z ) != ( q.w >= NEAR_Z ) ) {
			poly[n++] = Cut( p, q );
		}
	}
	if ( n < 3 ) {
		return;
	}
	int out = 15;
	for ( int i = 0; i < n; i++ ) {
		Project( poly[i], depthScale * DC_WORLD_DEPTH, clipRect );
		out &= poly[i].out;
	}
	if ( out ) {
		return;
	}
	Keep( n - 2 );
	Emit<BUMP>( poly[0], false );
	Emit<BUMP>( poly[1], false );
	if ( n == 4 ) {
		Emit<BUMP>( poly[3], false );
	}
	Emit<BUMP>( poly[2], true );
}

const int	BEHIND = 16;			// beside the four sides in Out::out
Out			ahead[MAX_CHUNK_VERTS + 8] __attribute__( ( aligned( 32 ) ) );	// on the screen, work[] stays

// All strips from at[]. CUT: with corners behind the viewer, those triangles
// come from work[]. Two edges give the side a triangle shows, and the second is
// the first of the next triangle.
template<bool CUT>
ID_INLINE void SendStrips( const byte *s, const byte *end, const Out *at, const bool whole ) {
	const bool both = twoSided;
	const float least = both ? -1e30f : leastTurn;
	while ( s < end ) {
		const int n = *s++;
		const byte *stop = s + n;
		if ( n < 3 || stop > end ) {
			return;
		}
		const Out *a = &at[*s++], *b = &at[*s++];
		int outA = a->out, outB = b->out;
		float bx = b->x, by = b->y, ex = bx - a->x, ey = by - a->y;
		float side = 1.0f;				// every other one is the other way round
		const Out *waiting = NULL;		// not sent yet, may be the last of its piece
		const byte *first = s;
		do {
			const Out *c = &at[*s++];
			const float cx = c->x, cy = c->y, fx = cx - bx, fy = cy - by;
			const int outC = c->out;
			bool seen = !( outA & outB & outC );
			const bool cut = CUT && ( ( outA | outB | outC ) & BEHIND );
			if ( !cut ) {
				seen &= ( ex * fy - ey * fx ) * side > least || whole;
			}
			if ( seen && !cut ) {
				if ( !waiting ) {
					Emit( *a, false );
					first = s;
				}
				Emit( *b, false );
				waiting = c;
			} else {
				if ( waiting ) {
					Emit( *waiting, true );
					waiting = NULL;
					Keep( (int)( s - first ) );
				}
				if ( CUT && seen ) {			// through the plane before the viewer
					if ( side < 0.0f ) {
						EmitClipped( work[s[-2]], work[s[-3]], work[s[-1]] );
					} else {
						EmitClipped( work[s[-3]], work[s[-2]], work[s[-1]] );
					}
				}
			}
			a = b;
			b = c;
			outA = outB;
			outB = outC;
			bx = cx;
			by = cy;
			ex = fx;
			ey = fy;
			side = -side;
		} while ( s < stop );
		if ( waiting ) {
			Emit( *waiting, true );
			Keep( (int)( s + 1 - first ) );
		}
	}
}

// of the first corners of work
__attribute__( ( optimize( "O2" ) ) ) void EmitStrips( const byte *s, int bytes, int corners, bool clip ) {
	const byte *end = s + bytes;
#ifdef DC_FRAMESTATS
	const bool whole = !r_dcCull.GetBool();		// for the hardware to cull
#else
	const bool whole = false;
#endif
	if ( fog ) {
		FogCorners( work, corners );
	}
	const float depth = depthScale * DC_WORLD_DEPTH;
	const Rect rect = clipRect;
	const Out *at = work;
	int out = BEHIND | 15;
	if ( !clip ) {
		for ( int i = 0; i < corners; i++ ) {
			Project( work[i], depth, rect );
			out &= work[i].out;
		}
	} else {
		at = ahead;
		for ( int i = 0; i < corners; i++ ) {
			if ( work[i].w >= NEAR_Z ) {
				ahead[i] = work[i];
				Project( ahead[i], depth, rect );
			} else {
				ahead[i].out = BEHIND;
			}
			out &= ahead[i].out;
		}
	}
	if ( out ) {
		return;				// beside the picture
	}
	if ( clip ) {
		SendStrips<true>( s, end, at, whole );
	} else {
		SendStrips<false>( s, end, at, whole );
	}
}

matrix_t	modelMatrix __attribute__( ( aligned( 8 ) ) );	// what LoadMatrix left in the SH4
int			modelMatrixes;			// counts them

// Loads the matrix from model space to screen x * w, screen y * w, w.
void LoadMatrix( const idVec3 &origin, const idMat3 &axis, float scale ) {
	matrix_t m __attribute__( ( aligned( 8 ) ) );
	const idVec3 d = origin - view.origin;
	for ( int i = 0; i < 4; i++ ) {
		const idVec3 &v = i < 3 ? axis[i] : d;
		const float s = i < 3 ? scale : 1.0f;
		const float z = ( v * view.axis[0] ) * s;
		m[i][0] = 320.0f * z - view.sx * s * ( v * view.axis[1] );
		m[i][1] = 240.0f * z - view.sy * s * ( v * view.axis[2] );
		m[i][2] = z;
		m[i][3] = 0.0f;
	}
	mat_load( &m );
	memcpy( &modelMatrix, &m, sizeof( m ) );
	modelMatrixes++;
}

// The lists of the PVR come one after the other: the opaque one is closed by
// the first translucent polygon.
bool	translucentOpen;
void	(*overlayFn)();
void	DrawShadows( void );
void	SetEntityMatrix( const idRenderEntityLocal *e );

void OpenTranslucent( void ) {
	if ( !translucentOpen ) {
		if ( overlayFn ) {
			overlayFn();
		}
		pvr_list_finish();
#ifdef DC_FRAMESTATS
		const uint64_t begin = timer_us_gettime64();
#endif
		DrawShadows();
#ifdef DC_FRAMESTATS
		statShadowUs += (int)( timer_us_gettime64() - begin );
#endif
		pvr_list_begin( PVR_LIST_TR_POLY );
		translucentOpen = true;
#ifdef DC_FRAMESTATS
		statList = 1;
#endif
	}
}

// The opaque list leaves 0 in the alpha of the picture where a chunk of the map
// is: DrawLit puts the relief there.
unsigned	chunkAlpha;
bool		clampTexture;		// SubmitHeader: do not repeat it
enum { NOT_LIT, LIT, LIT_RELIEF } litPass;		// LIT_RELIEF: times the alpha of the picture

// A picture has a thousand of them, nearly all as in the last one.
struct Header {
	pvr_poly_hdr_t	hdr;
	unsigned		texture, format, state;		// what it depends on; state 0: free
	int				side;
};
Header		headers[256] __attribute__( ( aligned( 32 ) ) );

bool SubmitHeader( const Material &m, bool glow, pvr_list_t list ) {
	const int mode = glow ? m.glowMode : m.mode;
	const int flags = glow ? m.glowFlags : m.flags;
	const Resource *t = Texture( glow ? m.glow : m.texture );
	pvr_ptr_t dark = NULL;
	if ( !t ) {
		if ( glow || mode != OPAQUE_MODE ) {
			return false;
		}
		// Not loaded yet: dark for a few frames. Without a texture the light
		// alone would show, nearly white.
		dark = DarkTexture();
		if ( !dark ) {
			return false;
		}
	}
	chunkAlpha = list == PVR_LIST_OP_POLY ? 0 : 0xff000000u;
	twoSided = ( flags & TWOSIDED ) != 0;
	bool culls = false;			// the PVR
#ifdef DC_FRAMESTATS
	if ( !r_dcCull.GetBool() && !twoSided ) {
		twoSided = culls = true;
	}
#endif
	const bool shaded = list == PVR_LIST_OP_POLY && shadowsOn && receivesShadow && !( flags & FULLBRIGHT );
	const bool fogged = fog && !litPass;
	if ( fogged ) {
		fogMode = mode == ADD || mode == DARKEN || mode == GLASS ? FOG_WEAKER : mode == FILTER ? FOG_WHITE : fog->color == blendedFog ? FOG_BLENDED : FOG_OVER;
	}
	brightColor = mode == GLASS ? 0xff202c34u : flags & BLACK ? 0xff000000u : 0xffffffffu;

	const unsigned texture = (unsigned)(uintptr_t)( t ? t->base : dark ), format = t ? t->format : 0;
	const int side = t ? t->side : 8;
	const unsigned state = 1u << 31 | list << 16 | mode << 12 | (int)litPass << 8 | ( fogged ? (int)fogMode + 1 : 0 ) << 4 | shaded << 3 | clampTexture << 2 | culls << 1;
	Header &h = headers[( ( texture ^ state ^ state >> 13 ) * 2654435761u ) >> 24];
	if ( h.state == state && h.texture == texture && h.format == format && h.side == side ) {
		pvr_prim( &h.hdr, sizeof( h.hdr ) );
		return true;
	}
	h.state = state;
	h.texture = texture;
	h.format = format;
	h.side = side;

	pvr_poly_cxt_t ctx;
	if ( !t ) {
		pvr_poly_cxt_txr( &ctx, list, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED, 8, 8, dark, PVR_FILTER_NONE );
	} else {
		pvr_poly_cxt_txr( &ctx, list, t->format & ~( 1u << 31 ), t->side, t->side, t->base, PVR_FILTER_BILINEAR );
		ctx.txr.mipmap = ( (unsigned)t->format >> 31 ) != 0;
	}
	if ( clampTexture ) {
		ctx.txr.uv_clamp = PVR_UVCLAMP_UV;
	}
	// what is turned away does not come this far
	ctx.gen.culling = culls ? PVR_CULLING_CCW : PVR_CULLING_NONE;
	if ( list == PVR_LIST_OP_POLY ) {
		ctx.gen.alpha = PVR_ALPHA_ENABLE;
		ctx.txr.env = PVR_TXRENV_MODULATEALPHA;
	}
	if ( shaded ) {
		ctx.fmt.modifier = true;
		ctx.gen.modifier_mode = false;		// darker inside of the volumes
	}
	if ( list == PVR_LIST_TR_POLY ) {
		ctx.depth.write = PVR_DEPTHWRITE_DISABLE;
		if ( mode == ADD ) {
			ctx.txr.env = litPass ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE;
			ctx.blend.src = litPass == LIT_RELIEF ? PVR_BLEND_DESTALPHA : PVR_BLEND_ONE;
			ctx.blend.dst = PVR_BLEND_ONE;
		} else if ( mode == FILTER ) {
			ctx.txr.env = PVR_TXRENV_MODULATE;
			ctx.blend.src = PVR_BLEND_DESTCOLOR;
			ctx.blend.dst = PVR_BLEND_ZERO;
		} else if ( mode == DARKEN ) {
			ctx.txr.env = PVR_TXRENV_MODULATE;
			ctx.blend.src = PVR_BLEND_ZERO;
			ctx.blend.dst = PVR_BLEND_INVDESTCOLOR;		// "destination" is the source here
		} else if ( mode == GLASS ) {
			ctx.blend.src = PVR_BLEND_SRCALPHA;
			ctx.blend.dst = PVR_BLEND_ONE;
		}
	}
	if ( fogged ) {
		if ( fogMode == FOG_BLENDED ) {
			ctx.gen.fog_type = PVR_FOG_VERTEX;
		}
		if ( fogMode != FOG_WEAKER ) {
			ctx.gen.specular = PVR_SPECULAR_ENABLE;
		}
	}
	pvr_poly_compile( &h.hdr, &ctx );
	pvr_prim( &h.hdr, sizeof( h.hdr ) );
	return true;
}

// adds how bright each texel is to the alpha of the picture
void NormalMapHeader( const Resource *t ) {
	pvr_poly_cxt_t ctx;
	pvr_poly_hdr_t hdr;
	// The PVR cannot filter normal maps.
	pvr_poly_cxt_txr( &ctx, PVR_LIST_TR_POLY, t->format & ~( 1u << 31 ), t->side, t->side, t->base, PVR_FILTER_NONE );
	ctx.txr.mipmap = ( (unsigned)t->format >> 31 ) != 0;
	ctx.txr.env = PVR_TXRENV_MODULATE;
	ctx.gen.specular = PVR_SPECULAR_ENABLE;
	ctx.gen.culling = PVR_CULLING_NONE;
	ctx.depth.write = PVR_DEPTHWRITE_DISABLE;
	ctx.blend.src = PVR_BLEND_ONE;
	ctx.blend.dst = PVR_BLEND_ONE;
	pvr_poly_compile( &hdr, &ctx );
	pvr_prim( &hdr, sizeof( hdr ) );
}

int ListOf( int mode ) {
	return mode == OPAQUE_MODE ? -1 : mode == PUNCH ? 0 : 1;
}

void Defer( int list, int kind, const byte *blob, const void *item, const idRenderEntityLocal *entity, int material, bool glow ) {
	if ( numDeferred[list] < MAX_DEFERRED ) {
		Deferred &d = deferred[list][numDeferred[list]++];
		d.blob = blob;
		d.item = item;
		d.entity = entity;
		d.material = material;
		d.kind = kind;
		d.glow = glow;
		d.fog = fog ? (int)( fog - fogs ) + 1 : 0;
	}
}

// ------------------------------------------------------------------- lights


// what the material of the light makes of its colour now, 1 = full
const idVec3 &LightColor( idRenderLightLocal *l ) {
	if ( l->dcColorFrame == frame ) {
		return l->dcColor;
	}
	l->dcColorFrame = frame;
	const float *parms = l->parms.shaderParms;
	l->dcColor.Set( parms[0], parms[1], parms[2] );
	const idMaterial *m = l->lightShader;
	if ( !m || l->dcColor.Compare( vec3_origin ) || m->GetNumRegisters() > 256 || m->GetNumStages() < 1 ) {
		return l->dcColor;
	}
	static float evaluated[256];
	const float *regs = m->ConstantRegisters();
	const bool constant = regs != NULL;
	if ( !constant ) {
		m->EvaluateRegisters( evaluated, parms, &picView, l->parms.referenceSound );
		regs = evaluated;
	}
	for ( int i = 0; i < m->GetNumStages(); i++ ) {
		const shaderStage_t &s = *m->GetStage( i );
		if ( regs[s.conditionRegister] == 0.0f ) {
			continue;
		}
		const idVec3 c( regs[s.color.registers[0]], regs[s.color.registers[1]], regs[s.color.registers[2]] );
		if ( !constant || c.Compare( vec3_origin ) ) {
			l->dcColor.Set( Max( c.x, 0.0f ), Max( c.y, 0.0f ), Max( c.z, 0.0f ) );
		}
		return l->dcColor;
	}
	l->dcColor.Zero();
	return l->dcColor;
}

void LoadLamps( const idStr &map ) {
	Mem_Free( lamps );
	lamps = NULL;
	numLamps = 0;
	lampTime = 0;
	lampsOf = map;
	const Entry *e = Find( mapFile.entries, mapFile.num, HashName( "_lights" ) );
	if ( !e || !e->size ) {
		return;
	}
	lamps = (Lamp *)Mem_Alloc( e->size );
	if ( mapFile.file->Seek( e->offset, FS_SEEK_SET ) == 0 && mapFile.file->Read( lamps, e->size ) == (int)e->size ) {
		numLamps = e->size / sizeof( Lamp );
	}
	for ( int i = 0; i < numLamps; i++ ) {
		lamps[i].def = -1;
		lamps[i].frame = (unsigned short)( frame - 1 );
	}
}

// Light of a lamp on a vertex with the full strength. The entity may be in a
// segment that is not loaded: then the lamp stays as it was.
idVec3 LampLight( int n ) {
	if ( n < 0 || n >= numLamps ) {
		return vec3_origin;
	}
	Lamp &l = lamps[n];
	if ( l.frame != (unsigned short)frame ) {
		l.frame = (unsigned short)frame;
		const idList<idRenderLightLocal *> &defs = static_cast<idRenderWorldLocal *>( gameRenderWorld )->lightDefs;
		if ( l.def < 0 || l.def >= defs.Num() || !defs[l.def] || defs[l.def]->parms.dcName != l.hash ) {
			l.def = -1;
			if ( frame <= firstFrame || !( ( frame + n ) & 15 ) ) {
				for ( int i = 0; i < defs.Num(); i++ ) {
					if ( defs[i] && defs[i]->parms.dcName == l.hash ) {
						l.def = i;
						break;
					}
				}
			}
		}
		if ( l.def >= 0 ) {
			// elsewhere FindBeams shows it
			const idVec3 &c = defs[l.def]->parms.dcMoved ? vec3_origin : LightColor( defs[l.def] );
			l.color[0] = c.x;
			l.color[1] = c.y;
			l.color[2] = c.z;
		}
	}
	return idVec3( l.tint[0] * l.color[0], l.tint[1] * l.color[1], l.tint[2] * l.color[2] );
}

struct EntityLights {
	int		num;
	idVec3	dir[MAX_LIGHTS];		// in the space of the entity
	idVec3	color[MAX_LIGHTS];		// 0..255
	idVec3	ambient;
	idVec3	origin[MAX_LIGHTS];		// in the world
	const int *	baked;				// large models: light of every vertex from the converter
} lights;
const idRenderEntityLocal *lightsOf;

void AddLight( const idVec3 &dir, const idVec3 &color, float strength, const idVec3 &origin ) {
	int i;
	static float strengths[MAX_LIGHTS];
	if ( lights.num < MAX_LIGHTS ) {
		i = lights.num++;
	} else {
		i = 0;
		for ( int j = 1; j < MAX_LIGHTS; j++ ) {
			if ( strengths[j] < strengths[i] ) {
				i = j;
			}
		}
		if ( strengths[i] >= strength ) {
			// too weak for a direction of its own
			lights.ambient += color * 0.25f;
			return;
		}
		lights.ambient += lights.color[i] * 0.25f;
	}
	strengths[i] = strength;
	lights.dir[i] = dir;
	lights.color[i] = color;
	lights.origin[i] = origin;
}

// The light of the converter for a large model that stays where it is, see
// large_models() in world.py. The center of the rock around the hangar is far
// below the lamps, so it would be black.
const int *BakedLight( const idRenderEntityLocal *e ) {
	const idRenderModel *m = e->parms.hModel;
	const idVec3 size = e->referenceBounds[1] - e->referenceBounds[0];
	if ( Max3( size.x, size.y, size.z ) < 399.0f || e->parms.joints || !m || m->IsDynamicModel() != DM_STATIC ) {
		return NULL;
	}
	char name[MAX_OSPATH];
	idStr::snPrintf( name, sizeof( name ), "_lit %s %d %d %d", m->Name(), (int)e->parms.origin.x, (int)e->parms.origin.y, (int)e->parms.origin.z );
	return (const int *)Blob( mapFile, HashName( name ) );
}

// The colours of one surface of it, NULL: none. The model may have changed.
const unsigned *BakedColors( const srfTriangles_t *tri, int numVerts, const idRenderEntityLocal *e ) {
	const int *baked = lights.baked;
	const idRenderModel *m = e->parms.hModel;
	if ( !baked || m->NumSurfaces() != baked[0] ) {
		return NULL;
	}
	const unsigned *colors = (const unsigned *)( baked + 1 + baked[0] );
	for ( int i = 0; i < baked[0]; i++ ) {
		if ( m->Surface( i )->geometry == tri ) {
			return baked[1 + i] == numVerts ? colors : NULL;
		}
		colors += baked[1 + i];
	}
	return NULL;
}

// The strongest lights at the center of the entity, without shadows.
void SetupLights( const idRenderEntityLocal *e ) {
	if ( lightsOf == e ) {
		return;
	}
	lightsOf = e;
	lights.num = 0;
	lights.ambient.Set( 20.0f, 20.0f, 22.0f );
	lights.baked = BakedLight( e );
	const idVec3 center = e->parms.origin + e->referenceBounds.GetCenter() * e->parms.axis;
	const int stamp = ++tr.viewCount;
	for ( const areaReference_t *ref = e->entityRefs; ref; ref = ref->ownerNext ) {
		const portalArea_t *area = ref->area;
		for ( const areaReference_t *lref = area->lightRefs.areaNext; lref != &area->lightRefs; lref = lref->areaNext ) {
			idRenderLightLocal *l = lref->light;
			if ( l->viewCount == stamp ) {
				continue;
			}
			l->viewCount = stamp;
			if ( l->lightShader && ( l->lightShader->IsFogLight() || l->lightShader->IsBlendLight() ) ) {
				continue;
			}
			const renderLight_t &p = l->parms;
			const idVec3 delta = l->globalLightOrigin - center;
			float fall;
			if ( p.pointLight ) {
				const idVec3 local = ( center - p.origin ) * p.axis.Transpose();
				const float x = local.x / p.lightRadius.x, y = local.y / p.lightRadius.y, z = local.z / p.lightRadius.z;
				const float r = x * x + y * y;
				if ( r >= 1.0f || idMath::Fabs( z ) >= 1.0f ) {
					continue;
				}
				fall = ( 1.0f - r ) * ( 1.0f - idMath::Fabs( z ) );
			} else {
				bool inside = true;
				for ( int i = 0; i < 6 && inside; i++ ) {
					inside = l->frustum[i].Distance( center ) <= 0.0f;
				}
				if ( !inside ) {
					continue;
				}
				fall = 0.6f;
			}
			idVec3 color = LightColor( l );
			color *= fall * 2.0f * 255.0f;
			const float strength = color.x + color.y + color.z;
			if ( strength < 6.0f ) {
				continue;
			}
			if ( l->lightShader && l->lightShader->IsAmbientLight() ) {
				lights.ambient += color;
				continue;
			}
			idVec3 dir = delta * e->parms.axis.Transpose();
			dir.Normalize();
			AddLight( dir, color, strength, l->globalLightOrigin );
		}
	}
}

// as the stages of The Dark Mod for parm11: 40 % brighter plus 15 % white
unsigned Highlight( unsigned color ) {
	unsigned out = color & 0xff000000u;
	for ( int shift = 0; shift < 24; shift += 8 ) {
		const int c = ( color >> shift ) & 255;
		out |= (unsigned)Min( c + ( ( c * 102 + 38 * 256 ) * highlight >> 16 ), 255 ) << shift;
	}
	return out;
}

byte gammaTable[256];		// as GAMMA in world.py

unsigned Shade( const idVec3 &n ) {
	idVec3 c = lights.ambient;
	for ( int i = 0; i < lights.num; i++ ) {
		const float d = n * lights.dir[i];
		if ( d > 0.0f ) {
			c += lights.color[i] * d;
		}
	}
	const unsigned color = 0xff000000u | gammaTable[Min( (int)c.x, 255 )] << 16 | gammaTable[Min( (int)c.y, 255 )] << 8 | gammaTable[Min( (int)c.z, 255 )];
	return highlight ? Highlight( color ) : color;
}

// x, y, z, w times the matrix of the SH4, in place
#define TRANSFORM4( p ) { \
	register float a_ __asm__( "fr0" ) = ( p )[0]; \
	register float b_ __asm__( "fr1" ) = ( p )[1]; \
	register float c_ __asm__( "fr2" ) = ( p )[2]; \
	register float d_ __asm__( "fr3" ) = ( p )[3]; \
	__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( a_ ), "+f" ( b_ ), "+f" ( c_ ), "+f" ( d_ ) ); \
	( p )[0] = a_; ( p )[1] = b_; ( p )[2] = c_; ( p )[3] = d_; }

float	normals[MAX_CHUNK_VERTS][4] __attribute__( ( aligned( 32 ) ) );

// The colours of the first corners in work[] from the angles to the lights in
// normals[]. One instruction gives the sum for four lights.
extern matrix_t	modelMatrix;
__attribute__( ( optimize( "O2" ) ) ) void ShadeAngles( int n ) {
	static_assert( MAX_LIGHTS <= 4, "one matrix" );
	matrix_t m __attribute__( ( aligned( 8 ) ) );
	const int num = lights.num;
	const float red = lights.ambient.x, green = lights.ambient.y, blue = lights.ambient.z;
	memset( &m, 0, sizeof( m ) );
	for ( int i = 0; i < num; i++ ) {
		m[i][0] = lights.color[i].x;
		m[i][1] = lights.color[i].y;
		m[i][2] = lights.color[i].z;
	}
	mat_load( &m );
	const byte *gamma = gammaTable;
	unsigned *color = &work[0].color;
	const float *from = normals[0];
	for ( int i = 0; i < n; i++, color += sizeof( Out ) / 4 ) {
		register float r __asm__( "fr0" ) = 0.0f;
		register float g __asm__( "fr1" ) = 0.0f;
		register float b __asm__( "fr2" ) = 0.0f;
		register float a __asm__( "fr3" ) = 0.0f;
		const float *d = from;
		from += 4;
		switch ( num ) {
			case 4: a = d[3] > 0.0f ? d[3] : 0.0f;		// fall through
			case 3: b = d[2] > 0.0f ? d[2] : 0.0f;		// fall through
			case 2: g = d[1] > 0.0f ? d[1] : 0.0f;		// fall through
			case 1: r = d[0] > 0.0f ? d[0] : 0.0f;
		}
		__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( r ), "+f" ( g ), "+f" ( b ), "+f" ( a ) );
		const int x = (int)( r + red ), y = (int)( g + green ), z = (int)( b + blue );
		const unsigned sum = 0xff000000u | gamma[x < 255 ? x : 255] << 16 | gamma[y < 255 ? y : 255] << 8 | gamma[z < 255 ? z : 255];
		*color = highlight ? Highlight( sum ) : sum;
	}
	mat_load( &modelMatrix );
}

// the same from their normals
__attribute__( ( optimize( "O2" ) ) ) void ShadeNormals( int n ) {
	matrix_t m __attribute__( ( aligned( 8 ) ) );
	memset( &m, 0, sizeof( m ) );
	for ( int i = 0; i < lights.num; i++ ) {
		m[0][i] = lights.dir[i].x;
		m[1][i] = lights.dir[i].y;
		m[2][i] = lights.dir[i].z;
	}
	mat_load( &m );
	for ( int i = 0; i < n; i++ ) {
		TRANSFORM4( normals[i] );
	}
	ShadeAngles( n );
}

// --------------------------------------------------------------- primitives

float	linearTable[256];			// the light of a colour of world.py, 0..1023
byte	lampGamma[1024];			// and back

// Adds the lamps to the colours in work[].
__attribute__( ( optimize( "O2" ) ) ) void AddLamps( const byte *blob, const Chunk &c, int n ) {
	struct { const byte *strength; int stride; idVec3 a, b; } pairs[4];
	int num = 0;
	const Vertex *v = (const Vertex *)( blob + c.data );
	const byte *more = blob + c.data + c.numVerts * sizeof( Vertex ) + c.stripBytes;
	int lamp[2] = { c.lamp0, c.lamp1 };
	bool next = c.more;
	const byte *strength = v->layer;
	int stride = sizeof( Vertex );
	while ( num < 4 ) {
		const float scale = 1023.0f / ( 255.0f * 255.0f );
		pairs[num].a = LampLight( lamp[0] - 1 ) * scale;
		pairs[num].b = LampLight( lamp[1] - 1 ) * scale;
		if ( !pairs[num].a.Compare( vec3_origin ) || !pairs[num].b.Compare( vec3_origin ) ) {
			pairs[num].strength = strength;
			pairs[num++].stride = stride;
		}
		if ( !next ) {
			break;
		}
		const unsigned short *head = (const unsigned short *)more;
		lamp[0] = head[0] & 0x7fff;
		lamp[1] = head[1];
		next = ( head[0] & 0x8000 ) != 0;
		strength = more + 4;
		stride = 2;
		more += ( 4 + c.numVerts * 2 + 3 ) & ~3;
	}
	if ( !num ) {
		return;				// all are dark
	}
	// the light of two pairs with one instruction, the sums are in normals[]
	for ( int k = 0; k < num; k += 2 ) {
		matrix_t m __attribute__( ( aligned( 8 ) ) );
		memset( &m, 0, sizeof( m ) );
		const bool second = k + 1 < num;
		for ( int j = 0; j < 3; j++ ) {
			m[0][j] = pairs[k].a[j];
			m[1][j] = pairs[k].b[j];
			m[2][j] = second ? pairs[k + 1].a[j] : 0.0f;
			m[3][j] = second ? pairs[k + 1].b[j] : 0.0f;
		}
		mat_load( &m );
		const byte *s = pairs[k].strength, *t = second ? pairs[k + 1].strength : s;
		const int strideS = pairs[k].stride, strideT = second ? pairs[k + 1].stride : strideS;
		float *to = normals[0];
		for ( int i = 0; i < n; i++, to += 4, s += strideS, t += strideT ) {
			const int s0 = s[0], s1 = s[1], t0 = t[0], t1 = t[1];
			if ( !( s0 | s1 | t0 | t1 ) ) {
				if ( !k ) {
					to[0] = to[1] = to[2] = 0.5f;
				}
				continue;
			}
			register float r __asm__( "fr0" ) = (float)s0;
			register float g __asm__( "fr1" ) = (float)s1;
			register float b __asm__( "fr2" ) = (float)t0;
			register float x __asm__( "fr3" ) = (float)t1;
			r *= r;
			g *= g;
			b *= b;
			x *= x;
			__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( r ), "+f" ( g ), "+f" ( b ), "+f" ( x ) );
			if ( !k ) {
				to[0] = r + 0.5f;
				to[1] = g + 0.5f;
				to[2] = b + 0.5f;
			} else {
				to[0] += r;
				to[1] += g;
				to[2] += b;
			}
		}
	}
	mat_load( &modelMatrix );
	const float *from = normals[0];
	const float *linear = linearTable;
	const byte *gamma = lampGamma;
	for ( int i = 0; i < n; i++, from += 4 ) {
		// too little to be seen: 0.5 is none
		if ( from[0] + from[1] + from[2] < 2.0f ) {
			continue;
		}
		const unsigned color = work[i].color;
		const int r = (int)( from[0] + linear[( color >> 16 ) & 255] );
		const int g = (int)( from[1] + linear[( color >> 8 ) & 255] );
		const int b = (int)( from[2] + linear[color & 255] );
		work[i].color = 0xff000000u | gamma[r < 1023 ? r : 1023] << 16 | gamma[g < 1023 ? g : 1023] << 8 | gamma[b < 1023 ? b : 1023];
	}
}

// Small decoration far away has a version of its first vertices, once that is
// off by about a pixel. What lies before the vertices, tools/d3dc/d3dc/world.py:
struct CoarseChunk { float off; unsigned short bytes, before; };
// half as many lines for each of two players: twice as far off is fine
float CoarseBy( void ) {
	return r_dcCoarse.GetFloat() * ( half < 0 ? 1.0f : 2.0f );
}
const CoarseChunk *Coarse( const byte *blob, const Chunk &c ) {
	if ( !c.numCoarse ) {
		return NULL;
	}
	const CoarseChunk *coarse = (const CoarseChunk *)( blob + c.data ) - 1;
	const idVec3 d( c.origin[0] + c.extent[0] * 0.0625f - view.origin.x, c.origin[1] + c.extent[1] * 0.0625f - view.origin.y, c.origin[2] + c.extent[2] * 0.0625f - view.origin.z );
	const float allowed = CoarseBy(), off = coarse->off * view.sx;
	return off * off < allowed * allowed * d.LengthSqr() ? coarse : NULL;
}

// Turns a quad to the viewer, as R_AutospriteDeform and R_TubeDeform do. The
// corners are given as LoadMatrix leaves them, first the two of one edge, then
// those of the opposite one in the same direction.
void TurnQuad( Out *const *q, int how ) {
	idVec3 p[4], mid( 0.0f, 0.0f, 0.0f );		// right, up, ahead
	for ( int i = 0; i < 4; i++ ) {
		const Out &o = *q[i];
		p[i].Set( ( o.x - 320.0f * o.w ) / view.sx, ( 240.0f * o.w - o.y ) / view.sy, o.w );
		mid += p[i] * 0.25f;
	}
	if ( how == DFRM_SPRITE ) {
		const float r = ( p[0] - mid ).Length() * 0.707f;
		const float u = ( q[0]->u + q[1]->u + q[2]->u + q[3]->u ) * 0.25f, v = ( q[0]->v + q[1]->v + q[2]->v + q[3]->v ) * 0.25f;
		for ( int i = 0; i < 4; i++ ) {
			p[i].Set( mid.x + ( q[i]->u > u ? r : -r ), mid.y + ( q[i]->v > v ? -r : r ), mid.z );
		}
	} else {
		static const byte edges[2][2][2] = { { { 0, 1 }, { 2, 3 } }, { { 0, 2 }, { 1, 3 } } };
		const byte ( *e )[2] = edges[( p[1] - p[0] ).LengthSqr() > ( p[2] - p[0] ).LengthSqr()];		// the short ones
		const idVec3 a = ( p[e[0][0]] + p[e[0][1]] ) * 0.5f, b = ( p[e[1][0]] + p[e[1][1]] ) * 0.5f;
		idVec3 across = ( b - a ).Cross( mid );
		if ( across.Normalize() < 0.001f ) {
			return;
		}
		if ( across * ( p[e[0][1]] - p[e[0][0]] ) < 0.0f ) {
			across = -across;
		}
		for ( int k = 0; k < 2; k++ ) {
			const float half = ( p[e[k][1]] - p[e[k][0]] ).Length() * 0.5f;
			const idVec3 &m = k ? b : a;
			p[e[k][0]] = m - across * half;
			p[e[k][1]] = m + across * half;
		}
	}
	for ( int i = 0; i < 4; i++ ) {
		Out &o = *q[i];
		o.w = p[i].z;
		o.x = 320.0f * o.w + view.sx * p[i].x;
		o.y = 240.0f * o.w - view.sy * p[i].y;
	}
}

// The glow around a lamp, as R_FlareDeform: the quad and a border of the given
// width that fades out. The first three corners make a triangle.
void DrawFlare( const Out *const *q, float spread ) {
	const Out &a = *q[0], &b = *q[1], &c = *q[2];
	if ( a.x * ( b.y * c.w - c.y * b.w ) + a.y * ( c.x * b.w - b.x * c.w ) + a.w * ( b.x * c.y - c.x * b.y ) <= 0.0f ) {
		return;			// from behind
	}
	static const byte around[4] = { 0, 1, 3, 2 };
	idVec3 p[4], dir[4], mid( 0.0f, 0.0f, 0.0f );		// right, up, ahead of the viewer
	for ( int i = 0; i < 4; i++ ) {
		const Out &o = *q[around[i]];
		p[i].Set( ( o.x - 320.0f * o.w ) / view.sx, ( 240.0f * o.w - o.y ) / view.sy, o.w );
		dir[i] = p[i];
		if ( dir[i].Normalize() < 0.01f ) {
			return;
		}
		mid += p[i] * 0.25f;
	}
	idVec3 normal = ( p[1] - p[0] ).Cross( p[2] - p[0] );
	normal.Normalize();
	float away = normal * p[0];
	if ( away > 0.0f ) {
		normal = -normal;		// towards the viewer
		away = -away;
	}
	const idVec3 center = mid;
	mid.Normalize();
	const float bright = Min( -( normal * mid ) * 8.0f, 1.0f );
	const unsigned full = 0xff000000u | (unsigned)( ( brightColor >> 16 & 255 ) * bright ) << 16 |
		(unsigned)( ( brightColor >> 8 & 255 ) * bright ) << 8 | (unsigned)( ( brightColor & 255 ) * bright );
	Out inner[4], outer[12];
	bool near = false;
	const auto put = [&]( Out &o, const idVec3 &v, float u ) {
		o.w = v.z;
		o.x = 320.0f * o.w + view.sx * v.x;
		o.y = 240.0f * o.w - view.sy * v.y;
		o.u = u;
		o.v = 0.5f;
		o.color = full;
		if ( fog ) {
			FogCorners( &o, 1 );
		}
		near |= o.w < NEAR_Z;
	};
	for ( int i = 0; i < 4; i++ ) {
		put( inner[i], p[i], 0.5f );
		idVec3 e[3];
		e[0] = dir[i].Cross( dir[( i + 3 ) & 3] );		// away from the edge before
		e[2] = dir[i].Cross( dir[( i + 1 ) & 3] );		// and from the next one
		for ( int k = 0; k < 3; k += 2 ) {
			e[k].Normalize();
			if ( e[k] * ( p[i] - center ) < 0.0f ) {
				e[k] = -e[k];
			}
		}
		e[1] = e[0] + e[2];
		e[1].Normalize();
		for ( int k = 0; k < 3; k++ ) {
			idVec3 v = p[i] + e[k] * spread;
			// not into the wall behind the lamp
			const float along = normal * v;
			if ( along < away ) {
				v *= away / along;
			}
			put( outer[i * 3 + k], v, 0.0f );
		}
	}
	const Out *strip[27];
	int n = 0;
	for ( int i = 0; i <= 12; i++ ) {
		strip[n++] = &outer[i % 12];
		strip[n++] = &inner[( i % 12 ) / 3];
	}
	twoSided = true;
	if ( near ) {
		for ( int i = 2; i < n; i++ ) {
			EmitClipped( *strip[i - 2], *strip[i - 1], *strip[i] );
		}
		EmitClipped( inner[0], inner[1], inner[3] );
		EmitClipped( inner[3], inner[1], inner[2] );
		return;
	}
	int out = 15;
	for ( Out &o : outer ) {
		Project( o, depthScale * DC_WORLD_DEPTH, clipRect );
		out &= o.out;
	}
	if ( out ) {
		return;
	}
	for ( Out &o : inner ) {
		Project( o, depthScale * DC_WORLD_DEPTH, clipRect );
	}
	Keep( 26 );
	for ( int i = 0; i < n; i++ ) {
		Emit( *strip[i], i == n - 1 );
	}
	Emit( inner[0], false );
	Emit( inner[1], false );
	Emit( inner[3], false );
	Emit( inner[2], true );
	statTris += 14;
}

// all quads of a chunk
void DrawFlares( const byte *s, int bytes, int n ) {
	for ( const byte *end = s + bytes; s < end && *s >= 3; s += *s + 1 ) {
		if ( *s == 4 && s[1] < n && s[2] < n && s[3] < n && s[4] < n ) {
			const Out *q[4] = { &work[s[1]], &work[s[2]], &work[s[3]], &work[s[4]] };
			DrawFlare( q, anim.spread );
		}
	}
}

ID_INLINE void MoveTexture( Out &o ) {
	const float u = o.u, v = o.v;
	o.u = anim.m[0][0] * u + anim.m[0][1] * v + anim.m[0][2];
	o.v = anim.m[1][0] * u + anim.m[1][1] * v + anim.m[1][2];
}

// Applies anim to work. Returns true if some of it is too near for EmitStrips.
bool AnimateChunk( const byte *s, int bytes, int n, bool clip ) {
	if ( anim.quads ) {
		for ( const byte *end = s + bytes; s < end && *s >= 3; s += *s + 1 ) {
			if ( *s == 4 && s[1] < n && s[2] < n && s[3] < n && s[4] < n ) {
				Out *q[4] = { &work[s[1]], &work[s[2]], &work[s[3]], &work[s[4]] };
				TurnQuad( q, anim.quads );
			}
		}
		twoSided = true;
		clip = false;
		for ( int i = 0; i < n; i++ ) {
			clip |= work[i].w < NEAR_Z;
		}
	}
	if ( anim.matrix ) {
		for ( int i = 0; i < n; i++ ) {
			MoveTexture( work[i] );
		}
	}
	return clip;
}

// The PC bends what is seen through water. Here the walls and the ground below
// it sway themselves, the more the deeper: that needs no copy of the picture.
// The surfaces are those of the last frame.
const float	SWAY_REACH = 800.0f;
struct Water { float x0, y0, x1, y1, z; };
struct {
	Water		now[16], next[16], here[4];		// here: above the chunk of the last BelowWater
	int			num, numNext, numHere;
	float		a, b;			// phase of the waves
} water;
idCVar r_dcWater( "r_dcWater", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "what is below water sways" );

const idMaterial *DeclOf( int index );

void NoteWater( const Chunk &c, int material, const idRenderEntityLocal *e ) {
	if ( c.extent[2] > 16 || water.numNext >= 16 || sceneDepth != 1.0f || !r_dcWater.GetBool() ) {
		return;
	}
	const idMaterial *m = DeclOf( material );
	bool bends = m && ( m->GetContentFlags() & CONTENTS_WATER );
	for ( int i = 0; m && i < m->GetNumStages() && !bends; i++ ) {
		const newShaderStage_t *n = m->GetStage( i )->newStage;
		bends = n && n->numFragmentProgramImages >= 2;
	}
	if ( !bends || ( e && idMath::Fabs( e->parms.axis[2][2] ) < 0.99f ) ) {
		return;
	}
	float x = c.extent[0] * 0.0625f, y = c.extent[1] * 0.0625f;
	idVec3 mid( c.origin[0] + x, c.origin[1] + y, c.origin[2] + c.extent[2] * 0.0625f );
	if ( e ) {
		const idMat3 &a = e->parms.axis;
		mid = mid * a + e->parms.origin;
		const float turned = x * idMath::Fabs( a[0][0] ) + y * idMath::Fabs( a[1][0] );
		y = x * idMath::Fabs( a[0][1] ) + y * idMath::Fabs( a[1][1] );
		x = turned;
	}
	if ( view.origin.z > mid.z ) {
		water.next[water.numNext++] = { mid.x - x - 1.0f, mid.y - y - 1.0f, mid.x + x + 1.0f, mid.y + y + 1.0f, mid.z };
	}
}

void NextWater( float time ) {
	water.num = water.numNext;
	memcpy( water.now, water.next, water.num * sizeof( Water ) );
	water.numNext = 0;
	water.a = time * 0.24f;
	water.a -= idMath::Floor( water.a );
	water.b = time * 0.175f;
	water.b -= idMath::Floor( water.b );
}

bool BelowWater( const Chunk &c, const idRenderEntityLocal *e ) {
	water.numHere = 0;
	const idVec3 ext( c.extent[0] * 0.0625f, c.extent[1] * 0.0625f, c.extent[2] * 0.0625f );
	const idVec3 d( c.origin[0] + ext.x - view.origin.x, c.origin[1] + ext.y - view.origin.y, c.origin[2] + ext.z - view.origin.z );
	if ( d * view.axis[0] - idMath::Fabs( view.axis[0].x ) * ext.x - idMath::Fabs( view.axis[0].y ) * ext.y - idMath::Fabs( view.axis[0].z ) * ext.z >= SWAY_REACH ) {
		return false;
	}
	for ( int i = 0; i < water.num && !e && sceneDepth == 1.0f && water.numHere < 4; i++ ) {
		const Water &w = water.now[i];
		if ( c.origin[2] < w.z - 1.0f && c.origin[0] < w.x1 && c.origin[1] < w.y1 && c.origin[0] + c.extent[0] * 0.125f > w.x0 && c.origin[1] + c.extent[1] * 0.125f > w.y0 ) {
			water.here[water.numHere++] = w;
		}
	}
	return water.numHere != 0;
}

ID_INLINE float QuickSin( float turns ) {		// 1.0f is once around
#ifdef __sh__
	register float s __asm__( "fr8" );
	const int angle = (int)( turns * 65536.0f );
	__asm__( "lds %1, fpul\n\tfsca fpul, dr8" : "=f" ( s ) : "r" ( angle ) : "fpul", "fr9" );
	return s;
#else
	return idMath::Sin( turns * idMath::TWO_PI );
#endif
}

// How far a corner moves. Depends on the place only, so nothing comes apart.
// depth: from the viewer, far away it is less than a pixel.
ID_INLINE bool Sway( float x, float y, float z, float depth, float &dx, float &dy ) {
	if ( depth >= SWAY_REACH ) {
		return false;
	}
	for ( int i = 0; i < water.numHere; i++ ) {
		const Water &w = water.here[i];
		if ( z < w.z && x >= w.x0 && x <= w.x1 && y >= w.y0 && y <= w.y1 ) {
			const float much = Min( ( w.z - z ) * 0.05f, 3.0f ) * Min( 2.0f - depth * ( 2.0f / SWAY_REACH ), 1.0f );
			dx = QuickSin( y * 0.0037f + z * 0.0048f + water.a ) * much;
			dy = QuickSin( x * 0.0043f - z * 0.0032f + water.b ) * much;
			return true;
		}
	}
	return false;
}

bool		swaying;		// the chunk to be drawn

__attribute__( ( optimize( "O2" ) ) ) void DrawChunk( const byte *blob, const Chunk &c, bool bright ) {
	TIME_PART( PART_MAP );
	const Vertex *v = (const Vertex *)( blob + c.data );
	const CoarseChunk *coarse = Coarse( blob, c );
	const int n = coarse ? c.numCoarse : Min( (int)c.numVerts, MAX_CHUNK_VERTS );
	bool clip = false;
	for ( int i = 0; i < n; i++, v++ ) {
		Out &o = work[i];
		const float x = c.origin[0] + v->xyz[0] * 0.125f;
		const float y = c.origin[1] + v->xyz[1] * 0.125f;
		const float z = c.origin[2] + v->xyz[2] * 0.125f;
		mat_trans_single3_nodiv_nomod( x, y, z, o.x, o.y, o.w );
		clip |= o.w < NEAR_Z;
		o.u = v->st[0] * ( 1.0f / 1024.0f );
		o.v = v->st[1] * ( 1.0f / 1024.0f );
		o.color = bright ? brightColor : chunkAlpha | v->color;
	}
	if ( swaying ) {
		v -= n;
		clip = false;
		for ( int i = 0; i < n; i++, v++ ) {
			Out &o = work[i];
			float dx, dy;
			if ( Sway( c.origin[0] + v->xyz[0] * 0.125f, c.origin[1] + v->xyz[1] * 0.125f, c.origin[2] + v->xyz[2] * 0.125f, o.w, dx, dy ) ) {
				o.x += modelMatrix[0][0] * dx + modelMatrix[1][0] * dy;
				o.y += modelMatrix[0][1] * dx + modelMatrix[1][1] * dy;
				o.w += modelMatrix[0][2] * dx + modelMatrix[1][2] * dy;
			}
			clip |= o.w < NEAR_Z;
		}
	}
	if ( !bright ) {
		if ( c.lamp0 ) {
#ifdef DC_FRAMESTATS
			const uint64_t begin = timer_us_gettime64();
			AddLamps( blob, c, n );
			statLampUs += (int)( timer_us_gettime64() - begin );
			statLampVerts += n;
#else
			AddLamps( blob, c, n );
#endif
		}
		if ( highlight ) {
			for ( int i = 0; i < n; i++ ) {
				work[i].color = Highlight( work[i].color );
			}
		}
	}
	const byte *strips = coarse ? blob + c.data - coarse->before : blob + c.data + c.numVerts * sizeof( Vertex );
	const int bytes = coarse ? coarse->bytes : c.stripBytes;
	if ( anim.quads == DFRM_FLARE ) {
		DrawFlares( strips, bytes, n );
		return;
	}
	if ( anim.matrix || anim.quads ) {
		clip = AnimateChunk( strips, bytes, n, clip );
	}
	EmitStrips( strips, bytes, n, clip );
	statTris += c.numTris;
}

// Per joint of a character: from the space of the joint to the screen, and the
// lights seen from there. So a vertex needs no matrix in between.
struct SkinJoint { float screen[3][4], light[MAX_LIGHTS][4]; };
SkinJoint *	skinJoints;
int			maxSkinJoints, skinJointsOf;	// modelMatrixes

__attribute__( ( optimize( "O2" ) ) ) void SetupJoints( const idRenderEntityLocal *e ) {
	const renderEntity_t &p = e->parms;
	SetupLights( e );
	if ( skinJointsOf == modelMatrixes ) {
		return;
	}
	if ( p.numJoints > maxSkinJoints ) {
		if ( skinJoints ) {
			Mem_Free16( skinJoints );
		}
		maxSkinJoints = Max( p.numJoints, 72 );
		skinJoints = (SkinJoint *)Mem_Alloc16( maxSkinJoints * sizeof( SkinJoint ) );
	}
	skinJointsOf = modelMatrixes;
	// a column of the joint gives a column of the result with one instruction
	mat_load( &modelMatrix );
	for ( int i = 0; i < p.numJoints; i++ ) {
		const float *j = p.joints[i].ToFloatPtr();
		float *to = skinJoints[i].screen[0];
		for ( int k = 0; k < 4; k++, j++, to++ ) {
			register float x __asm__( "fr0" ) = j[0];
			register float y __asm__( "fr1" ) = j[4];
			register float z __asm__( "fr2" ) = j[8];
			register float w __asm__( "fr3" ) = k == 3 ? 1.0f : 0.0f;
			__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( x ), "+f" ( y ), "+f" ( z ), "+f" ( w ) );
			to[0] = x;
			to[4] = y;
			to[8] = z;
		}
	}
	if ( !lights.num ) {
		return;
	}
	matrix_t m __attribute__( ( aligned( 8 ) ) );
	memset( &m, 0, sizeof( m ) );
	for ( int l = 0; l < lights.num; l++ ) {
		m[0][l] = lights.dir[l].x * ( 1.0f / 127.0f );
		m[1][l] = lights.dir[l].y * ( 1.0f / 127.0f );
		m[2][l] = lights.dir[l].z * ( 1.0f / 127.0f );
	}
	mat_load( &m );
	for ( int i = 0; i < p.numJoints; i++ ) {
		const float *j = p.joints[i].ToFloatPtr();
		float *to = skinJoints[i].light[0];
		for ( int k = 0; k < 3; k++, j++, to++ ) {
			register float x __asm__( "fr0" ) = j[0];
			register float y __asm__( "fr1" ) = j[4];
			register float z __asm__( "fr2" ) = j[8];
			register float w __asm__( "fr3" ) = 0.0f;
			__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( x ), "+f" ( y ), "+f" ( z ), "+f" ( w ) );
			to[0] = x;
			to[4] = y;
			to[8] = z;
			to[12] = w;
		}
		to[0] = to[4] = to[8] = to[12] = 0.0f;
	}
	mat_load( &modelMatrix );
}

// sum += the next four floats at p times the vector in fr0 to fr3
#define ADD_ROW( sum, p ) \
	__asm__ __volatile__( "fmov.s @%1+, fr4\n\tfmov.s @%1+, fr5\n\tfmov.s @%1+, fr6\n\tfmov.s @%1+, fr7\n\tfipr fv0, fv4\n\tfadd fr7, %0" \
		: "+f" ( sum ), "+r" ( p ) : "f" ( x_ ), "f" ( y_ ), "f" ( z_ ), "f" ( w_ ) : "fr4", "fr5", "fr6", "fr7" )

// XMTRX from the rows at p, for ftrv. The last one is not used with three.
ID_INLINE void LoadRows3( const float *p ) {
	__asm__ __volatile__( "frchg\n\t"
		"fmov.s @%0+, fr0\n\tfmov.s @%0+, fr4\n\tfmov.s @%0+, fr8\n\tfmov.s @%0+, fr12\n\t"
		"fmov.s @%0+, fr1\n\tfmov.s @%0+, fr5\n\tfmov.s @%0+, fr9\n\tfmov.s @%0+, fr13\n\t"
		"fmov.s @%0+, fr2\n\tfmov.s @%0+, fr6\n\tfmov.s @%0+, fr10\n\tfmov.s @%0+, fr14\n\t"
		"frchg" : "+r" ( p ) : : "memory" );
}
ID_INLINE void LoadRows4( const float *p ) {
	__asm__ __volatile__( "frchg\n\t"
		"fmov.s @%0+, fr0\n\tfmov.s @%0+, fr4\n\tfmov.s @%0+, fr8\n\tfmov.s @%0+, fr12\n\t"
		"fmov.s @%0+, fr1\n\tfmov.s @%0+, fr5\n\tfmov.s @%0+, fr9\n\tfmov.s @%0+, fr13\n\t"
		"fmov.s @%0+, fr2\n\tfmov.s @%0+, fr6\n\tfmov.s @%0+, fr10\n\tfmov.s @%0+, fr14\n\t"
		"fmov.s @%0+, fr3\n\tfmov.s @%0+, fr7\n\tfmov.s @%0+, fr11\n\tfmov.s @%0+, fr15\n\t"
		"frchg" : "+r" ( p ) : : "memory" );
}

ID_INLINE float RootInv( float x ) {		// 1 / sqrt( x )
	__asm__( "fsrra %0" : "+f" ( x ) );
	return x;
}


// Near figures show their relief too. The first pass leaves out their
// strongest light and notes what it adds. DrawFigures draws that later: first
// the normal map, for which the PVR computes how bright each texel is, into
// the alpha of the picture, then the light of the corners, times that alpha.
// A flat normal gives FLAT and the light is stronger by as much, so with and
// without are equally bright.
const int	MAX_FIGURE_CORNERS = 1536;	// per frame
const float	FIGURE_REACH = 200.0f;		// not for hands and weapons: unfiltered it looks like bricks that near
const float	FLAT = 0.625f;
struct FigureCorner { unsigned flags; float x, y, w, u, v; unsigned color, bump; };
struct Figures {
	FigureCorner *	corners;
	struct { int material, first; } parts[64];
	int			num, numCorners;
	int			material;		// of what is drawn now, -1: no relief
} figures;
struct FigureLight { short turn; byte flat; bool done, calm; unsigned head, color; } figureLight[MAX_CHUNK_VERTS];
idCVar r_dcFigureBump( "r_dcFigureBump", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "the light on near figures shows their relief" );

// the light DrawFigures will add to this chunk, or -1
int ReliefLight( const byte *blob, const SkinChunk &c, float nearest ) {
	if ( figures.material < 0 || nearest > FIGURE_REACH || figures.numCorners + c.numTris * 2 > MAX_FIGURE_CORNERS || figures.num >= 63 ||
			fog || highlight || sceneDepth != 1.0f || kept + c.numTris * 48 > FOR_ENTITIES ) {
		return -1;
	}
	const Material &m = materials[figures.material];
	if ( !( (const SkinVertex *)( blob + c.verts ) )->along || !m.bump || m.mode != OPAQUE_MODE || ( m.flags & ( FULLBRIGHT | MOVING ) ) || !Texture( m.texture ) || !Texture( bumps[m.bump - 1] ) ) {
		return -1;
	}
	int best = -1;
	float most = 24.0f;
	for ( int i = 0; i < lights.num; i++ ) {
		const float sum = lights.color[i].x + lights.color[i].y + lights.color[i].z;
		if ( sum > most ) {
			most = sum;
			best = i;
		}
	}
	return best;
}

// What light k adds to a corner. For the four bytes of the normal map see
// BumpColors.
ID_INLINE void LightFigure( FigureLight &f, const SkinVertex &v, unsigned rest, float z, const float *l, const idVec3 &own ) {
	f.done = true;
	unsigned sum = 0;
	if ( z > 0.0f ) {
		for ( int j = 0; j < 3; j++ ) {
			const int c = rest >> ( 16 - 8 * j ) & 255;
			const int all = (int)( linearTable[c] + own[j] * z );
			const int more = (int)( ( lampGamma[Min( all, 1023 )] - c ) * ( 1.08f / FLAT ) );		// the bumps take some
			sum = sum << 8 | ( more <= 0 ? 0 : Min( more, 255 ) );
		}
	}
	f.color = sum;
	if ( !( sum & 0xfcfcfc ) ) {
		f.head = f.turn = f.flat = f.color = 0;
		return;
	}
	// the direction in which s grows, see skin_blob() in world.py
	const int code = v.along;
	const float sx = ( ( code & 127 ) - 64 ) * ( 1.0f / 63.0f ), sy = ( ( code >> 7 & 127 ) - 64 ) * ( 1.0f / 63.0f );
	const float square = Max( 1.0f - sx * sx - sy * sy, 1e-6f );
	const float sz = code & 0x4000 ? -square * RootInv( square ) : square * RootInv( square );
	const float nx = v.normal[0], ny = v.normal[1], nz = v.normal[2];
	const float x = ( l[0] * sx + l[1] * sy + l[2] * sz ) * 127.0f;
	float y = ( l[1] * nz - l[2] * ny ) * sx + ( l[2] * nx - l[0] * nz ) * sy + ( l[0] * ny - l[1] * nx ) * sz;
	if ( code & 0x8000 ) {
		y = -y;
	}
	const float by = 255.0f * FLAT / Max( z, 0.35f ), flat = Max( 1.0f - z * z, 1e-6f );
	f.head = (unsigned)(int)( Min( z, 1.0f ) * by ) << 16;
	f.flat = (byte)(int)Min( flat * RootInv( flat ) * by, 140.0f );		// physics would want more where the light only grazes
	f.turn = (int)( idMath::ATan16( y, x ) * ( 128.0f / idMath::PI ) ) & 255;
}

ID_INLINE void AddCorner( int vertex, unsigned bump, bool last ) {
	FigureCorner &to = figures.corners[figures.numCorners++];
	const Out &o = work[vertex];
	to.flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
	to.x = o.x;
	to.y = o.y;
	to.w = o.w * 1.0008f;		// nearly the depth of the first pass, so it is not hidden by it
	to.u = o.u;
	to.v = o.v;
	to.color = figureLight[vertex].color;
	to.bump = bump;
}

ID_INLINE unsigned BumpOf( const FigureLight &f, int turn ) {
	return f.head | f.flat << 8 | turn;
}

// Notes the triangles of the first pass, which has projected the corners.
__attribute__( ( optimize( "O2" ) ) ) void NoteFigure( const SkinVertex *verts, int n, const byte *strips, int bytes, int k ) {
	enum { SKIP, PLAIN, WRAPPED };
	static byte kinds[1024];
	const idVec3 own = lights.color[k] * ( 1023.0f / 255.0f );
	const byte *end = strips + bytes;
	const float least = twoSided ? -1e30f : leastTurn;
	int tri = 0;
	for ( int i = 0; i < n; i++ ) {
		figureLight[i].done = figureLight[i].calm = false;
	}
	for ( const byte *s = strips; s < end && *s >= 3; s += *s + 1 ) {
		for ( int i = 3; i <= *s && tri < 1024; i++ ) {
			const int v[3] = { s[i - 2], s[i - 1], s[i] };
			const Out &a = work[v[0]], &b = work[v[1]], &c = work[v[2]];
			const float turned = Turn( a, b, c );
			byte &kind = kinds[tri++];
			kind = SKIP;
			if ( ( a.out & b.out & c.out ) || ( i & 1 ? turned : -turned ) <= least ) {
				continue;
			}
			for ( const int at : v ) {
				if ( !figureLight[at].done ) {
					LightFigure( figureLight[at], verts[at], work[at].color, normals[at][k], skinJoints[verts[at].joint].light[k], own );
				}
			}
			FigureLight &fa = figureLight[v[0]], &fb = figureLight[v[1]], &fc = figureLight[v[2]];
			if ( !( fa.color | fb.color | fc.color ) ) {
				continue;
			}
			// The byte with the direction does not go on from 255 to 0.
			const int db = (signed char)( fb.turn - fa.turn ), dc = (signed char)( fc.turn - fa.turn );
			const int low = fa.turn + Min( Min( db, dc ), 0 ), high = fa.turn + Max( Max( db, dc ), 0 );
			kind = low < 0 || high > 255 ? WRAPPED : PLAIN;
			// The PVR cannot turn it far within a triangle either: there the relief fades out.
			if ( high - low > 80 || ( low < 0 && Min( -low, high ) > 20 ) || ( high > 255 && Min( 256 - low, high - 256 ) > 20 ) ) {
				fa.calm = fb.calm = fc.calm = true;
				kind = PLAIN;
			}
		}
	}
	for ( int i = 0; i < n; i++ ) {
		if ( figureLight[i].calm ) {
			figureLight[i].flat = 0;
		}
	}
	const int first = figures.numCorners, count = tri;
	tri = 0;
	for ( const byte *s = strips; s < end && *s >= 3; s += *s + 1 ) {
		bool open = false;
		for ( int i = 3; i <= *s && tri < count && figures.numCorners < MAX_FIGURE_CORNERS - 3; i++ ) {
			const int kind = kinds[tri++];
			if ( kind == SKIP ) {
				open = false;
				continue;
			}
			const FigureLight &fa = figureLight[s[i - 2]], &fb = figureLight[s[i - 1]], &fc = figureLight[s[i]];
			if ( kind == WRAPPED ) {
				const int db = (signed char)( fb.turn - fa.turn ), dc = (signed char)( fc.turn - fa.turn );
				const int low = fa.turn + Min( Min( db, dc ), 0 ), high = fa.turn + Max( Max( db, dc ), 0 );
				const int at = low < 0 ? ( -low > high ? fa.turn + 256 : fa.turn ) : ( 256 - low > high - 256 ? fa.turn : fa.turn - 256 );
				open = false;
				AddCorner( s[i - 2], BumpOf( fa, idMath::ClampInt( 0, 255, at ) ), false );
				AddCorner( s[i - 1], BumpOf( fb, idMath::ClampInt( 0, 255, at + db ) ), false );
				AddCorner( s[i], BumpOf( fc, idMath::ClampInt( 0, 255, at + dc ) ), true );
				continue;
			}
			if ( open ) {
				figures.corners[figures.numCorners - 1].flags = PVR_CMD_VERTEX;
			} else {
				AddCorner( s[i - 2], BumpOf( fa, fa.turn ), false );
				AddCorner( s[i - 1], BumpOf( fb, fb.turn ), false );
				open = true;
			}
			AddCorner( s[i], BumpOf( fc, fc.turn ), true );
		}
	}
	if ( figures.numCorners > first ) {
		kept += ( figures.numCorners - first ) * 64;
		if ( !figures.num || figures.parts[figures.num - 1].material != figures.material ) {
			figures.parts[figures.num].material = figures.material;
			figures.parts[figures.num++].first = first;
		}
	}
}

template<bool BUMP>
void SendFigure( int first, int last ) {
	for ( const FigureCorner *c = figures.corners + first, *end = figures.corners + last; c < end; c++ ) {
		unsigned *to = (unsigned *)pvr_dr_target();
		const unsigned *from = (const unsigned *)c;
		to[0] = from[0];
		to[1] = from[1];
		to[2] = from[2];
		to[3] = from[3];
		if ( __builtin_expect( scaled, 0 ) ) {
			( (float *)to )[1] = c->x * scaleX;
			( (float *)to )[2] = c->y * scaleY + moveY;
		}
		to[4] = from[4];
		to[5] = from[5];
		to[6] = BUMP ? 0 : from[6];
		to[7] = BUMP ? from[7] : 0;
		pvr_dr_commit( to );
		if ( !( (size_t)c & 31 ) ) {
			__builtin_prefetch( c + 2 );
		}
	}
}

void DrawFigures( void ) {
	figures.parts[figures.num].first = figures.numCorners;
	for ( int i = 0; i < figures.num; i++ ) {
		const int first = figures.parts[i].first, last = figures.parts[i + 1].first;
		Material m = materials[figures.parts[i].material];
		const Resource *bump = Texture( bumps[m.bump - 1] );
		if ( bump ) {
			NormalMapHeader( bump );
			SendFigure<true>( first, last );
		}
		m.mode = ADD;
		litPass = bump ? LIT_RELIEF : LIT;
		if ( SubmitHeader( m, false, PVR_LIST_TR_POLY ) ) {
			SendFigure<false>( first, last );
		}
	}
	litPass = NOT_LIT;
	figures.num = figures.numCorners = 0;
}

// Positions on the screen into work[]. Half of all vertices have one weight,
// mostly the same joint as the one before: one instruction for those.
__attribute__( ( optimize( "O2" ) ) ) void SkinPositions( const short *v, const short *w, int n, float scale, float &nearest, float &farthest ) {
	const SkinJoint *joints = skinJoints;
	// the weights are 1/65535, positions times scale
	const float one = 1.0f / ( 65535.0f * scale );
	float low = 1e30f, high = -1e30f;
	int loaded = -1;
	float *o = &work[0].x;
	for ( ; n > 0; n--, v += 6, o += sizeof( Out ) / 4 ) {
		int num = ( (const byte *)v )[7];
		__builtin_prefetch( (const byte *)w + 64 );
		float x, y, z;
		if ( num == 1 ) {
			register float x_ __asm__( "fr0" ) = (float)w[0];
			register float y_ __asm__( "fr1" ) = (float)w[1];
			register float z_ __asm__( "fr2" ) = (float)w[2];
			register float w_ __asm__( "fr3" ) = (float)(int)(unsigned short)w[3] * one;
			const int joint = (unsigned short)w[4];
			if ( joint != loaded ) {
				loaded = joint;
				LoadRows3( joints[joint].screen[0] );
			}
			w += 6;
			__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( x_ ), "+f" ( y_ ), "+f" ( z_ ), "+f" ( w_ ) );
			x = x_;
			y = y_;
			z = z_;
		} else {
			x = y = z = 0.0f;
			for ( ; num > 0; num--, w += 6 ) {
				register float x_ __asm__( "fr0" ) = (float)w[0];
				register float y_ __asm__( "fr1" ) = (float)w[1];
				register float z_ __asm__( "fr2" ) = (float)w[2];
				register float w_ __asm__( "fr3" ) = (float)(int)(unsigned short)w[3] * one;
				const float *m = joints[(unsigned short)w[4]].screen[0];
				ADD_ROW( x, m );
				ADD_ROW( y, m );
				ADD_ROW( z, m );
			}
		}
		z *= scale;
		o[0] = x * scale;
		o[1] = y * scale;
		o[2] = z;
		low = z < low ? z : low;
		high = z > high ? z : high;
	}
	nearest = low;
	farthest = high;
}

// the angles to the lights into normals[]
__attribute__( ( optimize( "O2" ) ) ) void SkinAngles( const short *v, int n ) {
	const SkinJoint *joints = skinJoints;
	int loaded = -1;
	float *to = normals[0];
	for ( ; n > 0; n--, v += 6, to += 4 ) {
		const signed char *normal = (const signed char *)( v + 2 );
		const int joint = (unsigned short)v[4];
		if ( joint != loaded ) {
			loaded = joint;
			LoadRows4( joints[joint].light[0] );
		}
		register float x_ __asm__( "fr0" ) = (float)normal[0];
		register float y_ __asm__( "fr1" ) = (float)normal[1];
		register float z_ __asm__( "fr2" ) = (float)normal[2];
		register float w_ __asm__( "fr3" ) = 0.0f;
		__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( x_ ), "+f" ( y_ ), "+f" ( z_ ), "+f" ( w_ ) );
		to[0] = x_;
		to[1] = y_;
		to[2] = z_;
		to[3] = w_;
	}
}

// Two players see the same figures: what the first half has worked out, the
// second one takes with one instruction per vertex. Before the division by the
// distance the place on one screen follows from the place on the other.
struct SkinShared { const idRenderEntityLocal *e; const SkinChunk *c; int at; bool shaded; };
struct SkinCorner { float x, y, w; unsigned color; };
const int		MAX_SHARED = 384;			// chunks
const int		MAX_SHARED_CORNERS = 6144;	// 96 KB, only with two players
SkinShared *	shared;
SkinCorner *	sharedCorners;
int				numShared, numSharedCorners, lastShared;
matrix_t		toSecond __attribute__( ( aligned( 8 ) ) );

// for SetupView of each half
void ShareFigures( const idVec3 &origin ) {
	static float first[3][3];			// row, column
	static idVec3 from;
	LoadMatrix( half ? from : origin, mat3_identity, 1.0f );
	if ( half == 0 ) {
		if ( !shared ) {
			shared = (SkinShared *)Mem_Alloc( MAX_SHARED * sizeof( SkinShared ) );
			sharedCorners = (SkinCorner *)Mem_Alloc16( MAX_SHARED_CORNERS * sizeof( SkinCorner ) );
		}
		from = origin;
		for ( int r = 0; r < 3; r++ ) {
			for ( int c = 0; c < 3; c++ ) {
				first[r][c] = modelMatrix[c][r];
			}
		}
		numShared = numSharedCorners = 0;
		return;
	}
	lastShared = 0;
	idMat3 inverse( first[0][0], first[0][1], first[0][2], first[1][0], first[1][1], first[1][2], first[2][0], first[2][1], first[2][2] );
	if ( !inverse.InverseSelf() ) {
		numShared = 0;
	}
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 3; c++ ) {
			toSecond[c][r] = modelMatrix[0][r] * inverse[0][c] + modelMatrix[1][r] * inverse[1][c] + modelMatrix[2][r] * inverse[2][c];
		}
		toSecond[r][3] = 0.0f;
		toSecond[3][r] = modelMatrix[3][r];
	}
	toSecond[3][3] = 1.0f;
}

const SkinShared *FindShared( const idRenderEntityLocal *e, const SkinChunk *c ) {
	for ( int i = 0; i < numShared; i++ ) {			// mostly the next one
		const SkinShared &s = shared[lastShared];
		if ( s.c == c && s.e == e ) {
			return &s;
		}
		lastShared = lastShared + 1 < numShared ? lastShared + 1 : 0;
	}
	return NULL;
}

__attribute__( ( optimize( "O2" ) ) ) void TakeShared( const SkinCorner *from, int n, float &nearest, float &farthest ) {
	float low = 1e30f, high = -1e30f;
	mat_load( &toSecond );
	Out *o = work;
	for ( ; n > 0; n--, from++, o++ ) {
		__builtin_prefetch( from + 4 );
		register float x __asm__( "fr0" ) = from->x;
		register float y __asm__( "fr1" ) = from->y;
		register float z __asm__( "fr2" ) = from->w;
		register float w __asm__( "fr3" ) = 1.0f;
		__asm__ __volatile__( "ftrv xmtrx, fv0" : "+f" ( x ), "+f" ( y ), "+f" ( z ), "+f" ( w ) );
		o->x = x;
		o->y = y;
		o->w = z;
		o->color = from->color;
		low = z < low ? z : low;
		high = z > high ? z : high;
	}
	nearest = low;
	farthest = high;
}

void Share( const idRenderEntityLocal *e, const SkinChunk *c, int n, bool bright ) {
	if ( e->parms.weaponDepthHack || e->parms.suppressSurfaceInViewID || numShared == MAX_SHARED || numSharedCorners + n > MAX_SHARED_CORNERS ) {
		return;
	}
	for ( int i = numShared - 1; i >= 0 && shared[i].e == e; i-- ) {
		if ( shared[i].c == c ) {
			if ( bright || shared[i].shaded ) {
				return;
			}
			shared[i].shaded = true;		// the second pass of a material
			for ( int k = 0; k < n; k++ ) {
				sharedCorners[shared[i].at + k].color = work[k].color;
			}
			return;
		}
	}
	SkinShared &s = shared[numShared++];
	s.e = e;
	s.c = c;
	s.at = numSharedCorners;
	s.shaded = !bright;
	SkinCorner *to = sharedCorners + s.at;
	numSharedCorners += n;
	for ( const Out *o = work; n > 0; n--, o++, to++ ) {
		to->x = o->x;
		to->y = o->y;
		to->w = o->w;
		to->color = o->color;
	}
}

__attribute__( ( optimize( "O2" ) ) ) void DrawSkinChunk( const byte *blob, const SkinChunk &c, const idRenderEntityLocal *e, bool bright ) {
	TIME_PART( PART_SKIN );
	const short *v = (const short *)( blob + c.verts );		// SkinVertex
	const int n = Min( (int)c.numVerts, MAX_CHUNK_VERTS );
	float nearest, farthest;
	const SkinShared *known = half == 1 ? FindShared( e, &c ) : NULL;
	if ( known ) {
		TakeShared( sharedCorners + known->at, n, nearest, farthest );
	} else {
		SetupJoints( e );
		SkinPositions( v, (const short *)( blob + c.weights ), n, c.scale, nearest, farthest );
	}
	statTris += c.numTris;
	if ( farthest < NEAR_Z ) {
		mat_load( &modelMatrix );
		if ( half == 0 ) {
			Share( e, &c, n, true );
		}
		return;				// behind the viewer
	}
	const float texel = 1.0f / 1024.0f;
	for ( int i = 0; i < n; i++ ) {
		work[i].u = (float)v[i * 6] * texel;
		work[i].v = (float)v[i * 6 + 1] * texel;
	}
	bool clip = nearest < NEAR_Z;
	int relief = -1;
	if ( bright ) {
		for ( int i = 0; i < n; i++ ) {
			work[i].color = brightColor;
		}
		mat_load( &modelMatrix );
	} else if ( known && known->shaded ) {
		mat_load( &modelMatrix );
	} else {
		if ( known ) {
			SetupJoints( e );
		}
		SkinAngles( v, n );
		relief = clip ? -1 : ReliefLight( blob, c, nearest );
		if ( relief >= 0 ) {
			const idVec3 color = lights.color[relief];
			lights.color[relief].Zero();
			ShadeAngles( n );
			lights.color[relief] = color;
			for ( int i = 0; i < n; i++ ) {
				work[i].color &= 0xffffff;		// the alpha of the picture is for the relief
			}
		} else {
			ShadeAngles( n );
		}
	}
	if ( half == 0 ) {
		Share( e, &c, n, bright );
	}
	if ( anim.quads == DFRM_FLARE ) {
		return;			// only on lamps
	}
	if ( anim.matrix || anim.quads ) {
		clip = AnimateChunk( blob + c.strips, c.stripBytes, n, clip );
	}
	EmitStrips( blob + c.strips, c.stripBytes, n, clip );
	if ( relief >= 0 ) {
		NoteFigure( (const SkinVertex *)( blob + c.verts ), n, blob + c.strips, c.stripBytes, relief );
	}
}

bool WithinEdge( const idVec3 &p, const idVec3 &a, const idVec3 &b, float radiusSqr ) {
	const idVec3 edge = b - a;
	const float len = edge.LengthSqr();
	const float t = len > 0.0f ? idMath::ClampFloat( 0.0f, 1.0f, ( p - a ) * edge / len ) : 0.0f;
	return ( a + edge * t - p ).LengthSqr() <= radiusSqr;
}

// Shots and the view of the player against animated models. The engine builds
// the surfaces of the original model for this, with 60 bytes per vertex, and
// keeps them; what is drawn is in video memory already.
// Returns false if the engine has to do it.
bool SkinModelTrace( modelTrace_t &trace, idRenderEntityLocal *e, const idVec3 &start, const idVec3 &end, float radius ) {
	const renderEntity_t &p = e->parms;
	const unsigned hash = HashName( p.hModel->Name() );
	if ( !p.joints || !Find( modelFile.entries, modelFile.num, hash ) ) {
		return false;
	}
	const int budget = loadBudget;
	loadBudget = LOAD_PER_FRAME;
	const byte *blob = Blob( modelFile, hash );
	loadBudget = budget;
	if ( !blob ) {
		return false;
	}
	static idVec3 pos[MAX_CHUNK_VERTS];
	const idVec3 dir = end - start;
	const int num = *(const int *)blob;
	const SkinChunk *c = (const SkinChunk *)( blob + 32 );
	for ( int i = 0; i < num; i++, c++ ) {
		const SkinVertex *verts = (const SkinVertex *)( blob + c->verts );
		const SkinWeight *w = (const SkinWeight *)( blob + c->weights );
		const int n = Min( (int)c->numVerts, MAX_CHUNK_VERTS );
		idBounds bounds;
		bounds.Clear();
		for ( int j = 0; j < n; j++ ) {
			pos[j].Zero();
			for ( int k = 0; k < verts[j].numWeights; k++, w++ ) {
				const float *m = p.joints[w->joint].ToFloatPtr();
				const float wx = w->xyz[0] * c->scale, wy = w->xyz[1] * c->scale, wz = w->xyz[2] * c->scale, ww = w->bias * ( 1.0f / 65535.0f );
				pos[j].x += m[0] * wx + m[1] * wy + m[2] * wz + m[3] * ww;
				pos[j].y += m[4] * wx + m[5] * wy + m[6] * wz + m[7] * ww;
				pos[j].z += m[8] * wx + m[9] * wy + m[10] * wz + m[11] * ww;
			}
			bounds.AddPoint( pos[j] );
		}
		if ( !bounds.Expand( radius + 0.1f ).LineIntersection( start, end ) ) {
			continue;
		}
		const idMaterial *material = declManager->FindMaterial( (const char *)( blob + c->name ) );
		material = R_RemapShaderBySkin( material, p.customSkin, p.customShader );
		if ( !material || !material->IsDrawn() || ( material->Coverage() != MC_OPAQUE && material->Coverage() != MC_PERFORATED ) ) {
			continue;
		}
		const byte *s = blob + c->strips, *stop = s + c->stripBytes;
		while ( s < stop ) {
			const int len = *s++;
			if ( len < 3 || s + len > stop ) {
				break;
			}
			for ( int j = 2; j < len; j++ ) {
				const int ia = s[j & 1 ? j - 1 : j - 2], ib = s[j & 1 ? j - 2 : j - 1], ic = s[j];
				const idVec3 &a = pos[ia], &b = pos[ib], &d = pos[ic];
				const idVec3 normal = ( a - b ).Cross( d - b );
				const float d1 = normal * ( start - b ), d2 = normal * ( end - b );
				if ( d1 <= d2 || d1 < 0.0f || d2 > 0.0f ) {
					continue;		// from behind, or it does not get there
				}
				const float f = d1 / ( d1 - d2 );
				if ( f >= trace.fraction ) {
					continue;
				}
				const idVec3 point = start + dir * f;
				const bool inside = normal * ( a - point ).Cross( b - point ) <= 0.0f &&
					normal * ( b - point ).Cross( d - point ) <= 0.0f && normal * ( d - point ).Cross( a - point ) <= 0.0f;
				if ( !inside && ( radius <= 0.0f || !( WithinEdge( point, a, b, radius * radius ) ||
						WithinEdge( point, b, d, radius * radius ) || WithinEdge( point, d, a, radius * radius ) ) ) ) {
					continue;
				}
				trace.fraction = f;
				trace.point = p.origin + point * p.axis;
				trace.normal = normal * p.axis;
				trace.material = material;
				trace.entity = &p;
				trace.jointNumber = verts[ia].joint;
			}
			s += len;
		}
	}
	if ( trace.fraction < 1.0f ) {
		trace.normal.Normalize();
	}
	return true;
}

// static models: triangles from main memory, the last vertices are kept
void DrawVideoSurface( const srfTriangles_t *tri, const idRenderEntityLocal *e, bool bright );

ID_INLINE void Corner3( const idDrawVert &v, Out &o, float *normal ) {
	mat_trans_single3_nodiv_nomod( v.xyz.x, v.xyz.y, v.xyz.z, o.x, o.y, o.w );
	o.u = v.st.x;
	o.v = v.st.y;
	normal[0] = v.normal.x;
	normal[1] = v.normal.y;
	normal[2] = v.normal.z;
	normal[3] = 0.0f;
}

ID_INLINE unsigned BakedColor( unsigned color ) {
	return highlight ? Highlight( color ) : color;
}

void CopyColors( const unsigned *baked, int n ) {
	for ( int i = 0; i < n; i++ ) {
		work[i].color = BakedColor( baked[i] );
	}
}

// Triangles whose corners are close to each other in the list, as those of
// most models are: every corner is placed and lit once. Returns how many
// indexes it has drawn.
template<class V, class I>
__attribute__( ( optimize( "O2" ) ) ) int DrawRun( const V *verts, const I *indexes, int numIndexes, bool bright, const unsigned *baked ) {
	int low = 0x7fffffff, high = -1, num = 0;
	for ( ; num + 2 < numIndexes; num += 3 ) {
		int a = low, b = high;
		for ( int k = 0; k < 3; k++ ) {
			const int index = indexes[num + k];
			a = index < a ? index : a;
			b = index > b ? index : b;
		}
		if ( b - a >= MAX_CHUNK_VERTS ) {
			break;
		}
		low = a;
		high = b;
	}
	const int corners = high - low + 1;
	if ( num < corners ) {
		return 0;			// most of them would be for nothing
	}
	bool clip = false;
	for ( int i = 0; i < corners; i++ ) {
		Corner3( verts[low + i], work[i], normals[i] );
		clip |= work[i].w < NEAR_Z;
		work[i].color = brightColor;
	}
	if ( baked ) {
		CopyColors( baked + low, corners );
	} else if ( !bright ) {
		ShadeNormals( corners );
	}
	if ( fog ) {
		FogCorners( work, corners );
	}
	const Out *from = work - low;
	if ( clip ) {
		for ( int i = 0; i < num; i += 3 ) {
			EmitClipped( from[indexes[i]], from[indexes[i + 1]], from[indexes[i + 2]] );
		}
		return num;
	}
	const float depth = depthScale * DC_WORLD_DEPTH, least = leastTurn;
	const Rect rect = clipRect;
	for ( int i = 0; i < corners; i++ ) {
		Project( work[i], depth, rect );
	}
	const bool both = twoSided;
	for ( int i = 0; i < num; i += 3 ) {
		const Out &a = from[indexes[i]], &b = from[indexes[i + 1]], &c = from[indexes[i + 2]];
		if ( ( a.out & b.out & c.out ) || ( !both && Turn( a, b, c ) <= least ) ) {
			continue;
		}
		Keep( 1 );
		Emit( a, false );
		Emit( b, false );
		Emit( c, true );
	}
	return num;
}

// the same for a whole surface, up to where it does not pay
template<class V, class I>
int DrawRuns( const V *verts, const I *indexes, int numIndexes, bool bright, const unsigned *baked ) {
	int done = 0;
	while ( done + 2 < numIndexes ) {
		const int num = DrawRun( verts, indexes + done, numIndexes - done, bright, baked );
		if ( !num ) {
			break;
		}
		done += num;
	}
	return done;
}

// A model of quads that face the viewer, four vertices each. False: it is none.
template<class V, class I>
bool DrawQuads( const V *verts, const I *indexes, int numVerts, int numIndexes, bool bright ) {
	if ( ( numVerts & 3 ) || numIndexes != numVerts / 4 * 6 ) {
		return false;
	}
	for ( int i = 0; i < numVerts; i += 4, indexes += 6 ) {
		for ( int k = 0; k < 6; k++ ) {
			if ( (unsigned)( (int)indexes[k] - i ) > 3 ) {
				return i != 0;
			}
		}
		for ( int k = 0; k < 4; k++ ) {
			Corner3( verts[i + k], work[k], normals[k] );
			work[k].color = brightColor;
		}
		if ( !bright ) {
			ShadeNormals( 4 );
		}
		// the corner that only the second triangle has lies across from the one only the first has
		int only = 6 - ( indexes[0] - i ) - ( indexes[1] - i ) - ( indexes[2] - i ), other = 6 - ( indexes[3] - i ) - ( indexes[4] - i ) - ( indexes[5] - i );
		int side[2], n = 0;
		for ( int k = 0; k < 4 && n < 2; k++ ) {
			if ( k != only && k != other ) {
				side[n++] = k;
			}
		}
		if ( only == other ) {
			return i != 0;
		}
		Out *q[4] = { &work[other], &work[side[0]], &work[side[1]], &work[only] };
		if ( anim.quads == DFRM_FLARE ) {
			// the corner across from the last one first, the direction stays
			const Out *f[4] = { &work[indexes[0] - i], &work[indexes[1] - i], &work[indexes[2] - i], &work[only] };
			while ( f[0] != q[0] ) {
				const Out *t = f[0];
				f[0] = f[1];
				f[1] = f[2];
				f[2] = t;
			}
			DrawFlare( f, anim.spread );
			continue;
		}
		TurnQuad( q, anim.quads );
		if ( anim.matrix ) {
			for ( int k = 0; k < 4; k++ ) {
				MoveTexture( work[k] );
			}
		}
		if ( fog ) {
			FogCorners( work, 4 );
		}
		twoSided = true;
		EmitClipped( *q[0], *q[1], *q[2] );
		EmitClipped( *q[2], *q[1], *q[3] );
	}
	return true;
}

void DrawSurface( const srfTriangles_t *tri, const idRenderEntityLocal *e, bool bright ) {
	TIME_PART( PART_MODEL );
	if ( tri->dcVideo ) {
		DrawVideoSurface( tri, e, bright );
		return;
	}
	if ( !tri->verts ) {
		return;
	}
	const int CACHE = 64;
	int tags[CACHE];
	memset( tags, -1, sizeof( tags ) );
	if ( !bright ) {
		SetupLights( e );
	}
	if ( anim.quads && DrawQuads( tri->verts, tri->indexes, tri->numVerts, tri->numIndexes, bright ) ) {
		return;
	}
	const unsigned *baked = bright ? NULL : BakedColors( tri, tri->numVerts, e );
	const int before = anim.matrix ? 0 : DrawRuns( tri->verts, tri->indexes, tri->numIndexes, bright, baked );
	for ( int i = before; i + 2 < tri->numIndexes; i += 3 ) {
		const Out *t[3];
		Out spare[2];
		for ( int k = 0; k < 3; k++ ) {
			const int index = tri->indexes[i + k];
			Out &o = work[index & ( CACHE - 1 )];
			if ( tags[index & ( CACHE - 1 )] != index ) {
				for ( int j = 0; j < k; j++ ) {
					if ( t[j] == &o ) {		// a corner of this triangle was there
						spare[j] = o;
						t[j] = &spare[j];
					}
				}
				const idDrawVert &v = tri->verts[index];
				tags[index & ( CACHE - 1 )] = index;
				mat_trans_single3_nodiv_nomod( v.xyz.x, v.xyz.y, v.xyz.z, o.x, o.y, o.w );
				o.u = v.st.x;
				o.v = v.st.y;
				o.color = bright ? brightColor : baked ? BakedColor( baked[index] ) : Shade( v.normal );
				if ( anim.matrix ) {
					MoveTexture( o );
				}
				if ( fog ) {
					FogCorners( &o, 1 );
				}
			}
			t[k] = &o;
		}
		EmitClipped( *t[0], *t[1], *t[2] );
	}
	statTris += tri->numIndexes / 3;
}

// Geometry of a static model that moved out of main memory: this header,
// the vertices, 16 bit indexes, the same as strips. Not on the disc in this form, so it stays
// until the model is freed.
struct VideoVertex { float xyz[3]; float st[2]; signed char normal[3]; byte pad; };
struct VideoSurface { int numVerts, numIndexes; float bounds[6]; int stripped, strips, pad[6]; };	// so many indexes, where
struct VideoPiece { unsigned short low, corners, bytes, indexes; };		// then strips like those of the map

ID_INLINE void Corner3( const VideoVertex &v, Out &o, float *normal ) {
	mat_trans_single3_nodiv_nomod( v.xyz[0], v.xyz[1], v.xyz[2], o.x, o.y, o.w );
	o.u = v.st[0];
	o.v = v.st[1];
	normal[0] = v.normal[0] * ( 1.0f / 127.0f );
	normal[1] = v.normal[1] * ( 1.0f / 127.0f );
	normal[2] = v.normal[2] * ( 1.0f / 127.0f );
	normal[3] = 0.0f;
}
static_assert( sizeof( VideoVertex ) == 24 && sizeof( VideoSurface ) == 64, "written in 32 byte blocks" );

struct VideoWriter {
	byte		block[2048] __attribute__( ( aligned( 32 ) ) );
	byte *		dst;
	int			used;

	void Add( const void *data, int size ) {
		memcpy( block + used, data, size );
		used += size;
		if ( used > (int)sizeof( block ) - 32 ) {
			const int whole = used & ~31;
			pvr_txr_load( block, dst, whole );
			dst += whole;
			used -= whole;
			memmove( block, block + whole, used );
		}
	}
	void Finish( void ) {
		if ( used ) {
			memset( block + used, 0, -used & 31 );
			pvr_txr_load( block, dst, ( used + 31 ) & ~31 );
		}
	}
};

// Writes triangles with corners below MAX_CHUNK_VERTS as strips: the number of
// corners, then these. Every other triangle is the other way round.
class StripMaker {
public:
	int Make( const byte *triangles, int num, byte *out ) {
		byte *const begin = out;
		tris = triangles;
		stamp = 0;
		memset( heads, -1, sizeof( heads ) );
		memset( used, 0, sizeof( used ) );
		for ( int i = num * 3 - 1; i >= 0; i-- ) {
			short &head = heads[Hash( tris[i], tris[Next( i )] )];
			next[i] = head;
			head = i;
		}
		for ( int i = 0; i < num; i++ ) {
			if ( used[i] ) {
				continue;
			}
			int most = 0, best = 0;
			for ( int k = 0; k < 3; k++ ) {
				const int n = Follow( i, k, NULL );
				if ( n > most ) {
					most = n;
					best = k;
				}
			}
			*out++ = (byte)most;
			out += Follow( i, best, out );
		}
		return (int)( out - begin );
	}

	static const int MOST = 256;		// triangles

private:
	static int Next( int i ) {
		return i % 3 == 2 ? i - 2 : i + 1;
	}
	static int Hash( int a, int b ) {
		return ( a * 37 + b ) & 511;
	}
	bool Free( int t ) const {
		return !used[t] && seen[t] != stamp;
	}
	// the length of the strip from corner k of a triangle, written if out is given
	int Follow( int t, int k, byte *out ) {
		if ( ++stamp == 1 ) {
			memset( seen, 0, sizeof( seen ) );
		}
		const byte *c = tris + t * 3;
		int a = c[k], b = c[( k + 1 ) % 3], last = c[( k + 2 ) % 3], n = 3;
		if ( out ) {
			out[0] = a;
			out[1] = b;
			out[2] = last;
		}
		for ( ;; ) {
			seen[t] = stamp;
			if ( out ) {
				used[t] = 1;
			}
			a = b;
			b = last;
			if ( n == 255 ) {
				break;
			}
			// the neighbour has this edge the other way round
			const int from = n & 1 ? b : a, to = n & 1 ? a : b;
			int i = heads[Hash( from, to )];
			while ( i >= 0 && !( tris[i] == from && tris[Next( i )] == to && Free( i / 3 ) ) ) {
				i = next[i];
			}
			if ( i < 0 ) {
				break;
			}
			t = i / 3;
			last = tris[Next( Next( i ) )];
			if ( out ) {
				out[n] = last;
			}
			n++;
		}
		return n;
	}

	const byte *	tris;
	int				stamp;
	short			heads[512], next[MOST * 3];
	int				seen[MOST];
	byte			used[MOST];
};

// The strips of a surface, *stripped: of so many indexes. NULL if its triangles
// are too scattered. The caller frees it.
byte *MakeStrips( const srfTriangles_t *tri, int *stripped, int *bytes ) {
	static StripMaker maker;
	static byte local[StripMaker::MOST * 3];
	// at worst 4 bytes for a triangle, and one alone in its piece
	byte *out = (byte *)Mem_Alloc( tri->numIndexes / 3 * ( 4 + sizeof( VideoPiece ) + 1 ) + 4 );
	int at = 0, done = 0;
	while ( done + 2 < tri->numIndexes ) {
		const glIndex_t *from = tri->indexes + done;
		int low = 0x7fffffff, high = -1, num = 0;
		for ( ; done + num + 2 < tri->numIndexes && num < StripMaker::MOST * 3; num += 3 ) {
			const int a = Min( low, (int)Min3( from[num], from[num + 1], from[num + 2] ) );
			const int b = Max( high, (int)Max3( from[num], from[num + 1], from[num + 2] ) );
			if ( b - a >= MAX_CHUNK_VERTS ) {
				break;
			}
			low = a;
			high = b;
		}
		if ( !num || num < high - low + 1 ) {
			break;			// most corners would be for nothing, see DrawRun
		}
		for ( int i = 0; i < num; i++ ) {
			local[i] = from[i] - low;
		}
		VideoPiece piece = { (unsigned short)low, (unsigned short)( high - low + 1 ), 0, (unsigned short)num };
		piece.bytes = maker.Make( local, num / 3, out + at + sizeof( piece ) );
		memcpy( out + at, &piece, sizeof( piece ) );
		at = ( at + sizeof( piece ) + piece.bytes + 1 ) & ~1;
		done += num;
	}
	*stripped = done;
	*bytes = at;
	return out;
}

void *StoreVideo( const srfTriangles_t *tri ) {
	if ( tri->numVerts > 65535 ) {
		return NULL;
	}
	int stripped, stripBytes;
	byte *strips = MakeStrips( tri, &stripped, &stripBytes );
	const int stripsAt = sizeof( VideoSurface ) + tri->numVerts * sizeof( VideoVertex ) + tri->numIndexes * 2;
	const int size = ( stripsAt + stripBytes + 31 ) & ~31;
	pvr_ptr_t mem = AllocVideo( size );
	if ( !mem ) {
		Mem_Free( strips );
		return NULL;
	}
	static VideoWriter w;
	w.dst = (byte *)mem;
	w.used = 0;
	VideoSurface head = { tri->numVerts, tri->numIndexes, {}, stripped, stripsAt, {} };
	memcpy( head.bounds, &tri->bounds, sizeof( head.bounds ) );
	w.Add( &head, sizeof( head ) );
	for ( int i = 0; i < tri->numVerts; i++ ) {
		const idDrawVert &v = tri->verts[i];
		VideoVertex o;
		memset( &o, 0, sizeof( o ) );
		for ( int k = 0; k < 3; k++ ) {
			o.xyz[k] = v.xyz[k];
			o.normal[k] = (signed char)( idMath::ClampFloat( -1.0f, 1.0f, v.normal[k] ) * 127.0f );
		}
		o.st[0] = v.st[0];
		o.st[1] = v.st[1];
		w.Add( &o, sizeof( o ) );
	}
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		const unsigned short index = tri->indexes[i];
		w.Add( &index, 2 );
	}
	for ( int i = 0; i < stripBytes; i += 32 ) {		// it takes no more at once
		w.Add( strips + i, Min( 32, stripBytes - i ) );
	}
	w.Finish();
	Mem_Free( strips );
	dcache_inval_range( (uintptr_t)Cached( mem ), size );
	return mem;
}

void DrawVideoSurface( const srfTriangles_t *tri, const idRenderEntityLocal *e, bool bright ) {
	const byte *p = Cached( tri->dcVideo );
	const VideoSurface &head = *(const VideoSurface *)p;
	const VideoVertex *verts = (const VideoVertex *)( p + sizeof( head ) );
	const unsigned short *indexes = (const unsigned short *)( verts + head.numVerts );
	const int CACHE = 64;
	int tags[CACHE];
	memset( tags, -1, sizeof( tags ) );
	if ( !bright ) {
		SetupLights( e );
	}
	if ( anim.quads && DrawQuads( verts, indexes, head.numVerts, head.numIndexes, bright ) ) {
		return;
	}
	const unsigned *baked = bright ? NULL : BakedColors( tri, head.numVerts, e );
	if ( !anim.matrix ) {
		const byte *s = p + head.strips;
		for ( int done = 0; done < head.stripped; ) {
			const VideoPiece &piece = *(const VideoPiece *)s;
			s += sizeof( piece );
			const int n = piece.corners;
			const VideoVertex *v = verts + piece.low;
			bool clip = false;
			for ( int i = 0; i < n; i++ ) {
				Corner3( v[i], work[i], normals[i] );
				clip |= work[i].w < NEAR_Z;
				work[i].color = brightColor;
			}
			if ( baked ) {
				CopyColors( baked + piece.low, n );
			} else if ( !bright ) {
				ShadeNormals( n );
			}
			EmitStrips( s, piece.bytes, n, clip );
			s += ( piece.bytes + 1 ) & ~1;
			done += piece.indexes;
		}
	}
	for ( int i = anim.matrix ? 0 : head.stripped; i + 2 < head.numIndexes; i += 3 ) {
		const Out *t[3];
		Out spare[2];
		for ( int k = 0; k < 3; k++ ) {
			const int index = indexes[i + k];
			Out &o = work[index & ( CACHE - 1 )];
			if ( tags[index & ( CACHE - 1 )] != index ) {
				for ( int j = 0; j < k; j++ ) {
					if ( t[j] == &o ) {		// a corner of this triangle was there
						spare[j] = o;
						t[j] = &spare[j];
					}
				}
				const VideoVertex &v = verts[index];
				tags[index & ( CACHE - 1 )] = index;
				mat_trans_single3_nodiv_nomod( v.xyz[0], v.xyz[1], v.xyz[2], o.x, o.y, o.w );
				o.u = v.st[0];
				o.v = v.st[1];
				o.color = bright ? brightColor : baked ? BakedColor( baked[index] ) : Shade( idVec3( v.normal[0], v.normal[1], v.normal[2] ) * ( 1.0f / 127.0f ) );
				if ( anim.matrix ) {
					MoveTexture( o );
				}
				if ( fog ) {
					FogCorners( &o, 1 );
				}
			}
			t[k] = &o;
		}
		EmitClipped( *t[0], *t[1], *t[2] );
	}
	statTris += head.numIndexes / 3;
}

// ----------------------------------------------------------------- shadows

// Characters throw shadows on the map: every larger limb is a box around the
// vertices that follow its joint, drawn out along the light down to the floor.
// The PVR darkens the opaque surfaces inside of these volumes by itself, the
// CPU only sends them. Convex volumes stay closed when the near plane cuts them.
const int	MAX_LIMBS = 14;
const int	MAX_CASTERS = 6;		// a head is an entity of its own
const float	SHADOW_REACH = 320.0f;

struct ShadowBox { short joint; idVec3 center, extent; };
struct ShadowModel { unsigned hash; int num, lastUsed; ShadowBox box[MAX_LIMBS]; };
struct Caster { const idRenderEntityLocal *entity; const ShadowBox *box; int num; float distance; };
struct ShadowLight { const idRenderEntityLocal *entity; int lastUsed, nextLook; bool lit; idVec3 dir, to, origin; };

ShadowModel	shadowModels[10];
Caster		casters[MAX_CASTERS];
int			numCasters;

// Doors, crates and other things: a few boxes around the parts of the model.
const int	MAX_PARTS = 4;
const int	MAX_THINGS = 6;
const float	THING_REACH = 700.0f;		// from the viewer
struct ShadowThing { unsigned hash; int num, lastUsed; ShadowBox box[MAX_PARTS]; };

ShadowThing	shadowThings[32];
Caster		things[MAX_THINGS];
int			numThings, newThing;		// newThing: the frame that measured one
ShadowLight	shadowLights[24];
pvr_modifier_vol_t	volume[64] __attribute__( ( aligned( 32 ) ) );
int			volumeTris;

// The boxes come from the weights of the model, once.
const ShadowModel *LimbsOf( unsigned hash, const byte *blob, int numJoints ) {
	ShadowModel *m = &shadowModels[0];
	for ( ShadowModel &x : shadowModels ) {
		if ( x.hash == hash ) {
			x.lastUsed = frame;
			return &x;
		}
		if ( x.lastUsed < m->lastUsed ) {
			m = &x;
		}
	}
	if ( numJoints > 256 ) {
		return NULL;
	}
	idBounds *bounds = (idBounds *)Mem_Alloc( numJoints * sizeof( idBounds ) );
	for ( int i = 0; i < numJoints; i++ ) {
		bounds[i].Clear();
	}
	const int num = *(const int *)blob;
	const SkinChunk *c = (const SkinChunk *)( blob + 32 );
	for ( int i = 0; i < num; i++, c++ ) {
		const SkinVertex *v = (const SkinVertex *)( blob + c->verts );
		const SkinWeight *w = (const SkinWeight *)( blob + c->weights );
		for ( int k = 0; k < c->numVerts; k++, v++ ) {
			for ( int j = 0; j < v->numWeights; j++, w++ ) {
				if ( w->bias > 26000 && w->joint < numJoints ) {
					const float f = c->scale * 65535.0f / w->bias;
					bounds[w->joint].AddPoint( idVec3( w->xyz[0] * f, w->xyz[1] * f, w->xyz[2] * f ) );
				}
			}
		}
	}
	m->hash = hash;
	m->num = 0;
	m->lastUsed = frame;
	float sizes[MAX_LIMBS];
	for ( int i = 0; i < numJoints; i++ ) {
		if ( bounds[i].IsCleared() ) {
			continue;
		}
		const idVec3 e = ( bounds[i][1] - bounds[i][0] ) * 0.5f;
		const float size = e.x * e.y + e.y * e.z + e.z * e.x;
		if ( size < 6.0f ) {
			continue;			// fingers, eyes
		}
		int at = m->num;
		if ( at < MAX_LIMBS ) {
			m->num++;
		} else {
			at = 0;
			for ( int k = 1; k < MAX_LIMBS; k++ ) {
				if ( sizes[k] < sizes[at] ) {
					at = k;
				}
			}
			if ( sizes[at] >= size ) {
				continue;
			}
		}
		sizes[at] = size;
		m->box[at].joint = i;
		m->box[at].center = bounds[i].GetCenter();
		m->box[at].extent = e * 0.85f;		// the box is wider than the limb
	}
	Mem_Free( bounds );
	return m;
}

// room for one more, or that of the most distant if it is closer
Caster *NextCaster( Caster *list, int &num, int most, float distance ) {
	int at = num;
	if ( at < most ) {
		num++;
	} else {
		at = 0;
		for ( int i = 1; i < most; i++ ) {
			if ( list[i].distance > list[at].distance ) {
				at = i;
			}
		}
		if ( list[at].distance <= distance ) {
			return NULL;
		}
	}
	list[at].distance = distance;
	return &list[at];
}

void AddCaster( const idRenderEntityLocal *e, const byte *blob, unsigned hash ) {
	const renderEntity_t &p = e->parms;
	if ( !shadowsOn || p.noShadow || p.weaponDepthHack || p.numJoints <= 0 ) {
		return;
	}
	const float distance = ( p.origin - view.origin ).LengthSqr();
	if ( distance > 900.0f * 900.0f ) {
		return;
	}
	if ( Caster *c = NextCaster( casters, numCasters, MAX_CASTERS, distance ) ) {
		const ShadowModel *m = LimbsOf( hash, blob, p.numJoints );
		c->entity = e;
		c->box = m ? m->box : NULL;
		c->num = m ? m->num : 0;
	}
}

// Every triangle that throws a shadow, in the space of the model: of a model
// in the map file, otherwise of one in memory.
template<class F>
void EachSolid( const byte *blob, const idRenderModel *model, F use ) {
	if ( blob ) {
		const int num = *(const int *)blob;
		const Chunk *c = (const Chunk *)( blob + 32 );
		for ( int i = 0; i < num; i++, c++ ) {
			if ( c->material >= numMaterials || materials[c->material].mode != OPAQUE_MODE ) {
				continue;
			}
			const Vertex *v = (const Vertex *)( blob + c->data );
			const byte *s = (const byte *)( v + c->numVerts ), *end = s + c->stripBytes;
			for ( ; s < end && *s >= 3; s += *s + 1 ) {
				for ( int k = 3; k <= *s; k++ ) {
					idVec3 t[3];
					for ( int n = 0; n < 3; n++ ) {
						const short *p = v[s[k - n]].xyz;
						t[n].Set( c->origin[0] + p[0] * 0.125f, c->origin[1] + p[1] * 0.125f, c->origin[2] + p[2] * 0.125f );
					}
					use( t );
				}
			}
		}
		return;
	}
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *s = model->Surface( i );
		const srfTriangles_t *tri = s->geometry;
		if ( !tri || !s->shader || !s->shader->IsDrawn() || !s->shader->SurfaceCastsShadow() || s->shader->Coverage() != MC_OPAQUE ) {
			continue;
		}
		idVec3 t[3];
		if ( tri->dcVideo ) {
			const byte *p = Cached( tri->dcVideo );
			const VideoSurface &head = *(const VideoSurface *)p;
			const VideoVertex *verts = (const VideoVertex *)( p + sizeof( head ) );
			const unsigned short *indexes = (const unsigned short *)( verts + head.numVerts );
			for ( int k = 0; k + 2 < head.numIndexes; k += 3 ) {
				for ( int n = 0; n < 3; n++ ) {
					const float *xyz = verts[indexes[k + n]].xyz;
					t[n].Set( xyz[0], xyz[1], xyz[2] );
				}
				use( t );
			}
		} else if ( tri->verts ) {
			for ( int k = 0; k + 2 < tri->numIndexes; k += 3 ) {
				for ( int n = 0; n < 3; n++ ) {
					t[n] = tri->verts[tri->indexes[k + n]].xyz;
				}
				use( t );
			}
		}
	}
}

// Splits the model where that leaves out the most air. What a person fits in
// (the cabin of a lift) and what one looks through (railings) has no shadow.
void MeasureThing( ShadowThing &m, const byte *blob, const idRenderModel *model ) {
	const int MAX_TRIS = 4096;
	struct Tri { short b[2][3]; byte part; };
	int count = 0;
	EachSolid( blob, model, [&]( const idVec3 * ) { count++; } );
	m.num = 0;
	if ( !count || count > MAX_TRIS ) {
		return;
	}
	Tri *tris = (Tri *)malloc( count * sizeof( Tri ) );
	if ( !tris ) {
		return;
	}
	int at = 0;
	EachSolid( blob, model, [&]( const idVec3 *t ) {
		for ( int a = 0; a < 3; a++ ) {
			tris[at].b[0][a] = (short)idMath::ClampFloat( -32000.0f, 32000.0f, Min3( t[0][a], t[1][a], t[2][a] ) * 8.0f );
			tris[at].b[1][a] = (short)idMath::ClampFloat( -32000.0f, 32000.0f, Max3( t[0][a], t[1][a], t[2][a] ) * 8.0f );
		}
		tris[at++].part = 0;
	} );
	struct Box {
		int lo[3], hi[3];
		void Clear() { lo[0] = lo[1] = lo[2] = 1 << 20; hi[0] = hi[1] = hi[2] = -( 1 << 20 ); }
		void Add( const Tri &t ) {
			for ( int a = 0; a < 3; a++ ) {
				lo[a] = Min( lo[a], (int)t.b[0][a] );
				hi[a] = Max( hi[a], (int)t.b[1][a] );
			}
		}
		float Volume() const { return hi[0] < lo[0] ? 0.0f : ( hi[0] - lo[0] + 8.0f ) * ( hi[1] - lo[1] + 8.0f ) * ( hi[2] - lo[2] + 8.0f ); }
	};
	Box part[MAX_PARTS];
	part[0].Clear();
	for ( int i = 0; i < count; i++ ) {
		part[0].Add( tris[i] );
	}
	int num = 1;
	while ( num < MAX_PARTS ) {
		float best = 0.0f;
		int bestPart = 0, bestAxis = 0, bestAt = 0;
		for ( int n = 0; n < num; n++ ) {
			const float all = part[n].Volume();
			for ( int a = 0; a < 3; a++ ) {
				for ( int q = 1; q < 6; q++ ) {
					const int where = part[n].lo[a] * 2 + ( part[n].hi[a] - part[n].lo[a] ) * 2 * q / 6;
					Box half[2];
					half[0].Clear();
					half[1].Clear();
					for ( int i = 0; i < count; i++ ) {
						if ( tris[i].part == n ) {
							half[tris[i].b[0][a] + tris[i].b[1][a] > where].Add( tris[i] );
						}
					}
					const float saved = all - half[0].Volume() - half[1].Volume();
					if ( saved > all * 0.35f && saved > best ) {
						best = saved;
						bestPart = n;
						bestAxis = a;
						bestAt = where;
					}
				}
			}
		}
		if ( best <= 0.0f ) {
			break;
		}
		part[bestPart].Clear();
		part[num].Clear();
		for ( int i = 0; i < count; i++ ) {
			if ( tris[i].part == bestPart ) {
				if ( tris[i].b[0][bestAxis] + tris[i].b[1][bestAxis] > bestAt ) {
					tris[i].part = num;
				}
				part[tris[i].part].Add( tris[i] );
			}
		}
		num++;
	}
	// how much of its sides a part fills, and how round it is
	const int GRID = 12;
	byte seen[MAX_PARTS][GRID][GRID];
	float corner[MAX_PARTS][3];
	int broad[MAX_PARTS];			// the axis across the largest side
	for ( int n = 0; n < num; n++ ) {
		broad[n] = 0;
		for ( int a = 1; a < 3; a++ ) {
			if ( part[n].hi[a] - part[n].lo[a] < part[n].hi[broad[n]] - part[n].lo[broad[n]] ) {
				broad[n] = a;
			}
		}
	}
	memset( seen, 0, sizeof( seen ) );
	memset( corner, 0, sizeof( corner ) );
	at = 0;
	EachSolid( blob, model, [&]( const idVec3 *t ) {
		const int n = tris[at++].part;
		const int u = ( broad[n] + 1 ) % 3, w = ( broad[n] + 2 ) % 3;
		float x[3], y[3];
		for ( int k = 0; k < 3; k++ ) {
			x[k] = ( t[k][u] * 8.0f - part[n].lo[u] ) * GRID / ( part[n].hi[u] - part[n].lo[u] + 1 ) - 0.5f;
			y[k] = ( t[k][w] * 8.0f - part[n].lo[w] ) * GRID / ( part[n].hi[w] - part[n].lo[w] + 1 ) - 0.5f;
		}
		const float turn = ( x[1] - x[0] ) * ( y[2] - y[0] ) - ( y[1] - y[0] ) * ( x[2] - x[0] );
		for ( int gy = Max( (int)Min3( y[0], y[1], y[2] ), 0 ); gy < GRID && gy <= Max3( y[0], y[1], y[2] ) && turn; gy++ ) {
			for ( int gx = Max( (int)Min3( x[0], x[1], x[2] ), 0 ); gx < GRID && gx <= Max3( x[0], x[1], x[2] ); gx++ ) {
				bool in = true;
				for ( int k = 0; k < 3 && in; k++ ) {
					const int o = ( k + 1 ) % 3;
					in = ( ( x[o] - x[k] ) * ( gy - y[k] ) - ( y[o] - y[k] ) * ( gx - x[k] ) ) * turn >= 0.0f;
				}
				seen[n][gy][gx] |= in;
			}
		}
		for ( int k = 0; k < 3; k++ ) {
			float d[3];
			for ( int a = 0; a < 3; a++ ) {
				d[a] = idMath::Fabs( t[k][a] * 16.0f - ( part[n].lo[a] + part[n].hi[a] ) ) / ( part[n].hi[a] - part[n].lo[a] + 1 );
			}
			for ( int a = 0; a < 3; a++ ) {
				corner[n][a] = Max( corner[n][a], d[( a + 1 ) % 3] + d[( a + 2 ) % 3] );
			}
		}
	} );
	free( tris );
	for ( int n = 0; n < num; n++ ) {
		ShadowBox &b = m.box[m.num];
		b.joint = -1;
		for ( int a = 0; a < 3; a++ ) {
			b.center[a] = ( part[n].lo[a] + part[n].hi[a] ) * ( 1.0f / 16.0f );
			b.extent[a] = ( part[n].hi[a] - part[n].lo[a] ) * ( 1.0f / 16.0f );
		}
		if ( Max3( b.extent.x, b.extent.y, b.extent.z ) < 4.0f || Min3( b.extent.x, b.extent.y, b.extent.z ) > 32.0f ) {
			continue;
		}
		int filled = 0;
		for ( int k = 0; k < GRID * GRID; k++ ) {
			filled += seen[n][k / GRID][k % GRID];
		}
		if ( filled < GRID * GRID / 2 ) {
			continue;
		}
		for ( int a = 0; a < 3; a++ ) {
			if ( corner[n][a] < 1.6f ) {		// a barrel, not a crate
				b.extent[( a + 1 ) % 3] *= 0.89f;
				b.extent[( a + 2 ) % 3] *= 0.89f;
				break;
			}
		}
		for ( int a = 0; a < 3; a++ ) {
			b.extent[a] = Max( b.extent[a], 0.5f );
		}
		m.num++;
	}
}

// Returns true if the entity throws a shadow. It takes none then: its sides
// are those of the volume.
bool AddThing( const idRenderEntityLocal *e, unsigned hash, const byte *blob, int viewID ) {
	const renderEntity_t &p = e->parms;
	if ( !shadowsOn || p.noShadow || p.weaponDepthHack || ( p.suppressShadowInViewID && p.suppressShadowInViewID == viewID ) ) {
		return false;
	}
	const float radius = ( e->referenceBounds[1] - e->referenceBounds[0] ).Length() * 0.5f;
	const float distance = ( p.origin + e->referenceBounds.GetCenter() * p.axis - view.origin ).LengthSqr();
	// small on the screen, or the side of a room
	if ( radius < 9.0f || radius > 220.0f || distance > THING_REACH * THING_REACH || distance > radius * radius * 40.0f * 40.0f ) {
		return false;
	}
	ShadowThing *m = &shadowThings[0];
	bool found = false;
	for ( ShadowThing &x : shadowThings ) {
		if ( x.hash == hash && x.lastUsed ) {
			m = &x;
			found = true;
			break;
		}
		if ( x.lastUsed < m->lastUsed ) {
			m = &x;
		}
	}
	if ( !found ) {
		if ( newThing == frame || m->lastUsed == frame ) {
			return false;		// one per frame, only what is seen counts
		}
		newThing = frame;
		m->hash = hash;
		MeasureThing( *m, blob, p.hModel );
	}
#ifdef DC_FRAMESTATS
	if ( !found ) {
		common->Printf( "[SHADOW] %s: %d boxes, first %s\n", p.hModel->Name(), m->num, m->num ? m->box[0].extent.ToString( 0 ) : "-" );
	}
#endif
	m->lastUsed = frame;
	if ( !m->num ) {
		return false;
	}
	Caster *c = NextCaster( things, numThings, MAX_THINGS, distance );
	if ( !c ) {
		return false;
	}
	c->entity = e;
	c->box = m->box;
	c->num = m->num;
	return true;
}

// The strongest light that reaches the entity. Looks again a few times per
// second, in between the shadow turns slowly.
const ShadowLight *LightOf( const idRenderEntityLocal *e, const idVec3 &center, bool thing ) {
	const float radius = ( e->referenceBounds[1] - e->referenceBounds[0] ).Length() * 0.5f;
	ShadowLight *s = &shadowLights[0];
	bool found = false;
	for ( ShadowLight &x : shadowLights ) {
		if ( x.entity == e && x.lastUsed >= frame - 2 ) {
			s = &x;
			found = true;
			break;
		}
		if ( x.lastUsed < s->lastUsed ) {
			s = &x;
		}
	}
	s->lastUsed = frame;
	if ( found && frame < s->nextLook && ( !s->lit || center.Compare( s->origin, 0.1f ) ) ) {
		if ( s->lit ) {			// it rests, so does the light
			s->dir += ( s->to - s->dir ) * 0.2f;
			s->dir.Normalize();
		}
		return s;
	}
	s->origin = center;
	SetupLights( e );
	float total = lights.ambient.x + lights.ambient.y + lights.ambient.z, best = 0.0f;
	idVec3 dir( 0.0f, 0.0f, -1.0f );
	if ( found && frame < s->nextLook ) {
		// the same light as before: the one closest to its direction
		for ( int i = 0; i < lights.num; i++ ) {
			const idVec3 d = -( lights.dir[i] * e->parms.axis );
			if ( d * s->dir > best ) {
				best = d * s->dir;
				dir = d;
			}
		}
		if ( best <= 0.0f ) {
			dir = s->dir;
		}
	} else {
		s->nextLook = frame + 10 + ( e->index & 3 );
		for ( int i = 0; i < lights.num; i++ ) {
			const float strength = lights.color[i].x + lights.color[i].y + lights.color[i].z;
			total += strength;
			if ( strength <= best || ( thing && ( lights.origin[i] - center ).LengthSqr() < Square( radius + 8.0f ) ) ) {
				continue;		// weaker, or it is the lamp itself
			}
			trace_t tr;
			collisionModelManager->Translation( &tr, center, lights.origin[i], NULL, mat3_identity, CONTENTS_SOLID, 0, vec3_origin, mat3_identity );
			// lamps are often inside of their housing
			if ( tr.fraction < 1.0f && ( tr.endpos - lights.origin[i] ).LengthSqr() > 32.0f * 32.0f ) {
				continue;
			}
			best = strength;
			dir = -( lights.dir[i] * e->parms.axis );
		}
		s->lit = best > 45.0f && best > total * 0.3f;
	}
	if ( !found || s->entity != e ) {
		s->dir = dir;
	} else {
		s->dir += ( dir - s->dir ) * 0.2f;
	}
	s->entity = e;
	s->to = dir;
	s->dir.Normalize();
	return s;
}

ID_INLINE void AddVolumeTri( const Out &a, const Out &b, const Out &c ) {
	pvr_modifier_vol_t &t = volume[volumeTris++];
	const float ia = 1.0f / a.w, ib = 1.0f / b.w, ic = 1.0f / c.w;
	t.flags = PVR_CMD_VERTEX_EOL;
	t.ax = a.x * ia; t.ay = a.y * ia; t.az = ia * DC_WORLD_DEPTH;
	t.bx = b.x * ib; t.by = b.y * ib; t.bz = ib * DC_WORLD_DEPTH;
	t.cx = c.x * ic; t.cy = c.y * ic; t.cz = ic * DC_WORLD_DEPTH;
}

// a box drawn out from its 8 corners near to those far, both on the screen
void SubmitVolume( const Out *nearer, const Out *farther, const int *away ) {
	const Out *quads[12][4];
	int num = 0;
	bool in = false, clip = false;
	for ( int i = 0; i < 8; i++ ) {
		in |= nearer[i].w >= NEAR_Z || farther[i].w >= NEAR_Z;
		clip |= nearer[i].w < NEAR_Z || farther[i].w < NEAR_Z;
	}
	if ( !in ) {
		return;
	}
	for ( int k = 0; k < 3; k++ ) {
		const int i = ( k + 1 ) % 3, j = ( k + 2 ) % 3, bk = 1 << k, bi = 1 << i, bj = 1 << j;
		// the side of this axis that faces the light stays, the other one moves
		for ( int side = 0; side < 2; side++ ) {
			const int at = side ? bk : 0;
			const Out *v = side == away[k] ? farther : nearer;
			const Out **q = quads[num++];
			q[0] = &v[at];
			q[1] = &v[at | bi];
			q[2] = &v[at | bi | bj];
			q[3] = &v[at | bj];
		}
		// between a side that stays and one that moves
		for ( int side = 0; side < 2; side++ ) {
			const int at = ( away[i] == side ? bi : 0 ) | ( away[j] == side ? 0 : bj );
			const Out **q = quads[num++];
			q[0] = &nearer[at];
			q[1] = &nearer[at | bk];
			q[2] = &farther[at | bk];
			q[3] = &farther[at];
		}
	}
	volumeTris = 0;
	if ( !clip ) {
		for ( int i = 0; i < num; i++ ) {
			AddVolumeTri( *quads[i][0], *quads[i][1], *quads[i][2] );
			AddVolumeTri( *quads[i][0], *quads[i][2], *quads[i][3] );
		}
	} else {
		Out cut[24];
		int cuts = 0;
		for ( int i = 0; i < num; i++ ) {
			Out poly[6];
			int n = 0;
			for ( int k = 0; k < 4; k++ ) {
				const Out &p = *quads[i][k], &q = *quads[i][( k + 1 ) & 3];
				if ( p.w >= NEAR_Z ) {
					poly[n++] = p;
				}
				if ( ( p.w >= NEAR_Z ) != ( q.w >= NEAR_Z ) ) {
					poly[n] = p.w < q.w ? Cut( p, q ) : Cut( q, p );	// the same point from both sides
					if ( cuts < 24 ) {
						cut[cuts++] = poly[n];
					}
					n++;
				}
			}
			for ( int k = 2; k < n; k++ ) {
				AddVolumeTri( poly[0], poly[k - 1], poly[k] );
			}
		}
		if ( cuts >= 3 ) {
			// the hole in the near plane: convex, so its corners go around the middle
			float mx = 0.0f, my = 0.0f, angle[24];
			for ( int i = 0; i < cuts; i++ ) {
				mx += cut[i].x;
				my += cut[i].y;
			}
			mx /= cuts;
			my /= cuts;
			for ( int i = 0; i < cuts; i++ ) {
				const Out o = cut[i];
				const float a = atan2f( o.y - my, o.x - mx );
				int k = i;
				for ( ; k > 0 && angle[k - 1] > a; k-- ) {
					angle[k] = angle[k - 1];
					cut[k] = cut[k - 1];
				}
				angle[k] = a;
				cut[k] = o;
			}
			for ( int i = 2; i < cuts; i++ ) {
				if ( cut[i].x != cut[i - 1].x || cut[i].y != cut[i - 1].y ) {
					AddVolumeTri( cut[0], cut[i - 1], cut[i] );
				}
			}
		}
	}
	if ( volumeTris < 4 ) {
		return;
	}
	if ( scaled ) {
		for ( int i = 0; i < volumeTris; i++ ) {
			pvr_modifier_vol_t &t = volume[i];
			t.ax *= scaleX;
			t.bx *= scaleX;
			t.cx *= scaleX;
			t.ay = t.ay * scaleY + moveY;
			t.by = t.by * scaleY + moveY;
			t.cy = t.cy * scaleY + moveY;
		}
	}
	pvr_mod_hdr_t header __attribute__( ( aligned( 32 ) ) );
	pvr_mod_compile( &header, PVR_LIST_OP_MOD, PVR_MODIFIER_OTHER_POLY, PVR_CULLING_NONE );
	pvr_prim( &header, sizeof( header ) );
	pvr_prim( volume, ( volumeTris - 1 ) * sizeof( volume[0] ) );
	pvr_mod_compile( &header, PVR_LIST_OP_MOD, PVR_MODIFIER_INCLUDE_LAST_POLY, PVR_CULLING_NONE );
	pvr_prim( &header, sizeof( header ) );
	pvr_prim( &volume[volumeTris - 1], sizeof( volume[0] ) );
	statShadowTris += volumeTris;
	kept += volumeTris * 48;
}

void DrawShadows( void ) {
	if ( !numCasters && !numThings ) {
		return;
	}
	pvr_list_begin( PVR_LIST_OP_MOD );
	for ( int i = 0; i < numCasters + numThings; i++ ) {
		const Caster &c = i < numCasters ? casters[i] : things[i - numCasters];
		const idRenderEntityLocal *e = c.entity;
		if ( !c.num || kept > FOR_EFFECTS ) {
			continue;
		}
		const renderEntity_t &p = e->parms;
		const idVec3 center = p.origin + e->referenceBounds.GetCenter() * p.axis;
		const ShadowLight *light = LightOf( e, center, i >= numCasters );
		if ( !light->lit ) {
			continue;
		}
		trace_t tr;
		collisionModelManager->Translation( &tr, center, center + light->dir * SHADOW_REACH, NULL, mat3_identity, CONTENTS_SOLID, 0, vec3_origin, mat3_identity );
		if ( tr.fraction >= 1.0f || tr.fraction <= 0.0f ) {
			continue;
		}
		const float slope = -( tr.c.normal * light->dir );
		const float level = tr.c.normal * tr.endpos;
		const idVec3 dir = light->dir * p.axis.Transpose();
		LoadMatrix( p.origin, p.axis, 1.0f );
		for ( int k = 0; k < c.num; k++ ) {
			const ShadowBox &b = c.box[k];
			if ( b.joint >= p.numJoints ) {
				continue;
			}
			static const float still[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
			const float *m = b.joint < 0 ? still : p.joints[b.joint].ToFloatPtr();
			const idVec3 mid( m[0] * b.center.x + m[1] * b.center.y + m[2] * b.center.z + m[3],
				m[4] * b.center.x + m[5] * b.center.y + m[6] * b.center.z + m[7],
				m[8] * b.center.x + m[9] * b.center.y + m[10] * b.center.z + m[11] );
			idVec3 axis[3];
			int away[3];
			for ( int a = 0; a < 3; a++ ) {
				axis[a].Set( m[a] * b.extent[a], m[4 + a] * b.extent[a], m[8 + a] * b.extent[a] );
				away[a] = axis[a] * dir > 0.0f;
			}
			// to the surface below, and a little through it
			float length = tr.fraction * SHADOW_REACH;
			if ( slope > 0.2f ) {
				length = ( tr.c.normal * ( p.origin + mid * p.axis ) - level ) / slope;
			}
			length = idMath::ClampFloat( 0.0f, SHADOW_REACH, length ) + b.extent.Length() + 6.0f;
			Out nearer[8], farther[8];
			for ( int c = 0; c < 8; c++ ) {
				const idVec3 v = mid + ( c & 1 ? axis[0] : -axis[0] ) + ( c & 2 ? axis[1] : -axis[1] ) + ( c & 4 ? axis[2] : -axis[2] );
				const idVec3 f = v + dir * length;
				mat_trans_single3_nodiv_nomod( v.x, v.y, v.z, nearer[c].x, nearer[c].y, nearer[c].w );
				mat_trans_single3_nodiv_nomod( f.x, f.y, f.z, farther[c].x, farther[c].y, farther[c].w );
				nearer[c].u = nearer[c].v = farther[c].u = farther[c].v = 0.0f;
				nearer[c].color = farther[c].color = 0;
			}
			SubmitVolume( nearer, farther, away );
		}
	}
	pvr_list_finish();
}

// ------------------------- flashlight, muzzle flashes, projectiles, explosions

// The light of the map is in its vertices. What the player carries, projectiles
// and explosions light the map in a second pass: the triangles inside of it are drawn again, cut
// into pieces small enough for a round spot, and added with their texture.
const int	MAX_BEAMS = 4;
const int	MAX_LIT = 80;
const int	MAX_LIT_TRIS = 600;		// per frame, only what is seen counts
const float	RELIEF_DEPTH = 1.5f;		// 1: as steep as the normal map says
const float	RELIEF_REACH = 350.0f;		// too fine to be seen beyond

struct Beam {
	bool	point;
	idVec3	origin, dir, right, up;		// right and up: 1 at the edge of the cone, distance 1
	idVec3	color;						// 0..255
	float	end, tangent;
	float	rank;						// the player's own first, then what is bright on the screen
	idVec3	eye;						// the view
} beams[MAX_BEAMS], beam;				// beam: in the space of the item
int		numBeams, bumpBeam;			// the one that shows the relief
struct Lit { const byte *blob; const Chunk *chunk; const idRenderEntityLocal *entity; int beam; float key; };
Lit		lit[MAX_LIT];
int		numLit;
struct LitVertex { idVec3 p, n, c; float u, v, light; int out; Out o; };	// c: place in the light, out: beyond its sides
int		litBudget;

// Triangles that show the relief are drawn twice. First their normal map, for
// which the PVR computes how bright each texel is, into the alpha of the
// picture; then the light, times that alpha.
struct Relief { Out o[3]; unsigned bump[3]; bool near; };	// near: not projected yet, may cross the near plane
const int	MAX_RELIEF = 48;
Relief		relief[MAX_RELIEF];
int			numRelief;
bool		bumped;					// this chunk
Resource *	bumpTexture;
const Material *bumpMaterial;
idVec3		faceS, faceT, faceN;	// directions of the texture on the triangle, and out of it

void FindBeams( const idRenderWorldLocal *world, int viewID ) {
	numBeams = 0;
	numLit = 0;
	if ( !r_dcWorldLight.GetBool() ) {
		return;
	}
	for ( int i = 0; i < world->lightDefs.Num(); i++ ) {
		const idRenderLightLocal *l = world->lightDefs[i];
		if ( !l || ( !l->parms.lightId && !l->parms.dcMoved ) || ( l->lightShader && ( l->lightShader->IsFogLight() || l->lightShader->IsBlendLight() ) ) || ( l->parms.allowLightInViewID && l->parms.allowLightInViewID != viewID ) ||
				( l->parms.allowLightInViewID && l->parms.allowLightInViewID != viewID ) ||
				( l->parms.suppressLightInViewID && l->parms.suppressLightInViewID == viewID ) ) {
			continue;
		}
		const renderLight_t &p = l->parms;
		Beam b;
		b.eye = view.origin;
		b.rank = p.lightId == DC_LIGHTID_MOVING || p.dcMoved ? 0.0f : 1e9f;
		b.point = p.pointLight;
		b.origin = l->globalLightOrigin;
		b.color.Set( p.shaderParms[0], p.shaderParms[1], p.shaderParms[2] );
		if ( p.dcMoved ) {
			b.color = LightColor( world->lightDefs[i] );		// it may flicker
		}
		// some are three times as bright, which would leave a flat white spot
		b.color *= 330.0f / Max( 1.0f, Max3( b.color.x, b.color.y, b.color.z ) );
		if ( b.point ) {
			b.end = Min( p.lightRadius.x, 500.0f );
			b.tangent = 1.0f;
			b.dir = b.right = b.up = vec3_origin;
		} else {
			const float length = p.target.Length(), right = p.right.Length(), up = p.up.Length();
			if ( length < 1.0f || right < 1.0f || up < 1.0f ) {
				continue;
			}
			b.origin = p.origin;
			b.dir = ( p.target * p.axis ) / length;
			b.right = ( p.right * p.axis ) * ( length / ( right * right ) );
			b.up = ( p.up * p.axis ) * ( length / ( up * up ) );
			b.end = Min( length, 1000.0f );
			b.tangent = Max( right, up ) / length;
		}
		const float bright = b.color.x + b.color.y + b.color.z;
		if ( b.end <= 1.0f || bright <= 10.0f ) {
			continue;
		}
		if ( b.rank == 0.0f ) {
			bool outside = false;
			for ( int k = 0; k < 4; k++ ) {
				outside |= view.planes[k].Distance( b.origin ) < -b.end;
			}
			if ( outside ) {
				continue;
			}
			b.rank = bright * b.end / Max( ( b.origin - view.origin ).LengthFast(), 50.0f );
		}
		int at = numBeams;
		if ( at < MAX_BEAMS ) {
			numBeams++;
		} else {
			at = 0;
			for ( int k = 1; k < MAX_BEAMS; k++ ) {
				if ( beams[k].rank < beams[at].rank ) {
					at = k;
				}
			}
			if ( beams[at].rank >= b.rank ) {
				continue;
			}
		}
		beams[at] = b;
	}
	bumpBeam = r_dcBump.GetBool() ? 0 : -1;
	for ( int i = 1; i < numBeams && bumpBeam >= 0; i++ ) {
		const Beam &a = beams[i], &b = beams[bumpBeam];
		if ( a.rank > b.rank || ( a.rank == b.rank && b.point && !a.point ) ) {
			bumpBeam = i;
		}
	}
}

// is a box beyond one side of the cone?
bool OutsideCone( const Beam &b, const idVec3 &center, const idVec3 &ext ) {
	const idVec3 d = center - b.origin;
	for ( int i = 0; i < 4; i++ ) {
		const idVec3 &side = i & 2 ? b.up : b.right;
		const idVec3 out = i & 1 ? -side - b.dir : side - b.dir;
		if ( d * out > idMath::Fabs( out.x ) * ext.x + idMath::Fabs( out.y ) * ext.y + idMath::Fabs( out.z ) * ext.z ) {
			return true;
		}
	}
	return false;
}

void AddLit( const byte *blob, const Chunk *c, const idRenderEntityLocal *e, const idVec3 &center, const idVec3 &ext ) {
	const float radius = ext.Length();
	for ( int i = 0; i < numBeams; i++ ) {
		const Beam &b = beams[i];
		const idVec3 d = center - b.origin;
		float key;		// the middle of the light and what is near first
		if ( b.point ) {
			key = d.LengthFast() - radius;
			if ( key > b.end ) {
				continue;
			}
			if ( b.rank < 1e9f ) {
				key += 5000.0f;		// after what the player carries
			}
		} else {
			const float depth = d * b.dir;
			const float aside = idMath::Sqrt( Max( d.LengthSqr() - depth * depth, 0.0f ) ) - radius;
			if ( depth < -radius || depth > b.end + radius || aside * 0.9f > ( Max( depth, 0.0f ) + radius ) * b.tangent ||
					OutsideCone( b, center, e ? idVec3( radius, radius, radius ) : ext ) ) {
				continue;
			}
			key = Max( depth - radius, 0.0f ) + Max( aside, 0.0f ) * 2.0f;
		}
		int at = numLit;
		if ( at < MAX_LIT ) {
			numLit++;
		} else {
			at = 0;
			for ( int k = 1; k < MAX_LIT; k++ ) {
				if ( lit[k].key > lit[at].key ) {
					at = k;
				}
			}
			if ( lit[at].key <= key ) {
				continue;
			}
		}
		Lit &l = lit[at];
		l.key = key;
		l.blob = blob;
		l.chunk = c;
		l.entity = e;
		l.beam = i;
	}
}

ID_INLINE void Unit( idVec3 &v ) {
	v *= RootInv( Max( v.LengthSqr(), 1e-12f ) );
}

unsigned	litAlpha;

// How the PVR gets the light of a texel: with S and R, the height and the
// direction of its normal, K1 + K2 * sin( S ) + K3 * cos( S ) * cos( R - Q ).
// The corners hold K1, K2, K3 and Q, from the top byte to the lowest.
__attribute__( ( optimize( "O2" ) ) ) void BumpColors( const LitVertex *const v[3], unsigned color[3] ) {
	const float base = beam.point ? 0.0f : 0.35f, rest = 1.0f - base;
	float x[3], y[3], z[3], flat[3], q[3];
	float sx = 0.0f, sy = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		const idVec3 d = beam.origin - v[i]->p;
		const float inv = RootInv( Max( d.LengthSqr(), 1.0f ) );
		x[i] = ( d * faceS ) * inv;
		y[i] = ( d * faceT ) * inv;
		z[i] = idMath::Fabs( d * faceN ) * inv;
		sx += x[i];
		sy += y[i];
	}
	float low = 1e9f, high = -1e9f;
	for ( int i = 0; i < 3; i++ ) {
		const float square = Max( x[i] * x[i] + y[i] * y[i], 1e-6f );
		flat[i] = square * RootInv( square );
		q[i] = idMath::ATan16( y[i], x[i] ) * ( 128.0f / idMath::PI );
		if ( i ) {
			q[i] += q[i] - q[0] > 128.0f ? -256.0f : q[i] - q[0] < -128.0f ? 256.0f : 0.0f;
		}
		low = Min( low, q[i] );
		high = Max( high, q[i] );
	}
	float turn = low < 0.0f ? 256.0f : high > 255.0f ? -256.0f : 0.0f;
	if ( high - low > 80.0f || low + turn < 0.0f || high + turn > 255.0f ) {
		// one direction for all three
		const float inv = RootInv( Max( sx * sx + sy * sy, 1e-6f ) );
		q[0] = q[1] = q[2] = idMath::ATan16( sy, sx ) * ( 128.0f / idMath::PI );
		turn = q[0] < 0.0f ? 256.0f : 0.0f;
		for ( int i = 0; i < 3; i++ ) {
			flat[i] = Max( ( x[i] * sx + y[i] * sy ) * inv, 0.0f );
		}
	}
	for ( int i = 0; i < 3; i++ ) {
		color[i] = (unsigned)( base * 255.0f ) << 24 | (unsigned)( Min( z[i], 1.0f ) * rest * 255.0f ) << 16 |
			(unsigned)Min( flat[i] * rest * RELIEF_DEPTH * 255.0f, 255.0f ) << 8 | ( (unsigned)(int)( q[i] + turn ) & 255 );
	}
}

// the directions in which s and t grow, false: the texture has none there
bool FaceDirections( const LitVertex &a, const LitVertex &b, const LitVertex &c ) {
	const idVec3 p = b.p - a.p, q = c.p - a.p;
	const float pu = b.u - a.u, pv = b.v - a.v, qu = c.u - a.u, qv = c.v - a.v;
	const float area = pu * qv - pv * qu;
	if ( idMath::Fabs( area ) < 1e-9f ) {
		return false;
	}
	const float sign = area < 0.0f ? -1.0f : 1.0f;
	faceS = ( p * qv - q * pv ) * sign;
	faceT = ( q * pu - p * qu ) * sign;
	faceN = p.Cross( q );
	Unit( faceS );
	Unit( faceT );
	Unit( faceN );
	return true;
}

template<bool BUMP>
void EmitRelief( const Relief &r ) {
	if ( r.near ) {
		EmitClipped<BUMP>( r.o[0], r.o[1], r.o[2] );
	} else {
		Keep( 1 );
		kept += BUMP ? 12 : 0;		// the second colour
		Emit<BUMP>( r.o[0], false );
		Emit<BUMP>( r.o[1], false );
		Emit<BUMP>( r.o[2], true );
	}
}

void FlushRelief( void ) {
	if ( !numRelief ) {
		return;
	}
	NormalMapHeader( bumpTexture );
	twoSided = ( bumpMaterial->flags & TWOSIDED ) != 0;
	for ( int i = 0; i < numRelief; i++ ) {
		Relief &r = relief[i];
		for ( int k = 0; k < 3; k++ ) {
			const unsigned light = r.o[k].color;
			r.o[k].color = r.bump[k];
			r.bump[k] = light;
		}
		EmitRelief<true>( r );
	}
	Material m = *bumpMaterial;
	m.mode = ADD;
	litPass = LIT_RELIEF;
	if ( SubmitHeader( m, false, PVR_LIST_TR_POLY ) ) {
		for ( int i = 0; i < numRelief; i++ ) {
			Relief &r = relief[i];
			for ( int k = 0; k < 3; k++ ) {
				r.o[k].color = r.bump[k];
			}
			EmitRelief<false>( r );
		}
	}
	litPass = LIT;
	numRelief = 0;
}

// where it is in the light
ID_INLINE void PlaceVertex( LitVertex &v ) {
	const idVec3 d = v.p - beam.origin;
	if ( beam.point ) {
		v.c = d;
		v.out = ( d.x > beam.end ) | ( d.x < -beam.end ) << 1 | ( d.y > beam.end ) << 2 | ( d.y < -beam.end ) << 3 |
			( d.z > beam.end ) << 4 | ( d.z < -beam.end ) << 5;
	} else {
		const float s = d * beam.right, t = d * beam.up, w = d * beam.dir;
		v.c.Set( s, t, w );
		v.out = ( s > w ) | ( -s > w ) << 1 | ( t > w ) << 2 | ( -t > w ) << 3 | ( w >= beam.end ) << 4;
	}
}

// light and place on the screen of a corner
__attribute__( ( optimize( "O2" ) ) ) void LightVertex( LitVertex &v ) {
	const idVec3 d = v.p - beam.origin;
	const float lengthSqr = d.LengthSqr();
	const float side = d * v.n;
	const float facing = idMath::Fabs( side ) * RootInv( Max( lengthSqr, 1.0f ) );
	float light = 0.0f;
	if ( beam.point ) {
		const float r = lengthSqr / ( beam.end * beam.end );
		// not from behind: what we see of the wall is the other side
		if ( r < 1.0f && side * ( ( v.p - beam.eye ) * v.n ) >= 0.0f ) {
			light = ( 1.0f - r ) * ( 1.0f - r ) * ( bumped ? 1.0f : facing );
		}
	} else {
		const float depth = v.c.z;
		if ( depth > 0.0f && depth < beam.end ) {
			const float inv = 1.0f / depth, s = v.c.x * inv, t = v.c.y * inv, r = s * s + t * t;
			if ( r < 1.0f ) {
				const float away = depth / beam.end;
				light = Min( ( 1.0f - r ) * 1.6f, 1.0f ) * ( 1.0f - away * away ) * ( bumped ? 1.0f : 0.35f + 0.65f * facing );
			}
		}
	}
	v.light = light;
	mat_trans_single3_nodiv_nomod( v.p.x, v.p.y, v.p.z, v.o.x, v.o.y, v.o.w );
	v.o.u = v.u;
	v.o.v = v.v;
	v.o.color = litAlpha | Min( (int)( beam.color.x * light ), 255 ) << 16 |
		Min( (int)( beam.color.y * light ), 255 ) << 8 | Min( (int)( beam.color.z * light ), 255 );
}

// squared distance of the origin from a triangle
float TriangleDistanceSqr( const idVec3 &a, const idVec3 &b, const idVec3 &c ) {
	const idVec3 ab = b - a, ac = c - a;
	const float d1 = -( ab * a ), d2 = -( ac * a );
	if ( d1 <= 0.0f && d2 <= 0.0f ) {
		return a.LengthSqr();
	}
	const float d3 = -( ab * b ), d4 = -( ac * b );
	if ( d3 >= 0.0f && d4 <= d3 ) {
		return b.LengthSqr();
	}
	const float vc = d1 * d4 - d3 * d2;
	if ( vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f ) {
		return ( a + ab * ( d1 / Max( d1 - d3, 1e-6f ) ) ).LengthSqr();
	}
	const float d5 = -( ab * c ), d6 = -( ac * c );
	if ( d6 >= 0.0f && d5 <= d6 ) {
		return c.LengthSqr();
	}
	const float vb = d5 * d2 - d1 * d6;
	if ( vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f ) {
		return ( a + ac * ( d2 / Max( d2 - d6, 1e-6f ) ) ).LengthSqr();
	}
	const float va = d3 * d6 - d5 * d4;
	if ( va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f ) {
		return ( b + ( c - b ) * ( ( d4 - d3 ) / Max( ( d4 - d3 ) + ( d5 - d6 ), 1e-6f ) ) ).LengthSqr();
	}
	const float inv = 1.0f / ( va + vb + vc );
	return ( a + ab * ( vb * inv ) + ac * ( vc * inv ) ).LengthSqr();
}

void LitTriangle( const LitVertex &a, const LitVertex &b, const LitVertex &c, int depth ) {
	const LitVertex *v[3] = { &a, &b, &c };
	if ( litBudget <= 0 || kept + numRelief * 180 > FOR_EFFECTS || ( a.out & b.out & c.out ) ) {
		return;
	}
	// beyond an edge of the picture or turned away: before it is cut into pieces
	const Out &p0 = a.o, &p1 = b.o, &p2 = c.o;
	if ( ( p0.x < clipRect.x0 * p0.w && p1.x < clipRect.x0 * p1.w && p2.x < clipRect.x0 * p2.w ) ||
			( p0.x > clipRect.x1 * p0.w && p1.x > clipRect.x1 * p1.w && p2.x > clipRect.x1 * p2.w ) ||
			( p0.y < clipRect.y0 * p0.w && p1.y < clipRect.y0 * p1.w && p2.y < clipRect.y0 * p2.w ) ||
			( p0.y > clipRect.y1 * p0.w && p1.y > clipRect.y1 * p1.w && p2.y > clipRect.y1 * p2.w ) ||
			( p0.w < NEAR_Z && p1.w < NEAR_Z && p2.w < NEAR_Z ) ) {
		return;
	}
	// the longest side, compared with the width of the cone there
	int longest = 0;
	float side = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		const float l = ( v[i == 2 ? 0 : i + 1]->p - v[i]->p ).LengthSqr();
		if ( l > side ) {
			side = l;
			longest = i;
		}
	}
	if ( depth < 8 && side > 24.0f * 24.0f ) {
		const float nearest = beam.point ? idMath::Sqrt( TriangleDistanceSqr( a.c, b.c, c.c ) ) : Min3( a.c.z, b.c.z, c.c.z );
		if ( beam.point && nearest >= beam.end ) {
			return;
		}
		const float reach = beam.point ? Max( nearest * 0.8f, beam.end * 0.35f ) : Max( nearest * beam.tangent * 0.8f, 24.0f );
		if ( side > reach * reach ) {
			const LitVertex &p = *v[longest], &q = *v[( longest + 1 ) % 3], &r = *v[( longest + 2 ) % 3];
			LitVertex m;
			m.p = ( p.p + q.p ) * 0.5f;
			m.n = p.n;
			m.u = ( p.u + q.u ) * 0.5f;
			m.v = ( p.v + q.v ) * 0.5f;
			PlaceVertex( m );
			LightVertex( m );
			LitTriangle( p, m, r, depth + 1 );
			LitTriangle( m, q, r, depth + 1 );
			return;
		}
	}
	if ( a.light + b.light + c.light > ( beam.point ? 0.1f : 0.01f ) ) {
		if ( bumped ) {
			if ( numRelief == MAX_RELIEF ) {
				FlushRelief();
			}
			Relief &to = relief[numRelief++];
			to.o[0] = a.o;
			to.o[1] = b.o;
			to.o[2] = c.o;
			to.near = a.o.w < NEAR_Z || b.o.w < NEAR_Z || c.o.w < NEAR_Z;
			if ( !to.near ) {
				const float scale = depthScale * DC_WORLD_DEPTH;
				Project( to.o[0], scale, clipRect );
				Project( to.o[1], scale, clipRect );
				Project( to.o[2], scale, clipRect );
				if ( ( to.o[0].out & to.o[1].out & to.o[2].out ) ||
						( !( bumpMaterial->flags & TWOSIDED ) && Turn( to.o[0], to.o[1], to.o[2] ) <= leastTurn ) ) {
					numRelief--;
					return;
				}
			}
			BumpColors( v, to.bump );
		} else {
			EmitClipped( a.o, b.o, c.o );
		}
		litBudget--;
		statLitTris++;
	}
}

void DrawLit( void ) {
	static LitVertex verts[MAX_CHUNK_VERTS];
	const idRenderEntityLocal *current = (const idRenderEntityLocal *)-1;
	int currentBeam = -1;
	litBudget = MAX_LIT_TRIS;
#ifdef DC_FRAMESTATS
	if ( numBeams && frame % 60 == 0 ) {
		{ const Beam &b = beams[0]; const idVec3 o = ( b.origin - view.origin ) * view.axis.Transpose(), d = b.dir * view.axis.Transpose(); common->Printf( "[STATS] beam in view space at %.1f %.1f %.1f to %.2f %.2f %.2f, %d chunks\n", o.x, o.y, o.z, d.x, d.y, d.z, numLit ); }
	}
#endif
	qsort( lit, numLit, sizeof( lit[0] ), []( const void *a, const void *b ) {
		const float x = ( (const Lit *)a )->key, y = ( (const Lit *)b )->key;
		return x < y ? -1 : x > y;
	} );
	for ( int i = 0; i < numLit && litBudget > 0; i++ ) {
		const Lit &l = lit[i];
		const Chunk &c = *l.chunk;
		if ( l.entity != current || l.beam != currentBeam ) {
			current = l.entity;
			currentBeam = l.beam;
			SetEntityMatrix( current );
			beam = beams[currentBeam];
			if ( current ) {
				const idMat3 back = current->parms.axis.Transpose();
				beam.origin = ( beam.origin - current->parms.origin ) * back;
				beam.eye = ( beam.eye - current->parms.origin ) * back;
				beam.dir *= back;
				beam.right *= back;
				beam.up *= back;
			}
		}
		// nearly the depth of the surface below, so it is not hidden by it
		depthScale = 1.0008f;
		const Vertex *v = (const Vertex *)( l.blob + c.data );
		const CoarseChunk *coarse = Coarse( l.blob, c );
		const int n = coarse ? c.numCoarse : Min( (int)c.numVerts, MAX_CHUNK_VERTS );
		const bool below = water.num && BelowWater( c, current );
		for ( int k = 0; k < n; k++, v++ ) {
			verts[k].p.Set( c.origin[0] + v->xyz[0] * 0.125f, c.origin[1] + v->xyz[1] * 0.125f, c.origin[2] + v->xyz[2] * 0.125f );
			float dx, dy;
			if ( below && Sway( verts[k].p.x, verts[k].p.y, verts[k].p.z, ( verts[k].p - view.origin ) * view.axis[0], dx, dy ) ) {
				verts[k].p.x += dx;
				verts[k].p.y += dy;
			}
			verts[k].n.Zero();
			verts[k].u = v->st[0] * ( 1.0f / 1024.0f );
			verts[k].v = v->st[1] * ( 1.0f / 1024.0f );
			PlaceVertex( verts[k] );
		}
		const byte *strips = coarse ? l.blob + c.data - coarse->before : l.blob + c.data + c.numVerts * sizeof( Vertex );
		const byte *end = strips + ( coarse ? coarse->bytes : c.stripBytes );
		// only the corners of what we see and the light reaches are worth it
		static bool used[MAX_CHUNK_VERTS], seen[2048];		// numTris has 11 bits
		memset( used, 0, n );
		const bool both = ( materials[c.material].flags & TWOSIDED ) != 0;
		bool reached = false;
		int tri = 0;
		for ( const byte *s = strips; s < end && *s >= 3; s += *s + 1 ) {
			for ( int k = 3; k <= *s && tri < 2048; k++, tri++ ) {
				seen[tri] = false;
				LitVertex &x = verts[s[k - 2]], &y = verts[s[k - 1]], &z = verts[s[k]];
				if ( x.out & y.out & z.out ) {
					continue;
				}
				idVec3 normal = ( y.p - x.p ).Cross( z.p - x.p );
				// the strips turn both ways: take the side we see
				const float side = normal * ( x.p - beam.eye );
				if ( !both && ( k & 1 ? side <= 0.0f : side >= 0.0f ) ) {
					continue;
				}
				if ( side > 0.0f ) {
					normal = -normal;
				}
				reached = seen[tri] = true;
				used[s[k - 2]] = used[s[k - 1]] = used[s[k]] = true;
				x.n += normal;
				y.n += normal;
				z.n += normal;
			}
		}
		if ( !reached ) {
			continue;
		}
		bool header = false;
		bumpMaterial = &materials[c.material];
		bumpTexture = l.beam == bumpBeam && l.key < RELIEF_REACH && bumpMaterial->bump && bumpMaterial->mode == OPAQUE_MODE && Texture( bumpMaterial->texture ) ?
			Texture( bumps[bumpMaterial->bump - 1] ) : NULL;
		bumped = bumpTexture != NULL;
		litAlpha = bumpMaterial->mode == PUNCH ? 0xff000000u : 0;
		litPass = LIT;
		for ( int k = 0; k < n; k++ ) {
			if ( used[k] ) {
				Unit( verts[k].n );
				LightVertex( verts[k] );
			}
		}
		const int numTris = tri;
		tri = 0;
		for ( const byte *s = strips; s < end && *s >= 3; s += *s + 1 ) {
			for ( int k = 3; k <= *s && tri < numTris; k++ ) {
				if ( !seen[tri++] ) {
					continue;
				}
				if ( bumped ) {
					if ( !FaceDirections( verts[s[k - 2]], verts[s[k - 1]], verts[s[k]] ) ) {
						continue;
					}
				} else if ( !header ) {
					Material m = materials[c.material];
					m.flags &= ~FULLBRIGHT;
					m.mode = m.mode == PUNCH ? GLASS : ADD;		// GLASS: the holes of a grate stay dark
					if ( !SubmitHeader( m, false, PVR_LIST_TR_POLY ) ) {
						s = end;
						break;
					}
					header = true;
				}
				if ( k & 1 ) {
					LitTriangle( verts[s[k - 2]], verts[s[k - 1]], verts[s[k]], 0 );
				} else {
					LitTriangle( verts[s[k - 1]], verts[s[k - 2]], verts[s[k]], 0 );
				}
			}
			if ( s == end ) {
				break;
			}
		}
		FlushRelief();
	}
	litPass = NOT_LIT;
#ifdef DC_FRAMESTATS
	statLitFull += litBudget <= 0;
	statLitMost = Max( statLitMost, MAX_LIT_TRIS - litBudget );
#endif
}

// ----------------------------------------------------------------- entities

const int	MAX_HAZE = 20;
const int	HAZE_CELLS = 5;
const float	LEAST_HAZE = 1.5f;		// less is not worth it, steam and torches: 2 ms, and Flycast keeps
								// only 16 bits per pixel then, dark places turn coarse and green
struct HazePiece { float x[4], y[4], strength; bool ring; };
struct {
	HazePiece	list[MAX_HAZE];
	int			num;
	bool		shown;			// this frame, else the next one
	float		magnitude;		// of what is noted now, 0: particles are drawn
	bool		ring;
} haze;
idCVar r_dcHaze( "r_dcHaze", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "hot air and explosions bend the view" );
void FindHaze( const idParticleStage *stage, const idRenderEntityLocal *e );

bool CulledBox( const idVec3 &center, const idVec3 &extents, const idPlane *planes ) {
	for ( int i = 0; i < 4; i++ ) {
		const idPlane &p = planes[i];
		const float r = idMath::Fabs( p[0] ) * extents.x + idMath::Fabs( p[1] ) * extents.y + idMath::Fabs( p[2] ) * extents.z;
		if ( p.Distance( center ) < -r ) {
			return true;
		}
	}
	return false;
}

unsigned ImageOffset( idImage *image );

const idMaterial *DeclOf( int index ) {
	if ( !declOfMaterial.Num() ) {
		declOfMaterial.AssureSize( numMaterials, -1 );
		for ( int i = declManager->GetNumDecls( DECL_MATERIAL ) - 1; i >= 0; i-- ) {
			const Material *found = Find( materials, numMaterials, HashName( declManager->DC_DeclName( DECL_MATERIAL, i ) ) );
			if ( found ) {
				declOfMaterial[found - materials] = i;
				if ( brokenMaterial && brokenMaterial[found - materials] >= 0 ) {
					declOfMaterial[brokenMaterial[found - materials]] = i;
				}
			}
		}
	}
	return declOfMaterial[index] < 0 ? NULL :
		static_cast<const idMaterial *>( declManager->DeclByIndex( DECL_MATERIAL, declOfMaterial[index] ) );
}

// The converter marks passes whose stage has a condition, a color or a matrix,
// and materials that face the viewer. The engine evaluates those for the entity,
// as on the PC. Returns false if nothing is to be drawn.
bool Animate( int index, bool glow, const idRenderEntityLocal *e ) {
	const Material &m = materials[index];
	memset( &anim, 0, sizeof( anim ) );
	if ( !( ( glow ? m.glowFlags : m.flags ) & MOVING ) ) {
		return true;
	}
	static struct { int frame, material; const idRenderEntityLocal *e; bool drawn; Animation a; } cache[32];
	auto &c = cache[( index * 2 + glow ) & 31];
	if ( c.frame == frame && c.material == index * 2 + glow && c.e == e ) {
		anim = c.a;
		return c.drawn;
	}
	c.frame = frame;
	c.material = index * 2 + glow;
	c.e = e;
	c.drawn = true;
	c.a = anim;
	const idMaterial *mat = DeclOf( index );
	if ( !mat ) {
		return true;
	}
	static float evaluated[256];
	static const float standard[MAX_ENTITY_SHADER_PARMS] = { 1.0f, 1.0f, 1.0f, 1.0f };
	const float *regs = mat->ConstantRegisters();
	if ( !regs ) {
		if ( mat->GetNumRegisters() > 256 ) {
			return true;
		}
		mat->EvaluateRegisters( evaluated, e ? e->parms.shaderParms : standard, &picView, e ? e->parms.referenceSound : NULL );
		regs = evaluated;
	}
	if ( mat->Deform() == DFRM_SPRITE || mat->Deform() == DFRM_TUBE ) {
		c.a.quads = mat->Deform();
	} else if ( mat->Deform() == DFRM_FLARE ) {
		c.a.quads = DFRM_FLARE;
		c.a.spread = regs[mat->GetDeformRegister( 0 )];
	}
	const int mode = glow ? m.glowMode : m.mode;
	const shaderStage_t *stage = NULL;
	for ( int i = 0; i < mat->GetNumStages(); i++ ) {
		const shaderStage_t *s = mat->GetStage( i );
		if ( s->lighting == SL_BUMP || s->lighting == SL_SPECULAR || !s->texture.image || ImageOffset( s->texture.image ) != ( glow ? m.glow : m.texture ) ) {
			continue;
		}
		if ( !stage || regs[stage->conditionRegister] == 0.0f ) {
			stage = s;
		}
	}
	if ( stage ) {
		// what is solid stays, there would be a hole
		c.drawn = regs[stage->conditionRegister] != 0.0f || mode == OPAQUE_MODE;
		if ( stage->texture.hasMatrix ) {
			c.a.matrix = true;
			for ( int i = 0; i < 2; i++ ) {
				for ( int j = 0; j < 3; j++ ) {
					c.a.m[i][j] = regs[stage->texture.matrix[i][j]];
				}
				c.a.m[i][2] -= idMath::Floor( c.a.m[i][2] );
			}
		}
		if ( mode != GLASS ) {
			float rgba[4];
			for ( int i = 0; i < 4; i++ ) {
				rgba[i] = idMath::ClampFloat( 0.0f, 1.0f, regs[stage->color.registers[i]] );
			}
			const float scale = mode == ADD && ( stage->drawStateBits & GLS_SRCBLEND_BITS ) == GLS_SRCBLEND_SRC_ALPHA ? rgba[3] : 1.0f;
			c.a.colored = true;
			c.a.vertexColor = stage->vertexColor != SVC_IGNORE;
			c.a.color = PVR_PACK_COLOR( rgba[3], rgba[0] * scale, rgba[1] * scale, rgba[2] * scale );
			if ( ( mode == ADD && !( c.a.color & 0xffffff ) ) || ( mode == BLEND && !( c.a.color >> 24 ) ) ) {
				c.drawn = false;
			}
		}
	}
	anim = c.a;
	return c.drawn;
}

// Header and color of a pass, false: not drawn
bool SubmitPass( const Material &m, int index, bool glow, const idRenderEntityLocal *e, pvr_list_t list ) {
	if ( !Animate( index, glow, e ) || !SubmitHeader( m, glow, list ) ) {
		return false;
	}
	if ( anim.colored ) {
		brightColor = ( glow ? m.glowFlags : m.flags ) & BLACK ? anim.color & 0xff000000u : anim.color;
	}
	const Resource *t = anim.matrix ? Texture( glow ? m.glow : m.texture ) : NULL;
	if ( t && t->grid ) {
		// The matrix picks a picture of a strip, but the converter has put 16 of
		// them in rows (strip_to_grid in pipeline.py).
		float ( *a )[3] = anim.m;
		const float pictures = 1.0f / Max( idMath::Sqrt( a[0][0] * a[0][0] + a[0][1] * a[0][1] ), 0.001f );
		const float middle = 0.5f * ( a[0][0] + a[0][1] );
		const float at = middle + a[0][2] - idMath::Floor( middle + a[0][2] );
		const int cell = Min( (int)( at * t->grid * t->grid ), t->grid * t->grid - 1 );
		const float down = 0.5f * ( a[1][0] + a[1][1] ), size = 0.97f / t->grid;		// without the edge
		for ( int i = 0; i < 2; i++ ) {
			a[0][i] *= pictures * size;
			a[1][i] *= size;
		}
		a[0][2] = ( cell % t->grid + 0.5f ) / t->grid - middle * pictures * size;
		a[1][2] = ( cell / t->grid + 0.5f ) / t->grid - down * size;
	}
	return true;
}

// every material pass of an item: opaque now, the rest later
template<class DrawFn>
void Passes( int material, int kind, const byte *blob, const void *item, const idRenderEntityLocal *entity, DrawFn draw ) {
	if ( entity && brokenMaterial && entity->parms.shaderParms[SHADERPARM_MODE] != 0.0f && brokenMaterial[material] >= 0 ) {
		material = brokenMaterial[material];
	}
	const Material &m = materials[material];
	const int list = ListOf( m.mode );
	if ( kept > keepAtMost ) {
		return;
	}
	if ( m.mode == SKY ) {
		if ( skySeen < 0 || m.bump ) {
			skySeen = material;
		}
		return;
	}
	receivesShadow = kind != 1 && !throwsShadow && !( entity && entity->parms.weaponDepthHack );
	if ( list < 0 ) {
		if ( SubmitPass( m, material, false, entity, PVR_LIST_OP_POLY ) ) {
			draw( ( m.flags & FULLBRIGHT ) != 0 );
		}
	} else {
		Defer( list, kind, blob, item, entity, material, false );
	}
	if ( m.glow ) {
		Defer( 1, kind, blob, item, entity, material, true );
	}
}

// Decoration belongs to the area of its middle and may stick through a portal.
bool InPortal( const portalArea_t &area, const idVec3 &center, const idVec3 &extents ) {
	for ( const portal_t *p = area.portals; p; p = p->next ) {
		const idPlane &l = p->plane;
		if ( idMath::Fabs( l.Distance( center ) ) <= idMath::Fabs( l[0] ) * extents.x + idMath::Fabs( l[1] ) * extents.y + idMath::Fabs( l[2] ) * extents.z ) {
			return true;
		}
	}
	return false;
}

// of an entity, an area or, with decor, the decoration of one
void DrawBlob( const byte *blob, const idRenderEntityLocal *e, const portalArea_t *decor = NULL ) {
	const int num = *(const int *)blob;
	const Chunk *c = (const Chunk *)( blob + 32 );
	for ( int i = 0; i < num; i++, c++ ) {
		if ( c->material >= numMaterials ) {
			continue;
		}
		const idVec3 ext( c->extent[0] * 0.0625f, c->extent[1] * 0.0625f, c->extent[2] * 0.0625f );
		idVec3 center( c->origin[0] + ext.x, c->origin[1] + ext.y, c->origin[2] + ext.z );
		if ( e ) {
			center = e->parms.origin + center * e->parms.axis;
			const float r = ext.Length();
			if ( CulledBox( center, idVec3( r, r, r ) ) ) {
				continue;
			}
		} else if ( CulledBox( center, ext ) && ( !decor || CulledBox( center, ext, view.planes ) || !InPortal( *decor, center, ext ) ) ) {
			continue;
		}
		// Two players, see DrawEntity. Sooner a hole than a missing thing: at a
		// smaller size, and never a lamp.
		if ( half >= 0 && !( e && e->parms.weaponDepthHack ) && ext.Length() * view.sx < r_dcSmall.GetFloat() * 0.45f * ( center - view.origin ).LengthFast() &&
				!materials[c->material].glow && !( materials[c->material].flags & FULLBRIGHT ) && materials[c->material].mode <= PUNCH ) {
#ifdef DC_FRAMESTATS
			statSmall++;
#endif
			continue;
		}
		// memory is very short: without what is small there
		if ( leastTurn > 4.0f && ext.Length() * view.sx < leastTurn * ( center - view.origin ).LengthFast() ) {
			continue;
		}
		if ( numBeams && materials[c->material].mode <= PUNCH && !( materials[c->material].flags & FULLBRIGHT ) ) {
			AddLit( blob, c, e, center, ext );
		}
		if ( numFogs ) {
			const float r = e ? ext.Length() : 0.0f;
			const int n = FogAt( center, e ? idVec3( r, r, r ) : ext );
			fog = n ? &fogs[n - 1] : NULL;
		}
		swaying = water.num && BelowWater( *c, e );
		Passes( c->material, 0, blob, c, e, [&]( bool bright ) { DrawChunk( blob, *c, bright ); } );
		swaying = false;
	}
}

void SetEntityMatrix( const idRenderEntityLocal *e ) {
	depthScale = sceneDepth;
	highlight = 0;
	if ( !e ) {
		LoadMatrix( vec3_origin, mat3_identity, 1.0f );
		return;
	}
	if ( e->parms.weaponDepthHack ) {
		depthScale = 8.0f;
	}
#ifdef DC_TDM
	highlight = (int)( idMath::ClampFloat( 0.0f, 1.0f, e->parms.shaderParms[11] ) * 256.0f );
#endif
	LoadMatrix( e->parms.origin, e->parms.axis, 1.0f );
}

// NULL for a monitor without a GUI
idUserInterface *GuiOf( const idMaterial *m, const renderEntity_t &p ) {
	if ( m->GlobalGui() ) {
		return m->GlobalGui();
	}
	const int n = m->GetEntityGui();
	return n >= 1 && n <= MAX_RENDERENTITY_GUI ? p.gui[n - 1] : NULL;
}

// Where the particles of a stage can be. The bounds of the engine come from one
// single particle. These come from forty, with room for those farther out.
const idBounds &StageBounds( const idParticleStage *stage ) {
	idBounds &b = stage->dcBounds;
	if ( stage->dcMeasured ) {
		return b;
	}
	stage->dcMeasured = true;
	static renderEntity_t entity;
	entity.axis = mat3_identity;
	particleGen_t g;
	g.renderEnt = &entity;
	g.renderView = &picView.renderView;
	g.origin.Zero();
	g.axis.Identity();
	idRandom sizes( 0 );
	b.Clear();
	float size = 0.0f;
	idVec3 room( 0.0f, 0.0f, 0.0f );		// for where chance would have others at the same age
	for ( int k = 0; k <= 8; k++ ) {
		g.frac = k * 0.125f;
		g.age = g.frac * stage->particleLife;
		idBounds now;
		now.Clear();
		idRandom random( 0 );
		for ( int i = 0; i < 40; i++ ) {
			g.random.SetSeed( random.RandomInt() );
			g.originalRandom = g.random;
			idVec3 origin;
			stage->ParticleOrigin( &g, origin );
			now.AddPoint( origin );
			size = Max( size, stage->size.Eval( g.frac, sizes ) * Max( 1.0f, stage->aspect.Eval( g.frac, sizes ) ) );
		}
		b.AddBounds( now );
		for ( int i = 0; i < 3; i++ ) {
			room[i] = Max( room[i], ( now[1][i] - now[0][i] ) * 0.15f );
		}
	}
	b[0] -= room;
	b[1] += room;
	b.ExpandSelf( size * 1.5f + 8.0f + stage->boundsExpansion );
	if ( stage->worldGravity ) {		// down is anywhere for the entity
		b.ExpandSelf( idMath::Fabs( stage->gravity ) * Square( stage->particleLife ) );
	}
	return b;
}

bool StageCulled( const idParticleStage *stage, const renderEntity_t &p ) {
	if ( p.weaponDepthHack ) {
		return false;
	}
	const idBounds &b = StageBounds( stage );
	const idVec3 ext = ( b[1] - b[0] ) * 0.5f, center = p.origin + b.GetCenter() * p.axis;
	for ( int i = 0; i < 4; i++ ) {			// CulledBox, but turned like the entity
		const idVec3 &n = clipPlanes[i].Normal();
		const float r = idMath::Fabs( n * p.axis[0] ) * ext.x + idMath::Fabs( n * p.axis[1] ) * ext.y + idMath::Fabs( n * p.axis[2] ) * ext.z;
		if ( clipPlanes[i].Distance( center ) < -r ) {
			return true;
		}
	}
	return false;
}

// A lamp, or part of the map: there DrawBlob looks at each piece.
bool Shines( const idRenderEntityLocal *e ) {
	const renderEntity_t &p = e->parms;
	const int num = p.hModel->NumSurfaces();
	for ( int i = 0; i < num; i++ ) {
		const idMaterial *m = R_RemapShaderBySkin( p.hModel->Surface( i )->shader, p.customSkin, p.customShader );
		const int material = m && m->IsDrawn() ? MaterialIndex( m ) : -1;
		if ( material >= 0 && ( materials[material].glow || ( materials[material].flags & FULLBRIGHT ) || materials[material].mode > PUNCH ) ) {
			return true;
		}
	}
	return num == 0 || Find( mapFile.entries, mapFile.num, HashName( p.hModel->Name() ) );
}

void DrawEntity( idRenderEntityLocal *e, int viewID ) {
	renderEntity_t &p = e->parms;
	if ( ( p.suppressSurfaceInViewID && p.suppressSurfaceInViewID == viewID ) ||
			( p.allowSurfaceInViewID && p.allowSurfaceInViewID != viewID ) || !p.hModel ) {
		return;
	}
	const idVec3 center = p.origin + e->referenceBounds.GetCenter() * p.axis;
	if ( half >= 0 && p.suppressSurfaceInViewID && ( center - view.origin ).ToVec2().LengthSqr() < Square( 32.0f ) && idMath::Fabs( center.z - view.origin.z ) < 80.0f ) {
		return;		// inside the other player
	}
	const float radius = ( e->referenceBounds[1] - e->referenceBounds[0] ).Length() * 0.5f;
	if ( !p.weaponDepthHack && CulledBox( center, idVec3( radius, radius, radius ) ) ) {
		return;
	}
	// Two players: without the small things far away. Not those that shine or
	// move by themselves, lamps, monitors, figures: they catch the eye.
	if ( half >= 0 && !p.weaponDepthHack && !p.joints && !p.gui[0] && radius * view.sx < r_dcSmall.GetFloat() * ( center - view.origin ).LengthFast() && p.hModel->IsDynamicModel() == DM_STATIC && !Shines( e ) ) {
#ifdef DC_FRAMESTATS
		statSmall++;
#endif
		return;
	}
	if ( p.callback ) {
		R_IssueEntityDefCallback( e );
		if ( !p.hModel ) {
			return;
		}
	}
	const int f = numFogs && !p.weaponDepthHack ? FogAt( center, idVec3( radius, radius, radius ) ) : 0;
	fog = f ? &fogs[f - 1] : NULL;
	const unsigned hash = HashName( p.hModel->Name() );
	if ( Find( mapFile.entries, mapFile.num, hash ) ) {
		const byte *blob = Blob( mapFile, hash );
		if ( blob ) {
			throwsShadow = AddThing( e, hash, blob, viewID );
			SetEntityMatrix( e );
			DrawBlob( blob, e );
			throwsShadow = false;
		}
		return;
	}
	if ( p.joints && Find( modelFile.entries, modelFile.num, hash ) ) {
		const byte *blob = Blob( modelFile, hash );
		if ( !blob ) {
			return;
		}
		SetEntityMatrix( e );
		AddCaster( e, blob, hash );
		int num = *(const int *)blob;
		const SkinChunk *c = (const SkinChunk *)( blob + 32 );
		// The coarse version, once it is off by about a pixel. Hands and faces
		// show it sooner than the ships. Two players: a third less to draw in a
		// fight, and on half a screen hardly to be seen.
		const int numCoarse = ( (const int *)blob )[1], numFar = ( (const int *)blob )[3];
		const float allowed = p.weaponDepthHack ? 0.0f : CoarseBy() * ( half < 0 ? 1.0f : 2.1f ) * ( radius > 150.0f ? 2.0f : 1.0f ) * ( center - view.origin ).LengthFast() / ( radius * view.sx );
		if ( numFar && ( (const float *)blob )[4] < allowed ) {
			c += num + numCoarse;
			num = numFar;
		} else if ( numCoarse && ( (const float *)blob )[2] < allowed ) {
			c += num;
			num = numCoarse;
		}
		if ( numHits ) {
			MakeWounds( e );
		}
		NoteWounds( e, hash, blob, (int)( c - (const SkinChunk *)( blob + 32 ) ), num );
		unsigned skinned = 0;			// the chunks of a material follow each other
		int skin = -1;
		for ( int i = 0; i < num; i++, c++ ) {
			int material = c->material;
			if ( p.customSkin || p.customShader ) {
				if ( c->name != skinned ) {
					skinned = c->name;
					const idMaterial *m = declManager->FindMaterial( (const char *)( blob + c->name ) );
					m = R_RemapShaderBySkin( m, p.customSkin, p.customShader );
					skin = m && m->IsDrawn() ? MaterialIndex( m ) : -1;
				}
				material = skin;
			}
			if ( material < 0 || material >= numMaterials ) {
				if ( p.weaponDepthHack && p.gui[0] && c->name != skinned ) {
					skinned = c->name;
					const idMaterial *m = declManager->FindMaterial( (const char *)( blob + c->name ), false );
					if ( m && m->HasGui() ) {
						Defer( 1, 8, blob, c, e, 0, false );
					}
				}
				continue;
			}
			// two players: no time for the relief
			figures.material = half < 0 && r_dcBump.GetBool() && !p.weaponDepthHack && r_dcFigureBump.GetBool() && ( figures.corners || ( figures.corners = (FigureCorner *)Mem_Alloc16( MAX_FIGURE_CORNERS * sizeof( FigureCorner ) ) ) ) && !( brokenMaterial && p.shaderParms[SHADERPARM_MODE] != 0.0f && brokenMaterial[material] >= 0 ) ? material : -1;
			Passes( material, 1, blob, c, e, [&]( bool bright ) { DrawSkinChunk( blob, *c, e, bright ); } );
		}
		figures.material = -1;
		return;
	}
	if ( const idDeclParticle *system = p.hModel->DC_ParticleSystem() ) {
		for ( int i = 0; i < system->stages.Num(); i++ ) {
			const idParticleStage *stage = system->stages[i];
			if ( stage->hidden || !stage->cycleMsec || !stage->material || !stage->material->IsDrawn() ) {
				continue;
			}
			if ( StageCulled( stage, p ) ) {
				continue;
			}
			const int material = MaterialIndex( stage->material );
			if ( material >= 0 ) {
				Defer( 1, 4, NULL, stage, e, material, false );
			} else if ( sceneDepth == 1.0f && r_dcHaze.GetBool() ) {
				FindHaze( stage, e );
			}
		}
		return;
	}
	if ( p.hModel->IsDynamicModel() != DM_STATIC ) {
		const char *name = p.hModel->Name();
		if ( !idStr::Icmp( name, "_BEAM" ) || !idStr::Icmp( name, "_SPRITE" ) ) {
			const idMaterial *m = R_RemapShaderBySkin( tr.defaultMaterial, p.customSkin, p.customShader );
			const int material = m && m->IsDrawn() ? MaterialIndex( m ) : -1;
			if ( material >= 0 && materials[material].mode != SKY ) {
				Defer( 1, 6, NULL, NULL, e, material, false );
				if ( materials[material].glow ) {
					Defer( 1, 6, NULL, NULL, e, material, true );
				}
			}
		}
		return;		// liquids: not yet
	}
	R_DC_MoveGeometry( p.hModel );		// loaded after the map
	throwsShadow = AddThing( e, hash, NULL, viewID );
	SetEntityMatrix( e );
	for ( int i = 0; i < p.hModel->NumSurfaces(); i++ ) {
		const modelSurface_t *s = p.hModel->Surface( i );
		if ( !s->geometry || !s->shader ) {
			continue;
		}
		const idMaterial *m = R_RemapShaderBySkin( s->shader, p.customSkin, p.customShader );
		const srfTriangles_t *tri = s->geometry;
		if ( m && m->HasGui() ) {
			if ( idUserInterface *gui = GuiOf( m, p ) ) {
				Defer( 1, 3, (const byte *)gui, tri, e, 0, false );
			}
			continue;
		}
		const int material = m && m->IsDrawn() ? MaterialIndex( m ) : -1;
		if ( material < 0 ) {
			continue;
		}
		Passes( material, 2, NULL, tri, e, [&]( bool bright ) { DrawSurface( tri, e, bright ); } );
	}
	throwsShadow = false;
}

// --------------------------------------------------------- GUIs and HUD

// The engine evaluates the materials of 2D pictures itself, so conditions,
// colors and texture animations work as on the PC.
struct Pictures {
	bool		full;			// HUD and full screen GUIs, else a surface in the world
	float		layer;			// depth factor of the next picture, each lies on the one before
	pvr_poly_hdr_t	header;		// last one sent
	bool		sent;
} pics;
viewDef_t	picView;			// time and parameters for idMaterial

// The HUD is evaluated about ten times a second. In between, its pictures
// go to the PowerVR again as they were. The record is a row of batches:
// Batch, then its corners.
struct Batch {
	pvr_poly_hdr_t	hdr;
	unsigned		texture;	// offset in the file, 0: none
	pvr_ptr_t		mem;		// where it was
	unsigned		argb;
	unsigned short	num;		// corners
	bool			strip;		// strips of four, else single triangles
	bool			coarse;		// PlacedCorner: 1/256 for a pattern that repeats often
};
struct Corner { short x, y; float u, v; };		// 1/32 pixel
const int	MAX_HUD_BYTES = 20 * 1024;
const int	HUD_MSEC = 100;
struct Hud {
	alignas( 32 ) byte	data[MAX_HUD_BYTES];
	int			used, last, time, made;	// last: where the last batch starts; made: in which picture
	bool		recording, valid;
} huds[2];			// the second one for the second player
#define hud huds[half > 0]

// Two players: the HUD is made for a whole screen. On half of one it gets three
// quarters of its size instead of half the height, from the edge it belongs to:
// panels at the bottom left and right, tips above, everything else between.
// Every letter comes alone, so the borders lie where no text crosses them.
void PlaceHud( Corner *c, int num ) {
	const float size = 1.5f;		// in lines of the whole screen
	int left = c[0].x, right = c[0].x, top = c[0].y, bottom = c[0].y;
	for ( int i = 1; i < num; i++ ) {
		left = Min( left, (int)c[i].x );
		right = Max( right, (int)c[i].x );
		top = Min( top, (int)c[i].y );
		bottom = Max( bottom, (int)c[i].y );
	}
	const int x = ( left + right ) / 2, y = ( top + bottom ) / 2;
	int toX = 0, toY, fromY;
	bool narrow = true;
	if ( dc_hudPart == 2 ) {
		toX = 320 * 32;
		toY = fromY = 240 * 32;
	} else if ( y >= 401 * 32 ) {
		toX = x < 440 * 32 ? 0 : 640 * 32;
		toY = fromY = 480 * 32;
	} else {
		narrow = false;
		toY = y < 205 * 32 ? 0 : 240 * 32;
		fromY = y < 205 * 32 ? 0 : 304 * 32;
	}
	for ( int i = 0; i < num; i++ ) {
		if ( narrow ) {
			c[i].x = (short)( toX + ( c[i].x - toX ) * size * 0.5f );
		}
		c[i].y = (short)( toY + ( c[i].y - fromY ) * size );
	}
}
#ifdef DC_FRAMESTATS
int			statHudUs, statHudNew, statHudBytes, statHudBatches;
uint64_t	hudBegin;
#endif

// GUIs in the world, monitors above all, are evaluated a few times a second.
// In between, their pictures are placed again from this record. A new one goes
// where none of a GUI in view is, or it would have to be evaluated again at once;
// without such a place it is a ring. A record is a row of batches with
// PlacedCorners. A rectangle takes two, those of its diagonal.
struct PlacedCorner { short x, y, u, v; };	// 1/32 pixel, 1/4096 or 1/256
const int	MAX_GUI_BYTES = 80 * 1024;
const int	MAX_GUI_RECORD = 40 * 1024;
struct GuiRecord {
	const idUserInterface *	gui;
	int			at, used;		// in the ring
	int			need;			// place to look for
	int			time;			// when it was evaluated
	int			cost;			// us it took
	int			lastUsed;		// frame
	int			made;			// the frame it was evaluated in
	float		pixels;			// up to this size on the screen, what is too small is left out
	float		cursorX, cursorY;
	bool		valid;			// not overwritten, all of its textures were there
	bool		tooLarge;		// goes to the PowerVR directly
};
struct GuiRecords {
	byte *		ring;
	int			next;			// where the next record starts
	GuiRecord	list[24];
	GuiRecord *	recording;
	int			last;			// batch
	int			room;			// from the start of the record
	bool		failed;
	int			spent;			// us for evaluating in this frame
	const GuiRecord *turn;		// waited longest in the last frame
	const GuiRecord *longest;	// in this one
	float		wait;			// how long, 1: just due
} guis;
const int	GUI_TIME = 8000;		// us of a frame, but at least one GUI
#ifdef DC_FRAMESTATS
int			statGuiNew, statGuiBytes;
#endif

void StartPictures( bool full ) {
	pics.full = full;
	pics.layer = 1.0f;
	pics.sent = false;
	if ( full ) {
		// screen coordinates, in front of the world and its weapon
		matrix_t m __attribute__( ( aligned( 8 ) ) );
		memset( &m, 0, sizeof( m ) );
		m[0][0] = m[1][1] = m[3][2] = NEAR_Z;
		mat_load( &m );
		depthScale = 20.0f;
	}
}

unsigned ImageOffset( idImage *image ) {
	static struct { const idImage *image; unsigned offset; } cache[128];
	const unsigned slot = ( (uintptr_t)image >> 4 ) & 127;
	if ( cache[slot].image != image ) {
		// as image_hash() in world.py
		char name[256];
		int n = 0;
		for ( const char *s = image->imgName.c_str(); *s && n < 255; s++ ) {
			if ( !idStr::Icmpn( s, ".tga", 4 ) ) {
				s += 3;
			} else if ( *s != ' ' && *s != '\t' ) {
				name[n++] = *s;
			}
		}
		name[n] = '\0';
		const ImageEntry *e = Find( images, numImages, HashName( name ) );
		cache[slot].image = image;
		cache[slot].offset = e ? e->offset : 0;
	}
	return cache[slot].offset;
}

int SrcBlend( int bits ) {
	switch ( bits & GLS_SRCBLEND_BITS ) {
		case GLS_SRCBLEND_ZERO:					return PVR_BLEND_ZERO;
		case GLS_SRCBLEND_DST_COLOR:			return PVR_BLEND_DESTCOLOR;
		case GLS_SRCBLEND_ONE_MINUS_DST_COLOR:	return PVR_BLEND_INVDESTCOLOR;
		case GLS_SRCBLEND_SRC_ALPHA:			return PVR_BLEND_SRCALPHA;
		case GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA:	return PVR_BLEND_INVSRCALPHA;
		case GLS_SRCBLEND_DST_ALPHA:			return PVR_BLEND_DESTALPHA;
		case GLS_SRCBLEND_ONE_MINUS_DST_ALPHA:	return PVR_BLEND_INVDESTALPHA;
	}
	return PVR_BLEND_ONE;
}

int DstBlend( int bits ) {
	switch ( bits & GLS_DSTBLEND_BITS ) {
		case GLS_DSTBLEND_ONE:					return PVR_BLEND_ONE;
		case GLS_DSTBLEND_SRC_COLOR:			return PVR_BLEND_DESTCOLOR;		// the source, seen from here
		case GLS_DSTBLEND_ONE_MINUS_SRC_COLOR:	return PVR_BLEND_INVDESTCOLOR;
		case GLS_DSTBLEND_SRC_ALPHA:			return PVR_BLEND_SRCALPHA;
		case GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA:	return PVR_BLEND_INVSRCALPHA;
		case GLS_DSTBLEND_DST_ALPHA:			return PVR_BLEND_DESTALPHA;
		case GLS_DSTBLEND_ONE_MINUS_DST_ALPHA:	return PVR_BLEND_INVDESTALPHA;
	}
	return PVR_BLEND_ZERO;
}

// Pictures that face the screen as they are: no clipping, no matrix.
void SendBatch( const Batch &b, const Corner *c, float layer ) {
	if ( !pics.sent || memcmp( &b.hdr, &pics.header, sizeof( b.hdr ) ) ) {
		pvr_prim( &b.hdr, sizeof( b.hdr ) );
		pics.header = b.hdr;
		pics.sent = true;
	}
	const float z = ( 1.0f / NEAR_Z ) * depthScale * layer * DC_WORLD_DEPTH;
	kept += b.num * 28;
	for ( int i = 0; i < b.num; i++, c++ ) {
		pvr_vertex_t *v = (pvr_vertex_t *)pvr_dr_target();
		v->flags = ( b.strip ? i % 4 == 3 : i % 3 == 2 ) ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		v->x = c->x * ( 1.0f / 32.0f ) * scaleX;
		v->y = c->y * ( 1.0f / 32.0f ) * scaleY + moveY;
		v->z = z;
		v->u = c->u;
		v->v = c->v;
		v->argb = b.argb;
		v->oargb = 0;
#ifdef DC_FRAMESTATS
		if ( counting ) {
			CountCorner( c->x * ( 1.0f / 32.0f ), c->y * ( 1.0f / 32.0f ), ( b.strip ? i % 4 == 3 : i % 3 == 2 ) );
		}
#endif
		pvr_dr_commit( v );
	}
	statTris += b.strip ? b.num / 2 : b.num / 3;
}

const Batch *NextBatch( const Batch *b ) {
	return (const Batch *)( (const byte *)( b + 1 ) + ( ( b->num * sizeof( Corner ) + 31 ) & ~31 ) );
}

// The letters of a text have material and color in common. What the first one
// needed is kept for the next ones while a GUI is recorded.
struct Repeated {
	const idMaterial *	material;	// NULL: nothing
	float				color[4];
	pvr_poly_hdr_t		hdr;
	unsigned			texture, argb;
	const Resource *	t;
} repeated;

// Adds a picture to the record of a GUI.
void RecordPicture( const pvr_poly_hdr_t &hdr, unsigned texture, const Resource *t, unsigned argb, const Out *o, int num, bool strip ) {
	GuiRecord &g = *guis.recording;
	if ( strip && idMath::Abs( o[3].x - o[0].x ) * g.pixels < 320.0f && idMath::Abs( o[3].y - o[0].y ) * g.pixels < 320.0f && o[0].x == o[1].x ) {
		return;			// letters below half a pixel
	}
	// A texture that repeats may be moved by whole ones to keep the numbers
	// small. One that ends at its border, such as a turning ring, may not.
	const bool ends = ( hdr.mode2 & PVR_TA_PM2_UVCLAMP_MASK ) != 0;
	float u = ends ? 0.0f : o[0].u, v = ends ? 0.0f : o[0].v, most = 0.0f;
	for ( int i = 1; i < num && !ends; i++ ) {
		u = Min( u, o[i].u );
		v = Min( v, o[i].v );
	}
	for ( int i = 0; i < num; i++ ) {
		most = Max( most, Max( idMath::Fabs( o[i].u - u ), idMath::Fabs( o[i].v - v ) ) );
	}
	const bool coarse = most > 6.9f;
	const float scale = coarse ? 256.0f : 4096.0f;
	u = idMath::Floor( u );
	v = idMath::Floor( v );
	// a rectangle that stands straight
	const bool straight = strip && o[0].x == o[1].x && o[2].x == o[3].x && o[0].y == o[2].y && o[1].y == o[3].y &&
		o[0].u == o[1].u && o[2].u == o[3].u && o[0].v == o[2].v && o[1].v == o[3].v;
	const int corners = straight ? 2 : strip ? 6 : num;
	static const byte ofStraight[2] = { 0, 3 }, ofStrip[6] = { 0, 1, 2, 2, 1, 3 };
	byte *data = guis.ring + g.at;
	Batch *l = (Batch *)( data + guis.last );
	const bool more = g.used && l->strip == straight && l->coarse == coarse && l->argb == argb && l->texture == texture && l->num < 60000 && !memcmp( &l->hdr, &hdr, sizeof( hdr ) );
	const int first = more ? l->num : 0;
	if ( !more ) {
		guis.last = ( g.used + 31 ) & ~31;
		l = (Batch *)( data + guis.last );
	}
	PlacedCorner *c = (PlacedCorner *)( l + 1 ) + first;
	if ( (byte *)( c + corners ) > data + guis.room ) {
		guis.failed = true;
		return;
	}
	if ( !more ) {
		l->hdr = hdr;
		l->texture = texture;
		l->mem = t ? t->mem : NULL;
		l->argb = argb;
		l->strip = straight;
		l->coarse = coarse;
	}
	for ( int i = 0; i < corners; i++, c++ ) {
		const Out &p = o[straight ? ofStraight[i] : strip ? ofStrip[i] : i];
		c->x = (short)( idMath::ClampFloat( -1000.0f, 1000.0f, p.x ) * 32.0f );
		c->y = (short)( idMath::ClampFloat( -1000.0f, 1000.0f, p.y ) * 32.0f );
		const float cu = ( p.u - u ) * scale, cv = ( p.v - v ) * scale;
		guis.failed |= idMath::Fabs( cu ) > 32767.0f || idMath::Fabs( cv ) > 32767.0f;		// repeats too often
		c->u = (short)cu;
		c->v = (short)cv;
	}
	l->num = first + corners;
	g.used = (int)( (byte *)c - data );
}

void PlaceRecord( const GuiRecord &g, float pixels ) {
	const byte *data = guis.ring + g.at;
	const float saved = depthScale;
	const int least = (int)( 32.0f * 320.0f / Max( pixels, 1.0f ) );	// letters below half a pixel
	twoSided = true;
	for ( int at = 0; at < g.used; ) {
		const Batch &b = *(const Batch *)( data + at );
		const PlacedCorner *c = (const PlacedCorner *)( &b + 1 ), *end = c + b.num;
		at = ( (int)( (const byte *)end - data ) + 31 ) & ~31;
		pvr_prim( &b.hdr, sizeof( b.hdr ) );
		depthScale = saved * pics.layer;
		pics.layer += 0.0002f;
		const float scale = depthScale * DC_WORLD_DEPTH;
		Out o[4];
		for ( int i = 0; i < 4; i++ ) {
			o[i].color = b.argb;
		}
		const int corners = b.strip ? 4 : 3;
		const float texel = b.coarse ? 1.0f / 256.0f : 1.0f / 4096.0f;
		for ( ; c < end; c += b.strip ? 2 : 3 ) {
			if ( b.strip && idMath::Abs( c[1].x - c[0].x ) < least && idMath::Abs( c[1].y - c[0].y ) < least ) {
				continue;
			}
			bool clip = false;
			for ( int k = 0; k < corners; k++ ) {
				const PlacedCorner &x = c[b.strip ? k >> 1 : k], &y = c[b.strip ? k & 1 : k];
				mat_trans_single3_nodiv_nomod( x.x * ( 1.0f / 32.0f ), y.y * ( 1.0f / 32.0f ), 0.0f, o[k].x, o[k].y, o[k].w );
				o[k].u = x.u * texel;
				o[k].v = y.v * texel;
				clip |= o[k].w < NEAR_Z;
			}
			if ( clip ) {
				EmitClipped( o[0], o[1], o[2] );
				if ( b.strip ) {
					EmitClipped( o[2], o[1], o[3] );
				}
			} else {
				int out = 15;
				for ( int k = 0; k < corners; k++ ) {
					Project( o[k], scale, clipRect );
					out &= o[k].out;
				}
				if ( out ) {
					continue;
				}
				Keep( corners - 2 );
				for ( int k = 0; k < corners; k++ ) {
					Emit( o[k], k == corners - 1 );
				}
			}
			statTris += corners - 2;
		}
	}
	depthScale = saved;
	pics.sent = false;
}

// Where a GUI is recorded: a gap between those in view.
int PlaceFor( const GuiRecord *g ) {
	const auto fits = [g]( int at ) {
		if ( at + g->need > MAX_GUI_BYTES ) {
			return false;
		}
		for ( const GuiRecord &x : guis.list ) {
			if ( &x != g && x.valid && x.lastUsed >= frame - 1 && x.at < at + g->need && x.at + x.used > at ) {
				return false;
			}
		}
		return true;
	};
	if ( fits( 0 ) ) {
		return 0;
	}
	for ( const GuiRecord &x : guis.list ) {
		const int end = ( x.at + x.used + 31 ) & ~31;
		if ( &x != g && x.valid && x.lastUsed >= frame - 1 && fits( end ) ) {
			return end;
		}
	}
	return guis.next + MAX_GUI_RECORD > MAX_GUI_BYTES ? 0 : guis.next;
}

// The record of a GUI, evaluated again if it is time. NULL: draw it directly.
GuiRecord *RecordOf( idUserInterface *gui, float pixels ) {
	const int time = picView.renderView.time;
	GuiRecord *g = &guis.list[0];
	for ( GuiRecord &x : guis.list ) {
		if ( x.gui == gui ) {
			g = &x;
			break;
		}
		if ( x.lastUsed < g->lastUsed ) {
			g = &x;
		}
	}
	if ( g->gui != gui ) {
		if ( g->lastUsed == frame && g->gui ) {
			return NULL;		// more than there are records
		}
		memset( g, 0, sizeof( *g ) );
		g->gui = gui;
		g->need = 8 * 1024;
	}
	g->lastUsed = frame;
	if ( g->tooLarge && pixels * 1.4f > g->pixels * 0.7f ) {
		return NULL;
	}
	g->tooLarge = false;
	if ( !guis.ring ) {
		guis.ring = (byte *)Mem_Alloc16( MAX_GUI_BYTES );
	}
	// One that is new comes a frame later if many are, as after a cut. The rest
	// takes turns, and the more one costs the less often it is evaluated.
	if ( !g->time && guis.spent >= GUI_TIME ) {
		return g;
	}
	const int age = time - g->time, wait = Max( pixels > 300.0f ? 50 : pixels > 120.0f ? 100 : pixels > 60.0f ? 250 : 1000, g->cost >> 7 );
	bool again = g->valid && age >= 0 && pixels <= g->pixels && gui->CursorX() == g->cursorX && gui->CursorY() == g->cursorY;
	// two players: at least three pictures long, as their HUDs, see HudHook
	if ( again && age >= wait && !( half >= 0 && frame - g->made < 6 && age < 1000 ) ) {
		const float waited = (float)age / wait;
		if ( waited > guis.wait ) {
			guis.wait = waited;
			guis.longest = g;
		}
		again = guis.turn != g || guis.spent;
	}
	for ( int at = 0; again && at < g->used; ) {
		const Batch &b = *(const Batch *)( guis.ring + g->at + at );
		const Resource *t = b.texture ? Texture( b.texture ) : NULL;
		again = !b.texture || ( t && t->mem == b.mem );
		at = ( at + (int)sizeof( b ) + b.num * (int)sizeof( PlacedCorner ) + 31 ) & ~31;
	}
	if ( again ) {
		return g;
	}
	// the place of this one is free while it is written
	g->used = 0;
	g->valid = false;
	g->pixels = pixels * 1.4f;		// walking up to it does not evaluate it every time
	g->at = PlaceFor( g );
	guis.room = Min( MAX_GUI_RECORD, MAX_GUI_BYTES - g->at );
	repeated.material = NULL;
	const bool before = missing;
	missing = false;
	guis.failed = false;
	guis.recording = g;
	const uint64_t begin = timer_us_gettime64();
	gui->Redraw( time );
	g->cost = (int)( timer_us_gettime64() - begin );
	guis.recording = NULL;
	guis.spent += Max( g->cost, 1 );
	g->valid = !missing;
	missing |= before;
	g->time = Max( time, 1 );
	g->made = frame;
	g->cursorX = gui->CursorX();
	g->cursorY = gui->CursorY();
#ifdef DC_FRAMESTATS
	statGuiNew++;
	statGuiBytes = Max( statGuiBytes, g->used );
#endif
	const int end = g->at + ( guis.failed ? guis.room : ( g->used + 31 ) & ~31 );
	for ( GuiRecord &x : guis.list ) {
		if ( &x != g && x.at < end && x.at + x.used > g->at ) {
			x.valid = false;
		}
	}
	if ( guis.failed ) {
		g->valid = false;
		g->tooLarge = guis.room == MAX_GUI_RECORD;
		g->need = MAX_GUI_RECORD;		// the next time
		return NULL;
	}
	g->need = Min( MAX_GUI_RECORD, ( g->used + g->used / 4 + 1024 + 31 ) & ~31 );
	guis.next = end;
	return g;
}

// The game asks before it draws its HUD: true if that is done already.
// Called with done when it has drawn it.
bool HudHook( int time, bool done ) {
	if ( done ) {
		hud.valid = hud.recording && !missing;
		hud.recording = false;
#ifdef DC_FRAMESTATS
		statHudUs += (int)( timer_us_gettime64() - hudBegin );
		statHudNew++;
#endif
		return false;
	}
#ifdef DC_FRAMESTATS
	hudBegin = timer_us_gettime64();
#endif
	const Batch *first = (const Batch *)hud.data, *end = (const Batch *)( hud.data + hud.used );
	// two of them: half as often, and never both in the same picture. At least
	// three pictures long, else a slow scene had to pay for one in every picture.
	// Each half counts as a frame.
	const int age = time - hud.time;
	bool again = hud.valid && age >= 0 && ( half >= 0 && frame - hud.made < ( half == 1 && huds[0].made == frame - 1 ? 8 : 6 ) ? age < 1000 : age < ( half < 0 ? HUD_MSEC : half == 1 && huds[0].time == time ? 3 * HUD_MSEC : 2 * HUD_MSEC ) );
	for ( const Batch *b = first; again && b < end; b = NextBatch( b ) ) {
		const Resource *t = b->texture ? Texture( b->texture ) : NULL;
		again = !b->texture || ( t && t->mem == b->mem );
	}
	if ( !again ) {
		hud.valid = false;
		hud.recording = !missing;
		hud.used = 0;
		hud.time = time;
		hud.made = frame;
		return false;
	}
	OpenTranslucent();
	for ( const Batch *b = first; b < end; b = NextBatch( b ) ) {
		SendBatch( *b, (const Corner *)( b + 1 ), pics.layer );
		pics.layer += 0.0002f;
	}
#ifdef DC_FRAMESTATS
	statHudUs += (int)( timer_us_gettime64() - hudBegin );
#endif
	return true;
}

void ScreenHeader( pvr_list_t list, pvr_ptr_t mem, bool blend, bool offset = false, bool filter = true ) {
	pvr_poly_cxt_t ctx;
	pvr_poly_hdr_t hdr;
	pvr_poly_cxt_txr( &ctx, list, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED | ( screen.width == 640 ? PVR_TXRFMT_X32_STRIDE : 0 ),
		screen.width == 640 ? 1024 : 512, screen.height == 480 ? 512 : 256, mem, filter || screen.width != 640 ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE );
	ctx.gen.culling = PVR_CULLING_NONE;
	ctx.txr.uv_clamp = PVR_UVCLAMP_UV;
	ctx.txr.env = PVR_TXRENV_MODULATEALPHA;
	ctx.txr.alpha = PVR_TXRALPHA_DISABLE;
	ctx.gen.specular = offset ? PVR_SPECULAR_ENABLE : PVR_SPECULAR_DISABLE;
	if ( blend ) {
		ctx.gen.alpha = PVR_ALPHA_ENABLE;
		ctx.blend.src = PVR_BLEND_SRCALPHA;
		ctx.blend.dst = PVR_BLEND_INVSRCALPHA;
		ctx.depth.write = PVR_DEPTHWRITE_DISABLE;
	}
	pvr_poly_compile( &hdr, &ctx );
	pvr_prim( &hdr, sizeof( hdr ) );
	pics.sent = false;
}

// x, y, s, t: 0..1
void ScreenCorner( float x, float y, float z, float s, float t, unsigned argb, bool last, unsigned offset = 0 ) {
	pvr_vertex_t *v = (pvr_vertex_t *)pvr_dr_target();
	v->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
	v->x = x * 640.0f * scaleX;
	v->y = y * 480.0f * scaleY + moveY;
	v->z = z;
	v->u = screen.width == 640 ? s * ( 640.0f / 1024.0f ) : s;
	v->v = screen.height == 480 ? t * ( 480.0f / 512.0f ) : t;
	v->argb = argb;
	v->oargb = offset;
	pvr_dr_commit( v );
}

// textures/decals/berserk: the frame before, a little larger, everywhere but in
// a round spot that circles around the middle. How much of it is in the alpha of
// berserk2.tga; here it comes from the distance, for the corners of a grid.
// At most 0.75 instead of 0.88: 16 bit round, and every frame adds to that. What
// Flycast loses by cutting off, half of it is given back.
void DrawBefore( float strength ) {
	static const float mask[] = { 0.12f, 0.10f, 0.07f, 0.11f, 0.21f, 0.35f, 0.46f, 0.55f, 0.62f, 0.67f, 0.70f, 0.72f, 0.74f, 0.75f, 0.75f };
	const int W = 16, H = 12;
	if ( !scaled || !screen.before || !screen.mem[screen.turn ^ 1] ) {
		return;
	}
	ScreenHeader( PVR_LIST_TR_POLY, screen.mem[screen.turn ^ 1], true, true );
	const float a = picView.floatTime * 3.0f * idMath::TWO_PI;
	const float cx = 0.5f - 0.14f * idMath::Sin( a ), cy = 0.5f - 0.14f * idMath::Cos( a );
	unsigned row[2][W + 1];
	const float z = ( 1.0f / NEAR_Z ) * depthScale * pics.layer * DC_WORLD_DEPTH;
	pics.layer += 0.0002f;
	for ( int y = 0; y <= H; y++ ) {
		unsigned *now = row[y & 1], *above = row[~y & 1];
		for ( int x = 0; x <= W; x++ ) {
			const float dx = (float)x / W - cx, dy = (float)y / H - cy;
			const float d = Min( idMath::Sqrt( dx * dx + dy * dy ) * 20.0f, 13.99f );
			const int i = (int)d;
			now[x] = (unsigned)( ( mask[i] + ( mask[i + 1] - mask[i] ) * ( d - i ) ) * strength * 255.0f ) << 24 | 0xffffff;
		}
		for ( int x = 0; y && x <= W; x++ ) {
			const float sx = (float)x / W, s = 0.5f + ( sx - 0.5f ) * 0.97f;
			ScreenCorner( sx, (float)( y - 1 ) / H, z, s, 0.5f + ( (float)( y - 1 ) / H - 0.5f ) * 0.97f, above[x], false, 0x030203 );
			ScreenCorner( sx, (float)y / H, z, s, 0.5f + ( (float)y / H - 0.5f ) * 0.97f, now[x], x == W, 0x030203 );
		}
	}
	kept += H * ( W + 1 ) * 2 * 28;
	statTris += H * W * 2;
}

// colorProcess.vfp: the view in one color. The gray in between is left out.
void TintScreen( float amount, const float *regs, const int color[3] ) {
	pvr_poly_cxt_t ctx;
	pvr_poly_hdr_t hdr;
	pvr_poly_cxt_col( &ctx, PVR_LIST_TR_POLY );
	ctx.gen.culling = PVR_CULLING_NONE;
	ctx.depth.write = PVR_DEPTHWRITE_DISABLE;
	ctx.blend.src = PVR_BLEND_DESTCOLOR;
	ctx.blend.dst = PVR_BLEND_ZERO;
	pvr_poly_compile( &hdr, &ctx );
	pvr_prim( &hdr, sizeof( hdr ) );
	pics.sent = false;
	unsigned argb = 0xff;
	for ( int i = 0; i < 3; i++ ) {
		argb = argb << 8 | idMath::ClampInt( 0, 255, (int)( ( 1.0f + ( regs[color[i]] - 1.0f ) * amount ) * 255.0f ) );
	}
	const float z = ( 1.0f / NEAR_Z ) * depthScale * pics.layer * DC_WORLD_DEPTH;
	pics.layer += 0.0002f;
	ScreenCorner( 0.0f, 0.0f, z, 0.0f, 0.0f, argb, false );
	ScreenCorner( 1.0f, 0.0f, z, 0.0f, 0.0f, argb, false );
	ScreenCorner( 0.0f, 1.0f, z, 0.0f, 0.0f, argb, false );
	ScreenCorner( 1.0f, 1.0f, z, 0.0f, 0.0f, argb, true );
}

// Memory for this frame? The large size only if nothing has to go for it.
bool PrepareScreen() {
	if ( !screen.wanted ) {
		// a hit is over in 0.1 s, the next one may follow soon
		if ( screen.mem[0] && screen.lastUsed < frame - 60 ) {
			FreeScreen();
		}
		screen.before = false;
		return false;
	}
	screen.lastUsed = frame;
	if ( !screen.mem[0] ) {
		screen.turn = 0;
		for ( screen.width = 640; ; screen.width = 512 ) {
			screen.height = 480;
			screen.mem[0] = pvr_mem_malloc( screen.width * 480 * 2 );
			screen.mem[1] = screen.mem[0] && screen.both ? pvr_mem_malloc( screen.width * 480 * 2 ) : NULL;
			if ( screen.mem[0] && ( !screen.both || screen.mem[1] ) ) {
				break;
			}
			FreeScreen();
			if ( !screen.game ) {
				return false;		// no picture gets coarser for some hot air
			}
			if ( screen.width == 512 ) {
				screen.height = 256;
				screen.mem[0] = AllocVideo( 512 * 256 * 2 );
				break;
			}
		}
	} else if ( !screen.game && screen.width != 640 ) {
		return false;
	}
	if ( screen.mem[0] && screen.both && !screen.mem[1] ) {
		screen.mem[1] = AllocVideo( screen.width * screen.height * 2 );
	}
	return screen.mem[0] != NULL;
}

void DrawPicture( const idDrawVert *verts, const glIndex_t *indexes, int numIndexes, const idMaterial *material, const float color[4] ) {
	static float evaluated[256];
	float parms[MAX_ENTITY_SHADER_PARMS];
	const float *regs = material->ConstantRegisters();
	// The PowerVR cannot write alpha alone. A stage that does so to mask the
	// next one gives that one its strength, the shape of the mask is lost.
	unsigned mask = 255;
	OpenTranslucent();
	const bool rectangle = numIndexes == 6 && indexes[1] == indexes[4] && indexes[2] == indexes[3];
	if ( guis.recording && !pics.full && rectangle ) {
		if ( material == repeated.material && !memcmp( color, repeated.color, sizeof( repeated.color ) ) ) {
			if ( !guis.failed ) {
				Out o[4];
				for ( int k = 0; k < 4; k++ ) {
					const idDrawVert &v = verts[indexes[k == 3 ? 5 : k]];
					o[k].x = v.xyz.x;
					o[k].y = v.xyz.y;
					o[k].u = v.st.x;
					o[k].v = v.st.y;
				}
				RecordPicture( repeated.hdr, repeated.texture, repeated.t, repeated.argb, o, 4, true );
			}
			return;
		}
	}
	repeated.material = NULL;
	if ( !regs ) {
		if ( material->GetNumRegisters() > 256 ) {
			return;
		}
		memset( parms, 0, sizeof( parms ) );
		memcpy( parms, color, 4 * sizeof( float ) );
		material->EvaluateRegisters( evaluated, parms, &picView, NULL );
		regs = evaluated;
	}
	for ( int n = 0; n < material->GetNumStages(); n++ ) {
		const shaderStage_t &s = *material->GetStage( n );
		if ( s.newStage && pics.full && s.newStage->numVertexParms == 2 && s.newStage->numFragmentProgramImages == 1 && regs[s.conditionRegister] != 0.0f &&
				s.newStage->fragmentProgramImages[0] && !idStr::Icmp( s.newStage->fragmentProgramImages[0]->imgName, "_currentRender" ) ) {
			TintScreen( regs[s.newStage->vertexParms[0][0]], regs, s.newStage->vertexParms[1] );
			continue;
		}
		if ( regs[s.conditionRegister] == 0.0f || s.lighting != SL_AMBIENT || s.newStage || s.texture.texgen != TG_EXPLICIT ||
				s.texture.cinematic || ( SrcBlend( s.drawStateBits ) == PVR_BLEND_ZERO && DstBlend( s.drawStateBits ) == PVR_BLEND_ONE ) ) {
			continue;
		}
		unsigned argb = 0;
		for ( int i = 0; i < 4; i++ ) {
			const int c = idMath::ClampInt( 0, 255, (int)( regs[s.color.registers[i]] * 255.0f + 0.5f ) );
			argb |= (unsigned)c << ( i == 3 ? 24 : 16 - 8 * i );
		}
		if ( ( s.drawStateBits & GLS_COLORMASK ) == GLS_COLORMASK ) {
			mask = argb >> 24;
			continue;
		}
		int src = SrcBlend( s.drawStateBits ), dst = DstBlend( s.drawStateBits );
		const bool masked = src == PVR_BLEND_DESTALPHA;
		if ( masked ) {
			src = PVR_BLEND_SRCALPHA;
			if ( dst == PVR_BLEND_INVDESTALPHA ) {
				dst = PVR_BLEND_INVSRCALPHA;
			}
			argb = ( argb & 0xffffff ) | mask << 24;
		}
		if ( ( src == PVR_BLEND_SRCALPHA && !( argb >> 24 ) ) || ( src == PVR_BLEND_ONE && dst == PVR_BLEND_ONE && !( argb & 0xffffff ) ) ) {
			continue;		// invisible
		}
		idImage *image = s.texture.image;
		const Resource *t = NULL;
		if ( !image ) {
			continue;
		}
		if ( image->imgName[0] != '_' ) {
			t = Texture( ImageOffset( image ) );
			if ( t ) {
				t->sharp = true;
			}
			if ( !t ) {
				continue;
			}
		} else if ( masked && pics.full && !idStr::Icmp( image->imgName, "_scratch" ) ) {
			DrawBefore( mask * ( 1.0f / 255.0f ) );
			continue;
		} else if ( !idStr::Icmp( image->imgName, "_black" ) ) {
			argb &= 0xff000000u;
		} else if ( idStr::Icmp( image->imgName, "_white" ) ) {
			continue;
		}
		pvr_poly_cxt_t ctx;
		pvr_poly_hdr_t hdr;
		if ( t ) {
			const bool vq = ( t->format & ( 1u << 30 ) ) != 0;
			pvr_poly_cxt_txr( &ctx, PVR_LIST_TR_POLY, t->format & ~( 1u << 31 ), t->side, t->side, vq ? t->base : t->mem, PVR_FILTER_BILINEAR );
			ctx.txr.mipmap = ( (unsigned)t->format >> 31 ) != 0;
			ctx.txr.env = PVR_TXRENV_MODULATEALPHA;
			ctx.txr.alpha = masked ? PVR_TXRALPHA_DISABLE : PVR_TXRALPHA_ENABLE;
			ctx.txr.uv_clamp = image->repeat == TR_REPEAT ? PVR_UVCLAMP_NONE : PVR_UVCLAMP_UV;
		} else {
			pvr_poly_cxt_col( &ctx, PVR_LIST_TR_POLY );
		}
		ctx.gen.culling = PVR_CULLING_NONE;
		twoSided = true;
		ctx.depth.write = PVR_DEPTHWRITE_DISABLE;
		ctx.blend.src = (pvr_blend_mode_t)src;
		ctx.blend.dst = (pvr_blend_mode_t)dst;
		pvr_poly_compile( &hdr, &ctx );
		if ( pics.full && numIndexes <= 48 ) {
			static struct { Batch b; Corner c[48]; } own;
			Batch *b = &own.b;
			b->hdr = hdr;
			b->texture = t ? ImageOffset( image ) : 0;
			b->mem = t ? t->mem : NULL;
			b->argb = argb;
			// the two triangles of a rectangle, see DrawStretchPic
			b->strip = numIndexes == 6 && indexes[1] == indexes[4] && indexes[2] == indexes[3];
			b->num = b->strip ? 4 : numIndexes / 3 * 3;
			Corner *c = own.c;
			for ( int i = 0; i < b->num; i++, c++ ) {
				const idDrawVert &v = verts[indexes[b->strip && i == 3 ? 5 : i]];
				c->x = (short)( idMath::ClampFloat( -1000.0f, 1000.0f, v.xyz.x ) * 32.0f );
				c->y = (short)( idMath::ClampFloat( -1000.0f, 1000.0f, v.xyz.y ) * 32.0f );
				c->u = v.st.x;
				c->v = v.st.y;
				if ( s.texture.hasMatrix ) {
					const int ( *m )[3] = s.texture.matrix;
					c->u = v.st.x * regs[m[0][0]] + v.st.y * regs[m[0][1]] + regs[m[0][2]];
					c->v = v.st.x * regs[m[1][0]] + v.st.y * regs[m[1][1]] + regs[m[1][2]];
				}
			}
			if ( half >= 0 && dc_hudPart ) {
				PlaceHud( own.c, b->num );
			}
			SendBatch( *b, own.c, pics.layer );
			pics.layer += 0.0002f;
			if ( hud.recording ) {
				// letters of one text follow each other: one batch
				Batch *l = (Batch *)( hud.data + hud.last );
				const bool more = hud.used && b->strip && l->strip && l->argb == argb && l->texture == b->texture && !memcmp( &l->hdr, &hdr, sizeof( hdr ) );
				const int first = more ? l->num : 0;
				if ( !more ) {
					l = (Batch *)( hud.data + hud.used );
				}
				if ( (byte *)( l + 1 ) + ( first + b->num ) * sizeof( Corner ) + 31 > hud.data + MAX_HUD_BYTES ) {
					hud.recording = false;
					continue;
				}
				if ( !more ) {
					*l = *b;
					hud.last = (int)( (byte *)l - hud.data );
#ifdef DC_FRAMESTATS
					statHudBatches++;
#endif
				}
				memcpy( (Corner *)( l + 1 ) + first, own.c, b->num * sizeof( Corner ) );
				l->num = first + b->num;
				hud.used = (int)( (const byte *)NextBatch( l ) - hud.data );
#ifdef DC_FRAMESTATS
				statHudBytes = Max( statHudBytes, hud.used );
#endif
			}
			continue;
		}
		if ( pics.full ) {
			hud.recording = false;
		} else if ( guis.recording ) {
			const bool strip = rectangle;
			for ( int i = 0; i + 2 < numIndexes && !guis.failed; i += strip ? 6 : 3 ) {
				Out o[4];
				for ( int k = 0; k < ( strip ? 4 : 3 ); k++ ) {
					const idDrawVert &v = verts[indexes[k == 3 ? 5 : i + k]];
					o[k].x = v.xyz.x;
					o[k].y = v.xyz.y;
					o[k].u = v.st.x;
					o[k].v = v.st.y;
					if ( s.texture.hasMatrix ) {
						const int ( *m )[3] = s.texture.matrix;
						o[k].u = v.st.x * regs[m[0][0]] + v.st.y * regs[m[0][1]] + regs[m[0][2]];
						o[k].v = v.st.x * regs[m[1][0]] + v.st.y * regs[m[1][1]] + regs[m[1][2]];
					}
				}
				RecordPicture( hdr, t ? ImageOffset( image ) : 0, t, argb, o, strip ? 4 : 3, strip );
			}
			if ( strip && material->GetNumStages() == 1 && !s.texture.hasMatrix ) {
				repeated.material = material;
				memcpy( repeated.color, color, sizeof( repeated.color ) );
				repeated.hdr = hdr;
				repeated.texture = t ? ImageOffset( image ) : 0;
				repeated.argb = argb;
				repeated.t = t;
			}
			continue;
		}
		if ( !pics.sent || memcmp( &hdr, &pics.header, sizeof( hdr ) ) ) {
			pvr_prim( &hdr, sizeof( hdr ) );
			pics.header = hdr;
			pics.sent = true;
		}
		const float saved = depthScale;
		depthScale *= pics.layer;
		pics.layer += 0.0002f;
		for ( int i = 0; i + 2 < numIndexes; i += 3 ) {
			Out o[3];
			for ( int k = 0; k < 3; k++ ) {
				const idDrawVert &v = verts[indexes[i + k]];
				mat_trans_single3_nodiv_nomod( v.xyz.x, v.xyz.y, v.xyz.z, o[k].x, o[k].y, o[k].w );
				o[k].u = v.st.x;
				o[k].v = v.st.y;
				if ( s.texture.hasMatrix ) {
					const int ( *m )[3] = s.texture.matrix;
					o[k].u = v.st.x * regs[m[0][0]] + v.st.y * regs[m[0][1]] + regs[m[0][2]];
					o[k].v = v.st.x * regs[m[1][0]] + v.st.y * regs[m[1][1]] + regs[m[1][2]];
				}
				o[k].color = argb;
			}
			EmitClipped( o[0], o[1], o[2] );
		}
		statTris += numIndexes / 3;
		depthScale = saved;
	}
}

// Space of the GUI on its surface, as R_SurfaceToTextureAxis
bool GuiSpace( const srfTriangles_t *tri, idVec3 &origin, idMat3 &axis ) {
	idVec3 p[3];
	idVec2 st[3], lo( 1e10f, 1e10f ), hi( -1e10f, -1e10f );
	const VideoSurface *head = tri->dcVideo ? (const VideoSurface *)Cached( tri->dcVideo ) : NULL;
	const VideoVertex *verts = head ? (const VideoVertex *)( head + 1 ) : NULL;
	const unsigned short *indexes = head ? (const unsigned short *)( verts + head->numVerts ) : NULL;
	const int numVerts = head ? head->numVerts : tri->verts ? tri->numVerts : 0;
	if ( numVerts < 3 || ( head ? head->numIndexes : tri->numIndexes ) < 3 ) {
		return false;
	}
	for ( int i = 0; i < numVerts; i++ ) {
		const idVec2 s = head ? idVec2( verts[i].st[0], verts[i].st[1] ) : tri->verts[i].st;
		lo.Set( Min( lo.x, s.x ), Min( lo.y, s.y ) );
		hi.Set( Max( hi.x, s.x ), Max( hi.y, s.y ) );
	}
	for ( int i = 0; i < 3; i++ ) {
		if ( head ) {
			const VideoVertex &v = verts[indexes[i]];
			p[i].Set( v.xyz[0], v.xyz[1], v.xyz[2] );
			st[i].Set( v.st[0], v.st[1] );
		} else {
			p[i] = tri->verts[tri->indexes[i]].xyz;
			st[i] = tri->verts[tri->indexes[i]].st;
		}
	}
	const idVec3 a = p[1] - p[0], b = p[2] - p[0];
	const idVec2 s = st[1] - st[0], t = st[2] - st[0];
	const float area = s.x * t.y - s.y * t.x;
	if ( area == 0.0f ) {
		return false;
	}
	const float inv = 1.0f / area;
	axis[0] = ( a * t.y - b * s.y ) * inv;
	axis[1] = ( b * s.x - a * t.x ) * inv;
	axis[2] = b.Cross( a );
	axis[2].Normalize();
	origin = p[0] + axis[0] * ( idMath::Floor( ( lo.x + hi.x ) * 0.5f ) - st[0].x ) + axis[1] * ( idMath::Floor( ( lo.y + hi.y ) * 0.5f ) - st[0].y );
	return true;
}

void DrawGui( idUserInterface *gui, const srfTriangles_t *tri, const idRenderEntityLocal *e ) {
	TIME_PART( PART_GUI );
	idVec3 origin;
	idMat3 axis;
	if ( !GuiSpace( tri, origin, axis ) ) {
		return;
	}
	const renderEntity_t &p = e->parms;
	origin = p.origin + origin * p.axis;
	axis = axis * p.axis;
	const idVec3 center = origin + ( axis[0] + axis[1] ) * 0.5f, dir = view.origin - center;
	const float size = Max( axis[0].Length(), axis[1].Length() );
	if ( dir * axis[2] <= 0.0f || CulledBox( center, idVec3( size, size, size ) * 0.71f ) || size * view.sx < 10.0f * dir.Length() ) {
		return;			// from behind, not in view or below 10 pixels
	}
	axis[0] *= 1.0f / 640.0f;
	axis[1] *= 1.0f / 480.0f;
	depthScale = p.weaponDepthHack ? 8.0f : 1.0f;
	LoadMatrix( origin, axis, 1.0f );
	StartPictures( false );
	pics.layer = 1.001f;
	statGuis++;
	const float pixels = size * view.sx / dir.Length();
	if ( const GuiRecord *g = r_dcGuiRecords.GetBool() ? RecordOf( gui, pixels ) : NULL ) {
		LoadMatrix( origin, axis, 1.0f );
		PlaceRecord( *g, pixels );
		return;
	}
	gui->Redraw( picView.renderView.time );
}

// Counters on weapons are a flat surface of the animated model.
void DrawSkinGui( const byte *blob, const SkinChunk &c, const idRenderEntityLocal *e ) {
	const SkinVertex *v = (const SkinVertex *)( blob + c.verts );
	const SkinWeight *w = (const SkinWeight *)( blob + c.weights );
	const byte *strip = blob + c.strips;
	static idDrawVert verts[8];
	static glIndex_t indexes[3];
	if ( c.numVerts > 8 || c.stripBytes < 4 ) {
		return;
	}
	for ( int i = 0; i < c.numVerts; i++, v++ ) {
		idVec3 p( 0.0f, 0.0f, 0.0f );
		for ( int k = v->numWeights; k > 0; k--, w++ ) {
			p += e->parms.joints[w->joint] * idVec4( w->xyz[0] * c.scale, w->xyz[1] * c.scale, w->xyz[2] * c.scale, w->bias * ( 1.0f / 65535.0f ) );
		}
		verts[i].xyz = p;
		verts[i].st.Set( v->st[0] * ( 1.0f / 1024.0f ), v->st[1] * ( 1.0f / 1024.0f ) );
	}
	for ( int k = 0; k < 3; k++ ) {
		indexes[k] = strip[1 + k];
	}
	srfTriangles_t tri;
	memset( &tri, 0, sizeof( tri ) );
	tri.verts = verts;
	tri.numVerts = c.numVerts;
	tri.indexes = indexes;
	tri.numIndexes = 3;
	DrawGui( e->parms.gui[0], &tri, e );
}

// As idRenderModelPrt::InstantiateDynamicModel, but every particle goes to
// the PowerVR at once, nothing is kept.
// Hot air and the rings of explosions bend what is behind them. The view goes
// into a texture first and from there onto the screen, where these places
// show it once more, a bit beside. The PC looks up how far in a normal map,
// here waves take its place. What a wall hides is left out; people and
// things in front of it are not checked.

void NoteHaze( const Out o[4], const idDrawVert *verts, const idRenderEntityLocal *e ) {
	const float w = ( o[0].w + o[1].w + o[2].w + o[3].w ) * 0.25f;
	const float fade = Max( Max( verts->color[0], verts->color[1] ), verts->color[2] ) * verts->color[3] * ( 1.0f / ( 255.0f * 255.0f ) );
	if ( haze.num >= MAX_HAZE || w > 700.0f || fade < 0.05f ) {
		return;
	}
	HazePiece &h = haze.list[haze.num];
	int out = 15;
	float left = 1e9f, right = -1e9f;
	for ( int k = 0; k < 4; k++ ) {
		if ( o[k].w < NEAR_Z ) {
			return;
		}
		const float inv = 1.0f / o[k].w;
		h.x[k] = o[k].x * inv * ( 1.0f / 640.0f );
		h.y[k] = o[k].y * inv * ( 1.0f / 480.0f );
		out &= ( h.x[k] < 0.0f ) | ( h.x[k] > 1.0f ) << 1 | ( h.y[k] < 0.0f ) << 2 | ( h.y[k] > 1.0f ) << 3;
		left = Min( left, h.x[k] );
		right = Max( right, h.x[k] );
	}
	// as in heatHaze.vfp: at most 2 % of the picture times the magnitude. Less
	// than 2 or 3 pixels are not worth the 2 ms.
	h.strength = Min( view.sx / ( 320.0f * w ), 0.02f ) * haze.magnitude * fade * ( haze.ring ? 1.0f : 0.5f );
	h.ring = haze.ring;
	if ( out || right - left < 0.02f || h.strength < 0.004f ) {
		return;
	}
	h.strength = Min( h.strength, ( right - left ) * ( h.ring ? 0.3f : 0.2f ) );
	const idVec3 mid = ( verts[0].xyz + verts[1].xyz + verts[2].xyz + verts[3].xyz ) * 0.25f * e->parms.axis + e->parms.origin;
	modelTrace_t trace;
	static_cast<idRenderWorldLocal *>( gameRenderWorld )->FastWorldTrace( trace, view.origin, mid );
	if ( ( 1.0f - trace.fraction ) * w < 12.0f ) {		// many begin in the floor
		haze.num++;
	}
}

void DrawHaze( pvr_ptr_t from, float shiftX, float shiftY, unsigned rgb ) {
	if ( !haze.num ) {
		return;
	}
	ScreenHeader( PVR_LIST_TR_POLY, from, false, true );
	const float time = picView.floatTime;
	const unsigned argb = 0xff000000u | rgb, offset = 0x020102 & rgb;
	const float w = 1.0f - shiftX, h = 1.0f - shiftY;
	struct Corner { float x, y, s, t; };
	const auto place = []( const HazePiece &p, float u, float v ) {
		Corner c;
		c.x = ( p.x[0] * ( 1.0f - u ) + p.x[1] * u ) * ( 1.0f - v ) + ( p.x[2] * ( 1.0f - u ) + p.x[3] * u ) * v;
		c.y = ( p.y[0] * ( 1.0f - u ) + p.y[1] * u ) * ( 1.0f - v ) + ( p.y[2] * ( 1.0f - u ) + p.y[3] * u ) * v;
		return c;
	};
	const auto bend = [=]( Corner &c, float dx, float dy ) {
		c.s = shiftX + idMath::ClampFloat( 0.0f, 1.0f, c.x + dx ) * w;
		c.t = shiftY + idMath::ClampFloat( 0.0f, 1.0f, c.y + dy ) * h;
	};
	const auto send = [=]( const Corner *above, const Corner *now, int num ) {
		for ( int x = 0; x < num; x++ ) {
			ScreenCorner( above[x].x, above[x].y, 0.000015f, above[x].s, above[x].t, argb, false, offset );
			ScreenCorner( now[x].x, now[x].y, 0.000015f, now[x].s, now[x].t, argb, x == num - 1, offset );
		}
		kept += num * 2 * 28;
	};
	for ( int i = 0; i < haze.num; i++ ) {
		const HazePiece &p = haze.list[i];
		if ( p.ring ) {
			// where vpring2 times vpring1_alpha is not 0, and how much it is there
			static const float ring[5][2] = { { 0.36f, 0.0f }, { 0.44f, 0.17f }, { 0.53f, 0.42f }, { 0.62f, 0.22f }, { 0.70f, 0.0f } };
			const int N = 20;
			Corner row[2][N + 1];
			for ( int r = 0; r < 5; r++ ) {
				for ( int k = 0; k <= N; k++ ) {
					const float a = ( k % N ) * ( idMath::TWO_PI / N );
					const float x = idMath::Cos16( a ), y = idMath::Sin16( a );
					Corner &c = row[r & 1][k];
					c = place( p, 0.5f + 0.5f * ring[r][0] * x, 0.5f + 0.5f * ring[r][0] * y );
					bend( c, -x * ring[r][1] * p.strength, -y * ring[r][1] * p.strength );
				}
				if ( r ) {
					send( row[~r & 1], row[r & 1], N + 1 );
				}
			}
			continue;
		}
		Corner row[2][HAZE_CELLS + 1];
		for ( int y = 0; y <= HAZE_CELLS; y++ ) {
			const float v = (float)y / HAZE_CELLS, b = v * 2.0f - 1.0f;
			for ( int x = 0; x <= HAZE_CELLS; x++ ) {
				const float u = (float)x / HAZE_CELLS, a = u * 2.0f - 1.0f;
				Corner &c = row[y & 1][x];
				c = place( p, u, v );
				const float in = ( 1.0f - a * a ) * ( 1.0f - b * b ) * p.strength;		// 0 at the edge: no seam
				bend( c, idMath::Sin( c.y * 40.0f + time * 9.0f ) * in, idMath::Sin( c.x * 31.0f + time * 7.0f ) * in );
			}
			if ( y ) {
				send( row[~y & 1], row[y & 1], HAZE_CELLS + 1 );
			}
		}
	}
}

void DrawParticles( const idParticleStage *stage, const idRenderEntityLocal *e ) {
	TIME_PART( PART_PARTICLES );
	static idDrawVert verts[4 * 32];
	const float *parms = e->parms.shaderParms;
	const int time = picView.renderView.time;
	if ( stage->NumQuadsPerParticle() > 32 ) {
		return;
	}
	particleGen_t g;
	g.renderEnt = &e->parms;
	g.renderView = &picView.renderView;
	g.origin.Zero();
	g.axis.Identity();
	const int stageAge = time + parms[SHADERPARM_TIMEOFFSET] * 1000 - stage->timeOffset * 1000;
	const int stageCycle = stageAge / stage->cycleMsec;
	const int diversity = (int)( parms[SHADERPARM_DIVERSITY] * idRandom::MAX_RAND );
	idRandom random, random2;
	random.SetSeed( ( ( stageCycle << 10 ) & idRandom::MAX_RAND ) ^ diversity );
	random2.SetSeed( ( ( ( stageCycle - 1 ) << 10 ) & idRandom::MAX_RAND ) ^ diversity );
	for ( int index = 0; index < stage->totalParticles; index++ ) {
		g.index = index;
		random.RandomInt();
		random2.RandomInt();
		const int age = stageAge - (int)( stage->particleLife * 1000 * stage->spawnBunching * index / stage->totalParticles );
		const int cycle = age / stage->cycleMsec;
		if ( cycle < 0 || ( stage->cycles && cycle >= stage->cycles ) ) {
			continue;
		}
		g.random = cycle == stageCycle ? random : random2;
		const int inCycle = age - cycle * stage->cycleMsec;
		if ( parms[SHADERPARM_PARTICLE_STOPTIME] && time - inCycle >= parms[SHADERPARM_PARTICLE_STOPTIME] * 1000 ) {
			continue;
		}
		g.frac = (float)inCycle / ( stage->particleLife * 1000 );
		if ( g.frac < 0.0f || g.frac > 1.0f ) {
			continue;
		}
		g.originalRandom = g.random;
		g.age = g.frac * stage->particleLife;
		const int num = stage->CreateParticle( &g, verts );
		for ( int i = 0; i + 3 < num; i += 4 ) {
			Out o[4];
			bool clip = false;
			for ( int k = 0; k < 4; k++ ) {
				const idDrawVert &v = verts[i + k];
				mat_trans_single3_nodiv_nomod( v.xyz.x, v.xyz.y, v.xyz.z, o[k].x, o[k].y, o[k].w );
				o[k].u = v.st.x;
				o[k].v = v.st.y;
				o[k].color = (unsigned)v.color[3] << 24 | v.color[0] << 16 | v.color[1] << 8 | v.color[2];
				clip |= o[k].w < NEAR_Z;
			}
			if ( haze.magnitude ) {
				NoteHaze( o, verts + i, e );
				continue;
			}
			if ( fog ) {
				FogCorners( o, 4 );
			}
			if ( clip ) {
				EmitClipped( o[0], o[1], o[2] );
				EmitClipped( o[2], o[1], o[3] );
			} else {
				int out = 15;
				for ( int k = 0; k < 4; k++ ) {
					Project( o[k], depthScale * DC_WORLD_DEPTH, clipRect );
					out &= o[k].out;
				}
				if ( out ) {
					continue;
				}
				Keep( 2 );
				for ( int k = 0; k < 4; k++ ) {
					Emit( o[k], k == 3 );
				}
			}
			statTris += 2;
		}
	}
}

const int MAX_AREAS = 512;
byte	areaVisible[MAX_AREAS];

// Bullet holes, burn marks and blood. The engine cuts them out of the triangles
// of the map, which are in video memory here, in the chunks of world.py.
struct DecalPoint { idVec3 p; float u, v; int fade; };		// 0..255, negative: a new polygon starts
struct Decal {
	const idMaterial *	material;
	const idRenderModel *model;		// of the entity it lies on, a door for example
	int			entity;				// -1: the map
	int			area;
	int			index;				// in materials
	int			start;				// ms
	int			first, num;			// in points
	idBounds	bounds;
};
const int	MAX_DECALS = 64;
const int	MAX_DECAL_POINTS = 1536;		// 36 KB
const int	MAX_POINTS = 200;				// of one decal
struct Decals {
	DecalPoint *	points;			// ring, the oldest one is overwritten
	int				next, turn;
	Decal			list[MAX_DECALS];
	// Blood takes 2 to 5 ms, and a shotgun makes a dozen at once.
	decalProjectionInfo_t waiting[16];
	int				numWaiting;
} decals;

void ClearDecals( void ) {
	for ( Decal &d : decals.list ) {
		d.num = 0;
	}
	decals.next = 0;
	decals.numWaiting = 0;
}

int DecalCull( const idVec3 &p, const decalProjectionInfo_t &info ) {
	int cull = 0;
	for ( int k = 0; k < NUM_DECAL_BOUNDING_PLANES; k++ ) {
		cull |= ( info.boundingPlanes[k].Distance( p ) > 0.0f ) << k;
	}
	return cull;
}

// Adds what of the triangle lies in the volume, false when there is no more room.
bool CutTriangle( Decal &d, const idVec3 &a, const idVec3 &b, const idVec3 &c, int cull, const decalProjectionInfo_t &info, const idVec3 &dir ) {
	const idVec3 normal = ( b - a ).Cross( c - a );
	const float along = normal * dir;
	if ( along <= 0.0f || along * along < 0.01f * normal.LengthSqr() ) {
		return true;		// turned away
	}
	idFixedWinding w;
	w.SetNumPoints( 3 );
	w[0] = a;
	w[1] = b;
	w[2] = c;
	for ( int j = 0; j < 3; j++ ) {
		w[j].s = info.textureAxis[0].Distance( w[j].ToVec3() );
		w[j].t = info.textureAxis[1].Distance( w[j].ToVec3() );
	}
	for ( int j = 0; j < NUM_DECAL_BOUNDING_PLANES && w.GetNumPoints(); j++ ) {
		if ( cull & 1 << j ) {
			w.ClipInPlace( -info.boundingPlanes[j] );
		}
	}
	const int points = w.GetNumPoints();
	if ( points < 3 ) {
		return true;
	}
	if ( d.num + points > MAX_POINTS || d.first + d.num + points > MAX_DECAL_POINTS ) {
		return false;
	}
	for ( int j = 0; j < points; j++ ) {
		DecalPoint &q = decals.points[d.first + d.num++];
		q.p = w[j].ToVec3();
		q.u = w[j].s;
		q.v = w[j].t;
		const float away = -Min( info.fadePlanes[0].Distance( q.p ), info.fadePlanes[1].Distance( q.p ) );
		const int fade = away <= 0.0f || info.fadeDepth <= 0.0f ? 255 : idMath::ClampInt( 0, 255, (int)( 255.0f - 255.0f * away / info.fadeDepth ) );
		q.fade = j ? fade : -1 - fade;
		d.bounds.AddPoint( q.p );
	}
	return true;
}

// the chunks of an area or a door
bool CutDecal( Decal &d, const byte *blob, const decalProjectionInfo_t &info, const idVec3 &dir ) {
	static idVec3 p[MAX_CHUNK_VERTS];
	static byte cull[MAX_CHUNK_VERTS];
	const Chunk *c = (const Chunk *)( blob + 32 );
	for ( int num = *(const int *)blob; num > 0; num--, c++ ) {
		if ( c->material >= numMaterials || materials[c->material].mode > PUNCH ) {
			continue;
		}
		const idVec3 lo( c->origin[0], c->origin[1], c->origin[2] );
		if ( !info.projectionBounds.IntersectsBounds( idBounds( lo, lo + idVec3( c->extent[0], c->extent[1], c->extent[2] ) * 0.125f ) ) ) {
			continue;
		}
		const Vertex *v = (const Vertex *)( blob + c->data );
		const int n = Min( (int)c->numVerts, MAX_CHUNK_VERTS );
		for ( int i = 0; i < n; i++ ) {
			p[i] = lo + idVec3( v[i].xyz[0], v[i].xyz[1], v[i].xyz[2] ) * 0.125f;
			cull[i] = DecalCull( p[i], info );
		}
		const byte *s = blob + c->data + c->numVerts * sizeof( Vertex ), *end = s + c->stripBytes;
		for ( ; s < end && *s >= 3; s += *s + 1 ) {
			for ( int k = 3; k <= *s; k++ ) {
				// every second triangle of a strip turns the other way
				const int i0 = s[k - 2], i1 = s[k & 1 ? k - 1 : k], i2 = s[k & 1 ? k : k - 1];
				if ( !( cull[i0] & cull[i1] & cull[i2] ) && !CutTriangle( d, p[i0], p[i1], p[i2], cull[i0] | cull[i1] | cull[i2], info, dir ) ) {
					return false;
				}
			}
		}
	}
	return true;
}

// a model of its own
void CutDecal( Decal &d, const idRenderModel *model, const decalProjectionInfo_t &info, const idVec3 &dir ) {
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *s = model->Surface( i );
		const srfTriangles_t *tri = s->geometry;
		if ( !tri || !s->shader || s->shader->HasGui() || !s->shader->IsDrawn() || s->shader->Coverage() == MC_TRANSLUCENT ) {
			continue;
		}
		const VideoSurface *head = tri->dcVideo ? (const VideoSurface *)Cached( tri->dcVideo ) : NULL;
		if ( !head && !tri->verts ) {
			continue;
		}
		const VideoVertex *video = (const VideoVertex *)( head + 1 );
		const unsigned short *videoIndexes = head ? (const unsigned short *)( video + head->numVerts ) : NULL;
		const int num = head ? head->numIndexes : tri->numIndexes;
		for ( int k = 0; k + 2 < num; k += 3 ) {
			idVec3 p[3];
			int cull[3];
			for ( int j = 0; j < 3; j++ ) {
				if ( head ) {
					const float *xyz = video[videoIndexes[k + j]].xyz;
					p[j].Set( xyz[0], xyz[1], xyz[2] );
				} else {
					p[j] = tri->verts[tri->indexes[k + j]].xyz;
				}
				cull[j] = DecalCull( p[j], info );
			}
			if ( !( cull[0] & cull[1] & cull[2] ) && !CutTriangle( d, p[0], p[1], p[2], cull[0] | cull[1] | cull[2], info, dir ) ) {
				return;
			}
		}
	}
}

void DrawDecal( const Decal &d, int mode, bool black ) {
	const decalInfo_t info = d.material->GetDecalInfo();
	const float f = idMath::ClampFloat( 0.0f, 1.0f, (float)( picView.renderView.time - d.start - info.stayTime ) / Max( info.fadeTime, 1 ) );
	int color[4];
	for ( int i = 0; i < 4; i++ ) {
		color[i] = idMath::ClampInt( 0, 255, (int)( ( info.start[i] + ( info.end[i] - info.start[i] ) * f ) * 255.0f ) );
	}
	if ( black ) {
		color[0] = color[1] = color[2] = 0;
	}
	const DecalPoint *q = decals.points + d.first, *end = q + d.num;
	Out o[3];
	const bool saved = twoSided;
	twoSided = true;		// sorted out when it was made
	for ( int n = 0; q < end; q++ ) {
		const int fade = q->fade < 0 ? -1 - q->fade : q->fade;
		if ( q->fade < 0 ) {
			n = 0;
		} else if ( n > 2 ) {
			o[1] = o[2];
			n = 2;
		}
		Out &x = o[n++];
		mat_trans_single3_nodiv_nomod( q->p.x, q->p.y, q->p.z, x.x, x.y, x.w );
		x.u = q->u;
		x.v = q->v;
		if ( mode == FILTER ) {
			x.color = 0xffffffffu;		// cannot be weaker without getting darker
		} else if ( mode == ADD || mode == DARKEN ) {
			x.color = 0xff000000u | ( color[0] * fade >> 8 ) << 16 | ( color[1] * fade >> 8 ) << 8 | ( color[2] * fade >> 8 );
		} else {
			x.color = (unsigned)( color[3] * fade >> 8 ) << 24 | color[0] << 16 | color[1] << 8 | color[2];
		}
		if ( fog ) {
			FogCorners( &x, 1 );
		}
		if ( n == 3 ) {
			EmitClipped( o[0], o[1], o[2] );
			statTris++;
		}
	}
	twoSided = saved;
}

void NoteDecals( const idRenderWorldLocal *world, int time ) {
	for ( Decal &d : decals.list ) {
		if ( !d.num ) {
			continue;
		}
		const decalInfo_t info = d.material->GetDecalInfo();
		const idRenderEntityLocal *e = NULL;
		if ( d.entity >= 0 ) {
			e = d.entity < world->entityDefs.Num() ? world->entityDefs[d.entity] : NULL;
		}
		if ( time < d.start || time > d.start + info.stayTime + info.fadeTime || ( d.entity >= 0 && ( !e || e->parms.hModel != d.model ) ) ) {
			d.num = 0;
			continue;
		}
		if ( d.area >= 0 && !areaVisible[d.area] ) {
			continue;
		}
		idVec3 center = d.bounds.GetCenter();
		const float r = ( d.bounds[1] - d.bounds[0] ).Length() * 0.5f;
		if ( e ) {
			center = e->parms.origin + center * e->parms.axis;
		}
		if ( CulledBox( center, idVec3( r, r, r ), view.planes ) || r * view.sx < 2.0f * ( center - view.origin ).LengthFast() ) {
			continue;
		}
		const int f = numFogs ? FogAt( center, idVec3( r, r, r ) ) : 0;
		fog = f ? &fogs[f - 1] : NULL;
		if ( materials[d.index].mode > PUNCH ) {
			Defer( 1, 5, NULL, &d, e, d.index, false );
		}
		if ( materials[d.index].glow ) {
			Defer( 1, 5, NULL, &d, e, d.index, true );
		}
	}
}

// The PowerVR draws the translucent list in the order of submission: first
// the glow of opaque surfaces, then what lies on walls and only darkens
// them, then the rest from far to near.
struct SortKey { float distance; short index; };
SortKey	keys[MAX_DEFERRED];

void SortDeferred( int first = 0 ) {
	const int num = numDeferred[1] - first;
	for ( int i = 0; i < num; i++ ) {
		const Deferred &d = deferred[1][first + i];
		const int mode = d.kind == 3 ? BLEND : d.glow ? materials[d.material].glowMode : materials[d.material].mode;
		float distance = 1e20f;
		if ( d.kind != 3 && d.glow && materials[d.material].mode == OPAQUE_MODE ) {
			distance = 2e20f;		// belongs to the wall below the dirt
		} else if ( mode != FILTER && mode != DARKEN ) {
			idVec3 center;
			if ( d.kind == 0 ) {
				const Chunk &c = *(const Chunk *)d.item;
				center.Set( c.origin[0] + c.extent[0] * 0.0625f, c.origin[1] + c.extent[1] * 0.0625f, c.origin[2] + c.extent[2] * 0.0625f );
			} else if ( d.kind == 5 ) {
				center = ( (const Decal *)d.item )->bounds.GetCenter();
			} else if ( d.kind == 4 || d.kind == 1 || d.kind >= 6 ) {
				center = d.entity->referenceBounds.GetCenter();
			} else {
				center = ( (const srfTriangles_t *)d.item )->bounds.GetCenter();
			}
			if ( d.entity ) {
				center = d.entity->parms.origin + center * d.entity->parms.axis;
				if ( d.entity->parms.weaponDepthHack ) {
					center = view.origin;
				}
			}
			distance = ( center - view.origin ).LengthSqr();
		}
		keys[i].distance = distance;
		keys[i].index = first + i;
	}
	qsort( keys, num, sizeof( keys[0] ), []( const void *a, const void *b ) {
		const SortKey &x = *(const SortKey *)a, &y = *(const SortKey *)b;
		return x.distance > y.distance ? -1 : x.distance < y.distance ? 1 : x.index - y.index;
	} );
}

// _BEAM and _SPRITE, see Model_beam.cpp and Model_sprite.cpp
void DrawBeam( const idRenderEntityLocal *e ) {
	const renderEntity_t &p = e->parms;
	const float *parms = p.shaderParms;
	idVec3 at[4];
	bool beam = !idStr::Icmp( p.hModel->Name(), "_BEAM" );
	if ( beam ) {
		const idVec3 end( parms[SHADERPARM_BEAM_END_X], parms[SHADERPARM_BEAM_END_Y], parms[SHADERPARM_BEAM_END_Z] );
		idVec3 across = ( end - p.origin ).Cross( ( p.origin + end ) * 0.5f - view.origin );
		across.Normalize();
		if ( parms[SHADERPARM_BEAM_WIDTH] != 0.0f ) {
			across *= parms[SHADERPARM_BEAM_WIDTH] * 0.5f;
		}
		at[0] = p.origin + across;
		at[1] = p.origin - across;
		at[2] = end + across;
		at[3] = end - across;
	} else {
		const idVec3 left = p.axis[1] * ( parms[SHADERPARM_SPRITE_WIDTH] * 0.5f ), up = p.axis[2] * ( parms[SHADERPARM_SPRITE_HEIGHT] * 0.5f );
		at[0] = p.origin + up + left;
		at[1] = p.origin - up + left;
		at[2] = p.origin + up - left;
		at[3] = p.origin - up - left;
	}
	unsigned color = brightColor;
	if ( anim.vertexColor ) {
		color = 0;
		for ( int i = 0; i < 4; i++ ) {
			const int shift = i == 3 ? 24 : 16 - 8 * i;
			color |= (unsigned)( ( brightColor >> shift & 255 ) * idMath::ClampFloat( 0.0f, 1.0f, parms[i] ) ) << shift;
		}
	}
	Out *q[4];
	for ( int i = 0; i < 4; i++ ) {
		Out &o = work[i];
		const idVec3 d = at[i] - view.origin;
		o.w = d * view.axis[0];
		o.x = 320.0f * o.w - view.sx * ( d * view.axis[1] );
		o.y = 240.0f * o.w - view.sy * ( d * view.axis[2] );
		o.u = (float)( i >> 1 );
		o.v = (float)( i & 1 );
		o.color = color;
		q[i] = &o;
	}
	if ( anim.quads == DFRM_SPRITE || anim.quads == DFRM_TUBE ) {
		TurnQuad( q, anim.quads );
	}
	if ( anim.matrix ) {
		for ( int i = 0; i < 4; i++ ) {
			MoveTexture( work[i] );
		}
	}
	if ( fog ) {
		FogCorners( work, 4 );
	}
	twoSided = true;
	EmitClipped( work[0], work[1], work[2] );
	EmitClipped( work[2], work[1], work[3] );
	statTris += 2;
}

// The six sides of a cube around the viewer, farther away than anything else.
// Its surfaces in the map only tell that it can be seen.
void DrawSky( void ) {
	int index = skySeen;
	if ( index >= 0 && !materials[index].bump ) {
		const byte *blob = Blob( mapFile, HashName( "_sky" ) );
		index = blob ? *(const int *)blob : -1;
	}
	if ( index < 0 || index >= numMaterials || materials[index].mode != SKY || !materials[index].bump || materials[index].bump + 5 > numBumps ) {
		return;
	}
	unsigned color = 0xffffffffu;
	if ( const idMaterial *mat = DeclOf( index ) ) {
		static float evaluated[256];
		static const float standard[MAX_ENTITY_SHADER_PARMS] = { 1.0f, 1.0f, 1.0f, 1.0f };
		const float *regs = mat->ConstantRegisters();
		if ( !regs && mat->GetNumRegisters() <= 256 ) {
			mat->EvaluateRegisters( evaluated, standard, &picView, NULL );
			regs = evaluated;
		}
		for ( int i = 0; regs && i < mat->GetNumStages(); i++ ) {
			const shaderStage_t &s = *mat->GetStage( i );
			if ( s.texture.texgen == TG_SKYBOX_CUBE || s.texture.texgen == TG_WOBBLESKY_CUBE ) {
				float c[3];
				for ( int k = 0; k < 3; k++ ) {
					c[k] = idMath::ClampFloat( 0.0f, 1.0f, regs[s.color.registers[k]] );
				}
				color = PVR_PACK_COLOR( 1.0f, c[0], c[1], c[2] );
				break;
			}
		}
	}
	const int N = 4;		// quads along an edge
	memset( &anim, 0, sizeof( anim ) );
	depthScale = 0.00001f;
	receivesShadow = false;
	for ( int side = 0; side < 6; side++ ) {
		int out = 31;
		for ( int i = 0; i <= N; i++ ) {
			for ( int k = 0; k <= N; k++ ) {
				const float s = k * ( 2.0f / N ) - 1.0f, t = i * ( 2.0f / N ) - 1.0f;
				idVec3 d;
				switch ( side ) {		// the table of the OpenGL specification
				case 0: d.Set( 1.0f, -t, -s ); break;
				case 1: d.Set( -1.0f, -t, s ); break;
				case 2: d.Set( s, 1.0f, t ); break;
				case 3: d.Set( s, -1.0f, -t ); break;
				case 4: d.Set( s, -t, 1.0f ); break;
				default: d.Set( -s, -t, -1.0f ); break;
				}
				d *= 1024.0f;
				Out &o = work[i * ( N + 1 ) + k];
				o.w = d * view.axis[0];
				o.x = 320.0f * o.w - view.sx * ( d * view.axis[1] );
				o.y = 240.0f * o.w - view.sy * ( d * view.axis[2] );
				o.u = 0.5f + s * ( 0.5f - 0.5f / 256.0f );		// without the neighbour of the edge
				o.v = 0.5f + t * ( 0.5f - 0.5f / 256.0f );
				o.color = color;
				out &= ( o.w < NEAR_Z ) | ( o.x < 0.0f ) << 1 | ( o.x > 640.0f * o.w ) << 2 | ( o.y < 0.0f ) << 3 | ( o.y > 480.0f * o.w ) << 4;
			}
		}
		if ( out ) {
			continue;
		}
		Material m;
		memset( &m, 0, sizeof( m ) );
		m.texture = bumps[materials[index].bump - 1 + side];
		m.mode = OPAQUE_MODE;
		m.flags = FULLBRIGHT | TWOSIDED;
		if ( !SubmitHeader( m, false, PVR_LIST_OP_POLY ) ) {
			continue;
		}
		for ( int i = 0; i < N; i++ ) {
			for ( int k = 0; k < N; k++ ) {
				const Out *o = &work[i * ( N + 1 ) + k];
				EmitClipped( o[0], o[1], o[N + 1] );
				EmitClipped( o[N + 1], o[1], o[N + 2] );
			}
		}
		statTris += N * N * 2;
	}
	depthScale = 1.0f;
}

// Does this stage bend the view? The converter leaves its material out.
void FindHaze( const idParticleStage *stage, const idRenderEntityLocal *e ) {
	const idMaterial *m = stage->material;
	const shaderStage_t *s = m->GetNumStages() ? m->GetStage( 0 ) : NULL;
	if ( !s || !s->newStage || s->newStage->numFragmentProgramImages < 2 ) {
		return;
	}
	const float *regs = m->ConstantRegisters();
	float evaluated[64];
	if ( !regs ) {
		if ( m->GetNumRegisters() > 64 ) {
			return;
		}
		m->EvaluateRegisters( evaluated, e->parms.shaderParms, &picView, NULL );
		regs = evaluated;
	}
	const float magnitude = regs[s->newStage->vertexParms[1][0]];
	if ( magnitude < LEAST_HAZE ) {
		return;
	}
	haze.magnitude = magnitude;
	haze.ring = strstr( m->GetName(), "ring" ) != NULL;
	SetEntityMatrix( e );
	DrawParticles( stage, e );
	haze.magnitude = 0.0f;
}

void DrawDeferred( int n, pvr_list_t list, int first = 0 ) {
	const idRenderEntityLocal *current = (const idRenderEntityLocal *)-1;
	int header = -1;		// of the decal before
	for ( int i = 0; i < numDeferred[n] - first; i++ ) {
		const Deferred &d = deferred[n][n ? keys[i].index : i];
		if ( kept > FOR_EFFECTS ) {
			return;
		}
		if ( d.kind == 3 ) {
			DrawGui( (idUserInterface *)d.blob, (const srfTriangles_t *)d.item, d.entity );
			current = (const idRenderEntityLocal *)-1;
			header = -1;
			continue;
		}
		if ( d.kind == 8 ) {
			DrawSkinGui( d.blob, *(const SkinChunk *)d.item, d.entity );
			current = (const idRenderEntityLocal *)-1;
			header = -1;
			continue;
		}
		fog = d.fog ? &fogs[d.fog - 1] : NULL;
		Material m = materials[d.material];
		if ( d.kind == 4 ) {
			m.flags |= TWOSIDED;
		}
		const bool again = d.kind == 5 && header == d.material * 256 + d.glow * 128 + d.fog;
		header = -1;
		if ( d.kind == 4 || d.kind == 5 ) {
			memset( &anim, 0, sizeof( anim ) );
			if ( !again && !SubmitHeader( m, d.glow, list ) ) {
				continue;
			}
		} else {
			clampTexture = d.kind == 7;
			const bool drawn = SubmitPass( m, d.material, d.glow, d.entity, list );
			clampTexture = false;
			if ( !drawn ) {
				continue;
			}
		}
		if ( d.kind == 5 ) {
			header = d.material * 256 + d.glow * 128 + d.fog;
		}
		if ( d.entity != current ) {
			current = d.entity;
			SetEntityMatrix( current );
			// dirt and posters lie in the wall, not in front of it
			depthScale *= 1.001f;
		}
		if ( d.kind == 4 ) {
			DrawParticles( (const idParticleStage *)d.item, d.entity );
			continue;
		}
		if ( d.kind == 5 ) {
			DrawDecal( *(const Decal *)d.item, d.glow ? m.glowMode : m.mode, ( ( d.glow ? m.glowFlags : m.flags ) & BLACK ) != 0 );
			continue;
		}
		if ( d.kind == 6 ) {
			DrawBeam( d.entity );
			continue;
		}
		if ( d.kind == 7 ) {
			DrawWound( d.blob, *(const WoundPart *)d.item, d.entity );
			continue;
		}
		const bool bright = ( ( d.glow ? m.glowFlags : m.flags ) & FULLBRIGHT ) != 0;
		if ( d.kind == 0 ) {
			const Chunk &c = *(const Chunk *)d.item;
			if ( n && !d.glow ) {
				NoteWater( c, d.material, d.entity );
			}
			swaying = water.num && BelowWater( c, d.entity );
			DrawChunk( d.blob, c, bright );
			swaying = false;
		} else if ( d.kind == 1 ) {
			DrawSkinChunk( d.blob, *(const SkinChunk *)d.item, d.entity, bright );
		} else {
			DrawSurface( (const srfTriangles_t *)d.item, d.entity, bright );
		}
	}
}

// ------------------------------------------------------------------ portals


// What can be seen past the edges of a portal: walls behind it may leave more
// open than the portal, up to 24 units and more in demo_mars_city2.
const float PORTAL_SLACK = 48.0f;
Rect	areaRect[MAX_AREAS];		// the part of the screen in which it can be seen

void Join( Rect &a, const Rect &b ) {
	a.x0 = Min( a.x0, b.x0 );
	a.y0 = Min( a.y0, b.y0 );
	a.x1 = Max( a.x1, b.x1 );
	a.y1 = Max( a.y1, b.y1 );
}

void PlanesOf( const Rect &r, idPlane *planes ) {
	const idVec3 &f = view.axis[0], l = view.axis[1] * view.sx, u = view.axis[2] * view.sy;
	const idVec3 n[4] = { f * ( 320.0f - r.x0 ) - l, f * ( r.x1 - 320.0f ) + l, f * ( 240.0f - r.y0 ) - u, f * ( r.y1 - 240.0f ) + u };
	for ( int i = 0; i < 4; i++ ) {
		idVec3 normal = n[i];
		normal.Normalize();
		planes[i].SetNormal( normal );
		planes[i].FitThroughPoint( view.origin );
	}
}
int		portalSteps;

void FloodArea( idRenderWorldLocal *world, int areaNum, const Rect &rect, const int *stack, int depth ) {
	if ( !areaVisible[areaNum] ) {
		areaVisible[areaNum] = 1;
		areaRect[areaNum] = rect;
	} else {
		Join( areaRect[areaNum], rect );
	}
	if ( depth >= 32 ) {
		return;
	}
	int path[33];
	memcpy( path, stack, depth * sizeof( int ) );
	path[depth] = areaNum;
	for ( const portal_t *p = world->portalAreas[areaNum].portals; p; p = p->next ) {
		if ( ( p->doublePortal->blockingBits & PS_BLOCK_VIEW ) || p->intoArea >= MAX_AREAS || ++portalSteps > 4000 ) {
			continue;
		}
		const float dist = p->plane.Distance( view.origin );
		if ( dist < -0.1f ) {
			continue;		// seen from behind
		}
		bool loop = false;
		for ( int i = 0; i <= depth && !loop; i++ ) {
			loop = path[i] == p->intoArea;
		}
		if ( loop ) {
			continue;
		}
		Rect r = rect;
		if ( dist > 1.0f ) {
			// outline of the part in front of the viewer
			Rect box = { 1e10f, 1e10f, -1e10f, -1e10f };
			const int n = p->w->GetNumPoints();
			idVec3 prev;
			for ( int i = 0; i <= n; i++ ) {
				const idVec3 d = ( *p->w )[i % n].ToVec3() - view.origin;
				const idVec3 c( d * view.axis[0], d * view.axis[1], d * view.axis[2] );
				idVec3 pts[2];
				int num = 0;
				if ( i && ( prev.x < 0.5f ) != ( c.x < 0.5f ) ) {
					pts[num++] = prev + ( c - prev ) * ( ( 0.5f - prev.x ) / ( c.x - prev.x ) );
				}
				if ( c.x >= 0.5f ) {
					pts[num++] = c;
				}
				for ( int k = 0; k < num; k++ ) {
					const float x = 320.0f - view.sx * pts[k].y / pts[k].x, y = 240.0f - view.sy * pts[k].z / pts[k].x;
					const float slack = PORTAL_SLACK * view.sx / pts[k].x;
					box.x0 = Min( box.x0, x - slack );
					box.x1 = Max( box.x1, x + slack );
					box.y0 = Min( box.y0, y - slack );
					box.y1 = Max( box.y1, y + slack );
				}
				prev = c;
			}
			r.x0 = Max( r.x0, box.x0 );
			r.y0 = Max( r.y0, box.y0 );
			r.x1 = Min( r.x1, box.x1 );
			r.y1 = Min( r.y1, box.y1 );
			if ( r.x0 >= r.x1 || r.y0 >= r.y1 ) {
				continue;
			}
		}
		FloodArea( world, p->intoArea, r, path, depth + 1 );
	}
}

// ------------------------------------------------------------------- wounds

// Bullet holes and blood on characters: triangles of the model with texture
// coordinates of their own, chosen once in the pose of the hit. The PC version
// builds copies of the surfaces for it (idRenderModelOverlay).
struct WoundVertex { unsigned short vertex, weight; float s, t; };	// weight: of its first one in the chunk
struct WoundPart { unsigned short chunk; byte numVerts, numTris; };	// vertices, triangles and padding follow
struct Hit { const idRenderEntityLocal *entity; idPlane axis[2]; int material; };
struct Wound {
	const idRenderEntityLocal *entity;		// NULL: free
	unsigned	model;
	short		material;
	int			number;			// the oldest makes room
	int			size;
	byte *		parts;
};
const int MAX_WOUNDS = 32, WOUNDS_EACH = 8;
Wound	wounds[MAX_WOUNDS];
Hit		hits[16];
int		numHits, woundNumber;

void FreeWounds( const idRenderEntityLocal *e ) {		// NULL: all
	for ( Wound &w : wounds ) {
		if ( w.entity && ( !e || w.entity == e ) ) {
			Mem_Free( w.parts );
			w.entity = NULL;
		}
	}
	for ( int i = 0; i < numHits; i++ ) {
		if ( !e || hits[i].entity == e ) {
			hits[i--] = hits[--numHits];
		}
	}
}

// All hits of one entity since the last frame, the model has to be posed for it.
void MakeWounds( const idRenderEntityLocal *e ) {
	const renderEntity_t &p = e->parms;
	const int EACH = 6144;		// bytes of a wound at most
	static idVec3 pos[MAX_CHUNK_VERTS];
	static unsigned short firstWeight[MAX_CHUNK_VERTS];
	static idVec2 st[MAX_CHUNK_VERTS];
	byte cull[MAX_CHUNK_VERTS];
	const unsigned hash = HashName( p.hModel->Name() );
	const byte *blob = p.joints && Find( modelFile.entries, modelFile.num, hash ) ? Blob( modelFile, hash ) : NULL;
	const int AT_ONCE = 4;		// the others with the next frames
	Hit mine[AT_ONCE];
	int num = 0;
	for ( int i = 0; i < numHits && num < AT_ONCE; i++ ) {
		if ( hits[i].entity == e ) {
			mine[num++] = hits[i];
			hits[i--] = hits[--numHits];
		}
	}
	if ( !blob || !num ) {
		return;
	}
	byte *made = (byte *)Mem_Alloc( num * EACH );
	int size[AT_ONCE] = { 0 };
	const int numChunks = ( (const int *)blob )[0] + ( (const int *)blob )[1] + ( (const int *)blob )[3];	// with the coarse versions
	const SkinChunk *c = (const SkinChunk *)( blob + 32 );
	for ( int i = 0; i < numChunks; i++, c++ ) {
		const idMaterial *m = R_RemapShaderBySkin( declManager->FindMaterial( (const char *)( blob + c->name ) ), p.customSkin, p.customShader );
		if ( !m || !m->IsDrawn() || !m->AllowOverlays() ) {
			continue;
		}
		const SkinVertex *verts = (const SkinVertex *)( blob + c->verts );
		const SkinWeight *first = (const SkinWeight *)( blob + c->weights ), *w = first;
		const int n = Min( (int)c->numVerts, MAX_CHUNK_VERTS );
		for ( int j = 0; j < n; j++ ) {
			firstWeight[j] = w - first;
			pos[j].Zero();
			for ( int k = 0; k < verts[j].numWeights; k++, w++ ) {
				const float *m = p.joints[w->joint].ToFloatPtr();
				const float wx = w->xyz[0] * c->scale, wy = w->xyz[1] * c->scale, wz = w->xyz[2] * c->scale, ww = w->bias * ( 1.0f / 65535.0f );
				pos[j].x += m[0] * wx + m[1] * wy + m[2] * wz + m[3] * ww;
				pos[j].y += m[4] * wx + m[5] * wy + m[6] * wz + m[7] * ww;
				pos[j].z += m[8] * wx + m[9] * wy + m[10] * wz + m[11] * ww;
			}
		}
		for ( int h = 0; h < num; h++ ) {
			byte all = 15;
			for ( int j = 0; j < n; j++ ) {
				st[j].x = mine[h].axis[0].Distance( pos[j] );
				st[j].y = mine[h].axis[1].Distance( pos[j] );
				cull[j] = ( st[j].x < 0.0f ) | ( st[j].x > 1.0f ) << 1 | ( st[j].y < 0.0f ) << 2 | ( st[j].y > 1.0f ) << 3;
				all &= cull[j];
			}
			if ( all ) {
				continue;
			}
			byte number[MAX_CHUNK_VERTS], used[MAX_CHUNK_VERTS], tris[255 * 3];
			memset( number, 0xff, sizeof( number ) );
			int numUsed = 0, numTris = 0;
			const byte *s = blob + c->strips, *stop = s + c->stripBytes;
			while ( s < stop ) {
				const int len = *s++;
				if ( len < 3 || s + len > stop ) {
					break;
				}
				for ( int j = 2; j < len && numTris < 255; j++ ) {
					const byte corner[3] = { s[j & 1 ? j - 1 : j - 2], s[j & 1 ? j - 2 : j - 1], s[j] };
					if ( corner[0] >= n || corner[1] >= n || corner[2] >= n || ( cull[corner[0]] & cull[corner[1]] & cull[corner[2]] ) ) {
						continue;
					}
					// nor the far side of the body: the axes and the way to the shooter make a right-handed system
					const idVec2 &a = st[corner[0]], &b = st[corner[1]], &c = st[corner[2]];
					if ( ( b.x - a.x ) * ( c.y - a.y ) - ( b.y - a.y ) * ( c.x - a.x ) >= 0.0f ) {
						continue;
					}
					for ( int k = 0; k < 3; k++ ) {
						if ( number[corner[k]] == 0xff ) {
							number[corner[k]] = numUsed;
							used[numUsed++] = corner[k];
						}
						tris[numTris * 3 + k] = number[corner[k]];
					}
					numTris++;
				}
				s += len;
			}
			const int bytes = ( sizeof( WoundPart ) + numUsed * sizeof( WoundVertex ) + numTris * 3 + 3 ) & ~3;
			if ( !numTris || size[h] + bytes > EACH ) {
				continue;
			}
			byte *to = made + h * EACH + size[h];
			size[h] += bytes;
			WoundPart &part = *(WoundPart *)to;
			part.chunk = i;
			part.numVerts = numUsed;
			part.numTris = numTris;
			WoundVertex *v = (WoundVertex *)( to + sizeof( part ) );
			for ( int j = 0; j < numUsed; j++, v++ ) {
				v->vertex = used[j];
				v->weight = firstWeight[used[j]];
				v->s = st[used[j]].x;
				v->t = st[used[j]].y;
			}
			memcpy( v, tris, numTris * 3 );
		}
	}
	for ( int h = 0; h < num; h++ ) {
		if ( !size[h] ) {
			continue;
		}
		// a free place, or the oldest one, of this entity if it has enough
		Wound *place = NULL, *own = NULL;
		int count = 0;
		for ( Wound &w : wounds ) {
			if ( w.entity == e ) {
				count++;
				own = !own || w.number < own->number ? &w : own;
			}
			if ( !place || ( place->entity && ( !w.entity || w.number < place->number ) ) ) {
				place = &w;
			}
		}
		if ( count >= WOUNDS_EACH ) {
			place = own;
		}
		if ( place->entity ) {
			Mem_Free( place->parts );
		}
		place->entity = e;
		place->model = hash;
		place->material = mine[h].material;
		place->number = woundNumber++;
		place->size = size[h];
		place->parts = (byte *)Mem_Alloc( size[h] );
		memcpy( place->parts, made + h * EACH, size[h] );
	}
	Mem_Free( made );
}

// Notes the wounds on the chunks from first on.
void NoteWounds( const idRenderEntityLocal *e, unsigned model, const byte *blob, int first, int num ) {
	for ( const Wound &w : wounds ) {
		if ( w.entity != e || w.model != model ) {
			continue;
		}
		for ( int at = 0; at < w.size; ) {
			const WoundPart &part = *(const WoundPart *)( w.parts + at );
			if ( part.chunk >= first && part.chunk < first + num ) {
				Defer( 1, 7, blob, &part, e, w.material, false );
			}
			at += ( sizeof( part ) + part.numVerts * sizeof( WoundVertex ) + part.numTris * 3 + 3 ) & ~3;
		}
	}
}

__attribute__( ( optimize( "O2" ) ) ) void DrawWound( const byte *blob, const WoundPart &part, const idRenderEntityLocal *e ) {
	const SkinChunk &c = ( (const SkinChunk *)( blob + 32 ) )[part.chunk];
	const SkinVertex *verts = (const SkinVertex *)( blob + c.verts );
	const SkinWeight *weights = (const SkinWeight *)( blob + c.weights );
	SetupJoints( e );
	const WoundVertex *v = (const WoundVertex *)( &part + 1 );
	bool near = false;
	int out = 15;
	for ( int i = 0; i < part.numVerts; i++, v++ ) {
		float to[3] = { 0.0f, 0.0f, 0.0f };
		const SkinWeight *w = weights + v->weight;
		for ( int k = verts[v->vertex].numWeights; k > 0; k--, w++ ) {
			const float x = w->xyz[0] * c.scale, y = w->xyz[1] * c.scale, z = w->xyz[2] * c.scale, b = w->bias * ( 1.0f / 65535.0f );
			for ( int row = 0; row < 3; row++ ) {
				const float *m = skinJoints[w->joint].screen[row];
				to[row] += m[0] * x + m[1] * y + m[2] * z + m[3] * b;
			}
		}
		Out &o = work[i];
		o.x = to[0];
		o.y = to[1];
		o.w = to[2];
		o.u = v->s;
		o.v = v->t;
		o.color = brightColor;
		near |= o.w < NEAR_Z;
	}
	if ( fog ) {
		FogCorners( work, part.numVerts );
	}
	const byte *t = (const byte *)v;
	if ( near ) {
		for ( int i = 0; i < part.numTris; i++, t += 3 ) {
			EmitClipped( work[t[0]], work[t[1]], work[t[2]] );
		}
		return;
	}
	for ( int i = 0; i < part.numVerts; i++ ) {
		Project( work[i], depthScale * DC_WORLD_DEPTH, clipRect );
		out &= work[i].out;
	}
	for ( int i = 0; !out && i < part.numTris; i++, t += 3 ) {
		const Out &a = work[t[0]], &b = work[t[1]], &c = work[t[2]];
		if ( ( a.out & b.out & c.out ) || Turn( a, b, c ) <= leastTurn ) {
			continue;
		}
		Keep( 1 );
		Emit( a, false );
		Emit( b, false );
		Emit( c, true );
	}
	statTris += part.numTris;
}

// -------------------------------------------------------------------- setup

bool LoadMaterials( void ) {
	char magic[4];
	if ( materials ) {
		return true;
	}
	idFile *f = fileSystem->OpenFileRead( "dcworld/materials.dct" );
	if ( !f ) {
		return false;
	}
	bool ok = f->Read( magic, 4 ) == 4 && !memcmp( magic, "DCM3", 4 ) && f->Read( &numMaterials, 4 ) == 4 && numMaterials > 0 && numMaterials < 32768;
	if ( ok ) {
		materials = (Material *)Mem_Alloc( numMaterials * sizeof( Material ) );
		ok = f->Read( materials, numMaterials * sizeof( Material ) ) == numMaterials * (int)sizeof( Material ) &&
			f->Read( &numBumps, 4 ) == 4 && numBumps >= 0 && numBumps < 65536;
	}
	if ( ok && numBumps ) {
		bumps = (unsigned *)Mem_Alloc( numBumps * sizeof( bumps[0] ) );
		ok = f->Read( bumps, numBumps * sizeof( bumps[0] ) ) == numBumps * (int)sizeof( bumps[0] );
	}
	int numBroken = 0;
	ok = ok && f->Read( &numBroken, 4 ) == 4;
	if ( ok && numBroken ) {
		brokenMaterial = (short *)Mem_Alloc( numMaterials * sizeof( short ) );
		memset( brokenMaterial, 0xff, numMaterials * sizeof( short ) );
		for ( int i = 0; i < numBroken && ok; i++ ) {
			unsigned short pair[2];
			ok = f->Read( pair, 4 ) == 4 && pair[0] < numMaterials && pair[1] < numMaterials;
			if ( ok ) {
				brokenMaterial[pair[0]] = pair[1];
			}
		}
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Warning( "dcworld/materials.dct is damaged" );
		Mem_Free( materials );
		Mem_Free( bumps );
		Mem_Free( brokenMaterial );
		brokenMaterial = NULL;
		materials = NULL;
		bumps = NULL;
		numMaterials = numBumps = 0;
		return false;
	}
	for ( int i = 0; i < 256; i++ ) {
		gammaTable[i] = (byte)( idMath::Pow( i / 255.0f, 1.0f / 1.25f ) * 255.0f + 0.5f );
		linearTable[i] = idMath::Pow( i / 255.0f, 1.25f ) * 1023.0f;
	}
	for ( int i = 0; i < 1024; i++ ) {
		lampGamma[i] = (byte)( idMath::Pow( i / 1023.0f, 1.0f / 1.25f ) * 255.0f + 0.5f );
	}
	textureFile = fileSystem->OpenFileRead( "dcworld/textures.dcp" );
	f = fileSystem->OpenFileRead( "dcworld/images.dct" );
	if ( f ) {
		if ( f->Read( magic, 4 ) == 4 && !memcmp( magic, "DCI1", 4 ) && f->Read( &numImages, 4 ) == 4 && numImages > 0 && numImages < 32768 ) {
			images = (ImageEntry *)Mem_Alloc( numImages * sizeof( ImageEntry ) );
			if ( f->Read( images, numImages * sizeof( ImageEntry ) ) != numImages * (int)sizeof( ImageEntry ) ) {
				numImages = 0;
			}
		} else {
			numImages = 0;
		}
		fileSystem->CloseFile( f );
	}
	// the fonts have 4 bits per pixel: white with 16 steps of alpha
	pvr_set_pal_format( PVR_PAL_ARGB4444 );
	for ( int i = 0; i < 16; i++ ) {
		pvr_set_pal_entry( i, i << 12 | 0xfff );
	}
	OpenContainer( modelFile, "dcworld/models.dcw" );
	return true;
}

// The materials of an animated model. Their texts are on the disc, a dozen of
// them when a ship comes into view is a break of a quarter of a second.
void ParseMaterials( const char *model ) {
	const Entry *e = Find( modelFile.entries, modelFile.num, HashName( model ) );
	int head[8];
	if ( !e || modelFile.file->Seek( e->offset, FS_SEEK_SET ) != 0 || modelFile.file->Read( head, sizeof( head ) ) != (int)sizeof( head ) || head[0] <= 0 || head[0] > 1024 ) {
		return;
	}
	idList<SkinChunk> chunks;
	chunks.SetNum( head[0] );
	int names = e->size;
	if ( modelFile.file->Read( chunks.Ptr(), chunks.MemoryUsed() ) != (int)chunks.MemoryUsed() ) {
		return;
	}
	for ( int i = 0; i < chunks.Num(); i++ ) {
		names = Min( names, (int)chunks[i].name );
	}
	idList<char> text;
	const int size = Min( (int)e->size - names, 8192 );
	text.SetNum( size + 1 );
	if ( modelFile.file->Seek( e->offset + names, FS_SEEK_SET ) != 0 || modelFile.file->Read( text.Ptr(), size ) != size ) {
		return;
	}
	text[size] = 0;
	for ( const char *name = text.Ptr(); name < &text[size] && *name; name += strlen( name ) + 1 ) {
		declManager->FindMaterial( name );
	}
}

void SetupView( const renderView_t &rv ) {
	view.origin = rv.vieworg;
	view.axis = rv.viewaxis;
	view.sx = 320.0f / idMath::Tan( DEG2RAD( rv.fov_x * 0.5f ) );
	view.sy = ( half < 0 ? 240.0f : 480.0f ) / idMath::Tan( DEG2RAD( rv.fov_y * 0.5f ) );
	PlanesOf( fullScreen, view.planes );
	memcpy( clipPlanes, view.planes, sizeof( clipPlanes ) );
	if ( half >= 0 ) {
		ShareFigures( rv.vieworg );
	}
}

}	// namespace

void DC_AnimatedModels( void (*found)( const char *name ) );		// ModelManager.cpp

void DC_WorldInit() {
	if ( DC_InitPVR() >= 0 ) {
		dc_videoStore = StoreVideo;
		dc_videoFree = pvr_mem_free;
		dc_modelTrace = SkinModelTrace;
	}
}

bool DC_WorldActive() {
	const renderView_t *rv = gameRenderWorld ? DC_PlayerView() : NULL;
	if ( !rv ) {
		return false;
	}
	idRenderWorldLocal *world = static_cast<idRenderWorldLocal *>( gameRenderWorld );
	if ( mapName != world->mapName ) {
		mapName = world->mapName;
		idStr name = mapName;
		// segments of a map show the same world
		const int segment = name.Find( "_seg" );
		if ( segment >= 0 ) {
			name.CapLength( segment );
		}
		name.SetFileExtension( "dcw" );
		materialOfDecl.Clear();
		declOfMaterial.Clear();
		if ( !LoadMaterials() || !OpenContainer( mapFile, name ) ) {
			common->Printf( "[DC] no converted geometry for %s\n", mapName.c_str() );
		}
		if ( lampsOf != name ) {
			LoadLamps( name );
		}
		if ( modelFile.num ) {
#ifdef DC_FRAMESTATS
			const int start = Sys_Milliseconds();
#endif
			DC_AnimatedModels( ParseMaterials );
#ifdef DC_FRAMESTATS
			common->Printf( "[STATS] materials of the models: %d ms\n", Sys_Milliseconds() - start );
#endif
		}
		firstFrame = frame + 1;
		ClearDecals();
		FreeWounds( NULL );
		memset( shadowThings, 0, sizeof( shadowThings ) );		// func_door_1 is another one now
	}
	return mapFile.num > 0;
}

static struct { void *mem; int size; } cpuMem[8];

void *DC_WorldAlloc( int size ) {
	pvr_wait_render_done();
	frame += 3;			// nothing is in use now
	for ( auto &c : cpuMem ) {
		if ( !c.mem ) {
			pvr_ptr_t mem = AllocVideo( size );
			if ( mem ) {
				c.mem = (void *)Cached( mem );
				c.size = size;
				dcache_inval_range( (uintptr_t)c.mem, size );
			}
			return c.mem;
		}
	}
	return NULL;
}

void DC_WorldFree( void *mem ) {
	for ( auto &c : cpuMem ) {
		if ( mem && c.mem == mem ) {
			dcache_inval_range( (uintptr_t)mem, c.size );
			pvr_mem_free( (pvr_ptr_t)( (uintptr_t)mem | 0x20000000u ) );
			c.mem = NULL;
		}
	}
}

void DC_WorldRelease() {
	FreeScreen();
	mapName.Clear();		// the next map starts with a full load
	for ( int i = 0; i < MAX_BLOBS; i++ ) {
		if ( blobs[i].mem ) {
			pvr_mem_free( blobs[i].mem );
		}
	}
	for ( int i = 0; i < MAX_TEXTURES; i++ ) {
		if ( textures[i].mem ) {
			pvr_mem_free( textures[i].mem );
		}
	}
	memset( blobs, 0, sizeof( blobs ) );
	memset( textures, 0, sizeof( textures ) );
	memset( guis.list, 0, sizeof( guis.list ) );
}

namespace {

int		statAreas, statEnts, statArea;

#ifdef DC_FRAMESTATS
idCVar r_dcSweep( "r_dcSweep", "0", CVAR_RENDERER | CVAR_BOOL, "look from every portal of the map and count what the PowerVR has to keep" );
idCVar r_dcSweepHold( "r_dcSweepHold", "1", CVAR_RENDERER | CVAR_INTEGER, "frames per view, the last counts" );
idCVar r_dcSweepStep( "r_dcSweepStep", "0", CVAR_RENDERER | CVAR_INTEGER, "stay at this view, for screenshots" );
idCVar r_dcLeast( "r_dcLeast", "-1", CVAR_RENDERER | CVAR_FLOAT, "leave out triangles of half as many pixels, -1: when the memory is short" );
int		sweep = -1;			// views so far

// from both sides of every portal in 3 directions, two metres above its foot
const renderView_t *SweepView( const idRenderWorldLocal *world, const renderView_t *rv ) {
	static renderView_t v;
	v = *rv;
	for ( ; ; sweep++ ) {
		const int n = sweep / 6;
		if ( n >= world->numInterAreaPortals ) {
			common->Printf( "[SWEEP] done, %d views\n", sweep );
			r_dcSweep.SetBool( false );
			sweep = -1;
			return rv;
		}
		const portal_t *p = world->doublePortals[n].portals[sweep / 3 & 1];
		idBounds b;
		b.Clear();
		for ( int i = 0; i < p->w->GetNumPoints(); i++ ) {
			b.AddPoint( (*p->w)[i].ToVec3() );
		}
		idVec3 dir = -p->plane.Normal();
		v.vieworg = b.GetCenter() + dir * 8.0f;
		if ( idMath::Fabs( dir.z ) < 0.7f ) {
			v.vieworg.z = b[0].z + Min( 68.0f, ( b[1].z - b[0].z ) * 0.8f );
		} else {
			dir.Set( 1.0f, 0.0f, 0.0f );
		}
		v.viewaxis = idAngles( 0.0f, dir.ToYaw() + ( sweep % 3 - 1 ) * 45.0f, 0.0f ).ToMat3();
		if ( world->PointInArea( v.vieworg ) >= 0 ) {
			break;
		}
	}
	loadBudget = 0x7fffffff;
	return &v;
}

void SweepResult( int bytes, int blocks ) {
	static int over[4], mostBytes, mostBlocks;
	static int held;
	if ( sweep < 0 || ++held < r_dcSweepHold.GetInteger() ) {
		return;
	}
	held = 0;
	if ( sweep == 0 ) {
		memset( over, 0, sizeof( over ) );
		mostBytes = mostBlocks = 0;
	}
	over[0] += bytes > 512 * 1024;
	over[1] += bytes > 640 * 1024;
	over[2] += bytes > 1024 * 1024;
	over[3] += bytes > 1240 * 1024;
	if ( bytes > mostBytes || blocks > mostBlocks || bytes > 640 * 1024 ) {
		common->Printf( "[SWEEP] %d: %d KB, %d blocks at %s, %d areas, %d triangles, from %g pixels\n", sweep, bytes >> 10, blocks, view.origin.ToString( 0 ), statAreas, statTris, leastTurn * 0.5f );
	}
	mostBytes = Max( mostBytes, bytes );
	mostBlocks = Max( mostBlocks, blocks );
	sweep++;
	if ( sweep % 60 == 0 ) {
		common->Printf( "[SWEEP] %d views: at most %d KB and %d blocks, %d over 512 KB, %d over 640, %d over 1024, %d over 1240\n",
			sweep, mostBytes >> 10, mostBlocks, over[0], over[1], over[2], over[3] );
	}
}
#endif

// Parsing a monitor takes 10 to 50 ms, a visible jerk when a camera cut shows
// several new ones. Those next to the start of the map are parsed before its
// first picture, as many as there is room for.
void PreloadGuis( const idRenderWorldLocal *world, int numAreas ) {
	struct Near { idUserInterface *gui; float distance; };
	static short steps[MAX_AREAS], queue[MAX_AREAS];
	idList<Near> list;
	const int start = Sys_Milliseconds();

	// rooms first by the number of doors on the way
	memset( steps, -1, sizeof( steps ) );
	int num = 0;
	if ( statArea >= 0 && statArea < numAreas ) {
		steps[statArea] = 0;
		queue[num++] = statArea;
	}
	for ( int i = 0; i < num; i++ ) {
		for ( const portal_t *p = world->portalAreas[queue[i]].portals; p; p = p->next ) {
			if ( p->intoArea >= 0 && p->intoArea < numAreas && steps[p->intoArea] < 0 ) {
				steps[p->intoArea] = steps[queue[i]] + 1;
				queue[num++] = p->intoArea;
			}
		}
	}
	for ( int i = 0; i < numAreas; i++ ) {
		const areaReference_t *head = &world->portalAreas[i].entityRefs;
		for ( const areaReference_t *ref = head->areaNext; ref && ref != head; ref = ref->areaNext ) {
			const renderEntity_t &p = ref->entity->parms;
			if ( !p.hModel || p.hModel->IsDynamicModel() != DM_STATIC ) {
				continue;
			}
			for ( int k = 0; k < p.hModel->NumSurfaces(); k++ ) {
				const modelSurface_t *s = p.hModel->Surface( k );
				const idMaterial *m = s->geometry && s->shader ? R_RemapShaderBySkin( s->shader, p.customSkin, p.customShader ) : NULL;
				idUserInterface *gui = m && m->HasGui() ? GuiOf( m, p ) : NULL;
				if ( gui ) {
					const idVec3 center = p.origin + s->geometry->bounds.GetCenter() * p.axis;
					list.Append( { gui, ( steps[i] < 0 ? 1000 : steps[i] ) * 100000.0f + ( center - view.origin ).Length() } );
				}
			}
		}
	}
	list.Sort( []( const Near *a, const Near *b ) { return a->distance < b->distance ? -1 : a->distance > b->distance ? 1 : 0; } );
	int done = 0;
	while ( done < list.Num() && Sys_Milliseconds() - start < 1000 && DC_PreloadGui( list[done].gui ) ) {
		done++;
	}
	common->Printf( "[DC] %d of %d GUI surfaces prepared in %d ms\n", done, list.Num(), Sys_Milliseconds() - start );
}

// idRenderWorld::RenderScene, called by the player view of the game
// what the map file has of an area
void DrawArea( idRenderWorldLocal *world, int n ) {
	char name[24];
	idStr::snPrintf( name, sizeof( name ), "_area%d", n );
	const byte *blob = Blob( mapFile, HashName( name ) );
	if ( blob ) {
		clipRect = areaRect[n];
		DrawBlob( blob, NULL );
		clipRect = fullScreen;
	}
	// decoration that became part of the map, tools/d3dc/d3dc/statics.py
	for ( int k = 0; ; k++ ) {
		idStr::snPrintf( name, sizeof( name ), "_area%d.%d", n, k );
		const unsigned hash = HashName( name );
		if ( !Find( mapFile.entries, mapFile.num, hash ) ) {
			break;
		}
		blob = Blob( mapFile, hash );
		if ( blob ) {
			DrawBlob( blob, NULL, &world->portalAreas[n] );
		}
	}
}

// The Dark Mod builds stars, moon and clouds in a room of their own and shows
// it through the portal_sky surfaces. It is drawn from the place of its
// info_portalsky, so small in depth that it is behind everything. What is
// translucent there waits in the list from the returned number on.
idVec3 skyRoom;
int DrawSkyRoom( idRenderWorldLocal *world, int viewID ) {
	const byte *blob = Blob( mapFile, HashName( "_sky" ) );
	const int first = numDeferred[1];
	if ( !blob || !( (const int *)blob )[1] ) {
		return first;
	}
	const float *at = (const float *)blob + 2;
	skyRoom.Set( at[0], at[1], at[2] );
	const int area = world->PointInArea( skyRoom );
	if ( area < 0 || area >= MAX_AREAS ) {
		return first;
	}
	const View before = view;
	const Rect rect = areaRect[area];
	const int punched = numDeferred[0], beams = numBeams;
	view.origin = skyRoom;
	PlanesOf( fullScreen, view.planes );
	memcpy( clipPlanes, view.planes, sizeof( clipPlanes ) );
	areaRect[area] = fullScreen;
	const int fogsOfMap = numFogs;
	firstFog = numFogs;
	FindFogs( world );
	numBeams = 0;
	sceneDepth = 0.0004f;
	SetEntityMatrix( NULL );
	DrawArea( world, area );
	const portalArea_t &a = world->portalAreas[area];
	for ( const areaReference_t *ref = a.entityRefs.areaNext; ref != &a.entityRefs; ref = ref->areaNext ) {
		if ( ref->entity->index >= world->numPortalAreas ) {
			DrawEntity( ref->entity, viewID );
		}
	}
	numDeferred[0] = punched;		// that list comes much later
	firstFog = 0;
	numFogs = fogsOfMap;
	numBeams = beams;
	areaRect[area] = rect;
	sceneDepth = 1.0f;
	view = before;
	memcpy( clipPlanes, view.planes, sizeof( clipPlanes ) );
	SetEntityMatrix( NULL );
	return first;
}

void ShowView( float shiftX, float shiftY, unsigned rgb );

void DrawScene( const renderView_t *rv ) {
	idRenderWorldLocal *world = static_cast<idRenderWorldLocal *>( gameRenderWorld );
	if ( translucentOpen ) {
		return;			// a second view in one frame
	}
#ifdef DC_FRAMESTATS
	if ( r_dcSweep.GetBool() ) {
		sweep = r_dcSweepStep.GetInteger() ? r_dcSweepStep.GetInteger() : Max( sweep, 0 );
		rv = SweepView( world, rv );
	}
#endif
#ifdef DC_FRAMESTATS
	if ( r_dcLeast.GetFloat() >= 0.0f ) {
		leastTurn = r_dcLeast.GetFloat();
	}
#endif
	SetupView( *rv );
	picView.renderView = *rv;
	picView.floatTime = rv->time * 0.001f;
	if ( rv->time < lampTime ) {
		LoadLamps( idStr( lampsOf ) );		// another game: as at the start of the map
	}
	lampTime = rv->time;
	NextWater( picView.floatTime );

	const int numAreas = Min( world->numPortalAreas, MAX_AREAS );
	portalSteps = 0;
	statArea = world->PointInArea( view.origin );
#ifdef DC_FRAMESTATS
	if ( r_dcSweepStep.GetInteger() && frame % 60 == 0 ) {
		common->Printf( "[VIEW] %d in area %d at %s\n", sweep, statArea, view.origin.ToString( 0 ) );
		for ( int i = 0; i < numAreas; i++ ) {
			if ( areaVisible[i] ) {
				common->Printf( "[VIEW]   area %d %g %g %g %g\n", i, areaRect[i].x0, areaRect[i].y0, areaRect[i].x1, areaRect[i].y1 );
			}
		}
		for ( const portal_t *p = statArea >= 0 ? world->portalAreas[statArea].portals : NULL; p; p = p->next ) {
			idBounds b;
			b.Clear();
			for ( int k = 0; k < p->w->GetNumPoints(); k++ ) {
				b.AddPoint( ( *p->w )[k].ToVec3() );
			}
			common->Printf( "[VIEW]   portal to %d, %g, blocked %d: %s - %s\n", p->intoArea, p->plane.Distance( view.origin ), p->doublePortal->blockingBits, b[0].ToString( 0 ), b[1].ToString( 0 ) );
		}
	}
#endif
	// Once more a moment later: many things of The Dark Mod only appear when the
	// player has started the mission.
	static int preparedAt = -1;
	const bool loaded = DC_PreloadGuisNow();
	if ( loaded ) {
		ClearDecals();		// a saved game of the same map
	}
	if ( loaded || ( preparedAt >= 0 && idMath::Abs( rv->time - preparedAt ) > 100 ) ) {
		PreloadGuis( world, numAreas );
		preparedAt = loaded ? rv->time : -1;
	}
	if ( statArea >= 0 && statArea < numAreas ) {
		memset( areaVisible, 0, sizeof( areaVisible ) );
		FloodArea( world, statArea, fullScreen, NULL, 0 );
#ifdef DC_FRAMESTATS
		for ( int i = 0; i < numAreas && !r_dcCull.GetBool(); i++ ) {
			areaRect[i] = fullScreen;
		}
#endif
	} else {
		memset( areaVisible, 1, numAreas );		// outside of the map, like the PC version
		for ( int i = 0; i < numAreas; i++ ) {
			areaRect[i] = fullScreen;
		}
	}

	firstFog = 0;
	FindFogs( world );
	FindBeams( world, rv->viewID );
	SetEntityMatrix( NULL );
	skySeen = -1;
	keepAtMost = FOR_WORLD;
	for ( int i = 0; i < numAreas; i++ ) {
		if ( areaVisible[i] ) {
			statAreas++;
			PlanesOf( areaRect[i], clipPlanes );
			DrawArea( world, i );
		}
	}
	keepAtMost = FOR_ENTITIES;
	// a stamp of its own per entity, SetupLights counts viewCount up
	const int stamp = -frame;
	for ( int i = 0; i < numAreas; i++ ) {
		if ( !areaVisible[i] ) {
			continue;
		}
		const portalArea_t &area = world->portalAreas[i];
		for ( const areaReference_t *ref = area.entityRefs.areaNext; ref != &area.entityRefs; ref = ref->areaNext ) {
			idRenderEntityLocal *e = ref->entity;
			// the first ones show the areas again, AddWorldModelEntities()
			if ( e->visibleCount != stamp && e->index >= world->numPortalAreas ) {
				e->visibleCount = stamp;
				statEnts++;
				Rect rect = areaRect[i];
				for ( const areaReference_t *at = e->entityRefs; at; at = at->ownerNext ) {
					const int n = (int)( at->area - world->portalAreas );
					if ( n < numAreas && areaVisible[n] ) {
						Join( rect, areaRect[n] );
					}
				}
				PlanesOf( rect, clipPlanes );
				DrawEntity( e, rv->viewID );
			}
		}
	}
	memcpy( clipPlanes, view.planes, sizeof( clipPlanes ) );
	const int firstOfSky = skySeen >= 0 && !materials[skySeen].bump ? DrawSkyRoom( world, rv->viewID ) : numDeferred[1];
	if ( skySeen >= 0 ) {
		DrawSky();
	}
	OpenTranslucent();
	if ( numDeferred[1] > firstOfSky ) {
		const idVec3 origin = view.origin;
		view.origin = skyRoom;
		sceneDepth = 0.0004f;
		SortDeferred( firstOfSky );
		DrawDeferred( 1, PVR_LIST_TR_POLY, firstOfSky );
		numDeferred[1] = firstOfSky;
		view.origin = origin;
		sceneDepth = 1.0f;
		SetEntityMatrix( NULL );
	}
#ifdef DC_FRAMESTATS
	const uint64_t litBegin = timer_us_gettime64();
#endif
	fog = NULL;
	DrawFigures();
	DrawLit();
#ifdef DC_FRAMESTATS
	statLitUs += (int)( timer_us_gettime64() - litBegin );
#endif
	MakeDecals( world );
	NoteDecals( world, rv->time );
	SortDeferred();
	DrawDeferred( 1, PVR_LIST_TR_POLY );
	fog = NULL;
	StartPictures( true );
	if ( haze.num && half < 0 ) {
		screen.wanted = true;		// from the next frame on
	}
	if ( haze.shown ) {
		ShowView( 0.0f, 0.0f, 0xffffff );
	}
}

}	// namespace

void DC_AddWound( const idRenderEntityLocal *e, const idPlane axis[2], const idMaterial *material ) {
	const int index = MaterialIndex( material );
	if ( index < 0 || !mapFile.num || materials[index].mode == SKY || ListOf( materials[index].mode ) != 1 || numHits >= (int)( sizeof( hits ) / sizeof( hits[0] ) ) ) {
		return;
	}
	Hit &h = hits[numHits++];
	h.entity = e;
	h.axis[0] = axis[0];
	h.axis[1] = axis[1];
	h.material = index;
}

void DC_FreeWounds( const idRenderEntityLocal *e ) {
	FreeWounds( e );
}

void DC_AddDecal( idRenderWorldLocal *world, const decalProjectionInfo_t &info ) {
	const int index = MaterialIndex( info.material );
	if ( index < 0 || !mapFile.num || world != gameRenderWorld || ( materials[index].mode <= PUNCH && !materials[index].glow ) ) {
		return;
	}
	if ( decals.numWaiting < (int)( sizeof( decals.waiting ) / sizeof( decals.waiting[0] ) ) ) {
		decals.waiting[decals.numWaiting++] = info;
	}
}

static void MakeDecal( idRenderWorldLocal *world, const decalProjectionInfo_t &info ) {
	const int index = MaterialIndex( info.material );
#ifdef DC_FRAMESTATS
	const uint64_t begun = timer_us_gettime64();
#endif
	if ( !decals.points ) {
		decals.points = (DecalPoint *)Mem_Alloc( MAX_DECAL_POINTS * sizeof( DecalPoint ) );
	}
	const idVec3 dir = -info.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 1].Normal() * ( info.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 1].Distance( info.projectionOrigin ) > 0.0f ? 1.0f : -1.0f );
	int areas[4];
	const int numAreas = world->BoundsInAreas( info.projectionBounds, areas, 4 );
	// one decal for the map and one for each thing it reaches
	const auto begin = [&]( int entity, const idRenderModel *model, int area ) -> Decal & {
		Decal &d = decals.list[decals.turn];
		d.material = info.material;
		d.model = model;
		d.entity = entity;
		d.area = area;
		d.index = index;
		d.start = info.startTime;
		d.first = decals.next + MAX_POINTS > MAX_DECAL_POINTS ? 0 : decals.next;
		d.num = 0;
		d.bounds.Clear();
		return d;
	};
	const auto finish = []( Decal &d ) {
		if ( !d.num ) {
			return;
		}
		for ( Decal &x : decals.list ) {
			if ( &x == &d || !x.num ) {
				continue;
			}
			// long bursts hit one place again and again
			const bool same = x.material == d.material && x.entity == d.entity && x.area == d.area &&
					( x.bounds.GetCenter() - d.bounds.GetCenter() ).LengthSqr() < 0.02f * ( d.bounds[1] - d.bounds[0] ).LengthSqr();
			if ( same || ( x.first < d.first + d.num && x.first + x.num > d.first ) ) {
				x.num = 0;
			}
		}
		decals.next = d.first + d.num;
		decals.turn = ( decals.turn + 1 ) % MAX_DECALS;
	};
	for ( int i = 0; i < numAreas; i++ ) {
		if ( areas[i] >= MAX_AREAS ) {
			continue;
		}
		Decal &d = begin( -1, NULL, areas[i] );
		char name[24];
		idStr::snPrintf( name, sizeof( name ), "_area%d", areas[i] );
		const byte *blob = Blob( mapFile, HashName( name ) );
		bool more = !blob || CutDecal( d, blob, info, dir );
		for ( int k = 0; more; k++ ) {
			idStr::snPrintf( name, sizeof( name ), "_area%d.%d", areas[i], k );
			const unsigned hash = HashName( name );
			if ( !Find( mapFile.entries, mapFile.num, hash ) ) {
				break;
			}
			blob = Blob( mapFile, hash );
			more = !blob || CutDecal( d, blob, info, dir );
		}
		finish( d );
		const portalArea_t &area = world->portalAreas[areas[i]];
		for ( const areaReference_t *ref = area.entityRefs.areaNext; ref != &area.entityRefs; ref = ref->areaNext ) {
			const idRenderEntityLocal *e = ref->entity;
			const renderEntity_t &p = e->parms;
			if ( e->index < world->numPortalAreas || !p.hModel || p.joints || p.callback || p.weaponDepthHack ) {
				continue;
			}
			const unsigned hash = HashName( p.hModel->Name() );
			idBounds bounds;
			bounds.FromTransformedBounds( e->referenceBounds, p.origin, p.axis );
			const bool ofMap = Find( mapFile.entries, mapFile.num, hash ) != NULL;
			if ( !info.projectionBounds.IntersectsBounds( bounds ) || ( !ofMap && ( p.hModel->IsDynamicModel() != DM_STATIC || p.hModel->DC_ParticleSystem() ) ) ) {
				continue;
			}
			bool done = false;		// in the area before
			for ( const Decal &x : decals.list ) {
				done |= x.num && x.entity == e->index && x.start == info.startTime && x.material == info.material && i > 0;
			}
			blob = done || !ofMap ? NULL : Blob( mapFile, hash );
			if ( blob || ( !done && !ofMap ) ) {
				decalProjectionInfo_t local;
				idRenderModelDecal::GlobalProjectionInfoToLocal( local, info, p.origin, p.axis );
				Decal &x = begin( e->index, p.hModel, -1 );
				if ( blob ) {
					CutDecal( x, blob, local, dir * p.axis.Transpose() );
				} else {
					CutDecal( x, p.hModel, local, dir * p.axis.Transpose() );
				}
				finish( x );
			}
		}
	}
#ifdef DC_FRAMESTATS
	int num = 0, points = 0;
	for ( const Decal &d : decals.list ) {
		num += d.num != 0;
		points += d.num;
	}
	common->Printf( "[STATS] decal %s: %d with %d points now, %d us\n", info.material->GetName(), num, points, (int)( timer_us_gettime64() - begun ) );
#endif
}

// At least one per frame, more while they are cheap.
static void MakeDecals( idRenderWorldLocal *world ) {
	const uint64_t begin = timer_us_gettime64();
	int done = 0;
	while ( done < decals.numWaiting && ( !done || timer_us_gettime64() - begin < 1500 ) ) {
		MakeDecal( world, decals.waiting[done++] );
	}
	if ( done ) {
		decals.numWaiting -= done;
		memmove( decals.waiting, decals.waiting + done, decals.numWaiting * sizeof( decals.waiting[0] ) );
	}
}

// Triangles, later also groups of them, below a size that grows while the
// memory is short are left out.
static void BalanceMemory() {
	if ( kept > DC_VERTEX_MEMORY - 120 * 1024 ) {
		leastTurn = Min( leastTurn * 1.5f + 1.0f, 24.0f );
	} else if ( kept < DC_VERTEX_MEMORY - 300 * 1024 ) {
		leastTurn = leastTurn < 0.5f ? 0.0f : leastTurn * 0.8f;
	}
	kept = 0;
}

namespace {

void (*screenOverlay)();

void FinishScene() {
	OpenTranslucent();
	pvr_list_finish();
	if ( numDeferred[0] ) {
		pvr_list_begin( PVR_LIST_PT_POLY );
#ifdef DC_FRAMESTATS
		statList = 2;
#endif
		DrawDeferred( 0, PVR_LIST_PT_POLY );
		pvr_list_finish();
	}
	pvr_scene_finish();
}

// The view is complete: from here on it goes onto the screen, twice and that
// far apart. What the game draws after that is on top.
void ShowView( float shiftX, float shiftY, unsigned rgb ) {
	FinishScene();
	numDeferred[0] = 0;
	const pvr_ptr_t view = screen.mem[screen.turn];
	screen.before = screen.mem[1] != NULL;
	if ( screen.before ) {
		screen.turn ^= 1;
	}
	scaled = false;
	scaleX = scaleY = 1.0f;
	DC_WaitGraphics();
	pvr_scene_begin();
	pvr_list_begin( PVR_LIST_OP_POLY );
	const unsigned offset = 0x020102 & rgb;		// see DrawBefore
	const auto draw = [=]( float s, float t, float z, unsigned argb ) {
		const float w = 1.0f - shiftX, h = 1.0f - shiftY;
		ScreenCorner( 0.0f, 0.0f, z, s, t, argb, false, offset );
		ScreenCorner( 1.0f, 0.0f, z, s + w, t, argb, false, offset );
		ScreenCorner( 0.0f, 1.0f, z, s, t + h, argb, false, offset );
		ScreenCorner( 1.0f, 1.0f, z, s + w, t + h, argb, true, offset );
	};
	ScreenHeader( PVR_LIST_OP_POLY, view, false, true, shiftX || shiftY );
	draw( shiftX, shiftY, 0.00001f, 0xff000000u | rgb );
	if ( screenOverlay ) {
		screenOverlay();
	}
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_TR_POLY );
	translucentOpen = true;
	DrawHaze( view, shiftX, shiftY, rgb );
	if ( shiftX || shiftY ) {
		ScreenHeader( PVR_LIST_TR_POLY, view, true, true );
		draw( 0.0f, 0.0f, 0.00002f, 0x80000000u | rgb );
	}
	StartPictures( true );
}

}	// namespace

// PlayerView.cpp: the view just drawn is shown twice, shiftX and shiftY apart,
// both in this color. berserk: the frames smear.
void DC_ShowView( float shiftX, float shiftY, unsigned rgb, bool berserk ) {
	if ( !dc_drawPic || half >= 0 ) {
		return;
	}
	screen.wanted = screen.game = true;
	screen.both |= berserk;
	if ( scaled ) {
		ShowView( shiftX, shiftY, rgb );
	}
}

#ifdef DC_FRAMESTATS
extern volatile unsigned DC_readUs;		// dc_discio.cpp
int DC_gameUs, DC_gameTics, DC_gameMost;		// Session.cpp

// What a picture that took long did
void ReportSlow( int drawUs ) {
	static uint64_t last;
	static unsigned reads, opened;
	static unsigned long long bytes;
	const uint64_t now = timer_us_gettime64();
	const DcDiscStats disc = DC_DiscStats();
	if ( last && now - last > 55000 ) {
		common->Printf( "[SLOW] %d: %d ms, game %d in %d steps, at most %d, drawing %d, disc %d ms %d KB\n", frame, (int)( now - last ) / 1000, DC_gameUs / 1000, DC_gameTics, DC_gameMost / 1000, drawUs / 1000,
			( DC_readUs - reads ) / 1000, (int)( disc.bytesRead - bytes ) >> 10 );
		for ( unsigned i = Max( opened, DC_numOpened - Min( DC_numOpened, (unsigned)DC_OPENED ) ); i < DC_numOpened; i++ ) {
			const DcOpened &o = DC_opened[i % DC_OPENED];
			common->Printf( "[SLOW]   %5d ms %s\n", (int)( o.at - (unsigned)last ) / 1000, o.name );
		}
	}
	last = timer_us_gettime64();
	reads = DC_readUs;
	opened = DC_numOpened;
	bytes = disc.bytesRead;
	DC_gameUs = DC_gameTics = DC_gameMost = 0;
}
#endif

// Two players: the upper half goes into a texture of its own first, then the
// lower one onto the screen, with that picture over what is above it. So both
// have the whole vertex memory. No heat haze and no double vision then.
static pvr_ptr_t	upper;
static void (*splitOverlay)();

static void DrawUpper() {
	pvr_poly_cxt_t ctx;
	pvr_poly_hdr_t hdr;
	pvr_poly_cxt_txr( &ctx, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE, 1024, 256, upper, PVR_FILTER_NONE );
	ctx.gen.culling = PVR_CULLING_NONE;
	ctx.txr.env = PVR_TXRENV_REPLACE;
	pvr_poly_compile( &hdr, &ctx );
	pvr_prim( &hdr, sizeof( hdr ) );
	for ( int i = 0; i < 4; i++ ) {
		pvr_vertex_t v = {};
		v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		v.x = i & 1 ? 640.0f : 0.0f;
		v.y = i & 2 ? 240.0f : 0.0f;
		v.z = DC_WORLD_DEPTH * 90.0f;		// nearer than the weapon
		v.u = i & 1 ? 640.0f / 1024.0f : 0.0f;
		v.v = i & 2 ? 240.0f / 256.0f : 0.0f;
		v.argb = 0xffffffff;
		pvr_prim( &v, sizeof( v ) );
	}
	DC_SplitStatus();
	if ( splitOverlay ) {
		splitOverlay();
	}
}

void DC_WorldFrame( void (*overlay)() ) {
	const int start = Sys_Milliseconds();
	const bool two = DC_TwoPlayers();
	// kept through cutscenes: after them there may be no piece of that size
	if ( DC_CoopGame() && !upper ) {
		upper = AllocVideo( 640 * 240 * 2 );
	} else if ( !DC_CoopGame() && upper ) {
		pvr_wait_render_done();
		pvr_mem_free( upper );
		upper = NULL;
		if ( shared ) {
			Mem_Free( shared );
			Mem_Free16( sharedCorners );
			shared = NULL;
			sharedCorners = NULL;
		}
		numShared = 0;
	}
#ifdef DC_FRAMESTATS
	uint64_t startUs = 0;
	int waited = 0;
#endif
	statTris = statGuis = statAreas = statEnts = 0;
	statShadowTris = statLitTris = 0;
	for ( half = two && upper ? 0 : -1; half < 2; half = half < 0 ? 2 : half + 1 ) {
		frame++;
		loadBudget = frame <= firstFrame + ( half > 0 ) ? 0x7fffffff : LOAD_PER_FRAME;
		missing = false;
		numDeferred[0] = numDeferred[1] = 0;
		numCasters = numThings = numBeams = numLit = 0;
		figures.num = figures.numCorners = 0;
		figures.material = -1;
		guis.spent = 0;
		guis.turn = guis.longest;
		guis.longest = NULL;
		guis.wait = 0.0f;
		scaled = half < 0 && PrepareScreen();
		haze.shown = scaled && !screen.game;
		haze.num = 0;
		screen.wanted = screen.both = screen.game = false;
		screenOverlay = overlay;
		shadowsOn = r_shadows.GetBool();
		lightsOf = NULL;
		translucentOpen = false;
		overlayFn = scaled || half == 0 ? NULL : half == 1 ? DrawUpper : overlay;
		splitOverlay = overlay;

#ifdef DC_FRAMESTATS
		const uint64_t waitUs = timer_us_gettime64();
#endif
		DC_WaitGraphics();
#ifdef DC_FRAMESTATS
		if ( startUs ) {
			waited = (int)( timer_us_gettime64() - waitUs );
		} else {
			startUs = timer_us_gettime64();
		}
#endif
		if ( videoWanted > 0 && ShrinkTextures( videoWanted ) ) {
			// what is recorded holds addresses
			for ( GuiRecord &g : guis.list ) {
				g.valid = false;
			}
			huds[0].valid = huds[1].valid = false;
		}
		videoWanted = 0;
		pvr_set_bg_color( 0.0f, 0.0f, 0.0f );
		pvr_set_presort_mode( true );
		pvr_set_zclip( 0.0000001f );		// the sky is not behind the background
		if ( half >= 0 ) {
			scaled = true;
			scaleX = 1.0f;
			scaleY = 0.5f;
			moveY = half * 240.0f;
			pvr_txr_set_stride( 640 );
			if ( half ) {
				pvr_scene_begin();
			} else {
				pvr_scene_begin_rtt( upper, 640, 240, 640 );
			}
		} else if ( scaled ) {
			scaleX = screen.width / 640.0f;
			scaleY = screen.height / 480.0f;
			pvr_txr_set_stride( 640 );
			pvr_scene_begin_rtt( screen.mem[screen.turn], screen.width, screen.height, screen.width );
		} else {
			pvr_scene_begin();
		}
		pvr_list_begin( PVR_LIST_OP_POLY );
		StartPictures( true );

		// The game draws its view: DrawScene for the world, then the HUD, or
		// only the PDA.
		dc_drawScene = DrawScene;
		dc_drawPic = DrawPicture;
		dc_hud = HudHook;
		game->Draw( half > 0 || DC_PdaPlayer() == 1 ? 1 : 0 );
		dc_drawScene = NULL;
		dc_drawPic = NULL;
		dc_hud = NULL;

		if ( scaled && half < 0 ) {
			ShowView( 0.0f, 0.0f, 0xffffff );		// the game did not
		}
		FinishScene();
		if ( half >= 0 ) {
			scaled = false;
			scaleY = 1.0f;
			moveY = 0.0f;
			if ( half == 0 ) {
				BalanceMemory();
			}
		}
	}
	half = -1;

#ifdef DC_FRAMESTATS		// make OPT="-Os -DDC_FRAMESTATS"
	{
		static int draw, frames, slowest, most, shadows, lits;
		static uint64_t begin;
		const uint64_t now = timer_us_gettime64() - waited;		// without the wait between two halves
		draw += (int)( now - startUs );
		shadows += statShadowTris;
		lits += statLitTris;
		slowest = Max( slowest, (int)( now - startUs ) );
		ReportSlow( (int)( now - startUs ) );
		static int blocks, keptThen, keptMost;
		const int bytes = statBytes + statShadowTris * 48;
		if ( counting ) {
			keptThen = kept;
			keptMost = Max( keptMost, bytes - kept );
		}
		most = Max( most, bytes );
		statBytes = statList = 0;
		if ( counting ) {
			const int blocksNow = CountBlocks();
			blocks = Max( blocks, blocksNow );
			SweepResult( bytes, blocksNow );
		}
		counting = r_dcSweep.GetBool() || frames % 60 == 0;
		if ( ++frames == 60 ) {
			common->Printf( "[STATS] %d us per frame, drawing %d, most %d, %d shadow (%d us), %d lit triangles (%d us), %d vertex bytes, shadows %d, light %d\n",
				(int)( now - begin ) / 60, draw / 60, slowest, shadows / 60, statShadowUs / 60, lits / 60, statLitUs / 60, most, r_shadows.GetInteger(), r_dcWorldLight.GetInteger() );
			common->Printf( "[STATS] tile lists: at most %d more blocks of %d; memory %d of %d bytes, %d more counted, triangles from %g pixels\n", blocks, 2 * 300 * 4, keptThen, DC_VERTEX_MEMORY, keptMost, leastTurn * 0.5f );
			blocks = 0;
			common->Printf( "[STATS] map %d us (%d), characters %d (%d), models %d (%d), GUIs %d (%d), particles %d (%d), %d GUIs evaluated, up to %d bytes\n", statPart[0] / 60, statPartNum[0] / 60, statPart[1] / 60, statPartNum[1] / 60,
				statPart[2] / 60, statPartNum[2] / 60, statPart[3] / 60, statPartNum[3] / 60, statPart[4] / 60, statPartNum[4] / 60, statGuiNew, statGuiBytes );
			statGuiNew = statGuiBytes = 0;
			memset( statPart, 0, sizeof( statPart ) );
			memset( statPartNum, 0, sizeof( statPartNum ) );
			ReportVideo();
			common->Printf( "[STATS] small: %d left out\n", statSmall / 60 );
			statSmall = 0;
			common->Printf( "[STATS] lamps: %d vertices, %d us\n", statLampVerts / 60, statLampUs / 60 );
			statLampVerts = statLampUs = 0;
			common->Printf( "[STATS] lit: at most %d, %d pictures over the limit\n", statLitMost, statLitFull );
			statLitMost = statLitFull = 0;
			common->Printf( "[STATS] HUD %d us, %d times new, %d bytes, %d batches\n", statHudUs / 60, statHudNew, statHudBytes, statHudBatches / Max( statHudNew, 1 ) );
			statHudUs = statHudNew = statHudBytes = statHudBatches = 0;
			begin = now;
			frames = draw = slowest = shadows = lits = most = statShadowUs = statLitUs = 0;
		}
	}
#endif
	BalanceMemory();
	if ( frame == firstFrame || frame % 300 == 0 ) {
		common->Printf( "[DC] world frame %d: area %d, %d areas, %d entities, %d GUIs, %d triangles, %d of shadows, %d lit, %d ms, %lu VRAM bytes free%s\n",
			frame, statArea, statAreas, statEnts, statGuis, statTris, statShadowTris, statLitTris, Sys_Milliseconds() - start, (unsigned long)pvr_mem_available(), missing ? ", incomplete" : "" );
	}
}

#ifdef DC_TDM
namespace {
float	menuLayer;
}

void DC_PicturesBegin() {
	LoadMaterials();
	frame++;
	loadBudget = 0x7fffffff;
	menuLayer = 1.0f;
}

void DC_Picture( const char *image, float x, float y, float w, float h, float s1, float t1, float s2, float t2, unsigned color ) {
	char name[256];
	idStr::Copynz( name, image, sizeof( name ) );
	char *ext = strstr( name, ".tga" );
	if ( ext ) {
		*ext = '\0';
	}
	const ImageEntry *e = Find( images, numImages, HashName( name ) );
	const Resource *t = e ? Texture( e->offset ) : NULL;
	if ( !t ) {
		return;
	}
	const bool vq = ( t->format & ( 1u << 30 ) ) != 0;
	pvr_poly_cxt_t ctx;
	pvr_poly_hdr_t hdr;
	pvr_poly_cxt_txr( &ctx, PVR_LIST_TR_POLY, t->format & ~( 1u << 31 ), t->side, t->side, vq ? t->base : t->mem, PVR_FILTER_BILINEAR );
	ctx.txr.mipmap = ( (unsigned)t->format >> 31 ) != 0;
	ctx.txr.env = PVR_TXRENV_MODULATEALPHA;
	ctx.gen.culling = PVR_CULLING_NONE;
	ctx.depth.write = PVR_DEPTHWRITE_DISABLE;
	ctx.blend.src = PVR_BLEND_SRCALPHA;
	ctx.blend.dst = PVR_BLEND_INVSRCALPHA;
	pvr_poly_compile( &hdr, &ctx );
	pvr_prim( &hdr, sizeof( hdr ) );
	menuLayer += 0.001f;
	for ( int i = 0; i < 4; i++ ) {
		pvr_vertex_t v;
		v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		v.x = i & 1 ? x + w : x;
		v.y = i & 2 ? y + h : y;
		v.z = menuLayer;
		v.u = i & 1 ? s2 : s1;
		v.v = i & 2 ? t2 : t1;
		v.argb = color;
		v.oargb = 0;
		pvr_prim( &v, sizeof( v ) );
	}
}
#endif
