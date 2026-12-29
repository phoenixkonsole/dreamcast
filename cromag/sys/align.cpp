// make -C cromag ALIGN=1 (sam/sys/sam_align.cpp, the same check): reports every access to an address that
// does not fit its type, once per place in the source. The SH-4 raises an
// address error there and the game stops; Flycast just goes on.
// The program is much larger, so Flycast needs Dreamcast.RamMod32MB=yes.
#ifdef CM_ALIGN
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

struct Location {
    const char *file;
    uint32_t line, column;
};
struct TypeName {
    uint16_t kind, info;
    char name[1];
};
struct Mismatch {
    Location where;
    const TypeName *type;
    unsigned char logAlign, kind;
};

extern "C" void __ubsan_handle_type_mismatch_v1(void *data, void *address) {
    Mismatch *m = static_cast<Mismatch *>(data);
    if (m->where.column == ~0u) return;
    const unsigned column = m->where.column;
    m->where.column = ~0u;
    printf("[ALIGN] %s:%u:%u %s kind %u at %08x, needs %u, from %p\n", m->where.file, (unsigned)m->where.line, column,
           m->type->name, m->kind, (unsigned)(uintptr_t)address, 1u << m->logAlign, __builtin_return_address(0));
}

// proof that both checks are alive: two lines of their own at the start
extern "C" void mat_load(const void *m);
static struct SelfTest {
    SelfTest() {
        static char bytes[80] __attribute__((aligned(8)));
        int *volatile p = reinterpret_cast<int *>(bytes + 1);
        seen = *p;
        mat_load(bytes + 4);                            // through the linker, Flycast does not mind
    }
    volatile int seen;
} selfTest;

// The assembler of KallistiOS moves two numbers at once: 8 byte alignment.
// The linker sends its calls through these (--wrap, see the Makefile).
static void Check(const char *what, uintptr_t address, unsigned need, const void *from) {
    static uintptr_t seen[64];
    static int num;
    if (!(address & (need - 1))) return;
    for (int i = 0; i < num; ++i) {
        if (seen[i] == (uintptr_t)from) return;
    }
    if (num < 64) seen[num++] = (uintptr_t)from;
    printf("[ALIGN] %s: %08x, needs %u, from %p\n", what, (unsigned)address, need, from);
}
#define FROM __builtin_return_address(0)
#define A(x) ((uintptr_t)(x))
extern "C" {
void __real_mat_load(const void *m);
void __wrap_mat_load(const void *m) { Check("mat_load", A(m), 8, FROM); __real_mat_load(m); }
void __real_mat_store(void *m);
void __wrap_mat_store(void *m) { Check("mat_store", A(m), 8, FROM); __real_mat_store(m); }
void __real_mat_apply(const void *m);
void __wrap_mat_apply(const void *m) { Check("mat_apply", A(m), 8, FROM); __real_mat_apply(m); }
int __real_pvr_prim(const void *data, size_t size);
int __wrap_pvr_prim(const void *data, size_t size) {
    Check("pvr_prim data", A(data), 8, FROM);
    Check("pvr_prim size", size, 32, FROM);
    return __real_pvr_prim(data, size);
}
void __real_pvr_txr_load(const void *from, void *to, uint32_t size);
void __wrap_pvr_txr_load(const void *from, void *to, uint32_t size) {
    Check("pvr_txr_load from", A(from), 4, FROM);
    Check("pvr_txr_load to", A(to), 32, FROM);
    __real_pvr_txr_load(from, to, size);
}
void *__real_sq_cpy(void *to, const void *from, size_t n);
void *__wrap_sq_cpy(void *to, const void *from, size_t n) {
    Check("sq_cpy to", A(to), 32, FROM);
    Check("sq_cpy from", A(from), 4, FROM);
    return __real_sq_cpy(to, from, n);
}
void __real_spu_memload_sq(uintptr_t to, void *from, size_t n);
void __wrap_spu_memload_sq(uintptr_t to, void *from, size_t n) {
    Check("spu_memload_sq to", to, 32, FROM);
    Check("spu_memload_sq from", A(from), 4, FROM);
    __real_spu_memload_sq(to, from, n);
}
int __real_cdrom_stream_request(void *to, size_t n, bool block);
int __wrap_cdrom_stream_request(void *to, size_t n, bool block) {
    Check("cdrom_stream_request", A(to) | n, 32, FROM);
    return __real_cdrom_stream_request(to, n, block);
}
int __real_cdrom_read_sectors_ex(void *to, uint32_t sector, size_t n, bool dma);
int __wrap_cdrom_read_sectors_ex(void *to, uint32_t sector, size_t n, bool dma) {
    Check("cdrom_read_sectors_ex", A(to), 32, FROM);
    return __real_cdrom_read_sectors_ex(to, sector, n, dma);
}
void __real_sq_fast_cpy(void *to, const void *from, size_t n);
void *__wrap_sq_fast_cpy(void *to, const void *from, size_t n) {
    Check("sq_fast_cpy to", A(to), 32, FROM);
    Check("sq_fast_cpy from", A(from), 8, FROM);
    __real_sq_fast_cpy(to, from, n);
    return to;
}
/* the assembler of gl.c */
void dc_check_align(const char *what, const void *p, unsigned need, const void *from) { Check(what, A(p), need, from); }
}
#endif
