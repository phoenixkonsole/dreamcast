/*
 * The picture on the Dreamcast. Opaque triangles go straight to the tile
 * accelerator, those with holes and blended ones wait in main memory until
 * the opaque list is closed. The PowerVR2 does not sort: blended surfaces keep
 * the order of the engine. GPL-2.0-or-later.
 */
#include <kos.h>
#include <malloc.h>
#include "jk_local.h"
#include "jk_texture.h"

#ifndef JK_VERTEX_KB
#define JK_VERTEX_KB 930		/* of each of the two buffers: one is drawn while the other one is filled */
#endif
#ifndef JK_LISTS
#define JK_LISTS 6           /* times 28 KB for full tiles, for both buffers */
#endif
#ifndef JK_BLEND_KB
#define JK_BLEND_KB 256
#endif
#define MAXTEX 1280

int JK_HeapLeft( void );
static struct { pvr_ptr_t mem; int size; uint16_t w, h; uint8_t format, vq, alpha, used; } tex[MAXTEX];
static uint32_t *wait[2];           /* punch-through grows up, blended grows down */
static uint32_t *buffer, *bufferEnd;
static int frames, dropped, triangles, blendTris, corners, chip, chipMost, waitMost;
static jkState_t last;
static int lastList = -1;
static pvr_dr_state_t dr;
static uint64_t started, busy;

void JKB_Init( int *w, int *h ) {
	static int ready;
	*w = 640;
	*h = 480;
	if ( !ready ) {
		pvr_init_params_t p = {
			{ PVR_BINSIZE_8, PVR_BINSIZE_0, PVR_BINSIZE_8, PVR_BINSIZE_0, PVR_BINSIZE_8 },
			JK_VERTEX_KB * 1024, 0, 0, 1 /* no sorting */, JK_LISTS, 0 /* two buffers */
		};
		vid_set_mode( DM_640x480, PM_RGB565 );
		pvr_init( &p );
		pvr_set_bg_color( 0, 0, 0 );
		pvr_set_zclip( 1e-20f );        /* the sky is further away than the usual background */
		buffer = (uint32_t *)memalign( 32, JK_BLEND_KB * 1024 );
		bufferEnd = buffer + JK_BLEND_KB * 256 / 6 * 6;
		ready = 1;
		printf( "[JK] video memory %u KB free\n", (unsigned)pvr_mem_available() / 1024 );
	}
}

int JKB_NewTexture( void ) {
	int i;
	for ( i = 0; i < MAXTEX - 1 && tex[i].used; i++ ) { }
	tex[i].used = 1;
	return i;
}
void JKB_FreeTexture( int t ) {
	if ( tex[t].mem ) {
		pvr_mem_free( tex[t].mem );
	}
	memset( &tex[t], 0, sizeof( tex[t] ) );
}
int JKB_TextureMemory( void ) {
	int i, n = 0;
	for ( i = 0; i < MAXTEX; i++ ) { n += tex[i].size; }
	return n;
}
static int reserve( int t, int size ) {
	if ( tex[t].mem && tex[t].size == size ) {
		return 1;
	}
	if ( tex[t].mem ) {
		pvr_mem_free( tex[t].mem );
	}
	tex[t].mem = pvr_mem_malloc( size );
	tex[t].size = tex[t].mem ? size : 0;
	if ( !tex[t].mem ) {
		printf( "[JK] video memory full: %d bytes, %u free\n", size, (unsigned)pvr_mem_available() );
	}
	return tex[t].mem != NULL;
}
void JKB_UploadPacked( int t, const void *data, int size ) {
	const jkTexture_t *h = (const jkTexture_t *)data;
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
void JKB_Upload( int t, int w, int h, const uint8_t *p, int alpha ) {
	int tw = w < 8 ? 8 : w, th = h < 8 ? 8 : h, x, y;
	uint16_t *o = (uint16_t *)memalign( 32, tw * th * 2 );
	if ( !o ) {
		return;
	}
	for ( y = 0; y < th; y++ ) {
		for ( x = 0; x < tw; x++ ) {
			const uint8_t *c = p + ( ( y * h / th ) * w + x * w / tw ) * 4;
			o[JK_Twiddle( x, y, tw, th )] = alpha ? ( c[3] >> 4 ) << 12 | ( c[0] >> 4 ) << 8 | ( c[1] >> 4 ) << 4 | c[2] >> 4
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

static void header( pvr_poly_hdr_t *out, const jkState_t *s ) {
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
	c.gen.alpha = s->list == JK_LIST_OPAQUE ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
	c.gen.culling = PVR_CULLING_NONE;       /* jk_gl.cpp has done it */
	c.gen.shading = PVR_SHADE_GOURAUD;
	c.gen.fog_type = s->fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
	c.gen.clip_mode = PVR_USERCLIP_INSIDE;
	c.blend.src = (pvr_blend_mode_t)( s->list == JK_LIST_PUNCH ? PVR_BLEND_SRCALPHA : s->src );   /* JK_* are in the order of the hardware */
	c.blend.dst = (pvr_blend_mode_t)( s->list == JK_LIST_PUNCH ? PVR_BLEND_INVSRCALPHA : s->dst );
	/* EQUAL as "not behind": the second pass has the same corners, but may be split differently */
	c.depth.comparison = s->depth == JK_DEPTH_ALWAYS ? PVR_DEPTHCMP_ALWAYS : PVR_DEPTHCMP_GEQUAL;
	c.depth.write = s->depthWrite ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
	pvr_poly_compile( out, &c );
}

/* the part of the screen for what follows, in tiles; every list has its own */
static void clipTo( uint32_t *o, const jkClip_t *c ) {
	o[0] = PVR_CMD_USERCLIP;
	o[1] = o[2] = o[3] = 0;
	o[4] = c->x0;
	o[5] = c->y0;
	o[6] = c->x1;
	o[7] = c->y1;
}
static jkClip_t clipNow[3];

static void fill( pvr_vertex_t *o, const jkVertex_t *v, int end ) {
	const uint32_t *f = &v->flags + 1;
	uint32_t *t = (uint32_t *)o;
	t[0] = end ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
	t[1] = f[0];
	t[2] = f[1];
	t[3] = f[2];
	t[4] = f[3];
	t[5] = f[4];
	t[6] = f[5];
	t[7] = 0;
}

static jkFog_t fogNow, fogNext;
void JKB_Fog( const jkFog_t *f ) { fogNext = *f; }
static void setFog( void ) {
	const float farthest = 16384;
	float t[129];
	int i;
	fogNow = fogNext;
	/* the places in the table: z of the corners times a number, from 1 to 256 */
	for ( i = 0; i < 129; i++ ) {
		const float d = farthest / ( (float)( 1 << ( i >> 4 ) ) * ( ( i & 15 ) + 16 ) * ( 1.0f / 16 ) );
		t[i] = fogNow.density > 0 ? 1.0f - expf( -d * d * fogNow.density * fogNow.density )
			: fogNow.end > fogNow.start ? ( d - fogNow.start ) / ( fogNow.end - fogNow.start ) : 0;
		t[i] = t[i] < 0 ? 0 : t[i] > 1 ? 1 : t[i];
	}
	pvr_fog_table_color( 1.0f, fogNow.color[0], fogNow.color[1], fogNow.color[2] );
	pvr_fog_far_depth( farthest / fogNow.depth );
	pvr_fog_table_custom( t );
}

void JKB_BeginFrame( void ) {
	pvr_wait_ready();
	if ( memcmp( &fogNow, &fogNext, sizeof( fogNow ) ) ) {
		setFog();
	}
	started = timer_us_gettime64();
	pvr_scene_begin();
	pvr_list_begin( PVR_LIST_OP_POLY );
	pvr_dr_init( &dr );
	wait[0] = buffer;
	wait[1] = bufferEnd;
	lastList = -1;
	memset( clipNow, 255, sizeof( clipNow ) );
	triangles = blendTris = corners = chip = 0;
}

/* Joins neighbouring triangles to strips: half of the corners for the chip, and for its memory.
 * Nothing is culled there, so the direction of a triangle does not matter. */
#define LAST 0x8000
#define MAXSTRIP 6144
static unsigned short strip[MAXSTRIP];
extern int jk_sameTriangles;
extern float jk_coarse;
static float coarseFor( void ) {        /* up to 4 while there is room, up to 10 when it is nearly full */
	const float full = (float)chip / ( JK_VERTEX_KB * 1024 );
	return full < 0.7f ? 1.0f + ( full - 0.4f ) * 10.0f : 4.0f + ( full - 0.7f ) * 20.0f;
}
static int stripsOf, stripsNow;
static inline int has( const unsigned short *t, int a, int b ) {       /* the third corner, if a and b are corners */
	if ( t[0] == a ) { return t[1] == b ? t[2] : t[2] == b ? t[1] : -1; }
	if ( t[1] == a ) { return t[0] == b ? t[2] : t[2] == b ? t[0] : -1; }
	if ( t[2] == a ) { return t[0] == b ? t[1] : t[1] == b ? t[0] : -1; }
	return -1;
}
static int strips( const unsigned short *t, int count ) {
	const unsigned short *end = t + count;
	int n = 0;
	while ( t < end ) {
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
	}
	{                           /* what the chip keeps: strips of at most six triangles, 24 bytes per corner */
		int i, run = 0;
		for ( i = 0; i < n; i++ ) {
			chip += 24;
			if ( strip[i] & LAST ) { run = 0; chip += 12; } else if ( ++run == 8 ) { run = 2; chip += 60; }
		}
	}
	return n;
}

/* What waits is packed to six words. The depth is never negative: its sign marks the end of a strip,
 * depth 0 a header or, with the first word behind it 0, a part of the screen. */
#define PACK 6
static void pack( uint32_t *o, const jkVertex_t *v, int end ) {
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
static void packHeader( uint32_t *o, const jkState_t *s ) {
	pvr_poly_hdr_t h;
	header( &h, s );
	o[0] = 0;
	memcpy( o + 1, &h, 16 );
}
static void packClip( uint32_t *o, const jkClip_t *c ) {
	o[0] = o[1] = 0;
	memcpy( o + 2, c, 4 );
}

/* The two waiting lists share one buffer. Blended triangles have to keep their
 * order, so they are written downwards as whole packets and sent from the top. */
void JKB_Triangles( const jkState_t *s, const jkVertex_t *v, const unsigned short *idx, int count ) {
	int i, n, fresh, clip;
	while ( count > MAXSTRIP ) {
		stripsOf = 0;
		JKB_Triangles( s, v, idx, MAXSTRIP );
		stripsOf = 0;
		idx += MAXSTRIP;
		count -= MAXSTRIP;
	}
	fresh = s->list != lastList || memcmp( s, &last, sizeof( *s ) );
	clip = memcmp( &s->clip, &clipNow[s->list], sizeof( s->clip ) ) != 0;
	triangles += count / 3;
	if ( jk_sameTriangles && stripsOf == count ) {
		n = stripsNow;
	} else {
		n = stripsNow = strips( idx, count );
		stripsOf = count;
	}
	if ( chip > JK_VERTEX_KB * 1024 / 2 && coarseFor() > jk_coarse ) {      /* already for the second player's view */
		jk_coarse = coarseFor();
	}
	if ( chip > ( JK_VERTEX_KB - 8 ) * 1024 ) {        /* it would write over other things */
		dropped += count / 3;
		return;
	}
	if ( s->list == JK_LIST_OPAQUE ) {
		if ( clip ) {
			uint32_t *o = (uint32_t *)pvr_dr_target( dr );
			clipTo( o, &s->clip );
			pvr_dr_commit( o );
			clipNow[s->list] = s->clip;
		}
		if ( fresh ) {
			pvr_poly_hdr_t *h = (pvr_poly_hdr_t *)pvr_dr_target( dr ), tmp;
			header( &tmp, s );
			*h = tmp;
			pvr_dr_commit( h );
		}
		corners += n;
		for ( i = 0; i < n; i++ ) {
			pvr_vertex_t *o = (pvr_vertex_t *)pvr_dr_target( dr );
			fill( o, &v[strip[i] & ~LAST], strip[i] & LAST );
			pvr_dr_commit( o );
		}
	} else {
		int words = ( n + fresh + clip ) * PACK;
		uint32_t *o;
		if ( wait[0] + words > wait[1] ) {
			dropped += count / 3;
			return;
		}
		clipNow[s->list] = s->clip;
		blendTris += count / 3;
		corners += n;
		if ( s->list == JK_LIST_PUNCH ) {
			o = wait[0];
			wait[0] += words;
			if ( clip ) { packClip( o, &s->clip ); o += PACK; }
			if ( fresh ) { packHeader( o, s ); o += PACK; }
			for ( i = 0; i < n; i++, o += PACK ) { pack( o, &v[strip[i] & ~LAST], strip[i] & LAST ); }
		} else {
			o = wait[1];
			wait[1] -= words;
			if ( clip ) { o -= PACK; packClip( o, &s->clip ); }
			if ( fresh ) { o -= PACK; packHeader( o, s ); }
			for ( i = 0; i < n; i++ ) { o -= PACK; pack( o, &v[strip[i] & ~LAST], strip[i] & LAST ); }
		}
	}
	last = *s;
	lastList = s->list;
}

static void submit( const uint32_t *p ) {
	uint32_t *o = (uint32_t *)pvr_dr_target( dr );
	if ( !p[0] && !p[1] ) {
		clipTo( o, (const jkClip_t *)( p + 2 ) );
	} else if ( !p[0] ) {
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
	}
	pvr_dr_commit( o );
}
void JKB_EndFrame( void ) {
	uint32_t *p;
	pvr_dr_finish();
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_PT_POLY );
	pvr_dr_init( &dr );
	for ( p = buffer; p < wait[0]; p += PACK ) { submit( p ); }
	pvr_dr_finish();
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_TR_POLY );
	pvr_dr_init( &dr );
	for ( p = bufferEnd - PACK; p >= wait[1]; p -= PACK ) { submit( p ); }
	pvr_dr_finish();
	pvr_list_finish();
	pvr_scene_finish();
	chipMost = chip > chipMost ? chip : chipMost;
	{	/* half full: coarser at once; finer again only slowly, so that it does not jump to and fro */
		const float want = coarseFor();
		jk_coarse = want > jk_coarse ? want : jk_coarse * 0.997f;
		jk_coarse = jk_coarse < 1.0f ? 1.0f : jk_coarse;
	}
	{
		const int now = JK_BLEND_KB * 1024 - (int)( (char *)wait[1] - (char *)wait[0] );
		waitMost = now > waitMost ? now : waitMost;
	}
	busy += timer_us_gettime64() - started;
	extern int jk_testing;
	if ( ++frames % 120 == 0 && jk_testing ) {
		printf( "[JK] picture %d: %d triangles (%d waiting), %d corners, %d dropped, %d ms, textures %d KB, %u KB video memory free, heap %d KB left\n", frames,
				triangles, blendTris, corners, dropped, (int)( busy / 120000 ), JKB_TextureMemory() / 1024, (unsigned)pvr_mem_available() / 1024, JK_HeapLeft() / 1024 );
		{
			static uint64_t was;
			uint64_t t = timer_us_gettime64();
			printf( "[JK] video chip: at most %d KB of %d KB for corners; %d KB of %d KB waited\n", chipMost / 1024, JK_VERTEX_KB, waitMost / 1024, JK_BLEND_KB );
			printf( "[JK] %d ms from picture to picture; %d animation pieces read in %d ms\n", (int)( ( t - was ) / 120000 ), jk_piecesRead, jk_piecesMs );
			was = t;
			jk_piecesRead = jk_piecesMs = 0;
		}
		busy = 0;
		dropped = 0;
	}
}
void JKB_Screenshot( const char *name ) { }

/* ---- see tr_local.h */
static void *slow[8];
void *JK_SlowAlloc( int slot, int size ) {
	if ( slow[slot] ) {
		pvr_mem_free( slow[slot] );
	}
	slow[slot] = pvr_mem_malloc( ( size + 31 ) & ~31 );
	printf( "[JK] %d KB of the video memory for other things: %s\n", size / 1024, slow[slot] ? "ok" : "none left" );
	return slow[slot];
}
void JK_SlowWrite( void *to, const void *from, int size ) {
	volatile uint32_t *t = (volatile uint32_t *)to;
	const uint8_t *f = (const uint8_t *)from;
	uint32_t v;
	for ( ; size > 0; size -= 4, f += 4 ) {
		memcpy( &v, f, 4 );
		*t++ = v;
	}
}
void JK_SlowRead( void *to, const void *from, int size ) {
	const volatile uint32_t *f = (const volatile uint32_t *)from;
	uint32_t *t = (uint32_t *)to;
	for ( ; size > 0; size -= 4 ) {
		*t++ = *f++;
	}
}
