#pragma once
#include <cstdio>
#include <cstring>
#include <cstdint>

namespace vq {
constexpr unsigned codebook=2048;
struct Header {
    char magic[4];
    uint32_t size;
    uint8_t version, extra, entriesMinusOne, palette;
    uint16_t width,height;
    uint32_t type, reserved[3];
};
static_assert(sizeof(Header)==32,"DcTx layout");

struct Layout {
    unsigned side, prefix, bytes, allocation, padding;
    bool mipmaps;
};

inline unsigned aligned(unsigned n) { return (n+31)&~31u; }

inline bool readHeader(FILE *file,Layout &l) {
    Header h;
    if (fread(&h,sizeof(h),1,file)!=1 || memcmp(h.magic,"DcTx",4) ||
        h.version || h.extra || h.palette || h.width!=h.height) return false;
    unsigned n=h.width;
    if (n<64 || n>512 || (n&(n-1))) return false;
    unsigned exponent=0;
    for (unsigned s=n;s>8;s>>=1) ++exponent;
    // DcTx encodes stride in units of 32 and two log2(size)-3 fields.
    unsigned type=0x48000000u | ((n/32)<<6) | (exponent<<3) | exponent;
    if ((h.type&0x7fffffffu)!=type) return false;
    bool mipmaps=(h.type>>31)!=0;
    // One byte per 2x2 block, plus one index for the 1x1 level.
    unsigned bytes=codebook+(mipmaps ? n*n/3+1 : n*n/4);
    unsigned prefix=(255-h.entriesMinusOne)*8;
    unsigned payload=bytes-prefix;
    if (h.size!=sizeof(h)+aligned(payload)) return false;
    l={n,prefix,bytes,aligned(bytes),aligned(payload)-payload,mipmaps};
    return true;
}

// The destination must remain private until the entire stream validates.
template<class Write>
bool step(FILE *file,const Layout &l,unsigned &pos,Write write) {
    alignas(32) uint8_t block[1024];
    if (pos<l.allocation) {
        unsigned count=l.allocation-pos;
        if (count>sizeof(block)) count=sizeof(block);
        unsigned end=pos+count<l.bytes ? pos+count : l.bytes;
        // Small books occupy the high end of the PVR codebook.
        unsigned start=pos<l.prefix ? l.prefix : pos;
        if (start>end) start=end;
        memset(block,0,start-pos);
        if (fread(block+(start-pos),1,end-start,file)!=end-start) return false;
        if (pos>=codebook && l.prefix)
            for (unsigned i=0;i<end-pos;++i) if (block[i]<l.prefix/8) return false;
        memset(block+(end-pos),0,count-(end-pos));
        write(block,pos,count);
        pos+=count;
        if (pos<l.allocation) return true;
    }
    return fread(block,1,l.padding,file)==l.padding && fgetc(file)==EOF && !ferror(file);
}

template<class Write>
bool upload(FILE *file,const Layout &l,Write write) {
    unsigned pos=0;
    while (pos<l.allocation) if (!step(file,l,pos,write)) return false;
    return true;
}
}
