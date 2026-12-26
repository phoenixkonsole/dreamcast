/* Converted textures (tools/convert.py writes them). GPL-3.0-or-later. */
#ifndef RT_TEXTURE_H
#define RT_TEXTURE_H
#include <stdint.h>
/* magic, size in texels, size of the original picture, pixel format of the
 * PowerVR2 (0 ARGB1555, 1 RGB565, 2 ARGB4444), then a VQ code book (256 times 2x2 texels) if
 * vq, and the twiddled data. With vq 2, 3, 4 only the last 128, 64, 32 codes are in use and there. */
#define RT_CODES_AWAY( vq ) ( ( vq ) ? 256 - ( 512 >> ( vq ) ) : 0 )
typedef struct {
	char magic[4];              /* RTX1 */
	uint16_t w, h, ow, oh;
	uint8_t format, vq, alpha, pad;
} rtTexture_t;                  /* 16 bytes */
void RT_DecodeTexture( const rtTexture_t *t, uint32_t *argb );
unsigned RT_Twiddle( unsigned x, unsigned y, unsigned w, unsigned h );
#endif
