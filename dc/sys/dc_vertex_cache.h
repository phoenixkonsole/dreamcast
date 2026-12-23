#pragma once
#include "dc_visibility.h"
#include <cstdint>
#include <cstring>

namespace dc {
// One direct-mapped SH-4 cache line per entry. UV projection and emissive
// overrides belong to the face, so never bake those into shared vertices.
struct VertexCache {
    struct Entry {
        visibility::Point world,view;
        float light;
        uint32_t key;
    };
    static_assert(sizeof(Entry)==32,"Vertex cache entry size");
    static constexpr unsigned capacity=64, stride=8192;
    alignas(32) Entry entries[capacity];
    uint32_t generation;

    // DCA2 has at most 7200 vertices. A new generation isolates each
    // room draw, including camera changes and recycled room allocations.
    void begin() {
        generation+=stride;
        if (!generation) {
            memset(entries,0,sizeof(entries));
            generation=stride;
        }
    }

    template<class Compute>
    const Entry &get(unsigned index,Compute compute) {
        Entry &entry=entries[index%capacity];
        uint32_t key=generation+index;
        if (entry.key!=key) {
            compute(entry);
            entry.key=key;
        }
        return entry;
    }
};
}
