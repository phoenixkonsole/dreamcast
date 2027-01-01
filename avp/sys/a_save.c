/* The profile of the player on the memory card. The game writes files; they are kept in memory and go to
 * the card a moment later, without their many zeros. (c) 2026 Pascal Papara, see ../LICENSE */
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "a_save.h"
#include "a_sys.h"

#if MARINE_DEMO
#define NAME "AVP_MARINE"
#elif PREDATOR_DEMO
#define NAME "AVP_PREDATOR"
#else
#define NAME "AVP_ALIEN"
#endif
#define RAM "/ram/profile"
static int waiting;
static unsigned known;     /* sum of what is on the card, or of the settings the game starts with */

/* number of zeros, number of others, these; 16 bits each */
static int pack( const uint8_t *in, int n, uint8_t *out )
{
	int i = 0, o = 0;
	while ( i < n )
	{
		int z = i, k;
		while ( i < n && !in[i] && i - z < 65535 ) i++;
		z = i - z;
		for ( k = i; k < n && k - i < 65535 && !( k + 4 < n && !in[k] && !in[k + 1] && !in[k + 2] && !in[k + 3] ); k++ ) { }
		k -= i;
		out[o++] = z; out[o++] = z >> 8; out[o++] = k; out[o++] = k >> 8;
		memcpy( out + o, in + i, k );
		o += k;
		i += k;
	}
	return o;
}
static int unpack( const uint8_t *in, int n, uint8_t *out, int size )
{
	int i = 0, o = 0;
	while ( i + 4 <= n )
	{
		int z = in[i] | in[i + 1] << 8, k = in[i + 2] | in[i + 3] << 8;
		i += 4;
		if ( o + z + k > size || i + k > n )
			return 0;
		memset( out + o, 0, z );
		memcpy( out + o + z, in + i, k );
		i += k;
		o += z + k;
	}
	return o;
}
/* the name and the time at the start do not count */
static unsigned sum( const uint8_t *p, int n )
{
	unsigned s = 1;
	int i;
	for ( i = 64; i < n; i++ )
		s = s * 31 + p[i];
	return s | 1;
}
static maple_device_t *card( int i ) { return maple_enum_type( i, MAPLE_FUNC_MEMCARD ); }

static int fromCard( maple_device_t *d )
{
	void *file = NULL;
	vmu_pkg_t p;
	uint8_t *data;
	FILE *f;
	int size, n = 0;
	if ( vmufs_read( d, NAME, &file, &size ) < 0 || !file )
		return 0;
	if ( !vmu_pkg_parse( file, size, &p ) && p.data_len > 4 && ( n = *(const int *)p.data ) > 0 && n < 65536 && ( data = malloc( n ) ) )
	{
		if ( unpack( (const uint8_t *)p.data + 4, p.data_len - 4, data, n ) == n && ( f = fopen( RAM, "wb" ) ) )
		{
			fwrite( data, 1, n, f );
			known = sum( data, n );
			fclose( f );
			printf( "[AVP] profile from the memory card: %d bytes\n", n );
		}
		else
			n = 0;
		free( data );
	}
	else
		n = 0;
	free( file );
	return n;
}
void A_SaveInit( void )
{
	int i;
	for ( i = 0; card( i ); i++ )
		if ( fromCard( card( i ) ) )
			break;
}
static void *toCard( void *a )
{
	static uint8_t icon[512];
	vmu_pkg_t p;
	FILE *f = fopen( RAM, "rb" );
	uint8_t *raw, *small, *file = NULL;
	int n, size, i, x, y;
	unsigned now;
	maple_device_t *d;
	if ( !f )
		return NULL;
	fseek( f, 0, SEEK_END );
	n = ftell( f );
	rewind( f );
	raw = malloc( n );
	small = malloc( n + n / 4 + 16 );
	if ( raw && small && fread( raw, 1, n, f ) == (size_t)n && ( now = sum( raw, n ) ) != known && ( known || !( known = now ) ) )
	{
		known = now;
		/* three dots, the aim of the hunter */
		for ( y = 0; y < 32; y++ )
			for ( x = 0; x < 32; x++ )
			{
				static const int at[3][2] = { { 16, 9 }, { 9, 21 }, { 23, 21 } };
				int c = 1;
				for ( i = 0; i < 3; i++ )
					if ( ( x - at[i][0] ) * ( x - at[i][0] ) + ( y - at[i][1] ) * ( y - at[i][1] ) < 17 )
						c = 2;
				icon[( y * 32 + x ) / 2] = x & 1 ? ( icon[( y * 32 + x ) / 2] & 0xf0 ) | c : c << 4;
			}
		memset( &p, 0, sizeof( p ) );
		strcpy( p.desc_short, "AvP Demo" );
		strcpy( p.desc_long, "Aliens versus Predator demo" );
		strcpy( p.app_id, "AVPDEMO" );
		p.icon_cnt = 1;
		p.icon_pal[1] = 0xf010;
		p.icon_pal[2] = 0xff22;
		p.icon_data = icon;
		*(int *)small = n;
		p.data = small;
		p.data_len = 4 + pack( raw, n, small + 4 );
		if ( !vmu_pkg_build( &p, &file, &size ) )
		{
			for ( i = 0; ( d = card( i ) ); i++ )
				if ( !vmufs_write( d, NAME, file, size, VMUFS_OVERWRITE ) )
				{
					printf( "[AVP] profile on the memory card: %d bytes of %d\n", size, n );
					break;
				}
			free( file );
		}
	}
	free( raw );
	free( small );
	fclose( f );
	return NULL;
}
void A_SaveFrame( void )
{
	if ( waiting && !--waiting )
		thd_create( 1, toCard, NULL );      /* it takes seconds */
}
/* only the profile; key tables and logs are not needed */
FILE *A_SaveOpen( const char *name, int write )
{
	const char *e = strrchr( name, '.' );
	if ( !e || strcasecmp( e, ".prf" ) )
		return NULL;
	if ( write )
	{
		waiting = 10;
	}
	return fopen( RAM, write ? "wb" : "rb" );
}
