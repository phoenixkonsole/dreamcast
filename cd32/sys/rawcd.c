/* A whole sector around its data: programs may look at the head. */
#include "cd32.h"
/* user: 2048 bytes, or 2336 of mode 2 (mode2 == 2). The codes for errors stay 0, the drive has none. */
void cd_make_raw(uint32_t lba, const uint8_t *user, int mode2, uint8_t *raw)
{
    uint32_t f = lba + 150, v[3] = { f / 4500, f / 75 % 60, f % 75 }; int i;
    raw[0] = 0; memset(raw + 1, 0xFF, 10); raw[11] = 0;
    for (i = 0; i < 3; i++) raw[12 + i] = (uint8_t)(v[i] / 10 << 4 | v[i] % 10);
    raw[15] = mode2 ? 2 : 1;
    if (mode2 == 2) { memcpy(raw + 16, user, 2336); return; }
    if (mode2) { memset(raw + 16, 0, 8); raw[18] = raw[22] = 8; memcpy(raw + 24, user, 2048); memset(raw + 2072, 0, 280); return; }
    memcpy(raw + 16, user, 2048); memset(raw + 2064, 0, 288);
}
