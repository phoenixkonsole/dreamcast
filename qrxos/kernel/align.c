/* make disc ALIGN=1: reports accesses to addresses that do not fit their type, once for each place in the source.
 * The SH-4 stops there with an address error, Flycast just goes on. The disc needs Dreamcast.RamMod32MB=yes.
 * Not seen: assembler (what of KallistiOS is wrapped below) and translated code (tests/strict.c does that). */
#ifdef QRX_ALIGN
#include "kernel.h"
#include <stdint.h>
typedef struct { const char *file; uint32_t line, column; } Where;
typedef struct { uint16_t kind, info; char name[1]; } Type;
typedef struct { Where at; const Type *type; unsigned char log, kind; } Mismatch;
void __ubsan_handle_type_mismatch_v1(void *data, void *p)
{
    Mismatch *m = data;
    uint32_t col = m->at.column;
    if (col == ~0u) return;
    m->at.column = ~0u;
    qrx_log("[ALIGN] %s:%lu:%lu %s kind %u at %08lx, needs %u, from %p", m->at.file, (unsigned long)m->at.line, (unsigned long)col, m->type->name, m->kind,
            (unsigned long)(uintptr_t)p, 1u << m->log, __builtin_return_address(0));
}
void __ubsan_handle_type_mismatch_v1_abort(void *data, void *p) { __ubsan_handle_type_mismatch_v1(data, p); }
int align_selftest(void)                        /* its line proves that the check works */
{
    static char b[8] __attribute__((aligned(4)));
    int *volatile p = (int *)(void *)(b + 1);
    return *p;
}
static void check(const char *what, uintptr_t a, unsigned need, const void *from)
{
    static const void *seen[64];
    static int n;
    int i;
    if (!(a & (need - 1))) return;
    for (i = 0; i < n; i++) if (seen[i] == from) return;
    if (n < 64) seen[n++] = from;
    qrx_log("[ALIGN] %s: %08lx, needs %u, from %p", what, (unsigned long)a, need, from);
}
#define FROM __builtin_return_address(0)
#define A(x) ((uintptr_t)(x))
#define W(r, f, sig, args, checks) r __real_##f sig; r __wrap_##f sig; r __wrap_##f sig { checks; return __real_##f args; }
W(void, mat_load, (const void *m), (m), check("mat_load", A(m), 8, FROM))
W(void, mat_store, (void *m), (m), check("mat_store", A(m), 8, FROM))
W(void, mat_apply, (const void *m), (m), check("mat_apply", A(m), 8, FROM))
W(int, pvr_prim, (const void *d, size_t n), (d, n), check("pvr_prim data", A(d), 8, FROM); check("pvr_prim size", n, 32, FROM))
W(void, pvr_txr_load, (const void *s, void *d, uint32_t n), (s, d, n), check("pvr_txr_load from", A(s), 4, FROM); check("pvr_txr_load to", A(d), 32, FROM))
W(void *, sq_cpy, (void *d, const void *s, size_t n), (d, s, n), check("sq_cpy to", A(d), 32, FROM); check("sq_cpy from", A(s), 4, FROM))
W(void, sq_set16, (void *d, uint32_t c, size_t n), (d, c, n), check("sq_set16", A(d), 32, FROM))
W(void, sq_set32, (void *d, uint32_t c, size_t n), (d, c, n), check("sq_set32", A(d), 32, FROM))
W(void, spu_memload, (uintptr_t d, void *s, size_t n), (d, s, n), check("spu_memload to", d, 4, FROM); check("spu_memload from", A(s), 4, FROM))
W(void, spu_memload_sq, (uintptr_t d, void *s, size_t n), (d, s, n), check("spu_memload_sq to", d, 32, FROM); check("spu_memload_sq from", A(s), 4, FROM))
W(int, cdrom_read_sectors_ex, (void *d, uint32_t s, size_t n, bool dma), (d, s, n, dma), check("cdrom_read_sectors_ex", A(d), 32, FROM))
W(int, cdrom_stream_request, (void *d, size_t n, bool b), (d, n, b), check("cdrom_stream_request", A(d) | n, 32, FROM))
#else
typedef int align_nothing;
#endif
