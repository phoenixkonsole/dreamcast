/*
 * The picture on the Dreamcast. Opaque triangles go straight to the tile
 * accelerator, those with holes and blended ones wait in main memory until
 * the opaque list is closed. The PowerVR2 does not sort: blended surfaces keep
 * the order of the engine. GPL-3.0-or-later.
 */
#include <kos.h>
#include <malloc.h>
#include "rt_local.h"
void RT_SoundLog( void );
void RT_DiscLog( void );
#include "rt_texture.h"

#ifndef RT_BLEND_KB
#define RT_BLEND_KB 512
#endif
#define MAXTEX 1280
/* For the corners of a picture, twice. More than fits stops the chip of a real console (Flycast has no
 * such limit), so RTB_Triangles() counts and leaves out what is too much. The last part is kept for
 * what is painted over the picture, more for all that is not opaque: as much as the last picture had. */
#define TA_KB 1000
#define TA_FLAT ( 12 * 1024 )

static struct { pvr_ptr_t mem; int size; uint16_t w, h; uint8_t format, vq, alpha, used; } tex[MAXTEX];
static uint32_t *wait[2];           /* punch-through grows up, blended grows down */
static uint32_t *buffer, *bufferEnd;
static int frames, dropped, triangles, blendTris, corners;
static int taken, takenOpaque, blendRoom;        /* bytes of TA_KB */
static rtState_t last;
static int lastList = -1;
static pvr_dr_state_t dr;
static uint64_t started, busy;

int RT_HeapUsed( void ) { return mallinfo().uordblks; }
void RTB_Init( int *w, int *h ) {
	static int ready;
	*w = 640;
	*h = 480;
	if ( !ready ) {
		pvr_init_params_t p = {
			{ PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_8 },
			TA_KB * 1024, 0, 0, 1 /* no sorting */, 3, 0
		};
		vid_set_mode( DM_640x480, PM_RGB565 );
		pvr_init( &p );
		pvr_set_bg_color( 0, 0, 0 );
		pvr_set_zclip( 1e-20f );        /* the sky is further away than the usual background */
		buffer = memalign( 32, RT_BLEND_KB * 1024 );
		bufferEnd = buffer + RT_BLEND_KB * 256 / 6 * 6;
		ready = 1;
		printf( "[RT] video memory %u KB free\n", (unsigned)pvr_mem_available() / 1024 );
	}
}

static int texGen[MAXTEX + 1];      /* counts the changes of texture n - 1, for header() */
int RTB_NewTexture( void ) {
	int i;
	for ( i = 0; i < MAXTEX - 1 && tex[i].used; i++ ) { }
	tex[i].used = 1;
	return i;
}
void RTB_FreeTexture( int t ) {
	if ( tex[t].mem ) {
		pvr_mem_free( tex[t].mem );
	}
	texGen[t + 1]++;
	memset( &tex[t], 0, sizeof( tex[t] ) );
}
int RTB_TextureMemory( void ) {
	int i, n = 0;
	for ( i = 0; i < MAXTEX; i++ ) { n += tex[i].size; }
	return n;
}
static int reserve( int t, int size ) {
	texGen[t + 1]++;
	if ( tex[t].mem && tex[t].size == size ) {
		return 1;
	}
	if ( tex[t].mem ) {
		pvr_mem_free( tex[t].mem );
	}
	tex[t].mem = pvr_mem_malloc( size );
	tex[t].size = tex[t].mem ? size : 0;
	if ( !tex[t].mem ) {
		printf( "[RT] video memory full: %d bytes, %u free\n", size, (unsigned)pvr_mem_available() );
	}
	return tex[t].mem != NULL;
}
void RTB_UploadPacked( int t, const void *data, int size ) {
	const rtTexture_t *h = data;
	int n = size - sizeof( *h );
	tex[t].w = h->w;
	tex[t].h = h->h;
	tex[t].format = h->format;
	tex[t].vq = h->vq;
	tex[t].alpha = h->alpha;
	if ( reserve( t, ( n + 31 ) & ~31 ) ) {
		pvr_txr_load( h + 1, tex[t].mem, n );
	}
}
/* light maps and the few pictures the engine makes itself */
void RTB_Upload( int t, int w, int h, const uint8_t *p, int alpha ) {
	int tw = w < 8 ? 8 : w, th = h < 8 ? 8 : h, x, y;
	uint16_t *o = memalign( 32, tw * th * 2 );
	if ( !o ) {
		return;
	}
	for ( y = 0; y < th; y++ ) {
		for ( x = 0; x < tw; x++ ) {
			const uint8_t *c = p + ( ( y * h / th ) * w + x * w / tw ) * 4;
			o[RT_Twiddle( x, y, tw, th )] = alpha ? ( c[3] >> 4 ) << 12 | ( c[0] >> 4 ) << 8 | ( c[1] >> 4 ) << 4 | c[2] >> 4
											: ( c[0] >> 3 ) << 11 | ( c[1] >> 2 ) << 5 | c[2] >> 3;
		}
	}
	tex[t].w = tw;
	tex[t].h = th;
	tex[t].format = alpha ? 2 : 1;
	tex[t].vq = 0;
	tex[t].alpha = alpha;
	if ( reserve( t, tw * th * 2 ) ) {
		pvr_txr_load( o, tex[t].mem, tw * th * 2 );
	}
	free( o );
}

static void newHeader( pvr_poly_hdr_t *out, const rtState_t *s ) {
	static const uint32_t formats[3] = { PVR_TXRFMT_ARGB1555, PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444 };
	static const int lists[3] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY };
	pvr_poly_cxt_t c;
	int t = s->texture;
	if ( t >= 0 && tex[t].mem ) {
		pvr_poly_cxt_txr( &c, lists[s->list], formats[tex[t].format] | PVR_TXRFMT_TWIDDLED | ( tex[t].vq ? PVR_TXRFMT_VQ_ENABLE : 0 ),
						  tex[t].w, tex[t].h, tex[t].mem, PVR_FILTER_BILINEAR );
		c.txr.env = PVR_TXRENV_MODULATEALPHA;
		c.txr.alpha = tex[t].alpha ? PVR_TXRALPHA_ENABLE : PVR_TXRALPHA_DISABLE;
		c.txr.uv_clamp = ( s->clampU ? PVR_UVCLAMP_U : 0 ) | ( s->clampV ? PVR_UVCLAMP_V : 0 );
	} else {
		pvr_poly_cxt_col( &c, lists[s->list] );
	}
	c.gen.alpha = s->list == RT_LIST_OPAQUE ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
	c.gen.culling = PVR_CULLING_NONE;       /* rt_gl.c has done it */
	c.gen.shading = PVR_SHADE_GOURAUD;
	c.gen.fog_type = PVR_FOG_DISABLE;
	c.blend.src = s->list == RT_LIST_PUNCH ? PVR_BLEND_SRCALPHA : s->src;   /* RT_* are in the order of the hardware */
	c.blend.dst = s->list == RT_LIST_PUNCH ? PVR_BLEND_INVSRCALPHA : s->dst;
	/* EQUAL as "not behind": the second pass has the same corners, but may be split differently */
	c.depth.comparison = s->depth == RT_DEPTH_ALWAYS ? PVR_DEPTHCMP_ALWAYS : PVR_DEPTHCMP_GEQUAL;
	c.depth.write = s->depthWrite ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
	pvr_poly_compile( out, &c );
}

/* The same states come in every picture, so the finished headers are kept. */
#define HEADERS 256
static void header( pvr_poly_hdr_t *out, const rtState_t *s ) {
	static struct { uint32_t h[4]; rtState_t s; int gen; } kept[HEADERS];
	int i = (unsigned)( s->texture * 7 + s->list * 61 + s->src * 11 + s->dst * 23 + s->depth * 3 + s->depthWrite ) % HEADERS;
	int gen = texGen[s->texture + 1] + 1;
	if ( kept[i].gen != gen || memcmp( &kept[i].s, s, sizeof( *s ) ) ) {
		newHeader( out, s );
		memcpy( kept[i].h, out, 16 );
		kept[i].s = *s;
		kept[i].gen = gen;
		return;
	}
	memcpy( out, kept[i].h, 16 );
	memset( (char *)out + 16, 0, 16 );
}

#ifdef RT_CHECK
/* CHECK=1: what the tile accelerator needs for a picture. Flycast has no limit there, the chip leaves
 * out triangles. It keeps 24 bytes for a corner and 12 for a strip of up to six triangles, and a pointer
 * to the strip for each tile (32 x 32 dots) that it touches; blocks of pointers that are full go on in
 * the room for overflow, three times the size of the first blocks. */
static struct { unsigned short n[3][15][20]; int bytes, corners, most, mostRoom, over; float x0, x1, y0, y1; } ta;
static const int taBlock[3] = { 16, 8, 16 };
static void taCorner( int list, float x, float y, int end ) {
	if ( !ta.corners++ ) { ta.x0 = ta.x1 = x; ta.y0 = ta.y1 = y; }
	if ( x < ta.x0 ) { ta.x0 = x; }
	if ( x > ta.x1 ) { ta.x1 = x; }
	if ( y < ta.y0 ) { ta.y0 = y; }
	if ( y > ta.y1 ) { ta.y1 = y; }
	if ( end || ta.corners == 8 ) {
		int i, k, x0 = ta.x0 < 0 ? 0 : (int)ta.x0 / 32, x1 = ta.x1 > 639 ? 19 : (int)ta.x1 / 32;
		int y0 = ta.y0 < 0 ? 0 : (int)ta.y0 / 32, y1 = ta.y1 > 479 ? 14 : (int)ta.y1 / 32;
		ta.bytes += 12 + ta.corners * 24;
		if ( ta.x1 >= 0 && ta.y1 >= 0 ) {
			for ( i = y0; i <= y1; i++ ) { for ( k = x0; k <= x1; k++ ) { ta.n[list][i][k]++; } }
		}
		ta.corners = 0;
		if ( !end ) { taCorner( list, x, y, 0 ); ta.corners = 2; }      /* the next part repeats two */
	}
}
static void taEnd( void ) {
	int l, i, k, room = 0, all = 300 * ( 16 + 16 + 8 ) * 4 * 3;
	for ( l = 0; l < 3; l++ ) {
		for ( i = 0; i < 15; i++ ) {
			for ( k = 0; k < 20; k++ ) { room += ( ta.n[l][i][k] ? ( ta.n[l][i][k] - 1 ) / ( taBlock[l] - 1 ) : 0 ) * taBlock[l] * 4; }
		}
	}
	if ( ta.bytes > ta.most ) { ta.most = ta.bytes; }
	if ( room > ta.mostRoom ) { ta.mostRoom = room; }
	if ( ta.bytes > TA_KB * 1024 || room > all ) {
		if ( ta.over++ < 20 ) { printf( "[TA] TOO MUCH in picture %d: %d KB of %d, pointers %d of %d\n", frames, ta.bytes / 1024, TA_KB, room, all ); }
	}
	if ( ta.bytes > taken ) { printf( "[TA] counted %d, needs %d\n", taken, ta.bytes ); }
	if ( frames % 120 == 119 ) { printf( "[TA] most so far: %d KB of %d, pointers %d of %d, %d too much\n", ta.most / 1024, TA_KB, ta.mostRoom, all, ta.over ); }
	memset( ta.n, 0, sizeof( ta.n ) );
	ta.bytes = ta.corners = 0;
}
#else
#define taCorner( list, x, y, end )
#define taEnd()
#endif

static void fill( pvr_vertex_t *o, const rtVertex_t *v, int end ) {
	o->flags = end ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
	o->x = v->x;
	o->y = v->y;
	o->z = v->z;
	o->u = v->u;
	o->v = v->v;
	o->argb = v->argb;
	o->oargb = 0;
}

void RTB_BeginFrame( void ) {
	pvr_wait_ready();
	started = timer_us_gettime64();
	pvr_scene_begin();
	pvr_list_begin( PVR_LIST_OP_POLY );
	pvr_dr_init( &dr );
	wait[0] = buffer;
	wait[1] = bufferEnd;
	lastList = -1;
	blendRoom = ( taken - takenOpaque ) + 4 * 1024;
	if ( blendRoom > TA_KB * 512 ) { blendRoom = TA_KB * 512; }
	triangles = blendTris = corners = taken = takenOpaque = 0;
}

/* Joins neighbouring triangles to strips: half of the corners for the chip, and for its memory.
 * Nothing is culled there, so the direction of a triangle does not matter. */
#define LAST 0x8000
#define MAXSTRIP 6144
static unsigned short strip[MAXSTRIP];
extern int rt_sameTriangles;
static int stripsOf, stripsNow, stripsBytes;
static inline int has( const unsigned short *t, int a, int b ) {       /* the third corner, if a and b are corners */
	if ( t[0] == a ) { return t[1] == b ? t[2] : t[2] == b ? t[1] : -1; }
	if ( t[1] == a ) { return t[0] == b ? t[2] : t[2] == b ? t[0] : -1; }
	if ( t[2] == a ) { return t[0] == b ? t[1] : t[1] == b ? t[0] : -1; }
	return -1;
}
static int strips( const unsigned short *t, int count ) {
	const unsigned short *end = t + count;
	int n = 0;
	stripsBytes = 0;
	while ( t < end ) {
		int first = n;
		int a = t[0], b = t[1], c = t[2], next = -1;
		t += 3;
		if ( t < end && a != b && b != c && a != c ) {
			int x = a;
			/* the corner that the next one lacks goes first */
			if ( ( next = has( t, b, c ) ) < 0 ) {
				if ( ( next = has( t, a, c ) ) >= 0 ) {
					a = b; b = x;
				} else if ( ( next = has( t, a, b ) ) >= 0 ) {
					a = c; c = x;
				}
			}
			if ( next >= 0 && t + 3 < end && has( t + 3, b, next ) >= 0 && has( t + 3, c, next ) < 0 ) {
				x = b; b = c; c = x;
			}
		}
		strip[n++] = a;
		strip[n++] = b;
		strip[n++] = c;
		while ( next >= 0 ) {
			b = c;
			c = next;
			strip[n++] = c;
			t += 3;
			next = t < end ? has( t, b, c ) : -1;
		}
		strip[n - 1] |= LAST;
		{       /* the chip cuts it to parts of six triangles: 12 bytes each, and two corners more */
			int parts = ( n - first + 3 ) / 6;
			stripsBytes += parts * 12 + ( n - first + 2 * ( parts - 1 ) ) * 24;
		}
	}
	return n;
}

/* What waits is packed to six words. The depth is never negative: its sign marks the end of a strip,
 * depth 0 a header. */
#define PACK 6
static void pack( uint32_t *o, const rtVertex_t *v, int end ) {
	float *f = (float *)o;
	f[0] = v->z;
	f[1] = v->x;
	f[2] = v->y;
	f[3] = v->u;
	f[4] = v->v;
	o[5] = v->argb;
	if ( !( o[0] & 0x7fffffff ) ) { o[0] = 1; }
	o[0] = ( o[0] & 0x7fffffff ) | ( end ? 0x80000000u : 0 );
}
static void packHeader( uint32_t *o, const rtState_t *s ) {
	pvr_poly_hdr_t h;
	header( &h, s );
	o[0] = 0;
	memcpy( o + 1, &h, 16 );
}

/* The two waiting lists share one buffer. Blended triangles have to keep their
 * order, so they are written downwards as whole packets and sent from the top. */
void RTB_Triangles( const rtState_t *s, const rtVertex_t *v, const unsigned short *idx, int count ) {
	int i, n, fresh, keep;
	while ( count > MAXSTRIP ) {
		stripsOf = 0;
		RTB_Triangles( s, v, idx, MAXSTRIP );
		stripsOf = 0;
		idx += MAXSTRIP;
		count -= MAXSTRIP;
	}
	fresh = s->list != lastList || memcmp( s, &last, sizeof( *s ) );
	triangles += count / 3;
	if ( rt_sameTriangles && stripsOf == count ) {
		n = stripsNow;
	} else {
		n = stripsNow = strips( idx, count );
		stripsOf = count;
	}
	keep = s->depth == RT_DEPTH_ALWAYS ? 64 : TA_FLAT;
	if ( s->list == RT_LIST_OPAQUE && blendRoom > taken - takenOpaque ) {
		keep += blendRoom - ( taken - takenOpaque );     /* still to come */
	}
	if ( taken + stripsBytes > TA_KB * 1024 - keep ) {
		dropped += count / 3;
		return;
	}
	taken += stripsBytes;
	if ( s->list == RT_LIST_OPAQUE ) {
		takenOpaque += stripsBytes;
		if ( fresh ) {
			pvr_poly_hdr_t *h = (pvr_poly_hdr_t *)pvr_dr_target( dr ), tmp;
			header( &tmp, s );
			*h = tmp;
			pvr_dr_commit( h );
		}
		corners += n;
		for ( i = 0; i < n; i++ ) {
			pvr_vertex_t *o = pvr_dr_target( dr );
			fill( o, &v[strip[i] & ~LAST], strip[i] & LAST );
			taCorner( 0, o->x, o->y, strip[i] & LAST );
			pvr_dr_commit( o );
		}
	} else {
		int words = ( n + fresh ) * PACK;
		uint32_t *o;
		if ( wait[0] + words > wait[1] ) {
			taken -= stripsBytes;
			dropped += count / 3;
			return;
		}
		blendTris += count / 3;
		corners += n;
		if ( s->list == RT_LIST_PUNCH ) {
			o = wait[0];
			wait[0] += words;
			if ( fresh ) { packHeader( o, s ); o += PACK; }
			for ( i = 0; i < n; i++, o += PACK ) { pack( o, &v[strip[i] & ~LAST], strip[i] & LAST ); }
		} else {
			o = wait[1];
			wait[1] -= words;
			if ( fresh ) { o -= PACK; packHeader( o, s ); }
			for ( i = 0; i < n; i++ ) { o -= PACK; pack( o, &v[strip[i] & ~LAST], strip[i] & LAST ); }
		}
	}
	last = *s;
	lastList = s->list;
}

static void submit( const uint32_t *p, int list ) {
	uint32_t *o = (uint32_t *)pvr_dr_target( dr );
	if ( !p[0] ) {
		o[0] = p[1];
		o[1] = p[2];
		o[2] = p[3];
		o[3] = p[4];
		o[4] = o[5] = o[6] = o[7] = 0;
	} else {
		o[0] = p[0] >> 31 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		o[1] = p[1];
		o[2] = p[2];
		o[3] = p[0] & 0x7fffffff;
		o[4] = p[3];
		o[5] = p[4];
		o[6] = p[5];
		o[7] = 0;
		taCorner( list, ( (const float *)p )[1], ( (const float *)p )[2], p[0] >> 31 );
	}
	pvr_dr_commit( o );
}
static uint64_t lastPicture;
static int longest, over;         /* pictures, for the log */
void RTB_EndFrame( void ) {
	uint32_t *p;
	pvr_dr_finish();
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_PT_POLY );
	pvr_dr_init( &dr );
	for ( p = buffer; p < wait[0]; p += PACK ) { submit( p, 1 ); }
	pvr_dr_finish();
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_TR_POLY );
	pvr_dr_init( &dr );
	for ( p = bufferEnd - PACK; p >= wait[1]; p -= PACK ) { submit( p, 2 ); }
	pvr_dr_finish();
	pvr_list_finish();
	pvr_scene_finish();
	taEnd();
	busy += timer_us_gettime64() - started;
	{
		uint64_t t = timer_us_gettime64();
		int ms = lastPicture ? (int)( ( t - lastPicture ) / 1000 ) : 0;
		lastPicture = t;
		longest = ms > longest ? ms : longest;
		over += ms > 66;
		if ( ms > 150 ) { printf( "[RT] picture %d took %d ms\n", frames + 1, ms ); }
	}
	if ( ++frames % 120 == 0 ) {
		printf( "[RT] picture %d: %d triangles (%d waiting), %d corners, %d dropped, %d ms, textures %d KB, %u KB video memory free\n", frames,
				triangles, blendTris, corners, dropped, (int)( busy / 120000 ), RTB_TextureMemory() / 1024, (unsigned)pvr_mem_available() / 1024 );
		{
			extern int rt_piecesRead, rt_piecesMs;
			static uint64_t was;
			uint64_t t = timer_us_gettime64();
			printf( "[RT] %d ms from picture to picture, the longest %d, %d over 66; %d animation pieces read in %d ms\n",
					(int)( ( t - was ) / 120000 ), longest, over, rt_piecesRead, rt_piecesMs );
			longest = over = 0;
			RT_SoundLog();
			RT_DiscLog();
			was = t;
			rt_piecesRead = rt_piecesMs = 0;
		}
		busy = 0;
		dropped = 0;
	}
}
void RTB_Screenshot( const char *name ) { }

/* ---- see tr_local.h */
static void *slow[8];
void *RT_SlowAlloc( int slot, int size ) {
	if ( slow[slot] ) {
		pvr_mem_free( slow[slot] );
	}
	slow[slot] = pvr_mem_malloc( ( size + 31 ) & ~31 );
	printf( "[RT] %d KB of the video memory for other things: %s\n", size / 1024, slow[slot] ? "ok" : "none left" );
	return slow[slot];
}
void RT_SlowWrite( void *to, const void *from, int size ) {
	volatile uint32_t *t = to;
	const uint8_t *f = from;
	uint32_t v;
	for ( ; size > 0; size -= 4, f += 4 ) {
		memcpy( &v, f, 4 );
		*t++ = v;
	}
}
void RT_SlowRead( void *to, const void *from, int size ) {
	const volatile uint32_t *f = from;
	uint32_t *t = to;
	for ( ; size > 0; size -= 4 ) {
		*t++ = *f++;
	}
}
