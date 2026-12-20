// Host test: c++ -std=c++11 dc/tests/paged_statements.cpp -o /tmp/pages && /tmp/pages
#include "../../engine/neo/game/script/PagedStatements.h"

struct Entry {
    static int live;
    int value;
    Entry() { ++live; }
    ~Entry() { --live; }
};
int Entry::live = 0;

int main() {
    {
        PagedStatements<Entry, 81920> code;
        const auto &view = code;
        assert(Entry::live == 0);
        Entry *first = code.Alloc();
        first->value = 42;
        for (int i = 1; i < code.Max(); ++i) code.Alloc()->value = i;
        assert(&view[0] == first && first->value == 42);
        assert(view[81919].value == 81919);
        assert(view.MemoryUsed() == 81920 * sizeof(Entry));
        code.SetNum(513);
        assert(Entry::live == 1024 && view[512].value == 512);
        code.SetNum(512);
        assert(Entry::live == 512 && view[511].value == 511);
        code.Alloc()->value = 7;
        assert(view[512].value == 7 && &view[0] == first);
        code.Clear();
        assert(Entry::live == 0 && code.Num() == 0);
        code.Alloc();
    }
    assert(Entry::live == 0);
}
