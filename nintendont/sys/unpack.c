/* Unpacking, done natively. About one in ten games has its data packed with the same tool, and waits for its unpacker most of the time
 * when something is loaded. Its inner loop (one copy of what was there, then some bytes as they are) is recognised by all of its
 * instructions. Everything it needs is in registers and in three tables it has made itself on the stack:
 *   s2 tables, 128 bytes each: 16 times mask and code, then from 64 on length, how many more bits + 1, and their mask
 *   s3 packed, s4 unpacked, t6 the next bits, t7 how many of the upper half are left, t4 how often it goes round after this time
 * It can stop after each round, so events come as always; the last round is left to the program itself. */
#include "n64.h"

enum { T4 = 12, T6 = 14, T7 = 15, S2 = 18, S3, S4 };
static u32 in, bits, count, steps, bad;

int unpack_known(u32 (*code)(u32), u32 pc) {        /* is the loop at pc? All but where the functions it calls are */
	if (code(pc) != 0x22500080) return 0;
	const int first = code(pc + 4) == 0x23BDFFF8; u32 h = 2166136261u;
	for (int i = 0; i < (first ? 238 : 115); i++) { u32 op = code(pc + i * 4); if (op >> 27 == 1) op &= 0xFC000000; h = (h ^ op) * 16777619u; }
	return h == (first ? 0x422BE861u : 0x960C4627u);
}
static inline void take(u32 n) {
	count -= n;
	if ((s32)count < 0) {                           /* 16 more */
		count += n; bits >>= count & 31; bits |= (u32)RAM8(in + 3) << 24 | (u32)RAM8(in + 2) << 16; in += 2;
		n -= count; count = 16 - n; steps += 20;
	}
	bits >>= n & 31;
}
static inline u32 number(u32 tab) {
	const u32 *p = &RAM32(tab), *const end = p + 16; u32 w;
	do { if (p == end) { bad = 1; return 0; } w = *p++; } while (((bits ^ w) & 0xFFFF & (w >> 16)) || (w & ~(w >> 16) & 0xFFFF));
	const u32 at = tab + (u32)((const u8 *)p - (const u8 *)&RAM32(tab)) + 60, l = RAM32(at); steps += (at - tab - 60) * 2 + 14;
	take(l >> 24);
	const u32 n = l >> 16 & 255; if (n < 2) return n;
	const u32 v = l & bits & 0xFFFF; take(n - 1); steps += 14;
	return 1u << ((n - 1) & 31) | v;
}
/* How far memory goes on behind a, at p, or before it, when there are pages: at least n bytes, if it can */
static u32 after(u32 a, u32 p, u32 n, int write) {
	if ((a & 0xC0000000) == 0x80000000) return rdram_size - p;
	u32 k = 4096 - (a & 4095); while (k < n && mem_look(a + k, write) == p + k) k += 4096;
	return k;
}
static u32 ahead(u32 a, u32 p, u32 n) {
	if ((a & 0xC0000000) == 0x80000000) return p;
	u32 k = a & 4095; while (k < n && mem_look(a - k - 4096, 0) == p - k - 4096) k += 4096;
	return k;
}
static void set(int r, u32 v) { cpu.lo[r] = v; cpu.hi[r] = (s32)v >> 31; }
void unpack_go(void) {
	const u32 s2 = cpu.lo[S2], s3 = cpu.lo[S3], s4 = cpu.lo[S4], tab = mem_look(s2, 0), in0 = mem_look(s3, 0), out0 = mem_look(s4, 1);
	if (tab == ~0u || in0 == ~0u || out0 == ~0u || s2 & 3 || after(s2, tab, 384, 0) < 384) return;
	const u32 in_end = in0 + after(s3, in0, 8192, 0), out_end = out0 + after(s4, out0, 8192, 1); u32 out = out0, out_low = out0 - ahead(s4, out0, 0), left = cpu.lo[T4];
	in = in0; bits = cpu.lo[T6]; count = cpu.lo[T7]; bad = 0; if (count > 16) return;
	while ((s32)left > 0 && cpu.left > 0 && in + 16 <= in_end) {
		const u32 in1 = in, bits1 = bits, count1 = count; steps = 40;
		const u32 off = number(tab + 128) + 1, n = number(tab + 256) + 2, k = number(tab);
		if (out - out_low < off) out_low = out0 - ahead(s4, out0, off);
		if (bad || in + k + 8 > in_end || out + n + k > out_end || out - out_low < off) { in = in1; bits = bits1; count = count1; break; }
		for (u32 i = 0; i < n; i++, out++) RAM8(out) = RAM8(out - off);
		if (k) {
			for (u32 i = 0; i < k; i++) RAM8(out + i) = RAM8(in + i);
			out += k; in += k; bits = (bits & ((1u << count) - 1)) | (u32)(RAM8(in + 1) << 8 | RAM8(in)) << count;
		}
		left--; cpu.left -= (steps + (n + k) * 6) * cpi;
	}
	set(S3, s3 + in - in0); set(S4, s4 + out - out0); set(T4, left); set(T6, bits); set(T7, count);
}
