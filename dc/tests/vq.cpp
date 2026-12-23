#include "../sys/dc_vq.h"
#include <cassert>
#include <vector>

static bool load(FILE *f,std::vector<uint8_t> &out) {
    vq::Layout l;
    if (!vq::readHeader(f,l)) return false;
    bool ok=vq::upload(f,l,[&](uint8_t *block,unsigned pos,unsigned count) {
        assert(!(uintptr_t(block)%32) && !(count%32) && count<=1024);
        assert(pos==out.size());
        out.insert(out.end(),block,block+count);
    });
    if (ok) {
        assert(out.size()==l.allocation);
        for (unsigned i=0;i<l.prefix;++i) assert(!out[i]);
        for (unsigned i=l.bytes;i<out.size();++i) assert(!out[i]);
    }
    return ok;
}

static bool check(unsigned entries,unsigned index,unsigned width=64,int truncate=0,
                  bool mip=false,unsigned type=0x4800009b) {
    FILE *f=tmpfile();
    assert(f);
    unsigned payload=8*entries+(mip ? 1366 : 1024);
    unsigned padded=(payload+31)&~31u;
    vq::Header h={{'D','c','T','x'},32+padded,0,0,uint8_t(entries-1),0,
                  uint16_t(width),64,type|(mip ? 0x80000000u : 0u),{}};
    fwrite(&h,sizeof(h),1,f);
    for (unsigned i=0;i<padded-truncate;++i) fputc(i<8*entries ? 1 : index,f);
    rewind(f);
    std::vector<uint8_t> out;
    bool ok=load(f,out);
    if (ok) {
        assert(out.size()==(mip ? 3424 : 3072));
        assert(out[(256-entries)*8]==1 && out[2048]==index);
        assert(out[2048+(mip ? 1365 : 1023)]==index);
    }
    fclose(f);
    return ok;
}
int main(int argc,char **argv) {
    assert(check(256,0));
    assert(check(44,212));
    assert(check(3,255));
    assert(check(57,199,64,0,true));
    assert(!check(57,198,64,0,true));
    assert(!check(44,211));
    assert(!check(44,212,32));
    assert(!check(3,255,64,1));
    assert(!check(3,255,64,-1));
    assert(!check(3,255,64,128,true));
    assert(!check(256,0,64,0,false,0x48000124));
    for (int i=1;i<argc;++i) {
        FILE *f=fopen(argv[i],"rb");
        std::vector<uint8_t> out;
        assert(f && load(f,out));
        printf("%s %zu bytes\n",argv[i],out.size());
        fclose(f);
    }
}
