#pragma once
#include <cstdio>
#include <cstring>
#include <cstdint>

namespace vq {
constexpr unsigned codebook=2048, bytes=codebook+64*64/4;
struct Header {
    char magic[4];
    uint32_t size;
    uint8_t version, extra, entriesMinusOne, palette;
    uint16_t width,height;
    uint32_t type, reserved[3];
};
static_assert(sizeof(Header)==32,"DcTx layout");

// KOS pvrtex stores small books at the high end of the hardware book.
// Restore the omitted prefix so the PVR can use the original indices.
inline bool read(FILE *file,uint8_t *out) {
    Header h;
    if (fread(&h,sizeof(h),1,file)!=1 || memcmp(h.magic,"DcTx",4) ||
        h.version || h.extra || h.palette || h.width!=64 || h.height!=64 ||
        h.type!=0x4800009bu) return false; // VQ RGB565, twiddled 64², no mipmaps
    unsigned first=255-h.entriesMinusOne;
    unsigned prefix=first*8, payload=bytes-prefix;
    unsigned padded=(payload+31)&~31u;
    if (h.size!=sizeof(h)+padded) return false;
    memset(out,0,prefix);
    if (fread(out+prefix,1,payload,file)!=payload) return false;
    for (unsigned i=codebook;i<bytes;++i) if (out[i]<first) return false;
    uint8_t pad[32];
    return fread(pad,1,padded-payload,file)==padded-payload &&
           fgetc(file)==EOF && !ferror(file);
}
}
