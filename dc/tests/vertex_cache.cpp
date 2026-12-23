#include "../sys/dc_vertex_cache.h"
#include <cassert>

int main() {
    dc::VertexCache cache{};
    unsigned calls=0;
    auto compute=[&](dc::VertexCache::Entry &entry) {
        ++calls;
        entry.world={float(calls),0,1};
        entry.view={-1,2,float(calls)};
        entry.light=float(calls)/8;
    };
    cache.begin();
    assert(cache.get(0,compute).world.x==1);
    assert(cache.get(0,compute).light==0.125f);
    assert(cache.get(1,compute).view.z==2);
    assert(cache.get(dc::VertexCache::capacity,compute).view.z==3);
    assert(cache.get(0,compute).view.z==4);
    assert(cache.get(1,compute).view.z==2);
    assert(cache.get(7199,compute).view.z==5);
    cache.begin();
    assert(cache.get(0,compute).view.z==6);
    // Generation one is still present in slot one. A wrapped generation
    // must not reuse it, even for the same index.
    cache.generation=0u-dc::VertexCache::stride;
    cache.begin();
    assert(cache.get(1,compute).view.z==7);
    assert(calls==7);
}
