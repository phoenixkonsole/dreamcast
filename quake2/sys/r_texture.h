/* Converted textures (tools/convert.py writes them). GPL-3.0-or-later. */
#ifndef RT_TEXTURE_H
#define RT_TEXTURE_H
#include <stdint.h>
/* magic, size in texels, size of the original picture, pixel format of the
 * PowerVR2 (0 ARGB1555, 1 RGB565, 2 ARGB4444), then a VQ code book of 2 KB (256 times 2x2
 * texels) if vq, and the twiddled data; with mips the smallest picture comes first */
typedef struct {
	char magic[4];              /* RTX1 */
	uint16_t w, h, ow, oh;
	uint8_t format, vq, alpha, mips;       /* alpha 2: the picture fills only ow x oh texels */
} rtTexture_t;                  /* 16 bytes */
void RT_DecodeTexture( const rtTexture_t *t, uint32_t *argb );
int RT_MipStart( int side, int vq );      /* bytes before the full size, without the code book */
unsigned RT_Twiddle( unsigned x, unsigned y, unsigned w, unsigned h );
#endif
