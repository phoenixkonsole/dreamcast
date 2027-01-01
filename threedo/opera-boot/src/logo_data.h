/* Changed 2027-01-01 for the Dreamcast port: the third-party 3DO logo that
 * was here is removed.  The table says "no spans" for every row, so nothing
 * is drawn.  Its sizes are those of the original, which keeps every address
 * of the ROM (see threedo/tools/plain_boot.py).
 * Sequential rows: span count then (x0, length, palette index) triplets.
 */
#pragma once

#include "opera-boot.h"

#define LOGO_W 31
#define LOGO_H 96
#define LOGO_NPAL 4
#define LOGO_BYTES 351

static const u16 logo_pal[LOGO_NPAL] = { 0 };

static const u8 logo_data[LOGO_BYTES] = { 0 };
