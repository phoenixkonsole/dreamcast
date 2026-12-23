// Host test: c++ -std=c++11 dc/tests/paged_statements.cpp -o /tmp/pages && /tmp/pages
#include <cstring>
#include "../../engine/neo/game/script/PagedStatements.h"

struct Entry {
    static int live;
    int value;
    Entry() { ++live; }
    ~Entry() { --live; }
};
int Entry::live = 0;

static char store[1 << 20];
static int reads;
static bool Open(int bytes) { return bytes <= (int)sizeof(store); }
static void Write(int offset, const void *from, int bytes) { std::memcpy(store + offset, from, bytes); }
static void Read(void *to, int offset, int bytes) { std::memcpy(to, store + offset, bytes); ++reads; }
static const dcSwap_t swap = { Open, Write, Read };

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
    {
        PagedStatements<Entry, 81920> code;
        const auto &view = code;
        for (int i = 0; i < 5000; ++i) code.Alloc()->value = i;
        assert(code.SwapOut(&swap) && code.Swapped() == 9 * 512);
        assert(Entry::live == 512 && code.Resident() == 0);      // the open page
        for (int i = 0; i < 100; ++i) code.Alloc()->value = 5000 + i;
        for (int i = 0; i < 5100; ++i) assert(view[i].value == i);
        assert(reads == 9 && code.Resident() == 9);
        code.Trim(9);
        assert(code.Resident() == 9);
        code.Trim(4);           // all were used
        assert(code.Resident() == 9);
        assert(view[513].value == 513);
        code.Trim(4);
        assert(code.Resident() == 1 && view[514].value == 514 && reads == 9);
        code.SetNum(5000);      // restart keeps the base program
        assert(view[4999].value == 4999 && view[0].value == 0 && reads == 10);
        code.Clear();
        assert(Entry::live == 0 && code.Num() == 0);
        code.Alloc()->value = 3;
        assert(view[0].value == 3 && reads == 10);
    }
    assert(Entry::live == 0);
}
