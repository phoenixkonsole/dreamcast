/* Reading the textures that tools/convert.py makes */
#include <stddef.h>
#include "a_tex.h"

unsigned A_Order( unsigned x, unsigned y, unsigned w, unsigned h )
{
	unsigned side = w < h ? w : h, o = 0, i;
	for ( i = 0; 1u << i < side; i++ )
		o |= ( y >> i & 1 ) << 2 * i | ( x >> i & 1 ) << ( 2 * i + 1 );
	return o + ( x / side + y / side ) * side * side;
}
/* where the largest size starts, in texels or in the numbers of blocks */
static unsigned skip( unsigned side, int vq )
{
	unsigned n = vq ? 1 : 3, s;
	for ( s = 1; s < side; s *= 2 )
		n += vq ? ( s > 1 ? s * s / 4 : 0 ) : s * s;
	return n;
}
unsigned A_Texel( const arPacked_t *p, unsigned x, unsigned y )
{
	const uint16_t *d = (const uint16_t *)( p + 1 );
	if ( !p->tw )
		return d[y * p->w + x];
	if ( p->vq )
	{
		const uint8_t *n = (const uint8_t *)( d + 1024 ) + ( p->mips ? skip( p->tw, 1 ) : 0 );
		return d[n[A_Order( x / 2, y / 2, p->tw / 2, p->th / 2 )] * 4 + ( x & 1 ) * 2 + ( y & 1 )];
	}
	return d[A_Order( x, y, p->tw, p->th ) + ( p->mips ? skip( p->tw, 0 ) : 0 )];
}
void AR_Unpack( const arPacked_t *p, uint16_t *out )
{
	unsigned x, y, c;
	for ( y = 0; y < p->h; y++ )
		for ( x = 0; x < p->w; x++ )
		{
			c = A_Texel( p, x, y );
			if ( p->format == AR_1555 )
				c = c & 0x8000 ? ( c & 0x7fe0 ) << 1 | ( c & 31 ) : 0;
			*out++ = c;
		}
}
