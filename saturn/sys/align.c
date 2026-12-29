/* make -C saturn NAME=-align ALIGN=1: reports every access to an address that does not fit its type, once per place
 * in the source. The SH-4 raises an address error there and the program stops; Flycast just goes on.
 * The compiler does not see the assembler and the code that the recompilers make. jit_slots() looks through the latter
 * for what the SH-4 refuses behind a jump and Flycast does not: another jump, and numbers read relative to the PC.
 * Tables between the code may look like it, so read what is found.
 * BSRF is left out: they never make it, and 0603 is half of many an address
 * The idea and the way to report are from the port of Serious Sam (sam/sys/sam_align.cpp). */
#ifdef ALIGN
#include <kos.h>
#include "saturn.h"
typedef struct { const char *file; u32 line, column; } Place;
typedef struct { Place at; struct { u16 kind, info; char name[1]; } *type; u8 log, kind; } Mismatch;
void __ubsan_handle_type_mismatch_v1(Mismatch *m, u32 address) {
	const u32 column = m->at.column; if (column == ~0u) return;
	m->at.column = ~0u;
	printf("[ALIGN] %s:%lu:%lu %s kind %u at %08lx, needs %u, from %p\n", m->at.file, m->at.line, column, m->type->name, m->kind, address, 1u << m->log, __builtin_return_address(0));
}
void __ubsan_handle_type_mismatch_v1_abort(Mismatch *m, u32 address) { __ubsan_handle_type_mismatch_v1(m, address); }
/* proof that the check works: one line of its own at the start */
static __attribute__((constructor)) void itself(void) { static char b[8] __attribute__((aligned(4))); int *volatile p = (int *)(b + 1); volatile int seen = *p; (void)seen; }

static void check(const char *what, u32 address, u32 need, const void *from) {
	static const void *seen[64]; static int n;
	if (!(address & (need - 1))) return;
	for (int i = 0; i < n; i++) if (seen[i] == from) return;
	if (n < 64) seen[n++] = from;
	printf("[ALIGN] %s: %08lx, needs %lu, from %p\n", what, address, need, from);
}
#define FROM __builtin_return_address(0)
void jit_slots(const char *who, const u16 *p, const u16 *end) {
	static int told; if (told > 60) return;
	for (; p + 1 < end; p++) {
		const u16 a = p[0], b = p[1]; if ((a & 0xF000) == 0xD000 && a >> 8 == b >> 8) continue;
		const int jump = a >> 13 == 5 || a >> 8 == 0x8D || a >> 8 == 0x8F || (a & 0xF0FF) == 0x402B || (a & 0xF0FF) == 0x400B || (a & 0xF0FF) == 0x0023 || a == 0x000B || a == 0x002B;
		const int not = b >> 13 == 5 || (b >> 8 & 0xF9) == 0x89 || (b & 0xF0FF) == 0x402B || (b & 0xF0FF) == 0x400B || (b & 0xF0FF) == 0x0023 || b == 0x000B || b == 0x002B
		                || b >> 12 == 0xD || b >> 12 == 9 || b >> 8 == 0xC7 || b >> 8 == 0xC3 || (b & 0xF0FF) == 0x400E || (b & 0xF0FF) == 0x4007;
		if (jump && not && told++ < 60) printf("[ALIGN] %s slot at %p: %04x %04x %04x %04x [%04x %04x] %04x %04x\n", who, p, p[-4], p[-3], p[-2], p[-1], a, b, p[2], p[3]);
	}
}
void *__real_sq_fast_cpy(void *, const void *, size_t);
void *__wrap_sq_fast_cpy(void *to, const void *from, size_t n) { check("sq_fast_cpy to", (u32)to, 32, FROM); check("sq_fast_cpy from", (u32)from, 8, FROM); return __real_sq_fast_cpy(to, from, n); }
void __real_spu_memload_sq(u32, void *, size_t);
void __wrap_spu_memload_sq(u32 to, void *from, size_t n) { check("spu_memload_sq to", to, 32, FROM); check("spu_memload_sq from", (u32)from, 4, FROM); check("spu_memload_sq size", n, 32, FROM); __real_spu_memload_sq(to, from, n); }
int __real_cdrom_read_sectors_ex(void *, u32, size_t, bool);
int __wrap_cdrom_read_sectors_ex(void *to, u32 sector, size_t n, bool dma) { check("cdrom_read_sectors_ex", (u32)to, dma ? 32 : 2, FROM); return __real_cdrom_read_sectors_ex(to, sector, n, dma); }
#endif
