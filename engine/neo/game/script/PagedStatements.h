#ifndef D3_PAGED_STATEMENTS_H
#define D3_PAGED_STATEMENTS_H

#include <cassert>
#include <cstddef>

// Memory outside of the heap for finished pages: sound memory on the
// Dreamcast (dc/sys/dc_swap.cpp). Offsets are bytes from its start.
struct dcSwap_t {
    bool (*Open)(int bytes);
    void (*Write)(int offset, const void *from, int bytes);
    void (*Read)(void *to, int offset, int bytes);
};

// Compiler fixups retain statement addresses while new instructions are emitted.
// Allocate independent pages so growing the program never moves a statement.
template<class T, int Limit, int PageSize = 512>
class PagedStatements {
    enum { NumPages = (Limit + PageSize - 1) / PageSize };
    // operator[] of a const list can fetch a page too
    mutable T *pages[NumPages] = {};
    mutable unsigned char used[NumPages] = {};
    mutable int resident = 0;       // of the swapped pages
    int count = 0;
    int swapped = 0;                // pages with a copy in the swap memory
    const dcSwap_t *swap = nullptr;

    T *Page(int page) const {
        used[page] = 1;
        if (!pages[page]) {
            pages[page] = new T[PageSize];
            swap->Read(pages[page], page * PageSize * (int)sizeof(T), PageSize * (int)sizeof(T));
            ++resident;
        }
        return pages[page];
    }

public:
    PagedStatements() = default;
    PagedStatements(const PagedStatements &) = delete;
    PagedStatements &operator=(const PagedStatements &) = delete;
    ~PagedStatements() { Clear(); }

    int Num() const { return count; }
    int Max() const { return Limit; }
    std::size_t MemoryUsed() const { return sizeof(T) * count; }

    T *Alloc() {
        assert(count < Limit);
        const int page = count / PageSize;
        if (count % PageSize == 0) {
            pages[page] = new T[PageSize];
        }
        return &pages[page][count++ % PageSize];
    }

    T &operator[](int index) {
        assert(index >= 0 && index < count);
        return Page(index / PageSize)[index % PageSize];
    }
    const T &operator[](int index) const {
        assert(index >= 0 && index < count);
        return Page(index / PageSize)[index % PageSize];
    }

    // The full pages so far do not change any more: from now on they are only
    // in the heap while they are in use.
    bool SwapOut(const dcSwap_t *to) {
        const int full = count / PageSize;
        if (swapped || !to || !full || !to->Open(full * PageSize * (int)sizeof(T))) {
            return false;
        }
        for (int i = 0; i < full; ++i) {
            to->Write(i * PageSize * (int)sizeof(T), pages[i], PageSize * (int)sizeof(T));
            delete[] pages[i];
            pages[i] = nullptr;
        }
        swap = to;
        swapped = full;
        resident = 0;
        return true;
    }
    int Swapped() const { return swapped * PageSize; }
    int Resident() const { return resident; }

    // Only while nobody holds a statement. Frees swapped pages nobody asked
    // for since the last call, if there are more than keep.
    void Trim(int keep) {
        if (resident <= keep) {
            return;
        }
        for (int i = 0; i < swapped; ++i) {
            if (pages[i] && !used[i]) {
                delete[] pages[i];
                pages[i] = nullptr;
                --resident;
            }
            used[i] = 0;
        }
    }

    // Restart discards map-specific instructions, retaining the base program.
    void SetNum(int keep) {
        assert(keep >= 0 && keep <= count);
        for (int i = (keep + PageSize - 1) / PageSize; i * PageSize < count; ++i) {
            delete[] pages[i];
            pages[i] = nullptr;
        }
        count = keep;
        if (count < swapped * PageSize) {
            // the base program goes too (Clear)
            assert(count == 0);
            swapped = resident = 0;
            swap = nullptr;
        }
    }
    void Clear() { SetNum(0); }
};
#endif
