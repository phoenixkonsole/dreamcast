#include "r_texture.h"
/* order of the texels in PowerVR2 memory, also for rectangles */
unsigned RT_Twiddle( unsigned x, unsigned y, unsigned w, unsigned h ) {
	unsigned r = 0, bit = 0, m = w < h ? w : h, i;
	for ( i = 1; i < m; i <<= 1 ) {
		if ( y & i ) { r |= 1u << bit; }
		bit++;
		if ( x & i ) { r |= 1u << bit; }
		bit++;
	}
	return r | ( ( w > h ? x : y ) & ~( m - 1 ) ) * m;
}
/* the layout of the PowerVR2: three texels of nothing (one byte with VQ), 1x1, 2x2, 4x4 ... */
int RT_MipStart( int side, int vq ) {
	int n = vq ? 1 : 6, s;
	for ( s = vq ? 2 : 1; s < side; s *= 2 ) { n += vq ? s * s / 4 : s * s * 2; }
	return n;
}
static uint32_t wide( unsigned p, int format ) {
	unsigned a = 255, r, g, b;
	if ( format == 1 ) { r = p >> 8 & 0xf8; g = p >> 3 & 0xfc; b = p << 3 & 0xf8; r |= r >> 5; g |= g >> 6; b |= b >> 5; }
	else if ( format == 0 ) { a = p & 0x8000 ? 255 : 0; r = p >> 7 & 0xf8; g = p >> 2 & 0xf8; b = p << 3 & 0xf8; r |= r >> 5; g |= g >> 5; b |= b >> 5; }
	else { a = ( p >> 12 ) * 17; r = ( p >> 8 & 15 ) * 17; g = ( p >> 4 & 15 ) * 17; b = ( p & 15 ) * 17; }
	return a << 24 | r << 16 | g << 8 | b;
}
void RT_DecodeTexture( const rtTexture_t *t, uint32_t *o ) {
	const uint16_t *d = (const uint16_t *)( t + 1 );
	int skip = t->mips ? RT_MipStart( t->w, t->vq ) : 0;
	unsigned x, y;
	for ( y = 0; y < t->h; y++ ) {
		for ( x = 0; x < t->w; x++ ) {
			unsigned p;
			if ( t->vq ) {
				const uint8_t *i = (const uint8_t *)( d + 1024 ) + skip;
				p = d[i[RT_Twiddle( x / 2, y / 2, t->w / 2, t->h / 2 )] * 4 + RT_Twiddle( x & 1, y & 1, 2, 2 )];
			} else {
				p = d[skip / 2 + RT_Twiddle( x, y, t->w, t->h )];
			}
			*o++ = wide( p, t->format );
		}
	}
}
