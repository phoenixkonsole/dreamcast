#include "../sys/dc_vq.h"
#include <cassert>

static bool check(unsigned entries,unsigned index,unsigned width=64,int truncate=0) {
    FILE *f=tmpfile();
    assert(f);
    unsigned payload=8*entries+1024;
    unsigned padded=(payload+31)&~31u;
    vq::Header h={{'D','c','T','x'},32+padded,0,0,uint8_t(entries-1),0,
                  uint16_t(width),64,0x4800009b,{}};
    fwrite(&h,sizeof(h),1,f);
    for (unsigned i=0;i<padded-truncate;++i) fputc(i<8*entries ? 1 : index,f);
    rewind(f);
    uint8_t out[vq::bytes];
    bool ok=vq::read(f,out);
    if (ok) {
        assert(out[(256-entries)*8]==1 && out[2048]==index);
        if (entries<256) assert(out[0]==0);
    }
    fclose(f);
    return ok;
}
int main() {
    assert(check(256,0));
    assert(check(44,212));
    assert(check(3,255));
    assert(!check(44,211));
    assert(!check(44,212,32));
    assert(!check(3,255,64,1));
}
