/*
 * The picture on the Dreamcast. Opaque triangles go straight to the tile
 * accelerator, those with holes and blended ones wait in main memory until
 * the opaque list is closed. The PowerVR2 does not sort: blended surfaces keep
 * the order of the engine. GPL-3.0-or-later.
 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "r_local.h"
#include "r_texture.h"
void RT_FrameLog( int frames );

#ifndef RT_BLEND_KB
#define RT_BLEND_KB 384
#endif
#define MAXTEX 1024

static struct { pvr_ptr_t mem; int size; uint16_t w, h; uint8_t format, vq, alpha, mips, used; } tex[MAXTEX];
static uint32_t *wait[2];           /* punch-through grows up, blended grows down */
static uint32_t *buffer, *bufferEnd;
static int frames, dropped, triangles, blendTris, corners;
static rtState_t last[3];       /* every list has its own */
static int begun[3];
static uint32_t clip;           /* the four borders as squares, 0: the whole screen */
static pvr_dr_state_t dr;
static uint64_t started, busy;

int RT_HeapUsed( void ) { return mallinfo().uordblks; }
void RTB_Init( void ) {
	static int ready;
	if ( !ready ) {
		pvr_init_params_t p = {
			{ PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_8 },
			960 * 1024, 0, 0, 1 /* no sorting */, 3, 0
		};
		vid_set_mode( DM_640x480, PM_RGB565 );
		pvr_init( &p );
		PVR_SET( PVR_PT_ALPHA_REF, 0x80 );      /* half is enough to be seen, as on the PC */
		pvr_set_bg_color( 0, 0, 0 );
		pvr_set_zclip( 1e-20f );        /* the sky is further away than the usual background */
		buffer = memalign( 32, RT_BLEND_KB * 1024 );
		bufferEnd = buffer + RT_BLEND_KB * 256 / 6 * 6;
		ready = 1;
		printf( "[Q2] video memory %u KB free\n", (unsigned)pvr_mem_available() / 1024 );
	}
}

/* Fog goes into the colours of the corners: light x (1 - f), and the colour of the fog x f is added
 * to the texture. The table of the hardware has one colour only and the lightmaps need white. */
#define FOGS 128
static uint8_t fogTable[FOGS];
static uint32_t fogColor[2][FOGS];
static void fogOne( float z, int mode, uint32_t *argb, uint32_t *oargb ) {
	float w = z;
	int i, k;
	uint32_t c = *argb;
	__asm__( "fsrra %0" : "+f"( w ) );
	i = (int)( w * w * ( 1 / 32.0f ) );
	i = i >= FOGS ? FOGS - 1 : i;
	k = 256 - fogTable[i];
	*argb = ( c & 0xff000000 ) | ( ( c & 0xff00ff ) * k >> 8 & 0xff00ff ) | ( ( c & 0xff00 ) * k >> 8 & 0xff00 );
	*oargb = fogColor[mode - 1][i];
}
void RTB_Fog( float density, float r, float g, float b ) {
	int i;
	for ( i = 0; i < FOGS; i++ ) {
		float d = i * 32 * density, f = 255 * ( 1 - expf( -d * d ) );
		fogTable[i] = f;
		fogColor[0][i] = (int)( f * r ) << 16 | (int)( f * g ) << 8 | (int)( f * b );
		fogColor[1][i] = (int)f * 0x10101;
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
		printf( "[Q2] video memory full: %d bytes, %u free\n", size, (unsigned)pvr_mem_available() );
	}
	return tex[t].mem != NULL;
}
int RTB_UploadPacked( int t, const void *data, int size ) {
	const rtTexture_t *h = data;
	int n = size - sizeof( *h );
	tex[t].w = h->w;
	tex[t].h = h->h;
	tex[t].format = h->format;
	tex[t].vq = h->vq;
	tex[t].alpha = h->alpha & 1;
	tex[t].mips = h->mips;
	if ( !reserve( t, ( n + 31 ) & ~31 ) ) {
		return 0;
	}
	pvr_txr_load( h + 1, tex[t].mem, n );
	return 1;
}
/* 16 bits at a time: the memory of the chip takes no single bytes */
void RTB_Rect( int t, int x, int y, int w, int h, const uint16_t *p ) {
	volatile uint16_t *o = (volatile uint16_t *)tex[t].mem;
	int i, j;
	if ( !o || tex[t].vq ) { return; }
	for ( j = 0; j < h; j++ ) {
		for ( i = 0; i < w; i++ ) { o[RT_Twiddle( x + i, y + j, tex[t].w, tex[t].h )] = *p++; }
	}
}
unsigned RTB_Texel( int t, int x, int y ) {
	const volatile uint16_t *o = (const volatile uint16_t *)tex[t].mem;
	if ( !o ) { return 0xffff; }
	if ( tex[t].vq ) {
		unsigned i = RT_Twiddle( x / 2, y / 2, tex[t].w / 2, tex[t].h / 2 ), two = o[1024 + i / 2];
		return o[( i & 1 ? two >> 8 : two & 255 ) * 4 + ( x & 1 ) * 2 + ( y & 1 )];
	}
	return o[RT_Twiddle( x, y, tex[t].w, tex[t].h )];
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
	tex[t].vq = tex[t].mips = 0;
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
						  tex[t].w, tex[t].h, tex[t].mem, s->nearest ? PVR_FILTER_NEAREST : PVR_FILTER_BILINEAR );
		c.txr.mipmap = tex[t].mips ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
		c.txr.env = PVR_TXRENV_MODULATEALPHA;
		c.txr.alpha = tex[t].alpha ? PVR_TXRALPHA_ENABLE : PVR_TXRALPHA_DISABLE;
		c.txr.uv_clamp = ( s->clampU ? PVR_UVCLAMP_U : 0 ) | ( s->clampV ? PVR_UVCLAMP_V : 0 );
	} else {
		pvr_poly_cxt_col( &c, lists[s->list] );
	}
	c.gen.alpha = s->list == RT_LIST_OPAQUE ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
	c.gen.clip_mode = PVR_USERCLIP_INSIDE;
	c.gen.culling = PVR_CULLING_NONE;       /* rt_gl.c has done it */
	c.gen.shading = PVR_SHADE_GOURAUD;
	c.gen.specular = s->fog ? PVR_SPECULAR_ENABLE : PVR_SPECULAR_DISABLE;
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
	int i = (unsigned)( s->texture * 7 + s->list * 61 + s->src * 11 + s->dst * 23 + s->depth * 3 + s->depthWrite + s->nearest * 5 + s->fog * 13 ) % HEADERS;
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

static void fill( pvr_vertex_t *o, const rtVertex_t *v, int end, int fog ) {
	o->flags = end ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
	o->x = v->x;
	o->y = v->y;
	o->z = v->z;
	o->u = v->u;
	o->v = v->v;
	o->argb = v->argb;
	o->oargb = 0;
	if ( fog ) { fogOne( v->z, fog, &o->argb, &o->oargb ); }
}

void RTB_BeginFrame( void ) {
	pvr_wait_ready();
	started = timer_us_gettime64();
	pvr_scene_begin();
	pvr_list_begin( PVR_LIST_OP_POLY );
	pvr_dr_init( &dr );
	wait[0] = buffer;
	wait[1] = bufferEnd;
	memset( begun, 0, sizeof( begun ) );
	clip = 0;
	triangles = blendTris = corners = 0;
}

#define LAST RT_LAST
/* The chip shows only the squares of 32 points inside of this. Every list needs the order. */
static void clipOrder( uint32_t *o, uint32_t c ) {
	o[0] = PVR_CMD_USERCLIP;
	o[1] = o[2] = o[3] = 0;
	o[4] = c & 255;
	o[5] = c >> 8 & 255;
	o[6] = c >> 16 & 255;
	o[7] = c >> 24;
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
	o[5] = s->fog;
}

/* The two waiting lists share one buffer. Blended triangles have to keep their
 * order, so they are written downwards as whole packets and sent from the top. */
void RTB_Clip( int x0, int y0, int x1, int y1 ) {
	uint32_t c = x0 >> 5 | y0 >> 5 << 8 | ( ( x1 >> 5 ) - 1 ) << 16 | (uint32_t)( ( y1 >> 5 ) - 1 ) << 24, *o;
	int i;
	if ( c == clip ) { return; }
	clip = c;
	memset( begun, 0, sizeof( begun ) );
	o = (uint32_t *)pvr_dr_target( dr );
	clipOrder( o, c );
	pvr_dr_commit( o );
	if ( wait[0] + 2 * PACK > wait[1] ) { return; }
	for ( i = 0; i < 2; i++ ) {
		if ( i ) { wait[1] -= PACK; }
		o = i ? wait[1] : wait[0];
		if ( !i ) { wait[0] += PACK; }
		o[0] = 0;
		o[1] = PVR_CMD_USERCLIP;
		o[2] = c;
	}
}
void RTB_Strips( const rtState_t *s, const rtVertex_t *v, const unsigned short *strip, int n ) {
	int i, fresh = !begun[s->list] || memcmp( s, &last[s->list], sizeof( *s ) );
	if ( n < 3 ) { return; }
	triangles += n - 2;
	if ( s->list == RT_LIST_OPAQUE ) {
		if ( fresh ) {
			pvr_poly_hdr_t *h = (pvr_poly_hdr_t *)pvr_dr_target( dr ), tmp;
			header( &tmp, s );
			*h = tmp;
			pvr_dr_commit( h );
		}
		corners += n;
		for ( i = 0; i < n; i++ ) {
			pvr_vertex_t *o = pvr_dr_target( dr );
			fill( o, &v[strip[i] & ~LAST], strip[i] & LAST, s->fog );
			pvr_dr_commit( o );
		}
	} else {
		int words = ( n + fresh ) * PACK;
		uint32_t *o;
		if ( wait[0] + words > wait[1] ) {
			dropped += n - 2;
			return;
		}
		blendTris += n - 2;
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
	last[s->list] = *s;
	begun[s->list] = 1;
}

static void submit( const uint32_t *p ) {
	static int fog;
	uint32_t *o = (uint32_t *)pvr_dr_target( dr );
	if ( !p[0] && p[1] == PVR_CMD_USERCLIP ) {
		clipOrder( o, p[2] );
	} else if ( !p[0] ) {
		o[0] = p[1];
		o[1] = p[2];
		o[2] = p[3];
		o[3] = p[4];
		o[4] = o[5] = o[6] = o[7] = 0;
		fog = p[5];
	} else {
		o[0] = p[0] >> 31 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		o[1] = p[1];
		o[2] = p[2];
		o[3] = p[0] & 0x7fffffff;
		o[4] = p[3];
		o[5] = p[4];
		if ( fog ) {
			uint32_t c = p[5], add;
			fogOne( ( (union { uint32_t i; float f; }){ o[3] } ).f, fog, &c, &add );
			o[6] = c;
			o[7] = add;
		} else {
			o[6] = p[5];
			o[7] = 0;
		}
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
	for ( p = buffer; p < wait[0]; p += PACK ) { submit( p ); }
	pvr_dr_finish();
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_TR_POLY );
	pvr_dr_init( &dr );
	for ( p = bufferEnd - PACK; p >= wait[1]; p -= PACK ) { submit( p ); }
	pvr_dr_finish();
	pvr_list_finish();
	pvr_scene_finish();
	busy += timer_us_gettime64() - started;
	{
		uint64_t t = timer_us_gettime64();
		int ms = lastPicture ? (int)( ( t - lastPicture ) / 1000 ) : 0;
		lastPicture = t;
		longest = ms > longest ? ms : longest;
		over += ms > 66;
		if ( ms > 150 ) { printf( "[Q2] picture %d took %d ms\n", frames + 1, ms ); }
	}
	if ( ++frames % 120 == 0 ) {
		printf( "[Q2] picture %d: %d triangles (%d waiting), %d corners, %d dropped, %d ms, textures %d KB, %u KB video memory free\n", frames,
				triangles, blendTris, corners, dropped, (int)( busy / 120000 ), RTB_TextureMemory() / 1024, (unsigned)pvr_mem_available() / 1024 );
		printf( "[Q2] %d ms the longest, %d over 66\n", longest, over );
		longest = over = 0;
		RT_FrameLog( 120 );
		busy = 0;
		dropped = 0;
	}
}
