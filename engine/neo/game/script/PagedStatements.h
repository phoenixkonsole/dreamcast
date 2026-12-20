#ifndef D3_PAGED_STATEMENTS_H
#define D3_PAGED_STATEMENTS_H

#include <cassert>
#include <cstddef>

// Compiler fixups retain statement addresses while new instructions are emitted.
// Allocate independent pages so growing the program never moves a statement.
template<class T, int Limit, int PageSize = 512>
class PagedStatements {
    T *pages[(Limit + PageSize - 1) / PageSize] = {};
    int count = 0;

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
        return pages[index / PageSize][index % PageSize];
    }
    const T &operator[](int index) const {
        assert(index >= 0 && index < count);
        return pages[index / PageSize][index % PageSize];
    }

    // Restart discards map-specific instructions, retaining the base program.
    void SetNum(int keep) {
        assert(keep >= 0 && keep <= count);
        for (int i = (keep + PageSize - 1) / PageSize; i * PageSize < count; ++i) {
            delete[] pages[i];
            pages[i] = nullptr;
        }
        count = keep;
    }
    void Clear() { SetNum(0); }
};
#endif
