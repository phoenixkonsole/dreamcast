/* Shifts by a register or a number, and the arithmetic with and without X, of the generated interpreter C68k against a plain model that
 * goes bit by bit: make -C jaguar/tests flags68. Results and all five flags, every size, every count from 0 to 63. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../engine/yabause/c68k/c68k.h"
u8 *jag_ram, *jag_rom; u32 jag_rom_size; void cpu_reset(u32 pc, u32 sp); void cpu_map(void);
int cd_call(u32 pc) { return 0; }
void op_list_changed(void) {}
void state_io(void *p, u32 n) {}
void risc_far_changed(u32 a, u32 e) {}
u32 bus_r32(u32 a, int who) { return 0; }
u32 bus_r8(u32 a, int who) { return 0; }
u32 bus_r16(u32 a, int who) { return 0; }
void bus_w8(u32 a, u32 v, int who) {}
void bus_w16(u32 a, u32 v, int who) {}
typedef struct { u32 r; int x, n, z, v, c; } Res;
static const char *const names[] = { "asr", "lsr", "roxr", "ror", "asl", "lsl", "roxl", "rol", "add", "addx", "sub", "subx", "negx", "neg", "cmp" };
static Res model(int k, int bits, u32 s, u32 d, int count, int x, int z) {
	const u32 mask = bits == 32 ? 0xFFFFFFFF : (1u << bits) - 1, top = 1u << (bits - 1); Res o = { d & mask, x, 0, 0, 0, 0 };
	if (k < 8) {
		if (k == 2 || k == 6) o.c = x;
		for (int i = 0; i < count; i++) {
			int out; const u32 was = o.r;
			if (k < 4) { out = was & 1; o.r = was >> 1; if (k == 0) o.r |= was & top; if (k == 2 && o.x) o.r |= top; if (k == 3 && out) o.r |= top; }
			else { out = !!(was & top); o.r = was << 1 & mask; if (k == 6) o.r |= o.x; if (k == 7) o.r |= out; if (k == 4 && ((was ^ o.r) & top)) o.v = 1; }
			o.c = out; if (k != 3 && k != 7) o.x = out;
		}
		o.z = !o.r;
	} else {
		if (k == 12 || k == 13) s = d, d = 0;
		s &= mask; d &= mask; const int with = k == 9 || k == 11 || k == 12 ? x : 0;
		const long long full = k < 10 ? (long long)d + s + with : (long long)d - s - with; o.r = (u32)full & mask;
		const long long sd = bits == 32 ? (s32)d : bits == 16 ? (s16)d : (s8)d, ss = bits == 32 ? (s32)s : bits == 16 ? (s16)s : (s8)s, sr = bits == 32 ? (s32)o.r : bits == 16 ? (s16)o.r : (s8)o.r;
		o.c = k < 10 ? full > mask : full < 0; o.v = (k < 10 ? sd + ss + with : sd - ss - with) != sr;
		o.z = k == 9 || k == 11 || k == 12 ? z && !o.r : !o.r; if (k != 14) o.x = o.c; if (k == 14) o.r = d;
	}
	o.n = !!(o.r & top); if (k == 14) { const u32 r = (d - s) & mask; o.n = !!(r & top); o.z = !r; }
	return o;
}
static u32 opcode(int k, int sz, int imm) {         /* d0: source or count, d1: destination */
	static const u16 two[] = { 0xD200, 0xD300, 0x9200, 0x9300, 0x4001, 0x4401, 0xB200 };
	if (k < 8) return 0xE001 | sz << 6 | (k & 3) << 3 | (k & 4) << 6 | (imm ? (imm & 7) << 9 : 0x20);
	return two[k - 8] | sz << 6;
}
int main(void) {
	static const u32 v[] = { 0, 1, 2, 0x7F, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFE, 0xFFFFFFFF, 0x12345678, 0x89ABCDEF, 0x55555555, 0xAAAAAAAA };
	enum { N = sizeof v / sizeof *v }; long all = 0, bad = 0; jag_ram = calloc(1, 0x200100); cpu_map(); cpu_reset(0x1000, 0x100000);
	for (int k = 0; k < 15; k++) for (int sz = 0; sz < 3; sz++) {
		const int bits = 8 << sz; long wrong = 0, n = 0; char first[160] = "";
		for (int imm = 0; imm <= (k < 8 ? 8 : 0); imm++) for (int i = 0; i < N; i++) for (int j = 0; j < (k < 8 ? imm ? 1 : 64 : N); j++) for (int xz = 0; xz < 4; xz++) {
			const int count = imm ? imm : j; const u32 s = k < 8 ? j | 0xABCD00 : v[j], d = v[i], mask = bits == 32 ? 0xFFFFFFFF : (1u << bits) - 1;
			const Res o = model(k, bits, s, d, count, xz & 1, xz >> 1); u16 *w = (u16 *)(jag_ram + 0x1000); w[0] = opcode(k, sz, imm); w[1] = 0x4E71; w[2] = 0x4E71;
			C68k_Set_SR(&C68K, 0x2700 | (xz & 1 ? 16 : 0) | (xz & 2 ? 4 : 0)); C68k_Set_DReg(&C68K, 0, s); C68k_Set_DReg(&C68K, 1, d); C68k_Set_PC(&C68K, 0x1000); C68k_Exec(&C68K, 1);
			const u32 r = C68k_Get_DReg(&C68K, 1), sr = C68k_Get_SR(&C68K) & 31, want = o.x << 4 | o.n << 3 | o.z << 2 | o.v << 1 | o.c, wr = (d & ~mask) | o.r; n++;
			if (r != wr || sr != want) { if (!wrong++) snprintf(first, sizeof first, "d %08X, %s %X, x %d: %08X flags %02X, should be %08X %02X", d, k < 8 ? "by" : "s", k < 8 ? count : s, xz & 1, r, sr, wr, want); }
		}
		if (wrong) printf("%s.%c: %ld of %ld wrong, first %s\n", names[k], "bwl"[sz], wrong, n, first);
		all += n; bad += wrong;
	}
	printf("flags68: %ld cases, %ld wrong\n", all, bad); return bad != 0;
}
