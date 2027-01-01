/* Memory: addresses, accesses of every kind, the way to the devices. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "gc.h"
#include "gx.h"
u8 *ram, lcache[16384 + 8] __attribute__((aligned(4)));

static u32 get(const u8 *m, u32 a, int size) {
	if (size == 1) return m[a ^ 3];
	if (size == 2) return a & 1 ? (u32)m[a ^ 3] << 8 | m[(a + 1) ^ 3] : *(const u16 *)(m + (a ^ 2));
	if (!(a & 3)) return *(const u32 *)(m + a);
	int s = (a & 3) * 8; const u32 *w = (const u32 *)(m + (a & ~3u)); return w[0] << s | w[1] >> (32 - s);
}
static void put(u8 *m, u32 a, u32 v, int size) {
	if (size == 1) m[a ^ 3] = v; else if (size == 2 && !(a & 1)) *(u16 *)(m + (a ^ 2)) = v; else if (size == 4 && !(a & 3)) *(u32 *)(m + a) = v;
	else for (int i = 0; i < size; i++) m[(a + i) ^ 3] = v >> ((size - 1 - i) * 8);
}
u32 mem_read(u32 a, int size) {
	u32 p = PHYS(a);
	if (p <= RAM_SIZE - size && a >> 28 != 0xE) return get(ram, p, size);
	if (a >> 28 == 0xE) return get(lcache, a & 0x3FFC, size > 2 ? 4 : size) * (a & 3 ? 0 : 1) + (a & 3 ? get(lcache, a & 0x3FFF, size) : 0);
	if (p >> 16 == 0x0C00) return io_read(p & 0xFFFF, size);
	return 0;
}
void mem_write(u32 a, u32 v, int size) {
	u32 p = PHYS(a);
	if (a >> 28 == 0xE) { put(lcache, a & 0x3FFF, v, size); return; }
	if (p <= RAM_SIZE - size) { put(ram, p, v, size); return; }
	if (p >> 12 == 0x0C008) { mem_fifo(v, size); return; }
	if (p >> 16 == 0x0C00) io_write(p & 0xFFFF, v, size);
}
void mem_in(u32 to, const void *from, u32 n) {
	const u8 *s = from; to = PHYS(to); if (to >= RAM_SIZE) return; if (n > RAM_SIZE - to) n = RAM_SIZE - to;
	gx_flushed(to, n); cpu_forget(to, n);
	while (n && to & 3) { RAM8(to) = *s++; to++; n--; }
	if (!((uintptr_t)s & 3)) for (; n >= 4; n -= 4, to += 4, s += 4) RAM32(to) = __builtin_bswap32(*(const u32 *)s);
	while (n--) { RAM8(to) = *s++; to++; }
}
void mem_out(void *to, u32 from, u32 n) { u8 *d = to; from = PHYS(from); while (n-- && from < RAM_SIZE) { *d++ = RAM8(from); from++; } }
void mem_fill(u32 to, u32 n) { if (to < RAM_SIZE && ram_there(to)) memset(ram + to, 0, n); }

/* ---- what the program sends to the graphics chip. Usually it is worked off at once; while the program makes a list for later it goes to memory */
extern int cp_linked; static u32 gather[8], gathered;
void mem_fifo(u32 v, int size) {
	if (cp_linked) {
		put((u8 *)fifo, fifo_n, v, size); fifo_n += size; if (fifo_n >= FIFO_SIZE) gx_run();
		return;
	}
	for (int i = size - 1; i >= 0; i--) {
		((u8 *)gather)[gathered++ ^ 3] = v >> (i * 8);
		if (gathered == 32) {
			u32 p = PHYS(pi.fifo_at) & ~31u; if (p < RAM_SIZE) memcpy(ram + p, gather, 32);
			gathered = 0; pi.fifo_at = p + 32; if (p == (PHYS(pi.fifo_end) & ~31u)) pi.fifo_at = pi.fifo_base;
		}
	}
}
void mem_fifo_reset(void) { gathered = 0; }
