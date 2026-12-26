/* Converted textures (tools/convert.py writes them). GPL-2.0-or-later. */
#ifndef JK_TEXTURE_H
#define JK_TEXTURE_H
#include <stdint.h>
/* magic, size in texels, size of the original picture, pixel format of the
 * PowerVR2 (0 ARGB1555, 1 RGB565, 2 ARGB4444), then a VQ code book of 2 KB (256 times 2x2
 * texels) if vq, and the twiddled data */
typedef struct {
	char magic[4];              /* JKX1 */
	uint16_t w, h, ow, oh;
	uint8_t format, vq, alpha, pad;
} jkTexture_t;                  /* 16 bytes */
void JK_DecodeTexture( const jkTexture_t *t, uint32_t *argb );
unsigned JK_Twiddle( unsigned x, unsigned y, unsigned w, unsigned h );
#endif
