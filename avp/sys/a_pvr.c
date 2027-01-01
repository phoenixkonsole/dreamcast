/* The picture on the Dreamcast. Opaque triangles go straight to the tile accelerator, those with holes and
 * blended ones wait in main memory until the opaque list is closed. The PowerVR2 does not sort: blended
 * surfaces keep the order of the engine. (c) 2026 Pascal Papara, see ../LICENSE */
#include <kos.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "a_tex.h"
#include "a_sys.h"

#define MAXTEX 512
#define WAIT ( 256 * 1024 )     /* bytes, for punch-through and blended together */
static struct { pvr_ptr_t mem; int size; uint16_t w, h; uint8_t format, vq, mips, holes, used; } tex[MAXTEX];
static pvr_dr_state_t dr;
static int open_, frames, triangles, waiting, dropped, most, mostWaiting;
static uint32_t background, *buffer, *bufferEnd, *wait_[2];
static arState_t last[3];
static uint8_t begun[3];
static pvr_ptr_t screen;        /* the menu, 1024x512 */
static uint64_t started, busy, waited;

void AR_Init( void )
{
	static int ready;
	pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_8 }, 768 * 1024, 0, 0, 1 /* no sorting */, 3, 0 };
	if ( ready )
		return;
	ready = 1;
	vid_set_mode( DM_640x480, PM_RGB565 );
	pvr_init( &p );
	PVR_SET( PVR_PT_ALPHA_REF, 0x80 );
	pvr_set_zclip( 1e-20f );
	buffer = memalign( 32, WAIT );
	bufferEnd = buffer + WAIT / 32 * 8;
	printf( "[AVP] video memory %u KB\n", (unsigned)pvr_mem_available() / 1024 );
}

/* ---- textures; 0 is none */
static int newTexture( int size )
{
	int i;
	for ( i = 1; i < MAXTEX && tex[i].used; i++ ) { }
	if ( i == MAXTEX )
		return 0;
	if ( screen )       /* the level needs the room, the menu asks for it again */
	{
		pvr_wait_render_done();
		pvr_mem_free( screen );
		screen = NULL;
	}
	size = ( size + 31 ) & ~31;
	if ( !( tex[i].mem = pvr_mem_malloc( size ) ) )
	{
		printf( "[AVP] video memory full: %d bytes, %u left\n", size, (unsigned)pvr_mem_available() );
		return 0;
	}
	tex[i].size = size;
	tex[i].used = 1;
	return i;
}
static uint16_t texel( const uint8_t *c, int format )
{
	return format == AR_565 ? ( c[0] >> 3 ) << 11 | ( c[1] >> 2 ) << 5 | c[2] >> 3
		: ( c[3] >> 7 ) << 15 | ( c[0] >> 3 ) << 10 | ( c[1] >> 3 ) << 5 | c[2] >> 3;
}
int AR_NewTexture( int w, int h, const uint8_t *rgba )
{
	int i, holes = 0, t, k = 1, tw, th, x, y;
	uint16_t *o;
	for ( i = 0; i < w * h && !holes; i++ )
		holes = rgba[i * 4 + 3] < 128;
	while ( w * k < 8 || h * k < 8 )
		k *= 2;
	tw = w * k;
	th = h * k;
	if ( !( t = newTexture( tw * th * 2 ) ) )
		return 0;
	tex[t].w = tw;
	tex[t].h = th;
	tex[t].format = holes ? AR_1555 : AR_565;
	tex[t].vq = tex[t].mips = 0;
	tex[t].holes = holes;
	if ( ( o = memalign( 32, tw * th * 2 ) ) )
	{
		for ( y = 0; y < th; y++ )
			for ( x = 0; x < tw; x++ )
				o[A_Order( x, y, tw, th )] = texel( rgba + ( y / k * w + x / k ) * 4, tex[t].format );
		pvr_txr_load( o, tex[t].mem, tw * th * 2 );
		free( o );
	}
	return t;
}
int AR_NewPacked( const arPacked_t *p )
{
	int t = newTexture( p->size );
	if ( !t )
		return 0;
	tex[t].w = p->tw;
	tex[t].h = p->th;
	tex[t].format = p->format;
	tex[t].vq = p->vq;
	tex[t].mips = p->mips;
	tex[t].holes = p->holes;
	pvr_txr_load( p + 1, tex[t].mem, p->size );
	return t;
}
/* 16 bits at a time: this memory takes no single bytes */
void AR_UpdateTexture( int t, int x, int y, int w, int h, const uint8_t *rgba )
{
	volatile uint16_t *o = (volatile uint16_t *)tex[t].mem;
	int i, j;
	if ( !t || !o || tex[t].vq || tex[t].mips )
		return;
	for ( j = 0; j < h; j++ )
		for ( i = 0; i < w; i++, rgba += 4 )
			o[A_Order( x + i, y + j, tex[t].w, tex[t].h )] = texel( rgba, tex[t].format );
}
void AR_FreeTexture( int t )
{
	if ( !t || !tex[t].used )
		return;
	pvr_wait_render_done();
	pvr_mem_free( tex[t].mem );
	memset( &tex[t], 0, sizeof( tex[t] ) );
}
int AR_HasHoles( int t ) { return tex[t].holes; }

/* ---- the picture */
void AR_Background( uint32_t rgb ) { background = rgb; }
void AR_Begin( void )
{
	if ( open_ )
		return;
	open_ = 1;
	{
		uint64_t t = timer_us_gettime64();
		pvr_wait_ready();
		started = timer_us_gettime64();
		waited += started - t;
	}
	pvr_set_bg_color( ( background >> 16 & 255 ) / 255.0f, ( background >> 8 & 255 ) / 255.0f, ( background & 255 ) / 255.0f );
	pvr_scene_begin();
	pvr_list_begin( PVR_LIST_OP_POLY );
	pvr_dr_init( &dr );
	wait_[0] = buffer;
	wait_[1] = bufferEnd;
	memset( begun, 0, sizeof( begun ) );
	triangles = waiting = 0;
}
static void header( uint32_t *out, const arState_t *s )
{
	static const int lists[3] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY };
	pvr_poly_cxt_t c;
	pvr_poly_hdr_t h;
	int t = s->texture;
	if ( t > 0 && tex[t].mem )
	{
		pvr_poly_cxt_txr( &c, lists[s->list], ( tex[t].format == AR_565 ? PVR_TXRFMT_RGB565 : PVR_TXRFMT_ARGB1555 ) | PVR_TXRFMT_TWIDDLED | ( tex[t].vq ? PVR_TXRFMT_VQ_ENABLE : 0 ),
			tex[t].w, tex[t].h, tex[t].mem, s->nearest ? PVR_FILTER_NEAREST : PVR_FILTER_BILINEAR );
		c.txr.mipmap = tex[t].mips ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
		c.txr.env = PVR_TXRENV_MODULATEALPHA;
		c.txr.alpha = tex[t].holes ? PVR_TXRALPHA_ENABLE : PVR_TXRALPHA_DISABLE;
		c.gen.specular = PVR_SPECULAR_ENABLE;
	}
	else
		pvr_poly_cxt_col( &c, lists[s->list] );
	c.gen.alpha = s->list == AR_OPAQUE ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
	c.gen.culling = PVR_CULLING_NONE;
	c.gen.shading = PVR_SHADE_GOURAUD;
	c.gen.fog_type = PVR_FOG_DISABLE;
	if ( s->list != AR_OPAQUE )     /* the numbers are in the order of the chip */
	{
		c.blend.src = s->list == AR_PUNCH ? PVR_BLEND_SRCALPHA : s->src;
		c.blend.dst = s->list == AR_PUNCH ? PVR_BLEND_INVSRCALPHA : s->dst;
	}
	c.depth.comparison = s->always ? PVR_DEPTHCMP_ALWAYS : PVR_DEPTHCMP_GEQUAL;
	c.depth.write = s->write ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
	pvr_poly_compile( &h, &c );
	memcpy( out, &h, 16 );
	out[4] = out[5] = out[6] = out[7] = 0;
}
static inline void corner( uint32_t *o, const arVertex_t *v, uint32_t command )
{
	float *f = (float *)o;
	o[0] = command;
	f[1] = v->x;
	f[2] = v->y;
	f[3] = v->z;
	f[4] = v->u;
	f[5] = v->v;
	o[6] = v->argb;
	o[7] = v->oargb;
}
/* the corners of a polygon in the order of a strip: 0, 1, last, 2, last but one ... */
static inline int strip( const arTriangle_t *t, int *order )
{
	int i, a, b;
	if ( t->a != AR_POLYGON )
	{
		order[0] = t->a, order[1] = t->b, order[2] = t->c;
		return 3;
	}
	order[0] = t->b;
	for ( i = 1, a = t->b + 1, b = t->b + t->c - 1; a <= b; )
	{
		order[i++] = a++;
		if ( a <= b )
			order[i++] = b--;
	}
	return i;
}
#define CORNERS 32
void AR_Triangles( const arState_t *s, const arVertex_t *v, int corners, const arTriangle_t *t, int n )
{
	int list = s->list, fresh = !begun[list] || memcmp( s, &last[list], sizeof( *s ) ), i, k, order[CORNERS];
	uint32_t *o, h[8];
	if ( !open_ || n < 1 )
		return;
	if ( fresh )
	{
		header( h, s );
		last[list] = *s;
		begun[list] = 1;
	}
	if ( list == AR_OPAQUE )
	{
		if ( fresh )
		{
			o = (uint32_t *)pvr_dr_target( dr );
			for ( i = 0; i < 8; i++ )
				o[i] = h[i];
			pvr_dr_commit( o );
		}
		for ( ; n > 0; n--, t++ )
		{
			k = strip( t, order );
			triangles += k - 2;
			for ( i = 0; i < k; i++ )
			{
				o = (uint32_t *)pvr_dr_target( dr );
				corner( o, &v[order[i]], i == k - 1 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX );
				pvr_dr_commit( o );
			}
		}
		return;
	}
	/* whole orders of 32 bytes: holes from below, blended from above and read backwards */
	{
		int step = list == AR_PUNCH ? 8 : -8;
		o = list == AR_PUNCH ? wait_[0] : wait_[1] - 8;
		if ( wait_[1] - wait_[0] < ( CORNERS + 1 ) * 8 )
		{
			dropped += n;
			begun[list] = 0;
			return;
		}
		if ( fresh )
		{
			memcpy( o, h, 32 );
			o += step;
		}
		for ( ; n > 0; n--, t++ )
		{
			if ( ( list == AR_PUNCH ? wait_[1] - o : o + 8 - wait_[0] ) < CORNERS * 8 )
			{
				dropped += n;
				break;
			}
			k = strip( t, order );
			triangles += k - 2;
			waiting += k - 2;
			for ( i = 0; i < k; i++, o += step )
				corner( o, &v[order[i]], i == k - 1 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX );
		}
		if ( list == AR_PUNCH )
			wait_[0] = o;
		else
			wait_[1] = o + 8;
	}
}
static void sendAll( const uint32_t *p, int step, int n )
{
	uint32_t *o;
	int i;
	pvr_dr_init( &dr );
	for ( ; n > 0; n--, p += step )
	{
		__builtin_prefetch( p + step * 2 );
		o = (uint32_t *)pvr_dr_target( dr );
		for ( i = 0; i < 8; i++ )
			o[i] = p[i];
		pvr_dr_commit( o );
	}
	pvr_dr_finish();
	pvr_list_finish();
}
void AR_End( void )
{
	if ( !open_ )
		return;
	open_ = 0;
	pvr_dr_finish();
	pvr_list_finish();
	pvr_list_begin( PVR_LIST_PT_POLY );
	sendAll( buffer, 8, ( wait_[0] - buffer ) / 8 );
	pvr_list_begin( PVR_LIST_TR_POLY );
	sendAll( bufferEnd - 8, -8, ( bufferEnd - wait_[1] ) / 8 );
	pvr_scene_finish();
	busy += timer_us_gettime64() - started;
	most = triangles > most ? triangles : most;
	mostWaiting = waiting > mostWaiting ? waiting : mostWaiting;
	if ( ++frames % 100 == 0 )
	{
		printf( "[AVP] triangles %d, at most %d, waiting %d, dropped %d; %d ms from begin to end, %d ms waited for the chip\n", triangles, most, mostWaiting, dropped,
			(int)( busy / 100000 ), (int)( waited / 100000 ) );
		busy = waited = 0;
		dropped = most = mostWaiting = 0;
	}
}

/* ---- the menu: one large rectangle */
void AR_ShowSurface( const uint16_t *p )
{
	arState_t s;
	pvr_poly_cxt_t c;
	pvr_poly_hdr_t h;
	uint32_t *o;
	int i, y;
	static const float at[4][4] = { { 0, 480, 0, 480 / 512.0f }, { 0, 0, 0, 0 }, { 640, 480, 640 / 1024.0f, 480 / 512.0f }, { 640, 0, 640 / 1024.0f, 0 } };
	(void)s;
	if ( !screen && !( screen = pvr_mem_malloc( 1024 * 512 * 2 ) ) )
		return;
	pvr_wait_render_done();
	for ( y = 0; y < 480; y++ )
		pvr_txr_load( p + y * 640, (char *)screen + y * 2048, 1280 );
	AR_Begin();
	pvr_poly_cxt_txr( &c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 1024, 512, screen, PVR_FILTER_NEAREST );
	c.gen.culling = PVR_CULLING_NONE;
	pvr_poly_compile( &h, &c );
	o = (uint32_t *)pvr_dr_target( dr );
	for ( i = 0; i < 8; i++ )
		o[i] = ( (uint32_t *)&h )[i];
	pvr_dr_commit( o );
	for ( i = 0; i < 4; i++ )
	{
		arVertex_t v = { at[i][0], at[i][1], 1, at[i][2], at[i][3], 0xffffffff, 0 };
		o = (uint32_t *)pvr_dr_target( dr );
		corner( o, &v, i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX );
		pvr_dr_commit( o );
	}
	AR_End();
}
